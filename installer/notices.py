"""The licenses of everything in the installer that others made, as files in the kit's `licenses` folder. Used by build_kit.py.

A build stops if something that it downloaded has no license here, so that nothing new goes out without one."""
import shutil
import sys
from pathlib import Path

NAMES = ("LICENSE*", "License*", "LICENCE*", "COPYING*", "OFL.txt", "lua_LICENSE*")
# Downloaded by CMake, but without a license file of their own: Dawn's is pinned below, SQLite is in the public domain.
WITHOUT = ("dawn_prebuilt", "sqlite3")
# Which of the pinned license texts (pins.json) go with which system.
ONLY = {"DirectX-Shader-Compiler.txt": "windows", "AppImage-runtime.txt": "linux", "Apple-Public-Source-License.txt": "macos"}

READ_ME = """Suit Yourself {version}'s own code and art are free software under the GNU General Public License, version 3
(LICENSE.txt).

Its complete source code is at https://github.com/tcprescott/suit-yourself-game, under the tag v{version}.
installer/build.sh there makes this installer. It gets WiiCompiled (https://github.com/patchzyy/Wiicompiled), commit {base},
and the exact versions of all other parts from the addresses in installer/pins.json and in the build files.

Other people made much of what is in here. Their licenses are in this folder. WiiCompiled-third-party.md says which parts
WiiCompiled uses and who made them. Python's license is in the "python" folder, and the fonts' in "kit/fonts".

SQLite is in the public domain.
dxil.dll (Windows only) is Microsoft's, passed on unchanged under Microsoft's terms for the DirectX Shader Compiler.
vcruntime140*.dll and msvcp140*.dll (Windows only) are Microsoft's C++ runtime library, passed on unchanged under
Microsoft's terms for Visual Studio's distributable code.
Portions of this software are copyright (c) 2026 The FreeType Project (https://freetype.org). All rights reserved.

Nothing of Fortune Street is in the installer, and these licenses don't cover it. The original game remains under its
owners' copyright, also the parts of it that are in the game made from your disc. So don't pass that finished game on.
Suit Yourself is not made or endorsed by Nintendo or Square Enix.
"""


def files(folder):
    return sorted({path for name in NAMES for path in folder.glob(name) if path.is_file()})


def collect(out, tree, build, llvm, target, pinned, read_me):
    """`pinned` is {name: file}: license texts of parts that come without one."""
    out.mkdir(parents=True)

    def add(name, folder, wanted=True):
        found = files(folder)
        if wanted and not found:
            sys.exit(f"{folder} has no license file: see installer/notices.py")
        for path in found:
            shutil.copyfile(path, out / f"{name}-{path.name}")

    for folder in sorted((build / "_deps").glob("*-src")):
        name = folder.name.removesuffix("-src")
        add(name, folder, name not in WITHOUT)
        # FreeType's own license is among its documents. The file at the top only names it.
        for path in folder.glob("docs/FTL.TXT"):
            shutil.copyfile(path, out / f"{name}-FTL.txt")
    runtime = tree / "runtime"
    for folder in sorted((runtime / "third_party").iterdir()):
        if folder.is_dir():
            add(folder.name, folder)
    for name, folder in {"Luau": "scripting/luau", "yaml-cpp": "boardfile/yaml-cpp", "miniz": "community/miniz",
                         "ImGuiColorTextEdit": "modeditor/texteditor", "Inter-font": "boardeditor/assets",
                         "JetBrains-Mono-font": "modeditor/assets"}.items():
        add(name, runtime / folder)
    if (runtime / "netplay/mbedtls").is_dir():
        add("MbedTLS", runtime / "netplay/mbedtls")
    add("Aurora", tree / "aurora-main")
    add("WiiCompiled", tree)
    shutil.copyfile(tree / "THIRD-PARTY-NOTICES.md", out / "WiiCompiled-third-party.md")
    add("LLVM", llvm)
    if target.startswith("windows"):
        add("MinGW-w64", llvm / "x86_64-w64-mingw32/share/mingw32")
    if target.startswith("linux"):
        # The system's own C and C++ libraries and headers and OpenSSL, which linux_parts.py copies.
        for package in ("libc6", "libc6-dev", "linux-libc-dev", "libstdc++-*-dev", "libgcc-*-dev", "libssl3*"):
            found = [path for path in Path("/usr/share/doc").glob(package + "/copyright") if path.is_file()]
            if not found:
                sys.exit(f"no license found for this system's {package}")
            for path in found:
                shutil.copyfile(path, out / f"Ubuntu-{path.parent.name}.txt")
        shutil.copyfile("/usr/share/common-licenses/Apache-2.0", out / "Ubuntu-Apache-2.0.txt")    # OpenSSL's file only names it
    for name, path in pinned.items():
        if target.startswith(ONLY.get(name, "")):
            shutil.copyfile(path, out / name)
    (out / "READ ME.txt").write_text(READ_ME.format(**read_me), "utf-8")
