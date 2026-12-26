"""Reference data from the original WW2 movement routines under QEMU.

    python3 check-movement.py            first Overlord mission (archive level 13), plus the direction table
    python3 check-movement.py LEVEL      another level: a LEVELS.DAT entry index or DATA/NETWORK/NAME.LVL

direction: 0x40ad70(&from, &to) for from = (127, 127) and to = (127 + dx, 127 + dy) for every dx, dy in
−127…127, row by row (dy outer, dx inner), one byte each → movement/original-direction.bin. The routine only
uses to − from, so this covers every pair of cells on a 128 × 128 map.
deltas: the 0x4b7d70 table, 8 entries of (int16 dx, int16 dy) → movement/original-deltas.bin
distance: 0x487760(from, to) for the same pairs, one little-endian word each, with the x87 control word
0x027f that Windows processes start with → movement/original-distance.bin

Per level, after the standard mission setup (suffix "" for the default level, else "-NAME"):
bitmaps: the passability bitmaps built by 0x465cb0, 0x800 bytes each (bit 7 − (cell & 7) of byte cell / 8,
cell = y × 128 + x) in BITMAPS order → movement/original-bitmaps<suffix>.bin
choice: 0x443e30(id) for id 1…1023 as an index into BITMAPS (0xff for any other address), one byte each
→ movement/original-choice<suffix>.bin
occupant: 0x408610(category, x, y) for each category in CATEGORIES and every cell, row by row, one
little-endian word each → movement/original-occupant<suffix>.bin
waypoints: after 0x465cb0, 0x49e3e0(entity, start, goal) for seeded queries (up to two entities per bitmap
choice, PAIRS each: half random cells, half goals within 12 cells of the start). The query table is
movement/waypoint-queries<suffix>.bin (words entity, start x, start y, goal x, goal y); the results are
movement/original-waypoints<suffix>.bin, words x, y, or 0xffff 0xffff for a null result.
"""
import os
import random
from pathlib import Path
import struct
import sys

level = sys.argv[1] if len(sys.argv) > 1 else None
if level:
    os.environ["QEMU_LEVEL"] = level
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
out.mkdir(exist_ok=True)
suffix = "" if level is None else "-" + Path(level).stem.upper()

if level is None:
    R = 127
    body = f"""movw ${R},0x1fe000
movw ${R},0x1fe002
xorl %ebx,%ebx
2: xorl %ebp,%ebp
1: movw %bp,0x1fe010
movw %bx,0x1fe012
pushl $0x1fe010
pushl $0x1fe000
movl $0x40ad70,%eax
call *%eax
addl $8,%esp
outb %al,$0xe9
incl %ebp
cmpl ${2 * R},%ebp
jbe 1b
incl %ebx
cmpl ${2 * R},%ebx
jbe 2b
movl $0x4b7d70,%esi
movl $32,%ecx
3: lodsb
outb %al,$0xe9
loop 3b
"""
    data = q.run(body, setup=False)
    assert len(data) == (2 * R + 1) ** 2 + 32, len(data)
    (out / "original-direction.bin").write_bytes(data[:-32])
    (out / "original-deltas.bin").write_bytes(data[-32:])
    print(f"Original 0x40ad70: {len(data) - 32} directions, counts", [data[:-32].count(d) for d in range(8)])
    print("Original 0x4b7d70 deltas:", struct.unpack("<16h", data[-32:]))

    body = f"""fninit
movw $0x027f,0x1fe020
fldcw 0x1fe020
xorl %ebx,%ebx
2: xorl %ebp,%ebp
1: movl %ebx,%eax
shll $16,%eax
movw %bp,%ax
pushl %eax
pushl ${R | R << 16}
movl $0x487760,%eax
call *%eax
addl $8,%esp
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
incl %ebp
cmpl ${2 * R},%ebp
jbe 1b
incl %ebx
cmpl ${2 * R},%ebx
jbe 2b
"""
    data = q.run(body, setup=False)
    assert len(data) == 2 * (2 * R + 1) ** 2, len(data)
    (out / "original-distance.bin").write_bytes(data)
    print("Original 0x487760: largest distance", max(struct.unpack(f"<{len(data) // 2}H", data)))

BITMAPS = [0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520]
CATEGORIES = [1, 2, 3, 4, 5, 6, 7, 11, 12]
IDS = 1024
body = "movl $0x465cb0,%eax\ncall *%eax\n"
for address in BITMAPS:
    body += f"movl ${address},%esi\nmovl $0x800,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
