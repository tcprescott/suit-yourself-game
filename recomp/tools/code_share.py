#!/usr/bin/env python3
"""code_share.py WIICOMPILED_DIR [--map MAP.txt] [--disc-dol DISC/sys/main.dol] [--write]

How much of the game's code is still the original's, how much is extended or replaced, and how much code is new.
WIICOMPILED_DIR is a checkout that setup.sh has been through, so it holds the function map made from your own disc.
Only totals come out of it. --write puts them in docs/code-share.md.

The original is counted in functions and in bytes of machine code, as they are on the disc. Each function is
 - replaced: a native function stands at its address, and that one never calls the original,
 - extended: a native function stands there too, but calls the original, always or in some cases,
 - edited: patch_dol.py changed its machine code (only counted with --disc-dol),
 - unchanged: everything else.
A native calls the original if the file that registers it also names the original's address (0x8.......), which is how
all of ours do it, or uses MKW_GUEST_NEXT, which is how WiiCompiled's do it. --list shows how each one was sorted.

New code is counted in lines, without blank lines and lines that are only a comment."""
import argparse
import bisect
import io
import re
import struct
import subprocess
import tarfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
PAGE = REPO / "recomp/docs/code-share.md"
TEXT_END = 0x8040D92C    # the end of the last function in the USA main.dol
HOOK = re.compile(r"\b(?:PPC_NATIVE_OVERRIDE(?:_VOID)?|REGISTER_NATIVE_\w+)\(\s*(?:0x)?([0-9A-Fa-f]{8})u?\s*,\s*(\w+)")
CODE = {".cpp", ".h", ".c", ".mm", ".inc", ".hpp", ".cc", ".py", ".sh", ".ts", ".js", ".mjs", ".html", ".css", ".luau",
        ".ps1", ".iss", ".nsi", ".cmake", ".wgsl", ".patch"}


def without_comments(text):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)


def read_map(path):
    """{address: size}. A function ends where the next one starts."""
    starts = sorted({int(line.split()[0], 16) for line in path.read_text().splitlines() if line.strip()})
    starts = [a for a in starts if a < TEXT_END]
    return {a: b - a for a, b in zip(starts, starts[1:] + [TEXT_END])}


def read_regions(wii):
    text = (wii / "runtime/include/guest_abi/guest_versions.inc").read_text()
    found = re.findall(r"^MKW_REGION_RANGE\(FortuneStreetUsa, (\w+), (\w+), ([+-])0x(\w+)\)", text, re.M)
    return [(int(a, 16), int(b, 16), int(sign + delta, 16)) for a, b, sign, delta in found]


def translate(named, regions):
    """The game's own address for the one a hook is registered with; see GuestRegion::Map."""
    if named >= 0xF0000000:
        return named - 0x70000000
    return next((named + delta for first, last, delta in regions if first <= named <= last), None)


def read_hooks(wii, functions):
    """{address: (kind, ours, name, file)} for every hook on one of the game's functions."""
    regions, hooks = read_regions(wii), {}
    for path in sorted((wii / "runtime/src").rglob("*")):
        if path.suffix not in {".cpp", ".mm", ".c", ".h", ".inc"}:
            continue
        text = without_comments(path.read_text(errors="replace"))
        ours = (REPO / "recomp" / path.relative_to(wii)).exists()
        for named, name in HOOK.findall(text):
            address = translate(int(named, 16), regions)
            if address not in functions:    # Mario Kart Wii's own, which this game doesn't have
                if ours:
                    raise SystemExit(f"{path.name}: {name} is not at the start of a function")
                continue
            calls = re.search(rf"0x{address:08X}u?\b|MKW_GUEST_NEXT\({named}\)", text, re.I)
            if address in hooks:
                raise SystemExit(f"{address:08X} has two hooks: {hooks[address][2]} and {name}")
            hooks[address] = ("extended" if calls else "replaced", ours, name, path.name)
    return hooks


def read_edits(original, wii, functions):
    """The functions that patch_dol.py changed in the private copy of main.dol."""
    ours = (wii / "projects/fortune-street/private/main.dol").read_bytes()
    disc = original.read_bytes()
    if len(ours) != len(disc):
        raise SystemExit("the two main.dol files don't belong together")
    header = struct.unpack(">54I", disc[:216])
    starts, edited = sorted(functions), set()
    for offset, address, size in zip(header[:18], header[18:36], header[36:]):
        for at in range(0, size, 4):
            if disc[offset + at:offset + at + 4] != ours[offset + at:offset + at + 4] and address + at < TEXT_END:
                edited.add(starts[bisect.bisect_right(starts, address + at) - 1])
    return edited


def lines(text, suffix):
    if suffix == ".patch":
        text = "\n".join(line[1:] for line in text.splitlines() if line.startswith("+") and not line.startswith("+++"))
    if suffix in {".py", ".sh", ".cmake", ".ps1"}:
        text = re.sub(r"^\s*#.*$", "", text, flags=re.M)
    elif suffix == ".luau":
        text = re.sub(r"^\s*--.*$", "", text, flags=re.M)
    elif suffix in {".html", ".css"}:
        text = re.sub(r"<!--.*?-->|/\*.*?\*/", "", text, flags=re.S)
    else:
        text = re.sub(r"^[ \t]*//.*$", "", text, flags=re.M)
        text = re.sub(r"^[ \t]*/\*.*?\*/", "", text, flags=re.M | re.S)
    return sum(1 for line in text.splitlines() if line.strip())


