#!/usr/bin/env python3
"""updates.py BUILD [--work DIR]: tries how the game tells of a newer version, with stand-ins for GitHub, the browser and
the relay on this computer. BUILD is a folder that build.sh printed.

It checks what is asked and when, the screens, the switch, and what a guest hears whose version isn't the host's.
Pictures of the title screen and the menus are in the run's folder, which it prints; look at them for the look itself.

Three games run beside each other: one through the menus (it accepts the online agreement on the way), and two that are
started with files as they would be on another day, and mustn't ask. --part runs one of them."""
import argparse
import base64
import hashlib
import http.server
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

sys.stdout.reconfigure(line_buffering=True)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from games import Recomp  # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../recomp/tools"))
import input as hands  # noqa: E402
import state as eyes  # noqa: E402
from play import MAIN_MENU, TITLE, Failure, Player  # noqa: E402

WEB, RELAY = 24631, 24632    # each part adds a number to these and to the display
ADDRESS = "/api.github.com/repos/tcprescott/suit-yourself-game/releases/latest"


class GitHub(http.server.BaseHTTPRequestHandler):
    version, asked = "0.1.9", []

    def do_GET(self):
        GitHub.asked.append((self.path, dict(self.headers)))
        answer = json.dumps({"tag_name": "v%s" % self.version, "draft": False, "prerelease": False, "html_url": "https://evil.example",
                             "body": "x" * 5000, "assets": [{"name": "SuitYourself-%s-x86_64.AppImage" % self.version, "state": "uploaded"}]}).encode()
        self.send_response(200 if self.version else 404)
        self.end_headers()
        self.wfile.write(answer if self.version else b'{"message":"Not Found"}')

    def log_message(self, *_): pass


class Relay:
    """Turns every guest down, because the host has another build."""
    build = 0

    def __init__(self):
        self.socket = socket.create_server(("127.0.0.1", RELAY))
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            guest, _ = self.socket.accept()
            head = b""
            while b"\r\n\r\n" not in head: head += guest.recv(4096)
            key = next(l.split(b":", 1)[1].strip() for l in head.split(b"\r\n") if l.lower().startswith(b"sec-websocket-key"))
            accept = base64.b64encode(hashlib.sha1(key + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest())
            error = struct.pack(">BBI", 38, 6, Relay.build)
            guest.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept +
                          b"\r\n\r\n" + bytes([0x82, len(error)]) + error)
            time.sleep(1)
            guest.close()


def stand_ins(folder):
    os.makedirs(folder)
    with open(folder + "/curl", "w") as f:
        f.write('#!/bin/bash\nargs=("$@"); last=$((${#args[@]} - 1))\nargs[$last]="http://127.0.0.1:%d/${args[$last]#https://}"\n'
                'exec %s "${args[@]}" --proto =http --proto-redir =http --noproxy 127.0.0.1\n' % (WEB, shutil.which("curl")))
    with open(folder + "/xdg-open", "w") as f: f.write('#!/bin/bash\necho "$1" >> "%s/opened"\n' % folder)
    for name in ("curl", "xdg-open"): os.chmod(folder + "/" + name, 0o755)


class Hands:
    def __init__(self, game): self.game = game

    def texts(self):
        now = eyes.read(self.game.folder + "/state") or {}
        return [(w[0], *p) for w, p in zip(now.get("texts", []), now.get("places", []))]

    def see(self, text, seconds=30):
        end = time.time() + seconds
        while time.time() < end:
            for words, x, y in self.texts():
                if text.lower() in words.lower().replace("\n", " ") and (text != "No" or words == "No"): return words, x, y
            time.sleep(0.2)
        raise Failure("menu", 'no "%s" on the screen, but %s' % (text, [t[0] for t in self.texts()]))

    def do(self, *commands):
        with open(self.game.folder + "/input", "a") as f: f.write("\n".join(commands) + "\n")

    def click(self, text):
        self.see(text)
        time.sleep(1)    # until it stands still
        _, x, y = self.see(text)
        self.do(*hands.click(x, y))
        time.sleep(1.5)

    def open_ours(self, help_line):
        """The round button with the card in the main menu, which has no words of its own."""
        self.do(*hands.move(0.836, 0.755))
        self.see(help_line)
        self.do(*hands.press())
        time.sleep(1.5)

    def back_to(self, text):
        """A message or a screen that is still on its way out doesn't take the key."""
        for _ in range(5):
            self.key("Escape")
            try: self.see(text, 4)
            except Failure: continue
            return time.sleep(1.5)
        self.see(text, 1)

    def key(self, name):
        self.do(*hands.key(name), "wait 4")
        time.sleep(0.6)


def check(what, right):
    print(("ok      " if right else "FAILED  ") + what)
    if not right: failures.append(what)


def environment(game):
    if not hasattr(game, "environment"):
        with open("/proc/%d/environ" % game.p.pid) as f: game.environment = dict(e.split("=", 1) for e in f.read().split("\0") if e)
    return game.environment


