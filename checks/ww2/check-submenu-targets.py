"""Capture A1 target resolution through original 0x40b420, with post intercepted."""
import json
import struct
from pathlib import Path
import qemu_probe as q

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
# Explicit empty sprite hit isolates the dispatcher from previous-frame drawing.
q.put(0x479820, bytes.fromhex("31c0c3"))

def store(address, value):
    return f"movl ${value & 0xffffffff},{address}\n"

cases = []
for message in list(range(0x23,0x42))+list(range(0x50,0x63))+list(range(0xb0,0xd8))+list(range(0xe6,0xf0)):
    for group in [False, True]:
        body = store(0x4c5e58, 4) + store(0x4c6178, 0x801 if group else 4)
        body += store(0x4b7a70, 1) + store(0x4c2754, 1) + store(0x4c619c, 0)
        body += store(0x743314, 0) + store(0x743318, 0)
        body += store(0x4c94b4, message) + store(0x4c94b8, 12)
        for entity, link in [(4, 5 if group else 0), (5, 0)]:
            base = 0x5c8d60 + 640 * entity
            body += store(base + 0x86, link) + store(base + 0x13a, 0)
            body += store(base + 0x48, 0) + store(base + 0x14e, 0)
            body += store(base + 0x56, 0x1000009) + store(base + 0x4a, 1)
        packed_screen = 288 | (240 << 16)
        body += f"push ${packed_screen}\npush ${message}\npush $12\npush $10\nmov $0x40b420,%eax\ncall *%eax\nadd $16,%esp\n"
        body += "mov $0xa2,%al\noutb %al,$0xe9\nmov $0x4c94b8,%esi\nmov $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
        data = q.run(body, setup=False, timeout=20)
        offset, posts = 0, []
        while data[offset] == 0xa1:
            posts.append(list(struct.unpack_from("<5i", data, offset + 1)))
            offset += 21
        assert data[offset] == 0xa2 and len(data) == offset + 5, data.hex()
        cases.append(dict(message=message, group=group, posts=posts,
                          cursor=struct.unpack_from("<i", data, offset + 1)[0]))
path = Path(__file__).parent / "movement/original-submenu-targets.json"
path.write_text(json.dumps(cases, indent=2) + "\n")
print(f"Captured {len(cases)} targeted-order cases")
