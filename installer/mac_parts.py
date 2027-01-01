"""What the Mac's kit has in place of Apple's developer files, which may not be passed on: the open-source headers, and
lists of the names in the system's own libraries. Used by build_kit.py, on a Mac with the developer tools."""
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
DEPLOYMENT = "12.0"
TARGET = f"arm64-apple-macos{DEPLOYMENT}"
# Everything that the translated game includes, and what it includes in turn, may be shipped under one of these.
OPEN = ("Apple Public Source License", "APPLE_OSREFERENCE_LICENSE", "APPLE_LICENSE_HEADER_START", "Apache License v2.0 with LLVM",
        "Apache-2.0 WITH LLVM-exception", "Regents of the University of California", "The LLVM Compiler Infrastructure")
# What the translated game asks of the system, besides what the finished parts of the kit already use.
TRANSLATED = {
    "libSystem.B.dylib": ["_abort", "_memcpy", "_memmove", "_memset", "_bzero", "_memset_pattern16", "__Unwind_Resume",
                          "___stack_chk_fail", "___stack_chk_guard", "__tlv_bootstrap", "dyld_stub_binder", "_sqrt", "_fma",
                          "_floor", "_ceil", "_trunc", "_rint", "_nearbyint", "_fabs", "_memcmp", "_strlen"],
    "libc++.1.dylib": ["__ZNKSt3__16locale9use_facetERNS0_2idE", "__ZNKSt3__18ios_base6getlocEv", "__ZNSt3__14coutE", "__ZNSt3__14cerrE",
                       "__ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE3putEc", "__ZNSt3__15ctypeIcE2idE",
                       "__ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE5flushEv", "__ZNSt3__16localeD1Ev",
                       "__ZNSt3__18ios_base33__set_badbit_and_consider_rethrowEv", "__ZNSt3__18ios_base5clearEj",
                       "__ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE6sentryC1ERS3_",
                       "__ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE6sentryD1Ev",
                       "__ZSt19uncaught_exceptionsv", "__ZSt9terminatev", "__ZdlPv", "__ZdlPvm", "__Znwm",
                       "___cxa_begin_catch", "___cxa_end_catch", "___gxx_personality_v0"],
}


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE, text=True).stdout


def sdk():
    return Path(output("xcrun", "--sdk", "macosx", "--show-sdk-path").strip()).resolve()


def sdk_version():
    """macOS treats a program by the SDK it was made with, so players' games say the same one as the parts."""
    return output("xcrun", "--sdk", "macosx", "--show-sdk-version").strip()


def headers(clang, flags, tree, first_header, out):
    """Copies the system headers that the translated game needs, and nothing that isn't open source."""
    root = sdk() / "usr/include"
    probe = out.parent / "probe.cpp"
    probe.parent.mkdir(parents=True, exist_ok=True)
    # The same includes as in what the translator writes.
    probe.write_text(f'#include "{first_header}"\n#include "guest_abi/guest_abi.h"\n#include "memory.h"\n'
                     "#include <cstring>\n#include <cstddef>\n#include <cstdint>\n#include <iostream>\n#include <iterator>\n")
    used = output(clang, f"--target={TARGET}", "-isysroot", sdk(), "-nostdinc++", "-isystem", root / "c++/v1",
                  *[flag.replace("{tree}", tree.as_posix()) for flag in flags], "-M", probe)
    probe.unlink()
    closed = []
    for name in dict.fromkeys(shlex.split(used.replace("\\\n", " "))):
        # Not resolved: pthread.h, for one, is a link to a header in another folder, and is included by its own name.
        path = Path(os.path.normpath(name))
        if not path.is_relative_to(root):
            continue
        text = path.read_text("utf-8", "replace")
        if path.is_relative_to(root / "c++") or any(mark in text for mark in OPEN):
            to = out / path.relative_to(root)
            to.parent.mkdir(parents=True, exist_ok=True)
            to.write_text(text, "utf-8")
        else:
            closed.append(str(path.relative_to(root)))
    ours = HERE / "macos/headers"
    shutil.copytree(ours, out, dirs_exist_ok=True)
    # The compiler has a complete stdint.h of its own.
    missing = [name for name in closed if name != "stdint.h" and not (ours / name).is_file()]
    if missing:
        sys.exit("macos/headers needs our own version of these, because Apple's may not be passed on: " + " ".join(missing))
    if closed:
        print("not open source by their own words, so written by us or left out:", " ".join(closed))
    return closed


def imports(program):
    """{library: names} that a program takes from the system."""
    paths = {}
    for line in output("otool", "-L", program).splitlines()[1:]:
        path = line.split(" (")[0].strip()
        paths[re.sub(r"\.dylib$", "", Path(path).name).split(".")[0]] = path
    found = {path: set() for path in paths.values()}
    for line in output("nm", "-m", "-u", program).splitlines():
        match = re.search(r"external (\S+) \(from ([^)]+)\)", line)
        if match:
            path = paths.get(match[2]) or paths.get(match[2].split(".")[0])
            if not path:
                sys.exit(f"which library is {match[2]}? {paths}")
            found[path].add(match[1])
    return found


def stubs(found, out):
    """Writes lists of names (.tbd files) that the linker takes in place of the system's libraries."""
    out.mkdir(parents=True, exist_ok=True)
    for name, extra in TRANSLATED.items():
        next(names for path, names in found.items() if Path(path).name == name).update(extra)
    files = []
    for path, names in found.items():
        if not path.startswith(("/usr/lib/", "/System/")):
            continue    # one that we ship ourselves
        classes = sorted(name.removeprefix("_OBJC_CLASS_$_") for name in names if name.startswith("_OBJC_CLASS_$_"))
        plain = sorted(name for name in names if not name.startswith(("_OBJC_CLASS_$_", "_OBJC_METACLASS_$_")))
        lines = ["--- !tapi-tbd", "tbd-version:     4", "targets:         [ arm64-macos ]", f"install-name:    '{path}'",
                 "exports:", "  - targets:         [ arm64-macos ]"]
        for key, values in (("symbols", plain), ("objc-classes", classes)):
            if values:
                lines.append(f"    {key}: [ " + ", ".join(f"'{value}'" for value in values) + " ]")
        file = out / (Path(path).name.removesuffix(".dylib") + ".tbd")
        file.write_text("\n".join(lines + ["...", ""]))
        files.append(file.name)
    return files


def helpers(clang, out):
    """The compiler's own small helpers, such as the one that asks for the version of macOS, as one object."""
    library = Path(output(clang, "-print-resource-dir").strip()) / "lib/darwin/libclang_rt.osx.a"
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["xcrun", "ld", "-r", "-keep_private_externs", "-arch", "arm64", "-platform_version", "macos", DEPLOYMENT, DEPLOYMENT,
                    "-u", "___isPlatformVersionAtLeast", "-u", "___isOSVersionAtLeast", "-o", out, library], check=True)
