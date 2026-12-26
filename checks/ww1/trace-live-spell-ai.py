#!/usr/bin/env python3
"""Trace state 51's AI response and the two score outputs in WW.EXE."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
preview, emit, poke, probe = (overlay[k] for k in ("construction_preview", "emit", "poke", "probe"))
write = overlay["loaded"]["startup"]["poke_bytes"]


def trace():
    setup = poke(0x388800, 0, 4)
    # These stubs tail-call the originals, preserving the return address
    # and stack slots. Record each adjustment word before 0x492320.
    for i, (pc, fn) in enumerate(((0x451f50, 0x494830), (0x49489d, 0x492320), (0x4948aa, 0x492320))):
        stub = 0x386c00 + 64*i
        addr = 0x388804 + 16*i
        setup += poke(pc+1, stub-pc-5, 4) + poke(addr, 0, 4)
        extra = f"push %eax; mov (%ebx),%eax; mov %eax,{addr+12}; pop %eax" if i else f"mov %ebx,{addr+12}"
        setup += write(stub, probe.assemble(f"""
            pushfl
            incl {addr}
            mov %eax,{addr+4}
            mov %edx,{addr+8}
            {extra}
            popfl
            push ${fn}
            ret
        """))
    # Displaced MOVs load the final adjustments. EBP and EAX still
    # contain the two scores at this point.
    setup += poke(0x4948af, 0xe9, 1) + poke(0x4948b0, 0x386d00-0x4948b4, 4)
    setup += write(0x386d00, probe.assemble("""
        mov (%esp),%ebx
        mov 4(%esp),%ecx
        mov %ebp,0x388834
        mov %eax,0x388838
        mov %ecx,0x38883c
        mov %ebx,0x388840
        push $0x4948b6
        ret
    """))
    # 0x43a842 enters the last footprint refresh inside 0x43a678.
    # Record its saved registers and the two reused stack addresses.
    setup += poke(0x43a843, 0x386d40-0x43a847, 4)
    setup += write(0x386d40, probe.assemble("""
        mov %esp,0x388860
        mov %ecx,0x388864
        mov %edx,0x388868
        push $0x416a28
        ret
    """))
    setup += poke(0x451f06, 0x386d80-0x451f0a, 4)
    setup += write(0x386d80, probe.assemble("""
        mov %esp,0x388850
        push %eax
        mov 0x388860,%eax
        mov %eax,0x388844
        mov 0x388864,%eax
        mov %eax,0x388848
        mov 0x388868,%eax
        mov %eax,0x38884c
        mov -32(%esp),%eax
        mov %eax,0x388854
        mov -36(%esp),%eax
        mov %eax,0x388858
        pop %eax
        push $0x45aa4c
        ret
    """))
    # The vehicle shares the caster's unit slot. Count the two
    # downstream calls only for ID 88.
    for i, (pc, fn) in enumerate(((0x436eb8, 0x43457c), (0x43361f, 0x443b78))):
        reg = "%dx" if i == 0 else "%ax"
        stub = 0x386e00 + 64*i
        addr = 0x388880 + 20*i
        setup += poke(pc+1, stub-pc-5, 4) + poke(addr, 0, 4)
        setup += write(stub, probe.assemble(f"""
            pushfl
            cmp $88,{reg}
            jne resume
            incl {addr}
            mov %eax,{addr+4}
            mov %edx,{addr+8}
            mov %ebx,{addr+12}
            mov %ecx,{addr+16}
        resume:
            popfl
            push ${fn}
            ret
        """))
    return setup, emit(0x388804, 88) + emit(0x388880, 40), 128


for owner in (2, 3):
    samples = preview((156, 348, 77, (88, 144)), arrival=60, order_state=51, spell_walk=10+owner, trace=trace)
    assert [t for t, _ in samples] == list(range(218, 233))
    for timer, (_, fields, _) in samples:
        words = struct.unpack("<32I", fields)
        if timer < 230:
            assert words[22] == words[27] == 0
        else:
            assert words[22:27] == (1, 0x506f40, 88, 88, 0x8f0059)
            assert words[27:] == (1, 88, 0x8f0059, 0x8d005e, 0x43c6a4)
        if timer < 224:
            assert words[0] == 0
            continue
        assert words[:4] == (1, 84, 2, 0) and words[4:7] == (1, 84, 2) and words[8:11] == (1, 2, 84), words
        refresh_sp, caster, column, damage_sp, before_own, before_other = words[16:22]
        assert damage_sp - refresh_sp == 28
        assert (caster, column) == (before_own, before_other) == (words[7], words[11]) == (2, 93)
        assert words[12:16] == (7, 14, 0, 2)
    print(f"Owner {owner} reused the saved caster and column at 224. Vehicle 88 rerouted at 230.")
