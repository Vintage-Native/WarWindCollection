#!/usr/bin/env python3
"""Inspect all campaign option records after normal F1 entry in WW.EXE."""
import os
from pathlib import Path
import runpy
import struct
import zlib

menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
probe, emit = menu["probe"], menu["emit"]
archives = (0, 1, 4)
modules = [probe.app / "Data" / f"RES.{n:03d}" for n in archives]
os.environ["QEMU_MEMORY"] = str(64 + (sum(p.stat().st_size for p in modules) >> 20))
body = menu["boot_menu"](archives) + menu["message"](0x100, 0x70, 1)
fields = [(0x4b6e84,8), (0x4b76f4,12), (0x4b7708,4), (0x4b7724,16), (0x5e1d78,8)]
body += "".join(emit(address,size) for address,size in fields)
body += """
    movl 0x4b7700,%ebx
    movw $0xe9,%dx
    movl $12,%edi
1:
    testl %ebx,%ebx
    jz 2f
    movl %ebx,%esi
    movl $14,%ecx
    rep outsb
    movl 14(%ebx),%ebx
    decl %edi
    jnz 1b
2:
    movl %ebx,%eax
    outb %al,%dx
    shrl $8,%eax
    outb %al,%dx
    shrl $8,%eax
    outb %al,%dx
    shrl $8,%eax
    outb %al,%dx
"""
# Exercise the screen handler directly so its EAX return survives the window procedure.
keys = ((0, 0x1b), (0, 0x41), (0, 0x70), (5, 0x1b), (5, 13), (1, 13), (2, 13))
poke = menu["poke"]
for mode, key in keys:
    body += poke(0x4b7708, mode, 4) + poke(0x5e1d97, 0, 1)
    body += menu["call"](menu["OPTIONS"], 0x100, key) + "movl %eax,0x388c00\n"
    body += emit(0x388c00, 4) + emit(0x4b25a4, 4) + emit(0x4b7708, 4) + emit(0x5e1d97, 1)
    body += emit(0x4b276c, 3) + emit(0x4b2770, 1)
body += poke(0x4b342c, 1, 1)
for mode, address in enumerate((menu["NAME"], menu["SECOND_NAME"]), 1):
    body += poke(0x4b7708, mode, 4) + poke(address, 0x434241, 4)
    for _ in range(4):
        body += menu["message"](0x100, 8, 1) + emit(address, 4)
data = probe.run(body, stubs=menu["STUBS"], modules=modules, timeout=40)
assert data[-32:] == (b"AB\0\0A\0\0\0" + bytes(8)) * 2, data[-32:]
data = data[:-32]
data, results = data[:-17*len(keys)], data[-17*len(keys):]
for (mode, key), row in zip(keys, struct.iter_unpack("<IIIB4B", results)):
    assert row == (int(key == 0x1b), menu["OPTIONS"], 0 if key == 13 else mode,
                   2 if mode == 5 and key == 13 else 0, 0, 0, 0, 0), row
print("PASS original campaign options key returns, Escape, Enter and both Backspace fields")
assert struct.unpack_from("<12I", data) == (
    3, 1, 0xffffffff, 12, 0xffffffff, 0, 25, 328, 328, 59, 0x800100c9, 0x8004000e)
sound = 0x800201e7
expected = [(353, 0, 496, 64, 8, sound), (497, 0, 640, 64, 9, sound)]
for row, action in enumerate((1, 2, 14, 10, 4, 5, 21, 15)):
    expected.append((353, 64 + row * 43, 640, 107 + row * 43, action, sound))
expected.extend([(353, 408, 403, 480, 0, sound + 1), (497, 408, 547, 480, 18, sound + 2)])
assert list(struct.iter_unpack("<5HI", data[48:-4])) == expected
assert data[-4:] == bytes(4)
print(hex(zlib.crc32(data[:-4])))
print("PASS original F1 options globals and twelve linked buttons")
