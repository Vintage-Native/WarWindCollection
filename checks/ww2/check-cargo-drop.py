"""Compare mode 0x81 cargo placement on archive entry 30, including both steppers."""
import json
import os
import struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE = 0x5c8d60
CARGO = 285
OTHER = 281
BITMAPS = (0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520)
references = Path(__file__).resolve().parent / "movement"
initial_bitmaps = (references / "original-bitmaps-30.bin").read_bytes()

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(args):
    unit, selected, head, full = args
    record = BASE + 640 * unit
    x, y = struct.unpack("<hh", q.get(record + 0x4e, 4))
    cell = 0x72b190 + 6 * (128*y+x)
    fields = [(unit, 8, 3), (unit, 12, 0), (unit, 0x56, 2 + selected),
              (unit, 0xba, CARGO), (unit, 0xb6, 77), (unit, 0x13a, 0x81),
              (unit, 0xe2, 0xff00ff), (unit, 0x14e, 0x80), (unit, 0x17e, 0 if full else 3),
              (unit, 0x1ee, 0), (CARGO, 0x62, 333)]
    if head == OTHER:
        # A hidden category-6 occupant occurs first in the chain.
        fields += [(OTHER, 0, 3), (OTHER, 4, 6), (OTHER, 0x56, 0x20),
                   (OTHER, 0x4e, x + (y << 16)), (OTHER, 0x1ee, unit)]
    if unit == 2:
        fields += [(CARGO, 0, 3), (CARGO, 4, 6)]
    body = "movl $0x465cb0,%eax\ncall *%eax\n"
    for entity, offset, value in fields:
        body += f"movl ${value},{BASE+640*entity+offset}\n"
    body += f"movw ${head},{cell}\nmovl $32,0x4c5e7c\nmovl $123,0x4d0f58\n"
    routine = 0x432a70 if full else (0x4319d0 if unit == 2 else 0x49ca40)
    body += f"pushl ${unit}\npushl ${record}\nmovl ${routine},%eax\ncall *%eax\naddl $8,%esp\n"
    outputs = [(unit, off) for off in (8, 12, 0x4e, 0x56, 0xb6, 0xba, 0xe2, 0x13a, 0x14e, 0x17e, 0x1ee)]
    outputs += [(CARGO, off) for off in (0, 4, 0x4e, 0x56, 0x62, 0x1ee, 0x1f2, 0x1f6, 0x1fa)]
    outputs.append((OTHER, 0x1ee))
    body += "".join(dump(BASE+640*entity+off, 4) for entity, off in outputs)
    body += dump(cell, 2) + dump(0x4c5e7c, 4) + dump(0x4d0f58, 4)
    for address in BITMAPS:
        body += dump(address, 0x800)
    data = q.run(body, timeout=90)
    assert len(data) == 4*len(outputs) + 10 + 8*0x800
    values = struct.unpack_from(f"<{len(outputs)}i", data)
    cell_head, dirty, seed = struct.unpack_from("<HII", data, 4*len(outputs))
    assert cell_head == CARGO
    return dict(unit=unit, head=head, full=full, fields=fields, dirty=dirty, seed=seed,
                expected=[[entity, off, value] for (entity, off), value in zip(outputs, values)],
                cellHead=cell_head, bitmapChanges=[[i, b] for i, b in enumerate(data[-8*0x800:])
                                                   if b != initial_bitmaps[i]])

cases = [(u, selected, head, False) for u in (2, 279) for selected in (0, 1) for head in (0, u, OTHER)]
cases.append((2, 1, 2, True))
with ThreadPoolExecutor(max_workers=4) as pool:
    results = list(pool.map(sample, cases))
out = references / "original-cargo-drop.json"
out.write_text(json.dumps(results, separators=(",", ":")) + "\n")
print(f"Recorded {len(results)} original cargo drops")