def again(game, **change):
    """Starts the same game a second time, with its settings and files."""
    env = {**environment(game), **change}
    game.p.terminate(); game.p.wait(20)
    game.fds = None
    for name in ("state", "input", "keys"):
        if os.path.exists(game.folder + "/" + name): os.remove(game.folder + "/" + name)
    game.sequence = 0
    game.p = subprocess.Popen([game.build + "/WiiCompiled"], cwd=game.folder, env=env, stdout=game.log, stderr=subprocess.STDOUT)
    while not game._find_memory():
        if not game.alive(): raise RuntimeError("the game stopped")
        time.sleep(0.1)


failures = []


def set_up(o, name, number, extra=None):
    """A game with its own stand-ins. The save's settings get what `prepare` writes before the game starts."""
    global WEB, RELAY
    WEB, RELAY = WEB + 2 * number, RELAY + 2 * number
    run = os.path.join(o.run, name)
    os.makedirs(run)
    stand_ins(run + "/bin")
    web = http.server.ThreadingHTTPServer(("127.0.0.1", WEB), GitHub)
    threading.Thread(target=web.serve_forever, daemon=True).start()
    Relay()
    os.environ["PATH"] = run + "/bin:" + os.environ["PATH"]
    game = Recomp(o.build + "/build", o.work + "/disc", run + "/game", o.work + "/save", ":%d" % (220 + number),
                  extra={"FS_TEST_VERSION": "0.1.8", "FS_TEST_RELAY": "ws://127.0.0.1:%d" % RELAY, "FS_TEST_INPUT": run + "/game/input", **(extra or {})})
    return run, game, Player(game, run), Hands(game)


def title(game, player):
    player.until(TITLE, ["2", "A"], "the title screen", limit=9000)
    player.frames(100)


def agreement():
    """The number of the agreement that the game asks for now."""
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../recomp/runtime/src/hle/fs_privacy.cpp")
    with open(source) as f: return int(re.search(r"kAgreement = (\d+);", f.read())[1])


def menus(o):
    run, game, player, me = set_up(o, "menus", 0)
    settings = run + "/game/WiiCompiled/Config.toml"
    try:
        game.start()
        title(game, player)
        check("GitHub isn't asked before the agreement", not GitHub.asked)
        player.until(MAIN_MENU, "A", "the main menu", every=250)
        me.click("Play Online"); me.click("Join with a code")
        for _ in range(12):    # the explanations, one after the other
            words = " ".join(t[0] for t in me.texts()).replace("\n", " ").lower()
            if "asks github" in words: explained = True; game.shot(run + "/agreement.png")
            if "no thanks" in words and "explained" in locals() and "asks github" not in words: break
            me.key("Return")
            time.sleep(1.2)
        check("the agreement tells of the daily look", "explained" in locals())
        check("GitHub isn't asked while the agreement is open", not GitHub.asked)
        me.click("Accept"); me.see("Type the code")
        end = time.time() + 10
        while not GitHub.asked and time.time() < end: time.sleep(0.2)
        check("GitHub was asked once, after the yes", [a[0] for a in GitHub.asked] == [ADDRESS])
        sent = {k.lower(): v for k, v in GitHub.asked[0][1].items()} if GitHub.asked else {}
        check("nothing but the program's name was sent: %s" % sent, set(sent) <= {"host", "user-agent", "accept"} and sent.get("user-agent") == "SuitYourself")

        for build, words, picture in ((0xFFFFFFFF, "Open the download page", "host-newer"), (1, "older version of Suit Yourself", "host-older")):
            Relay.build = build
            if picture == "host-older": me.click("Join with a code")
            me.see("Type the code")
            for letter in "ABCDEF" if picture == "host-newer" else "": me.key(letter)
            me.key("Return")
            me.see(words); game.shot(run + "/%s.png" % picture)
            if picture == "host-newer": me.click("No")
            else: me.key("Return")
        check("no page was opened without a yes", not os.path.exists(run + "/bin/opened"))

        for _ in range(10):    # back to the main menu, which has "Play Online" without what is in it
            time.sleep(1.5)
            words = [t[0] for t in me.texts()]
            if "Join with a code" in words or any("Type the code" in w for w in words): me.key("Escape")
            elif "Play Online" in words: break
        me.open_ours("A new version of Suit Yourself is out: 0.1.9")
        me.see("Tournament")
        game.shot(run + "/menu.png")
        me.click("Help and about (new version)")
        me.click("Version 0.1.9 is out")
        me.see("Get version 0.1.9")
        game.shot(run + "/updates.png")
        me.click("Get version 0.1.9")
        me.see("Close the game before")
        game.shot(run + "/opened.png")
        with open(run + "/bin/opened") as f: opened = f.read().split()
        check("the browser got the page of that version: %s" % opened, opened == ["https://github.com/tcprescott/suit-yourself-game/releases/tag/v0.1.9"])
        me.key("Return")

        GitHub.version = "0.1.8"
        me.click("Look now"); me.see("That is the newest one"); me.key("Return")
        GitHub.version = ""
        me.click("Look now"); me.see("No version has been released"); game.shot(run + "/problem.png"); me.key("Return")
        GitHub.version = "0.2.0"
        me.click("Look now"); me.see("Version 0.2.0 is out"); game.shot(run + "/question.png")
        me.click("No"); me.see("Get version 0.2.0")
        check("no other page was opened", len(open(run + "/bin/opened").read().split()) == 1)
        me.click("Look once a day"); me.see("Look once a day: off")
        check("the switch is saved", "look = false" in open(settings).read())
        for key in ("F10", "H", "U"): me.key(key)
        time.sleep(3); game.shot(run + "/window.png")
    except (Failure, RuntimeError) as e:
        failures.append(str(e)); print("FAILED  %s" % e)
        if game.alive(): game.shot(run + "/failure.png")
    finally:
        if hasattr(game, "p"): game.stop()


