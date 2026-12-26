#!/usr/bin/env python3
"""Sample the original campaign timers without issuing player orders."""
import argparse
from pathlib import Path
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (o[k] for k in ("loaded", "emit", "poke", "probe"))
call, tick = loaded["call"], loaded["timer_tick"]()
write = loaded["startup"]["poke_bytes"]
levels = [s[2] for s in loaded["startup"]["scenarios"](True) if not s[3]][:39]
crc, output = loaded["install_crc"]()

def records(address, stride, count, pointers, skip=0):
    # Only normalize a scratch record. Every pointer contributes a presence
    # bit and a nonempty route distinguishes one point from several.
    code = f"""
        mov $-1,%eax
        mov ${crc},%ebx
        mov ${address},%esi
        mov ${count},%ebp
        sub ${stride},%esp
    1:  mov %esp,%edi
        mov ${stride},%ecx
        rep movsb
        mov %esi,%edi
    """
    for offset in pointers:
        code += f"""
        xor %edx,%edx
        cmpl $0,{offset}(%esp)
        setne %dl
        mov %edx,{offset}(%esp)
        """
    if pointers == (4,8):
        code += f"""
        test %edx,%edx
        jz 2f
        mov {4-stride}(%edi),%edx
        cmp {8-stride}(%edi),%edx
        je 2f
        incl 8(%esp)
    2:
        """
    return code + f"""
        lea {skip}(%esp),%esi
        mov ${stride-skip},%ecx
        call *%ebx
        mov %edi,%esi
        dec %ebp
        jnz 1b
        add ${stride},%esp
    """ + output

def routes(address, stride, count):
    # Hash ordered node payloads, then the count and tail agreement per
    # actor. 0x42da90 and 0x42dac1 assign the head and tail respectively.
    return f"""
        mov $-1,%eax
        mov ${address},%edi
        mov ${crc},%edx
    1:  mov 4(%edi),%ebp
        xor %ebx,%ebx
        xor %esi,%esi
    2:  test %ebp,%ebp
        jz 3f
        inc %ebx
        cmp $0x9000,%ebx
        ja 4f
        mov %ebp,%esi
        mov $8,%ecx
        call *%edx
        mov (%esi),%ebp
        sub $8,%esi
        jmp 2b
    3:  cmp 8(%edi),%esi
        je 5f
    4:  or $0x80000000,%ebx
    5:  push %ebx
        mov %esp,%esi
        mov $4,%ecx
        call *%edx
        pop %ebx
        add ${stride},%edi
        cmp ${address + stride * count},%edi
        jb 1b
    """ + output


def install_sample():
    sample = "pushal\n" + emit(0x542530,4) + emit(0x4b26ca,2) + emit(0x4b274e,6)
    sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    sample += records(0x5044a0,124,2048,(45,49,81))
    sample += records(0x4ea7a0,120,255,(4,8))
    sample += records(0x4e9800,40,100,(4,8))
    sample += records(0x5440f8,257,12,(),42)
    regions = ((0x580a80,13*0x7628),(0x4b3ae4,4),(0x5425b8,0x1a5e),
               (0x57a990,0x4800),(0x4f1f28,0x12000),(0x545610,0x10e00),
               (loaded["PRESENTED_PIXELS"],307200),(0x503f28,200*7),
               (0x544d10,0x900),(0x556410,0x480))
    for address,size in regions:
        sample += f"mov $-1,%eax;mov ${address},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    sample += routes(0x4ea7a0,120,255)
    sample += routes(0x4e9800,40,100)
    return write(0x38ad00,probe.assemble(sample+"popal;ret\n"))


def collect(mission, quick):
    index = levels.index(mission)
    body, archive, level, _ = o["camera_setup"](mission, (320,240), index//10)
    body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
    body += install_sample()
    steps = [1, 2, 10, 50, 100, 250, 500, 1000, *range(2000,20001,1000)]
    if mission == 8:
        steps = steps[:8] + [1119,1120]
    elif quick:
        steps = steps[:8]
    last = 0
    for step in steps:
        body += f"mov ${step-last},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
        body += "mov $0x38ad00,%esi;call *%esi\n"
        last = step
    data = o["present"](body,archive,level=level,timeout=2400,
                        memory_mb=1536 if mission == 72 and not quick else 512)
    assert len(data) == 80*len(steps), (mission,len(data))
    print(f"constexpr TimerFrame timers_{mission}[]{{")
    for step, row in zip(steps, struct.iter_unpack("<20I", data), strict=True):
        assert row[0] == step, (mission, step, row)
        print("    {" + str(step) + "," + ",".join(map(hex, row[1:])) + "},")
    print("};", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--level", type=int, choices=levels, help="repeat one mission")
    parser.add_argument("--quick", action="store_true", help="only the default regression checkpoints")
    args = parser.parse_args()
    missions = [args.level] if args.level else levels
    for mission in missions:
        print(f"Sampling Level {mission}", file=sys.stderr, flush=True)
        collect(mission, args.quick)
    print("constexpr CampaignTimer campaign_timers[]{")
    for mission in missions:
        print(f"    {{{levels.index(mission)},{mission},timers_{mission}}},")
    print("};")
