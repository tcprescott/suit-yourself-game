#!/usr/bin/env python3
"""run.py REF [--work DIR] [--turns N] [--opening]: build a version of the recomp, play it, and report what broke.

REF is a commit, a branch, or several joined with + to test them merged (origin/main+origin/some-fix).
The report is WORK/runs/<time>-<commit>/report.md, with report.json beside it. Exit code 0 means no new failures,
1 means something new broke, 2 means the loop itself could not run."""
import argparse
import datetime
import glob
import json
import os
import re
import shutil
import subprocess
import sys

sys.stdout.reconfigure(line_buffering=True)
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "dolphin"))
import logscan  # noqa: E402
import matchlog  # noqa: E402
from compare import compare  # noqa: E402
from glitch import corner_copy  # noqa: E402
from games import Original, Recomp  # noqa: E402
from play import Failure, Player  # noqa: E402

# Screens whose picture is compared with the original, and the most of the picture that may differ, in percent.
PICTURES = json.load(open(os.path.join(HERE, "pictures.json")))
COPY = 0.8  # a clean picture scores 0.7 at most, and a real leftover copy scored 0.98
KNOWN = json.load(open(os.path.join(HERE, "known.json")))


def play(game, folder, turns, opening=False):
    """Run the route; returns (checkpoints, failure or None)."""
    player, failure = Player(game, folder), None
    try:
        game.start()
        if opening:
            player.opening()
        else:
            player.to_title()
            player.to_match()
            if turns: player.play_turns(turns)
    except Failure as e:
        failure = dict(kind=e.kind, after=player.at, text=str(e))
        if game.alive():
            try: game.shot(os.path.join(folder, "failure.png"))
            except subprocess.CalledProcessError: pass
    except RuntimeError as e:
        failure = dict(kind="stopped", after="startup", text=str(e))
    finally:
        if hasattr(game, "p"): game.stop()
    return player.checkpoints, failure


def reference(work):
    """The original never changes, so it is played once and kept."""
    folder = os.path.join(work, "reference")
    done = os.path.join(folder, "checkpoints.json")
    if not os.path.exists(done):
        print("playing the original in Dolphin (once; about 15 minutes)")
        shutil.rmtree(folder, ignore_errors=True)
        user = folder + "-dolphin"
        shutil.rmtree(user, ignore_errors=True)
        game = Original(work + "/dolphin/dolphin/dolphin-emu-nogui", work + "/game.rvz", user, work + "/save", ":41")
        points, failure = play(game, folder, 0)
        if failure: sys.exit("the original did not finish the route: %s" % failure)
        json.dump(points, open(done, "w"))
    return folder, {p["name"]: p for p in json.load(open(done))}


def check(run, points, failure, log, original):
    """Turn one run into a list of failures, each with a name that stays the same from run to run."""
    folder, wanted = original
    found, pictures = [], []
    if failure:
        found.append(dict(name="%s after %s" % (failure["kind"], failure["after"]), detail=failure["text"], picture="failure.png"))
    for error in logscan.scan(log):
        found.append(dict(name="log: " + error["kind"], detail="%d times, first at line %d: %s" % (error["count"], error["first"], error["example"])))
    for path in glob.glob(run + "/game/WiiCompiled/match-logs/*.jsonl"):
        problems, _ = matchlog.check(path)
        if problems: found.append(dict(name="match log does not add up", detail="%d problems, first: %s" % (len(problems), problems[0])))
    copies = [(s, n) for s, n in ((corner_copy(p), os.path.basename(p)) for p in
              sorted(glob.glob(run + "/pictures/*.png") + glob.glob(run + "/game/shots/*.png"))) if s > COPY]
    if copies:
        found.append(dict(name="leftover copy in the corner", detail="%d pictures, starting with %s" % (len(copies), copies[0][1]), picture=max(copies)[1]))
    for p in points:
        name, ref = p["name"], wanted.get(p["name"])
        if not ref: continue
        if name in PICTURES:
            out = os.path.join(run, "pictures", name + "-compared.png")
            r = compare(os.path.join(folder, name + ".png"), os.path.join(run, "pictures", name + ".png"), out)
            pictures.append(dict(name=name, limit=PICTURES[name], **r))
            if r["off_pct"] > PICTURES[name]:
                found.append(dict(name="picture: " + name, detail="%.1f%% of the picture differs from the original (limit %.1f%%)" % (r["off_pct"], PICTURES[name]), picture=os.path.basename(out)))
        if "squares" in p and p["squares"] != ref["squares"]:
            off = [(i, b, a) for i, (a, b) in enumerate(zip(bytes.fromhex(p["squares"]), bytes.fromhex(ref["squares"]))) if a != b]
            found.append(dict(name="board data at the first turn", detail="%d bytes of the squares and districts differ from the original: %s" %
                              (len(off), ", ".join("+0x%X is %02X, not %02X" % (i, now, was) for i, was, now in off[:16]))))
        if "board" in p:
            for key in ("map", "target", "squares", "districts"):
                if p["board"][key] != ref["board"][key]:
                    found.append(dict(name="board setting: " + key, detail="%s, but %s in the original" % (p["board"][key], ref["board"][key])))
            cash = [sorted(x["cash"] for x in b["players"]) for b in (p["board"], ref["board"])]
            if cash[0] != cash[1]: found.append(dict(name="starting cash", detail="%s, but %s in the original" % tuple(cash)))
    for f in found:
        f["known"] = next((k["note"] for k in KNOWN if re.search(k["name"], f["name"])), None)
    return found, pictures


