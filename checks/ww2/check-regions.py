"""Reference data for the region map from the original code under QEMU.

    python3 check-regions.py [LEVEL]     default: archive level 13 (LEVELS.DAT entry 12)

After the standard setup and 0x465cb0 (which ends with 0x4409d0), the guest writes:
- the region bytes 0x8e6650 (0x4000), the region count byte 0x8ea650, the blocked components 0x8d1ff0
  (0x10000), their count 0x8e6640 and the record count 0x8ea658 (dwords)
- for each of the 500 records at 0x8e1ff0: its region list (+0x1c) and object list (+0x20), each as 0x01 +
  dword per node and a closing 0x00
- for each of the 100 hash buckets 0x4c2a18: 0x01 + key + value per node, then 0x00
- 0x43fe80(a, b) for a, b in 0…min(count, 30), one byte each (row a, column b)
- 0x440b50 for seeded queries (x1, y1, x2, y2), one byte each
- 0x440a80 for seeded queries (from, to), the resulting point as two words
Queries are stored as words in movement/region-queries<suffix>.bin (reach queries, then clip queries); the
output in movement/original-regions<suffix>.bin. Allocations restart at 0x1000000 before each query (the
blocks are zeroed as 0x4488d0 does; the setup's lists live below that).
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
REACH, CLIP, PAIRS = 20000, 3000, 30
rng = random.Random(0x440b50)
reach = []
for k in range(REACH):
    x1, y1 = rng.randrange(128), rng.randrange(128)
    span = 10 if k % 2 else 127
    reach.append((x1, y1, min(127, max(0, x1 + rng.randrange(-span, span + 1))),
                  min(127, max(0, y1 + rng.randrange(-span, span + 1)))))
clip = [(rng.randrange(128), rng.randrange(128), rng.randrange(128), rng.randrange(128)) for _ in range(CLIP)]

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")

def walk(head, fields):
    """Emit 0x01 + the dwords at `fields` for each node of the list at `head` (next at +4 or +8), then 0x00."""
    body = f"movl {head},%edi\n2: testl %edi,%edi\njz 3f\nmovb $1,%al\noutb %al,$0xe9\n"
    for f in fields:
        body += out_dword(f"{f}(%edi)")
    body += f"movl {4 * len(fields) if len(fields) > 1 else 4}(%edi),%edi\njmp 2b\n3: movb $0,%al\noutb %al,$0xe9\n"
    return body

body = "movl $0x465cb0,%eax\ncall *%eax\n"
body += dump(0x8e6650, 0x4000) + dump(0x8ea650, 1) + dump(0x8d1ff0, 0x10000) + dump(0x8e6640, 4) + dump(0x8ea658, 4)
for i in range(500):
    body += walk(f"{0x8e1ff0 + 0x24 * i + 0x1c}", [0]) + walk(f"{0x8e1ff0 + 0x24 * i + 0x20}", [0])
for b in range(100):
    body += walk(f"{0x4c2a18 + 4 * b}", [0, 4])
RESET = "movl $0x1000000,0x207fe0\n"
# 0x43fe80 for all pairs up to min(count, PAIRS): the bound is read in the guest.
body += f"""movzbl 0x8ea650,%eax
cmpl ${PAIRS},%eax
jbe 4f
movl ${PAIRS},%eax
4: movl %eax,0x1fe040
xorl %ebx,%ebx
5: xorl %ebp,%ebp
6: {RESET}pushl %ebp
pushl %ebx
movl $0x43fe80,%eax
call *%eax
addl $8,%esp
outb %al,$0xe9
incl %ebp
cmpl 0x1fe040,%ebp
jbe 6b
incl %ebx
cmpl 0x1fe040,%ebx
jbe 5b
"""
body += "call 7f\n.short " + ", ".join(str(v) for qy in reach + clip for v in qy) + f"""
7: popl %esi
movl ${REACH},%edi
8: {RESET}movzwl 6(%esi),%eax
pushl %eax
movzwl 4(%esi),%eax
pushl %eax
movzwl 2(%esi),%eax
pushl %eax
movzwl (%esi),%eax
pushl %eax
movl $0x440b50,%eax
call *%eax
addl $16,%esp
outb %al,$0xe9
addl $8,%esi
decl %edi
jnz 8b
movl ${CLIP},%edi
9: {RESET}movl 4(%esi),%eax
movl %eax,0x1fe050
pushl $0x1fe050
pushl (%esi)
movl $0x440a80,%eax
call *%eax
addl $8,%esp
movl 0x1fe050,%eax
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
shrl $16,%eax
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
addl $8,%esi
decl %edi
jnz 9b
"""
# Bump allocator for 0x4488d0 that zeroes its blocks (stdcall-free cdecl, size at [esp + 4]); free is ret.
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body, timeout=1800)
(out / f"region-queries{suffix}.bin").write_bytes(struct.pack(f"<{4 * (REACH + CLIP)}H", *[v for qy in reach + clip for v in qy]))
(out / f"original-regions{suffix}.bin").write_bytes(data)
count = data[0x4000]
print(f"Original region map{suffix}: {count} regions,",
      f"{struct.unpack_from('<i', data, 0x4001 + 0x10000)[0]} blocked components,",
      f"{struct.unpack_from('<i', data, 0x4005 + 0x10000)[0]} bridge records, {len(data)} bytes")
