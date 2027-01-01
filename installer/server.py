#!/usr/bin/env python3
"""server.py TARGET OUT VERSION [--work DIR]

Makes the server for online matches as a program of its own, with its license and a short text on how to start it, into an
archive in OUT. TARGET is windows-x64 (made on Linux), linux-x64 or macos-arm64. Used by build.sh; it needs no WiiCompiled.
"""
import argparse
import re
import shutil
import sys
import tarfile
import zipfile
from pathlib import Path

from build_kit import HERE, PINS, download, host, run, unpack
from notices import files
from package import Package, approve

LIBRARY = HERE.parent / "libs/netplay"

READ_ME = """Suit Yourself {version}: a server for online matches

Everybody who plays together needs to use the same server. You can run one with this program, so that a match at home
doesn't need the internet, or on a computer that all of you can reach.

1. {start}
   It says which address the others need.
2. In the game, all players choose Play Online > Server > Another server and type that address.
3. One of you makes a room, and the others join with its code.

You don't need this program for a match at home: the game can be the server itself, with Play Online > Server > This computer.

More about it, such as encryption for a server on the internet:
https://github.com/tcprescott/suit-yourself-game/blob/v{version}/recomp/docs/own-server.md

If you let others use your server, you are the one who runs it: Suit Yourself's online agreement and privacy policy don't
cover it.

This is free software under the GNU General Public License, version 3 (LICENSE.txt). Its source code is at
https://github.com/tcprescott/suit-yourself-game, under the tag v{version}. The folder "licenses" is about the parts that other
people made. Suit Yourself is not made or endorsed by Nintendo or Square Enix.
"""
START = {
    "windows": "Start suit-yourself-server.exe. If Windows asks whether it may use the network, allow it.",
    "linux": "Start ./suit-yourself-server in a terminal.",
    "macos": "Start ./suit-yourself-server in Terminal. If your Mac asks whether it may use the network, allow it.",
}


def licenses(system, llvm, to):
    to.mkdir()
    shutil.copyfile(HERE.parent / "relay/public/fonts/OFL.txt", to / "Nunito-Sans-font.txt")
    if system == "windows":
        found = {"LLVM": files(llvm), "MinGW-w64": files(llvm / "x86_64-w64-mingw32/share/mingw32")}
    elif system == "linux":
        found = {"Ubuntu": sorted(Path("/usr/share/doc").glob("libstdc++-*-dev/copyright"))[:1]}
    else:
        return    # The Mac has its own libraries.
    for name, paths in found.items():
        if not paths:
            sys.exit(f"no license found for {name}")
        for path in paths:
            shutil.copyfile(path, to / (name + "-" + (path.parent.name + ".txt" if path.name == "copyright" else path.name)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("target", choices=("windows-x64", "linux-x64", "macos-arm64"))
    parser.add_argument("out", type=Path)
    parser.add_argument("version")
    parser.add_argument("--work", type=Path, default=Path("kit-work"))
    options = parser.parse_args()
    if not re.fullmatch(r"\d+\.\d+\.\d+", options.version):
        sys.exit(f"the version must look like 1.2.3, not {options.version}")
    system, work, llvm = options.target.split("-")[0], options.work.absolute() / "server", None
    shutil.rmtree(work, ignore_errors=True)
    build, name = work / "build", f"SuitYourself-Server-{options.version}-{options.target}"
    folder = work / name
    folder.mkdir(parents=True)

    # Nothing in the program says where it was built.
    flags = f"-ffile-prefix-map={HERE.parent}=. -ffile-prefix-map={build}=build"
    settings = {"CMAKE_BUILD_TYPE": "Release", "NETPLAY_TESTS": "OFF", "CMAKE_CXX_FLAGS": flags}
    if system == "windows":
        llvm = Path(unpack(download(PINS["llvm"][host()], options.work.absolute() / "downloads"), options.work.absolute() / ("llvm-" + host()))).absolute()
        prefix = llvm / "bin/x86_64-w64-mingw32"
        settings |= {"CMAKE_SYSTEM_NAME": "Windows", "CMAKE_CXX_COMPILER": f"{prefix}-clang++", "CMAKE_EXE_LINKER_FLAGS": "-static -s"}
    elif system == "linux":
        settings["CMAKE_EXE_LINKER_FLAGS"] = "-static-libstdc++ -static-libgcc -s"
    else:
        settings |= {"CMAKE_OSX_ARCHITECTURES": "arm64", "CMAKE_OSX_DEPLOYMENT_TARGET": "12.0"}
    run("cmake", "-S", LIBRARY, "-B", build, "-G", "Ninja", *(f"-D{key}={value}" for key, value in settings.items()))
    run("cmake", "--build", build, "--target", "roomserver")
    ending = ".exe" if system == "windows" else ""
    program = folder / ("suit-yourself-server" + ending)
    shutil.copy(build / ("roomserver" + ending), program)
    if str(HERE.parent).encode() in program.read_bytes():
        sys.exit("the program has the path of this computer's files in it")
    named = None
    if system == "macos":
        run("strip", program)
        named = Package.certificate()
        run("codesign", "--force", "--sign", named or "-", *(["--timestamp", "--options", "runtime"] if named else []), program)
    text = READ_ME.format(version=options.version, start=START[system])
    (folder / "READ ME.txt").write_text(text, "utf-8", newline="\r\n" if system == "windows" else "\n")
    shutil.copyfile(HERE.parent / "LICENSE", folder / "LICENSE.txt")
    licenses(system, llvm, folder / "licenses")
    if system == "linux":
        shutil.copyfile(HERE.parent / "server/suit-yourself-server.service", folder / "suit-yourself-server.service")

    options.out.mkdir(parents=True, exist_ok=True)
    archive = options.out.absolute() / (name + (".tar.gz" if system == "linux" else ".zip"))
    archive.unlink(missing_ok=True)
    if system == "linux":
        def anonymous(entry):
            entry.uid = entry.gid = 0
            entry.uname = entry.gname = ""
            return entry
        with tarfile.open(archive, "w:gz") as file:
            file.add(folder, name, filter=anonymous)
    elif system == "macos":
        run("ditto", "-c", "-k", "--keepParent", folder, archive)    # Keeps the program executable.
        if named:
            approve(archive)    # A bare program can't carry Apple's answer, so its first start asks Apple over the internet.
    else:
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as file:
            for path in sorted(folder.rglob("*")):
                file.write(path, path.relative_to(work))
    print(f"{archive}: {archive.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
