"""The player's disc file: is it the right game, is it whole, and its files."""
import hashlib
import re
import shutil

from .run import Problem

FORMATS = ("iso", "rvz", "wbfs", "wia", "gcz", "ciso", "gcm", "nfs", "tgc")
GAME = "ST7E01"
# The two files of the disc that the game's program comes from.
SHA1 = {"sys/main.dol": "6c7ed3015c1aed62686d09cc068e57789cfbecd0",
        "files/main.sel": "2af5ba0b2fc9b5f5cf0263c4c5ee5ae1cd15365f"}
FILES_ON_DISC = 2525

# The fourth letter of a game ID says where it was sold.
SAME_GAME = {
    "P": "This is Boom Street, the European version of the game. Suit Yourself needs the American version, Fortune Street.",
    "J": "This is Itadaki Street Wii, the Japanese version of the game. "
         "Suit Yourself needs the American version, Fortune Street.",
}
DAMAGED = ("This is Fortune Street, but the file is damaged or incomplete. Copy it again, or make it again from your disc, "
           "and then choose the new file.")


def read_info(text):
    """The game ID and revision from what `nodtool info` prints."""
    game = re.search(r"^Game ID: (\w+)", text, re.M)
    revision = re.search(r"^Disc \d+, Revision (\d+)", text, re.M)
    title = re.search(r"^Title: (.+)", text, re.M)
    return (game and game[1], int(revision[1]) if revision else 0, title[1].strip() if title else "")


def explain(game, revision, title):
    """Why this disc can't be used, or None when it can."""
    if game == GAME:
        return None if revision == 0 else (
            f"This is Fortune Street, but a different edition of the disc (revision {revision}). "
            "Suit Yourself only knows the first one (revision 0).")
    if game and game.startswith("ST7") and game[3:4] in SAME_GAME:
        return SAME_GAME[game[3]]
    if game and game.startswith("ST7"):
        return ("This is a changed version of Fortune Street, such as Custom Street World Tour. "
                "Suit Yourself needs a copy of the original American disc.")
    return f"This is a different game: {title or game}. Suit Yourself needs Fortune Street, the American version."


def check(places, run, path):
    """Raises Problem unless the file is a copy of the American disc."""
    if not path.is_file():
        raise Problem("That file isn't there any more. Choose it again.")
    code, lines = run([places.program("nodtool"), "--no-color", "info", path])
    text = "\n".join(lines)
    if code:
        if "end of file" in text:
            raise Problem("This file is incomplete: its end is missing. Copy it again, and then choose the new file.")
        if "Unknown disc format" in text:
            raise Problem("This is not a copy of a Wii disc. Choose the ISO, RVZ or WBFS file of Fortune Street.")
        raise Problem("This file can't be read as a Wii disc. It may be damaged. Choose the ISO, RVZ or WBFS file of Fortune Street.")
    game, revision, title = read_info(text)
    problem = explain(game, revision, title)
    if problem:
        raise Problem(problem)


def extract(places, run, path, progress):
    """Copies the disc's files to the player's folder, checking every byte against the disc's own checksums."""
    new = places.data / "disc.new"
    shutil.rmtree(new, ignore_errors=True)
    done = 0

    def line(text):
        nonlocal done
        if text.startswith("Extracting"):
            done += 1
            progress(min(done / FILES_ON_DISC, 1), count=f"{done:,} files")

    code, lines = run([places.program("nodtool"), "--no-color", "extract", "--validate", path, new], line=line)
    if code:
        shutil.rmtree(new, ignore_errors=True)
        text = "\n".join(lines).lower()
        if "no space" in text or "not enough space" in text or "disk full" in text:
            raise Problem("There is not enough free space on this computer. Suit Yourself needs about 3 GB.")
        if "permission denied" in text or "access is denied" in text:
            raise Problem("The files could not be written. Another program, such as a virus scanner, may be blocking it.")
        raise Problem(DAMAGED)
    for name, right in SHA1.items():
        if hashlib.sha1((new / name).read_bytes()).hexdigest() != right:
            shutil.rmtree(new, ignore_errors=True)
            raise Problem("This is Fortune Street, but someone changed its program. "
                          "Suit Yourself needs a copy of the original American disc.")
    shutil.rmtree(places.disc, ignore_errors=True)
    new.rename(places.disc)
    places.write_state(disc=GAME)
