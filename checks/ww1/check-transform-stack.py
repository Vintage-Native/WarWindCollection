#!/usr/bin/env python3
"""Verify the profile 2 tier-254 stack read after transformation case 39."""
from pathlib import Path
import runpy
import struct

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
setup, archive, level, _ = o["camera_setup"](1, (300, 240), side=0)
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
key = loaded["click_message"]
tick = loaded["timer_tick"]()
t, u, h = 0x50451c, 0x4ea818, 0x5044a0 + 124*49
# Match the advanced subtype 17 fixture of check-transform.py.
body = setup + poke(t,17,1) + poke(0x544122,0,1) + poke(0x544188,0xffffffff,4)
body += "".join(poke(0x544134+i,1,1) for i in range(6))
body += "".join(poke(0x544141+12+i,20,1) for i in (1,4,6,8))
body += poke(0x4b66e8,3,4) + poke(u+35,31,1) + poke(0x544124,10000,4)
body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n"
body += poke(h,4,1) + poke(h+24,1,1) + poke(h+4,29 | (57 << 16),4)
body += poke(0x5441a1,49,2) + poke(h+61,0,2)
body += "mov $49,%eax;mov $29,%edx;mov $57,%ebx;mov $0x44b99c,%esi;call *%esi\n"

# Replay the two instructions before CMP. Save ESP, the dword being
# compared, and three return addresses. PUSH EDX adds four to offsets.
probe=o["probe"]
probe.put(0x389300,probe.assemble("""
    xor %eax,%eax
    mov %bx,%ax
    cmp $254,%eax
    jne 1f
    incl 0x38915c
    mov %esp,0x389150
    push %edx
    mov 4(%esp,%eax,4),%edx
    mov %edx,0x389154
    mov 0x118(%esp),%edx
    mov %edx,0x389158
    mov 0x144(%esp),%edx
    mov %edx,0x389160
    mov 0x19c(%esp),%edx
    mov %edx,0x389164
    mov 0x24(%esp),%edx
    mov %edx,0x389168
    mov 0x20(%esp),%edx
    mov %edx,0x38916c
    pop %edx
1:  pushl $0x45d54d
    ret
"""))
probe.put(0x45d548,b"\xe9"+struct.pack("<i",0x389300-0x45d54d))
body += key(0x100,ord("U"),1) + "mov $532,%eax;8:push %eax\n" + tick + "pop %eax;dec %eax;jnz 8b\n"
record = emit(0x389150,32) + emit(u+30,1) + emit(t,1)
for tag in (0,0x17654321):
    run = body + (poke(0x1ff220,tag,4) if tag else "")
    run += (tick+record)*2 + "mov $20,%eax;8:push %eax\n" + tick + record
    run += "pop %eax;dec %eax;jnz 8b\n" + tick + record
    data = o["present"](run,archive,level=level)
    assert len(data) == 23*34
    for i, values in enumerate(struct.iter_unpack("<8IBB",data),533):
        loop = 535 <= i <= 554
        assert values == (0x1fee24 if loop else 0x1fee28, 0 if loop else tag,
                          0x4772e0, i-532, 0x499d11, 0x4775d6, 0x50777c, u, 254, 67), (i,values)
    print(f"PASS subtype 67 timers 533–555, tier 254, tag {tag:#x}")
