#!/usr/bin/env python3
"""build_kit.py TARGET OUT --tree DIR [--work DIR] [--llvm DIR] [--cmake=-DNAME=VALUE ...]

Makes the "kit" that an installer brings along: everything a player's computer needs to make the game from the player's
own disc, with all that does not depend on the disc compiled already.

TARGET is windows-x64 (made on Linux), linux-x64 or macos-arm64. DIR is a WiiCompiled checkout that recomp/setup.sh has
prepared with SOURCE_ONLY=1. Nothing from the game is needed or used here.

How it works: it configures the normal build with an empty stand-in for the translated game, compiles everything except
that, and writes down how the build would have compiled and linked the real thing (kit.json). The setup program follows
that recipe (app/suit_yourself/build.py).
"""
import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

import linux_parts
import mac_parts
import notices
import windows_parts

HERE = Path(__file__).resolve().parent
RECOMP = HERE.parent / "recomp"
PINS = json.loads((HERE / "pins.json").read_text())
RIDS = {"windows-x64": "win-x64", "linux-x64": "linux-x64", "macos-arm64": "osx-arm64"}
HEADER = "guest_abi/guest_abi_pch.h"


def run(*command, **options):
    print("+", " ".join(str(part) for part in command)[:300], flush=True)
    return subprocess.run([str(part) for part in command], check=True, **options)


def output(*command, **options):
    return run(*command, stdout=subprocess.PIPE, text=True, **options).stdout


def download(pin, folder):
    url, right = pin
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / url.rsplit("/", 1)[1]
    if not path.is_file():
        print("downloading", url, flush=True)
        with urllib.request.urlopen(url) as answer, open(path.with_suffix(".part"), "wb") as file:
            shutil.copyfileobj(answer, file)
        path.with_suffix(".part").rename(path)
    found = hashlib.sha256(path.read_bytes()).hexdigest()
    if found != right:
        sys.exit(f"{path} has checksum {found}, not {right}")
    return path


def unpack(archive, folder):
    """Unpacks an archive that has one folder at its top, without that folder."""
    if folder.is_dir():
        return folder
    new = folder.with_name(folder.name + ".new")
    shutil.rmtree(new, ignore_errors=True)
    if archive.suffix in (".zip", ".nupkg"):
        with zipfile.ZipFile(archive) as file:
            file.extractall(new)
    else:
        with tarfile.open(archive) as file:
            # Old versions of Python, such as the one of Apple's tools, don't know filters.
            file.extractall(new, **({"filter": "tar"} if hasattr(tarfile, "tar_filter") else {}))
    inside = list(new.iterdir())
    if len(inside) == 1 and inside[0].is_dir():
        inside[0].rename(folder)
        new.rmdir()
    else:
        new.rename(folder)
    return folder


def host():
    return {"linux": "linux-x64", "darwin": "macos-arm64", "win32": "windows-x64"}[sys.platform]


