#!/usr/bin/env python3
"""Compare level 22 timer snapshots with and without spell call counters."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
preview, emit, poke, probe = (overlay[k] for k in ("construction_preview", "emit", "poke", "probe"))
write = overlay["loaded"]["startup"]["poke_bytes"]
calls = ((0x430bc6, 0x455184), (0x430c25, 0x455184), (0x43803d, 0x455184),
         (0x451ae1, 0x426b34), (0x454c99, 0x42c75c))


def fields():
    return "", emit(0x4ea818, 120), 120


def counters():
    setup, output, size = fields()
    for i, (pc, target) in enumerate(calls):
        stub = 0x386c00 + 64*i
        addr = 0x388c00 + 8*i
        # Tail transfer preserves the original return PC and stack arguments.
        code = probe.assemble(f"""
            pushfl
            incl {addr}
            mov %al,{addr+4}
            mov %dl,{addr+5}
            mov %bl,{addr+6}
            mov %cl,{addr+7}
            popfl
            push ${target}
            ret
        """)
        assert len(code) <= 64
        setup += poke(addr, 0, 4) + write(stub, code) + poke(pc+1, stub-pc-5, 4)
        output += emit(addr, 8)
    return setup, output, size + 8*len(calls)


def run(state, trace):
    return preview((156, 348, 77, (88, 144)), arrival=60, order_state=state, trace=trace)


for state in (50, 69):
    for (timer, original), (t, (data, extra, frame)) in zip(run(state, fields), run(state, counters), strict=True):
        assert timer == t and original == (data, extra[:120], frame)
        active = [(hex(pc), count, a, d, b, c) for (pc, _), (count, a, d, b, c) in
                  zip(calls, struct.iter_unpack("<I4B", extra[120:]), strict=True) if count]
        cast = timer >= 224
        expected = [("0x430c25", 1, 2, state, 0, 0),
                    ("0x451ae1", 1, 0, 7, 0, 10) if state == 50 else ("0x454c99", 1, 0, 2, 0, 0)]
        assert active == (expected if cast else []), (timer, active)
        assert struct.unpack_from("<H", data, 7)[0] == 88 + cast
        assert extra[18] == (50 if not cast else 40 if state == 50 else 246)
        assert extra[21] == (0 if timer == 218 or (cast and state == 50) else state)
        if cast:
            thing = data[9+2*124:9+3*124]
            assert thing[:4] == (bytes([0, 7, 0, 0]) if state == 50 else bytes([0, 2, 84, 0]))
            if state == 69:
                assert struct.unpack_from("<I", thing, 16)[0] == 0x280
                assert thing[28] == (timer - 215 if timer < 228 else 0)
    print(f"State {state} matched timers 218 through 232", flush=True)
