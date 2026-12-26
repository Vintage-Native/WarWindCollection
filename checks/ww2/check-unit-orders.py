"""Reference data for unit moves given by message under QEMU.

    python3 check-unit-orders.py NAME LEVEL FRAMES ENTITY:X:Y...

Like check-unit-step.py, but on any level and without the mouse: after the standard setup and 0x465cb0
(rand 0x4a7970 → 99, the sprite hooks → ret), each ENTITY gets the move message 0x43c030(1, entity, 0, 0,
y × 128 + x) in the order given, then FRAMES mission frames run. The output has the same layout as
check-unit-step.py's, for the ordered entities instead of the party → movement/original-unit-orders-NAME.bin
(and the order list in unit-orders-NAME.txt as "LEVEL FRAMES ENTITY:X:Y...").
"""
import os
from pathlib import Path
import struct
import sys

name, level, frames = sys.argv[1], sys.argv[2], int(sys.argv[3])
orders = [tuple(int(v) for v in o.split(":")) for o in sys.argv[4:]]
os.environ["QEMU_LEVEL"] = level
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
UNITS = sorted({e for e, _, _ in orders})
BITMAPS = [0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520]
def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")
def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
label = [0]
def walk(head, fields, next_offset):
    label[0] += 1
    n = label[0]
    body = f"movl {head},%edx\n8{n}: testl %edx,%edx\njz 9{n}f\nmovb $1,%al\noutb %al,$0xe9\n"
    body += "".join(out_dword(f"{f}(%edx)") for f in fields)
    return body + f"movl {next_offset}(%edx),%edx\njmp 8{n}b\n9{n}: movb $0,%al\noutb %al,$0xe9\n"
def status_list():
    label[0] += 1
    n = label[0]
    body = out_dword("0x4b7df0") + f"movl $1,%ebx\n8{n}: cmpl 0x4b7df0,%ebx\njg 9{n}f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n"
    body += "".join(out_dword(f"{f}(%edx)") for f in (0, 8, 0xc, 0x10))
    return body + f"incl %ebx\njmp 8{n}b\n9{n}:\n"
def state():
    body = ""
    for e in UNITS:
        rec = 0x5c8d60 + 640 * e
        body += "".join(out_dword(f"{rec + off}") for off in (0x4e, 0x8, 0xc, 0xea, 0x56, 0x5a, 0x14e, 0x17c, 0xe2))
        body += walk(f"{rec + 0xd6}", [0], 4)
    return body + walk("0x562e64", [0, 4, 8, 0xc, 0x10, 0x14, 0x18], 0x1c) + status_list()

body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
for e, x, y in orders:
    body += f"pushl ${y * 128 + x}\npushl $0\npushl $0\npushl ${e}\npushl $1\nmovl $0x43c030,%eax\ncall *%eax\naddl $20,%esp\n"
body += "movl 0x4c60fc,%ebx\nmovl $2048,%edi\n70: testl %ebx,%ebx\njz 71f\n" + out_dword("%ebx") \
    + "imull $640,%ebx,%edx\nmovl 0x5c8d60+0x96(%edx),%ebx\ndecl %edi\njnz 70b\n71: " + out_dword("$0")
for e in UNITS:
    body += dump(0x5c8d60 + 640 * e, 640)
body += "movl $0x72b190,%esi\nmovl $16384,%ecx\n72: lodsw\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\naddl $4,%esi\nloop 72b\n"
for a in BITMAPS:
    body += dump(a, 0x800)
body += walk("0x562e64", [0, 4, 8, 0xc, 0x10, 0x14, 0x18], 0x1c) + status_list()
for e in UNITS:
    body += walk(f"{0x5c8d60 + 640 * e + 0xd6}", [0], 4)
frame = ("incl 0x5c44bc\npushl $0x5c44d0\npushl $1500\npushl $5\nmovl $0x47d9f0,%eax\ncall *%eax\naddl $12,%esp\n"
         "movl $0x40cca0,%eax\ncall *%eax\nmovl $0x49e650,%eax\ncall *%eax\nmovl $0x43a150,%eax\ncall *%eax\naddl 0x4c5e80,%eax\n"
         "pushl %eax\nmovl $0x4a7960,%eax\ncall *%eax\naddl $4,%esp\nmovb $0xee,%al\noutb %al,$0xe9\n")
for _ in range(frames):
    body += frame + state()
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body, timeout=1800)
(out / f"original-unit-orders-{name}.bin").write_bytes(data)
(out / f"unit-orders-{name}.txt").write_text(" ".join([level, str(frames)] + [f"{e}:{x}:{y}" for e, x, y in orders]) + "\n")
print(f"Original unit orders {name}: {frames} frames for {UNITS}, {len(data)} bytes")
