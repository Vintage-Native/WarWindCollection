"""Record focused task 1.8b comparisons from the installed executable under QEMU."""
import json
import os
import struct
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
import qemu_probe as q

unit = 4
record = 0x5c8d60 + 640 * unit
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, b"\xc3")
q.put(0x47dc00, b"\xc3")
cases = []


def sample(routine, fields, outputs, links=(), scenery=None):
    # Each guest starts from the same archive mission. Patch only the scenario inputs.
    body = ""
    tile = 0x72b192 + 6 * (9 * 128 + 11)
    if scenery is not None:
        body += f"movl ${scenery},{tile}\n"
    for offset, value in fields.items():
        body += f"movl ${value},{record + offset}\n"
    if routine == 0x432a70:
        body += f"movl ${int(bool(links))},0x4cf0c4\n"
        for i, (x, y) in enumerate(links, 1):
            other = 0x5c8d60 + 640 * i
            body += f"movw ${x},{other + 0x4e}\nmovw ${y},{other + 0x50}\n"
            body += f"movl ${i + 1 if i < len(links) else 0},{other + 0x66}\n"
        body += f"pushl ${unit}\nmovl $0x49d2f0,%eax\ncall *%eax\naddl $4,%esp\n"
        body += "outb %al,$0xe9\n"
    body += f"pushl ${unit}\npushl ${record}\nmovl ${routine},%eax\ncall *%eax\naddl $8,%esp\n"
    addresses = [record + off for off in outputs]
    if scenery is not None:
        addresses.append(tile)
    for address in addresses:
        body += f"movl ${address},%esi\nmovl $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    data = q.run(body)
    case = dict(routine=routine, fields=[[k, v] for k, v in fields.items()], links=links)
    if routine == 0x432a70:
        case["distance"], data = data[0], data[1:]
    if scenery is not None:
        case["scenery"] = [scenery, struct.unpack_from("<i", data, len(data)-4)[0]]
        data = data[:-4]
    case["expected"] = list(zip(outputs, struct.unpack("<" + "i" * len(outputs), data)))
    cases.append(case)


for delta in [None, (0, 0), (2, -2), (3, 0), (0, -5), (-6, 0), (11, 11)]:
    links = [] if delta is None else [(-32768, 32767), (11 + delta[0], 9 + delta[1])]
    for base, effect in [(7, 0), (-9, 17)]:
        sample(0x432a70, {0: 27, 0x136: base, 0x10: effect, 0x56: 0x2000},
               [8, 12, 0x10, 0x56, 0x17c], links)
for mode, stance, flags, moving, timer in [
    (0, 5, 0, 0, t) for t in (199, 200, 201, 2147483647)
] + [(0, 4, 0, 0, 200), (0, 5, 512, 0, 200), (0, 5, 0, 2, 200),
     (8, 5, 512, 0, 199), (8, 4, 512, 0, 199)]:
    sample(0x429780, {0x13a: mode, 0x126: stance, 0x14e: flags, 0x56: moving, 0x1e4: timer},
           [8, 0x56, 0xea, 0x13a, 0x14e, 0x1e4])

for routine, category, unit_type in [(0x4319d0, 1, 33), (0x49ca40, 2, 46)]:
    for mode in (6, 7, 8, 0x1f, 0x20, 0x21, 0x42, 100, 0x82):
        for counter in (1, 3, 5):
            sample(routine, {0: unit_type, 4: category, 8: counter, 12: 1, 0x56: 2,
                             0x13a: mode, 0x14e: 0, 0x17c: 2}, [8, 12, 0x4e, 0x56, 0xea])

for routine in (0x429780, 0x432a70):
    for mode, counter, unit_type, tile in [(6, 3, 33, 370), (6, 3, 33, 171), (6, 198, 33, 370),
                                            (6, 199, 33, 370), (6, 1, 82, 370), (7, 0, 33, 175),
                                            (7, 3, 33, 176)]:
        sample(routine, {0: unit_type, 8: counter, 0x13a: mode, 0x1e2: 666},
               [8, 0x56, 0x13a, 0xea, 0x17c], scenery=tile)

# Run the real 0x432a70 caller, path setup and damage with the object on the unit's cell.
contact = []
for frame, owner, armor in [(4, 0, 0), (4, 1, 0), (4, 2, 3), (4, 2, 5), (4, 2, 8),
                            (4, 5, 0), (5, 5, 0)]:
    obj = record - 640
    cell = 11 + 128 * 9
    body = (f"movl ${armor},{record+0xf2}\nmovl ${owner},{record+0x4a}\nmovl ${frame},0x5c44bc\n"
            f"movl $30,{obj}\nmovl $6,{obj+4}\nmovl $1,{obj+0x4a}\nmovl $0,{obj+0x56}\n"
            f"movl $4,{obj+0x1ee}\nmovl $0x9000b,{obj+0x4e}\nmovw $3,{0x72b190+6*cell}\n"
            f"movl $0x465cb0,%eax\ncall *%eax\npushl $4\npushl ${record}\n"
            "movl $0x432a70,%eax\ncall *%eax\naddl $8,%esp\n")
    fields = [8, 12, 0x10, 0x14, 0x56, 0xca, 0x13a, 0x14e, 0xea, 0x17c]
    for address in [record + f for f in fields]:
        body += f"movl ${address},%esi\nmovl $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    body += (f"movl {record+0xd6},%edx\n2: testl %edx,%edx\njz 3f\nmovl %edx,%esi\n"
             "movl $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nmovl 4(%edx),%edx\njmp 2b\n3:\n")
    data = q.run(body)
    values = struct.unpack_from("<" + "i" * len(fields), data)
    contact.append(dict(owner=owner, frame=frame, armor=armor, expected=list(zip(fields, values)),
                        path=list(struct.iter_unpack("<hh", data[4 * len(fields):]))))

# Pair the original owner predicate with the same owner/flag matrix in check-core.
from itertools import product
body = ""
for a, b, fa, fb in product(range(9), range(9), [0, 2], [0, 2]):
    body += (f"movl ${fa},{0x8ee40c + 1762*a}\nmovl ${fb},{0x8ee40c + 1762*b}\n"
             f"movl ${a},0x20704a\nmovl ${b},0x20734a\npushl $0x207300\npushl $0x207000\n"
             "movl $0x4328d0,%eax\ncall *%eax\naddl $8,%esp\noutb %al,$0xe9\n")
predicate = q.run(body, setup=False)
assert len(predicate) == 324

# Inspect the initialized list on campaign missions. Calling 0x47dd30 alone leaves its head unset.
import importlib
chains = {}
for level in (12, 21, 32, 33, 35):
    os.environ["QEMU_LEVEL"] = str(level)
    importlib.reload(q)
    body = ("movl $0x480420,%eax\ncall *%eax\nmovl 0x4cf0c4,%ecx\n"
            "1: testl %ecx,%ecx\njz 2f\nmovl %ecx,%eax\noutb %al,$0xe9\n"
            "movb %ah,%al\noutb %al,$0xe9\nimull $640,%ecx,%ecx\n"
            "movl 0x5c8dc6(%ecx),%ecx\njmp 1b\n2:\n")
    data = q.run(body, setup=False)
    chains[level] = [n for (n,) in struct.iter_unpack("<H", data)]

out = Path(__file__).resolve().parent / "movement/original-unit-effects.json"
out.write_text(json.dumps(dict(cases=cases, predicate=list(predicate), chains=chains, contact=contact), separators=(",", ":")) + "\n")
print(f"Recorded {len(cases)} unit update and idle cases")
