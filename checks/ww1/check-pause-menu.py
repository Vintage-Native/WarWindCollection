#!/usr/bin/env python3
"""Generate pause_menu_refs.inc from the Level 1 timer following root Q."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, front = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key = loaded["click_message"]
t = 0x50451c
# Match the campaign briefing destination left by 0x46f07e before mission entry.
setup += poke(0x4b7704,4,4)
setup += poke(0x4b25a4,0x41fd58,4) + poke(0x4b2640,1,2) + poke(0x4b274c,1,2)
crc, output = loaded["install_crc"]()
# A pointer move can redraw the visible cursor between flips.
frame = (f"mov $-1,%eax; mov {front},%esi; mov $307200,%ecx;"
         f"mov ${crc},%ebx; call *%ebx;\n") + output
# Capture the first flip independently of the second one.
stub = o["probe"].assemble("push %eax;mov $0x414588,%eax;call *%eax;pop %eax;"
                           "pushal;" + frame + "popal;ret")
hook = loaded["startup"]["poke_bytes"](0x388900,stub)
hook += poke(0x4712d6,(0x388900-0x4712da)&0xffffffff,4)
ranges = [(0x4b25a4,4),(0x4b2638,4),(0x4b6e84,8),(0x4b76f4,12),(0x4b7708,4),
          (0x4b7724,16),(0x5e1d78,8),(0x5e1d97,1),(0x4b265e,1),(0x4b264c,1),
          (0x542530,4),(0x4b33ac,4),(0x4c2c1c,4),(0x4b2744,4),(0x50451c,124)]
snapshot = "".join(emit(a,n) for a,n in ranges)
snapshot += """mov 0x4b7700,%esi
    mov $0xe9,%dx
1:  mov $14,%ecx
    rep outsb
    mov (%esi),%esi
    test %esi,%esi
    jnz 1b
"""
tail = "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;movw $0xe9,%dx;rep outsb\n"
snapshot += tail + frame
resume_ranges = ranges + [(0x4b7704,4),(0x4b7744,4)]
tick = loaded["timer_tick"]()
menu_tick = "addl $80,0x4c29ec\n" + loaded["call"](0x4713e8,0x1401)
# The mission logger stubs palette loading. Restore the executable routine,
# with only DirectDraw SetEntries stubbed. Preserve the bytes before replay.
menu, probe = o["menu"], o["probe"]
palette = menu["install_palette"]() + loaded["startup"]["poke_bytes"](0x41191c,probe.get(0x41191c,5))
palette += loaded["call"](0x41191c,0x80010000)
# Log EAX at the action 20 call without replacing the palette routine.
record = 0x388980
stub = probe.assemble(f"mov %eax,{record};push $0x41191c;ret")
palette_hook = loaded["startup"]["poke_bytes"](0x388940,stub)
palette_hook += poke(0x46f0b9,(0x388940-0x46f0bd)&0xffffffff,4)
resume_ranges += [(0x4b33c4,4),(0x4b770c,24)]
sample = "".join(emit(a,n) for a,n in resume_ranges) + tail + frame + emit(menu["PALETTE"],1024)
if __name__ == "__main__":
    for delay, x, y, cancel in [(1,0,0,0),(3,0,0,0),(1,300,270,0),(3,464,280,0),(1,300,270,1)]:
        if not x:
            after = (menu_tick + sample)*3 + menu["pointer"](0x200,(120,240)) + menu_tick + sample
            after += key(0x100,0x1b,1) + sample + (tick+sample)*2
        else:
            release = (465,y) if cancel else (x,y)
            after = (menu_tick + sample)*2 + menu["pointer"](0x200,(x,y))
            after += key(0x201,1,x | y<<16) + sample + menu_tick + sample
            after += menu["pointer"](0x200,release) + key(0x202,0,release[0] | y<<16) + sample
            after += ((menu_tick if cancel else tick)+sample)*2
        body = palette + setup + f"orb $1,{t+16}\n" + tick*delay + key(0x100,ord("Q"),1)
        plain = o["present"](body+tick+snapshot+after,archive,level=level)
        traced = o["present"](body+hook+palette_hook+poke(record,0,4)+tick+snapshot+after+emit(record,4),archive,level=level)
        assert traced[4:-4] == plain
        request, = struct.unpack("<I",traced[-4:])
        assert request == (0x80010000 if x and not cancel else 0)
        size = sum(n for _,n in ranges)+9*14+8
        plain, rest = plain[:size], plain[size:]
        first, = struct.unpack_from("<I",traced)
        rng,second = struct.unpack("<II",plain[-8:])
        print(f"    {{{delay}, {x}, {y}, {cancel}, 0x{request:08x}, 0x{zlib.crc32(plain[:-8]):08x}, 0x{rng:08x}, 0x{first:08x}, 0x{second:08x}, {{{{")
        for _ in range(7):
            size = sum(n for _,n in resume_ranges) + 1032
            block,rest = rest[:size],rest[size:]
            colours = zlib.crc32(block[-1024:])
            block = block[:-1024]
            rng,pixels = struct.unpack("<II",block[-8:])
            print(f"        {{0x{zlib.crc32(block[:-8]):08x}, 0x{rng:08x}, 0x{pixels:08x}, 0x{colours:08x}}},")
        assert not rest
        print("    }}},")
