"""Connections that break, for online.py: a line for each copy between it and the server, and a server that crashes."""
import random
import select
import socket
import subprocess
import threading
import time


class Line:
    """What this copy says goes on to the server, until the line is cut."""
    def __init__(self, to):
        self.to, self.broken, self.pairs, self.lock = to, False, [], threading.Lock()
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            a, _ = self.listener.accept()
            if self.broken: a.close(); continue
            try: b = socket.create_connection(("127.0.0.1", self.to), 5)
            except OSError: a.close(); continue
            with self.lock: self.pairs.append((a, b))
            threading.Thread(target=self.carry, args=(a, b), daemon=True).start()

    def carry(self, a, b):
        try:
            while True:
                for s in select.select([a, b], [], [])[0]:
                    data = s.recv(65536)
                    if not data: return
                    (b if s is a else a).sendall(data)
        except (OSError, ValueError): pass
        finally: a.close(); b.close()

    def cut(self):
        self.broken = True
        with self.lock: pairs, self.pairs = self.pairs, []
        for pair in pairs:
            for s in pair:
                try: s.shutdown(socket.SHUT_RDWR)
                except OSError: pass

    def mend(self): self.broken = False


class Server:
    def __init__(self, program, port):
        self.command = [program, "--bind", "127.0.0.1", "--port", str(port), "--quiet"]
        self.start()

    def start(self): self.p = subprocess.Popen(self.command)
    def crash(self): self.p.kill(); self.p.wait()
    def terminate(self): self.p.terminate()


class Trouble(threading.Thread):
    """From when `begins` says so until `over`: about every `seconds`, the server crashes, or one of the `lines` is cut."""
    def __init__(self, seconds, server, lines, begins):
        super().__init__(daemon=True)
        self.seconds, self.server, self.lines, self.begins, self.over, self.count = seconds, server, lines, begins, threading.Event(), 0

    def run(self):
        while not self.begins():
            if self.over.wait(0.5): return
        dice = random.Random()
        while not self.over.wait(self.seconds * dice.uniform(0.5, 1.5)):
            down = dice.choice([0.1, 1, 4])
            what = dice.choice(([self.server] if self.server else []) + self.lines)
            self.count += 1
            if what is self.server:
                print("the server crashes, for %s s" % down)
                self.server.crash(); time.sleep(down); self.server.start()
            else:
                print("line %d breaks, for %s s" % (self.lines.index(what) + 1, down))
                what.cut(); time.sleep(down); what.mend()
