#!/usr/bin/env python3
"""compare_with_game.py MAIN_DOL MAIN_SEL_MAP MII_CHECK [DATABASE]

Runs the game's own Mii check (USA version, main.dol) on random Miis and says where problem() disagrees.
With DATABASE, also compares a file from Database() with the empty database the game makes itself.
Needs `pip install unicorn`. MAIN_SEL_MAP is the MAP.txt that recomp/setup.sh makes."""
import random
import struct
import subprocess
import sys

from unicorn import UC_ARCH_PPC, UC_MODE_BIG_ENDIAN, UC_MODE_PPC32, Uc
from unicorn.ppc_const import UC_PPC_REG_0, UC_PPC_REG_1, UC_PPC_REG_2, UC_PPC_REG_3, UC_PPC_REG_4, UC_PPC_REG_13, \
    UC_PPC_REG_LR, UC_PPC_REG_MSR

dol, names, checker = open(sys.argv[1], "rb").read(), {}, sys.argv[3]
for line in open(sys.argv[2]):
    address, name = line.split(None, 1)
    names[name.strip()] = int(address, 16)
uc = Uc(UC_ARCH_PPC, UC_MODE_PPC32 | UC_MODE_BIG_ENDIAN)
uc.mem_map(0x80000000, 0x1800000)
for i in range(18):
    offset, address, size = (struct.unpack_from(">I", dol, base + 4 * i)[0] for base in (0, 0x48, 0x90))
    if size: uc.mem_write(address, dol[offset:offset + size])
RAW, INFO, STOP = 0x81000000, 0x81000100, 0x81001000
uc.reg_write(UC_PPC_REG_MSR, uc.reg_read(UC_PPC_REG_MSR) | 0x2000)


def call(name, *arguments):
    uc.reg_write(UC_PPC_REG_1, 0x81700000)
    uc.reg_write(UC_PPC_REG_2, 0x80820DA0)
    uc.reg_write(UC_PPC_REG_13, 0x8081CA80)
    for register, value in zip((UC_PPC_REG_3, UC_PPC_REG_4), arguments): uc.reg_write(register, value)
    uc.reg_write(UC_PPC_REG_LR, STOP)
    uc.emu_start(names[name], STOP)
    return uc.reg_read(UC_PPC_REG_3)


chance = random.Random(1)
base = bytes.fromhex("800800540065007300740065007200000000000000004040800000010000000100000000"
                     "000000a0000000000000000000000000000000000000000000000000000000000000000000000000")[:74]
base = base + bytes(74 - len(base))
miis = [base]
for _ in range(20000):
    mii = bytearray(base)
    for _ in range(chance.choice((1, 1, 2, 3))):
        at = chance.choice((0, 1, 2, 3, 0x16, 0x17, 0x18, 0x19, *range(0x20, 0x36), *range(0x20, 0x36)))
        mii[at] = chance.randrange(256)
    if chance.random() < 0.02: mii[0x18:0x20] = bytes(8)
    miis.append(bytes(mii))
ours = subprocess.run([checker], input=b"".join(miis), stdout=subprocess.PIPE, check=True).stdout.decode().splitlines()
different = good = 0
for mii, answer in zip(miis, ours):
    uc.mem_write(RAW, mii)
    call("RFLiConvertRaw2Info", RAW, INFO)
    theirs = call("RFLiIsValidID", RAW + 0x18) != 0 and call("RFLiCheckValidInfo", INFO) != 0 and \
        call("RFLiIsValidOnNAND", INFO) != 0
    good += theirs
    if theirs != (answer == "ok"):
        different += 1
        if different <= 5: print(mii.hex(), "game:", theirs, "ours:", answer)
print("%d Miis, %d good ones, %d differences" % (len(miis), good, different))

if len(sys.argv) > 4:
    # RFLiClearDBBuffer clears the database that the Mii library's manager points to.
    manager, database = 0x81010000, 0x81100000
    uc.mem_write(manager, bytes(0x4000))
    code = names["RFLiGetDBManager"]
    uc.mem_write(code, struct.pack(">3I", 0x3C600000 | manager >> 16, 0x60630000 | manager & 0xFFFF, 0x4E800020))
    uc.mem_write(manager, struct.pack(">I", database))
    call("RFLiClearDBBuffer")
    game = bytes(uc.mem_read(database, 0x1F1DE))
    own = open(sys.argv[4], "rb").read()[:0x1F1DE]
    print("empty database:", "same" if game == own else "differs at %#x" % next(i for i in range(len(own)) if game[i] != own[i]))
    different += game != own
sys.exit(different != 0)
