#!/usr/bin/env python3
"""saving.py FOLDER [SCENARIO...] [--work DIR] [--display :71]: how the game saves, and what is left if it is killed halfway.

FOLDER is what build.sh printed. All scenarios run when none is named; each starts its own games:
  new        the first start, without a save: makes the three files, asks nothing and shows no window
  save       "Save and quit" in the main menu: writes the save without the window, and in under a second
  killed     the same, killed while the new save is written; the next start has the old one
  killed-new the first start, killed as soon as there is a user.dat; the next start works
Give each its own --display to run them side by side. Each takes one to two minutes. Exit code 1 when one failed."""
import argparse
import os
import shutil
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "recomp", "tools")]
import games  # noqa: E402
import play  # noqa: E402

ACCESS = 0x80817F1C    # the SaveLoad::NowSaving::cAccess at work, or 0
JOB, WINDOW, ICON = 0x30, 0x44, 0x60
SAVE = 1               # the job that writes; the others load
TITLE = "title/00010000/53543745/data"
RUNNING = "title/00010004/53543745/data"    # where the game that runs keeps it
FILES = ("system.dat", "user.dat", "banner.bin")
NEVER = ("Power Button", "damaged", "corrupt", "Create a save", "SYSTEM_MSG")


class Run:
    def __init__(self, o, name, save):
        self.folder = os.path.join(o.work, "runs", name)
        shutil.rmtree(self.folder, ignore_errors=True)
        self.g = games.Recomp(o.folder + "/build", o.work + "/disc", self.folder, save, o.display, scale=0.5)
        self.jobs, self.killed = [], False
        self.data = self.folder + "/nand/" + RUNNING

    def __enter__(self):
        self.g.start()
        self.p = play.Player(self.g, self.folder + "/pictures", lambda text: None)
        threading.Thread(target=self.watch, daemon=True).start()
        return self

    def __exit__(self, *_):
        self.g.stop()
        self.g.xvfb.wait()    # the next game may want the same display

    def watch(self):
        """Notes each time of loading or saving: how long it took, and whether a window or the icon showed."""
        last, job = 0, None
        while self.g.alive():
            now = self.g.u32(ACCESS)
            if now and now != last:
                job = dict(job=self.g.u32(now + JOB), start=time.time(), window=False, icon=False, seconds=None)
                self.jobs.append(job)
            if now:
                job["window"] |= self.g.u32(now + WINDOW) != 0
                job["icon"] |= self.g.u32(now + ICON) != 0
            elif last: job["seconds"] = time.time() - job["start"]
            last = now
            time.sleep(0.001)

    def kill_when(self, there):
        """Kills the game, without a chance to finish anything, as soon as there() is true."""
        def wait():
            while self.g.alive() and not there(): pass
            if self.g.alive():
                self.g.p.kill()
                self.g.p.wait()
                self.killed = True
        threading.Thread(target=wait, daemon=True).start()

    def user(self):
        with open(self.data + "/user.dat", "rb") as f: return f.read()

    def words(self, *some):
        with open(self.folder + "/state", encoding="utf-8") as f: text = f.read()
        return [w for w in some if w in text]

    def saved_games(self):
        self.p.to_title()
        self.p.until(play.SAVES, "A", "the saved games")
        end = self.g.frame() + 2000    # its words come once it has loaded, later on a busy computer
        while not self.words("Choose a Saved Game") and self.g.frame() < end: self.p.frames(20)
        self.p.frames(200)

    def save_and_quit(self):
        self.p.until(play.RULES, "A", "the choice of rules")
        self.p.until(play.MAIN_MENU, "A", "the main menu", every=250)
        self.p.frames(330)
        for button in ("UP", "RIGHT", "RIGHT", "RIGHT", "RIGHT"): self.p.press(button)
        end = self.g.frame() + 1500
        while not self.killed and not any(j["job"] == SAVE for j in self.jobs):
            if self.g.frame() > end: raise play.Failure("stuck", "it never saved")
            self.p.press("A", 100)


