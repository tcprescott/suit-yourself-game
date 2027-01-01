#!/usr/bin/env python3
"""online.py BUILD SERVER [--turns N] [--guests N] [--leave NAME] [--walking|--buying] [--repair] [--watch WHEN,...] [--who ask|second] [--stop] [--freeze NAME] [--drift TURN [--host-drifts]] [--cheat] [--wild] [--menus] [--seconds LIMIT] [--cards TURN] [--auction TURN] [--arcade TURN [--game GAME] [--in-arcade SECONDS]] [--lunch NAME] [--crash SECONDS] [--cut NAME,... [--every SECONDS]] [--lost NAME]
[--boards DIR] [--mods DIR] [--chat normal|fast|none] [--cpu] [--work DIR]: copies of the game play a match together, by script.

BUILD is a folder that build.sh printed. SERVER is netplay's roomserver, the address of a relay that is running
(ws://127.0.0.1:8787), or "home": then the host's copy is the server, chosen in the menus as people do. The copies are called host, guest1, guest2 and guest3. With --leave, that one
is closed after a turn, and the others have to play on; with
--walking too, that is in the middle of its own walk, or with --buying when it is asked to buy a shop, and then the panel
in the corner must not flicker; with --repair too, the host then repairs the match
while the computer is still backing out of that walk. With --watch, a copy without a seat follows
for each WHEN: "lobby" is before the match, and a number is after that many turns. They are called watcher1 and so on. With --menus they go through "Watch a match", and --who
(ask or second) is what the host chooses there first. With --stop, the last of them stops watching after
the turns, and has to come back to the main menu without the players noticing. With --freeze, that one
stops without closing the connection, and the others have to notice. With --crash, the server is killed about that often
during the match, and starts again after a moment. With --cut, the lines of these copies break about that often. With --lost, that one's line
breaks after a turn and stays so. The match has to go on by itself each time, without a repair. With --drift, the last guest's cash (or the host's copy with --host-drifts) is changed
before that turn (0 is the first), and the copies have to agree again. Somebody who watches does so without a repair for the players. With --cheat, the last guest sends steps that
the board doesn't allow, and has to be removed. With --wild, it sends numbers far outside of every list from menus and
other windows, and has to be removed too. With --menus, the
players make and join the room through "Play Online", as people do, --seconds is the
time limit for a turn. --idle names a player who presses nothing in the match, so that the
computer has to finish each of their turns once the time is up; with --throws, they begin the turn and press nothing after that. --extra SECONDS,TURNS
gives everybody extra time, which has to be used as often as it is there. --pause tries pauses before the first turn, and --concede names a player who gives up after a turn, or all. With --say, everybody
says a phrase of the quick chat in the match, more often than is allowed, and the others have to get as many as were sent. With
--arcade, everybody goes to an arcade game instead of throwing the die, from that turn on. With --game, it is always the same one, from 0 to 3, which
is the Slurpodrome. With --in-arcade, --leave closes that copy so many seconds after its own arcade game began, or at the turn menu before it if the number is
below 0, and --lunch NAME hands that player's seat to the computer then ("Out for lunch"). With --cards, everybody picks a venture card instead, and each card has to be a real one, to be the
same in all copies and to come only once. With --auction, a shop is auctioned at the end of
every turn. --chat is how much the characters say, for the host only: the guests have it at normal and must follow. With --cpu, the game's own
computer player decides on each copy for the person who plays there, and nobody presses anything in the match. The boards and mods are for the host only, who then plays the first of those boards, whose folder is named after it. It fails when a copy stops or gets stuck, or when the boards
differ after the last turn."""
import argparse
import glob
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time

sys.stdout.reconfigure(line_buffering=True)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from games import PROGRESS, Recomp  # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../recomp/tools"))
import lines  # noqa: E402
import input as hands  # noqa: E402
import state as eyes  # noqa: E402
from play import MAIN_MENU, MATCH, RULES, SAVES, TURN_BEGINS, Failure, Player  # noqa: E402

PORT = 24617


