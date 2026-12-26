"""Reference data for the path setup 0x444600 (TASKS 1.7d) under QEMU.

    python3 check-path-setup.py [LEVEL]     default: archive level 13 (LEVELS.DAT entry 12)

After the standard setup and 0x465cb0, it calls 0x444600(entity, start, goal, handler) for seeded queries
(the units check-cell-search.py picks, PER queries each, starting at the unit's cell), with
the handlers of 0x4cf8dc in turn: 0x428e30, 0x428e90, 0x429170. Queries alternate (in threes) between
0x444600 and 0x444cb0. After each call the guest writes 0xee, the return dword, the entity's path list at +0xd6 (0x01 + x, y words per cell, then 0x00) and its +0xda tail
cell (or 0xffffffff), +0x56, +0x14e, +0x17e, +0x182 and +0xe2, then the path request list 0x562e64 (0x01 + the 7 dwords per
request, then 0x00). At the end it writes the eight bitmaps.
Paths persist in the entity between queries, as in play, so allocations are not restarted. When the guest
times out (0x443f50 can search forever), the output written so far is kept.
Queries (words entity, start x, start y, goal x, goal y, handler index, 0 for 0x444600 / 1 for 0x444cb0) → movement/setup-queries<suffix>.bin,
output → movement/original-path-setup<suffix>.bin.
"""
import os
from pathlib import Path
import random
import struct
import sys

level = sys.argv[1] if len(sys.argv) > 1 else None
if level:
    os.environ["QEMU_LEVEL"] = level
os.environ.setdefault("QEMU_MEMORY", "512")  # every cell search leaks nodes under the bump allocator
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
suffix = "" if level is None else "-" + Path(level).stem.upper()
PER = 100
HANDLERS = [0x428e30, 0x428e90, 0x429170]
BITMAPS = [0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520]
rng = random.Random(0x444600)
def field(i, off, fmt="<i", size=4):
    return struct.unpack(fmt, q.get(0x5c8d60 + 640 * i + off, size))[0]
units = [i for i in sorted(q.present) if 0 < i < 1024 and field(i, 4) in (1, 2)]
classes = {i: struct.unpack("<i", q.get(0x4bc57c + 184 * field(i, 0), 4))[0] for i in units}
chosen = [i for i in units if classes[i] == 2][:2]
chosen += [i for i in units if i not in chosen][:6 - len(chosen)]
queries = []
for e in chosen:
    for k in range(PER):
        # Path requests always start at the unit's own cell; elsewhere 0x443f50 can search forever.
        fx, fy = field(e, 0x4e, "<h", 2), field(e, 0x50, "<h", 2)
        span = 24 if k % 4 < 2 else 127
        queries.append((e, fx, fy, min(127, max(0, fx + rng.randrange(-span, span + 1))),
                        min(127, max(0, fy + rng.randrange(-span, span + 1))), k % 3, (k // 3) % 2))
(out / f"setup-queries{suffix}.bin").write_bytes(struct.pack(f"<{7 * len(queries)}H", *[v for qy in queries for v in qy]))

def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")

body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\ncall 22f\n.short "
body += ", ".join(str(v) for qy in queries for v in qy) + f"""
22: popl %esi
movl ${len(queries)},%edi
23: movzwl 10(%esi),%eax
cmpl $0,%eax
jne 30f
pushl ${HANDLERS[0]}
jmp 33f
30: cmpl $1,%eax
jne 31f
pushl ${HANDLERS[1]}
jmp 33f
31: pushl ${HANDLERS[2]}
33: movzwl 8(%esi),%eax
shll $16,%eax
movw 6(%esi),%ax
pushl %eax
movzwl 4(%esi),%eax
shll $16,%eax
movw 2(%esi),%ax
pushl %eax
movzwl (%esi),%eax
pushl %eax
movzwl 12(%esi),%ebx
movl $0x444600,%eax
testl %ebx,%ebx
jz 34f
movl $0x444cb0,%eax
34: call *%eax
addl $16,%esp
movl %eax,0x1fe080
movb $0xee,%al
outb %al,$0xe9
""" + out_dword("0x1fe080") + """movzwl (%esi),%ebx
imull $640,%ebx
addl $0x5c8d60,%ebx
movl 0xd6(%ebx),%edx
11: testl %edx,%edx
jz 12f
movb $1,%al
outb %al,$0xe9
""" + out_dword("(%edx)") + """movl 4(%edx),%edx
jmp 11b
12: movb $0,%al
outb %al,$0xe9
movl 0xda(%ebx),%edx
testl %edx,%edx
jnz 13f
movl $0xffffffff,0x1fe084
jmp 14f
13: movl (%edx),%eax
movl %eax,0x1fe084
14: """ + out_dword("0x1fe084") + out_dword("0x56(%ebx)") + out_dword("0x14e(%ebx)") + out_dword("0x17e(%ebx)") \
    + out_dword("0x182(%ebx)") + out_dword("0xe2(%ebx)") + """movl 0x562e64,%edx
15: testl %edx,%edx
jz 16f
movb $1,%al
outb %al,$0xe9
""" + "".join(out_dword(f"{4 * k}(%edx)") for k in range(7)) + """movl 0x1c(%edx),%edx
jmp 15b
16: movb $0,%al
outb %al,$0xe9
addl $14,%esi
decl %edi
jnz 23b
"""
for address in BITMAPS:
    body += f"movl ${address},%esi\nmovl $0x800,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data, complete = q.run(body, timeout=int(os.environ.get("TIMEOUT", "1800")), partial=True)
# A run that times out (0x443f50 searching forever) keeps the queries it completed; the comparison stops at
# the first incomplete one and reports it.
(out / f"original-path-setup{suffix}.bin").write_bytes(data)
print(f"Original 0x444600{suffix}: {len(queries)} queries for {chosen} (classes {[classes[i] for i in chosen]}),",
      f"{len(data)} bytes" + ("" if complete else f", TIMED OUT after {data.count(0xee)} queries (approx.)"))