def git_files(folder):
    return subprocess.run(["git", "-C", folder, "ls-files", "-z"], check=True, capture_output=True, text=True).stdout.split("\0")


def part(name):
    """Where a file of this repository counts."""
    if "third_party/" in name:
        return None
    if re.search(r"(^|/)(tests?|testloop|tools|examples|diagnostics)/", name) or name.startswith((".github/", ".claude/")):
        return "Tests, tools and example mods"
    if name.startswith("recomp/patches/"):
        return "Changes to WiiCompiled and Aurora"
    if name.startswith(("recomp/runtime/", "libs/")):
        return "The game itself"
    if name.startswith("relay/public/"):
        return "The page for phones as controllers"
    if name.startswith(("relay/", "server/")):
        return "The online server"
    return "The installer and the build"


def new_code():
    count = {}
    for name in git_files(REPO):
        path = REPO / name
        where = part(name) if path.suffix in CODE else None
        if where and path.is_file():
            count[where] = count.get(where, 0) + lines(path.read_text(errors="replace"), path.suffix)
    return count


def base_code(folder, prefixes):
    """Lines of another project's code at the commit we build on, without our patches."""
    archive = subprocess.run(["git", "-C", folder, "archive", "HEAD", *prefixes], check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as files:
        return sum(lines(files.extractfile(f).read().decode(errors="replace"), Path(f.name).suffix)
                   for f in files if f.isfile() and Path(f.name).suffix in CODE and "third_party/" not in f.name)


def tables(functions, kinds, wii):
    total, size = len(functions), sum(functions.values())
    share = lambda part, whole: f"{100 * part / whole:.1f}%"
    out = ["| The original's code | Functions | Share of functions | Share of machine code |", "| --- | --- | --- | --- |"]
    rows = [("Unchanged", "unchanged"), ("Extended: new code runs too, and calls the original", "extended"),
            ("Replaced by Suit Yourself", "replaced by us"), ("Replaced by WiiCompiled, which stands in for the Wii", "replaced by WiiCompiled")]
    if any(kind == "edited" for kind in kinds.values()):
        rows.insert(1, ("Edited: the HOME Menu or access to the Wii's hardware turned off", "edited"))
    for label, kind in rows:
        those = [a for a in functions if kinds[a] == kind]
        out.append(f"| {label} | {len(those):,} | {share(len(those), total)} | {share(sum(functions[a] for a in those), size)} |")
    out.append(f"| **All** | **{total:,}** | | **{size / 1e6:.2f} MB** |")
    count = new_code()
    ours = sum(count.values())
    out += ["", "| New code of Suit Yourself | Lines | Share of the new code |", "| --- | --- | --- |"]
    out += [f"| {where} | {n:,} | {share(n, ours)} |" for where, n in sorted(count.items(), key=lambda item: -item[1])]
    out.append(f"| **All** | **{ours:,}** | |")
    compiled = base_code(wii, ("runtime/src", "runtime/include"))
    aurora = base_code(wii / "aurora-main", ("lib", "include"))
    out += ["", "| Code of others that takes the place of the Wii | Lines |", "| --- | --- |",
            f"| WiiCompiled's runtime | {compiled:,} |", f"| Aurora, its graphics part | {aurora:,} |"]
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("wiicompiled", type=Path)
    parser.add_argument("--map", type=Path, help="the function map, if it isn't in WIICOMPILED_DIR")
    parser.add_argument("--disc-dol", type=Path, help="the disc's own main.dol, to count what patch_dol.py edited")
    parser.add_argument("--list", action="store_true", help="show every hook and how it was sorted; don't share this")
    parser.add_argument("--write", action="store_true", help=f"put the tables in {PAGE.relative_to(REPO)}")
    args = parser.parse_args()
    wii = args.wiicompiled.resolve()
    functions = read_map(args.map or wii / "projects/fortune-street/MAP.txt")
    hooks = read_hooks(wii, functions)
    kinds = dict.fromkeys(functions, "unchanged")
    if args.disc_dol:
        kinds.update(dict.fromkeys(read_edits(args.disc_dol, wii, functions), "edited"))
    for address, (kind, ours, name, file) in hooks.items():
        kinds[address] = "extended" if kind == "extended" else f"replaced by {'us' if ours else 'WiiCompiled'}"
        if args.list:
            print(f"{address:08X} {kinds[address]:24} {file}: {name}")
    text = tables(functions, kinds, wii)
    print(text)
    if args.write:
        page = PAGE.read_text()
        start, end = "<!-- code_share.py writes from here -->\n", "\n<!-- to here -->"
        before, rest = page.split(start)
        PAGE.write_text(before + start + text + end + rest.split(end)[1])


if __name__ == "__main__":
    main()
