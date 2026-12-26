#!/usr/bin/env python3
"""Emit level 1 research candidates (0x4500b0) and their command rows (0x44e7cc)."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke = overlay["poke"]
player = 0x5440f8
actor = 0x5044a0 + 124
house = 0x5044a0 + 124 * 49
cases = []
for race in range(4):
    for building in (2, 3, 4, 5):
        for category in (2, 3, 5, 7, 9, 10):
            sub = 11 + race * 10 + category
            cases.append((race, building, sub, category, 0, 0, 0, 0, 2500, 5000, 0))
    for known, flags, mission, network in (
            (0, 7, 1, 0), (0x18, 7, 2, 0), (8, 7, 0, 1), (16, 0, 1, 0),
            (8, 0, 2, 1), (16, 7, 0, 0), (0xffffffff, 7, 2, 1)):
        cases.append((race, 4, 14 + 10*race, 3, known, flags, mission, network, 2500, 5000, 0))
    for reserve in (1, 2, 3):
        cases.append((race, 4, 14 + 10*race, 3, 0, 7, 1, 0, 2500, 5000, reserve))
    price = (1000, 1500, 2000, 1500)[race]
    for secondary, funds in ((2499, price), (2500, price-1), (2500, price)):
        cases.append((race, 4, 14 + 10*race, 3, 0, 0, 0, 0, secondary, funds, 0))
for sub in (32, 57):
    cases.append((2, 4, sub, 2, 0, 0, 0, 0, 2500, 5000, 0))

# House 49 is at (104,163). Give unit 1 that position for the command query.
body = poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + poke(actor+4, 104 | (163 << 16), 4)
body += poke(player+0xad, 1, 2) + poke(actor+61, 2, 2) + poke(actor+124+61, 0, 2)
body += poke(0x5440a0, 0, 2) + poke(0x5425c1, 0x801, 2) + poke(0x5425c8, 11, 1)
body += "call 1f\n" + "".join(".long " + ",".join(map(str, case)) + "\n" for case in cases)
body += f"""
1:  pop %esi
    mov ${len(cases)},%edi
2:  mov (%esi),%eax
    mov %al,{player+42}
    mov 4(%esi),%eax
    mov %al,{house}
    mov 8(%esi),%eax
    mov %al,{actor}
    mov 16(%esi),%eax
    mov %eax,{player+144}
    mov 20(%esi),%eax
    mov %al,{player+63}
    mov %al,{player+64}
    mov %al,{player+65}
    mov 24(%esi),%eax
    mov %eax,0x4b66e8
    mov 28(%esi),%eax
    mov %eax,0x4b66ec
    mov 32(%esi),%eax
    mov %eax,{player+52}
    mov 36(%esi),%eax
    mov %eax,{player+44}
    mov 40(%esi),%eax
    movl $0,0x4b3ae4
    movl $0,{0x4ea818+97}
    movl $0,{0x4ea7a0+120*23+97}
    test %eax,%eax
    jz 3f
    cmp $3,%eax
    jne 4f
    movl $1,0x4b3ae4
    jmp 3f
4:  movl $21,{0x4ea818+97}
    cmp $2,%eax
    jne 3f
    movl $21,{0x4ea7a0+120*23+97}
3:  mov 4(%esi),%eax
    mov 12(%esi),%edx
    mov ${player},%ebx
    mov $0x4500b0,%ecx
    call *%ecx
    mov %eax,0x388600
    mov $0x44e7cc,%eax
    call *%eax
    mov 0x4b60f6,%eax
    mov %eax,0x388604
    mov 0x4b60fc,%ax
    mov %ax,0x388608
    push %esi
    mov $0x388600,%esi
    mov $10,%ecx
    movw $0xe9,%dx
    rep outsb
    pop %esi
    add $44,%esi
    dec %edi
    jnz 2b
"""
raw = overlay["loaded"]["original"](0, scenario=overlay["scenario"], ground_click=False, after_click=body)
for case, (mask, row, count) in zip(cases, struct.iter_unpack("<IIH", raw[:10 * len(cases)]), strict=True):
    print("    {" + ", ".join(map(str, case)) + f", {mask:#x}, {row:#x}, {count}}},")