class Menus:
    """What a person does before the match: point at a line of a menu and click it, or type."""
    def __init__(self, game, player): self.game, self.player, self.file = game, player, game.folder + "/input"

    def see(self, text, seconds=40):
        end = time.time() + seconds
        while time.time() < end:
            now = eyes.read(self.game.folder + "/state")
            for (words, _), (x, y) in zip((now or {}).get("texts", []), (now or {}).get("places", [])):
                if text.lower() in words.lower(): return words, x, y
            time.sleep(0.2)
        raise Failure("menu", 'no "%s" on the screen, but %s' % (text, [t[0] for t in (now or {}).get("texts", [])]))

    def do(self, *commands):
        with open(self.file, "a") as f: f.write("\n".join(commands) + "\n")

    def click(self, text, seconds=40):
        at = self.see(text, seconds)
        still = 0
        while still < 2:    # lines slide in, and move when another one comes; a slow computer can stop for a second in between
            time.sleep(0.8)
            before, at = at, self.see(text, seconds)
            still = still + 1 if at[1:] == before[1:] else 0
        _, x, y = at
        self.do(*hands.click(x, y)); time.sleep(1.5)

    def find(self, text):
        """Scrolls a long menu until this line is there."""
        for _ in range(4):
            try: return self.see(text, 5)    # a slow computer takes that long to scroll
            except Failure: self.key("Right")
        self.see(text)

    def key(self, name): self.do(*hands.key(name), "wait 4"); time.sleep(0.5)

    def accept(self):
        """The online agreement, which a new copy asks about first."""
        self.see("you need to accept")
        for _ in range(8):    # A press first puts away the explanation, page by page.
            self.click("Accept")
            time.sleep(1)
            if not any(words == "No thanks" for words, _ in eyes.read(self.game.folder + "/state")["texts"]): return
        raise Failure("menu", "the online agreement stays on the screen")

    def choose_server(self, address):
        """Without an address, this copy is the server itself."""
        self.click("Online settings"); self.click("Server")
        if address:
            self.click("Another server"); self.see("Such as 192")
            for letter in address: self.key(letter)
            self.key("Return"); self.see("uses this server now")
        else:
            self.click("This computer"); self.see("Make a room now")
        for _ in range(5):
            texts = [words for words, _ in eyes.read(self.game.folder + "/state")["texts"]]
            if any(words == "Online settings" for words in texts) and not any("Make a room now" in words or "uses this server now" in words for words in texts): break
            self.key("Return"); time.sleep(3)    # not a second press, which would choose a line of the menu behind it
        else: raise Failure("menu", "the server's message stays on the screen")
        self.find("Make a room")

    def make_room(self, code_file):
        self.click("Make a room"); self.accept()
        self.see("Who can join")
        if o.seconds: self.click("%d s" % o.seconds if o.seconds < 60 else "%d min" % (o.seconds // 60))
        if o.who: self.click({"ask": "Ask me", "second": "Second code"}[o.who])
        self.click("Open the room")
        self.see("Choose the match")
        def codes(): return [words.split()[0] for words, _ in eyes.read(self.game.folder + "/state")["texts"] if "Copy" in words.split()]
        end = time.time() + 40
        while len(codes()) < (2 if o.who == "second" else 1):    # the room's, and the one for watching
            if time.time() > end: raise Failure("menu", "the room shows no code")
            time.sleep(0.5)
        with open(code_file, "w") as f: f.write(codes()[0])
        if o.who:
            with open(code_file + "-watch", "w") as f: f.write(codes()[-1])

    def join_room(self, code, watch=False):
        self.click("Watch a match" if watch else "Join with a code")
        self.accept()
        self.see("Type the code that the host")    # by then the screen has slid in and takes keys
        for letter in code: self.key(letter)
        self.key("Return")
        if not watch: self.see("Waiting for the host")


def find_board(game, player):
    """Moves through the list of boards to the one in --boards."""
    name = sorted(os.listdir(o.boards))[0]
    for _ in range(40):
        texts = [words for words, _ in eyes.read(game.folder + "/state")["texts"]]
        if any(name in words for words in texts): return
        # A press can move on by two. The boards from --boards are at the end, just before this one.
        player.press("LEFT" if "Get more boards" in texts else "RIGHT", 70)
    raise Failure("menu", "no board %s in the list" % name)


CARDS = 0x8054CE18 + 0x51A4    # Gm_ChanceBoard: the card of each square, then who took it
PAUSE, SEAT = 0x81880004, 0x81880000    # where a test asks for a pause, and for something in FsSeats


def ask(game, address, value):
    """Both are in the 2 MB above the game's memory, which are a block of their own."""
    for fd in glob.glob("/proc/%d/fd/*" % game.p.pid):
        try:
            if "wiicompiled-guest-ram" not in os.readlink(fd) or os.stat(fd).st_size != 2 << 20: continue
            with open(fd, "r+b", buffering=0) as block: os.pwrite(block.fileno(), struct.pack(">I", value), address - 0x81800000)
            return
        except OSError: pass
    raise Failure("memory", "no memory above the game's")


def try_pauses(games):
    """One guest alone can't stop the match, and the host can. Two guests of three players can too."""
    def want(who, value):
        ask(games[who], PAUSE, value)
        time.sleep(2)
    def stands():
        clocks = [g.u32(g.u32(0x80817708) + 0x74) for g in games]    # Game::GameProgress changes this all the time.
        time.sleep(3)
        return [g.u32(g.u32(0x80817708) + 0x74) == c for g, c in zip(games, clocks)]
    def check(stopped, what):
        if set(stands()) != {stopped}: raise Failure("pause", "%s: %s" % (what, stands()))
    want(1, 1); check(False, "one guest wants a pause")
    if len(games) == 3:
        want(2, 1); check(True, "two guests want a pause")
        want(2, 2); check(False, "one guest wants to go on")
    want(1, 2)
    want(0, 1); check(True, "the host wants a pause")
    want(0, 2); check(False, "the host wants to go on")
    print("pauses work")


def own_seat(game):
    """The one that a person plays on this copy. The room gives out its numbers in the order of joining, not of our names."""
    settings = game.u32(0x8081727C) + 0x214
    for seat in range(4):
        at = settings + 4 + seat * 0x84
        if game.u32(at) and not game.u32(at + 0x58) and not game.u32(at + 0x5C): return seat
    raise Failure("seat", "nobody plays a seat here")


def walking(game):
    """In the middle of this player's own walk."""
    return game.mode() == 8 and game._field(PROGRESS, 0x408) == own_seat(game) and game._field(PROGRESS, 0x41C) > 0


def panel(game):
    """Game::PlayerStatusUI, in the corner: whether a button opens a card there, and whose is open or -1 for the list."""
    at = game._field(PROGRESS, 0x348) & 0xFFFFFFFF
    return (game.read(at + 0x4A60, 1)[0], game.s32(at + 0x4A58)) if 0x80000000 <= at < 0x98000000 else (0, -1)


def buying(game):
    """This player is asked whether to buy a shop, and that button works. It takes a moment to open, and a press on its
    way would answer. So this waits without pressing, and then a second more for the other copies to get there."""
    def mine(): return game.mode() == 11 and game._field(PROGRESS, 0x408) == own_seat(game)
    end = time.time() + 10
    while mine() and time.time() < end:
        if panel(game)[0] == 1:
            time.sleep(1)
            return mine() and panel(game)[0] == 1
        time.sleep(0.05)
    return False


def watch_panel(game, name, gone, failures):
    """Once `gone`, the button has to be off whenever nobody chooses, and no card may open and close all the time."""
    gone.wait()
    card, changes, stays_on = None, [], 0
    while game.alive():
        time.sleep(0.01)
        try: on, now = panel(game) if game.scene() == MATCH else (0, -1)
        except OSError: break
        stays_on += on and 3 <= game.mode() <= 8
        if now != card: card = now; changes.append(time.time())
    most = max((sum(t <= u < t + 1 for u in changes) for t in changes), default=0)
    print("%s: the panel changed %d times, at most %d times in a second" % (name, len(changes), most))
    if stays_on or most > 6: failures.append("%s: the panel flickers: %d changes in a second, button left on: %s" % (name, most, bool(stays_on)))


def concede(game, player):
    seat = own_seat(game)
    ask(game, SEAT, 1 + seat + 16 * 4)
    print("player %d concedes seat %d" % (player, seat))


def wait_turns(game, turns, throw=None):
    """Presses nothing: the time limit has to do it, or the computer. With `throw`, only the turn menu is answered."""
    end = time.time() + max(900, 300 * turns)
    while min(p["turns"] for p in game.board()["players"]) < turns:
        if time.time() > end: raise Failure("stuck", "the match didn't go on without this player's presses")
        if throw and game.mode() == 4 and game.u32(game.u32(0x80817708) + 0x408) == throw[0]: throw[1](); time.sleep(3)
        time.sleep(1)


def taken_cards(game):
    """The venture cards that have been picked, by their square in the grid."""
    cards, owners = struct.unpack(">64h", game.read(CARDS, 128)), struct.unpack(">64b", game.read(CARDS + 128, 64))
    return {i: card for i, (card, owner) in enumerate(zip(cards, owners)) if owner >= 0}


def main():
    global o
    p = argparse.ArgumentParser()
    p.add_argument("build"); p.add_argument("server")
    p.add_argument("--turns", type=int, default=2); p.add_argument("--guests", type=int, default=1); p.add_argument("--leave"); p.add_argument("--freeze"); p.add_argument("--throws", action="store_true"); p.add_argument("--walking", action="store_true"); p.add_argument("--buying", action="store_true"); p.add_argument("--repair", action="store_true"); p.add_argument("--drift", type=int); p.add_argument("--watch", default=""); p.add_argument("--stop", action="store_true"); p.add_argument("--who", choices=["ask", "second"]); p.add_argument("--host-drifts", action="store_true"); p.add_argument("--cheat", action="store_true"); p.add_argument("--wild", action="store_true"); p.add_argument("--arcade", type=int); p.add_argument("--auction", type=int); p.add_argument("--cards", type=int); p.add_argument("--pause", action="store_true"); p.add_argument("--concede"); p.add_argument("--idle"); p.add_argument("--say", action="store_true"); p.add_argument("--menus", action="store_true"); p.add_argument("--seconds", type=int, default=0)
    p.add_argument("--card", type=int, help="with --cards: always this one, such as 107, where a shop has to be picked"); p.add_argument("--no-plan", action="store_true", help="whoever plays for somebody has no answer of its own to anything, so that the way out of that plays"); p.add_argument("--stops-in", type=int, metavar="STEP", help="with --seconds: guest1 presses nothing in this step of the match (0x38 of GameProgress), such as 48, picking a shop for a venture card"); p.add_argument("--extra", default="", help="SECONDS,TURNS: extra time, and after how many turns a player has it again"); p.add_argument("--boards"); p.add_argument("--mods"); p.add_argument("--chat", choices=["normal", "fast", "none"], default="normal")
    p.add_argument("--cpu", action="store_true")
    p.add_argument("--game", type=int, choices=range(4)); p.add_argument("--in-arcade", type=float); p.add_argument("--lunch")
    p.add_argument("--crash", type=float); p.add_argument("--cut", default=""); p.add_argument("--every", type=float, default=30); p.add_argument("--lost")
    p.add_argument("--work", default=os.path.expanduser("~/testloop"))
    o = p.parse_args()
    if o.cpu and (o.leave or o.freeze or o.cheat or o.wild or o.concede or o.lunch): p.error("--cpu presses nothing, so it can't be used with something that a player does")
    if o.lunch and o.in_arcade is None: p.error("--lunch needs --in-arcade")
    home = o.server == "home"
    if o.buying and not o.leave: p.error("--buying needs --leave")
    if home: o.menus = True
    if o.menus and o.pause: p.error("--pause needs the room that a test makes by itself, without --menus")
    run = os.path.join(o.work, "runs", time.strftime("%Y%m%d-%H%M%S") + "-online")
    os.makedirs(run)
    room = None
    address = o.server
    if home:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:    # This computer's own address. Nothing is sent.
            s.connect(("192.0.2.1", 9)); address = s.getsockname()[0]
    elif not address.startswith("ws"):
        room = lines.Server(o.server, PORT)
        address = "ws://127.0.0.1:%d" % PORT
    failures, games, players = [], [], []
    seats = {}    # of the players who press nothing
    names = ["host"] + ["guest%d" % (i + 1) for i in range(o.guests)]
    if o.cheat or o.wild: o.leave = names[-1]
    playing, when = len(names), [w for w in o.watch.split(",") if w]
    names += ["watcher%d" % (i + 1) for i in range(len(when))]
    if o.freeze: o.leave = o.freeze
    if (o.crash or o.cut or o.lost) and not room: p.error("only the server that this starts can crash")
    wire = [lines.Line(PORT) for _ in names]
    for i, name in enumerate(names):
        if room: address = "ws://127.0.0.1:%d" % wire[i].port
        extra = {"FS_TEST_RELAY": address, "FS_TEST_ONLINE_TRACE": "1", "FS_TEST_SEATS": "1", "FS_TEST_INPUT": "%s/%s-game/input" % (run, name)}
        if home: del extra["FS_TEST_RELAY"]
        if i >= playing: extra["FS_TEST_ONLINE"] = "look:%s/code-%s" % (run, name)
        elif not o.menus: extra["FS_TEST_ONLINE"] = "%s:%s/code" % ("join" if i else "host", run)
        if o.arcade is not None: extra["FS_TEST_ONLINE_ARCADE"] = str(o.arcade) + (",%d" % o.game if o.game is not None else "")
        if o.cards is not None: extra["FS_TEST_ONLINE_CARDS"] = str(o.cards)
        if o.no_plan: extra["FS_TEST_NO_PLAN"] = "1"
        if o.card is not None: extra["FS_TEST_ONLINE_CARD"] = str(o.card)
        if o.auction is not None: extra["FS_TEST_ONLINE_AUCTION"] = str(o.auction)
        if o.drift is not None and i == (0 if o.host_drifts else len(names) - 1): extra["FS_TEST_ONLINE_DRIFT"] = str(o.drift)
        if o.cpu: extra["FS_TEST_CPU"] = "1"
        if o.seconds and not o.menus: extra["FS_TEST_ONLINE_SECONDS"] = str(o.seconds)
        if o.extra: extra["FS_TEST_ONLINE_EXTRA"] = o.extra
        if o.cheat and i == o.guests: extra["FS_TEST_ONLINE_CHEAT"] = "1"
        if o.wild and i == o.guests: extra["FS_TEST_ONLINE_WILD"] = "1"
        if o.repair: extra["FS_TEST_ONLINE_REPAIR_LEAVING"] = "1"
        games.append(Recomp(o.build + "/build", o.work + "/disc", "%s/%s-game" % (run, name), o.work + "/save", ":%d" % (200 + i), scale=0.25, extra=extra,
                            **({} if i else {"boards": o.boards, "mods": o.mods, "unlock": bool(o.boards), "chat": o.chat})))
        players.append(Player(games[i], "%s/%s" % (run, name), lambda text, name=name: print("%-6s%s" % (name, text))))
        if o.lost or o.leave: players[i].patience = 4    # The others wait for two minutes, and whoever is lost tries for five.
    def begun(): return all(getattr(g, "fds", None) and g.scene() == MATCH and g.mode() >= 0 for g in games[:playing])
    trouble = lines.Trouble(o.crash or o.every, room if o.crash else None, [wire[names.index(name)] for name in o.cut.split(",") if name], begun)
    if o.crash or o.cut: trouble.start()
    in_menu, room_made, gone = threading.Semaphore(0), threading.Event(), threading.Event()

    def watch(i, start):
        player, game = players[i], games[i]
        player.until(MAIN_MENU, "A", "the main menu", every=250)
        end = time.time() + 900
        def wait(until, what):
            while not until():
                if time.time() > end: raise Failure("stuck", what)
                if not game.alive(): raise Failure("crash", "the copy stopped")
                time.sleep(0.5)
        def turns(of): return min(p["turns"] for p in games[of].board()["players"]) if games[of].scene() == MATCH and games[of].mode() is not None else -1
        if start != "lobby": wait(lambda: games[0].alive() and turns(0) >= int(start), "the match never got to turn " + start)
        room = run + ("/code-watch" if o.menus and o.who else "/code")
        wait(lambda: os.path.exists(room) and os.path.getsize(room), "no room")
        if o.menus:
            Menus(game, player).click("Play Online", 60)
            with open(room) as f: code = f.read()
            if home: Menus(game, player).choose_server(address)
            Menus(game, player).join_room(code, watch=True)
        else: shutil.copy(run + "/code", "%s/code-%s" % (run, names[i]))
        if start == "lobby":
            time.sleep(3)
            in_menu.release()
        began = time.time()
        wait(lambda: turns(i) >= o.turns, "the watcher never saw the last turn")
        print("%s has seen %d turns, %d s after it joined" % (names[i], o.turns, time.time() - began))
        if o.stop and i == len(names) - 1:
            for _ in range(2): Menus(game, player).key("Escape")
            wait(lambda: game.scene() == MAIN_MENU, "the watcher never got back to the main menu")
            print("%s has stopped watching" % names[i])

    def play(i):
        player, game = players[i], games[i]
        try:
            game.start()
            player.to_title()
            if i >= playing: return watch(i, when[i - playing])
            if i == 0:
                player.until(MAIN_MENU, "A", "the main menu", every=250)
                if o.menus:
                    menus = Menus(game, player)
                    menus.click("Play Online", 60)
                    if home: menus.choose_server(None)
                    menus.make_room(run + "/code")
                    room_made.set()
                for _ in range(o.guests + when.count("lobby")): in_menu.acquire(timeout=300)
                if o.who == "ask":
                    for _ in range(when.count("lobby")): menus.click("Yes")
                if o.menus:
                    if "lobby" in when: menus.see("Watching")
                    menus.find("Choose the match")
                    menus.click("Choose the match")
                player.to_match(from_menu=True, first=None if o.menus else "DOWN",
                                choose_board=(lambda: find_board(game, player)) if o.boards else None)
            else:
                player.until(MAIN_MENU, "A", "the main menu", every=250)
                if o.menus:
                    menus = Menus(game, player)
                    menus.click("Play Online", 60)
                    if home: menus.choose_server(address)
                    if not room_made.wait(300): raise Failure("menu", "the host made no room")
                    with open(run + "/code") as f: menus.join_room(f.read())
                in_menu.release()
                end = time.time() + 600
                while game.scene() != MATCH or game.mode() != TURN_BEGINS:
                    if time.time() > end: raise Failure("stuck", "the guest never got into the match")
                    if game.scene() == MATCH: player.press("A", 30)    # The windows before the first turn.
                    else: player.frames(20)
                player.checkpoint("first-turn", settle=60)
            if o.in_arcade is not None and names[i] in (o.leave, o.lunch):
                modes = (0x7B, 0x7C) if o.in_arcade >= 0 else (4,)    # an arcade game, or the turn menu
                player.play_turns(9, until=lambda: game.mode() in modes and game._field(PROGRESS, 0x408) == own_seat(game))
                time.sleep(max(0, o.in_arcade))
                print("%s %s in mode %s" % (names[i], "leaves" if names[i] == o.leave else "is out for lunch", game.mode()))
                if names[i] == o.leave: return game.stop()
                ask(game, SEAT, 1 + own_seat(game) + 16)
                return wait_turns(game, o.turns)
            if names[i] == o.leave:
                open_now = buying if o.buying else walking
                player.play_turns(9 if o.walking or o.buying else 1, until=(lambda: open_now(game)) if o.walking or o.buying else None)
                if o.buying and (game.mode() != 11 or panel(game)[0] != 1): raise Failure("shop", "%s was never asked to buy a shop" % names[i])
                if o.cheat or o.wild: own_seat(game)    # still theirs, though they were removed
                if o.freeze: os.kill(game.p.pid, signal.SIGSTOP)
                else: game.stop()
                gone.set()
                return
            if names[i] == o.lost:
                player.play_turns(1)
                wire[i].cut()
            if i == 0 and o.pause: try_pauses(games)
            if o.concede == "all":
                player.play_turns(1)
                if i: time.sleep(5 * i)    # one after the other, the host first
                concede(game, i)
                end = time.time() + 300
                while not 117 <= game.mode() <= 118:
                    if time.time() > end: raise Failure("stuck", "the match goes on, though everybody conceded")
                    player.press("A", 30)
                time.sleep(15)    # long enough for a repair that nobody should ask for
                if game.mode() not in (117, 118, 181, -1): raise Failure("concede", "the match goes on in mode %d" % game.mode())
                return
            if o.say:
                quick = [step for key in ["T", str(i + 1)] * 4 + [str(i + 1)] * 3 for step in (*hands.key(key, 2), "wait 2")]
                Menus(game, player).do(*quick); time.sleep(15)    # three at once are allowed, and then one every 3 seconds
            if names[i] == o.concede:
                player.play_turns(1)
                concede(game, i)
            if names[i] == o.idle or o.cpu:
                own = own_seat(game) if o.throws else None
                wait_turns(game, o.turns, o.throws and (own, lambda: Menus(game, player).do(*hands.key("Return", 2))))
                seat = own_seat(game)    # still theirs, and not given to the computer for good
                def computer(): return game.u32(game.u32(0x8081727C) + 0x218 + seat * 0x84 + 0x54) == 1
                end = time.time() + 40
                while computer() != o.cpu and time.time() < end: time.sleep(0.5)    # until the next turn begins, if their time was up
                by_computer = computer()
                if by_computer != o.cpu: raise Failure("seat", "seat %d: the computer decides: %s" % (seat, by_computer))
                print("%s has seat %d" % (names[i], seat))
                seats[names[i]] = seat
                return
            if o.stops_in is not None and names[i] == "guest1":
                seat = own_seat(game)
                own = lambda *steps: game.mode() in steps and game._field(PROGRESS, 0x408) == seat
                def written():
                    with open("%s/%s-game/run.log" % (run, names[i]), errors="replace") as log: return log.read()
                late = "the time of seat %d is up" % seat
                for attempt in range(6):
                    # A venture card can go from step 28 to 48 by itself, and a press in 28 would still answer 48.
                    player.play_turns(9, until=lambda: own(o.stops_in, *((28,) if o.stops_in == 48 else ())))
                    since = time.time(); end = since + 2 * o.seconds + 60
                    while own(28, 39, 42):
                        if time.time() - since > 8: player.press("A", 30)    # this card only tells something
                        time.sleep(0.05)
                    while own(o.stops_in):
                        if time.time() > end: raise Failure("stuck", "the computer doesn't go on in step %d" % o.stops_in)
                        time.sleep(0.2)
                    _, asked, after = written().rpartition("Online: mode %d " % o.stops_in)
                    if asked and late in after: break
                else: raise Failure("time", "the time was never up in step %d" % o.stops_in)
                print("%s stopped in step %d, and the computer went on" % (names[i], o.stops_in))
            player.play_turns(o.turns, limit=(20000 if o.arcade is None else 40000) * o.turns)    # four races take 28000
            own_seat(game)    # and not the computer's
        except (Failure, RuntimeError) as e:
            failures.append("%s: %s" % (names[i], e))
            if game.alive():
                try: game.shot(os.path.join(player.folder, "failure.png"))
                except subprocess.CalledProcessError: pass

    def stop(*_):    # Stopped from outside: leave nothing running.
        for game in games:
            if hasattr(game, "p"): game.stop()
        if room: room.terminate()
        os._exit(1)
    signal.signal(signal.SIGTERM, stop)
    threads = [threading.Thread(target=play, args=(i,)) for i in range(len(names))]
    panels = [threading.Thread(target=watch_panel, args=(g, name, gone, failures), daemon=True) for g, name in zip(games, names) if o.buying and name != o.leave]
    for t in threads + panels: t.start()
    for t in threads: t.join()
    trouble.over.set()
    if not failures:
        def compare():
            boards = [g.board() for g, name in zip(games, names) if name not in (o.leave, o.lost) and not (o.stop and name == names[-1])]
            for b in boards: b.pop("map")    # a board from the host has another number where it is only borrowed
            return boards
        time.sleep(3)
        boards, end = compare(), time.time() + (120 if when else 0)
        while time.time() < end and any(b != boards[0] for b in boards):    # Whoever watches sees everything later.
            time.sleep(2)
            boards = compare()
        if any(b != boards[0] for b in boards): failures.append("the boards differ:\n" + "\n".join(map(str, boards)))
        cards = [taken_cards(g) for g, name in zip(games, names) if name not in (o.leave, o.lost) and not (o.stop and name == names[-1])]
        if o.cards is not None: print("venture cards: %s" % cards[0])
        if any(c != cards[0] for c in cards): failures.append("the venture cards differ: %s" % cards)
        if any(not 1 <= card <= 128 for card in cards[0].values()): failures.append("a venture card has no number: %s" % cards[0])
        if o.card is None and len(set(cards[0].values())) != len(cards[0]): failures.append("a venture card came twice: %s" % cards[0])
        if o.cards is not None and len(cards[0]) < 2: failures.append("hardly any venture cards were picked: %s" % cards[0])
    if o.freeze: os.kill(games[names.index(o.freeze)].p.pid, signal.SIGCONT)
    for game in games:
        if hasattr(game, "p"): game.stop()
    for t in panels if gone.is_set() else []: t.join()
    if room: room.terminate()
    repaired = refused = silent = again = bids = back = alone = 0
    for name in names:
        with open("%s/%s-game/run.log" % (run, name), errors="replace") as log:
            for line in log:
                if "back to the beginning" in line: repaired += 1
                if "asking for the match again" in line: again += 1
                if "You are back in the match" in line: back += 1
                if "The computer plays on for the others" in line: alone += 1
                if "a bid of" in line: bids += 1
                if "nothing heard from" in line or "host's connection was lost" in line: silent += 1
                if (o.cheat or o.wild) and "wasn't on offer" in line and name != o.leave:
                    refused += 1
                    continue
                if ("out of step" in line and o.drift is None) or "made no sense" in line or "wasn't on offer" in line: failures.append("%s: %s" % (name, line.strip()))
    if o.drift is not None and when:
        if again != 1: failures.append("the watcher asked for the match again %d times" % again)
    elif o.drift is not None and repaired != playing: failures.append("%d of %d copies went back to the beginning of the turn" % (repaired, len(names)))
    if trouble.count or o.lost:
        print("%d times trouble; players came back %d times, and watchers %d times" % (trouble.count, back, again))
        if trouble.count and back + again == 0: failures.append("nobody came back")
        expected = playing if o.lost == "host" else 1 if o.lost else 0    # Without the host, each goes on alone.
        if alone != expected: failures.append("%d were left alone, and not %d" % (alone, expected))
        if repaired: failures.append("%d copies went back to the beginning of a turn" % repaired)
    if o.concede == "all" and repaired: failures.append("a copy went back into the match that everybody had given up")
    if o.auction is not None and bids == 0: failures.append("nobody bid in an auction")
    if o.repair and repaired < len(names) - 1: failures.append("%d copies went back while the computer left the walk, and %d should have" % (repaired, len(names) - 1))
    if o.cheat and refused == 0: failures.append("the others took steps that the board doesn't allow")
    if o.say:
        for i, name in enumerate(names[:playing]):
            logs = []
            for each in names:
                with open("%s/%s-game/run.log" % (run, each), errors="replace") as log: logs.append(log.read())
            said = logs[i].count("quick chat: said %d" % i)
            print("%s said a phrase %d times" % (name, said))
            if said < 3: failures.append("%s: said a phrase %d times" % (name, said))
            if "quick chat: too fast" not in logs[i]: failures.append("%s: nothing was too fast" % name)
            for j, other in enumerate(names):
                got = logs[j].count("quick chat: phrase %d from" % i)
                if got != (said if i != j else 0): failures.append("%s got %d of %d phrases of %s" % (other, got, said, name))
    if o.idle and o.seconds and o.idle in seats:
        # Only the idle player's. On a slow computer the others can run out of time too, and whoever watches can see a turn twice.
        playing = [name for name in names if not name.startswith("watcher")]
        def count(text):
            counts = []
            for name in playing:
                with open("%s/%s-game/run.log" % (run, name), errors="replace") as log: counts.append(sum(text % seats[o.idle] in line for line in log))
            return counts
        up = count("Online: the time of seat %d is up")
        print("times that were up, as each copy saw it: %s" % up)
        if o.extra:
            used = count("Online: seat %d uses extra time")
            print("extra time used, as each copy saw it: %s" % used)
            seconds, every = map(int, o.extra.split(","))
            # In the first turn, and then whenever the player has it again. A turn that begins again gives it back.
            due = [1 + (turns - 1) // every for turns in (min(up), max(up) + 1)] if seconds else [0, 0]
            if max(used) - min(used) > 1 or not due[0] <= min(used) <= max(used) <= due[1] + (o.drift is not None): failures.append("extra time was used %s times instead of %s" % (used, due))
        if max(up) - min(up) > 1: failures.append("the copies don't agree on whose time was up")    # the last turn may not have ended everywhere
        if not o.turns - 1 <= min(up) <= max(up) <= o.turns + 1: failures.append("the time was up %d times in %d turns" % (max(up), o.turns))
    if o.wild and refused == 0: failures.append("the others took a number that no list has")
    if o.freeze and silent == 0: failures.append("nobody noticed that %s was gone" % o.freeze)
    print("\n".join(failures[:12]) or "All copies agree.")
    print(run)
    return 1 if failures else 0


sys.exit(main())
