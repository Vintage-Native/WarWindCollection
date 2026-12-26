#!/usr/bin/env python3
"""Trace known vehicle order stores and generate level64_orders.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, probe = overlay["loaded"], overlay["probe"]
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
patch = loaded["startup"]["poke_bytes"]
# Replay each store before logging the PC, timer, address and new order.
# Preserve the flags and registers live at the following instruction.
stores = [(0x493504, 6, "0x4e9820(%eax)"), (0x45a883, 7, "0x4e9820(,%eax,8)"),
          (0x43bf72, 7, "32(%eax)"), (0x48d219, 7, "32(%edx)")]
for i, (pc, size, address) in enumerate(stores):
    stub = 0x388500 + i * 128
    original = bytes(probe.memory[pc - probe.BASE:pc - probe.BASE + size])
    code = original + probe.assemble(f"""
        pushal
        lea {address},%esi
        pushl (%esi)
        push %esi
        pushl 0x542530
        push ${pc}
        mov %esp,%esi
        mov $16,%ecx
        mov $0xe9,%dx
        rep outsb
        lea 16(%esp),%esp
        popal
        push ${pc+size}
        ret
    """)
    body += patch(stub, code) + patch(pc, b"\xe9" + struct.pack("<i", stub - pc - 5))

# Zero separates any write records from the table and RNG after each timer.
crc, output = loaded["install_crc"]()
body += "mov $625,%eax; 7: push %eax; mov $80,%eax; 8: push %eax; " + loaded["timer_tick"]()
body += """
    mov $0xe9,%dx
    xor %eax,%eax
    .rept 4
    outb %al,%dx
    .endr
    mov $0x4e9820,%esi
    mov $100,%ebx
1:  mov $4,%ecx
    rep outsb
    add $36,%esi
    dec %ebx
    jnz 1b
    mov $0x49a7c2,%esi
    call *%esi
    mov %eax,%esi
    mov $4,%ecx
    mov $0xe9,%dx
    rep outsb
    pop %eax
    dec %eax
    jnz 8b
"""
body += f"mov $-1,%eax;mov ${loaded['PRESENTED_PIXELS']},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n"
body += output + "pop %eax;dec %eax;jnz 7b;\n"
raw = overlay["present"](body, archive, level=level, timeout=1800, memory_mb=768)
pos = 0
writes = []
orders = bytearray(400)
for end in range(80, 50001, 80):
    checksum = 0
    for timer in range(end - 79, end + 1):
        while struct.unpack_from("<I", raw, pos)[0]:
            writes.append(struct.unpack_from("<IIII", raw, pos))
            pos += 16
        pos += 4
        if timer == 21591:
            struct.pack_into("<I", orders, 6*4, 5)
        assert raw[pos:pos+400] == orders, timer
        checksum = zlib.crc32(raw[pos:pos+404], checksum)
        rng = struct.unpack_from("<I", raw, pos + 400)[0]
        pos += 404
    pixels = struct.unpack_from("<I", raw, pos)[0]
    pos += 4
    print(f"    {{{end}, 0x{checksum:08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
assert pos == len(raw)
assert writes == [(0x493504, 21591, 0x4e9820 + 40*6, 5)], writes
