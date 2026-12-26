"""Differential check for 0x40cb50 (infantry 0x434af0, vehicle 0x49d800, building 0x491cc0) under QEMU.

Writes movement/sight-40cb50.bin.
Run from the collection root with python3 checks/ww2/check-sight.py
"""
import os, struct
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
q.put(DUMP, q.assemble("""pushal
mov $0xe9,%dx
outb %al,%dx
mov %ecx,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
cld
rep outsb
popal
ret"""))

def call(addr):
    return f"mov ${addr},%eax\ncall *%eax\n"

def E(i): return 0x5c8d60 + 640 * i

def run_case(name, extra_asm):
    s = (
        f"movl $1,0x4b7a70\n"
        + call(0x482ff0)   # build high-ground mask
        + extra_asm
        + call(0x47dd30)   # rebuild live list
        + call(0x483070)   # reset sight grid 0x4df390
        + "movb $0,0x4c8c48\n"
        + call(0x483660)   # reset detection layers 0x4df798
        + call(0x40cb50)   # run sight + detection
        + f"mov $1,%al\nmov $0x4df390,%esi\nmov $0x1808,%ecx\nmov ${DUMP},%edx\ncall *%edx\n"
    )
    raw = q.run(s, setup=True, timeout=180)
    assert raw[0] == 1
    n = struct.unpack_from("<I", raw, 1)[0]
    assert n == 0x1808, f"{name}: got {n}"
    return raw[5:5+n]

cases = [
    ("fresh_lvl13", ""),
    ("boarded_pod", f"orl $0x20,{E(1)+0x56}\nmovl $1,{E(3)+0x4a}\nmovl $6,{E(3)+0xf6}\n"),
    ("flying_pod",  f"orl $0x20,{E(1)+0x56}\nmovl $1,{E(3)+0x4a}\nmovl $6,{E(3)+0xf6}\norl $0x200000,{E(3)+0x56}\n"),
    ("local_bldg",  f"orl $0x20,{E(1)+0x56}\nmovl $3,{E(50)+4}\nmovl $0xb,{E(50)}\nmovl $1,{E(50)+0x4a}\nmovw $20,{E(50)+0x4e}\nmovw $20,{E(50)+0x50}\nmovl $400,{E(50)+0xca}\n"),
]

out = bytearray(struct.pack("<I", len(cases)))
for name, asm in cases:
    blob = run_case(name, asm)
    nb = name.encode()
    out += struct.pack("<I", len(nb)) + nb + struct.pack("<I", len(blob)) + blob
    print(f"captured {name}: {len(blob)} bytes")

Path("movement/sight-40cb50.bin").write_bytes(out)
print(f"wrote movement/sight-40cb50.bin ({len(out)} bytes)")
