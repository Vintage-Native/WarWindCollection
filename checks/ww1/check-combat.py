#!/usr/bin/env python3
"""Level 1 selected casualties through damage, removal and redraw."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
menu, loaded, probe, poke, emit = (overlay[k] for k in ("menu", "loaded", "probe", "poke", "emit"))
mouse, tick = loaded["click_message"], loaded["timer_tick"]()
archive = probe.app / "Data" / "RES.000"
layers = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
layers += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252)) + tick * 2
members = ((1, 1), (2, 23), (3, 24), (4, 25), (5, 26), (6, 28), (681, 80))
ranges = [(0x4b2640, 2), (0x4b274c, 2), (0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12),
          (0x4b264c, 1), (0x4b2658, 1), (0x4b271c, 6), (0x544192, 2), (0x4b274e, 6),
          (0x542530, 4), (0x4b3ae4, 4), (0x5425b8, 0x1a5e)]
for thing, slot in members:
    t, u = 0x5044a0 + 124 * thing, 0x4ea7a0 + 120 * slot
    # Exclude process-specific argument, group and route pointers.
    ranges.extend(((t, 25), (t + 67, 12), (u, 4), (u + 12, 108)))
size = sum(n for _, n in ranges)
sample = "".join(emit(a, n) for a, n in ranges)
crc, output = loaded["install_crc"]()
for addr, length in ((0x57a990, 0x4800), (0x4f1f28, 0x12000), (loaded["PRESENTED_PIXELS"], 307200)):
    sample += f"mov $-1,%eax; mov ${addr},%esi; mov ${length},%ecx; mov ${crc},%ebx; call *%ebx\n" + output


def capture(case):
    a, b = 260 | (252 << 16), 276 | (264 << 16)
    body = layers
    if case == "attack":
        body += mouse(0x201, 1, a) + mouse(0x200, 1, b) + tick * 2 + mouse(0x202, 0, b)
        body += tick + mouse(0x100, ord("A"), 1) + tick
    elif case == "panel":
        body += mouse(0x200, 0, b) + tick + mouse(0x204, 2, b) + mouse(0x205, 0, b) + tick
    else:
        a, b = 191 | (234 << 16), 376 | (374 << 16)
        body += mouse(0x200, 0, a) + mouse(0x201, 1, a) + mouse(0x200, 1, b) + mouse(0x202, 0, b) + tick
    victims = (3, 681, 1, 2, 5, 4, 6) if case == "group" else (1,)
    observe = "call combat_sample\n"
    body += observe
    for victim in victims:
        body += loaded["call"](0x45aa4c, 7, victim, 0xfc18, 0) + observe + tick + observe
    body += "mov $26,%eax; 6: push %eax\n" + tick + observe + "pop %eax; dec %eax; jnz 6b\n"
    body += "jmp combat_end\ncombat_sample: pushal\n" + sample + "popal; ret\ncombat_end:\n"
    data = overlay["present"](body, archive)
    rows = []
    selected = [n for n, _ in members] if case == "group" else [1]
    for i, (state, maps, cells, frame) in enumerate(struct.iter_unpack(f"<{size}sIII", data)):
        if i % 2 and i <= 2 * len(victims):
            selected.remove(victims[i // 2])
        head, focus = struct.unpack_from("<HH", state)
        assert head == (selected[0] if selected else 0) and focus == (2049 if len(selected) > 1 else head)
        for k, (n, _) in enumerate(members):
            pos = size - (len(members) - k) * 149
            assert bool(state[pos + 16] & 1) == (n in selected)
            links = [0, *selected, 0]
            at = links.index(n) if n in selected else 0
            expected = (links[at - 1], links[at + 1]) if at else (0, 0)
            assert struct.unpack_from("<HH", state, pos + 25) == expected
        rows.append(f"    {{0x{zlib.crc32(state):08x}, 0x{maps:08x}, 0x{cells:08x}, 0x{frame:08x}}},")
    assert len(rows) == 27 + 2 * len(victims)
    print(f"PASS selected casualties {case}, {len(rows)} samples")
    return rows


def reveal(index, actor, victim, slot, expected_sound):
    # A second hit while the animation runs must not start it again.
    scenario = [s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]][index]
    t, u = 0x5044a0 + 124 * victim, 0x4ea7a0 + 120 * slot
    body = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu)
    body += menu["bind_archive_module"](2, 0) + menu["pointer"](0x200, (320, 240))
    hook, log = 0x388500, 0x388600
    # Record the contact and reveal calls separately before entering 0x47c264.
    for i, sites in enumerate(((0x423706,), (0x45b169, 0x45b1d0))):
        pc, out = hook + 32 * i, log + 12 * i
        body += loaded["startup"]["poke_bytes"](pc, probe.assemble(f"""
            mov %eax,{out}
            mov %edx,{out + 4}
            mov %ebx,{out + 8}
            push $0x47c264
            ret
        """))
        for site in sites:
            body += poke(site + 1, (pc - site - 5) & 0xffffffff, 4)
    hit = loaded["call"](0x45aa4c, actor, victim, 0xffff, 0)
    observe = emit(t, 25) + emit(u, 4) + emit(u + 12, 108)
    width = 137
    if index == 2:
        # Player 5 sends worker 729 to training on timer 15.
        w, v = 0x5044a0 + 124 * 729, 0x4ea7a0 + 120 * 54
        observe += emit(0x587b0a + 5 * 0x7628, 8) + emit(0x587b54 + 5 * 0x7628 + 11 * 17, 2)
        observe += emit(w, 25) + emit(v, 4) + emit(v + 12, 108)
        width += 147
    observe += emit(log, 24)
    observe += f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx; mov ${crc},%ebx; call *%ebx\n" + output
    for step in range(19):
        body += "".join(poke(log + i, 0, 4) for i in range(0, 24, 4))
        body += (hit if step in (1, 3) else tick) + observe
    data = overlay["present"](body, archive, level=scenario)
    rows = []
    for i, (state, contact, repeat, alert, source, loop, sound, frame) in enumerate(struct.iter_unpack(f"<{width}s7I", data)):
        assert (contact, repeat, alert) == ((0x5044a0 + 124 * actor, 0, 0x800201ee) if i == 1 else (0, 0, 0))
        if index == 2 and i == 16:
            assert struct.unpack_from("<H", state, 145)[0] == 729
        assert (source, loop, sound) == ((t, 0, expected_sound) if i == 1 else (0, 0, 0))
        rows.append(f"    {{0x{zlib.crc32(state):08x}, 0x{sound:08x}, 0x{frame:08x}}},")
    assert len(rows) == 19 and state[38] == 0 and not (state[54] & 1)
    print(f"PASS level {index+1} nonlethal hits on {victim}")
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--generate", action="store_true")
    args = parser.parse_args()
    result = "\n".join(row for case in ("attack", "panel", "group") for row in capture(case)) + "\n"
    refs = here.parents[1] / "source/ww1/core/selected_combat_refs.inc"
    if args.generate:
        refs.write_text(result)
    elif refs.read_text() != result:
        raise SystemExit("FAIL selected combat references differ from WW.EXE")

    hits = reveal(2, 17, 124, 99, 0x8002008d) + reveal(3, 344, 350, 20, 0x8002008c)
    result = "\n".join(hits) + "\n"
    refs = here.parents[1] / "source/ww1/core/reveal_hit_refs.inc"
    if args.generate:
        refs.write_text(result)
    elif refs.read_text() != result:
        raise SystemExit("FAIL reveal hit references differ from WW.EXE")
