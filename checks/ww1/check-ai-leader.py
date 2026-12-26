#!/usr/bin/env python3
"""Replay computer leader deaths and the rendered frames on levels 3, 4 and 7."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, probe, emit, poke = (overlay[k] for k in ("loaded", "probe", "emit", "poke"))
call, FRAME_STATE = loaded["call"], loaded["LAYOUT"]
RESULT_FLAGS = 0x4b274e


def check_ownerless_frames(scenario):
    # Level 3 thing 124 (unit 99) reaches 0x42d57f on the first redraw.
    t, u = 0x5044a0 + 124 * 124, 0x4ea7a0 + 120 * 99
    run = emit(t, 4)
    for sub, state, flags, phase in ((10, 82, 1, 4), (10, 82, 0, 4), (10, 82, 0, 3),
                                     (7, 84, 1, 4), (7, 84, 0, 4), (7, 84, 0, 2),
                                     (10, 82, 3, 0), (10, 82, 2, 1), (7, 3, 3, 0)):
        run += poke(t, sub, 1) + poke(t + 8, phase, 1) + poke(u + 20, 6, 1)
        run += poke(u + 21, state, 1) + poke(u + 37, flags, 1)
        run += call(0x42d344, t) + "movb %al,0x38d040\n" + emit(0x38d040, 1)
    data = loaded["original"](0, ground_click=False, scenario=scenario, extra_snapshot=run)
    actual = struct.unpack_from("<BBH9B", data, FRAME_STATE.size)
    if actual != (10, 2, 99, 44, 13, 47, 44, 13, 46, 8, 44, 43):
        raise SystemExit(f"FAIL ownerless frames {actual}")
    print("PASS level 3 ownerless unit frames")


def check_ai_leader_hits(scenarios):
    menu = overlay["menu"]
    archive = probe.app / "Data" / "RES.000"
    layers = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    layers += menu["pointer"](0x200, (320, 240))
    # Campaign index, owner, attacker, victim, unit slot, successor,
    # CRCs of the post-hit AI block and 27 samples through removal.
    cases = (
        (2, 5, 17, 704, 29, 0, 0x6d5ca7ca, 0x9f6c8c56, 0x2fa110db, 0xea94585a),
        (3, 3, 344, 435, 39, 0, 0xa6ceee1e, 0x94841b25, 0xcef15a98, 0xcef15a98),
        (6, 5, 2, 72, 84, 70, 0xe65babb2, 0xe50f07d1, 0x7ac2f1b7, 0x9e7e4450),
    )
    row = struct.Struct("<IHBHIBIIB3H")
    for index, owner, actor, victim, slot, successor, block_crc, timers_crc, opening, final in cases:
        p, b = 0x5440f8 + 257 * (owner - 1), 0x580a80 + 0x7628 * owner
        t, u = 0x5044a0 + 124 * victim, 0x4ea7a0 + 120 * slot
        setup = poke(0x542530, 96, 4) + call(0x45aa4c, actor, victim, 0xfc18, 0)
        sample = (emit(0x542530, 4) + emit(p + 154, 3) + emit(p + 181, 2) + emit(t, 4) +
                  emit(u + 21, 1) + emit(b, 9) + emit(RESULT_FLAGS, 6))
        frame = emit(loaded["PRESENTED_PIXELS"], 307200)
        tick = loaded["timer_tick"]() + sample
        snapshot = emit(b, 0x7628) + sample + tick + frame + tick * 25 + frame
        data = overlay["present"](layers + setup + snapshot, archive, level=scenarios[index])
        split = 0x7628 + 2 * row.size
        frames = data[0x7628:split] + data[split + 307200:-307200]
        pixels = zlib.crc32(data[split:split + 307200]), zlib.crc32(data[-307200:])
        if pixels != (opening, final):
            raise SystemExit(f"FAIL AI leader {victim} rendered frames: {pixels}")
        first, last = row.unpack_from(frames), row.unpack_from(frames, 26 * row.size)
        if (first[1], first[5], last[1], last[4]) != (successor, 2, successor, 0):
            raise SystemExit(f"FAIL AI leader {victim}: {first} through {last}")
        actual = zlib.crc32(data[:0x7628]), zlib.crc32(frames)
        if actual != (block_crc, timers_crc):
            raise SystemExit(f"FAIL AI leader {victim} block and timers: {actual}")
        print(f"PASS AI leader {victim} successor {successor} through timer 122")


if __name__ == "__main__":
    scenarios = [s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]]
    check_ai_leader_hits(scenarios)
    check_ownerless_frames(scenarios[2])
