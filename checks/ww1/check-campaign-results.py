#!/usr/bin/env python3
"""Replay each winning campaign fixture through the first rendered statistics page."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
objectives = runpy.run_path(str(here / "check-objectives.py"))
menu = runpy.run_path(str(here / "check-menu.py"))
loaded, probe, poke, call, emit = (menu[k] for k in ("loaded", "probe", "poke", "call", "emit"))
archives = tuple(probe.app / "Data" / f"RES.{i:03d}" for i in (0, 4))
os.environ["QEMU_MEMORY"] = str(max(128, int(os.environ.get("QEMU_MEMORY", "32"))))
media = menu["bind_archive_module"](2, 0) + menu["bind_archive_module"](3, 4) + menu["install_palette"]()
media += loaded["startup"]["poke_bytes"](0x41191c, probe.get(0x41191c, 5))
media += poke(menu["PICK"], 0, 4) + call(0x41191c, 0x80010000)

# Same winning inputs as check-objectives.py. The recorded scan order matters
# when removal updates group memberships and frees trigger slots.
def prepare(scenario):
    level = scenario[2]
    races = {15: ((0, 4), (1, 6)), 18: ((1, 47),), 73: ((2, 20), (0, 10), (1, 5)), 75: ((3, 114),)}
    if level in objectives["ELIMINATION_CASES"]:
        races[level] = objectives["ELIMINATION_CASES"][level][3]
    dead = {1: objectives["RACE2_THINGS"], 4: (435,), 7: objectives["LEVEL7_RACE2"] + objectives["LEVEL7_RACE3"],
            12: (389,), 20: (282, 283, 284)}.get(level, ())
    if level in races:
        dead = objectives["capture_elimination_targets"](scenario, races[level])
    if level == 18:
        dead.extend((*range(364, 424), 861, 862, 863, 865, 866, 867))
    moves = {
        4: [(350,167,183)], 6: [(3,174,21),(264,55,180)], 11: [(8,178,8)],
        12: [(34,5,187),(595,22,4)], 16: [(t,11,5) for t in (39,94,95,100,104,108,109,112,117,118)],
        19: [(41,63,36)], 24: [(21,158,176)], 25: [(72,48,5)], 26: [(2,161,10)],
        27: [(10,191,189)], 28: [(1,66,32),(40,68,31)], 56: [(2,3,0)], 59: [(1,91,82)],
        61: [(1,70,88)], 66: [(5,139,61)], 75: [(36,188,174)],
    }.get(level, [])
    counts = {2: (1,1,5,0,1,0), 8: (1,1,7,0,0,0), 15: (1,0,5,0,1,0)}.get(level, ())
    setup = "".join(call(0x42bfb4, t, 0) for t in dead)
    setup += "".join(objectives["prepare_cell_move"](t, x, y) for t, x, y in moves)
    setup += "".join(poke(0x544134 + i, n, 1) for i, n in enumerate(counts))
    if level == 8:
        setup += poke(0x544153, 2, 1) + poke(0x54415d, 2, 1)
    if level == 17:
        setup += poke(0x544124, 10000, 4)
    if level == 73:
        setup += poke(0x38d010, 198 | (198 << 16), 4) + call(0x426da4, 2, 0x38d010)
    if level == 28:
        for i in range(9):
            setup += f"pushl $1;pushl $0;pushl ${30+i//3};\n" + call(0x42c75c, 51, 2, 0, 63+i%3)
    return setup + poke(0x542530, 159, 4), dead, moves, counts


def capture(index, scenario):
    level = scenario[2]
    setup, dead, moves, counts = prepare(scenario)
    tick = loaded["timer_tick"]()
    fields = ((0x542530,4), (0x4b274e,6), (0x4b26ca,2), (0x544192,2), (0x4b66e8,4),
              (0x4b3ae4,4), (0x5e0ae0,200), (0x544124,4), (0x54418e,4), (0x5441e1,2), (0x544130,2))
    state = "".join(emit(a, size) for a, size in fields)
    shot = emit(loaded["PRESENTED_PIXELS"], 307200) + emit(menu["PALETTE"], menu["PALETTE_BYTES"])
    saved = probe.get(0x41aee6, 5)
    if level == 28:
        probe.put(0x38d700, probe.assemble("pushfl; addl $80,0x4c29ec; popfl; movl $0x41bb84,%eax; "
                                          "call *%eax; pushl $0x41aeeb; ret"))
        probe.jump(0x41aee6, 0x38d700)
    try:
        data = loaded["original"](0, render="sequence", variable_pitch=True, ground_click=False,
                                  scenario=scenario, after_click=setup, after_presentation=media+tick+state+tick+state+shot,
                                  extra_stubs=menu["STUBS"], extra_modules=archives)
    finally:
        probe.put(0x41aee6, saved)
    size = sum(n for _, n in fields)
    timer = 185 if level == 28 else 160
    final = index % 10 == 6
    for offset in (0, size):
        at, win, loss, ending, phase, leader, mission, events, slots = struct.unpack_from("<I5HII200s", data, offset)
        if (at, win, loss, ending, phase, mission, events, any(slots)) != (timer, int(not final), 0, int(final), 1, index%10, 0, False):
            raise SystemExit(f"FAIL level {level} result {offset}: {at, win, loss, ending, phase, mission, events, any(slots)}")
    assert len(data) == 2*size + 307200 + menu["PALETTE_BYTES"]
    hashes = [zlib.crc32(block) for block in (data[:2*size], data[2*size:-menu["PALETTE_BYTES"]], data[-menu["PALETTE_BYTES"]:])]
    def array(values):
        return "{" + ",".join(map(str, values)) + "}"
    return "    " + array([level, array(dead), array(array(move) for move in moves), array(counts), *map(hex, hashes)]) + ","


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--generate", type=Path)
    args = parser.parse_args()
    scenarios = [s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]]
    assert len(scenarios) == 40
    rows = []
    for i, scenario in enumerate(scenarios):
        rows.append(capture(i, scenario))
        print(f"PASS level {scenario[2]} prepared result", flush=True)
    reference = "\n".join(rows) + "\n"
    if args.generate:
        args.generate.write_text(reference)
    elif reference != (here.parents[1] / "source/ww1/core/campaign_result_refs.inc").read_text():
        raise SystemExit("FAIL campaign result references differ from WW.EXE")


if __name__ == "__main__":
    main()
