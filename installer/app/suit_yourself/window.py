"""The setup window: one sentence and one button at a time."""
import os
import queue
import subprocess
import threading
import time
import tkinter
import webbrowser
from pathlib import Path
from tkinter import filedialog, font, ttk

from . import agreement, links, progress
from .disc import FORMATS
from .places import MAC, NAME, WINDOWS
from .run import Cancelled, Problem, Runner
from .work import make

PAPER, INK, QUIET, ACCENT, PRESSED, LINE = "#fbfaf7", "#1d2230", "#667085", "#1f4fd1", "#173ca0", "#dcdfe6"
WELCOME = ("You need your own copy of Fortune Street for the Wii, the American version, as a file on this computer: "
           "an ISO, RVZ or WBFS file.\n\nSuit Yourself builds the game from that file. This takes a few minutes and is only needed once.")
UPDATE = "This is a new version of Suit Yourself, so the game is built again. Your saves and settings stay as they are."
KEEP_OPEN = "You can use your computer for other things in the meantime."
STOPPED = ("The game closed right after it started. Try it once more.\n\nIf that happens again, choose Show details and send "
           "that file to the people who make Suit Yourself.")
READY = ("The game is ready. From now on, it starts right away when you open Suit Yourself.\n\n"
         "Your disc file is no longer needed for playing.")


