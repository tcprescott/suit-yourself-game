"""Find graphics and runtime errors in a recomp log, and give each kind a stable name.

The numbers in a message change from run to run, so they are removed from the name."""
import re

BAD = re.compile(r"overrun|unknown opcode|leaves matrix memory|outside array|fatal|unmapped|missing (?:target|native)|"
                 r"crash|assert|\berror\b|exception|terminate called|segmentation|device lost", re.I)
# Normal lines that contain one of the words above.
FINE = re.compile(r"error(?:s)?[ =:]*(?:0|none)\b|crash artifacts|validation.*disabled|DiskError|ExceptionInit", re.I)


def kind(line):
    line = re.sub(r"\x1b\[[0-9;]*m", "", line).strip()
    line = re.sub(r"0x[0-9a-f]+|\b[0-9a-f]{8}\b|[-+]?\d+(?:\.\d+)?", "N", line, flags=re.I)
    return line[:160]


def scan(path):
    """[{kind, count, first (line number), example}], in the order they first appear."""
    found = {}
    with open(path, errors="replace") as f:
        for number, line in enumerate(f, 1):
            if BAD.search(line) and not FINE.search(line):
                entry = found.setdefault(kind(line), dict(count=0, first=number, example=line.strip()[:400]))
                entry["count"] += 1
    return [dict(kind=k, **v) for k, v in found.items()]


def shader_waits(path):
    """Milliseconds of each logged pause for shaders (logged once the first-run fix is in)."""
    return [float(m) for m in re.findall(r"waited ([\d.]+) ms for \d+ shaders", open(path, errors="replace").read())]
