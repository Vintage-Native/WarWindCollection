#!/usr/bin/env python3
"""Generate ability_purchase_refs.inc for all 20 training commands."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--loss", action="store_true", help="emit ability_loss_refs.inc for interrupted order 41")
loss = parser.parse_args().loss

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
# Swap pages at Flip so the hover uses the page submitted after L.
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
key = loaded["click_message"]
tick = loaded["timer_tick"]()
t, u, h = 0x50451c, 0x4ea818, 0x5044a0 + 124*49
ranges = [(0x544124, 12), (u+12, 29), (u+84, 24), (u, 4), (t, 41),
          (0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12), (0x4b2640, 2),
          (0x4b274c, 2), (0x4b264c, 1), (0x4b271c, 12), (0x544016, 90),
          (0x4b3ae4, 4), (0x5425b8, 9*16), (0x4da378, 360), (0x4da4e8, 8)]
ai = 0x587b0a + 0x7628
if loss:
    ranges += [(0x5441a1, 2), (ai, 8), (ai+74, 39*11)]
    ranges.extend((0x4f1f28 + 2*(192*y + 29), 16) for y in range(57, 62))
sample = "".join(emit(a, n) for a, n in ranges)
size = sum(n for _, n in ranges)
frame = emit(loaded["PRESENTED_PIXELS"], 307200)
cases = [(i, 24, 10000) for i in range(20)] + [(0, 24, 149), (0, 24, 150), (0, 29, 10000), (5, 29, 199)]
if loss:
    changes = [(n, 0) for n in (20, 51, 53, 772, 773, 774)] + [(20, 34)]
    cases = [(0, 29, 10000)] * len(changes)
for variant, (bit, x, funds) in enumerate(cases):
    remove, replacement = changes[variant] if loss else (0, 0)
    race = sum(bit >= first for first in (5, 9, 15))
    letter = "LBFMCFCBPLGTRMNSHIPU"[bit]
    body = setup + poke(t, 21 + 10*race, 1) + poke(0x544122, race, 1)
    body += poke(0x544188, 0xffffffff, 4) + poke(0x544139, 1, 1) + poke(0x544174, 1, 1)
    body += poke(0x544124, funds, 4)
    body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n"
    body += poke(h, 6*race + 5, 1) + poke(h+24, 1, 1) + poke(h+4, x | (57 << 16), 4)
    body += poke(0x5441a1, 49, 2) + poke(h+61, 0, 2)
    body += f"mov $49,%eax;mov ${x},%edx;mov $57,%ebx;mov $0x44b99c,%esi;call *%esi\n"
    body += key(0x100, ord("L"), 1) + tick + sample + frame
    body += key(0x100, ord(letter), 1) + sample
    paid = 1 if x == 24 else 52
    delay = 960 if bit in (4, 7, 8, 13, 14, 18, 19) else 720
    end = paid + (3 if funds in (149, 199) else delay + 2)
    frames = {2, 3, end-3, end-2, end-1, end}
    if x != 24:
        frames.update((5, 11, 41, 47, 51, 52, 53))
    if loss:
        end = remove + 5 if remove > 51 else 58
        if replacement:
            end = 823
            frames.update((55, 61, 67, 73, 81, 87, 93, 97, 98, 99, 817, 818, 820, 821))
        frames.update((remove-1, remove, remove+1, end))
        frames = {i for i in frames if i <= end}
    at = 1
    for stop in sorted(frames - {1}):
        if stop > at + 1:
            body += f"mov ${stop-at-1},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
        if stop == remove:
            body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n" + poke(0x5441a1, 0, 2)
            if replacement:
                body += poke(h+4, replacement | (57 << 16), 4) + poke(0x5441a1, 49, 2)
                body += f"mov $49,%eax;mov ${replacement},%edx;mov $57,%ebx;mov $0x44b99c,%esi;call *%esi\n"
            if remove == 51:
                # Distinguish the first and last assignment from an unrelated worker.
                body += poke(ai, 0xffffffff, 4)
                for slot, actor in ((0, 1), (13, 2), (38, 1)):
                    body += poke(ai+74+11*slot, actor, 2)
                body += f"orb $64,{t+21}\n"
                for delay in (20, 30):
                    body += f"mov $1,%eax;mov ${delay},%edx;mov $14,%ebx;mov $0x426ef8,%esi;call *%esi\n"
        body += tick + sample + frame
        at = stop
    data = memoryview(o["present"](body, archive, level=level, timeout=240))
    print(f"    {{{race}, {bit}, {ord(letter)}, {x}, {funds}, {end}, {{")
    for i in range(end+1):
        state, data = data[:size], data[size:]
        pixels = 0
        if i == 0 or i >= 2 and i in frames:
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        if loss:
            if i == end:
                assert not state[54] and not state[90] & 64
                assert state[39] == (replacement != 0 or remove > 773)
                assert struct.unpack_from("<I", state)[0] == (9850 if replacement or remove > 52 else 10000)
            if remove == 51 and i == 52:
                requests = size - 80 - 39*11 - 8
                assert struct.unpack_from("<I", state, requests)[0] == 0xffff7ffd
                assert [state[requests+8+11*j] for j in (0, 13, 38)] == [0, 2, 0]
        if not loss and i == paid and funds not in (149, 199):
            assert state[21] == 29 + bit, (bit, i, state[21])
        if not loss and i == end:
            assert bool(state[39]) == (funds not in (149, 199)), (bit, i, state[39])
        print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
    print(f"    }}, {remove}, {replacement}}}," if loss else "    }},", flush=True)
