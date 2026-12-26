"""Reference data for the WW2 cell search at 0x410340 under QEMU.

    python3 check-cell-search.py [LEVEL]     default: archive level 13 (LEVELS.DAT entry 12)

After the standard setup and 0x465cb0, it runs 0x410340(entity, from, to, cb) for seeded queries (up to
six units of categories 1 and 2, PER queries each: half from the unit's own cell, half from a random cell;
half of the goals within 24 cells). `cb` is a stub in the probe that writes 0xcb, then 0x01 + x, y words
for each cell of the list it is given, and 0x00. After each call the guest writes 0xee, the return byte,
and the entity's +0x17e, +0x182 and +0xe2 dwords (the fields case 2 rewrites; they persist between
queries). Like its caller 0x444600, the probe only searches towards goals that 0x40e730(entity, goal, 1)
accepts; for others it writes 0xdd instead (0x410340 hangs in 0x40ff00 on some impassable goals). Queries (words entity, from x, from y, to x, to y) → movement/cell-queries<suffix>.bin, output →
movement/original-cell-search<suffix>.bin. Allocations restart at 0x1000000 before each query.
"""
import os
from pathlib import Path
import random
import struct
import sys

level = sys.argv[1] if len(sys.argv) > 1 else None
if level:
    os.environ["QEMU_LEVEL"] = level
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
suffix = "" if level is None else "-" + Path(level).stem.upper()
# FLAGGED=1 also sets flag 2 at +0x56 on every other category-1/2 unit that is not searched for and lists it
# with kind 0 in the status list 0x716098 (so it still blocks), so tracers meet blocking units (code 4); the IDs go to movement/cell-flagged<suffix>.bin and outputs get "-FLAGGED".
flagged_run = os.environ.get("FLAGGED") == "1"
PER = 100
rng = random.Random(0x410340)
def field(i, off, fmt="<i", size=4):
    return struct.unpack(fmt, q.get(0x5c8d60 + 640 * i + off, size))[0]
units = [i for i in sorted(q.present) if 0 < i < 1024 and field(i, 4) in (1, 2)]
classes = {i: struct.unpack("<i", q.get(0x4bc57c + 184 * field(i, 0), 4))[0] for i in units}
chosen = [i for i in units if classes[i] == 2][:2]
chosen += [i for i in units if i not in chosen][:6 - len(chosen)]
flagged = [i for i in units if i not in chosen][::2] if flagged_run else []
if flagged_run:
    (out / f"cell-flagged{suffix}.bin").write_bytes(struct.pack(f"<{len(flagged)}i", *flagged))
    suffix += "-FLAGGED"
queries = []
for e in chosen:
    for k in range(PER):
        if k % 2:
            fx, fy = field(e, 0x4e, "<h", 2), field(e, 0x50, "<h", 2)
        else:
            fx, fy = rng.randrange(128), rng.randrange(128)
        span = 24 if k % 4 < 2 else 127
        queries.append((e, fx, fy, min(127, max(0, fx + rng.randrange(-span, span + 1))),
                        min(127, max(0, fy + rng.randrange(-span, span + 1)))))

# QUERIES=a:b runs only that slice (for diagnosis; the reference files are then not written).
part = os.environ.get("QUERIES")
if part:
    a, b = (int(v) for v in part.split(":"))
    queries = queries[a:b]
else:
    (out / f"cell-queries{suffix}.bin").write_bytes(struct.pack(f"<{5 * len(queries)}H", *[v for qy in queries for v in qy]))

def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")

body = """movl $0x465cb0,%eax
call *%eax
""" + "".join(f"orl $2,{0x5c8d60 + 640 * i + 0x56}\nmovl ${i},{0x716098 + 24 * k}\nmovl $0,{0x716098 + 24 * k + 0x10}\n"
             for k, i in enumerate(flagged[:0xf9])) + f"movl ${min(len(flagged), 0xf9)},0x4b7df0\n" + """jmp 20f
10: movl 8(%esp),%edx
movb $0xcb,%al
outb %al,$0xe9
11: testl %edx,%edx
jz 12f
movb $1,%al
outb %al,$0xe9
""" + out_dword("(%edx)") + """movl 4(%edx),%edx
jmp 11b
12: movb $0,%al
outb %al,$0xe9
ret
20: call 21f
21: popl %ecx
leal (10b-21b)(%ecx),%ecx
movl %ecx,0x1fe060
call 22f
.short """ + ", ".join(str(v) for qy in queries for v in qy) + f"""
22: popl %esi
movl ${len(queries)},%edi
23: movl $0x1000000,0x207fe0
movzwl 8(%esi),%eax
shll $16,%eax
movw 6(%esi),%ax
movl %eax,0x1fe070
pushl $1
pushl $0x1fe070
movzwl (%esi),%eax
pushl %eax
movl $0x40e730,%eax
call *%eax
addl $12,%esp
testl %eax,%eax
jnz 24f
movb $0xdd,%al
outb %al,$0xe9
jmp 25f
24: pushl 0x1fe060
pushl 0x1fe070
movzwl 4(%esi),%eax
shll $16,%eax
movw 2(%esi),%ax
pushl %eax
movzwl (%esi),%eax
pushl %eax
movl $0x410340,%eax
call *%eax
addl $16,%esp
movl %eax,%ebx
movb $0xee,%al
outb %al,$0xe9
movb %bl,%al
outb %al,$0xe9
movzwl (%esi),%ebx
imull $640,%ebx
addl $0x5c8d60,%ebx
""" + out_dword("0x17e(%ebx)") + out_dword("0x182(%ebx)") + out_dword("0xe2(%ebx)") + """25: addl $10,%esi
decl %edi
jnz 23b
"""
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body, timeout=int(os.environ.get("TIMEOUT", "1800")))
if part:
    sys.stdout.buffer.write(data.hex(" ").encode() + b"\n")
    sys.exit()
(out / f"original-cell-search{suffix}.bin").write_bytes(data)
print(f"Original 0x410340{suffix}: {len(queries)} queries for {chosen} (classes {[classes[i] for i in chosen]}),",
      f"{data.count(0xcb)} callback markers (approx.), {len(data)} bytes")
