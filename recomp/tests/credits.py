#!/usr/bin/env python3
"""Checks that the README's credits and the game's About screen name the same pages."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
# Links in the README that only say more about a line that is there already.
MORE = {"https://github.com/patchzyy/Wiicompiled#readme", "https://github.com/FortuneStreetModding/fortunestreetmodding.github.io"}

credits = re.search(r"^## Credits$(.*?)^## ", (ROOT / "README.md").read_text("utf-8"), re.M | re.S).group(1)
readme = set(re.findall(r"\]\((https://[^)]+)\)", credits)) - MORE
game = set(re.findall(r'"(https://[^"]+)"', (ROOT / "recomp/runtime/src/hle/fs_own_about.cpp").read_text("utf-8")))
for page in sorted(readme - game):
    print("Only in the README:", page)
for page in sorted(game - readme):
    print("Only in the game (fs_own_about.cpp):", page)
if readme != game or not game:
    sys.exit(1)
print(f"Both name the same {len(game)} pages.")
