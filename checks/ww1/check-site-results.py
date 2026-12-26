#!/usr/bin/env python3
"""Check WW.EXE order 17 site results for all six house types at level 64 timer 798."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit = overlay["loaded"], overlay["emit"]
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi; mov $798,%eax; 7:push %eax;\n"
body += loaded["timer_tick"]() + "pop %eax; dec %eax; jnz 7b;\n"
for kind in range(6):
    body += emit(0x4b7ad4 + 16*kind, 2) + emit(0x4b5e53 + 24*kind, 2)
    # 0x4975d2 passes EAX worker, EDX type, EBX x, ECX y. Plain RET, AL result.
    body += f"""
        mov $2,%edi
    7:  mov $2,%esi
    8:  pushal
        mov $31,%eax
        mov ${kind},%edx
        mov %esi,%ebx
        mov %edi,%ecx
        mov $0x4796e8,%ebp
        call *%ebp
        mov $0xe9,%dx
        outb %al,%dx
        popal
        inc %esi
        cmp $187,%esi
        jb 8b
        inc %edi
        cmp $187,%edi
        jb 7b
    """
raw = overlay["present"](body, archive, level=level)
row = struct.Struct("<HBB34225s")
assert len(raw) == 6 * row.size
dimensions = [(4,4), (5,4), (3,3), (3,4), (3,4), (3,4)]
expected = [0x29d7f5a6, 0x82e5e750, 0x0713c2cb, 0x41498c25, 0x41498c25, 0x41498c25]
for task, (kind, height, width, flags) in enumerate(row.iter_unpack(raw)):
    assert kind == task and (width, height) == dimensions[task]
    assert set(flags) == {0, 1, 8, 128}
    assert zlib.crc32(flags) == expected[task]
    print(f"PASS level 64 type {kind} ({width} x {height}), {len(flags)} site results")