# 0x443e30(id) returns a bitmap address; report its low word.
body += f"""movl $1,%ebx
4: pushl %ebx
movl $0x443e30,%eax
call *%eax
addl $4,%esp
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
incl %ebx
cmpl ${IDS},%ebx
jb 4b
"""
for category in CATEGORIES:
    body += f"""xorl %ebx,%ebx
6: xorl %ebp,%ebp
5: pushl %ebx
pushl %ebp
pushl ${category}
movl $0x408610,%eax
call *%eax
addl $12,%esp
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
incl %ebp
cmpl $128,%ebp
jb 5b
incl %ebx
cmpl $128,%ebx
jb 6b
"""
data = q.run(body)
sizes = [8 * 0x800, 2 * (IDS - 1), 2 * len(CATEGORIES) * 16384]
assert len(data) == sum(sizes), len(data)
bitmaps, rest = data[:sizes[0]], data[sizes[0]:]
choices, occupants = rest[:sizes[1]], rest[sizes[1]:]
(out / f"original-bitmaps{suffix}.bin").write_bytes(bitmaps)
low = [address & 0xffff for address in BITMAPS]
choice = bytes(low.index(w) if w in low else 0xff for w in struct.unpack(f"<{IDS - 1}H", choices))
(out / f"original-choice{suffix}.bin").write_bytes(choice)
(out / f"original-occupant{suffix}.bin").write_bytes(occupants)
print(f"Original 0x465cb0 bitmaps{suffix}, set cells:",
      [sum(bin(b).count("1") for b in bitmaps[i*0x800:(i+1)*0x800]) for i in range(8)])
print("Original 0x443e30 choices:", {i: choice.count(i) for i in range(8)})
print("Original 0x408610 occupied cells per category:",
      {c: sum(1 for w in struct.unpack_from("<16384H", occupants, 2 * 16384 * k) if w) for k, c in enumerate(CATEGORIES)})

PAIRS = 2000
rng = random.Random(0x49e3e0)
queries = []
for bitmap in range(8):
    for entity in [i + 1 for i, c in enumerate(choice) if c == bitmap and i + 1 in q.present][:2]:
        for k in range(PAIRS):
            sx, sy = rng.randrange(128), rng.randrange(128)
            if k % 2:
                gx, gy = rng.randrange(128), rng.randrange(128)
            else:
                gx = min(127, max(0, sx + rng.randrange(-12, 13)))
                gy = min(127, max(0, sy + rng.randrange(-12, 13)))
            queries.append((entity, sx, sy, gx, gy))
table = struct.pack(f"<{5 * len(queries)}H", *[v for query in queries for v in query])
body = f"""movl $0x465cb0,%eax
call *%eax
call 1f
.short {", ".join(str(v) for query in queries for v in query)}
1: popl %esi
movl ${len(queries)},%edi
2: movzwl 8(%esi),%eax
shll $16,%eax
movw 6(%esi),%ax
pushl %eax
movzwl 4(%esi),%eax
shll $16,%eax
movw 2(%esi),%ax
pushl %eax
movzwl (%esi),%eax
pushl %eax
movl $0x49e3e0,%eax
call *%eax
addl $12,%esp
testl %eax,%eax
jnz 3f
movl $0x1fe030,%eax
movl $0xffffffff,(%eax)
3: movl (%eax),%eax
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
shrl $16,%eax
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
addl $10,%esi
decl %edi
jnz 2b
"""
# 0x4488d0 (malloc and clear) runs the CRT heap, which this image never initialises: replace it with a bump
# allocator from 0xc00000 (fresh RAM reads as zero, as the cleared block would), and free 0x448910 with ret.
q.put(0x200400, bytes.fromhex("a1e07f2000 85c0 7505 b80000c000 8b4c2404 83c10f 83e1f0 8d1408 8915e07f2000 c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body)
assert len(data) == 4 * len(queries), len(data)
(out / f"waypoint-queries{suffix}.bin").write_bytes(table)
(out / f"original-waypoints{suffix}.bin").write_bytes(data)
nulls = sum(1 for i in range(len(queries)) if data[4 * i:4 * i + 4] == b"\xff" * 4)
print(f"Original 0x49e3e0: {len(queries)} queries for entities",
      sorted({query[0] for query in queries}), f"{nulls} null")
