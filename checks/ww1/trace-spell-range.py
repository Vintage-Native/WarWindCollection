#!/usr/bin/env python3
"""Check both taken branches of the level 22 spell range miss in WW.EXE."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
preview, emit, poke, probe = (overlay[k] for k in ("construction_preview", "emit", "poke", "probe"))
write = overlay["loaded"]["startup"]["poke_bytes"]


def counters():
    setup = poke(0x388c00, 0, 4) + poke(0x388c04, 0, 4)
    # Redirect only the taken JE at 0x4553fd. Leave EAX and flags intact.
    setup += poke(0x4553ff, 0x386c00-0x455403, 4)
    setup += write(0x386c00, probe.assemble("""
        pushfl
        incl 0x388c00
        popfl
        push $0x45553b
        ret
    """))
    # The two coordinate comparisons fall through to these five displaced
    # bytes. Count equal states, then resume at the original CMP and JE.
    setup += poke(0x455570, 0xe9, 1) + poke(0x455571, 0x386c40-0x455575, 4)
    setup += write(0x386c40, probe.assemble("""
        xor %esi,%eax
        mov 0x15(%ebp),%al
        cmp %edi,%eax
        jne resume
        pushfl
        incl 0x388c04
        popfl
    resume:
        push $0x455575
        ret
    """))
    return setup, emit(0x388c00, 8), 8


for state in (51, 53, 54, 55, 56, 57, 60, 61, 62, 63, 64, 66, 68):
    samples = preview((156, 348, 77, (88, 144)), arrival=60, order_state=state, trace=counters)
    assert [timer for timer, _ in samples] == list(range(218, 233))
    for timer, (_, extra, _) in samples:
        counts = struct.unpack("<II", extra)
        assert counts == ((1, 1) if timer >= 224 else (0, 0)), (state, timer, counts)
    print(f"State {state} returned on a matching destination at timer 224", flush=True)
