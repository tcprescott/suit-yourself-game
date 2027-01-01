"""The two ways to run the game, with the same controls: Original (Dolphin) and Recomp.

The same button script works on each. Both read the game's
own memory while it runs, so a script can wait for the game instead of guessing how long things take."""
import glob
import os
import shutil
import signal
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "dolphin"))
from fsdolphin import Dolphin  # noqa: E402

SEQUENCE = 0x80817DC4    # pointer read by Game::GameSceneBase::GetNowScene; the scene number is 0x2A8 into it
PROGRESS = 0x80817708    # Game::GameProgress::Get(); its mode (what the match is doing) is 0x38 into it
SEED = 0x80814D68        # Gm::Random s_w, s_x, s_y, s_z
BUTTONS = {"LEFT": 0x1, "RIGHT": 0x2, "DOWN": 0x4, "UP": 0x8, "PLUS": 0x10, "2": 0x100, "1": 0x200,
           "B": 0x400, "A": 0x800, "MINUS": 0x1000}


class Shared:
    def _field(self, pointer, offset):
        base = self.u32(pointer)
        return self.s32(base + offset) if base & 0x9FFFFFFF == base and base >= 0x80000000 else -1
    def scene(self): return self._field(SEQUENCE, 0x2A8)
    def mode(self): return self._field(PROGRESS, 0x38)
    def seed(self): return struct.unpack(">4I", self.read(SEED, 16))


class Original(Shared, Dolphin):
    name = "original"

    def __init__(self, dolphin, disc, folder, save, display):
        shutil.copytree(save, folder)
        super().__init__(dolphin, disc, folder, display=display, speed=0, wide=False)

    def press(self, button, hold=6, after=0):
        # The original wants the remote sideways, where 2 confirms and 1 cancels. The recomp's stand-in controls
        # use A and B. Scripts are written with A and B.
        super().press({"A": "2", "B": "1"}.get(button.upper(), button), hold, after)


class Recomp(Shared):
    name = "recomp"

    def __init__(self, build, disc, folder, save, display, skip_shaders=False, mods=None, boards=None, scale=1.0, unlock=False, extra=None, chat="normal", trades=0):
        self.chat = chat      # as in the original, and not off as it is by default
        self.trades = trades  # offers to the same player per turn; 0 is no limit, as in the original and by default
        self.unlock = unlock  # every board and character; not by default, to look like the original
        self.scale = scale    # of the picture: a small one is quicker where nobody looks at it
        self.build, self.disc, self.folder, self.save, self.display = build, disc, os.path.abspath(folder), save, display
        self.skip_shaders, self.mods, self.boards, self.sequence, self.fds = skip_shaders, mods, boards, 0, None
        self.extra = extra or {}

    def start(self):
        f = self.folder
        os.makedirs(f + "/shots")
        data = f + "/WiiCompiled"
        shutil.copytree(self.save + "/Wii", f + "/nand")
        # Dolphin keeps the save under a disc title (00010000); the recomp looks under 00010004.
        titles = f + "/nand/title"
        shutil.copytree(titles + "/00010000/53543745", titles + "/00010004/53543745", dirs_exist_ok=True)
        os.makedirs(data)
        fonts = os.environ.get("FONTS", os.path.expanduser("~/testloop/dolphin/dolphin/Sys/GC"))
        for font in ("font_western.bin", "font_japanese.bin"):
            shutil.copy(os.path.join(fonts, font), data)
        if self.mods: shutil.copytree(self.mods, data + "/mods")
        if self.boards: shutil.copytree(self.boards, data + "/boards")
        flag = str(self.skip_shaders).lower()
        open(data + "/Config.toml", "w").write(
            '[video]\nwidescreen = false\nforce_aspect = false\nresolution_multiplier = %s\n'
            'display_mode = "windowed"\ngraphics_api = "vulkan"\nskip_unready_pipelines = %s\nvsync = false\n'
            '[network]\nenabled = false\n[controller]\nsteam_input_override = false\n[discord]\nenabled = false\n'
            '[match_log]\nenabled = true\n[unlock]\neverything = %s\n[chat]\ncharacters = "%s"\n[trades]\noffers_per_turn = %d\n[paths]\ndvd_root = "%s"\nnand_root = "%s"\n' % (self.scale, flag, str(self.unlock).lower(), self.chat, self.trades, self.disc, f + "/nand"))
        return self.launch()

    def launch(self):
        """Also starts the game again after stop, with its settings and saved games."""
        f = self.folder
        self.xvfb = subprocess.Popen(["Xvfb", self.display, "-screen", "0", "640x480x24"],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        self.keys = f + "/keys"
        env = dict(os.environ, DISPLAY=self.display, XDG_DATA_HOME=f, AURORA_ALLOW_CPU="1", SDL_VIDEODRIVER="x11",
                   SDL_AUDIODRIVER="dummy", VK_ICD_FILENAMES=glob.glob("/usr/share/vulkan/icd.d/lvp*.json")[0],
                   FS_TEST_SHOTS=f + "/shots", FS_TEST_KEYS=self.keys, FS_TEST_AUDIO=f + "/sound", FS_TRACE="1",
                   FS_TEST_STATE=f + "/state",
                   FS_TEST_REMOTE="1",    # the original's button pictures, to compare with Dolphin
                   XDG_CACHE_HOME=f + "/cache", **self.extra)
        self.log = open(f + "/run.log", "a")
        self.p = subprocess.Popen([self.build + "/WiiCompiled"], cwd=f, env=env, stdout=self.log, stderr=subprocess.STDOUT)
        for _ in range(300):
            if self._find_memory(): return self
            if not self.alive(): break
            time.sleep(0.1)
        raise RuntimeError("the recomp stopped or never made its memory (exit code %s)" % self.p.poll())

    def alive(self): return self.p.poll() is None

    def stop(self):
        if self.alive():
            self.p.send_signal(signal.SIGTERM)
            try: self.p.wait(5)
            except subprocess.TimeoutExpired: self.p.kill()
        self.xvfb.terminate()
        self.xvfb.wait()    # it leaves its number free for the next one

    # guest memory: each block is a memfd; MEM1 is under 32 MB and MEM2 is over it
    def _find_memory(self):
        found = {}
        for fd in glob.glob("/proc/%d/fd/*" % self.p.pid):
            try:
                if "wiicompiled-guest-ram" in os.readlink(fd):
                    size = os.stat(fd).st_size
                    if size >= 24 << 20: found["mem1" if size <= 32 << 20 else "mem2"] = fd
            except OSError: pass
        if len(found) < 2: return False
        self.fds = {k: os.open(v, os.O_RDWR) for k, v in found.items()}
        return True

    def _at(self, a): return (self.fds["mem2" if a & 0x10000000 else "mem1"], a & 0x0FFFFFFF)
    def read(self, a, n): fd, o = self._at(a); return os.pread(fd, n, o)
    def write(self, a, b): fd, o = self._at(a); os.pwrite(fd, b, o)
    u32, s32, cstr, board, frame = Dolphin.u32, Dolphin.s32, Dolphin.cstr, Dolphin.board, Dolphin.frame
    wait_frames = Dolphin.wait_frames

    def press(self, button, hold=4, after=0):
        self.sequence += 1
        with open(self.keys + ".tmp", "w") as f: f.write("%d %x %d\n" % (self.sequence, BUTTONS[button.upper()], hold))
        os.replace(self.keys + ".tmp", self.keys)
        if after: self.wait_frames(after)

    def shot(self, path):
        subprocess.run(["import", "-display", self.display, "-window", "root", path], check=True)
