"""Reference data for MovementWorld.pathPass (0x49e650) under QEMU.

    python3 check-path-pass.py [LEVEL]     default: archive level 13 (LEVELS.DAT entry 12)

After the standard setup and 0x465cb0, ROUNDS times: queue one request per unit (the units
check-cell-search.py picks) with 0x49e2a0(entity, own cell, seeded goal, parameter 0/1/2), then run 0x49e650
PASSES times. The two routines the pass reaches but the port does not have are stubbed: 0x453f40 writes
0xf7, 0x53 and its entity, 0x43c030 writes 0xf7, 0x3c and its entity (second argument), and both return.
After each pass the guest writes 0xee, the request list (0x01 + 7 dwords per request, then 0x00) and for
each unit its path (0x01 + x, y words per cell, then 0x00) and +0x56, +0x5a, +0xc, +0x14e, +0x17e.
Requests (words entity, goal x, goal y, parameter per queued request) → movement/pass-requests<suffix>.bin,
output → movement/original-path-pass<suffix>.bin.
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
ROUNDS, PASSES = 12, 10
rng = random.Random(0x49e650)
def field(i, off, fmt="<i", size=4):
    return struct.unpack(fmt, q.get(0x5c8d60 + 640 * i + off, size))[0]
units = [i for i in sorted(q.present) if 0 < i < 1024 and field(i, 4) in (1, 2)]
classes = {i: struct.unpack("<i", q.get(0x4bc57c + 184 * field(i, 0), 4))[0] for i in units}
chosen = [i for i in units if classes[i] == 2][:2]
chosen += [i for i in units if i not in chosen][:6 - len(chosen)]
requests = []
for r in range(ROUNDS):
    for e in chosen:
        x, y = field(e, 0x4e, "<h", 2), field(e, 0x50, "<h", 2)
        span = 20 if r % 2 else 127
        requests.append((e, min(127, max(0, x + rng.randrange(-span, span + 1))),
                         min(127, max(0, y + rng.randrange(-span, span + 1))), rng.randrange(3)))
(out / f"pass-requests{suffix}.bin").write_bytes(struct.pack(f"<{4 * len(requests)}H", *[v for t in requests for v in t]))

def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")

body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\njmp 90f\n"
# dump routine
body += "80: movb $0xee,%al\noutb %al,$0xe9\nmovl 0x562e64,%edx\n81: testl %edx,%edx\njz 82f\nmovb $1,%al\noutb %al,$0xe9\n"
body += "".join(out_dword(f"{4 * k}(%edx)") for k in range(7))
body += "movl 0x1c(%edx),%edx\njmp 81b\n82: movb $0,%al\noutb %al,$0xe9\n"
for e in chosen:
    rec = 0x5c8d60 + 640 * e
    body += f"movl {rec + 0xd6},%edx\n83{e}: testl %edx,%edx\njz 84{e}f\nmovb $1,%al\noutb %al,$0xe9\n"
    body += out_dword("(%edx)") + f"movl 4(%edx),%edx\njmp 83{e}b\n84{e}: movb $0,%al\noutb %al,$0xe9\n"
    for off in (0x56, 0x5a, 0xc, 0x14e, 0x17e):
        body += out_dword(f"{rec + off}")
body += "ret\n90:\n"
k = 0
for r in range(ROUNDS):
    for e in chosen:
        _, gx, gy, param = requests[k]; k += 1
        body += (f"pushl ${param}\npushl ${gy}\npushl ${gx}\nmovswl {0x5c8d60 + 640 * e + 0x50},%eax\npushl %eax\n"
                 f"movswl {0x5c8d60 + 640 * e + 0x4e},%eax\npushl %eax\npushl ${e}\nmovl $0x49e2a0,%eax\ncall *%eax\naddl $24,%esp\n")
    for _ in range(PASSES):
        body += "movl $0x49e650,%eax\ncall *%eax\ncall 80b\n"
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
# Hook stubs: 0xf7, tag, entity dword (from [esp + 4] or [esp + 8]).
stub = lambda tag, off: bytes.fromhex(f"b0f7 e6e9 b0{tag:02x} e6e9 8b4424{off:02x} e6e9 88e0 e6e9 c1e810 e6e9 88e0 e6e9 c3")
q.put(0x200480, stub(0x53, 4)); q.put(0x453f40, bytes.fromhex("e9") + struct.pack("<i", 0x200480 - (0x453f40 + 5)))
q.put(0x2004c0, stub(0x3c, 8)); q.put(0x43c030, bytes.fromhex("e9") + struct.pack("<i", 0x2004c0 - (0x43c030 + 5)))
data = q.run(body, timeout=int(os.environ.get("TIMEOUT", "1800")))
(out / f"original-path-pass{suffix}.bin").write_bytes(data)
print(f"Original 0x49e650{suffix}: {ROUNDS} rounds × {len(chosen)} requests, {ROUNDS * PASSES} passes, units {chosen}, {len(data)} bytes")
