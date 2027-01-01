#!/usr/bin/env python3
"""report.py REPORT FOLDER

Takes the match out of a problem report (recomp/docs/problem-reports.md), so that it can be played again. FOLDER is the
"match-logs" folder beside Config.toml: the match is then under Tools > Match log in the game. FS_TEST_REPLAY takes
the .jsonl file directly.
"""
import argparse
import json
import re
import sys
from pathlib import Path


def sections(text):
    """The parts of a report by title. What the player wrote comes first, so the last part of a name counts."""
    parts = re.split(r"^==== (.+) ====$\n?", text, flags=re.M)
    return dict(zip(parts[1::2], parts[2::2]))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report", type=Path)
    parser.add_argument("folder", type=Path)
    options = parser.parse_args()
    parts = sections(options.report.read_text(encoding="utf-8", errors="replace"))
    lines = [line for line in parts.get("Match, to play again", "").splitlines() if line.startswith("{")]
    if not lines:
        sys.exit("this report has no match that can be played again")
    start = json.loads(lines[0])
    if not start.get("from_the_beginning"):
        print("the log of this match began in the middle, so the game will not play it")
    # The game shows the file's name. A report comes from a stranger, so nothing of it goes into the name but its letters.
    name = re.sub(r"[^A-Za-z0-9 -]", "", options.report.stem)[:80] or "report"
    options.folder.mkdir(parents=True, exist_ok=True)
    path = options.folder / f"{name}.jsonl"
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    (options.folder / f"{name}.txt").write_text(parts.get("Match", ""), encoding="utf-8")
    print(path)


if __name__ == "__main__":
    main()
