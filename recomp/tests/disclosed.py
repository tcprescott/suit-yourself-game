#!/usr/bin/env python3
"""Reminds a pull request to say what players notice, compared to the original game.

It passes when recomp/docs/changes.md is changed too, or the description says "Nothing changes for players".
Usage: BODY=DESCRIPTION disclosed.py CHANGED-FILE...
"""
import os
import re
import sys

LIST = "recomp/docs/changes.md"
# What ends up in the game or on the phones. Tests and notes beside it don't.
GAME = re.compile(r"(recomp/(runtime|patches|icon)|libs|relay/public)/")
BESIDE = re.compile(r"(^|/)tests?/|\.md$")


def problem(files, body):
    if LIST in files or not any(GAME.match(f) and not BESIDE.search(f) for f in files):
        return None
    said = re.sub(r"<!--.*?(-->|\Z)", "", body, flags=re.S)    # the template's own hint doesn't count
    if re.search(r"nothing\s+changes\s+for\s+players", said, re.I):
        return None
    return (f"Players should know what differs from the original game. Add what they notice to {LIST}, "
            'or write "Nothing changes for players" in the description of the pull request.')


if __name__ == "__main__":
    found = problem(sys.argv[1:], os.environ.get("BODY", ""))
    if found:
        sys.exit(f"::error title=What do players notice?::{found}")
    print("Said what players notice, or nothing of the game changes.")
