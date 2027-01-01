"""Press 2 through a running match and log every change in cash, stock, position, dice and random seed.
usage: watch_match.py USERDIR PID OUT.jsonl SECONDS SHOTDIR"""
import sys, os, time, json, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fsdolphin import Dolphin
SEED = 0x80814D68  # Gm::Random s_w, s_x, s_y, s_z
d = Dolphin.attach(sys.argv[1], int(sys.argv[2])); f = open(sys.argv[3], 'a'); t = time.time(); last = None; n = 0
while time.time() - t < float(sys.argv[4]):
    b = d.board(); b['seed'] = '%08x %08x %08x %08x' % struct.unpack('>4I', d.read(SEED, 16))
    if b != last:
        fr = d.frame(); p = os.path.join(sys.argv[5], 'f%06d.png' % fr); d.shot(p)
        f.write(json.dumps(dict(frame=fr, **b)) + '\n'); f.flush(); last = b
    n += 1
    if n % 4 == 0: d.press('2', 5, 0)
    else: d.wait_frames(5)
