"""Capture original 0x488de0 dispatch and HUD writes for A1.

Only post and sound are intercepted. HUD reset and selection helpers execute
original instructions. The output records the original behavior. Port parity requires a separate comparison.
"""
import json
import struct
from pathlib import Path
import qemu_probe as q

# Emit one tag plus all five post arguments, preserving callee-saved registers.
q.put(0x43c030, q.assemble("""
push %esi
mov $0xa1,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret
"""))
q.put(0x4497e0, q.assemble("""
push %esi
mov $0xa3,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $16,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret
"""))

GLOBALS = [0x4c94b4, 0x4c94b8, 0x4c94bc, 0x4c6198,
           0x7433a8, 0x4c5e7c, 0x4c6168, 0x4c6170, 0x4c94d8]

def store(address, value):
    return f"movl ${value & 0xffffffff},{address}\n"

def dump(address, count):
    return f"movl ${address},%esi\nmovl ${count},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

cases = []
for bit in range(28):
    cases.append((f"bit_{bit}", bit, 0, 1, 0x200004, 5000, 1, 0))
cases += [
    ("invalid_negative", -1, 0, 1, 4, 5000, 1, 0),
    ("invalid_28", 28, 0, 1, 4, 5000, 1, 0),
    ("gather_type53", 4, 0x53, 1, 4, 5000, 1, 0),
    ("drop_vehicle", 6, 0, 2, 4, 5000, 1, 0),
    ("land_ground", 8, 0, 1, 4, 5000, 1, 0),
    ("unload_type18", 19, 0x18, 2, 4, 5000, 1, 0),
    ("recruit_4999", 12, 0, 1, 4, 4999, 1, 0),
    ("recruit_5001", 12, 0, 1, 4, 5001, 1, 0),
    ("talk_no_script", 25, 0, 1, 4, 5000, 0, 0),
    ("talk_session1", 25, 0, 1, 4, 5000, 1, 1),
    ("stop_owner9", 2, 0, 1, 4, 5000, 1, 0),
    ("stop_owner11", 2, 0, 1, 4, 5000, 1, 0),
    ("stop_owner9_muted", 2, 0, 1, 4, 5000, 1, 0),
]
cases += [("queued_" + c[0], *c[1:]) for c in cases[:28]]
results = []
for name, bit, kind, category, flags, influence, script, session in cases:
    body = ""
    for address in GLOBALS:
        body += store(address, 0x1234)
    body += store(0x4c5e58, 4) + store(0x4b7a70, 1)
    body += store(0x4bbd50, 0 if name.endswith("muted") else 1)
    body += store(0x4bbd58, 32)
    body += store(0x4c2754, 0 if name.startswith("queued_") else 1) + store(0x4b3038, session)
    body += store(0x8ee0de + 0x6e2 + 0x326, influence)
    for entity, link in [(4, 5), (5, 0)]:
        base = 0x5c8d60 + entity * 640
        body += store(base, kind) + store(base + 4, category)
        body += store(base + 0x4a, 9 if name.startswith("stop_owner9") else 11 if name == "stop_owner11" else 1) + store(base + 0x56, flags)
        body += store(base + 0x86, link)
        body += f"movb ${script},{base + 0x192}\n"
    body += f"push $4\npush ${bit}\nmov $0x488de0,%eax\ncall *%eax\nadd $8,%esp\n"
    body += "mov $0xa2,%al\noutb %al,$0xe9\n"
    for address in GLOBALS:
        body += dump(address, 4)
    data = q.run(body, setup=False, timeout=20)
    posts, sounds = [], []
    offset = 0
    while data[offset] in (0xa1, 0xa3):
        count = 5 if data[offset] == 0xa1 else 4
        values = list(struct.unpack_from("<" + "i" * count, data, offset + 1))
        (posts if count == 5 else sounds).append(values)
        offset += 1 + count * 4
    assert data[offset] == 0xa2 and len(data) == offset + 1 + 4 * len(GLOBALS), (name, data.hex())
    values = struct.unpack_from("<" + "i" * len(GLOBALS), data, offset + 1)
    results.append(dict(name=name, bit=bit, posts=posts, sounds=sounds,
                        globals={hex(a): v for a, v in zip(GLOBALS, values)}))
path = Path(__file__).parent / "movement/original-command-bar.json"
path.write_text(json.dumps(results, indent=2) + "\n")
print(f"Captured {len(results)} original command-bar cases in {path}")
