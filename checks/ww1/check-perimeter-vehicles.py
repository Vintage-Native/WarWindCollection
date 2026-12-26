#!/usr/bin/env python3
"""Level 75 trigger 5, action 2 with a perimeter hit on row 101."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, front = o["camera_setup"](75, (156, 132), 1)
emit, loaded = o["emit"], o["loaded"]
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
# 0x48a684: trace BX 101 before the five displaced prologue bytes.
stub = o["probe"].assemble("""
    pushf
    pushal
    cmp $101,%bx
    jne 1f
    mov %esp,%esi
    mov $44,%ecx
    mov $0xe9,%dx
    rep outsb
1:  popal
    popf
    push %esi
    push %edi
    push %ebp
    mov %esp,%ebp
    push $0x48a689
    ret
""")
patch = loaded["startup"]["poke_bytes"]
setup += patch(0x388900, stub) + patch(0x48a684, b"\xe9" + struct.pack("<i", 0x388900-0x48a689))
leader = 0x5044a0 + 169 * 124
ranges = [(0x542530, 4), (0x4b2640, 2), (0x4b264c, 1), (0x4b26d0, 2),
          (0x4e9828, 120), (leader, 41)]
for actor in (162, 163, 164, 612, 613, 616, 803):
    t = 0x5044a0 + 124 * actor
    ranges.extend([(t, 45), (t+67, 8)])
for slot in (153, 154, 157, 182):
    u = 0x4ea7a0 + slot * 120
    ranges.extend([(u, 4), (u+12, 108)])
sample = "".join(emit(a, n) for a, n in ranges)
sample += """cmpl $0,0x5e0af4; setne %al; mov $0xe9,%dx; out %al,%dx
    mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb
"""
crc, output = loaded["install_crc"]()
for address, size in [(0x4f1f28, 0x12000), (0x57a990, 0x4800)]:
    sample += f"mov $-1,%eax;mov ${address},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
sample += f"mov $-1,%eax;mov {front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
stride = sum(n for _, n in ranges) + 17
for x in (11, 12, 15):
    # Unlink and link AX 169 using DL column, BL row. Leave the trigger
    # record, command, member list and vehicle slots entirely untouched.
    move = f"""
        mov $169,%eax;mov $179,%edx;mov $171,%ebx;mov $0x4253ec,%esi;call *%esi
        movw ${x},{leader+4};movw $101,{leader+6}
        mov $169,%eax;mov ${x},%edx;mov $101,%ebx;mov $0x425210,%esi;call *%esi
    """
    data = o["present"](setup + move + (loaded["timer_tick"]() + sample)*4, archive, level=level)
    calls = [(r[9], r[7], r[5] & 65535, r[4] & 65535, r[6] & 65535, r[10])
             for r in struct.iter_unpack("<11I", data[:-4*stride])]
    assert calls == [(0x428661, 1, actor, 101, 0, x*192+169)
                     for actor in (() if x == 12 else (612, 613, 616))], calls
    print(f"    {{{x}, {{")
    for off in range(len(data)-4*stride, len(data), stride):
        row = data[off:off+stride]
        assert row[-17] == (x == 12)
        print(f"        {{0x{zlib.crc32(row[:-4]):08x}, 0x{int.from_bytes(row[-4:], 'little'):08x}}},")
    print("    }},")
