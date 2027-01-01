"""The player's settings for the first start, and starting the game."""
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from .places import WINDOWS


def settings(places):
    """Tells the game where its disc and saves are. Settings that are there already stay as they are."""
    user = places.user
    (user / "Wii").mkdir(parents=True, exist_ok=True)
    # With this file in a folder above it, the game keeps everything of the player in UserData there.
    (places.data / "portable.txt").touch()
    for font in (places.kit / "fonts").glob("*.bin"):
        shutil.copyfile(font, user / font.name)
    config = user / "Config.toml"
    if not config.exists():
        # JSON's quoting is also right for TOML.
        config.write_text("[video]\nwidescreen = true\nforce_aspect = true\nshow_fps = false\n\n[paths]\n"
                          f"dvd_root = {json.dumps(places.disc.as_posix(), ensure_ascii=False)}\n"
                          f"nand_root = {json.dumps((user / 'Wii').as_posix(), ensure_ascii=False)}\n", "utf-8")


def menu_entry(places):
    """Linux: puts the program among the others in the menu, where the downloaded file is now."""
    program = os.environ.get("APPIMAGE")
    if not program:
        return
    share = places.data.parent
    icon = share / "icons/hicolor/256x256/apps/suit-yourself.png"
    icon.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(places.kit / "icon.png", icon)
    quoted = re.sub(r'(["`$\\\\])', r"\\\1", program).replace("%", "%%")
    entry = share / "applications/suit-yourself.desktop"
    entry.parent.mkdir(parents=True, exist_ok=True)
    written = ("[Desktop Entry]\nType=Application\nName=Suit Yourself\nCategories=Game;\nIcon=suit-yourself\n"
               f'Exec="{quoted}" --link %u\nMimeType=x-scheme-handler/suit-yourself;\n')
    if entry.is_file() and entry.read_text("utf-8") == written:
        return
    entry.write_text(written, "utf-8")
    # Most desktops notice the file by themselves. These make sure of it.
    for command in (["update-desktop-database", "-q", entry.parent], ["xdg-mime", "default", entry.name, "x-scheme-handler/suit-yourself"]):
        try:
            subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            pass


# A game that is gone this soon, in seconds, didn't start properly. Nobody closes it that fast.
SOON = 8


def start(places, arguments=()):
    settings(places)
    command = [str(places.game_program), *arguments]
    if WINDOWS:
        game = subprocess.Popen(command, cwd=places.game, close_fds=True)
        try:
            game.wait(SOON)
        except subprocess.TimeoutExpired:
            return
        stopped(places, arguments)
    else:
        menu_entry(places)
        # Another process watches this one, which is about to become the game. It keeps the open files, because the Linux
        # package stays readable only as long as somebody has them.
        program = Path(__file__).resolve().parents[1] / "start.py"
        subprocess.Popen([sys.executable, "-I", "-B", program, "--watch", str(os.getpid()), "--", *arguments], close_fds=False)
        os.chdir(places.game)
        os.execv(command[0], command)    # becomes the game, so its window belongs to the icon that was clicked


def watch(places, process, arguments):
    end = time.monotonic() + SOON
    while time.monotonic() < end:
        if os.getppid() != process:
            stopped(places, arguments)
            return
        time.sleep(0.2)


def stopped(places, arguments):
    """Tells the player that the game didn't start, instead of leaving them with nothing."""
    from .window import Window
    logs = sorted(places.user.glob("Logs/*/console.log"), key=lambda path: path.stat().st_mtime)
    if Window(places).stopped(logs[-1] if logs else places.log):
        start(places, arguments)