def report(run, ref, sha, points, found, pictures, waits):
    new = [f for f in found if not f["known"]]
    head = "%d new failure%s" % (len(new), "" if len(new) == 1 else "s") if new else "No new failures"
    lines = ["# %s in %s (%s)" % (head, ref, sha), "", "Got as far as: **%s**." % (points[-1]["name"] if points else "startup"), ""]
    for title, part in (("New", new), ("Already known", [f for f in found if f["known"]])):
        if part: lines += ["## " + title, ""]
        for f in part:
            lines += ["- **%s**: %s%s%s" % (f["name"], f["detail"], " Picture: `pictures/%s`." % f["picture"] if f.get("picture") else "",
                                            " (%s)" % f["known"] if f["known"] else "")]
        if part: lines.append("")
    lines += ["## Checkpoints", "", "| Checkpoint | Seconds | Frame |", "| --- | --- | --- |"]
    lines += ["| %s | %s | %d |" % (p["name"], p["seconds"], p["frame"]) for p in points] + [""]
    if pictures:
        lines += ["## Pictures against the original", "", "| Screen | Differs | Limit |", "| --- | --- | --- |"]
        lines += ["| %s | %.1f%% | %.1f%% |" % (p["name"], p["off_pct"], p["limit"]) for p in pictures] + [""]
    lines += ["Shader pauses logged: %d, longest %.0f ms." % (len(waits), max(waits or [0]))]
    open(run + "/report.md", "w").write("\n".join(lines) + "\n")
    json.dump(dict(ref=ref, commit=sha, failures=found, checkpoints=[{k: v for k, v in p.items() if k != "squares"} for p in points],
                   pictures=pictures, shader_waits_ms=waits), open(run + "/report.json", "w"), indent=1)
    return new


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("ref"); a.add_argument("--work", default=os.path.expanduser("~/testloop"))
    a.add_argument("--turns", type=int, default=2, help="turns each player takes (default 2)")
    a.add_argument("--baseline", default="baseline-unmodified", metavar="REF",
                   help="version to blame old failures on (default: the tag baseline-unmodified; empty for none)")
    a.add_argument("--opening", action="store_true", help="only play the opening, and look for leftover copies of the picture")
    a.add_argument("--skip-shaders", action="store_true", help="run with skip_unready_pipelines = true")
    a.add_argument("--mods", metavar="FOLDER", help="play with the mods in this folder")
    a.add_argument("--boards", metavar="FOLDER", help="have the custom boards in this folder in the list, one folder each")
    o = a.parse_args()
    work = os.path.abspath(o.work)
    original = (None, {}) if o.opening else reference(work)
    run, sha, points, found, pictures, waits = one(o.ref, o, work, original)
    base = o.baseline and commit(o.baseline)
    if o.baseline and not base: print("%s is not in this checkout, so failures are not compared with it" % o.baseline)
    if base and not sha.startswith(base) and any(not f["known"] for f in found):
        same = in_baseline(o, work, original, base)
        for f in found:
            if not f["known"] and f["name"] in same: f["known"] = "also in " + o.baseline
    new = report(run, o.ref, sha, points, found, pictures, waits)
    print(open(run + "/report.md").read() + "\n" + run + "/report.md")
    sys.exit(1 if new else 0)


def commit(ref):
    r = subprocess.run(["git", "-C", HERE, "rev-parse", "--verify", "-q", "--short=10", ref + "^{commit}"], stdout=subprocess.PIPE, text=True)
    return r.stdout.strip()


def one(ref, o, work, original):
    """Build and play one version."""
    built = subprocess.run([HERE + "/build.sh", ref, work], stdout=subprocess.PIPE, text=True)
    print(built.stdout.strip())
    if built.returncode: sys.exit(2)
    build = built.stdout.strip().splitlines()[-1]
    sha = os.path.basename(build)
    run = os.path.join(work, "runs", datetime.datetime.now().strftime("%Y%m%d-%H%M%S-") + sha)
    os.makedirs(run)
    game = Recomp(build + "/build", work + "/disc", run + "/game", work + "/save", ":%d" % (100 + os.getpid() % 900), skip_shaders=o.skip_shaders, mods=o.mods, boards=o.boards)
    points, failure = play(game, run + "/pictures", o.turns, o.opening)
    log = run + "/game/run.log"
    found, pictures = check(run, points, failure, log, original)
    return run, sha, points, found, pictures, logscan.shader_waits(log)


def in_baseline(o, work, original, base):
    """The names of the failures the baseline has with the same settings. It is played once for each and kept."""
    kept = os.path.join(work, "baseline-%s-%s%s.json" % (base, "opening" if o.opening else "%d-turns" % o.turns, "-skip" if o.skip_shaders else ""))
    if not os.path.exists(kept):
        print("something broke, so checking whether %s has it too" % o.baseline)
        run, sha, points, found, pictures, waits = one(o.baseline, o, work, original)
        report(run, o.baseline, sha, points, found, pictures, waits)
        json.dump([f["name"] for f in found], open(kept, "w"))
    return json.load(open(kept))


if __name__ == "__main__":
    main()
