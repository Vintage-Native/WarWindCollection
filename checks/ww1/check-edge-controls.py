#!/usr/bin/env python3
"""Direct controls for 0x48de10, 0x48df78 and 0x48f3c4 on Level 72."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,emit,poke,probe = (o[k] for k in ("loaded","emit","poke","probe"))
call = loaded["call"]
write = loaded["startup"]["poke_bytes"]
opening,archive,level,_ = o["camera_setup"](72,(320,240),2)
opening += call(0x412ea8,0x80010002,0,0,0) + poke(0x4b33c0,1,1)
q,a = 0x5440f8 + 257,0x587b0a + 2*0x7628
result = 0x388e00
seed = poke(a,0x55020001,4) + poke(a+4,0xaa010001,4)

# Every combination of both counts, research, house list and price threshold.
body = opening + f"movw {q+169},%ax;movw %ax,{result+16}\n"
for entrance in (0,1):
    for side in range(4):
        routine = 0x48df78 if entrance else 0x48de10
        cost = (0x4b62ba if entrance else 0x4b62a6) + 2*side
        count = q+87+side*10
        body += poke(q+42,side,1) + "xor %edi,%edi\n7:\n" + seed
        body += f"""
            test $1,%edi
            setne {count}
            test $2,%edi
            setne {count-1}
            movb $0,{q+144}
            test $4,%edi
            je 1f
            movb $8,{q+144}
        1:  xor %eax,%eax
            test $8,%edi
            je 2f
            movw {result+16},%ax
        2:  movw %ax,{q+169}
            movswl {cost},%eax
            test $16,%edi
            jne 3f
            dec %eax
        3:  mov %eax,{q+44}
            mov $2,%eax
            mov ${routine},%esi
            call *%esi
            mov %eax,{result}
        """ + emit(result,4) + emit(a,8) + "inc %edi;cmp $32,%edi;jb 7b\n"
# Force unlocked, unavailable and busy tasks. Each selector call sees
# a different low word in memory and in the two caller-provided slots.
for variant in range(6):
    side = 3 if variant >= 3 else 0
    body += poke(q+42,side,1) + poke(q+44,0,4)
    body += poke(q+144,0xffffffff if variant == 1 else 0,4)
    body += poke(q+123,int(side == 3),1) + poke(q+124,int(side == 3),1)
    for task in range(32,37):
        active = variant == 2 or (variant == 4 and task in (34,35)) or (variant == 5 and task >= 34)
        body += poke(a+74+task*11,int(active),2)
    body += "xor %edi,%edi\n7:\n" + seed + poke(result+4,0x11000001,4)
    body += f"""
        mov %edi,%eax
        or $0x5aa55000,%eax
        mov %eax,{result+8}
        mov ${result+4},%edx
        mov ${result+8},%ebx
        mov $2,%eax
        mov $0x48f3c4,%esi
        call *%esi
        mov %eax,{result}
    """ + emit(result,12) + emit(a,8) + "inc %edi;cmp $64,%edi;jb 7b\n"
data = o["present"](body,archive,level=level)
assert len(data) == 8*32*12 + 6*64*20
print("constexpr unsigned edge_controls[][2]{")
for row in range(8):
    block = data[row*384:(row+1)*384]
    yes = sum(ok for ok,lo,hi in struct.iter_unpack("<III",block))
    print(f"    {{{hex(zlib.crc32(block))},{yes}}},")
print("};")

data = data[8*32*12:]
assert len(data) == 6*64*20
print("constexpr unsigned selector_controls[]{")
for row in range(6):
    block = data[row*1280:(row+1)*1280]
    print(f"    {hex(zlib.crc32(block))},")
print("};")

# 0x48f7c4. Test all 20 masks separately and together. Keep a low
# bit in each caller word to detect an overwritten unrelated request.
body = opening + f"movw {q+169},%ax;movw %ax,{result+16}\n"
for side in range(4):
    count = q + 93 + 10*side
    body += poke(q+42,side,1) + "xor %edi,%edi\n7:\n"
    body += f"""
        test $1,%edi
        setne {count}
        test $2,%edi
        setne {count+1}
        xor %eax,%eax
        test $1,%edi
        je 4f
        movw {result+16},%ax
    4:  movw %ax,{q+169}
        movl $0,{q+144}
        test $4,%edi
        je 1f
        movl $0x555,{q+144}
    1:  test $8,%edi
        je 2f
        orl $0xaaa,{q+144}
    2:  test $16,%edi
        setne {a+0xfa}
        movb $0,{a+0xfb}
        test $32,%edi
        setne {a+0x105}
        movb $0,{a+0x106}
        test $64,%edi
        setne {a+0x1d6}
        movb $0,{a+0x1d7}
        mov %edi,%eax
        shr $7,%eax
        mov %al,%cl
        mov $64,%eax
        shl %cl,%eax
        cmp $20,%cl
        jne 3f
        mov $0x03ffffc0,%eax
    3:  or $0x80000001,%eax
        mov %eax,{result+8}
        movl $0x11000001,{result+4}
        mov ${result+4},%edx
        mov ${result+8},%ebx
        mov $2,%eax
        mov $0x48f7c4,%esi
        call *%esi
        mov %eax,{result}
    """ + emit(result,12) + "inc %edi;cmp $2688,%edi;jb 7b\n"
data = o["present"](body,archive,level=level)
assert len(data) == 4*21*128*12
print("constexpr unsigned technology_controls[][21]{")
for side in range(4):
    values = []
    for bit in range(21):
        pos = (side*21+bit)*1536
        values.append(hex(zlib.crc32(data[pos:pos+1536])))
    print("    {" + ",".join(values) + "},")
print("};")
