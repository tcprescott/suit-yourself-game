#!/usr/bin/env python3
"""package.py KIT OUT [--work DIR] [--llvm DIR] [--quick]

Makes the installer from a kit (see build_kit.py): the kit, the setup program (app), and a Python to run that on.
"""
import argparse
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

from build_kit import HERE, PINS, RECOMP, download, host, output, run, unpack

# Parts of Python that the setup program never uses. Tix is an old part of Tk.
NOT_NEEDED = ("include", "libs", "share", "Scripts", "Lib/site-packages", "Lib/ensurepip", "Lib/idlelib", "Lib/turtledemo",
              "Lib/pydoc_data", "Lib/lib2to3", "Lib/test", "Lib/venv", "Lib/unittest", "tcl/tix*", "tcl/tcl8.6/tzdata", "tcl/tk8.6/demos",
              "tcl/tcl8.6/msgs", "tcl/tk8.6/msgs", "tcl/tk8.6/images", "DLLs/libcrypto*", "DLLs/libssl*", "DLLs/_ssl.pyd",
              "DLLs/_hashlib.pyd", "DLLs/sqlite3.dll", "DLLs/_sqlite3.pyd", "DLLs/_test*", "DLLs/_ctypes_test*")

# The name under which the building Mac's keychain has the sign-in for Apple's check.
NOTARY = "suit-yourself"


