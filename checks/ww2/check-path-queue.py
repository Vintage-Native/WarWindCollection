"""Reference data for PathQueue: the original path request list under QEMU.

    python3 check-path-queue.py [LEVEL]     default LEVELS.DAT entry 30, which has movement classes 1 and 2

Runs a seeded sequence of operations against 0x49e2a0 (request), 0x49e370 (pop) and writes to an entity's
order mode +0x13a (which 0x49e170 reads for the priority). Operations, 7 little-endian int32 each
(kind 0 request / 1 pop / 2 set mode, entity, start x, start y, goal x, goal y, parameter or mode)
→ movement/queue-ops-<level>.bin. After every operation the guest writes: 0xf9 if the request was rejected
(the hooked diagnostic 0x448680), a marker 0xaa, then each list entry as 0x01 followed by its 7 dwords
(+0x0…+0x18), and 0x00 → movement/original-queue-<level>.bin.
"""
import os
from pathlib import Path
import random
import struct
import sys

level = sys.argv[1] if len(sys.argv) > 1 else "30"
os.environ["QEMU_LEVEL"] = level
import qemu_probe as q

out = Path(__file__).resolve().parent / "movement"
name = Path(level).stem.upper()
rng = random.Random(0x562e64)
# A small pool so that requests for the same entity meet in the list: four entities of movement class 1,
# four of class 2 (0x4bc57c + 184 × type) and two others, as far as the level has them.
def movement_class(entity):
    record = 0x5c8d60 + 640 * entity
    kind = struct.unpack("<I", q.get(record, 4))[0]
    return struct.unpack("<i", q.get(0x4bc57c + 184 * kind, 4))[0]
candidates = sorted(i for i in q.present if 0 < i < 1024)
pool = []
for wanted, count in [(1, 4), (2, 4), (None, 2)]:
    group = [i for i in candidates if (movement_class(i) == wanted if wanted else movement_class(i) not in (1, 2))]
    pool += rng.sample(group, min(count, len(group)))
ops = []
for _ in range(600):
    r = rng.random()
    if r < 0.6:
        coords = [rng.randrange(128) for _ in range(4)]
        if rng.random() < 0.08:
            coords[rng.randrange(4)] = rng.choice([-1, 128, -5, 200])
        ops.append((0, rng.choice(pool), *coords, rng.randrange(4)))
    elif r < 0.85:
        ops.append((1, 0, 0, 0, 0, 0, 0))
    else:
        ops.append((2, rng.choice(pool), 0, 0, 0, 0, rng.choice([0, 1, 1, 6])))

def out_dword(source):
    return f"movl {source},%eax\n" + "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n"

body = "jmp 9f\ndump:\nmovb $0xaa,%al\noutb %al,$0xe9\nmovl 0x562e64,%esi\n1: testl %esi,%esi\njz 2f\nmovb $1,%al\noutb %al,$0xe9\n"
for k in range(7):
    body += out_dword(f"{4 * k}(%esi)")
body += "movl 0x1c(%esi),%esi\njmp 1b\n2: movb $0,%al\noutb %al,$0xe9\nret\n9:\n"
for kind, entity, sx, sy, gx, gy, value in ops:
    if kind == 0:
        for v in [value, gy, gx, sy, sx, entity]:
            body += f"pushl ${v & 0xffffffff}\n"
        body += "movl $0x49e2a0,%eax\ncall *%eax\naddl $24,%esp\n"
    elif kind == 1:
        body += "movl $0x49e370,%eax\ncall *%eax\n"
    else:
        body += f"movl ${value},{0x5c8d60 + 640 * entity + 0x13a}\n"
    body += "call dump\n"

# The CRT heap is not initialised in this image: bump allocator for 0x4488d0, ret for free 0x448910.
q.put(0x200400, bytes.fromhex("a1e07f2000 85c0 7505 b80000c000 8b4c2404 83c10f 83e1f0 8d1408 8915e07f2000 c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
data = q.run(body, setup=False)
(out / f"queue-ops-{name}.bin").write_bytes(b"".join(struct.pack("<7i", *op) for op in ops))
(out / f"original-queue-{name}.bin").write_bytes(data)
print(f"Original path queue on {name}: {len(ops)} operations, {data.count(0xf9)} rejections (approx.),",
      f"entities {pool}")
