"""fsdolphin: run Fortune Street in stock Dolphin (no-GUI, Linux) under script control.

Uses only features Dolphin already has:
  buttons      named pipe in <user>/Pipes bound to the emulated Wii Remote
  screenshots  the X display (Xvfb)
  memory       Dolphin's shared RAM block, read while the game runs
  tracing      the built-in GDB stub (breakpoints, registers, pause)
Holds no game code. Needs your own disc, main.dol and main.sel (USA, ST7E01 rev 0).
"""
import os, re, signal, socket, struct, subprocess, sys, time

G_BOARD, PLAYER0, PLAYER_SZ, AREA0, AREA_SZ = 0x8054CE18, 0x2FA0, 0x4DC, 0x2A00, 0x78
# section bases for main.sel; 11 is 0x808171C0 (checked by the input thread)
SEC = {1: 0x80004000, 2: 0x80007480, 5: 0x8040DEC0, 6: 0x8044EA60, 7: 0x804AC680, 8: 0x80814A80,
       9: 0x808171C0, 11: 0x808171C0}
# Wii Remote button -> pipe token (the pipe device only knows GameCube names)
BTN = {'A': 'A', 'B': 'B', '1': 'X', '2': 'Y', '-': 'L', '+': 'R', 'HOME': 'START',
       'UP': 'D_UP', 'DOWN': 'D_DOWN', 'LEFT': 'D_LEFT', 'RIGHT': 'D_RIGHT'}


def symbols(sel):
    s = open(sel, 'rb').read()
    U = lambda o: struct.unpack_from('>I', s, o)[0]
    eo, es, no = U(0x40), U(0x44), U(0x48)
    out = {}
    for p in range(eo, eo + es, 16):
        n, off, k = U(p), U(p + 4), U(p + 8)
        if k in SEC:
            e = s.index(b'\0', no + n)
            out[s[no + n:e].decode('latin1')] = SEC[k] + off
    return out


