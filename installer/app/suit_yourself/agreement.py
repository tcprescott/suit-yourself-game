"""The online agreement, which the setup window offers and the game asks for later (recomp/docs/privacy.md)."""
import os
import re
import tomllib

from .game import settings

# The number of the agreement with these words: kAgreement in recomp/runtime/src/hle/fs_privacy.cpp, which has them too.
NUMBER = 3
POLICY = "https://online.suit-yourself.synack.live/privacy"
TITLE = "Do you want to play online?"
TEXT = ("Then please read this agreement. It is for people of 13 and older.\n\n"
        "Our server sees your network address, and it passes your name and your moves on to the others in your room and to "
        "anyone the host lets watch. Names and moves aren't recorded today. If that changes, the game asks you first. We count "
        "matches: how many players and how long. Whoever runs the server could technically read what passes through it.\n\n"
        "Rooms are private unless the host makes them public. Everyone with the game can see a public room's title, description "
        "and players' names.\n\n"
        "Once a day, the game asks GitHub for a new version. GitHub sees your network address. You can turn that off under "
        "Updates in the game.\n\n"
        "Everything else works without it. You can change your answer in the game at any time.")


def answered(places):
    """Is there an answer from before? Then nobody is asked here; the game asks again when the agreement is a new one."""
    try:
        return "agreement" in tomllib.loads((places.user / "Config.toml").read_text("utf-8")).get("online", {})
    except (OSError, ValueError, AttributeError):
        return False


def save(places, accepted):
    """Puts the answer into the game's settings and leaves the rest of them alone."""
    settings(places)
    config = places.user / "Config.toml"
    text = config.read_text("utf-8")
    line = f"agreement = {NUMBER if accepted else 0}\n"
    # A second [online] would make the file invalid. This is only called when that part has no answer yet.
    new, found = re.subn(r"(?m)^[ \t]*\[online\][^\n]*(\n|\Z)", lambda part: part[0].rstrip("\n") + "\n" + line, text, count=1)
    if not found:
        new = text.rstrip("\n") + "\n\n[online]\n" + line
    try:
        tomllib.loads(new)
    except ValueError:
        return    # an unusual or broken file. The game asks instead.
    fresh = config.with_suffix(".new")
    fresh.write_text(new, "utf-8")
    os.replace(fresh, config)
