"""What the Linux kit brings along so that players need no developer packages: the C and C++ libraries to link with and
their headers, from the system that the kit is made on. Used by build_kit.py."""
import os
import shlex
import shutil
import subprocess
from pathlib import Path

# What only the translated game has. Everything else has to be in the kit.
FROM_THE_GAME = ("InitializeDataSections", "kGuestMapSymbolAddresses", "kGuestMapSymbolCount", "kGuestMapSymbolNames")
GCC = Path("/usr/lib/gcc/x86_64-linux-gnu")


def newest_gcc():
    return max((path for path in GCC.iterdir() if (path / "libstdc++.a").is_file()), key=lambda path: int(path.name))


def host_flags():
    return ["--gcc-install-dir=" + str(newest_gcc())]


def kit_flags():
    return ["--target=x86_64-unknown-linux-gnu", "--sysroot={kit}/tools/system", "--gcc-install-dir={kit}/tools/system" + str(newest_gcc())]


def add(path, out):
    """Copies a system file to the same place below `out`, whatever links lead to it."""
    path = Path(os.path.normpath(path))
    to = out / path.relative_to("/")
    to.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(path, to)


def headers(clang, flags, tree, first_header, out, kit):
    probe = kit / "probe.cpp"
    # The same includes as in what the translator writes.
    probe.write_text(f'#include "{first_header}"\n#include "guest_abi/guest_abi.h"\n#include "memory.h"\n'
                     "#include <cstring>\n#include <cstddef>\n#include <cstdint>\n#include <iostream>\n#include <iterator>\n")
    used = subprocess.run([str(clang), *host_flags(), *[flag.replace("{tree}", tree.as_posix()) for flag in flags], "-M", str(probe)],
                          check=True, stdout=subprocess.PIPE, text=True).stdout
    probe.unlink()
    for name in shlex.split(used.replace("\\\n", " ")):
        if name.startswith("/usr/"):
            add(name, out)


def libraries(clang, words, folder, out):
    """Links the finished parts without the game, to see which files of the system the linker opens, and copies those."""
    lines = subprocess.run([str(clang), *words, "-Wl,--trace", "-Wl,--unresolved-symbols=ignore-all"], cwd=folder, check=True,
                           stdout=subprocess.PIPE, text=True).stdout.splitlines()
    for name in dict.fromkeys(line.split("(")[0].strip() for line in lines):
        if name.startswith(("/usr/lib/", "/lib/", "/lib64/")):
            add(name, out)
    # The linker doesn't mention short scripts that name other files, nor libraries that are empty since they became part of libc.
    scripts = Path("/usr/lib/x86_64-linux-gnu")
    for name in ("libc.so", "libm.so", "libc_nonshared.a", "libmvec.so.1", "libm.so.6", "libc.so.6",
                 "libdl.a", "librt.a", "libpthread.a"):
        if (scripts / name).exists():
            add(scripts / name, out)
    for path in (Path("/lib64/ld-linux-x86-64.so.2"), Path("/lib/x86_64-linux-gnu/libc.so.6"), Path("/lib/x86_64-linux-gnu/libm.so.6"),
                 Path("/lib/x86_64-linux-gnu/libmvec.so.1")):
        add(path, out)
    for name in ("libgcc.a", "libgcc_eh.a", "libstdc++.a", "crtbegin.o", "crtend.o", "crtbeginS.o", "crtendS.o"):
        add(newest_gcc() / name, out)


def openssl(out):
    """The translator's .NET calculates checksums with the system's OpenSSL 3. Newer systems, such as Fedora 45, only have OpenSSL 4,
    which it doesn't know."""
    out.mkdir(parents=True)
    for name in ("libssl.so.3", "libcrypto.so.3"):
        shutil.copyfile(Path("/usr/lib/x86_64-linux-gnu") / name, out / name)


def newer_names(clang, out):
    """See linux/newer_names.c."""
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(clang), "--target=x86_64-unknown-linux-gnu", "-O2", "-fPIC", "-fno-builtin", "-Wall", "-Werror", "-x", "c", "-c",
                    str(Path(__file__).parent / "linux/newer_names.c"), "-o", str(out)], check=True)