class Dolphin:
    def __init__(self, exe, disc, user, display=':21', gdb=False, video='OGL', speed=1.0, clock=1735689600, wide=True, extra=()):
        # wide: the Wii's own 16:9 setting; False gives the 4:3 layout the recomp currently draws
        # clock: the Wii's date is fixed so runs can repeat (default 2025-01-01)
        self.clock = clock
        self.user, self.display, self.gdb, self.sock = os.path.abspath(user), display, gdb, None
        self.exe, self.disc, self.video, self.speed, self.extra = exe, disc, video, speed, list(extra) + ['-C', 'SYSCONF.IPL.AR=%s' % wide]
        self.buf = b''

    # --- setup and launch
    def configure(self):
        cfg = os.path.join(self.user, 'Config'); pipes = os.path.join(self.user, 'Pipes')
        os.makedirs(cfg, exist_ok=True); os.makedirs(pipes, exist_ok=True)
        self.pipe = os.path.join(pipes, 'wm1')
        if not os.path.exists(self.pipe): os.mkfifo(self.pipe)
        b = '\n'.join('Buttons/%s = `Button %s`' % (k.title() if k == 'HOME' else k, BTN[k])
                      for k in ('A', 'B', '1', '2', '-', '+', 'HOME'))
        d = '\n'.join('D-Pad/%s = `Button %s`' % (k.title(), BTN[k]) for k in ('UP', 'DOWN', 'LEFT', 'RIGHT'))
        open(os.path.join(cfg, 'WiimoteNew.ini'), 'w').write(
            '[Wiimote1]\nDevice = Pipe/0/wm1\nSource = 1\nOptions/Sideways Wiimote = True\n%s\n%s\n' % (b, d))

    def start(self, log=None):
        self.configure()
        if not os.path.exists('/tmp/.X11-unix/X' + self.display[1:]):
            self.xvfb = subprocess.Popen(['Xvfb', self.display, '-screen', '0', '854x480x24'],
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(1)
        opts = {'Dolphin.Interface.UsePanicHandlers': 'False', 'Dolphin.Interface.OnScreenDisplayMessages': 'False',
                'Dolphin.Input.BackgroundInput': 'True', 'Dolphin.DSP.Backend': 'No Audio Output',
                'Dolphin.Display.RenderWindowWidth': '854', 'Dolphin.Display.RenderWindowHeight': '480',
                'Dolphin.Display.RenderWindowXPos': '0', 'Dolphin.Display.RenderWindowYPos': '0',
                'Dolphin.Core.EmulationSpeed': str(self.speed), 'Dolphin.Core.CPUThread': 'False',
                'Dolphin.Core.EnableCustomRTC': 'True', 'Dolphin.Core.CustomRTCValue': str(self.clock),
                'Dolphin.Analytics.PermissionAsked': 'True'}
        if self.gdb:
            opts['Dolphin.General.GDBSocket'] = self.gsock = os.path.join(self.user, 'gdb.sock'); opts['Dolphin.Interface.DebugModeEnabled'] = 'True'
        cmd = [self.exe, '-u', self.user, '-p', 'x11', '-v', self.video, '-e', self.disc]
        for k, v in opts.items(): cmd += ['-C', k + '=' + v]
        cmd += list(self.extra)
        self.log = open(log or os.path.join(self.user, 'run.log'), 'w')
        self.p = subprocess.Popen(cmd, env=dict(os.environ, DISPLAY=self.display, LIBGL_ALWAYS_SOFTWARE='1'),
                                  stdout=self.log, stderr=subprocess.STDOUT)
        # opening for write blocks until Dolphin opens its end
        for _ in range(100):
            try: self.pfd = os.open(self.pipe, os.O_WRONLY | os.O_NONBLOCK); break
            except OSError: time.sleep(.1)
        # Dolphin makes its window before it reads -C options, so the size has to be set from outside
        for _ in range(50):
            w = subprocess.run(['xdotool', 'search', '--pid', str(self.p.pid)], env=dict(os.environ, DISPLAY=self.display),
                               capture_output=True, text=True).stdout.split()
            if w: break
            time.sleep(.1)
        if w: subprocess.run(['xdotool', 'windowsize', w[-1], '854', '480'], env=dict(os.environ, DISPLAY=self.display))
        for _ in range(300):  # until the game's memory exists
            try: self._mem(); break
            except (RuntimeError, OSError): time.sleep(.1)
        if self.gdb: self._gdb_connect()
        return self

    def alive(self): return self.p.poll() is None

    def stop(self):
        if self.sock:
            self.sock.close(); self.sock = None
        if self.alive():
            self.p.send_signal(signal.SIGTERM)
            try: self.p.wait(5)
            except subprocess.TimeoutExpired: self.p.kill()
        if hasattr(self, 'xvfb'): self.xvfb.terminate()

    # --- buttons and pictures
    def _pipe(self, s): os.write(self.pfd, (s + '\n').encode())
    def down(self, b): self._pipe('PRESS ' + BTN[b.upper()])
    def up(self, b): self._pipe('RELEASE ' + BTN[b.upper()])

    def wait_frames(self, n, timeout=60):
        end, t = self.frame() + n, time.time()
        while self.frame() < end and time.time() - t < timeout: time.sleep(.002)

    def press(self, b, hold=6, after=12):
        """hold and after are game frames, so a slow machine gives the same input"""
        self.down(b); self.wait_frames(hold); self.up(b); self.wait_frames(after)

    def shot(self, path):
        subprocess.run(['import', '-display', self.display, '-window', 'root', path], check=True)

    def frame(self):
        """The game's own count of video frames since boot (what VIGetRetraceCount returns)."""
        return self.u32(0x8081899C)

    @classmethod
    def attach(cls, user, pid, display=':21'):
        """Control a Dolphin that start() launched earlier, from another process (no tracing)."""
        d = cls('', '', user, display); d.pipe = os.path.join(d.user, 'Pipes', 'wm1')
        d.p = type('P', (), dict(pid=pid, poll=lambda self: None if os.path.exists('/proc/%d' % pid) else 0))()
        d.pfd = os.open(d.pipe, os.O_WRONLY | os.O_NONBLOCK)
        return d

    # --- memory, read live from Dolphin's shared RAM block (MEM1 at 0, L1 cache, then MEM2)
    def _mem(self):
        if not getattr(self, 'mfd', None):
            pid = self.p.pid
            for l in open('/proc/%d/maps' % pid):
                if 'dolphin-emu' in l and '/dev/shm' in l:
                    a = l.split()[0]
                    self.mfd = os.open('/proc/%d/map_files/%s' % (pid, a), os.O_RDWR); break
            else: raise RuntimeError('game RAM not mapped yet')
        return self.mfd

    @staticmethod
    def _off(a):
        a &= 0x3FFFFFFF
        return a if a < 0x02000000 else 0x02040000 + (a - 0x10000000)

    def read(self, a, n): return os.pread(self._mem(), n, self._off(a))
    def write(self, a, b): os.pwrite(self._mem(), b, self._off(a))
    def u32(self, a): return struct.unpack('>I', self.read(a, 4))[0]
    def s32(self, a): return struct.unpack('>i', self.read(a, 4))[0]
    def cstr(self, a, n=128): return self.read(a, n).split(b'\0')[0].decode('latin1')

    def board(self):
        b = self.read(G_BOARD, 0x5740)
        i = lambda o: struct.unpack_from('>i', b, o)[0]
        pl = [dict(level=i(o + 0x400), turns=i(o + 0x404), cash=i(o + 0x408), pos=i(o + 0x40C),
                   stock=[i(o + 0x414 + 4 * k) for k in range(12)], net_worth=i(o + 0x4B0))
              for o in (PLAYER0 + k * PLAYER_SZ for k in range(4))]
        return dict(map=i(0x53F0), turn=i(0x53FC), target=i(0x540C), squares=i(0x5414), districts=i(0x5420),
                    current=i(0x5448), last_dice=i(0x5734), players=pl)

    # --- GDB remote protocol
    def _gdb_connect(self):
        # a unix socket: over TCP every exchange waits about 40 ms
        for _ in range(300):
            try:
                self.sock = socket.socket(socket.AF_UNIX); self.sock.connect(self.gsock); return
            except OSError: self.sock.close(); time.sleep(.1)
        raise RuntimeError('no GDB stub')

    def _send(self, s):
        self.sock.sendall(b'$' + s.encode() + b'#%02x' % (sum(s.encode()) & 255))

    def _recv(self, timeout=None):
        self.sock.settimeout(timeout)
        while True:
            m = re.search(rb'\$([^#]*)#..', self.buf)
            if m:
                self.buf = self.buf[m.end():]; self.sock.sendall(b'+')
                return m.group(1).decode('latin1')
            d = self.sock.recv(65536)
            if not d: raise EOFError('Dolphin closed the GDB link')
            self.buf += d

    def cmd(self, s): self._send(s); return self._recv(20)
    def bp(self, a): return self.cmd('Z0,%x,4' % a)
    def unbp(self, a): return self.cmd('z0,%x,4' % a)
    def reg(self, n): return int(self.cmd('p%x' % n), 16)
    def pc(self): return self.reg(64)
    def lr(self): return self.reg(67)
    def cont(self): self._send('c')
    def wait(self, timeout=None): return self._recv(timeout)
    def pause(self): self.sock.sendall(b'\x03'); return self._recv(20)
    def step(self): self._send('s'); return self._recv(20)


KEY_UPDATE = 0x8000CBA4  # Key::Manager::Update, called once per game loop before buttons are read


def play_script(d, steps, until, on_frame=None):
    """Exact, repeatable input. Needs Dolphin(..., gdb=True). steps: {loop count: ['2', '-2', ...]} where 'X' presses and
    '-X' releases. The game is held at the start of each loop while the change is made, so runs with the same
    steps, clock and starting save get the same input at the same moment."""
    d.bp(KEY_UPDATE); n = 0
    while n < until:
        d.cont(); d.wait(60)
        n += 1
        for b in steps.get(n, ()): d.up(b[1:]) if len(b) > 1 and b[0] == '-' else d.down(b)
        if on_frame: on_frame(n)
    return n
