"""Reference data for the unit step: the first Overlord mission under QEMU.

    python3 check-unit-step.py [NAME FRAMES EVENT...]

Default: NAME "" (file original-unit-step.bin), 120 frames, the events of the recorded group move. Other
scenarios write original-unit-step-NAME.bin; events are down:x:y / up:x:y in screen pixels.

After the standard setup and 0x465cb0, with rand 0x4a7970 replaced by `return 99` (so the facing of
waiting units is reproducible), the probe box-selects the starting party and clicks the ground at (16, 9)
through the original mouse handlers (as check-input.py: down:60:170 up:320:310 down:404:253 up:404:253),
then runs FRAMES mission frames (0x5c44bc + 1, 0x47d9f0, the world update 0x40cca0, the path pass 0x49e650,
the srand reseed). Output → movement/original-unit-step.bin:
- after the click: the entity order (0x4c60fc, next at +0x96) as dwords ending with 0, the 640-byte records
  of the party, the occupant words of all cells, the eight bitmaps, the request list, the status list
  (count, then entity, timer, copy, kind per entry) and each party unit's path
- per frame: 0xee, then per party unit +0x4e (x | y << 16), +0x8, +0xc, +0xea, +0x56, +0x5a, +0x14e, +0x17c,
  +0xe2 (dwords) and its path, then the request list and the status list
Lists: 0x01 + dwords per node, then 0x00. Unported routines are not stubbed: the world update runs whole.
"""
import os
from pathlib import Path
import struct
import sys

os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
NAME = sys.argv[1] if len(sys.argv) > 1 else ""
FRAMES = int(sys.argv[2]) if len(sys.argv) > 2 else 120
EVENTS = [(k, int(x), int(y)) for k, x, y in (e.split(":") for e in sys.argv[3:])] or \
    [("down", 60, 170), ("up", 320, 310), ("down", 404, 253), ("up", 404, 253)]
PARTY = [1, 4, 5, 6, 7, 8, 9, 10]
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
    body = f"movl {head},%edx\n{100 + n}: testl %edx,%edx\njz {100 + n}f\n" .replace(f"jz {100 + n}f", f"jz 9{n}f")
    body = f"movl {head},%edx\n8{n}: testl %edx,%edx\njz 9{n}f\nmovb $1,%al\noutb %al,$0xe9\n"
    body += "".join(out_dword(f"{f}(%edx)") for f in fields)
    body += f"movl {next_offset}(%edx),%edx\njmp 8{n}b\n9{n}: movb $0,%al\noutb %al,$0xe9\n"
    return body
def status_list():
    label[0] += 1
    n = label[0]
    body = out_dword("0x4b7df0") + f"movl $1,%ebx\n8{n}: cmpl 0x4b7df0,%ebx\njg 9{n}f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n"
    body += "".join(out_dword(f"{f}(%edx)") for f in (0, 8, 0xc, 0x10))
    body += f"incl %ebx\njmp 8{n}b\n9{n}:\n"
    return body
def state():
    body = ""
    for e in PARTY:
        rec = 0x5c8d60 + 640 * e
        body += "".join(out_dword(f"{rec + off}") for off in (0x4e, 0x8, 0xc, 0xea, 0x56, 0x5a, 0x14e, 0x17c, 0xe2))
        body += walk(f"{rec + 0xd6}", [0], 4)
    return body + walk("0x562e64", [0, 4, 8, 0xc, 0x10, 0x14, 0x18], 0x1c) + status_list()

body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
for kind, x, y in EVENTS:
    lparam = x | y << 16
    body += f"movw ${x},0x4dc0e1\nmovw ${y},0x4dc0e3\n"
    if kind == "down":
        body += f"movl $1,0x4c67c0\npushl ${lparam}\nmovl $0x4740c0,%eax\ncall *%eax\naddl $4,%esp\n"
    else:
        body += f"movl $0,0x4c67c0\npushl ${lparam}\npushl $0\nmovl $0x472e60,%eax\ncall *%eax\naddl $8,%esp\n"
# Entity order: walk 0x4c60fc through +0x96 (IDs), at most 2048.
body += "movl 0x4c60fc,%ebx\nmovl $2048,%edi\n70: testl %ebx,%ebx\njz 71f\n" + out_dword("%ebx") \
    + "imull $640,%ebx,%edx\nmovl 0x5c8d60+0x96(%edx),%ebx\ndecl %edi\njnz 70b\n71: " + out_dword("$0")
for e in PARTY:
    body += dump(0x5c8d60 + 640 * e, 640)
body += "movl $0x72b190,%esi\nmovl $16384,%ecx\n72: lodsw\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\naddl $4,%esi\nloop 72b\n"
for a in BITMAPS:
    body += dump(a, 0x800)
body += walk("0x562e64", [0, 4, 8, 0xc, 0x10, 0x14, 0x18], 0x1c) + status_list()
for e in PARTY:
    body += walk(f"{0x5c8d60 + 640 * e + 0xd6}", [0], 4)
frame = ("incl 0x5c44bc\npushl $0x5c44d0\npushl $1500\npushl $5\nmovl $0x47d9f0,%eax\ncall *%eax\naddl $12,%esp\n"
         "movl $0x40cca0,%eax\ncall *%eax\nmovl $0x49e650,%eax\ncall *%eax\nmovl $0x43a150,%eax\ncall *%eax\naddl 0x4c5e80,%eax\n"
         "pushl %eax\nmovl $0x4a7960,%eax\ncall *%eax\naddl $4,%esp\nmovb $0xee,%al\noutb %al,$0xe9\n")
for _ in range(FRAMES):
    body += frame + state()
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
# The sprite-insert hooks of qemu_probe would interleave their logs; movement does not need them.
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body, timeout=1800)
(out / f"original-unit-step{'-' + NAME if NAME else ''}.bin").write_bytes(data)
(out / f"unit-step-events{'-' + NAME if NAME else ''}.txt").write_text(" ".join(f"{k}:{x}:{y}" for k, x, y in EVENTS) + "\n")
print(f"Original unit step {NAME or 'group'}: {FRAMES} frames, {len(data)} bytes")
