"""Reference data for MovementWorld.refreshCell (0x4663a0) and the check flag of 0x409410 under QEMU.

    python3 check-refresh.py [LEVEL]     default LEVELS.DAT entry 30

After the standard setup and 0x465cb0, it sets flag 2 at +0x56 on up to 16 units (category 1 or 2), gives
every third of them a kind-0 entry in the status list 0x716098 (count 0x4b7df0, 24-byte entries from
0x716098: entity +0, kind +0x10), then calls 0x4663a0 for every cell in row order and dumps the eight
bitmaps (as check-movement.py). The chosen entities (int32 each, flagged then listed) go to
movement/refresh-entities-<level>.bin as: count of flagged, flagged IDs, count listed, listed IDs; the
bitmaps to movement/original-refresh-<level>.bin.

Then 0x444540(id, 1) for every other flagged unit and 0x444540(id, 0) for the rest, followed by the eight
bitmaps again and +0x56 of every flagged unit (int32 each) → movement/original-release-<level>.bin; and
LINES seeded 0x444410(x1, y1, x2, y2, bitmap) queries on those bitmaps (words x1, y1, x2, y2, bitmap index
→ movement/line-queries-<level>.bin), one result byte each → movement/original-lines-<level>.bin.
"""
import random
import os
from pathlib import Path
import struct
import sys

level = sys.argv[1] if len(sys.argv) > 1 else "30"
os.environ["QEMU_LEVEL"] = level
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
name = Path(level).stem.upper()
BITMAPS = [0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520]
units = [i for i in sorted(q.present) if 0 < i < 1024 and
         struct.unpack("<i", q.get(0x5c8d60 + 640 * i + 4, 4))[0] in (1, 2)][:16]
listed = units[::3]
body = "movl $0x465cb0,%eax\ncall *%eax\n"
for i in units:
    body += f"orl $2,{0x5c8d60 + 640 * i + 0x56}\n"
for n, i in enumerate(listed):
    body += f"movl ${i},{0x716098 + 24 * n}\nmovl $0,{0x716098 + 24 * n + 0x10}\n"
body += f"movl ${len(listed)},0x4b7df0\n"
body += """xorl %ebx,%ebx
2: xorl %ebp,%ebp
1: movl %ebx,%eax
shll $16,%eax
movw %bp,%ax
pushl %eax
movl $0x4663a0,%eax
call *%eax
addl $4,%esp
incl %ebp
cmpl $128,%ebp
jb 1b
incl %ebx
cmpl $128,%ebx
jb 2b
"""
for address in BITMAPS:
    body += f"movl ${address},%esi\nmovl $0x800,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
for k, i in enumerate(units):
    body += f"pushl ${1 - k % 2}\npushl ${i}\nmovl $0x444540,%eax\ncall *%eax\naddl $8,%esp\n"
for address in BITMAPS:
    body += f"movl ${address},%esi\nmovl $0x800,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
for i in units:
    body += f"movl ${0x5c8d60 + 640 * i + 0x56},%esi\nmovl $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
LINES = 20000
rng = random.Random(0x444410)
lines = []
for k in range(LINES):
    x1, y1 = rng.randrange(128), rng.randrange(128)
    span = 6 if k % 2 else 127
    x2 = min(127, max(0, x1 + rng.randrange(-span, span + 1)))
    y2 = min(127, max(0, y1 + rng.randrange(-span, span + 1)))
    lines.append((x1, y1, x2, y2, rng.randrange(8)))
body += "call 3f\n.short " + ", ".join(str(v) for line in lines for v in line) + f"""
3: popl %esi
movl ${LINES},%edi
4: movzwl 8(%esi),%eax
pushl BITMAPS_TABLE(,%eax,4)
"""
# The bitmap address table: pushed as immediates instead of an indexed table (no relocations here).
body = body.replace("pushl BITMAPS_TABLE(,%eax,4)\n", "".join(
    f"cmpl ${k},%eax\njne 5{k}f\npushl ${a}\njmp 6f\n5{k}:\n" for k, a in enumerate(BITMAPS)) + "6:\n")
body += """movzwl 6(%esi),%eax
pushl %eax
movzwl 4(%esi),%eax
pushl %eax
movzwl 2(%esi),%eax
pushl %eax
movzwl (%esi),%eax
pushl %eax
movl $0x444410,%eax
call *%eax
addl $20,%esp
outb %al,$0xe9
addl $10,%esi
decl %edi
jnz 4b
"""
data = q.run(body)
sizes = [8 * 0x800, 8 * 0x800 + 4 * len(units), LINES]
assert len(data) == sum(sizes), len(data)
(out / f"original-release-{name}.bin").write_bytes(data[sizes[0]:sizes[0] + sizes[1]])
(out / f"line-queries-{name}.bin").write_bytes(struct.pack(f"<{5 * LINES}H", *[v for line in lines for v in line]))
(out / f"original-lines-{name}.bin").write_bytes(data[-LINES:])
print(f"Original 0x444410: {sum(data[-LINES:])} of {LINES} lines clear")
data = data[:sizes[0]]
(out / f"original-refresh-{name}.bin").write_bytes(data)
(out / f"refresh-entities-{name}.bin").write_bytes(
    struct.pack(f"<{2 + len(units) + len(listed)}i", len(units), *units, len(listed), *listed))
print(f"Original 0x4663a0 refresh on {name}: flagged {units}, listed {listed}, set cells",
      [sum(bin(b).count("1") for b in data[k*0x800:(k+1)*0x800]) for k in range(8)])
