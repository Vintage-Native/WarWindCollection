#!/usr/bin/env python3
"""Move level 7 thing 209 near player units before its first scan."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit = overlay["loaded"], overlay["emit"]
body, archive, level, _ = overlay["camera_setup"](7, (156, 132), 0)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
tick = loaded["timer_tick"]()
body += "mov $192,%eax\nbefore_scan: push %eax\n" + tick + "pop %eax; dec %eax; jnz before_scan\n"
t = 0x5044a0 + 124 * 209
body += f"""
    push ${179 + 175 * 65536}
    mov %esp,%ebx
    mov ${t + 4},%edx
    mov $209,%eax
    mov $0x42e140,%esi
    call *%esi
    add $4,%esp
"""
observe = emit(t + 4, 6) + emit(0x4b6d84, 1) + emit(0x5e0ad0, 4)
for slot in (106, 202, 20):
    observe += emit(0x4ea7a0 + 120 * slot + 16, 2)
observe += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
observe += emit(loaded["PRESENTED_PIXELS"], 307200)
body += observe + (tick + observe) * 4
raw = overlay["present"](body, archive, level=level)
assert len(raw) == 5 * 307221
for fields in struct.iter_unpack("<IHBI3HI307200s", raw):
    print("    {" + ", ".join(hex(v) for v in (*fields[:-1], zlib.crc32(fields[-1]))) + "},")
