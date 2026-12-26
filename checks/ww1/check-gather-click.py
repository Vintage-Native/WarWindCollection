#!/usr/bin/env python3
"""Generate gather_click_refs.inc for adjacent level 1 resources."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
modes = parser.add_mutually_exclusive_group()
modes.add_argument("--stop", action="store_true", help="generate gather_stop_refs.inc")
modes.add_argument("--work", action="store_true", help="generate gather_work_refs.inc")
args = parser.parse_args()
stop, work = args.stop, args.work

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
cell = 0x4f1f28 + 384*57 + 48
cases = [(0x800, 1), (0x3000, 1)]
if work:
    cases += [(0x3800, 1), (0x6000, 1), (0x800, 3), (0x3000, 3)]
for ground, distance in cases:
    x = 276 - 24*distance
    first, second = cell - 2*distance, cell - 384 - 2*(distance-1)
    body, archive, level, front = o["camera_setup"](1, (300,240), side=0)
    body += poke(t,14,1) + poke(first,ground,2) + poke(second,ground,2)
    body += loaded["call"](0x41913c,1) + o["menu"]["pointer"](0x200,(276,252)) + tick*3
    pos = 276 | 252<<16
    body += key(0x201,1,pos) + key(0x202,0,pos) + tick
    if work:
        body += key(0x100, ord("W"), 1)
    body += o["menu"]["pointer"](0x200,(x,252)) + tick
    ranges = [(t,124),(u,120),(first,2),(second,2),(0x4b2640,2),(0x4b274c,2),(0x4b264c,1),
              (0x4b3ae4,4),(0x5425b8,6750),(0x544d10,0x480),(0x57a990,0x4800),(0x5044a0+124*671,124),
              (0x5044a0+124*7,124),(loaded["MINIMAP"],0x3000)]
    if work:
        ranges[-1:-1] = [(0x4b60ec,6),(0x4b6156,2),(0x4b6168,12),(0x4b33b8,4),(0x5424b8,4)]
    sample = "".join(emit(p,n) for p,n in ranges)
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
    crc, output = loaded["install_crc"]()
    sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
               f"mov ${crc},%ebx; call *%ebx;\n") + output
    live = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
    point = x | 252<<16
    body += live + key(0x201,1,point) + key(0x202,0,point) + live
    def timers(count):
        return f"mov ${count},%eax; 8: push %eax; " + tick + sample + "pop %eax; dec %eax; jnz 8b;\n"

    if stop:
        body += timers(159) + key(0x100, ord("S"), 1) + live + timers(176)
    else:
        body += timers(335)
    data = o["present"](body, archive, level=level)
    size = sum(n for p,n in ranges)
    assert len(data) == (337 + stop) * (size + 8)
    for i in range(337 + stop):
        start = i*(size+8)
        state = bytearray(data[start:start+size])
        rng,frame = struct.unpack_from('<II',data,start+size)
        if work and i == 0:
            assert struct.unpack_from("<3H", state, size-0x3000-28) == (7,5,7)
        if i == 1 and distance == 1 and ground != 0x6000:
            assert state[144] == 6 and state[145] == (7 if ground == 0x800 else 8)
            assert struct.unpack_from('<HH', state, 136) == (24,57) and state[212] == 6
        if stop and i in (160, 161, 337):
            kind = 2 if ground == 0x800 else 3
            assert state[145] == (kind + 5 if i == 160 else 0)
            count, = struct.unpack_from("<I", state, 253)
            pending = any(state[j:j+2] == b"\x01\x00" and state[j+7] == kind
                          for j in range(266, 266 + 9*count, 9))
            assert pending == (i == 160)
            assert not state[20] & (1 << kind)
            assert struct.unpack_from("<HH", state, 244) == (ground, ground)
        if distance == 1 and ground in (0x800, 0x3000) and not stop and i in (161,162,321,322):
            second = i >= 321
            assert struct.unpack_from('<H', state, 146+2*second)[0] == (7 if second else 671)
            code = (0x1000 if ground == 0x800 else 0x4000) + (0 if i & 1 else 0x1000)
            assert struct.unpack_from('<H', state, 244+2*second)[0] == code
        for pos in (128,132):
            struct.pack_into('<I', state, pos, bool(struct.unpack_from('<I', state, pos)[0]))
        minimap = zlib.crc32(state[-0x3000:])
        print(f"    {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{minimap:08x}, 0x{rng:08x}, 0x{frame:08x}}},")
