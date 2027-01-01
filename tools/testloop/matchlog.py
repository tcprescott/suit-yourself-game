#!/usr/bin/env python3
"""matchlog.py LOG.jsonl: add up a match log again and say what does not fit.

Prints what the log holds and any problems. Exit code 1 means there were some."""
import collections
import json
import sys


def key(change):
    """What a change is about: a player's cash, a square's owner, a district's stock price and so on."""
    return tuple((k, change[k]) for k in ("player", "square", "district") if k in change) + (change["what"],)


def check(path):
    """(problems, how many of each event)"""
    problems, counts, state, start = [], collections.Counter(), {}, None
    with open(path, encoding="utf-8") as f:
        for number, line in enumerate(f, 1):
            try:
                event = json.loads(line)
            except ValueError:
                problems.append("line %d is not JSON" % number)
                continue
            name = event["event"]
            counts[name] += 1
            if number == 1:
                if name != "start": return ["the log does not begin with the start of a match"], counts
                start = event
                for i, square in enumerate(event["squares"]):
                    for what in ("owner", "value", "price"):
                        if what in square: state[(("square", i), what)] = square[what]
            # What an event changes has to begin where the last one left it.
            for c in event.get("changes", []):
                k = key(c)
                if k in state and state[k] != c["from"]:
                    problems.append("line %d: %s was %s, but the log had left it at %s" % (number, k, c["from"], state[k]))
                state[k] = c["to"]
            for p in event.get("standings", []):
                for what in ("cash", "level"):
                    k, now = (("player", p["player"]), what), p[what] - (what == "level")
                    if state.setdefault(k, now) != now:
                        problems.append("line %d: player %d has %s %d, but the log adds up to %d" % (number, p["player"], what, now, state[k]))
                        state[k] = now
            if name == "salary" and event["mods"] and not any(m["on"] for m in start["mods"]):
                problems.append("line %d: %d of the salary is not explained, and no mod is on" % (number, event["mods"]))
    return problems, counts


if __name__ == "__main__":
    found, events = check(sys.argv[1])
    print(", ".join("%s: %d" % e for e in events.most_common()))
    print("\n".join(found) or "Everything adds up.")
    sys.exit(1 if found else 0)
