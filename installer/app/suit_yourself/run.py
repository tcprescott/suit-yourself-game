"""Running the tools that the installer brings along, without a console window and with everything in the log."""
import subprocess
import threading

from .places import WINDOWS


class Problem(Exception):
    """Something the player should read. The text is shown as it is."""


class Cancelled(Exception):
    pass


class Runner:
    def __init__(self, log):
        self.log_path = log
        self.lock = threading.Lock()
        self.running = set()
        self.stopped = False
        self.file = None

    def __enter__(self):
        self.log_path.parent.mkdir(parents=True, exist_ok=True)
        self.file = open(self.log_path, "w", encoding="utf-8", errors="replace")
        return self

    def __exit__(self, *_):
        self.file.close()

    def log(self, text):
        with self.lock:
            self.file.write(text.rstrip("\n") + "\n")
            self.file.flush()

    def stop(self):
        with self.lock:
            self.stopped = True
            for process in self.running:
                process.kill()

    def check(self):
        if self.stopped:
            raise Cancelled

    def __call__(self, command, line=None, quiet=False, watch=None, **options):
        """Runs a command, hands each line it prints to `line`, and returns (exit code, the last lines).
        `watch` sees the lines too, but they still go to the log."""
        command = [str(part) for part in command]
        if not quiet:
            self.log("> " + subprocess.list2cmdline(command))
        if WINDOWS:
            options["creationflags"] = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
        with self.lock:
            if self.stopped:
                raise Cancelled
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", **options)
            self.running.add(process)
        last = []
        try:
            with process.stdout:
                for text in process.stdout:
                    last = (last + [text.rstrip()])[-40:]
                    if watch:
                        watch(text.rstrip())
                    if line:
                        line(text.rstrip())
                    elif not quiet:
                        self.log(text)
            code = process.wait()
        finally:
            with self.lock:
                self.running.discard(process)
        self.check()
        if code and (line or quiet):
            self.log("\n".join(last))
        return code, last