class Kit:
    def __init__(self, options):
        self.target, self.out = options.target, options.out.absolute()
        self.tree, self.work = options.tree.absolute(), options.work.absolute()
        self.options = options
        self.linux = self.target.startswith("linux")
        self.windows, self.mac = self.target.startswith("windows"), self.target.startswith("macos")
        self.downloads = self.work / "downloads"
        self.build = self.work / ("build-" + self.target)
        self.object = ".obj" if self.windows else ".o"
        self.llvm = options.llvm.absolute() if options.llvm else unpack(
            download(PINS["llvm"][host()], self.downloads), self.work / ("llvm-" + host()))

    # Compiling what does not depend on the game

    def stand_in(self):
        """An empty translated game, so that the build can be configured."""
        generated = self.tree / "generated"
        shards = generated / "build_shards"
        for name in ("base_common/shard_empty.cpp", "base_registration/registration_empty.cpp"):
            path = shards / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('#include "guest_abi/guest_abi.h"\n')
        root = shards.as_posix()
        (shards / "shards.cmake").write_text(
            f'set(MKW_TRANSLATED_SHARD_ROOT "{root}")\nset(MKW_TRANSLATED_GUEST_REGION 3)\n'
            + "".join(f"set({name} {count})\n" for name, count in (
                ("MKW_BASE_FUNCTION_COUNT", 1), ("MKW_SHARED_BASE_FUNCTION_COUNT", 1),
                ("MKW_PORTABLE_SHARED_BASE_FUNCTION_COUNT", 1), ("MKW_PROFILE_SENSITIVE_TARGET_COUNT", 0),
                ("MKW_PROFILE_SENSITIVE_CALLER_COUNT", 0), ("MKW_RETRO_REWIND_FUNCTION_COUNT", 0)))
            + f'set(MKW_BASE_COMMON_SHARDS "{root}/base_common/shard_empty.cpp")\n'
            + f'set(MKW_BASE_REGISTRATION_SOURCES "{root}/base_registration/registration_empty.cpp")\n'
            + "set(MKW_HAVE_RETRO_REWIND_SHARDS OFF)\n")
        # The same two numbers that the translator takes from the project file.
        project = (RECOMP / "project/recomp.yml").read_text()
        sda, sda2 = (re.search(rf"^\s*{name}: (0x\w+)", project, re.M)[1] for name in ("sda_base", "sda2_base"))
        (generated / "RuntimeConfig.h").write_text(
            f"#pragma once\n#include <cstdint>\nnamespace RuntimeConfig {{\nconstexpr uint32_t SDA1_BASE = {sda}u;\n"
            f"constexpr uint32_t SDA2_BASE = {sda2}u;\n}}\n")

    def configure(self):
        arguments = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DMKW_BUILD_PRODUCTS=ON", "-DMKW_BUILD_PLATFORM_TESTS=OFF",
                     "-DAURORA_DAWN_PROVIDER=package", "-DAURORA_SDL3_PROVIDER=vendor",
                     # The profile was recorded from Mario Kart Wii, and only fits that.
                     "-DMKW_TRANSLATED_PGO=OFF",
                     # Fonts can be packed in ways that ours isn't; don't pick up more libraries of this computer for that.
                     *(f"-DFT_DISABLE_{name}=ON" for name in ("BZIP2", "PNG", "HARFBUZZ", "BROTLI"))]
        if self.target in PINS["dawn"]:    # Aurora itself only knows the checksum of the one for Windows.
            arguments.append(f"-DAURORA_DAWN_PACKAGE_URL_HASH=SHA256={PINS['dawn'][self.target]}")
        # Error messages have the names of source files in them; not the folders of the computer that made the installer.
        short = f"-ffile-prefix-map={self.work}=. -ffile-prefix-map={self.tree}=."
        if self.windows:
            prefix = self.llvm / "bin/x86_64-w64-mingw32"
            # Windows does not mind capital letters in the names of its headers, other systems do.
            names = self.work / "header-names"
            names.mkdir(parents=True, exist_ok=True)
            (names / "Windows.h").write_text("#include <windows.h>\n")
            arguments += ["-DCMAKE_SYSTEM_NAME=Windows", "-DCMAKE_SYSTEM_PROCESSOR=x86_64",
                          f"-DCMAKE_C_COMPILER={prefix}-clang", f"-DCMAKE_CXX_COMPILER={prefix}-clang++",
                          f"-DCMAKE_RC_COMPILER={prefix}-windres", f"-DCMAKE_C_FLAGS={short}", f"-DCMAKE_CXX_FLAGS=-idirafter {names} {short}",
                          f"-DMKW_CPPWINRT_INCLUDE_DIR={self.options.cppwinrt or self.cppwinrt()}"]
        if self.linux:
            flags = " ".join([*linux_parts.host_flags(), short])
            arguments += [f"-DCMAKE_C_COMPILER={self.llvm}/bin/clang", f"-DCMAKE_CXX_COMPILER={self.llvm}/bin/clang++",
                          f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_CXX_FLAGS={flags}",
                          "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -static-libstdc++ -static-libgcc"]
        if self.mac:
            # The parts that are compiled here must also run on the oldest Mac with Apple's chips, not only on one like this.
            rules = self.tree / "runtime/cmake/RuntimeLibrary.cmake"
            text = rules.read_text()
            if "-mcpu=native" not in text and "-mcpu=apple-m1" not in text:
                sys.exit(f"{rules} does not choose the processor as expected")
            rules.write_text(text.replace("-mcpu=native", "-mcpu=apple-m1"))
            arguments += ["-DCMAKE_OSX_ARCHITECTURES=arm64", f"-DCMAKE_OSX_DEPLOYMENT_TARGET={mac_parts.DEPLOYMENT}"]
            arguments += [f"-DCMAKE_{language}_FLAGS={short}" for language in ("C", "CXX", "OBJC", "OBJCXX")]
        run("cmake", "-S", self.tree / "runtime", "-B", self.build, *arguments, *self.options.cmake)

    def cppwinrt(self):
        """Headers for one Windows feature (pausing the music while another program plays some)."""
        out = self.work / "cppwinrt"
        if not out.is_dir():
            tool = unpack(download(PINS["cppwinrt"]["tool"], self.downloads), self.work / "cppwinrt-tool")
            contracts = unpack(download(PINS["cppwinrt"]["contracts"], self.downloads), self.work / "winrt-contracts")
            # It takes a path that begins with a slash for an option, so give it paths from here.
            command = [tool / "bin/cppwinrt.exe", "-in", (contracts / "ref/netstandard2.0").relative_to(self.work), "-out", out.name]
            run(*([] if sys.platform == "win32" else ["wine"]), *command, cwd=self.work)
        return out

    def commands(self):
        return output("ninja", "-C", self.build, "-t", "commands", "WiiCompiled").splitlines()

    def compile(self):
        commands = self.commands()
        self.link_line = commands[-1]
        self.shard_line = next(line for line in commands if "shard_empty.cpp" in line and " -c " in line)
        self.parse_link()
        wanted = [name for name in dict.fromkeys(self.objects + self.archives) if (self.build / name).is_relative_to(self.build)]
        run("ninja", "-C", self.build, *wanted)
        if self.mac:
            self.mac_imports()

    def link_words(self, probe):
        """How to link the finished parts without the game."""
        words = []
        for part in self.link:
            if isinstance(part, tuple):
                words.append(part[1])
            elif part not in ("{objects}", "{library}"):
                words.append(str(probe) if part == "{output}" else part)
        return words

    def mac_imports(self):
        """Finds out which names the finished parts take from which of Apple's libraries."""
        probe = self.build / "probe"
        run(self.compiler_here, *self.link_words(probe), "-Wl,-undefined,dynamic_lookup", cwd=self.build)
        self.imports = mac_parts.imports(probe)

    # Writing down how the game is put together

    def parse_link(self):
        """Splits the last command of the build into the program's parts and the files that belong beside it."""
        steps = [shlex.split(step) for step in self.link_line.split(" && ")]
        link = next(step for step in steps if "clang++" in step[0] or "c++" in step[0])
        self.compiler_here = link[0]
        self.copies = [step for step in steps if len(step) > 3 and step[1] == "-E" and step[2].startswith("copy")]
        self.objects, self.archives, self.link = [], [], []
        parts = iter(link[1:])
        for part in parts:
            if part == "-o":
                next(parts)
                self.link += ["-o", "{output}"]
            elif part == "-idirafter":
                next(parts)
            elif part == "-Xlinker":    # newer versions of CMake also ask for a list of the files that were used
                word = next(parts)
                if not word.startswith("--dependency-file"):
                    self.link += [part, word]
            elif part.startswith("-Wl,--out-implib") or "-image-version" in part or part.startswith("--rsp-quoting"):
                pass
            elif part.endswith((self.object, ".res")):
                if "mkw_base_registration" in part or "guest_symbol_table" in part or "mkw_base_shared" in part:
                    if "{objects}" not in self.link:
                        self.link.append("{objects}")
                else:
                    self.objects.append(part)
                    self.link.append(("object", part))
            elif part.endswith("libmkw_base_shared.a"):
                self.link.append("{library}")
            elif re.search(r"\.(a|lib|so(\.[\w.-]+)?|dylib)$", part) and not part.startswith("-"):
                self.archives.append(part)
                self.link.append(("archive", part))
            else:
                self.link.append(part)
        if "{objects}" not in self.link or "{library}" not in self.link:
            sys.exit("the build's last command does not look as expected:\n" + self.link_line)

    def place(self, path, folder, names):
        """Copies one file into the kit under a name of its own, once."""
        source = (self.build / path).resolve()
        if source not in names:
            name = source.name
            number = 1
            while (folder / name).exists():
                number += 1
                name = f"{number}-{source.name}"
            folder.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, folder / name)
            names[source] = name
        return names[source]

    def linux_recipe(self, flags, link):
        """The same with the system's files that the kit has: see linux_parts.py."""
        clang, system = self.llvm / "bin/clang++", self.out / "tools/system"
        flags = [flag for flag in flags if not flag.startswith("--gcc-install-dir")]
        linux_parts.headers(clang, flags, self.tree, HEADER, system, self.out)
        linux_parts.libraries(self.compiler_here, self.link_words(self.build / "probe"), self.build, system)
        link = [word for word in link if not word.startswith(("--gcc-install-dir", "-Wl,-rpath"))] + ["-Wl,-rpath,$ORIGIN"]
        linux_parts.newer_names(clang, self.out / "objects/newer_names.o")
        link.append("{kit}/objects/newer_names.o")
        # Libraries of our own that aren't inside the program go beside it, under the names that it asks for.
        for library in (self.out / "lib").glob("*.so*"):
            name = re.search(r"SONAME.*\[(.+)\]", output(self.llvm / "bin/llvm-readelf", "-d", library))[1]
            shutil.copy(library, self.out / "product" / name)
        return linux_parts.kit_flags() + flags, linux_parts.kit_flags() + link

    def mac_recipe(self, flags, link):
        """The same for a Mac without Apple's developer files: see mac_parts.py."""
        words = iter(flags)
        flags = []
        for word in words:
            if word in ("-arch", "-isysroot"):
                next(words)
            elif not word.startswith("-mmacosx-version-min"):
                flags.append(word)
        clang = self.llvm / "bin/clang++"
        headers = self.out / "tools/headers"
        mac_parts.headers(clang, flags, self.tree, HEADER, headers)
        major = max((self.llvm / "lib/clang").iterdir()).name
        flags = [f"--target={mac_parts.TARGET}", "-nostdinc", "-isystem", "{kit}/tools/headers/c++/v1", "-isystem",
                 f"{{kit}}/tools/llvm/lib/clang/{major}/include", "-isystem", "{kit}/tools/headers", *flags]
        mac_parts.helpers(self.compiler_here, self.out / "objects/helpers.o")
        names = mac_parts.stubs(self.imports, self.out / "tools/system")
        for library in (self.out / "lib").glob("*.dylib"):
            # Looked for beside the program from now on, not in the folder where it was built.
            run("install_name_tool", "-id", "@executable_path/" + library.name, library)
            run("codesign", "--force", "--sign", "-", library)
            shutil.copy(library, self.out / "product")
        parts = ["-arch", "arm64", "-platform_version", "macos", mac_parts.DEPLOYMENT, mac_parts.sdk_version(),
                 "-dead_strip", "-o", "{output}", "{kit}/objects/helpers.o"]
        words = iter(link)
        given = []    # words for the linker itself, and our files; the compiler's own words are left out
        for word in words:
            if word.startswith("-Wl,"):
                given += word.split(",")[1:]
            elif word == "-Xlinker":
                given.append(next(words).replace("\\$", "$"))    # no shell reads it any more
            elif word.startswith("{") and word != "{output}":
                given.append(word)
        words = iter(given)
        weak = set()    # what the oldest macOS lacks; the game must also start without it
        for word in words:
            if word == "-weak_framework":
                weak.add(next(words) + ".tbd")
            elif word in ("-framework", "-rpath"):    # lists of names come below; our libraries are beside the program
                next(words)
            else:
                parts.append(word)
        # The information that the Finder and the Dock read, which is inside the program.
        plist = shutil.copy(RECOMP / "runtime/resources/Info.plist", self.out / "objects") \
            if (RECOMP / "runtime/resources/Info.plist").is_file() else shutil.copy(self.tree / "runtime/resources/Info.plist", self.out / "objects")
        parts = [("{kit}/objects/" + Path(plist).name) if part.endswith("Info.plist") else part for part in parts]
        for name in names:
            parts += [*(["-weak_library"] if name in weak else []), "{kit}/tools/system/" + name]
        return flags, parts

    def recipe(self):
        link, names = [], {}
        for part in self.link:
            if isinstance(part, tuple):
                folder = "objects" if part[0] == "object" else "lib"
                link.append("{kit}/%s/%s" % (folder, self.place(part[1], self.out / folder, names)))
            else:
                link.append(part)

        words = iter(shlex.split(self.shard_line)[1:])
        flags = []
        for word in words:
            if word in ("-o", "-c", "-MF", "-MT"):
                next(words)
            elif word == "-Xclang":    # only the precompiled header is given this way
                next(words)
            elif word in ("-MD", "-Winvalid-pch"):
                pass
            elif word == "-idirafter":
                next(words)
            else:
                flags.append(word)
        flags = [flag.replace(self.tree.as_posix(), "{tree}").replace("{tree}/runtime/..", "{tree}") for flag in flags]
        if self.linux:
            flags, link = self.linux_recipe(flags, link)
        if self.mac:
            flags, link = self.mac_recipe(flags, link)
        flags, link = ([word for word in words if not word.startswith("-ffile-prefix-map=")] for words in (flags, link))
        for word in flags + link:
            if str(self.work) in word or str(self.tree) in word:
                sys.exit(f"the recipe has a path of this computer in it: {word}")
        return flags, link

    # Filling the kit

    def sources(self):
        """What the translator and the compiler read: our own and WiiCompiled's source code."""
        out = self.out / "source"
        for name in ("runtime/include", "runtime/src", "aurora-main/include"):
            shutil.copytree(self.tree / name, out / name)
        for name in ("LICENSE", "LICENSE.md", "COPYING"):
            if (self.tree / name).is_file():
                shutil.copy(self.tree / name, out)
        project = out / "projects/fortune-street"
        project.mkdir(parents=True)
        shutil.copy(RECOMP / "project/recomp.yml", project)
        scripts = self.out / "scripts"
        scripts.mkdir()
        for name in ("make_map.py", "patch_dol.py", "find_functions.py"):
            shutil.copy(RECOMP / "tools" / name, scripts)

    def product(self):
        """The files that belong beside the finished program."""
        out = self.out / "product"
        out.mkdir()
        for _, _, kind, *names in self.copies:
            *sources, to = names
            if Path(to).name == "Info.plist":    # for the .app of the normal build; beside the program it upsets its signature
                continue
            if kind == "copy_directory":
                shutil.copytree(self.build / sources[0], out / Path(to).name, dirs_exist_ok=True)
            else:
                for source in sources:
                    shutil.copyfile(self.build / source, out / (Path(source).name if (Path(to).is_dir() or len(sources) > 1)
                                                                else Path(to).name))

    def compiler(self):
        """The part of the compiler that this one job needs."""
        source = unpack(download(PINS["llvm"][self.target], self.downloads), self.work / ("llvm-" + self.target))
        out = self.out / "tools/llvm"
        program = ".exe" if self.windows else ""
        clang = next(path.name for path in (source / "bin").glob("clang-[0-9]*" + program) if re.fullmatch(r"clang-\d+(\.exe)?", path.name))
        major = re.search(r"\d+", clang)[0]
        wanted = [f"bin/{clang}", f"bin/llvm-ar{program}", f"lib/clang/{major}/include"]
        if self.windows:
            wanted += ["bin/x86_64-w64-mingw32-clang++.exe", "bin/ld.lld.exe", "bin/libLLVM-*.dll", "bin/libclang-cpp.dll",
                       "bin/libc++.dll", "bin/libunwind.dll", "bin/libwinpthread-1.dll", "bin/x86_64-w64-windows-gnu.cfg",
                       "bin/mingw32-common.cfg", f"lib/clang/{major}/lib/windows/libclang_rt.builtins-x86_64.a",
                       "x86_64-w64-mingw32/lib", "include/c++/v1", "include/sys", "include/sec_api", "include/psdk_inc"]
            # The C headers, without the large ones for Windows programs, which the game's own code never uses.
            wanted += [f"include/{path.name}" for path in (source / "include").glob("*.[hi]*")
                       if path.stat().st_size < 100_000 and not path.name.startswith("windows.")]
            name = "x86_64-w64-mingw32-clang++"
        elif self.mac:
            wanted += ["bin/lld", "lib/libLLVM*.dylib", "lib/libclang-cpp*.dylib"]
            name = clang
        else:
            wanted += ["bin/ld.lld", "bin/lld", "lib/libLLVM*.so*", "lib/libclang-cpp*.so*"]
            name = clang
        wanted.append("LICENSE.TXT")
        for pattern in wanted:
            for path in source.glob(pattern):
                to = out / path.relative_to(source)
                to.parent.mkdir(parents=True, exist_ok=True)
                if path.is_dir() and not path.is_symlink():
                    shutil.copytree(path, to, symlinks=not self.windows, dirs_exist_ok=True,
                                    ignore=shutil.ignore_patterns("__cxx03"))
                else:
                    shutil.copy(path, to, follow_symlinks=self.windows)
        return name

    def tools(self):
        run("dotnet", "publish", "-c", "Release", self.tree / "translator/src/Translator.Cli", "-r", RIDS[self.target],
            "--self-contained", "true", "-p:InvariantGlobalization=true", "-p:DebugType=none", "-o", self.out / "tools/translator")
        nod = self.out / ("tools/nodtool" + (".exe" if self.windows else ""))
        shutil.copyfile(download(PINS["nodtool"][self.target], self.downloads / ("nod-" + self.target)), nod)
        nod.chmod(0o755)
        if self.windows:
            basic = ["vcruntime140.dll", "vcruntime140_1.dll"]
            windows_parts.runtime(download(PINS["vcruntime"][self.target], self.downloads),
                                  {self.out / "tools": basic, self.out / "product": [*basic, "msvcp140.dll", "msvcp140_atomic_wait.dll"]})
            windows_parts.check(self.llvm / "bin/llvm-readobj", self.out)
        if self.linux:
            linux_parts.openssl(self.out / "tools/openssl")
        for name, pin in PINS["fonts"].items():
            (self.out / "fonts").mkdir(exist_ok=True)
            shutil.copy(download(pin, self.downloads), self.out / "fonts" / name)
        shutil.copy(RECOMP / "runtime/resources/WiiCompiled.png", self.out / "icon.png")

    def notices(self):
        pinned = {name: download(pin, self.downloads / ("license-" + name)) for name, pin in PINS["licenses"].items()}
        llvm = self.work / ("llvm-" + self.target)
        notices.collect(self.out / "licenses", self.tree, self.build, llvm, self.target, pinned,
                        {"version": self.options.version,
                         "base": output("git", "-C", self.tree, "rev-parse", "--short=8", "HEAD").strip()})

    def make(self):
        if self.out.exists():
            sys.exit(f"{self.out} exists already")
        self.stand_in()
        self.configure()
        self.compile()
        self.out.mkdir(parents=True)
        self.sources()
        self.product()
        flags, link = self.recipe()
        compiler = self.compiler()
        self.tools()
        self.notices()
        self.finish(compiler, flags, link)

    def finish(self, compiler, flags, link):
        # What the compiled translation depends on besides itself: the compiler, the way it's called, and these headers.
        here = [flag.replace("{tree}", self.tree.as_posix()).replace("{kit}", self.out.as_posix()) for flag in flags]
        clang = self.llvm / "bin/clang++" if self.mac or self.linux else shlex.split(self.shard_line)[0]
        header = self.tree / "runtime/include" / HEADER
        used = output(clang, *here, "-MM", "-x", "c++", header).replace("\\\n", " ").split()[1:]
        if self.linux:    # Do the kit's own libraries suffice? This is how players' computers link, only without the game.
            known = {"{objects}": [], "{library}": [], "{output}": ["/dev/null"]}
            words = [word for part in link for word in known.get(part, [part.replace("{kit}", self.out.as_posix())])]
            run(clang, *words, *(f"-Wl,--defsym={name}=0" for name in linux_parts.FROM_THE_GAME), stdout=subprocess.DEVNULL)
        state = hashlib.sha256(json.dumps([PINS["llvm"][self.target], flags]).encode())
        for path in sorted(used):
            state.update(Path(path).read_bytes())
        recipe = {"id": "", "version": self.options.version, "target": self.target, "compiler": compiler, "header": HEADER,
                  "linker": ["lld", "-flavor", "darwin"] if self.mac else [compiler] if self.windows else [compiler, "--driver-mode=g++"],
                   "compile": flags, "compile_id": state.hexdigest(), "link": link}
        # The kit's name for itself is made from all its files, so that every change makes players' games be built again.
        state = hashlib.sha256(json.dumps(recipe).encode())
        for path in sorted(self.out.rglob("*")):
            if path.is_file():
                state.update(path.relative_to(self.out).as_posix().encode() + hashlib.sha256(path.read_bytes()).digest())
        recipe["id"] = state.hexdigest()[:16]
        (self.out / "kit.json").write_text(json.dumps(recipe, indent=1))
        size = sum(path.stat().st_size for path in self.out.rglob("*") if path.is_file())
        print(f"{self.out}: {size / 1e6:.0f} MB, id {recipe['id']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("target", choices=RIDS)
    parser.add_argument("out", type=Path)
    parser.add_argument("--tree", type=Path, required=True)
    parser.add_argument("--work", type=Path, default=Path("kit-work"))
    parser.add_argument("--llvm", type=Path, help="the compiler to use here, already unpacked")
    parser.add_argument("--cppwinrt", type=Path, help="C++/WinRT headers, already made")
    parser.add_argument("--version", default="0.0.0")
    parser.add_argument("--cmake", action="append", default=[], help="one more argument for CMake")
    Kit(parser.parse_args()).make()


if __name__ == "__main__":
    main()
