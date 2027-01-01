"""Makes a copy of the community site from a clone of its repository, to test with every real board. Each server
has its folder in OUT. Music, backgrounds and the texture pack are only empty stand-ins with the right names.

python -I tests/site_replica.py CLONE OUT
CLONE: https://github.com/fortunestreetmodding/fortunestreetmodding.github.io
"""
import json, pathlib, re, sys, zipfile
import yaml

clone, servers = map(pathlib.Path, sys.argv[1:3])
out = servers / "fortunestreetmodding.github.io"
(out / "boards").mkdir(parents=True, exist_ok=True)


def stand_in(url, names):
    if not str(url).startswith("https://nikkums.io/cswt/"):
        return
    target = servers / str(url).removeprefix("https://")
    target.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(target, "w") as z:
        for name in names:
            z.writestr(name, b"stand-in")


def as_list(value):
    return value if isinstance(value, list) else [value] if value else []


load = lambda p: yaml.load(p.read_text(encoding="utf-8"), Loader=getattr(yaml, "CSafeLoader", yaml.SafeLoader))
backgrounds = {b["background"]: b for b in load(clone / "src/data/backgrounds.yml")}
boards = []
for path in sorted(p for p in clone.glob("_maps/*/*") if p.suffix in (".yaml", ".yml")):
    b = load(path)
    files = b.get("frbFiles") or [b[k] for k in ("frbFile1", "frbFile2", "frbFile3", "frbFile4") if b.get(k)]
    slug = re.sub(r"[^a-z0-9._-]+", "-", path.stem.lower()).strip("-")
    music = b.get("music") or {}
    tracks = {str(t) for use, value in music.items() if use != "download" for t in as_list(value)}
    for url in as_list(music.get("download")):
        stand_in(url, sorted(t + ".brstm" for t in tracks))
    keep = {k: v for k, v in b.items() if k in ("ruleSet", "theme", "background", "mapIcon", "authors", "targetAmount", "tags")}
    day = 86400000
    log = b.get("changelog") or []
    boards.append(keep | {
        "slug": slug, "nameEn": b["name"]["en"], "descEn": b["desc"]["en"], "frbFiles": files,
        "backgroundData": backgrounds.get(b.get("background")), "currentVersion": log[0].get("version") if log else None,
        "uploadDate": 1600000000000 + len(boards) * day, "lastUpdated": 1700000000000 + len(boards) * day % (300 * day)})
    with zipfile.ZipFile(out / "boards" / f"{slug}.zip", "w", zipfile.ZIP_DEFLATED) as z:
        z.write(path, path.name)
        for f in dict.fromkeys(files):
            z.write(path.parent / f"{f}.frb", f"{f}.frb")
        icon = path.parent / f"{b.get('mapIcon')}.png"
        if icon.exists():
            z.write(icon, icon.name)
(out / "boards.json").write_text(json.dumps(json.dumps(boards, default=str)), encoding="utf-8")
for name, b in backgrounds.items():
    for url in as_list(b.get("download")):
        stand_in(url, [f"{name}.cmpres", f"{name}.scene"])
mod = servers / "gamebanana.com/apiv11/Mod/691121"
mod.mkdir(parents=True, exist_ok=True)
(mod / "ProfilePage").write_text(json.dumps({"_sVersion": "test", "_aFiles": [
    {"_sFile": "pack.zip", "_nFilesize": 1, "_tsDateAdded": 1, "_sDownloadUrl": "https://gamebanana.com/dl/1"}]}))
(servers / "gamebanana.com/dl").mkdir(exist_ok=True)
with zipfile.ZipFile(servers / "gamebanana.com/dl/1", "w") as z:
    for i in range(500):
        z.writestr(f"Pack/Menus/tex1_8x8_{i:016x}_6.png", b"stand-in")
print(len(boards), "boards")
