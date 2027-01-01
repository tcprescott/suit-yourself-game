"""Record what the original game does while starting: file opens, disc reads, their completions and OSReport text.
usage: trace_startup.py EXE DISC main.sel USERDIR OUT.jsonl [seconds]"""
import json, struct, sys, time, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fsdolphin import Dolphin, symbols

exe, disc, sel, user, out = sys.argv[1:6]
limit = float(sys.argv[6]) if len(sys.argv) > 6 else 60
S = symbols(sel)
import bisect
FN = sorted((a, n) for n, a in S.items() if a < 0x8040DEC0); FA = [a for a, _ in FN]
def where(a):
    k = bisect.bisect_right(FA, a) - 1
    return '%08x %s+%x' % (a, FN[k][1], a - FN[k][0]) if k >= 0 and a < 0x8040DEC0 else '%08x' % a
WATCH = {S[n]: n for n in ('DVDConvertPathToEntrynum', 'DVDFastOpen', 'DVDReadAsyncPrio', 'DVDReadPrio',
                           'DVDReadAbsAsyncPrio', 'DVDClose', 'DVDCancelAsync', 'callback__Q34File5Async6AccessFlP11DVDFileInfo',
                           'Read__Q34File3Dvd6AccessFPvUl', 'Read__Q34File3Arc6AccessFPvUl', 'Read__Q34File2CX6AccessFPvUl',
                           'Read__Q34File5Async6AccessFPvUl', 'OSReport')}

def fst(d):
    """entry number -> path, and sorted (disc offset, length, path)"""
    base = d.u32(0x80000038); n = d.u32(base + 8); raw = d.read(base, n * 12); names = d.read(base + n * 12, 0x40000)
    paths, spans, stack = {}, [], [(n, '')]
    for i in range(1, n):
        while i >= stack[-1][0]: stack.pop()
        a, b, c = struct.unpack_from('>3I', raw, i * 12); o = a & 0xFFFFFF
        nm = names[o:names.index(b'\0', o)].decode('latin1'); p = stack[-1][1] + '/' + nm; paths[i] = p
        if a >> 24: stack.append((c, p))
        else: spans.append((b, c, p))
    return paths, sorted(spans)

d = Dolphin(exe, disc, user, gdb=True, speed=0, display=':22')
d.start()
def presser():
    while d.alive():
        time.sleep(2.5)
        try: d.press('2', .3, 0)
        except OSError: return
import threading; threading.Thread(target=presser, daemon=True).start()
f = open(out, 'w'); t0 = time.time(); count = 0
try:
    for a in WATCH: d.bp(a)
    names = None
    while time.time() - t0 < limit:
        d.cont()
        try: d.wait(max(1, limit - (time.time() - t0)))
        except TimeoutError: break
        pc = d.pc(); n = WATCH.get(pc)
        if not n: f.write(json.dumps(dict(stop='%08x' % pc)) + '\n'); break
        r = [d.reg(k) for k in range(3, 9)]
        e = dict(frame=d.frame(), fn=n, args=['%08x' % x for x in r], lr=where(d.lr()), thread='%08x' % d.u32(0x800000E4))
        if names is None and n.startswith('DVD'): names, spans = fst(d)
        if n == 'DVDConvertPathToEntrynum': e['path'] = d.cstr(r[0])
        if n == 'OSReport': e['text'] = d.cstr(r[0], 256)
        if n == 'DVDFastOpen': e['path'] = names.get(r[0])
        if n in ('DVDReadAsyncPrio', 'DVDReadPrio'):
            start, length = struct.unpack('>2I', d.read(r[0] + 0x30, 8))
            e.update(dest=e['args'][1], len=r[2], off=r[3], callback=where(r[4]) if n == 'DVDReadAsyncPrio' else None,
                     path=next((p for o, l, p in spans if o == start), None), disc_off='%x' % (start * 4 + r[3]))
        f.write(json.dumps(e) + '\n'); count += 1
finally:
    f.close(); print(count, 'events, alive', d.alive()); d.stop()