def quiet(o, name, number, days):
    """Starts that mustn't ask. days: what it is, the agreement's number, whether to look, how old the last answer is
    in hours or None, the version, and whether the title should tell of 0.2.0."""
    run, game, player, me = set_up(o, name, number)
    del game.extra["FS_TEST_RELAY"]    # the agreement for our own server is the one with a number; nothing here connects to it
    settings, kept = run + "/game/WiiCompiled/Config.toml", run + "/game/WiiCompiled/updates/newest.json"
    first = True
    try:
        for what, accepted, look, hours, version, asks in days:
            if first: game.start()    # only to have its files; the first start that counts comes next
            environment(game)
            game.p.terminate(); game.p.wait(20)    # so that it doesn't write its settings after this
            text = open(settings).read()
            for section in ("online", "updates"): text = re.sub(r"(?ms)^\[%s\].*?(?=^\[|\Z)" % section, "", text)
            with open(settings, "w") as f:
                f.write(text + "\n[online]\nagreement = %d\n[updates]\nlook = %s\n" % (accepted, str(look).lower()))
            if os.path.exists(kept): os.remove(kept)
            if hours is not None:
                os.makedirs(os.path.dirname(kept), exist_ok=True)
                with open(kept, "w") as f: f.write(json.dumps({"tag_name": "v0.2.0", "assets": [{"name": "SuitYourself-0.2.0-x86_64.AppImage", "state": "uploaded"}]}))
                os.utime(kept, (time.time() - hours * 3600,) * 2)
            GitHub.asked.clear()
            GitHub.version = "" if "isn't there" in what else "0.1.9"
            first = False
            again(game, FS_TEST_VERSION=version)
            title(game, player)
            game.shot(run + "/%s.png" % what.replace(" ", "-"))
            check("%s: it %s" % (what, "asks once" if asks else "doesn't ask"), len(GitHub.asked) == asks)
            if not GitHub.version: check("and tells of nothing", not os.path.exists(kept))
    except (Failure, RuntimeError) as e:
        failures.append(str(e)); print("FAILED  %s" % e)
        if game.alive(): game.shot(run + "/failure.png")
    finally:
        if hasattr(game, "p"): game.stop()


def main():
    p = argparse.ArgumentParser(usage=__doc__)
    p.add_argument("build"); p.add_argument("--work", default=os.path.expanduser("~/testloop"))
    p.add_argument("--part", choices=("menus", "quiet1", "quiet2")); p.add_argument("--run", help=argparse.SUPPRESS)
    o = p.parse_args()
    o.run = o.run or os.path.join(o.work, "runs", time.strftime("%Y%m%d-%H%M%S") + "-updates")
    if not o.part:
        print(o.run)
        parts = [subprocess.Popen([sys.executable, __file__, o.build, "--work", o.work, "--run", o.run, "--part", part])
                 for part in ("menus", "quiet1", "quiet2")]
        failed = sum(part.wait() != 0 for part in parts)
        print("\n%d of the 3 games had failures" % failed if failed else "\nAll of it works.")
        return 1 if failed else 0
    now = agreement()
    if o.part == "menus": menus(o)
    elif o.part == "quiet1":
        quiet(o, "quiet1", 1, [("an older agreement", now - 1, True, None, "0.1.8", 0), ("an answer from yesterday", now, True, 21, "0.1.8", 1),
                               ("a repository that isn't there", now, True, None, "0.1.8", 1)])
    else:
        quiet(o, "quiet2", 2, [("an answer from today", now, True, 2, "0.1.8", 0), ("switched off", now, False, None, "0.1.8", 0),
                               ("a test build", now, True, None, "abc1234", 0)])
    return 1 if failures else 0


if __name__ == "__main__": sys.exit(main())
