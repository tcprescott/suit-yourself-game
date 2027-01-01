#!/usr/bin/env python3
"""Build the function map from the disc's own files: make_map.py main.sel MAP.txt

main.sel is the export table the game ships for its relocatable module. It names functions by
section and offset. The map it produces comes from the disc, so don't commit it."""
import struct
import sys

SECTION_BASE = {1: 0x80004000, 2: 0x80007480}  # .init, .text
NOT_FUNCTIONS = {"_bss_init_info", "__DBVECTOR", "__OSEVSetNumber", "__RAS_OSDisableInterrupts_end"}


def main(sel_path, out_path):
    sel = open(sel_path, "rb").read()
    u32 = lambda o: struct.unpack_from(">I", sel, o)[0]
    table, size, names = u32(0x40), u32(0x44), u32(0x48)
    found = {}
    for p in range(table, table + size, 16):
        name, offset, section = u32(p), u32(p + 4), u32(p + 8)
        if section in SECTION_BASE:
            end = sel.index(b"\0", names + name)
            text = sel[names + name:end].decode("latin1")
            if text not in NOT_FUNCTIONS:
                found.setdefault(SECTION_BASE[section] + offset, text)
    with open(out_path, "w") as f:
        for address, name in sorted(found.items()):
            f.write(f"{address:08x} {name}\n")
    print(len(found), "functions named")


if __name__ == "__main__":
    main(*sys.argv[1:3])
