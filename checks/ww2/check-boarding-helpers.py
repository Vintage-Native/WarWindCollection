"""Probe the boarding route goal and the target marker lifetime in WARWIND2.EXE."""
import itertools
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

def dump(address, count):
    return f"movl ${address},%esi\nmovl ${count},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

# Stop precisely where the ground-marker handler begins.
q.put(0x46d3ee, b"\xc3")
body = ""
timers = [-1, 0, 1, 2, 19, 20, 21]
for timer in timers:
    body += (f"movl $280,0x4c5e90\nmovl ${timer},0x4c5e94\n"
             "movl $0x46d3cc,%eax\ncall *%eax\n" + dump(0x4c5e90,8))
# Use one known all-ground tile; toggle blocked scenery in every combination.
anchor = (12, 8)
cells = [(12,8),(12,9),(13,9),(13,8)]
patterns = list(itertools.product((0x172, 36),repeat=4))
for pattern in patterns:
    for (x,y), tile in zip(cells,pattern):
        body += f"movw ${tile},{0x72b192+6*(128*y+x)}\n"
    body += ("movl $12,0x207010\nmovl $8,0x207014\npushl $0x207014\npushl $0x207010\n"
             "movl $0x49c000,%eax\ncall *%eax\naddl $8,%esp\n" + dump(0x207010,8))

pairs = list(struct.iter_unpack("<ii", q.run(body,setup=False)))
assert len(pairs) == len(timers) + len(patterns)
goals = pairs[len(timers):]
assert set(goals) == set(cells), set(goals)
out = Path(__file__).resolve().parent / "movement/original-boarding-helpers.json"
out.write_text(json.dumps(dict(timers=[[t,*p] for t,p in zip(timers,pairs)], anchor=anchor,
                               cells=cells, goals=[[*pattern,*p] for pattern,p in zip(patterns,goals)]))+"\n")
print(f"Recorded {len(timers)} marker timers and {len(patterns)} boarding goals")