class Window:
    def __init__(self, places):
        self.places = places
        self.messages = queue.Queue()
        self.runner = self.last = None
        self.finished = False
        # Where the file window opens. Windows would show the documents, where few people have a disc file.
        downloads = Path.home() / "Downloads"
        self.folder = downloads if WINDOWS and downloads.is_dir() else None
        if WINDOWS:
            import ctypes
            # Sharp text on screens with scaling, and a place of its own in the taskbar.
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("SuitYourself.Setup")
        self.root = root = tkinter.Tk(className="suit-yourself")
        root.title(NAME)
        root.configure(bg=PAPER)
        root.protocol("WM_DELETE_WINDOW", self.close)
        if MAC:    # where a program hears of links by itself, not by how it was started
            root.createcommand("::tk::mac::LaunchURL", lambda *given: links.deliver(places, given[0]))
        icon = places.kit / "icon.png"
        self.scale = root.winfo_fpixels("1i") / 72 if MAC else root.winfo_fpixels("1i") / 96
        if icon.is_file():
            full = tkinter.PhotoImage(file=icon)
            root.iconphoto(True, full)
            self.picture = full.subsample(max(1, round(full.width() / (72 * self.scale))))
        else:
            self.picture = None
        width, height = round(560 * self.scale), round(400 * self.scale)
        root.geometry(f"{width}x{height}+{(root.winfo_screenwidth() - width) // 2}+{(root.winfo_screenheight() - height) // 3}")
        root.resizable(False, False)
        self.width, self.height = width, height

        family = font.nametofont("TkDefaultFont").actual("family")
        size = font.nametofont("TkDefaultFont").actual("size")
        size = abs(size) if size else 10
        ttk.Style(root).theme_use("clam")
        ttk.Style(root).configure("Bar.Horizontal.TProgressbar", troughcolor=LINE, background=ACCENT, bordercolor=PAPER,
                                  lightcolor=ACCENT, darkcolor=ACCENT, thickness=round(10 * self.scale))
        edge = round(36 * self.scale)
        top = tkinter.Frame(root, bg=PAPER)
        top.pack(fill="x", padx=edge, pady=(edge, 0))
        if self.picture:
            tkinter.Label(top, image=self.picture, bg=PAPER).pack(side="left", padx=(0, round(18 * self.scale)))
        self.title = tkinter.Label(top, bg=PAPER, fg=INK, font=(family, size + 9, "bold"), anchor="w", justify="left",
                                   wraplength=width - 2 * edge - round(90 * self.scale))
        self.title.pack(side="left", fill="x")
        self.text = tkinter.Label(root, bg=PAPER, fg=INK, font=(family, size + 1), justify="left", anchor="nw",
                                  wraplength=width - 2 * edge)
        self.text.pack(fill="x", padx=edge, pady=(round(20 * self.scale), 0))

        bottom = tkinter.Frame(root, bg=PAPER)
        bottom.pack(side="bottom", fill="x", padx=edge, pady=(round(20 * self.scale), edge))
        self.main = self.button(bottom, (family, size + 2, "bold"), "white", ACCENT, PRESSED)
        self.other = self.button(bottom, (family, size + 1), QUIET, PAPER, LINE)
        self.third = self.button(bottom, (family, size + 1), QUIET, PAPER, LINE)
        self.bar = ttk.Progressbar(root, style="Bar.Horizontal.TProgressbar", maximum=1000)
        # What is happening: how long it takes, which step this is, and why it's needed.
        self.times = tkinter.Frame(root, bg=PAPER)
        self.left = tkinter.Label(self.times, bg=PAPER, fg=INK, font=(family, size), anchor="w")
        self.left.pack(side="left")
        self.spent = tkinter.Label(self.times, bg=PAPER, fg=QUIET, font=(family, size), anchor="e")
        self.spent.pack(side="right")
        self.step = tkinter.Label(root, bg=PAPER, fg=INK, font=(family, size + 1, "bold"), anchor="w", justify="left",
                                  wraplength=width - 2 * edge)
        self.why = tkinter.Label(root, bg=PAPER, fg=INK, font=(family, size), anchor="w", justify="left", wraplength=width - 2 * edge)
        self.count = tkinter.Label(root, bg=PAPER, fg=QUIET, font=(family, size), anchor="w")
        self.now = None

    def button(self, parent, letters, ink, paper, over):
        # A label, because the system's own buttons can't be coloured on a Mac.
        # The frame is the line around the button that the keyboard has selected, because Windows draws none around labels.
        frame = tkinter.Frame(parent, bg=PAPER)
        button = tkinter.Label(frame, font=letters, fg=ink, bg=paper, cursor="hand2", takefocus=True,
                               padx=round(18 * self.scale), pady=round(9 * self.scale), highlightthickness=0)
        line = max(2, round(2 * self.scale))
        button.pack(padx=line, pady=line)
        button.frame = frame
        button.action = lambda: None
        button.bind("<Button-1>", lambda _: button.action())
        button.bind("<Return>", lambda _: button.action())
        button.bind("<space>", lambda _: button.action())
        button.bind("<FocusIn>", lambda _: frame.configure(bg=INK))
        button.bind("<FocusOut>", lambda _: frame.configure(bg=PAPER))
        button.bind("<Enter>", lambda _: button.configure(bg=over))
        button.bind("<Leave>", lambda _: button.configure(bg=paper))
        return button

    def show(self, title, text, main=None, other=None, third=None, working=False):
        self.title.configure(text=title)
        self.text.configure(text=text)
        for button, choice in ((self.main, main), (self.other, other), (self.third, third)):
            button.frame.pack_forget()
            if choice:
                button.configure(text=choice[0])
                button.action = choice[1]
                button.frame.pack(side="left", padx=(0, round(10 * self.scale)))
        edge = round(36 * self.scale)
        for part, above in ((self.bar, 24), (self.times, 6), (self.step, 18), (self.why, 4), (self.count, 6)):
            part.pack_forget()
            if working:
                part.pack(fill="x", padx=edge, pady=(round(above * self.scale), 0))
        if main:
            self.main.focus_set()
        # Letters differ between systems, so a long text may need a taller window.
        self.root.update_idletasks()
        self.root.geometry(f"{self.width}x{max(self.height, self.root.winfo_reqheight())}")

    def run(self):
        """Returns whether the game is ready to be started."""
        if self.places.has_disc() and not self.places.is_ready():
            # The disc's files are there already: this is an update, or the last try was stopped.
            self.work(None, "Getting the new version ready" if self.places.read_state().get("built") else "Building your game")
        else:
            self.welcome()
        self.root.after(100, self.listen)
        self.root.mainloop()
        return self.finished

    def stopped(self, log):
        """The game closed at once. Returns whether to start it again."""
        self.show("The game didn't start", STOPPED, ("Try again", self.again), ("Show details", lambda: self.details(log)))
        self.root.mainloop()
        return self.finished

    def again(self):
        self.finished = True
        self.root.destroy()

    def welcome(self):
        self.show("Welcome to Suit Yourself", WELCOME, ("Choose disc file…", self.choose))

    def choose(self):
        patterns = [f"*.{name}" for name in FORMATS]
        if not (WINDOWS or MAC):
            patterns += [pattern.upper() for pattern in patterns]    # file names differ by case there
        name = filedialog.askopenfilename(parent=self.root, title="Choose your Fortune Street disc file",
                                          **({"initialdir": self.folder} if self.folder else {}),
                                          filetypes=[("Wii disc files", patterns), ("All files", "*")])
        if name:
            self.folder = Path(name).parent
            self.ask(Path(name))

    def ask(self, path):
        def answer(accepted):
            agreement.save(self.places, accepted)
            self.work(path, "Building your game")

        if agreement.answered(self.places):
            return self.work(path, "Building your game")
        self.show(agreement.TITLE, agreement.TEXT, ("Accept", lambda: answer(True)), ("No thanks", lambda: answer(False)),
                  ("Privacy policy", lambda: webbrowser.open(agreement.POLICY)))

    def work(self, path, title):
        self.last = (path, title)
        self.update = title.startswith("Getting")
        self.now, self.stopping = None, False
        self.bar["value"] = 0
        for label in (self.left, self.spent, self.step, self.count):
            label.configure(text="")
        # The longest text first, so that the window has its size from the beginning.
        self.why.configure(text=max((why for _, _, why in progress.STEPS.values()), key=len))
        self.show(title, UPDATE if self.update else KEEP_OPEN, None, ("Cancel", self.cancel), working=True)
        self.why.configure(text="")
        self.started = time.monotonic()
        self.runner = Runner(self.places.log)
        threading.Thread(target=self.job, args=(path, self.runner), daemon=True).start()

    def job(self, path, runner):
        try:
            make(self.places, path, lambda now: self.messages.put(("progress", now)), runner)
            self.messages.put(("done",))
        except Cancelled:
            self.messages.put(("cancelled",))
        except Problem as problem:
            self.messages.put(("problem", str(problem)))

    def listen(self):
        while True:
            try:
                kind, *rest = self.messages.get_nowait()
            except queue.Empty:
                break
            if kind == "progress":
                self.now, self.since = rest[0], time.monotonic()
                self.step.configure(text=f"Step {self.now.step} of {self.now.steps}: {self.now.title}")
                self.why.configure(text=self.now.why)
                self.count.configure(text=self.now.count)
            elif kind == "done":
                self.now = None
                self.finished = True
                if self.update:
                    self.root.destroy()
                    return
                self.show("Ready to play", READY, ("Play", self.root.destroy))
                self.root.bell()
            elif kind == "cancelled":
                self.now = None
                self.welcome()
            elif kind == "problem":
                self.now = None
                self.problem(rest[0])
        if self.now and not self.stopping:
            self.tick()
        self.root.after(100, self.listen)

    def tick(self):
        """Moves the bar and the times on between two pieces of news."""
        now, waited = self.now, time.monotonic() - self.since
        # Never back, which an estimate that was too quick could do.
        self.bar["value"] = max(float(self.bar["value"]), progress.shown(now, waited) * 1000)
        # Too late to trust the estimate: better none than a wrong one.
        known = now.left is not None and waited < now.left + 10
        for label, text in ((self.left, progress.words(now.left - waited, now.whole) if known
                             else "Almost done" if now.step == now.steps else "Working out how long this takes"),
                            (self.spent, progress.clock(time.monotonic() - self.started) + " so far")):
            if label["text"] != text:
                label.configure(text=text)

    def problem(self, text):
        path, title = self.last
        details = ("Show details", self.details)
        if path is None or self.places.has_disc():
            self.show("That didn't work", text, ("Try again", lambda: self.work(None, title)), details)
        else:
            self.show("That didn't work", text, ("Choose another file…", self.choose), details)

    def details(self, log=None):
        log = log or self.places.log
        if WINDOWS:
            os.startfile(log)
        else:
            subprocess.Popen(["open" if MAC else "xdg-open", log],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def cancel(self):
        self.stopping = True
        self.left.configure(text="Stopping…")
        self.runner.stop()

    def close(self):
        if self.runner:
            self.runner.stop()
        self.finished = False
        self.root.destroy()
