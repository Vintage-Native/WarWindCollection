"""Record a full gather / deposit loop frame by frame from WARWIND2.EXE, archive entry 30.

Worker 310 (type 17, two cargo slots, owner 2) starts in mode 11 with an empty path, flag 2 set and no
remembered spot, so its first arrival searches for resources. Owner 2's depot list (+0x392) holds depot 64
only; its balance (+0x2f2) is 0 and capacity (+0x2fa) 100000. Then FRAMES mission frames run (as in
check-unit-step.py: 0x5c44bc + 1, 0x47d9f0, the world update 0x40cca0, the path pass 0x49e650, the srand
reseed) with rand 0x4a7970 returning 99 and the sprite hooks returning. Per frame the guest writes 0xee, the
worker's fields, its path, the request list, the status rows and owner 2's balance; at the end the scenery
of the cells within 16 of the start. Output movement/original-gather-loop.bin (+ its setup as JSON).
"""
import json
import os
from pathlib import Path
import struct
import sys

os.environ["QEMU_LEVEL"] = "30"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

FRAMES = int(sys.argv[1]) if len(sys.argv) > 1 else 1000
BASE, WORKER, DEPOT, OWNER = 0x5c8d60, 310, 64, 2
FIELDS = (0x4e, 8, 0xc, 0xea, 0x56, 0x5a, 0x14e, 0x13a, 0xb6, 0xba, 0xbe, 0xde, 0xe2, 0x178, 0x17c)
r = BASE + 640 * WORKER
x, y = struct.unpack("<hh", q.get(r + 0x4e, 4))
setup = dict(fields=[(WORKER, 0x13a, 11), (WORKER, 0x56, struct.unpack("<I", q.get(r + 0x56, 4))[0] | 2),
                     (WORKER, 0xc, 0), (WORKER, 0xde, 0x800080), (WORKER, 0x14e, 0x80), (WORKER, 0x17e, 0),
                     (WORKER, 0xb6, 0), (DEPOT, 0x76, 0)],
             player=[(OWNER, 0x392, DEPOT), (OWNER, 0x2f2, 0), (OWNER, 0x2fa, 100000), (OWNER, 0x32e, 0)],
             cells=[c for c in range(16384) if abs(c % 128 - x) <= 16 and abs(c // 128 - y) <= 16])

def out_dword(source):
    return (f"movl {source},%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\n"
            "outb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n")
def walk(head, fields, next_offset, n):
    return (f"movl {head},%edx\n8{n}: testl %edx,%edx\njz 9{n}f\nmovb $1,%al\noutb %al,$0xe9\n"
            + "".join(out_dword(f"{f}(%edx)") for f in fields)
            + f"movl {next_offset}(%edx),%edx\njmp 8{n}b\n9{n}: movb $0,%al\noutb %al,$0xe9\n")
state = "".join(out_dword(f"{r + o}") for o in FIELDS) + walk(f"{r + 0xd6}", [0], 4, 1) \
    + walk("0x562e64", [0, 4, 8, 0xc, 0x10, 0x14, 0x18], 0x1c, 2) \
    + out_dword("0x4b7df0") + "movl $1,%ebx\n83: cmpl 0x4b7df0,%ebx\njg 93f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n" \
    + "".join(out_dword(f"{o}(%edx)") for o in (0, 8, 0xc, 0x10)) + "incl %ebx\njmp 83b\n93:\n" \
    + out_dword(f"{0x8ee0de + 1762 * OWNER + 0x2f2}")
body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
for u, off, v in setup["fields"]: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
for o, off, v in setup["player"]: body += f"movl ${v},{0x8ee0de + 1762 * o + off}\n"
frame = ("incl 0x5c44bc\npushl $0x5c44d0\npushl $1500\npushl $5\nmovl $0x47d9f0,%eax\ncall *%eax\naddl $12,%esp\n"
         "movl $0x40cca0,%eax\ncall *%eax\nmovl $0x49e650,%eax\ncall *%eax\nmovl $0x43a150,%eax\ncall *%eax\naddl 0x4c5e80,%eax\n"
         "pushl %eax\nmovl $0x4a7960,%eax\ncall *%eax\naddl $4,%esp\nmovb $0xee,%al\noutb %al,$0xe9\n")
# The frame loop runs in the guest: ebp counts frames; the state dump uses its own labels.
body += f"movl ${FRAMES},%ebp\n77: pushl %ebp\n" + frame + state + "popl %ebp\ndecl %ebp\njnz 77b\n"
body += "".join(out_dword(f"{0x72b192 + 6 * c}") for c in setup["cells"])
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
# The unit update's direct CRT malloc at 0x43398b is served by qemu_probe; before that, its garbage result
# once overwrote cell (53, 97).
data = q.run(body, timeout=3000)
out = Path(__file__).resolve().parent / "movement"
(out / "original-gather-loop.bin").write_bytes(data)
(out / "gather-loop-setup.json").write_text(json.dumps(dict(setup, frames=FRAMES, worker=WORKER,
                                                             fieldOffsets=list(FIELDS))) + "\n")
# Summary: modes and balance over time.
at, modes, last = 0, [], None
for f in range(FRAMES):
    assert data[at] == 0xee, (f, at); at += 1
    vals = struct.unpack_from(f"<{len(FIELDS)}i", data, at); at += 4 * len(FIELDS)
    while data[at] == 1: at += 5
    at += 1
    while data[at] == 1: at += 29
    at += 1
    n = struct.unpack_from("<i", data, at)[0]; at += 4 + 16 * n
    balance = struct.unpack_from("<i", data, at)[0]; at += 4
    key = (vals[7], balance)
    if key != last: modes.append((f + 1, hex(vals[7]), balance, (vals[0] & 0xffff, vals[0] >> 16))); last = key
print(f"Original gather loop: {FRAMES} frames, {len(data)} bytes; (frame, mode, balance, cell) changes:", modes[:30])
