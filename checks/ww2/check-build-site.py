"""Record the building site test 0x492fe0(4, type, x, y) from WARWIND2.EXE, archive entry 12, for types 0xa and
0x24 over the anchors (0…23, 0…23), with unit 4 (type 33) as the builder. Output movement/original-build-site.bin
(one byte per call, types in that order, rows of 24).
"""
from pathlib import Path
import os
os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q
body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
cells = [(x, y) for y in range(0, 24) for x in range(0, 24)]
for kind in (0xa, 0x24):
    for x, y in cells:
        body += f"pushl ${y}\npushl ${x}\npushl ${kind}\npushl $4\nmovl $0x492fe0,%eax\ncall *%eax\naddl $16,%esp\noutb %al,$0xe9\n"
data = q.run(body, timeout=600)
(Path(__file__).resolve().parent / "movement" / "original-build-site.bin").write_bytes(data)
for k, kind in enumerate((0xa, 0x24)):
    print(hex(kind))
    for y in range(24):
        print(''.join('#' if data[k * 576 + y * 24 + x] else '.' for x in range(24)), y)
