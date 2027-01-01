#!/usr/bin/env python3
"""coverage.py build REF           build a copy of the recomp that records which of the game's code runs
coverage.py report BUILD FILE.cov...   add up recordings and print how much ran, by area

To record, set FS_COVERAGE=FILE.cov and play the recording build in any way: run.py, tour.py or by hand. The file
is written while the game runs, so it survives a crash, and playing again with the same file adds to it.

The game's code is cut into blocks (a run of instructions with no jump into the middle), and each block marks
itself. The translator also copies small functions into their callers; it leaves a comment there, which becomes a
mark too, so copied functions count as run. Everything here is made from your disc: never commit or share it."""
import argparse
import bisect
import collections
import csv
import glob
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BASE, END = 0x80004000, 0x80414000   # all of the game's code lies in here; one byte for each instruction
RECORDER = r"""
// Added by tools/testloop/coverage.py: one byte for each instruction address, kept in the file FS_COVERAGE names.
#include <cstdlib>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
extern "C" { alignas(65536) unsigned char fs_cov[%d]; }
__attribute__((constructor)) static void FsRecordCoverage() {
    const char* path = std::getenv("FS_COVERAGE");
    if (!path) return;
    const int file = open(path, O_RDWR | O_CREAT, 0644);
    if (file < 0 || ftruncate(file, sizeof fs_cov) != 0 ||
        mmap(fs_cov, sizeof fs_cov, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, file, 0) == MAP_FAILED) std::abort();
    close(file);
}
""" % ((END - BASE) // 4)
LABEL = re.compile(r"^(loc_(?:inl\d+_0x)?([0-9A-F]{8}):\n\{\n)", re.M)
COPIED = re.compile(r"^( *)// inline leaf 0x([0-9A-F]{8}) .*$", re.M)
MARK = "fs_cov[%d] = 1;"


def index(address): return (int(address, 16) - BASE) // 4


def instrument(wii):
    marks = 0
    for path in glob.glob(wii + "/generated/build_shards/base_common/*.cpp"):
        text = open(path).read()
        labels = len(re.findall(r"^loc_(?:inl\d+_0x)?[0-9A-F]{8}:", text, re.M))
        text, n = LABEL.subn(lambda m: m[1] + "    " + MARK % index(m[2]) + "\n", text)
        if n != labels: sys.exit("%s: %d of %d blocks could be marked" % (path, n, labels))
        text, copies = COPIED.subn(lambda m: m[0] + "\n" + m[1] + MARK % index(m[2]), text)
        open(path, "w").write(text.replace('#include "guest_abi/guest_abi.h"\n', '#include "guest_abi/guest_abi.h"\nextern "C" unsigned char fs_cov[];\n', 1))
        marks += n + copies
    with open(wii + "/runtime/src/hle/fortune_street.cpp", "a") as f: f.write(RECORDER)
    print(marks, "marks added")


def build(ref, work):
    sha = subprocess.check_output(["git", "-C", HERE, "rev-parse", "--short=10", ref + "^{commit}"], text=True).strip()
    root, out = work + "/coverage", work + "/coverage/" + sha
    top = subprocess.check_output(["git", "-C", HERE, "rev-parse", "--show-toplevel"], text=True).strip()
    for d in (root + "/src", root + "/wii"): shutil.rmtree(d, ignore_errors=True)
    os.makedirs(root + "/src")
    subprocess.run("git -C '%s' archive %s | tar x -C '%s/src'" % (top, sha, root), shell=True, check=True)
    shutil.copytree(work + "/wiicompiled", root + "/wii", symlinks=True)
    env = dict(os.environ, CLOUD_BUILD="1", MSBUILDDISABLENODEREUSE="1", UseSharedCompilation="false")
    subprocess.run(["bash", root + "/src/recomp/setup.sh", root + "/wii", work + "/disc/sys/main.dol", work + "/disc/files/main.sel"], env=env, check=True)
    instrument(root + "/wii")
    subprocess.run(["cmake", "-S", root + "/wii/runtime", "-B", root + "/build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=clang",
                    "-DCMAKE_CXX_COMPILER=clang++", "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld", "-DMKW_BUILD_PRODUCTS=ON"], check=True)
    subprocess.run(["ninja", "-C", root + "/build", "WiiCompiled"], check=True)
    os.makedirs(out + "/build", exist_ok=True)
    for name in ("WiiCompiled", "cacert.pem", "dsp_coef.bin", "initial_pipeline_cache.db", "wii_bootstrap"):
        copy = shutil.copytree if os.path.isdir(root + "/build/" + name) else shutil.copy
        copy(root + "/build/" + name, out + "/build/" + name, **({"dirs_exist_ok": True} if copy is shutil.copytree else {}))
    code = {}
    for path in glob.glob(root + "/wii/generated/functions/*.cpp"):
        text = open(path).read()
        code[int(re.search(r"MKW_TRANSLATED_ENTRY\(func_([0-9A-F]{8})\)", text)[1], 16)] = sorted({int(x, 16) for x in re.findall(r"^loc_([0-9A-F]{8}):", text, re.M)})
    used = {int(x, 16) for path in glob.glob(root + "/wii/generated/build_shards/base_common/*.cpp") for x in re.findall(r"MKW_TRANSLATED_ENTRY\(func_([0-9A-F]{8})\)", open(path).read())}
    names = dict(line.rstrip("\n").split(" ", 1) for line in open(root + "/wii/projects/fortune-street/MAP.txt"))
    json.dump(dict(code=code, used=sorted(used), names=names), open(out + "/code.json", "w"))
    print(out)


# Where the libraries lie in the USA version. Everything before the first one is the game itself.
LIBRARIES = [(0x802686D0, "Wii system"), (0x80273464, "Bluetooth and Wii Remote"), (0x8029CC40, "Wii system"), (0x802B21C0, "Nintendo graphics and sound library"),
             (0x802B8AA0, "Wii system"), (0x802BE230, "Bluetooth and Wii Remote"), (0x802C3B10, "Wii system"), (0x802E09F0, "Bluetooth and Wii Remote"),
             (0x802FE974, "C library"), (0x8030E2E8, "Online services"), (0x8031AB60, "Nintendo graphics and sound library"),
             (0x803A3310, "Mii library"), (0x803B35F0, "Online services")]


def scope(name):
    """Namespace and class of a function, from its name on the disc: exec__Q24Game12TileCursorUIFv is Game, TileCursorUI."""
    for m in re.finditer(r"__(?:Q(\d))?(?=\d)", name):
        at, parts = m.end(), []
        for _ in range(int(m[1] or 1)):
            size = re.match(r"\d+", name[at:])
            if not size or len(name) < at + len(size[0]) + int(size[0]): break
            at += len(size[0])
            parts.append(re.sub("<.*", "", name[at:at + int(size[0])]))
            at += int(size[0])
        else: return parts
    return []


def areas(code, names):
    """Area and class for every function. One without a name belongs with the one before it."""
    found, last = {}, ("Game engine and other", "start")
    for a in sorted(code):
        name = names.get("%08x" % a, "func_")
        if a >= LIBRARIES[0][0]:
            area = LIBRARIES[bisect.bisect_right(LIBRARIES, (a, "~")) - 1][1]
            last = (area, "::".join(scope(name)[:2]) or area)
        elif a < 0x80007480: last = ("Game engine and other", "start")
        elif not name.startswith("func_"):
            s = scope(name)
            if not s:
                found[a] = last
                continue
            first = s[0]
            if first == "Network" or re.search("wifi", "".join(s), re.I): area = "Online play"
            elif first in ("Gm", "Ai", "Game"): area = {"Gm": "Gm rules", "Ai": "Ai computer players", "Game": "Game screens and match flow"}[first]
            elif first.startswith("CShuffleBlock"): area = "Game screens and match flow"
            else: area = "Game engine and other"
            last = (area, "::".join(s[:2]))
        found[a] = last
    return found


def load(paths):
    total = bytearray((END - BASE) // 4)
    for p in paths:
        data = open(p, "rb").read()
        total = bytearray((int.from_bytes(total, "big") | int.from_bytes(data, "big")).to_bytes(len(total), "big"))
    return total


def report(build, paths, lists=None, table_of_areas=None):
    info = json.load(open(build + "/code.json"))
    code = {int(a): b for a, b in info["code"].items()}
    names, used = info["names"], set(info["used"])
    ran = load(paths)
    hit = lambda a: ran[(a - BASE) // 4]
    starts = sorted(code)
    where = areas(code, names)
    if table_of_areas:
        for row in csv.DictReader(open(table_of_areas)):
            a = int(row["address"], 16)
            if a in where: where[a] = (row["system"], where[a][1])
    # Bytes in each block, up to the next block or function.
    size = {}
    for n, a in enumerate(starts):
        end = starts[n + 1] if n + 1 < len(starts) else a + 4
        inside = [b for b in code[a] if a <= b < end]
        for b, c in zip(inside, inside[1:] + [end]): size[b] = c - b
    table = collections.defaultdict(lambda: [0, 0, 0, 0])
    classes = collections.defaultdict(lambda: [0, 0, 0, 0])
    for n, a in enumerate(starts):
        if a not in used: continue
        end = starts[n + 1] if n + 1 < len(starts) else a + 4
        blocks = [b for b in code[a] if a <= b < end]
        row = [1, int(any(map(hit, code[a]))), sum(size[b] for b in blocks), sum(size[b] for b in blocks if hit(b))]
        for t in (table["Everything"], table[where[a][0]], classes[where[a]]):
            for i in range(4): t[i] += row[i]
    print("| Area | Functions | Ran | | Code (KB) | Ran | |\n| --- | --- | --- | --- | --- | --- | --- |")
    for name, (f, r, b, c) in sorted(table.items(), key=lambda x: -x[1][2]):
        print("| %s | %d | %d | %.0f%% | %d | %d | %.0f%% |" % (name, f, r, 100 * r / f, b / 1024, c / 1024, 100 * c / b))
    print("\n%d more functions are replaced by native code and never run." % (len(code) - len(used)))
    print("\nBiggest classes by code that never ran:\n")
    for (area, name), (f, r, b, c) in sorted(classes.items(), key=lambda x: x[1][3] - x[1][2])[:60]:
        print("%5.1f KB of %5.1f  %3d of %3d functions ran  %s  (%s)" % ((b - c) / 1024, b / 1024, r, f, name, area))
    if lists:
        os.makedirs(lists, exist_ok=True)
        for name, some in [("all", paths)] + [(os.path.basename(p)[:-4], [p]) for p in paths]:
            ran = load(some)
            with open("%s/%s.txt" % (lists, name), "w") as f:
                f.writelines("%08x\n" % a for a in starts if a in used and any(map(hit, code[a])))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--work", default=os.path.expanduser("~/testloop"))
    c = a.add_subparsers(dest="do", required=True)
    b = c.add_parser("build"); b.add_argument("ref")
    r = c.add_parser("report"); r.add_argument("build", help="the folder that build printed"); r.add_argument("recordings", nargs="+")
    r.add_argument("--lists", help="also write the addresses of the functions that ran into this folder")
    r.add_argument("--areas", help="a table of your own areas: a CSV file with the columns address and system")
    o = a.parse_args()
    if o.do == "build": build(o.ref, os.path.abspath(o.work))
    else: report(o.build, o.recordings, o.lists, o.areas)


if __name__ == "__main__": main()
