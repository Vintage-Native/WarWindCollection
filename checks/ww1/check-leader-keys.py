#!/usr/bin/env python3
"""Generate leader_key_refs.inc from Level 1 O and Y, including event 30 expiry."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300, 240), side=0)
poke, emit, loaded = (o[x] for x in ("poke", "emit", "loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
# Track the open/closed state at the opening fixture's existing music stub.
setup += poke(0x4b263c, 1, 4) + poke(0x4b76b4, 5, 1)
setup += loaded["startup"]["poke_bytes"](0x47c854, o["probe"].assemble("""
    push %eax
    cmp $-1,%eax
    setne %al
    movzbl %al,%eax
    mov %eax,0x4b263c
    pop %eax
    ret
"""))
ranges = [(0x4b60ec,36), (0x4b6156,2), (0x4b6168,12), (0x4b2640,2),
          (0x4b274c,2), (0x4b264c,1), (0x4b271c,12), (0x544016,90),
          (0x544124,12), (0x544194,1), (0x4b263c,4), (0x50451c,124),
          (0x4ea818,4), (0x4ea818+12,108), (0x4b3ae4,4), (0x5425b8,16*16)]
ranges += [(0x4ea7a0+120*i+16,2) for i in (23,24,25,26,28,80)]
size = sum(n for _,n in ranges) + 4
sample = "".join(emit(a,n) for a,n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
pixels = emit(loaded["PRESENTED_PIXELS"], 307200)
for funds, balance, sub, keys, delay in [
        (999,3999,12,"OO",480), (1000,3999,12,"OY",480), (1000,4000,12,"OY",480),
        (1000,4999,12,"OY",480), (1000,5000,12,"OY",480), (2000,3000,12,"OO",480),
        (0,5000,12,"YY",480), (0,2345,63,"YY",8), (0,5000,12,"YY",8)]:
    body = setup + poke(0x544124,funds,4) + poke(0x54412c,balance,4) + poke(0x50451c,sub,1)
    if delay != 480:
        body += poke(0x4b26ba,delay,2)
    for i, hp in ((23,1),(24,2),(25,3)):
        body += poke(0x4ea7a0+120*i+16,hp,2)
    stages = [1,2,3,4,5,6,8,9,10,11,12]
    if keys == "YY" and delay == 480:
        stages += [480,481,482,483,484]
    last = 0
    for stage in stages:
        if stage <= 2:
            body += tick + sample + pixels + key(0x100,ord(keys[stage-1]),1) + sample
        else:
            body += f"mov ${stage-last},%eax;8:push %eax\n" + tick + "pop %eax;dec %eax;jnz 8b\n" + sample + pixels
        last = stage
    data = memoryview(o["present"](body, archive, level=level))
    print(f"    {{{funds}, {balance}, {sub}, '{keys[0]}', '{keys[1]}', {delay}, {{{{")
    for stage in stages:
        for after in range(2 if stage <= 2 else 1):
            state, data = data[:size], data[size:]
            frame = 0
            if not after:
                frame, data = zlib.crc32(data[:307200]), data[307200:]
            print(f"        {{{stage}, 0x{zlib.crc32(state):08x}, 0x{frame:08x}}},")
    assert not data
    print("    }}},", flush=True)
