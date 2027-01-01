"""Links that open the game, such as suit-yourself://join/ABC234. The system starts this program with one. See recomp/docs/invitations.md.

The link waits in a file in the player's folder until a game takes it: the one that runs already, or the one that is about to
start. Links come from strangers, so this program only looks at their form and never acts on what they say."""
import os
import re
import threading
import time

# Nothing that a file's name, a command or a text could trip over. What it means is for the game to find out.
FORM = re.compile(r"suit-yourself:/*([a-z]{1,16}/[a-z0-9-]{1,40})?/*", re.IGNORECASE)
DAMAGED = "suit-yourself://join"
TAKES = 1.5     # seconds in which a game that runs takes it; it looks three times a second
STARTING = 20   # a link that is this new and still there belongs to a game that is just starting


def _box(places):
    return places.user / "invitation.txt"


def _setup(places):
    return places.data / "setup.open"


def _age(path):
    """In seconds, or None without the file."""
    try:
        return abs(time.time() - path.stat().st_mtime)
    except OSError:
        return None


def _fresh(path):
    age = _age(path)
    return age is not None and age < STARTING


def leave(places, link):
    """Puts it where the next game finds it."""
    box = _box(places)
    box.parent.mkdir(parents=True, exist_ok=True)
    new = box.with_suffix(".new")
    new.write_text(link, "utf-8")
    for _ in range(10):
        try:
            os.replace(new, box)
            return
        except OSError:    # Windows, while a game reads the old one
            time.sleep(0.1)


def forget(places):
    try:
        _box(places).unlink(missing_ok=True)
    except OSError:
        pass    # The game ignores it in ten minutes anyway.


def deliver(places, link):
    """Gives a link to whatever is open. False: nothing is, so the caller starts the game or the setup, where it will be found."""
    link = link if FORM.fullmatch(link) else DAMAGED
    starting = _fresh(_box(places))
    try:
        leave(places, link)
    except OSError:
        return False    # The game can still start, which is better than nothing.
    if starting or _fresh(_setup(places)):
        return True
    end = time.monotonic() + TAKES
    while time.monotonic() < end:
        if not _box(places).exists():
            return True
        time.sleep(0.1)
    return False


class SetupOpen:
    """While the setup window is open, a link opens no second one. The link waits until the game
    starts."""
    def __init__(self, places):
        self.places = places
        self.over = threading.Event()
        self.thread = threading.Thread(target=self.beat, daemon=True)

    def beat(self):
        while True:
            try:
                _setup(self.places).parent.mkdir(parents=True, exist_ok=True)
                _setup(self.places).touch()
            except OSError:
                pass    # It only saves a second window.
            if self.over.wait(STARTING / 4):
                return

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.over.set()
        self.thread.join()
        try:
            _setup(self.places).unlink(missing_ok=True)
            # Getting the disc file can take an hour, and the game ignores a link that is older than ten minutes.
            if _box(self.places).exists():
                _box(self.places).touch()
        except OSError:
            pass
