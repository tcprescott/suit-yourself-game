"""Small command line for a running game: ctl.py USERDIR PID STEP...
STEP: a button (A B 1 2 - + home up down left right), wait:FRAMES, shot:FILE.png, board
Every step is logged with the game's frame number."""
import sys, os, time, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fsdolphin import Dolphin
d = Dolphin.attach(sys.argv[1], int(sys.argv[2]))
for s in sys.argv[3:]:
    f = d.frame(); k, _, v = s.partition(':')
    if k == 'wait': d.wait_frames(int(v)); continue
    if k == 'shot': d.shot(v); v = os.path.basename(v)
    elif k == 'board': print(json.dumps(d.board()))
    else: d.press(k)
    print('frame %6d  %s %s' % (f, k, v))
