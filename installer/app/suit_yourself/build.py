"""Makes the game from the player's disc: translates its program, compiles that and puts it together with the parts
that the installer brings along finished. installer/build_kit.py writes the recipe (kit.json) that this follows."""
import hashlib
import os
import re
import shutil
import sys
import threading
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from .places import WINDOWS
from .run import Problem

BROKEN = ("Something went wrong while making the game. Try again. If it happens again, send the details "
          "to the people who make Suit Yourself.")
FULL = "There is not enough free space on this computer. Suit Yourself needs about 3 GB."
MEMORY_PER_JOB = 700 << 20


def memory():
    """Bytes of memory in this computer, or None when it can't be told."""
    try:
        if WINDOWS:
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [
                    (name, ctypes.c_ulonglong) for name in "total free page_total page_free virtual virtual_free extra".split()]
            status = Status(length=ctypes.sizeof(Status))
            return status.total if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)) else None
        return os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES")
    except (OSError, ValueError, AttributeError):
        return None


def jobs():
    wanted = int(os.environ.get("SUIT_YOURSELF_JOBS") or 0) or os.cpu_count() or 2
    total = memory()
    # Leave 2 GB for everything else that is running.
    return max(1, min(wanted, (total - (2 << 30)) // MEMORY_PER_JOB) if total else wanted)


class Build:
    def __init__(self, places, run, progress):
        self.places, self.run, self.progress = places, run, progress
        self.recipe = places.recipe
        self.tree = places.work / "tree"
        self.objects = places.work / "objects"

    def tool(self, *command, **options):
        code, lines = self.run(command, cwd=self.tree, **options)
        if code:
            text = "\n".join(lines)
            raise Problem(FULL if "no space left" in text.lower() or "not enough space" in text.lower() else BROKEN)
        return lines

    def everything(self):
        self.progress.begin("translate")
        self.prepare()
        self.translate()
        self.progress.begin("build")
        objects = self.compile()
        self.progress.begin("finish")
        self.link(objects)
        self.places.write_state(built=self.recipe["id"], version=self.recipe["version"])
        self.clean(objects)
        self.progress.at(1)

    def prepare(self):
        shutil.rmtree(self.tree, ignore_errors=True)
        shutil.copytree(self.places.kit / "source", self.tree, copy_function=shutil.copyfile)
        self.project = self.tree / "projects/fortune-street"
        (self.project / "private").mkdir(parents=True, exist_ok=True)

    def script(self, name, *arguments):
        # -B: a file that Python adds to the Mac app would break its signature.
        self.tool(sys.executable, "-I", "-B", self.places.kit / "scripts" / name, *arguments)

    def translator(self, command, *arguments, **options):
        env = {**os.environ, "DOTNET_CLI_TELEMETRY_OPTOUT": "1", "DOTNET_gcServer": "0"}
        openssl = self.places.kit / "tools/openssl"
        if openssl.is_dir():    # only in the Linux version: see linux_parts.py
            env["LD_LIBRARY_PATH"] = str(openssl)
        self.tool(self.places.program("translator/Translator.Cli"), command, *arguments,
                  "--project", "projects/fortune-street/recomp.yml", env=env, **options)

    def translate(self):
        """The same steps as recomp/setup.sh."""
        disc, project = self.places.disc, self.project
        names, dol = project / "MAP.txt", project / "private/main.dol"

        def functions():
            self.script("patch_dol.py", disc / "sys/main.dol", self.tree, names, dol)
            self.translator("translate-recursive", "0x80004050", "--outdir", "generated/functions", "--output-metadata",
                            "generated/base_translation_output.json", "--prune-stale", "--native-source-dir", "runtime/src",
                            "--emit-build-shards", "generated/build_shards", watch=self.progress.translator())
        self.script("make_map.py", disc / "files/main.sel", names)
        functions()
        self.progress.begin("again")
        # The first pass shows which code the disc's own list misses; the second includes it.
        self.script("find_functions.py", dol, names, "generated/functions")
        functions()
        self.translator("generate-data-init")

    def flags(self):
        return [flag.replace("{tree}", self.tree.as_posix()).replace("{kit}", self.places.kit.as_posix())
                for flag in self.recipe["compile"]]

    def compiler(self):
        return self.places.program("llvm/bin/" + self.recipe["compiler"])

    def compile(self):
        generated = self.tree / "generated"
        # The translator lists what belongs to the game itself; the folder also has parts for a mod of Mario Kart's.
        lists = dict(re.findall(r"^set\((MKW_BASE_\w+)\n(.*?)\)", (generated / "build_shards/shards.cmake").read_text("utf-8"), re.M | re.S))
        common, *others = [[Path(name) for name in re.findall(r'"([^"]+)"', lists.get(key, ""))] for key in (
            "MKW_BASE_COMMON_SHARDS", "MKW_BASE_PORTABLE_SENSITIVE_SHARDS", "MKW_BASE_REGISTRATION_SOURCES")]
        shards = common + others[0] + others[1]
        data = [generated / name for name in ("data_sections_init.cpp", "data_sections_init_blobs.S", "guest_symbol_table.cpp")]
        if len(shards) < 20 or not all(path.is_file() for path in data):
            self.run.log(f"{len(shards)} shards")
            raise Problem(BROKEN)
        self.objects.mkdir(parents=True, exist_ok=True)
        header = self.tree / "translated.h"
        header.write_text('#include "%s"\n' % self.recipe["header"])
        self.pch = self.places.work / "translated.pch"
        self.tool(self.compiler(), *self.flags(), "-x", "c++-header", header, "-o", self.pch)

        # An update only compiles what changed.
        targets = {path: self.objects / (self.key(path) + ".o") for path in shards + data}
        new_ones = [path for path in shards if not targets[path].is_file()]
        total = sum(path.stat().st_size for path in new_ones)
        done, finished, lock = 0, 0, threading.Lock()
        self.progress.at(0, until=0.05, seconds=10, count=f"0 of {len(new_ones)} parts" if new_ones else "")

        def one(source, use_pch):
            nonlocal done, finished
            target = targets[source]
            if not (use_pch and target.is_file()):
                new = target.with_suffix(".new")
                code, lines = self.run([self.compiler(), *self.flags(), *(["-include-pch", self.pch] if use_pch else []),
                                        "-c", source, "-o", new], quiet=True, cwd=self.tree)
                if code:
                    self.run.log(f"{source.name} failed with {code}")
                    full = "no space left" in "\n".join(lines).lower()
                    raise Problem(FULL if full else BROKEN)
                os.replace(new, target)
                if use_pch:
                    with lock:
                        done += source.stat().st_size
                        finished += 1
                        self.progress.steady(done / total, whole=True, count=f"{finished} of {len(new_ones)} parts")
            return source, target

        count = jobs()
        self.run.log(f"{len(shards)} shards, {len(new_ones)} to compile, {count} at once")
        found = {}
        pool = ThreadPoolExecutor(count)
        try:
            # The largest first, so that the last ones to finish are small.
            work = [pool.submit(one, path, False) for path in data]
            work += [pool.submit(one, path, True) for path in sorted(shards, key=lambda path: -path.stat().st_size)]
            for future in as_completed(work):
                source, target = future.result()
                found[source] = target
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise
        pool.shutdown()
        self.library = [found[path] for path in common]
        self.single = [found[path] for path in data + others[0] + others[1]]
        return self.library + self.single

    def key(self, source):
        """Names an object by what goes into it, so that an update only compiles what changed."""
        # The translator names its files by their contents, and each may have one header of its own beside it.
        state = hashlib.sha256(self.recipe["compile_id"].encode())
        state.update(source.name.encode() + source.read_bytes())
        for name in re.findall(rb'^#include "(shard_\w+\.h)"', source.read_bytes()[:4096], re.M):
            state.update((source.parent / name.decode()).read_bytes())
        return state.hexdigest()[:32]

    def link(self, objects):
        library = self.places.work / "libtranslated.a"
        library.unlink(missing_ok=True)
        # Long lists of files go through a file: Windows allows only 32,767 letters in a command.
        self.tool(self.places.program("llvm/bin/llvm-ar"), "qcs", library, "@" + self.listing("library.txt", self.library))
        new = self.places.game / ("new.exe" if WINDOWS else "new")
        self.places.game.mkdir(parents=True, exist_ok=True)
        lines = []
        for part in self.recipe["link"]:
            if part == "{objects}":
                lines += self.single
            else:
                lines.append(part.replace("{kit}", self.places.kit.as_posix()).replace("{library}", library.as_posix())
                             .replace("{output}", new.as_posix()))
        linker, *arguments = self.recipe["linker"]
        self.tool(self.places.program("llvm/bin/" + linker), *arguments, "@" + self.listing("link.txt", lines))
        self.product(new)

    def listing(self, name, lines):
        path = self.places.work / name
        path.write_text("".join('"%s"\n' % (line.as_posix() if isinstance(line, Path) else line).replace("\\", "\\\\")
                                .replace('"', '\\"') for line in lines), "utf-8")
        return path.as_posix()

    def product(self, new):
        """Puts the finished program and the files it needs in place. The player's own files are elsewhere."""
        shutil.copytree(self.places.kit / "product", self.places.game, copy_function=shutil.copyfile, dirs_exist_ok=True)
        for symbols in self.places.game.glob("new.pdb"):
            os.replace(symbols, symbols.with_name("WiiCompiled.pdb"))
        try:
            os.replace(new, self.places.game_program)
        except PermissionError:
            raise Problem("Suit Yourself is still running. Close it, and then try again.") from None

    def clean(self, objects):
        """Keeps only the compiled parts, which make the next update quick."""
        shutil.rmtree(self.tree, ignore_errors=True)
        keep = {path.name for path in objects}
        for path in self.places.work.iterdir():
            if path.is_file():
                path.unlink()
        for path in self.objects.iterdir():
            if path.name not in keep:
                path.unlink()
