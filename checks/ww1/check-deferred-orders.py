#!/usr/bin/env python3
"""Check the unit actions issued by campaign slots on nine maps."""
from pathlib import Path
import runpy
import struct
import zlib
import argparse

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (overlay[k] for k in ("loaded","emit","poke","probe"))
tick = loaded["timer_tick"]()
crc, output = loaded["install_crc"]()


def setup(mission, side):
    body, archive, level, _ = overlay["camera_setup"](mission,(156,132),side)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    return body,archive,level

def move_trace():
    # The original accepts two scalar arguments or a single coordinate node.
    stub = probe.assemble("""
        pushfl
        cmpl $0x439398,4(%esp)
        jne 3f
        pushal
        incl 0x388b00
        mov %eax,0x388b04
        mov (%edx),%eax
        cmpl $0,4(%edx)
        jne 1f
        mov %eax,0x388b08
        mov 8(%edx),%edx
        mov (%edx),%eax
        mov %eax,0x388b0c
        jmp 2f
    1:  movswl (%eax),%ebx
        mov %ebx,0x388b08
        movswl 2(%eax),%ebx
        mov %ebx,0x388b0c
    2:  mov 8(%edx),%edx
        mov (%edx),%eax
        mov %eax,0x388b10
        popal
    3:  popfl
        push $0x45fad4
        ret
    """)
    return loaded["startup"]["poke_bytes"](0x388a00, stub) + poke(0x4b6e4c, 0x388a00, 4)


cases = ((3, 0, 733, 58), (6, 0, 61, 34), (9, 1, 23, 18),
         (11, 1, 759, 150), (11, 1, 24, 32), (26, 3, 9, 8),
         (7, 0, 47, 78), (13, 1, 97, 128), (8, 1, 75, 116), (15, 2, 263, 4),
         (13, 1, 41, 72), (13, 1, 41, 72), (13, 1, 41, 72))
records = []
for case, (mission, side, actor, slot) in enumerate(cases):
    body, archive, level = setup(mission, side)
    body += move_trace()
    # Levels 8, 9 and 26 retain all of their initial inputs.
    if mission == 3:
        body += poke(0x503f2a + 7*17, 399, 2) + poke(0x4ea7a0 + 120*25+2, 703, 2)
    elif mission in (6, 7):
        owner = "movl $4,(%eax)" if mission == 6 else ""
        first, last = (0x00bc001a, 0x00be001d) if mission == 6 else (0x00b700ad, 0x00b900b0)
        body += f"""
            mov 0x5e0ae0,%eax
            mov 8(%eax),%eax
            {owner}
            mov 8(%eax),%eax
            mov (%eax),%edx
            movl ${first},(%edx)
            mov 8(%eax),%eax
            mov (%eax),%edx
            movl ${last},(%edx)
        """
    elif mission == 11:
        marker = 8 if case == 3 else 132
        body += f"orb $32,{0x5044b0+124*marker}\n"
    elif mission == 13:
        body += f"orb $8,{0x4ea7a0 + 120*33 + 36}\n"
        if case == 10:
            body += "orb $4,0x54499c\n"
        if case in (11, 12):
            ai = 9 * 0x7628
            body += poke(0x587b09 + ai, 1, 1) + poke(0x58806f + ai, 1, 1)
            body += poke(0x588074 + ai + 4, 26923, 4)
            if case == 12:
                body += poke(0x587b13 + ai + 4, 26924, 4)
    elif mission == 15:
        body += "incl 0x544124\n"
    t, u = 0x5044a0+124*actor, 0x4ea7a0+120*slot
    ranges = [(t,45),(t+67,8),(u,4),(u+12,28),(u+84,5),(u+97,8),
              (0x4b2640,2),(0x4b2704,4),(0x4b3ae4,4),(0x542530,4)]
    if mission == 13:
        # Both owner lists, player 9's requests, and all 14 responding units.
        ranges += [(0x5441a5 + 257*i, 60) for i in (8, 9)]
        ranges.append((0x587b0a + 0x7628*9, 8))
        for member, index in ((15,46), (34,65), (36,67), (38,69), (39,70), (40,71), (41,72),
                              (42,73), (44,75), (45,76), (46,77), (47,78), (48,79), (51,82)):
            a, b = 0x5044a0 + 124*member, 0x4ea7a0 + 120*index
            ranges += [(a+16,11), (a+59,8), (b+2,2), (b+21,1), (b+35,4), (b+84,4), (b+97,8)]
    links = [0x5e0ae0+4*i for i in range(3)] + [t+45,t+81,u+4,u+8]
    sample = emit(0x388b00,20)+"".join(emit(a,n) for a,n in ranges)
    for p in links:
        sample += f"cmpl $0,{p}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
    for p,n in [(0x57a990,0x4800),(loaded["PRESENTED_PIXELS"],307200)]:
        sample += f"mov $-1,%eax; mov ${p},%esi; mov ${n},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
    row = struct.Struct(f"<5I{sum(n for _,n in ranges)+len(links)}sIII")
    raw = overlay["present"](body + (tick+sample)*5, archive, level=level)
    assert len(raw) == 5*row.size
    for timer, (calls, who, x, y, command, state, rng, maps, pixels) in enumerate(row.iter_unpack(raw), 1):
        wanted = ((31,739,182,18,1), (0,0,0,0,0), (1,23,45,191,0),
                  (0,0,0,0,0), (0,0,0,0,0), (59,367,0,0,1),
                  (12,49,3,173,183), (30,99,168,188,1), (5,75,186,19,1), (0,0,0,0,0),
                  (30,99,168,188,1), (30,99,168,188,1), (30,99,168,188,1))[case]
        assert (calls,who,x,y,command) == wanted
        assert state[-7:-4] == bytes(((1,1,0), (0,0,0), (0,1,1), (1,0,1), (1,1,0), (0,1,0),
                                      (0,0,0), (0,0,0), (0,0,0), (int(timer == 1),0,1),
                                      (0,0,0), (0,0,0), (0,0,0))[case])
        records.append(f"    {{{case}, {timer}, {actor}, {slot}, {calls}, {who}, {x}, {y}, {command}, "
                       f"0x{zlib.crc32(state):08x}u, 0x{rng:08x}u, 0x{maps:08x}u, 0x{pixels:08x}u}},\n")
text = "".join(records)
if args.generate:
    args.generate.write_text(text)
elif text != (here.parents[1] / "source/ww1/core/deferred_order_refs.inc").read_text():
    raise SystemExit("FAIL campaign unit actions changed")
print(f"PASS {len(records)} campaign unit action samples")
