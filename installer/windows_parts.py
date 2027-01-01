"""What the Windows kit needs so that it also runs on a new Windows. Used by build_kit.py.

nodtool and Dawn were made with Microsoft's compiler and need its runtime library. Many computers have that from some other
program, but a new Windows doesn't, and then Windows doesn't start them at all. So Microsoft's files go beside them."""
import re
import subprocess
import sys
import zipfile

# Files that every Windows 10 and 11 has.
SYSTEM = set("""advapi32 bcrypt bcryptprimitives bthprops.cpl comctl32 comdlg32 crypt32 dbghelp dxgi gdi32 imm32 iphlpapi
    kernel32 mscoree msvcrt ncrypt netapi32 ntdll ole32 oleaut32 propsys rpcrt4 secur32 setupapi shell32 shlwapi sspicli user32
    userenv uuid version winmm ws2_32""".split())


def runtime(package, places):
    """Puts the runtime's files in each folder of `places`, which is {folder: names}. The package has them as Microsoft signed them."""
    with zipfile.ZipFile(package) as file:
        inside = {name.rsplit("/", 1)[-1].lower(): name for name in file.namelist()}
        for folder, names in places.items():
            for name in names:
                (folder / name).write_bytes(file.read(inside[name]))


def check(readobj, kit):
    """Stops the build if a program or library needs a file that is neither beside it nor a part of Windows."""
    missing = []
    for path in sorted(path for path in kit.rglob("*") if path.suffix.lower() in (".exe", ".dll")):
        beside = {other.name.lower() for other in path.parent.iterdir()}
        text = subprocess.run([readobj, "--coff-imports", path], check=True, stdout=subprocess.PIPE, text=True).stdout
        for name in re.findall(r"^  Name: (\S+)$", text, re.M):
            name = name.lower()
            if name not in beside and not name.startswith("api-ms-win-") and name.removesuffix(".dll") not in SYSTEM:
                missing.append(f"{path.relative_to(kit)} needs {name}")
    if missing:
        sys.exit("Not on every Windows, and not in the installer:\n" + "\n".join(missing))
