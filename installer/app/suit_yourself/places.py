"""Where things are: what the installer brought (never written to) and the player's own folder."""
import json
import os
import sys
from pathlib import Path

WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"
NAME = "Suit Yourself"


def kit_folder():
    return Path(os.environ.get("SUIT_YOURSELF_KIT") or Path(__file__).resolve().parents[2] / "kit")


def data_folder():
    chosen = os.environ.get("SUIT_YOURSELF_DATA")
    if chosen:
        return Path(chosen).absolute()
    if WINDOWS:
        return Path(os.environ["LOCALAPPDATA"]) / NAME
    if MAC:
        return Path.home() / "Library/Application Support" / NAME
    return Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "suit-yourself"


class Places:
    def __init__(self, kit=None, data=None):
        self.kit = Path(kit or kit_folder())
        self.data = Path(data or data_folder())
        self.disc = self.data / "disc"            # the files of the player's disc
        self.work = self.data / "work"            # what is made from them; can be deleted at any time
        self.game = self.data / "game"            # the finished game
        self.user = self.data / "UserData"        # saves, settings, boards, mods
        self.log = self.data / "setup.log"
        self.state = self.data / "setup.json"
        self.recipe = json.loads((self.kit / "kit.json").read_text("utf-8"))

    def program(self, name):
        return self.kit / "tools" / (name + (".exe" if WINDOWS else ""))

    @property
    def game_program(self):
        return self.game / ("WiiCompiled.exe" if WINDOWS else "WiiCompiled")

    def read_state(self):
        try:
            return json.loads(self.state.read_text("utf-8"))
        except (OSError, ValueError):
            return {}

    def write_state(self, **changes):
        state = {**self.read_state(), **changes}
        new = self.state.with_suffix(".new")
        new.write_text(json.dumps(state, indent=1), "utf-8")
        os.replace(new, self.state)

    def has_disc(self):
        return bool(self.read_state().get("disc")) and (self.disc / "sys/main.dol").is_file()

    def is_ready(self):
        """Is the finished game there, and made by this version of the installer?"""
        return self.read_state().get("built") == self.recipe["id"] and self.game_program.is_file()
