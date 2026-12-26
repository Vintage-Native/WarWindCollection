#!/usr/bin/env python3
"""Level 4 scheduled special release and H. Emit special_inn_refs.inc."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](4,(300,240),side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
setup += ("push $1;mov $1,%eax;mov $174,%edx;mov $179,%ebx;xor %ecx,%ecx;"
          "mov $0x44ba34,%esi;call *%esi\n")
# Standalone level 4 lacks the carried leader. Schedule event 15 on unit 548.
setup += poke(0x544192,548,2) + loaded["call"](0x455f38,1) + poke(0x503f28+7*25+2,1000,2)
t, u = 0x5044a0+124*438, 0x4ea7a0+120*67
ranges = [(t,40),(t+55,24),(u,4),(u+12,108),(0x4b2640,2),(0x4b274c,2),
          (0x4b60ec,36),(0x544124,4),(0x544136,1),(0x54418e,8),(0x57f1f0,4),
          (0x4b264c,1),(0x4b265a,4),(0x4b33ac,16),(0x4b6156,2),(0x4b6168,12),
          (0x4da378,368),(0x57a990,0x4800)]
ranges += [(0x4f1f28+2*(192*y+174),12) for y in range(179,185)]
ranges += [(0x4b6594,140),(0x544141+59,1),(0x5441e5,2)]
sample = "".join(emit(a,n) for a,n in ranges) + emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = sample + (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                  f"mov ${crc},%ebx; call *%ebx;\n") + output
point = 136 | 256<<16

def replay(trace):
    body = setup
    previous = 0
    for timer in (1,380,381,382,383,384,385,387):
        if timer == 384:
            body += loaded["call"](0x49a7f0,475)
            if trace:
                # Preserve the five displaced bytes and emit AL before the eligibility test.
                stub = o["probe"].assemble("push %ebx;push %ecx;push %edx;outb %al,$0xe9;"
                                           "mov %eax,%edx;push $0x4562ed;ret")
                body += loaded["startup"]["poke_bytes"](0x388900,stub)
                body += poke(0x4562e8,0xe9,1) + poke(0x4562e9,(0x388900-0x4562ed)&0xffffffff,4)
        body += f"mov ${timer-previous},%eax;8:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 8b\n" + frame
        previous = timer
    body += o["menu"]["pointer"](0x200,(136,256)) + key(0x204,2,point) + tick + frame
    body += key(0x205,0,point) + sample + tick + frame
    body += key(0x100,ord("H"),1) + sample + (tick + frame)*3
    return o["present"](body,archive,level=level)

size = sum(n for _,n in ranges) + 0x3000
plain, traced = replay(False), replay(True)
offset = 5*(size+8)
length = len(traced)-len(plain)
assert 0 < length <= 14 and plain == traced[:offset]+traced[offset+length:]
order = list(traced[offset:offset+length])
assert order[-1] == 59
print("    {{" + ", ".join(map(str,order)) + "}, {{")
data = memoryview(plain)
for step in range(15):
    state, data = data[:size],data[size:]
    if step == 4:
        assert not state[1]
    if step == 5:
        assert struct.unpack_from("<BBHHH",state) == (59,2,67,175,180) and state[16] == 0
    if step == 9:
        assert struct.unpack_from("<HH",state,176) == (438,438) and state[16] == 5
        assert struct.unpack_from("<I",state,190)[0] == 0x60000
    if step == 11:
        assert state[16] == 129 and struct.unpack_from("<I",state,216)[0] == 7000
        assert state[-0x3000-143+107:-0x3000-143+110] == bytes([1,0,3])
    rng, = struct.unpack_from("<I",data)
    data = data[4:]
    pixels = 0
    if step not in (9,11):
        pixels, = struct.unpack_from("<I",data)
        data = data[4:]
    print(f"        {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{zlib.crc32(state[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
assert not data
print("    }}},")