def approve(file):
    """Apple looks at the file and then vouches for it. Without this, macOS stops the program on other people's Macs."""
    ready = subprocess.run(["xcrun", "notarytool", "history", "--keychain-profile", NOTARY],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if ready.returncode != 0:
        reason = (f"Not sent to Apple, because the sign-in saved as {NOTARY} didn't work. Apple's tool also says that while "
                  "the Mac's screen is locked. See recomp/docs/installer.md.\n"
                  + ready.stdout.strip())
        if "GITHUB_ACTIONS" in os.environ:    # These files are for players, so a half-finished one must not pass.
            sys.exit(reason)
        print(reason)
        return False
    answer = output("xcrun", "notarytool", "submit", file, "--keychain-profile", NOTARY, "--wait", "--timeout", "30m")
    print(answer)
    if "status: Accepted" not in answer:
        run("xcrun", "notarytool", "log", re.search(r"id: (\S+)", answer)[1], "--keychain-profile", NOTARY)
        sys.exit(f"Apple did not accept {file.name}; the reasons are above")
    return True


class Package:
    def __init__(self, options):
        self.kit, self.out, self.work = options.kit.absolute(), options.out.absolute(), options.work.absolute()
        self.recipe = json.loads((self.kit / "kit.json").read_text())
        self.target, self.version = self.recipe["target"], self.recipe["version"]
        self.options = options
        self.downloads = self.work / "downloads"
        self.payload = self.work / ("payload-" + self.target)

    def python(self, to):
        source = unpack(download(PINS["python"][self.target], self.downloads), self.work / ("python-" + self.target))
        shutil.copytree(source, to, symlinks=True)
        inside = to if self.target.startswith("windows") else to / "lib/python3.13"
        for pattern in NOT_NEEDED:
            pattern = pattern if inside == to else pattern.removeprefix("Lib/")
            for path in list(inside.glob(pattern)):
                shutil.rmtree(path) if path.is_dir() else path.unlink()
        for path in list(to.rglob("__pycache__")):
            shutil.rmtree(path)

    def app(self, to):
        shutil.copytree(HERE / "app", to, ignore=shutil.ignore_patterns("__pycache__"))

    def nsis(self):
        """NSIS, which makes the Windows installer, with the parts that its makers publish. A part of it goes to players as the base of
        the installer and the uninstaller. Ubuntu's package has that part too, but compiled by Ubuntu, so it's far rarer on Windows,
        and Microsoft Defender took our uninstaller with it for a virus (Trojan:Win32/Cloxer, December 31, 2026)."""
        folder = unpack(download(PINS["nsis"]["parts"], self.downloads), self.work / "nsis")
        tool = folder / "makensis"
        if not tool.is_file():    # The published one only runs on Windows. This is NSIS's own way for other systems, in its INSTALL file.
            source = unpack(download(PINS["nsis"]["source"], self.downloads), self.work / "nsis-source")
            run("scons", "-C", source, "-j4", "VERSION=3.13", "NSIS_CONFIG_CONST_DATA_PATH=no", f"PREFIX={folder}",
                *(f"SKIP{part}=all" for part in ("STUBS", "PLUGINS", "UTILS", "MISC")), "install-compiler")
        return folder

    def windows(self):
        llvm = self.options.llvm or unpack(download(PINS["llvm"][host()], self.downloads), self.work / ("llvm-" + host()))
        build, prefix = self.work / "launcher", str(Path(llvm).absolute() / "bin/x86_64-w64-mingw32-")
        icon = RECOMP / "runtime/resources/WiiCompiled.ico"
        build.mkdir(exist_ok=True)
        run(prefix + "windres", "-I", icon.parent, HERE / "windows/launcher.rc", build / "launcher.o")
        run(prefix + "clang", "-O2", "-municode", "-mwindows", "-static", HERE / "windows/launcher.c", build / "launcher.o",
            "-o", self.payload / "Suit Yourself.exe")
        shutil.copytree(self.kit, self.payload / "kit")
        self.app(self.payload / "app")
        self.python(self.payload / "python")
        shutil.copy(HERE.parent / "LICENSE", self.payload / "LICENSE.txt")
        nsis = self.nsis()
        shutil.copy(nsis / "COPYING", self.payload / "kit/licenses/NSIS.txt")
        run("env", f"NSISDIR={nsis}", nsis / "makensis", "-V2", f"-DPAYLOAD={self.payload}", f"-DOUTPUT={self.out}", f"-DVERSION={self.version}",
            f"-DICON={icon}", *(["-DQUICK"] if self.options.quick else []), HERE / "windows/installer.nsi")

    def macos(self):
        """A disk image with the app in it. The app is never written to after this, so that its signature stays right."""
        app = self.payload / "Suit Yourself.app"
        inside = app / "Contents"
        resources = inside / "Resources"
        (inside / "MacOS").mkdir(parents=True)
        run("xcrun", "clang", "-O2", "-arch", "arm64", "-mmacosx-version-min=12.0", HERE / "macos/launcher.c",
            "-o", inside / "MacOS/Suit Yourself")
        information = plistlib.loads((HERE / "macos/Info.plist").read_bytes())
        information.update(CFBundleShortVersionString=self.version, CFBundleVersion=self.version)
        (inside / "Info.plist").write_bytes(plistlib.dumps(information))
        shutil.copytree(self.kit, resources / "kit", symlinks=True)
        self.app(resources / "app")
        self.python(resources / "python")
        shutil.copy(RECOMP / "runtime/resources/WiiCompiled.icns", resources / "icon.icns")
        shutil.copy(HERE.parent / "LICENSE", resources / "LICENSE.txt")
        # Without a certificate the app gets a signature without a name, which Macs with Apple's chips need at least.
        named = self.options.identity or self.certificate()
        identity = named or "-"
        options = ["--force", "--sign", identity] + (["--timestamp", "--options", "runtime"] if named else [])
        programs = [path for path in sorted(resources.rglob("*")) if path.is_file() and not path.is_symlink()
                    and path.read_bytes()[:4] in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")]
        for path in programs:
            run("codesign", *options, *(["--entitlements", HERE / "macos/entitlements.plist"] if named else []), path)
        run("codesign", *options, app)
        run("codesign", "--verify", "--deep", "--strict", app)
        (self.payload / "Applications").symlink_to("/Applications")
        # Where the Finder shows the two: the app on the left, Applications on the right, made by window.py there.
        shutil.copyfile(HERE / "macos/window.DS_Store", self.payload / ".DS_Store")
        self.out.unlink(missing_ok=True)
        # The name is the window's title, so it can say what to do.
        run("hdiutil", "create", "-volname", "Drag Suit Yourself to Applications", "-srcfolder", self.payload, "-format", "ULMO", self.out)
        if named:
            run("codesign", "--sign", identity, "--timestamp", self.out)
            if approve(self.out):
                run("xcrun", "stapler", "staple", self.out)

    @staticmethod
    def certificate():
        """The name of this Mac's certificate for apps that are given to others, if it has one."""
        found = subprocess.run(["security", "find-identity", "-v", "-p", "codesigning"], stdout=subprocess.PIPE, text=True).stdout
        names = re.findall(r'"(Developer ID Application: .+)"', found)
        return names[0] if names else None

    def linux(self):
        """An AppImage: one file that runs as it is. It's a small program with a compressed folder behind it."""
        shutil.copytree(self.kit, self.payload / "kit", symlinks=True)
        self.app(self.payload / "app")
        self.python(self.payload / "python")
        shutil.copy(HERE.parent / "LICENSE", self.payload / "LICENSE.txt")
        shutil.copy(HERE / "linux/AppRun", self.payload / "AppRun")
        (self.payload / "AppRun").chmod(0o755)
        shutil.copy(HERE / "linux/suit-yourself.desktop", self.payload)
        shutil.copy(self.kit / "icon.png", self.payload / "suit-yourself.png")
        (self.payload / ".DirIcon").symlink_to("suit-yourself.png")
        folder = self.work / "payload.squashfs"
        folder.unlink(missing_ok=True)
        run("mksquashfs", self.payload, folder, "-root-owned", "-noappend", "-quiet", "-no-progress", "-comp", "zstd",
            "-Xcompression-level", "3" if self.options.quick else "19", "-b", "1M")
        start = download(PINS["appimage"][self.target], self.downloads)
        with open(self.out, "wb") as file:
            file.write(start.read_bytes() + folder.read_bytes())
        self.out.chmod(0o755)
        folder.unlink()

    def make(self):
        if not re.fullmatch(r"\d+\.\d+\.\d+", self.version):
            sys.exit(f"the version must look like 1.2.3, not {self.version}")
        shutil.rmtree(self.payload, ignore_errors=True)
        self.payload.mkdir(parents=True)
        self.out.parent.mkdir(parents=True, exist_ok=True)
        {"windows": self.windows, "macos": self.macos, "linux": self.linux}[self.target.split("-")[0]]()
        print(f"{self.out}: {self.out.stat().st_size / 1e6:.0f} MB")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("kit", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--work", type=Path, default=Path("kit-work"))
    parser.add_argument("--llvm", type=Path, help="the compiler to use here, already unpacked")
    parser.add_argument("--identity", help="Mac: the certificate to sign with; without this, the Mac's own Developer ID, if it has one")
    parser.add_argument("--quick", action="store_true", help="for testing: a larger installer that is made in seconds")
    Package(parser.parse_args()).make()


if __name__ == "__main__":
    main()