def expect(good, what):
    print("  %s %s" % ("ok    " if good else "FAILED", what), flush=True)
    return bool(good)


def save_from(run, folder):
    """The save that a run left, as the next one takes it."""
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(run.folder + "/nand", folder + "/Wii")
    shutil.rmtree(folder + "/Wii/" + TITLE)
    shutil.copytree(run.data, folder + "/Wii/" + TITLE)
    return folder


def no_save(o, name):
    folder = os.path.join(o.work, "runs", name + "-start")
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(o.work + "/save/Wii", folder + "/Wii")
    for file in FILES: os.remove(folder + "/Wii/" + TITLE + "/" + file)
    return folder


def new(o):
    with Run(o, "saving-new", no_save(o, "saving-new")) as run:
        run.saved_games()
        return all([expect(all(os.path.getsize(run.data + "/" + f) for f in FILES), "made its three files"),
                    expect(not run.words(*NEVER), "showed no message: %s" % run.words(*NEVER)),
                    expect(not any(j["window"] for j in run.jobs), "opened no window")])


def save(o):
    with Run(o, "saving-save", o.work + "/save") as run:
        run.saved_games()
        before = run.user()
        run.save_and_quit()
        run.p.frames(300)
        job = next(j for j in run.jobs if j["job"] == SAVE)
        print("  took %s seconds" % (job["seconds"] and round(job["seconds"], 3)))
        return all([expect(job["seconds"] and job["seconds"] < 1, "saved in under a second"),
                    expect(run.user() != before and len(run.user()) == len(before), "wrote the new save"),
                    expect(not job["window"] and not job["icon"] and not run.words(*NEVER), "showed nothing"),
                    expect(run.g.alive(), "the game went on")])


def next_start(o, name, run, words):
    with Run(o, name + "-next", save_from(run, os.path.join(o.work, "runs", name + "-left"))) as after:
        after.saved_games()
        return all([expect(not after.words(*NEVER), "the next start has nothing to say: %s" % after.words(*NEVER)),
                    expect(len(after.words(*words)) == len(words), "it shows the saved games")])


def killed(o):
    with Run(o, "saving-killed", o.work + "/save") as run:
        run.saved_games()
        before = run.user()
        run.kill_when(lambda: os.path.exists(run.data + "/user.dat.nandsafe.tmp"))
        try: run.save_and_quit()
        except (play.Failure, OSError): pass
        time.sleep(1)
        good = [expect(run.killed, "killed while it wrote"), expect(run.user() == before, "the old save is untouched"),
                expect(os.path.exists(run.data + "/user.dat.nandsafe.tmp"), "the unfinished file is beside it")]
    return all(good + [next_start(o, "saving-killed", run, ["Guest A"])])


def killed_new(o):
    with Run(o, "saving-killed-new", no_save(o, "saving-killed-new")) as run:
        run.kill_when(lambda: os.path.exists(run.data + "/user.dat"))
        try: run.saved_games()
        except (play.Failure, OSError): pass
        time.sleep(1)
        print("  left: %s" % {f: os.path.getsize(run.data + "/" + f) for f in sorted(os.listdir(run.data))})
        good = [expect(run.killed, "killed while it made the files")]
    return all(good + [next_start(o, "saving-killed-new", run, ["Choose a Saved Game"])])


SCENARIOS = {"new": new, "save": save, "killed": killed, "killed-new": killed_new}


def main():
    a = argparse.ArgumentParser(usage=__doc__)
    a.add_argument("folder")
    a.add_argument("scenarios", nargs="*", choices=[[], *SCENARIOS])
    a.add_argument("--work", default=os.path.expanduser("~/testloop"))
    a.add_argument("--display", default=":71")
    o = a.parse_args()
    o.folder, o.work = os.path.abspath(o.folder), os.path.abspath(o.work)
    failed = 0
    for name in o.scenarios or SCENARIOS:
        print(name, flush=True)
        try: good = SCENARIOS[name](o)
        except play.Failure as problem: good = expect(False, str(problem))
        failed += not good
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
