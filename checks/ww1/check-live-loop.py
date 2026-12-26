#!/usr/bin/env python3
"""Compare level 1 through the opening pursuit and response with the installed WW.EXE."""
from pathlib import Path
import runpy
import struct
import sys
import zlib

FRAMES = 700
SECOND_ORDER = 109
IMPACT_FRAME = 78
SIGHT_FRAME = 74
COUNT_FRAME = 61
PURSUIT_FRAME = 40

def heap_capture():
    """Emit ordered payloads with one-byte presence tags, independent of heap addresses."""
    return """
        cld
        movl %edi,%edx
        movl $0x4ea7a0,%edi
    unit:
        movl 4(%edi),%ebx
        xorl %ebp,%ebp
    route:
        testl %ebx,%ebx
        jz tail
        movb $1,%al
        movb %al,(%edx)
        incl %edx
        movl %ebx,%esi
        movl $8,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        movl %ebx,%ebp
        movl 8(%ebx),%ebx
        jmp route
    tail:
        cmpl 8(%edi),%ebp
        jne bad_tail
        xorb %al,%al
        movb %al,(%edx)
        incl %edx
        addl $120,%edi
        cmpl $0x4f1f28,%edi
        jb unit
        movl $0x50451c,%edi
    thing:
        movl 0x51(%edi),%ebx
        call chain
        movl 0x31(%edi),%ebx
        call chain
        addl $124,%edi
        cmpl $0x5424a0,%edi
        jb thing
        movl $0x5e0ae0,%edi
    slot:
        movl (%edi),%esi
        testl %esi,%esi
        setne %al
        movb %al,(%edx)
        incl %edx
        testl %esi,%esi
        jz next_slot
        movl $8,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        movl (%esi),%ebx
        pushl 4(%esi)
        addl $8,%esi
        movl $2,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        call args
        popl %ebx
        call chain
    next_slot:
        addl $4,%edi
        cmpl $0x5e0ba8,%edi
        jb slot
        movl %edx,%edi
        movw $0xe9,%dx
        ret
    args:
        testl %ebx,%ebx
        jz end_list
        movb $1,%al
        movb %al,(%edx)
        incl %edx
        leal 4(%ebx),%esi
        movl $4,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        pushl 8(%ebx)
        cmpl $1,4(%ebx)
        je arg_list
        cmpl $5,4(%ebx)
        je nested
        movl %ebx,%esi
        cmpl $4,4(%ebx)
        jne scalar
        movl (%ebx),%esi
    scalar:
        movl $4,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        jmp next_arg
    arg_list:
        movl (%ebx),%ebx
        call chain
        jmp next_arg
    nested:
        movl (%ebx),%ebx
        call args
    next_arg:
        popl %ebx
        jmp args
    chain:
        testl %ebx,%ebx
        jz end_list
        movb $1,%al
        movb %al,(%edx)
        incl %edx
        movl %ebx,%esi
        movl $4,%ecx
        pushl %edi
        movl %edx,%edi
        rep movsb
        movl %edi,%edx
        popl %edi
        movl 4(%ebx),%ebx
        jmp chain
    end_list:
        xorb %al,%al
        movb %al,(%edx)
        incl %edx
        ret
    bad_tail:
        movl $1,%eax
        outl %eax,$0xf4
        hlt
    """

def checksum_routine(p):
    """CRC32 inside the guest avoids streaming two raw 640x480 surfaces per tick."""
    table = []
    for value in range(256):
        for _ in range(8):
            value = (value >> 1) ^ (0xedb88320 if value & 1 else 0)
        table.append(value)
    p.put(0x387000, struct.pack("<256I", *table))
    return """
    checksum:
        movl $-1,%eax
    crc_byte:
        movzbl (%esi),%ebx
        xorb %al,%bl
        shrl $8,%eax
        xorl 0x387000(,%ebx,4),%eax
        incl %esi
        decl %ecx
        jnz crc_byte
        notl %eax
        movw $0xe9,%dx
        .rept 4
        outb %al,%dx
        shrl $8,%eax
        .endr
        ret
    """


def capture_order(p):
    # These callees use plain RET and register arguments. Replace
    # the original CALLs with wrappers that preserve the live registers.
    def wrap(site, callee, slot, before, after=""):
        entry = 0x386800 + 0x80 * slot
        p.put(site, b"\xe8" + struct.pack("<i", entry-site-5))
        # Preserve the original stack depth. 0x4948af consumes an old
        # stack word when 0x492a00 returns without writing its output.
        if after:
            before += f"movl ${entry+64},(%esp)\n"
            p.put(entry+64, p.assemble(after + f"pushl ${site+5}\nret"))
        code = p.assemble(before)
        assert len(code) + 5 <= 64
        p.put(entry, code + b"\xe9" + struct.pack("<i", callee-entry-len(code)-5))

    def args(base):
        return f"movl %eax,{base}\nmovl %edx,{base+4}\nmovl %ebx,{base+8}\n"

    # First pursuit sound, its optional view pass, then the next action.
    # Capture only the request between 0x47c461 and 0x4339f9.
    wrap(0x47c461, 0x47c264, 8, args(0x388b70) +
         "movl $0,0x388b7c\nmovl $1,0x388b8c\n", "movl $0,0x388b8c\n")
    wrap(0x47c2cd, 0x47c1b0, 9, "pushfl\ncmpl $1,0x388b8c\njne 1f\n"
         "movl $1,0x388b7c\n1: popfl\n")
    wrap(0x4339f9, 0x45c3cc, 10, args(0x388b80))
    wrap(0x45c6a9, 0x49a7cc, 11, "movl %ecx,0x388b90\n", "movl %eax,0x388b94\n")
    wrap(0x45c6d1, 0x45b938, 12, "", "movl %eax,0x388b98\n")
    wrap(0x45c820, 0x45aa4c, 13, args(0x388b9c) + "movl %ecx,0x388ba8\n")
    wrap(0x45b10a, 0x47c264, 14, args(0x388bac))
    wrap(0x47c347, 0x47c264, 15, args(0x388bc0))
    wrap(0x4773cb, 0x494830, 0, args(0x388b00))
    for i, site in enumerate((0x49489d, 0x4948aa)):
        base = 0x388b0c + i*16
        # Save the output value in place of its stack address.
        wrap(site, 0x492320, i+1, args(base),
             f"movl %eax,{base+12}\npushl %edx\nmovl {base+8},%edx\n"
             f"movl (%edx),%edx\nmovl %edx,{base+8}\npopl %edx\n")
    # Decision byte at caller ESP+0x14, past this call's return address.
    wrap(0x494aec, 0x493f48, 3, args(0x388b2c) +
         "pushl %eax\nmovb 0x1c(%esp),%al\nmovb %al,0x388bb8\npopl %eax\n", "movl %eax,0x388b38\n")
    wrap(0x494d23, 0x45bac8, 4, args(0x388b3c))
    wrap(0x439d92, 0x43457c, 5, "movl %eax,0x388b48\nmovl %edx,0x388b4c\n")
    wrap(0x433330, 0x443b78, 6, args(0x388b50) + "movl %ecx,0x388b5c\n")
    wrap(0x492c8a, 0x47714c, 7, "movl %eax,0x388b60\nmovl %edx,0x388b64\n",
         "movl %eax,0x388b68\n")


def replay_contact(run, p, emit, call, poke, stubs, modules):
    """Check natural contact expiry and selected foreign units on the next two prepared timers."""
    thing = 0x5044a0 + 124 * 682
    for i in range(662):
        run += poke(0x4c29ec, 1240 + 62*i, 4) + call(0x41fd58, 0x1401)
        if i >= 659:
            run += emit(0x4b3ae4, 4) + emit(0x5425c1, 9*9)
            run += emit(thing + 17, 1) + emit(thing + 23, 1)
    # Continue the ordinary run, then expire a selected foreign unit's contact.
    for i in range(662, 700):
        run += poke(0x4c29ec, 1240 + 62*i, 4) + call(0x41fd58, 0x1401)
    actor = 0x5044a0 + 124 * 101
    unit = 0x4ea7a0 + 120 * 36
    snapshot = (emit(actor, 124) + emit(unit, 120) + emit(0x4b2640, 2) + emit(0x4b274c, 2) +
                emit(0x4b264c, 1) + emit(0x4b2658, 1) + emit(0x4b3ae4, 4))
    # Record register arguments without changing the stack or flags.
    sites = ((0x42379e, 0x47c264), (0x4237ee, 0x42b344), (0x423823, 0x41cb5c), (0x41cc45, 0x42b344))
    for slot, (site, target) in enumerate(sites):
        entry = 0x386800 + slot * 64
        dest = 0x388c00 + slot * 12
        code = p.assemble(f"movl %eax,{dest}\nmovl %edx,{dest+4}\nmovl %ebx,{dest+8}\n")
        p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
        p.put(entry, code + b"\xe9" + struct.pack("<i", target - entry - len(code) - 5))
    # 0x41ca5c stores the selection sound. 0x45fe01 clears it after restoration.
    p.put(0x41ca5c, b"\xe8" + struct.pack("<i", 0x386a00 - 0x41ca61))
    p.put(0x386a00, p.assemble("""
        movl %eax,0x4b2704
        pushfl
        cmpw $101,%si
        jne 1f
        movl %eax,0x388c30
    1:  popfl
        ret
    """))
    run += snapshot
    for i in (700, 701):
        if i == 701:
            run += poke(actor, 4, 1) + poke(unit + 30, 1, 1) + poke(actor + 8, 3, 1)
            run += "cld\nmovl $0x388c00,%edi\nmovl $13,%ecx\nxorl %eax,%eax\nrep stosl\n"
        run += poke(0x4b2640, 101, 2) + poke(0x4b274c, 101, 2) + poke(0x4b2658, 1, 1)
        run += poke(actor + 16, 0x1081, 2) + call(0x426ef8, 101 + 2048, 1, 31)
        run += snapshot + poke(0x4c29ec, 1240 + 62*i, 4) + call(0x41fd58, 0x1401) + snapshot
    run += emit(0x388c00, 52) + emit(0x57f1ae, 1) + emit(0x57f1a4, 4) + emit(0x4b2704, 4)
    data = p.run(run + emit(0x57a990, 0x4800), stubs=stubs, modules=modules, timeout=90)
    route = struct.unpack_from("<BII", data, len(data) - 0x4800 - 9)
    assert route == (2, 0x5c81, 0) and zlib.crc32(data[-0x4800:]) == 0xbce587c5, route
    data = data[:-0x4800 - 9]
    selection_sound, = struct.unpack_from("<I", data, len(data) - 4)
    assert selection_sound == 0x80020075, hex(selection_sound)
    data = data[:-4]
    calls = list(struct.iter_unpack("<III", data[-48:]))
    assert calls[0] == (actor, 0, 0x800201ee) and calls[1][:2] == (101, 104), calls
    assert calls[2][0] == 101 and calls[3][:2] == (101, 104), calls
    data, selection = data[:3*87], data[3*87:-48]

    def contact_crc(raw):
        record = bytearray(raw)
        for offset in (49, 81):
            pointer, = struct.unpack_from("<I", raw, offset)
            struct.pack_into("<I", record, offset, bool(pointer))
        return zlib.crc32(record)

    records = [(contact_crc(raw), head, current, dirty, mode, count)
               for raw, head, current, dirty, mode, count in struct.iter_unpack("<244sHHBBI", selection)]
    idle = (0xf43a4649, 0, 0, 0xf0, 0, 6)
    assert records == [idle, (0xc01c617c, 101, 101, 0xf0, 1, 7), idle,
                       (0xe87caefa, 101, 101, 0xf0, 1, 7), (0xb715e6fc, 0, 0, 0xf0, 0, 6)], records
    print("PASS original level 1 subtype 4 contact sound and state on frame 702")
    print("PASS original level 1 selected foreign contact expires on frame 701")
    observed = []
    for count, rows, flags, pending in struct.iter_unpack("<I81sBB", data):
        events = struct.iter_unpack("<HBHHBB", rows[:9*count])
        delays = [e[2] for e in events if e[0] == 682 + 2048 and e[4] == 31]
        observed.append((count, delays, flags, pending))
    assert observed == [(9, [2], 81, 0), (9, [1], 81, 0), (8, [], 65, 0)], observed
    print("PASS original level 1 unit 682 contact expires on frame 662")


def replay_retry(run, p, emit, call, poke, stubs, modules):
    """Frame 447 retries the saved goal, then replaces the discarded waypoint."""
    # Preserve the original stack depth. All four call sites use plain RET.
    for i, (site, callee) in enumerate([(0x42df2c,0x443b78), (0x438418,0x443b78),
                                        (0x484392,0x483470), (0x484897,0x4838e8)]):
        entry = 0x386800 + 256*i
        p.put(site, b"\xe8" + struct.pack("<i",entry-site-5))
        if i < 2:
            capture = """
                movl %eax,0x388c00
                movl %edx,0x388c04
                movl %ebx,0x388c08
                movl %ecx,0x388c0c
            """ + emit(0x388c00,16)
        elif i == 2:
            # The left chain has three nodes. Both right pointers must be null.
            capture = """
                movl %ebx,0x388c00
                movl %ecx,0x388c04
                movl $0x388c08,%edi
                movl $3,%ecx
                cld
            1:  movl %eax,%esi
                movsl
                movsl
                movl (%esi),%eax
                loop 1b
            """ + emit(0x388c00,32)
        else:
            capture = "movl 4(%eax),%eax\nmovl %eax,0x388c00\n" + emit(0x388c00,4)
        p.put(entry, p.assemble("""
            pushfl
            pushal
            cmpl $447,0x542530
            jne 2f
        """ + capture + f"""
        2:  popal
            popfl
            pushl ${callee}
            ret
        """))
    for frame in range(1,468):
        run += poke(0x4c29ec,1240+62*(frame-1),4) + call(0x41fd58,0x1401)
        if frame == 447:
            run += emit(0x612490,8) + emit(0x4ebab4,4)
            run += """
                movl 0x4eba64,%eax
                movl (%eax),%ecx
                movl %ecx,0x388c00
                movl 8(%eax),%eax
                subl 0x4eba68,%eax
                movl %eax,0x388c04
                movl 0x4eba68,%eax
                movl (%eax),%ecx
                movl %ecx,0x388c08
                movl 8(%eax),%ecx
                movl %ecx,0x388c0c
            """ + emit(0x388c00,16)
    run += emit(0x4b3ae4,4) + emit(0x5425c1,9*19)
    data = p.run(run, stubs=stubs, modules=modules, timeout=90)
    assert struct.unpack_from("<25I",data) == (
        105,0x3a0018,0x390018,0x42df78, 105,0x400017,0x3a0018,0x42da38,
        0,0, 0x400017,0, 0x3f0017,100, 0x3e0018,241, 641,2,1,
        0x390018, 0x3f0017,0,0x3a0018,0, 19)
    events = [(actor,kind) for actor,_,_,kind,_ in struct.iter_unpack("<HIBBB",data[100:])]
    assert events == [(2049,15),(2317,15),(2329,15),(105,1),(218,1),(1,1),(2,1),
                      (4,1),(682,1),(2049,31),(2050,31),(2153,31),(2052,31),
                      (2266,31),(2730,31),(2056,31),(2311,31),(8,0),(263,0)], events
    print("PASS original level 1 waypoint retry, one surviving detour and contact events")


def replay_search(run, p, emit, call, poke, stubs, modules):
    """Check 0x441ae8 in the ordinary replay and with the first ring blocked."""
    # 0x440778 takes AX x, DX y, plain RET. The caller's word at
    # ESP+0x1c is at +68 after the return address, PUSHFD and PUSHAD.
    site, entry = 0x441c34, 0x386800
    p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
    p.put(entry, p.assemble("""
        pushfl
        pushal
        cmpl $413,0x542530
        je 1f
        cmpl $446,0x542530
        jne 2f
    1:  movw %ax,0x388c00
        movw %dx,0x388c02
        movw 68(%esp),%ax
        movw %ax,0x388c04
    """ + emit(0x388c00,6) + """
    2:  popal
        popfl
        pushl $0x440778
        ret
    """))
    expected = bytearray()
    for frame in range(1,447):
        run += poke(0x4c29ec,1240+62*(frame-1),4) + call(0x41fd58,0x1401)
        if frame == 413:
            for x,y,n in [(24,64,8),(24,63,8),(24,58,105),(23,58,220)]:
                expected += struct.pack("<3H",x,y,n)
        if 412 <= frame <= 415:
            for n,slot in [(105,40),(220,47)]:
                u = 0x4ea7a0 + 120*slot
                run += call(0x42d344,0x5044a0+124*n) + "movl %eax,0x388c00\n"
                run += emit(0x388c00,4) + emit(u+20,1) + emit(u+37,1)
            expected += struct.pack("<IBBIBB", *[
                (6,7,0,2,0,0), (2,0,32,2,0,32), (0,0,0,0,0,32), (1,0,0,0,0,0)
            ][frame-412])
        if frame in (419,420):
            run += emit(0x54412c+257*3,4)
            expected += struct.pack("<I",2645 if frame == 419 else 5000)
    # Clear columns 24..31 on three rows only after the final ordinary timer.
    run += poke(0x57f1ae,0,1)
    for y in range(62,65):
        run += poke(0x57cd90+24*y+3,0,1)
    run += """
        pushl $65
        movl $24,%ecx
        movl $8,%ebx
        movl $5,%edx
        movl $0x3f0019,%eax
        movl $0x441ae8,%esi
        call *%esi
        movl (%eax),%eax
        movl %eax,0x388c00
    """ + emit(0x388c00,4) + emit(0x57f1a4,4)
    for x,y in [(24,64),(24,63),(24,62),(25,62),(26,62),(26,63),
                (26,64),(25,64),(24,64),(24,63),(24,62),(24,61)]:
        expected += struct.pack("<3H",x,y,8)
    expected += struct.pack("<II",0x3d0018,223)
    data = p.run(run, stubs=stubs, modules=modules, timeout=90)
    assert data == expected, (data.hex(), expected.hex())
    print("PASS original level 1 destination search, queued sprites and frame 420 balance")


def replay_drop(run, p, emit, call, poke, stubs, modules):
    """Follow the deaths of 7, 3 and 219 through the item sprite queue."""
    # 0x444478 takes four registers and seven stack dwords (RET 28).
    # After PUSHAD the first argument is at ESP+36, the kind at ESP+48.
    site, entry = 0x4210f2, 0x386800
    p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
    p.put(entry, p.assemble("""
        pushal
        cmpl $286,0x542530
        jne 1f
        cmpl $6,48(%esp)
        jne 1f
        movl %eax,0x388c00
        movl %edx,0x388c04
        movl %ebx,0x388c08
        movl %ecx,0x388c0c
        leal 36(%esp),%esi
        movl $0x388c10,%edi
        movl $7,%ecx
        rep movsl
    """ + emit(0x388c00,44) + """
    1:  popal
        pushl $0x444478
        ret
    """))
    # Preserve the original return address depth for 0x49a7cc (plain RET).
    site, entry = 0x45c6a9, 0x386900
    p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
    p.put(entry, p.assemble(f"""
        movl ${entry+32},(%esp)
        pushl $0x49a7cc
        ret
    """))
    p.put(entry+32, p.assemble(f"""
        pushfl
        pushal
        cmpl $285,0x542530
        jne 1f
        movl %ebp,0x388c00
        movl %ecx,0x388c04
        movl %eax,0x388c08
    """ + emit(0x388c00,12) + f"""
    1:  popal
        popfl
        pushl ${site+5}
        ret
    """))
    # 0x494d23, group assignment from the category jump table.
    site, entry = 0x494d23, 0x386a00
    p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
    p.put(entry, p.assemble("""
        pushal
        cmpl $349,0x542530
        jne 1f
        movl %eax,0x388c00
        movl %edx,0x388c04
        movl %ebx,0x388c08
    """ + emit(0x388c00,12) + """
    1:  popal
        pushl $0x45bac8
        ret
    """))
    for frame in range(1,350):
        run += poke(0x4c29ec,1240+62*(frame-1),4) + call(0x41fd58,0x1401)
        if frame in (232,240):
            run += emit(0x4eb792,2) + emit(0x4eb7a5,1) + emit(0x50480c,1)
            run += emit(0x504814,1) + emit(0x4eb2f5,1) + emit(0x544495,2)
        if frame == 285:
            run += emit(0x504614,2) + emit(0x504618,4) + emit(0x504622,2)
            run += emit(0x50462d,2) + emit(0x4f8858,2)
    data = p.run(run, stubs=stubs, modules=modules, timeout=90)
    expected = struct.pack("<H4BH",3,2,0,144,0,0) + struct.pack("<H4BH",0,2,2,128,2,0)
    expected += struct.pack("<6I",5,39,8320,218,48,1784)
    expected += struct.pack("<BB5H",5,6,24,70,219,3,0x803)
    expected += struct.pack("<11I",0x800100e2,2,264,552,64,0x3fc,3,6,0x1246,0,0x5425a0)
    expected += struct.pack("<3I",263,5,0)
    assert data == expected, data.hex()
    print("PASS original level 1 dying pursuer, hit rolls, item drop, queued sprite and group order")


def replay_poll(run, p, emit, call, poke, stubs, modules):
    """Observe both objective call sites before and at the first poll."""
    # All four callees use register arguments and plain RET. Keep the
    # stack depth unchanged, including when one wrapped call nests another.
    sites = ((0x41a79f, 0x459d48), (0x41a7df, 0x459d48),
             (0x459daa, 0x45890c), (0x4589ce, 0x4587a8))
    for i, (site, callee) in enumerate(sites):
        entry = 0x386800 + 0x100 * i
        base = 0x388b00 + 16 * i
        p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
        p.put(entry, p.assemble(f"""
            movl %eax,{base}
            movl %edx,{base+4}
            movl ${entry+64},(%esp)
            pushl ${callee}
            ret
        """))
        p.put(entry+64, p.assemble(f"""
            pushfl
            pushal
            movl %eax,{base+8}
            movl ${site},{base+12}
        """ + emit(base,16) + f"""
            popal
            popfl
            pushl ${site+5}
            ret
        """))
    for i in range(160):
        if i == 159:
            run += emit(0x542530,4) + emit(0x4b274e,6)
        run += poke(0x4c29ec,1240+62*i,4) + call(0x41fd58,0x1401)
    run += emit(0x542530,4) + emit(0x4b274e,6)
    # 0x42d344 returns the sprite index for EAX thing, plain RET.
    # The held sprite can be occluded in both indexed pages.
    victim = 0x5044a0 + 124 * 681
    for i in range(159,172):
        if i > 159:
            run += poke(0x4c29ec,1240+62*i,4) + call(0x41fd58,0x1401)
        run += call(0x42d344,victim) + "movl %eax,0x388c00\n" + emit(0x388c00,4) + emit(victim+8,1)
    run += poke(0x4c29ec,11904,4) + call(0x41fd58,0x1401)
    # Frame 173 counters, cell, category head, global and owner neighbors.
    fields = [(0x544190,2), (0x544150,1), (0x4f86d6,2), (0x5441b9,2)]
    fields += [(0x5044a0 + n*124 + offset,2)
               for n,offset in [(680,77),(682,75),(6,61),(682,59),(682,63)]]
    fields += [(victim,124), (0x4ea7a0 + 120*80,120)]
    run += "".join(emit(a,n) for a,n in fields)
    # 0x413a7c pops one mode dword. Tail-call it at the original stack depth.
    entry, site = 0x386c00, 0x422c9d
    p.put(site, b"\xe8" + struct.pack("<i", entry - site - 5))
    p.put(entry, p.assemble("""
        pushal
        movl %eax,0x388c08
        movl %edx,0x388c0c
        movl %ebx,0x388c10
        movl %ecx,0x388c14
        movzwl 20(%esi),%eax
        movl %eax,0x388c04
        movl 36(%esp),%eax
        movl %eax,0x388c18
        movl 0x542530,%eax
        movl %eax,0x388c00
    """ + emit(0x388c00,28) + """
        popal
        pushl $0x413a7c
        ret
    """))
    for i in range(173,220):
        run += poke(0x4c29ec,1240+62*i,4) + call(0x41fd58,0x1401)
    data = p.run(run, stubs=stubs, modules=modules, timeout=90)
    overlays = b"".join(struct.pack("<7I",frame,n,0x80010108,index,189,y,0)
                        for frame in range(176,221)
                        for n,index,y in [(655,2,416),(667,0,464)])
    assert data.endswith(overlays), "overlay calls through frame 220"
    data = data[:-len(overlays)]
    removal = struct.pack("<HB7H",7,1,0xf800,682,682,680,682,6,0) + bytes(244)
    assert data.endswith(removal), "frame 173 removal"
    data = data[:-len(removal)]
    sprites = list(struct.iter_unpack("<IB", data[-65:]))
    assert sprites == [(42,2)] + [(43,i//4) for i in range(12)], sprites
    data = data[:-65]
    assert struct.unpack("<I3H", data[:10]) == (159,0,0,0)
    assert struct.unpack("<I3H", data[-10:]) == (160,0,0,0)
    calls = list(struct.iter_unpack("<4I", data[10:-10]))
    assert len(calls) == 24, calls
    for i in range(8):
        race, mission, poll = calls[3*i:3*i+3]
        result = int(i == 3)
        assert race == (2,i+1,result,0x4589ce), race
        assert (mission[0], *mission[2:]) == (i,result,0x459daa), mission
        site = 0x41a79f if i == 0 else 0x41a7df
        assert (poll[0] & 0xffff, *poll[2:]) == (i+1,result,site), poll
    print("PASS original level 1 first objective poll, eight players, result flags, death sprite, removal and overlays")


def replay_detour(run, p, emit, call, poke, stubs, modules):
    """Check the first indirect route in the unmodified level 1 opening."""
    # Tail jump to 0x47dc00 with the original return address and both
    # stack arguments intact. Its RET 8 removes destination y and mode.
    entry = 0x386800
    p.put(0x444341, b"\xe8" + struct.pack("<i", entry - 0x444346))
    code = p.assemble("""
        movl %eax,0x388b00
        movl %edx,0x388b04
        movl %ebx,0x388b08
        movl %ecx,0x388b0c
        pushl %eax
        movl 8(%esp),%eax
        movl %eax,0x388b10
        movl 12(%esp),%eax
        movl %eax,0x388b14
        popl %eax
        pushfl
        incl 0x388b18
        popfl
    """)
    p.put(entry, code + b"\xe9" + struct.pack("<i", 0x47dc00 - entry - len(code) - 5))
    # 0x443b55 calls the solver with register arguments, plain RET.
    # Sample the pending flags and the victim's sprite before it runs.
    entry = 0x386900
    p.put(0x443b55, b"\xe8" + struct.pack("<i", entry - 0x443b5a))
    code = p.assemble("""
        movl %eax,0x388b40
        movl %edx,0x388b44
        movl %ebx,0x388b48
        movl %ecx,0x388b4c
        pushfl
        pushl %eax
        movzwl 0x5044a2+124*218,%eax
        imul $120,%eax,%eax
        movl 0x4ea7c3(%eax),%eax
        movl %eax,0x388b50
        movzbl 0x5044a8+124*681,%eax
        movl %eax,0x388b54
        movl 0x5e1dc0,%eax
        movl %eax,0x388b58
        popl %eax
        popfl
    """)
    p.put(entry, code + b"\xe9" + struct.pack("<i", 0x483cb4 - entry - len(code) - 5))
    # 0x483470 receives two head/tail pairs in EAX/EDX and EBX/ECX.
    # Copy position/cost pairs, checking both directions of each link.
    entry = 0x386a00
    p.put(0x484392, b"\xe8" + struct.pack("<i", entry - 0x484397))
    code = p.assemble("""
        pushfl
        pushal
        cld
        movl $0x388b60,%edi
        call snapshot_chain
        movl %ebx,%eax
        movl %ecx,%edx
        call snapshot_chain
        popal
        popfl
        pushl $0x483470
        ret
    snapshot_chain:
        pushl %ecx
        movl $3,%ecx
        xorl %ebp,%ebp
    next_node:
        testl %eax,%eax
        jz invalid
        cmpl %ebp,12(%eax)
        jne invalid
        movl %eax,%esi
        movsl
        movsl
        movl %eax,%ebp
        movl 8(%eax),%eax
        loop next_node
        cmpl %ebp,%edx
        jne invalid
        testl %eax,%eax
        jnz invalid
        popl %ecx
        ret
    invalid:
        movl $-1,0x388b60
        popl %ecx
        ret
    """)
    p.put(entry, code)
    # At 0x484897 EAX is the first tail and EDI the second.
    entry = 0x386b00
    p.put(0x484897, b"\xe8" + struct.pack("<i", entry - 0x48489c))
    code = p.assemble("""
        pushl %edx
        movl 4(%eax),%edx
        movl %edx,0x388b90
        movl 4(%edi),%edx
        movl %edx,0x388b94
        popl %edx
    """)
    p.put(entry, code + b"\xe9" + struct.pack("<i", 0x4838e8 - entry - len(code) - 5))
    run += poke(0x388b18,0,4)
    for i in range(153):
        if i == 152:
            run += emit(0x388b18,4)
        run += poke(0x4c29ec,1240+62*i,4) + call(0x41fd58,0x1401)
    run += emit(0x388b00,28) + emit(0x542530,4) + emit(0x5e1dc0,4)
    # Capture both waypoint payloads. Check the head, tail and null
    # terminator in the guest so host references contain no pointers.
    run += """
        movzwl 0x5044a2+124*218,%eax
        imul $120,%eax,%eax
        movl 0x4ea7a4(%eax),%esi
        testl %esi,%esi
        jz bad_route
        movl $0x388b20,%edi
        cld
        movsl
        movsl
        movl (%esi),%esi
        testl %esi,%esi
        jz bad_route
        cmpl 0x4ea7a8(%eax),%esi
        jne bad_route
        movsl
        movsl
        cmpl $0,(%esi)
        je done_route
    bad_route:
        movl $-1,0x388b20
    done_route:
    """ + emit(0x388b20,16)
    run += emit(0x388b40,28) + emit(0x388b60,56) + emit(0x612490,8)
    data = p.run(run, stubs=stubs, modules=modules, timeout=90)
    chains = struct.unpack("<16I", data[-64:])
    assert chains[:6] == (0x470018,0,0x460017,141,0x450018,282), chains
    assert chains[6:12] == (0x470018,0,0x460019,141,0x450018,282), chains
    assert chains[12:] == (841,923,2,1), chains
    data = data[:-64]
    solver = struct.unpack("<7I", data[-28:])
    assert solver == (218,0x4a0017,0x420018,0x42da38,0x2400,1,0), solver
    data = data[:-28]
    words = struct.unpack("<14I", data)
    assert words[:8] == (0,218,23,74,24,66,0,1), words
    assert words[8:] == (153,0,0x460017,0,0x420018,0), words
    print("PASS original level 1 frame 153 queued route and waypoints")


def replay_live(run, p, flip_count, front, back, startup, emit, call, poke, stubs, modules, generate, blocked, radius, queued):
    # Leave the timer, AI, world update and presentation in WW.EXE.
    fields = [(flip_count,4), (0x388a00,4), (0x542530,4), (0x4b2744,4),
              (0x5044a0,2048*124), (0x4ea7a0,255*120), (0x544122,12*257),
              (0x580a80,13*0x7628), (0x4f1f28,0x12000), (0x57a990,0x4800),
              (0x545190,0x480), (0x556410,0x480), (0x4c2de8,0x1400),
              (0x4b3ae4,4), (0x5425b8,0x1a5e), (startup["MINIMAP"],0x3000)]
    fields += [(0x4e9800,100*40), (0x503f28,200*7)]
    capture = "movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,0x388a00\n"
    # Keep the two tables with heap addresses raw for normalization below.
    capture += "".join(emit(a,n) for a,n in fields[:6])
    capture += "pushal\n"
    for address, size in fields[6:]:
        capture += f"movl ${address},%esi\nmovl ${size},%ecx\ncall checksum\n"
    for surface in (front,back):
        capture += f"movl {surface+4},%esi\nmovl $307200,%ecx\ncall checksum\n"
    # Prefix each variable-length capture with its size.
    capture += """
        movl $0x398000,%edi
        call snapshot
        movl %edi,0x388a60
        subl $0x398000,0x388a60
        movw $0xe9,%dx
        movl $0x388a60,%esi
        movl $4,%ecx
        rep outsb
        movl $0x398000,%esi
        movl 0x388a60,%ecx
        rep outsb
        popal
        ret
    snapshot:
    """
    code = p.assemble(capture + heap_capture() + checksum_routine(p))
    assert len(code) <= 0x800
    p.put(0x386000, code)
    ordinary = not blocked and not radius and not queued
    limit = blocked in ("limit", "moving")
    surviving = blocked == "surviving"
    impact = surviving or blocked == "fixed"
    fixed = impact or blocked == "removed"
    if impact:
        # Record the actual sound request at both type 5 call sites.
        for site in (0x45ad14, 0x45ad3f):
            p.put(site, bytes([0xe8]) + struct.pack("<i", 0x386900 - site - 5))
        p.put(0x386900, p.assemble("""
            movl %eax,0x388bc0
            movl %edx,0x388bc4
            movl %ebx,0x388bc8
            pushl $0x47c264
            ret
        """))
    enclosed = fixed or blocked in ("enclosed", "sealed")
    successive = blocked == "successive"
    health = blocked in ("health", "selected")
    leaving = blocked == "exit"
    perimeter = leaving or blocked == "perimeter"
    if perimeter:
        # 0x439391 passes AX member and EDX argument chain to action 8.
        p.jump(0x439391, 0x386e00)
        p.put(0x386e00, p.assemble("""
            pushal
            movl %edx,%ebx
            movl %esp,%esi
            addl $16,%esi
            movw $0xe9,%dx
            movl $4,%ecx
            rep outsb
            addl $8,%esi
            movl $4,%ecx
            rep outsb
        1:
            movl %ebx,%esi
            movl $4,%ecx
            rep outsb
            movl 8(%ebx),%ebx
            testl %ebx,%ebx
            jnz 1b
            popal
            pushl $0x439398
            jmp *0x4b6e44(,%ebx,4)
        """))
    retry = blocked in ("direct", "detour")
    slow = blocked == "slow"
    frames = {"direct":155, "detour":155, "slow":28, "fast":24}.get(blocked, FRAMES)
    if radius or queued or successive or perimeter:
        frames = 41 if radius else 42
    if enclosed or limit:
        frames = 46 if impact else 42
    first = 39 if enclosed or limit else frames - 2 if retry or radius or queued or successive or perimeter else 0
    if health:
        first, frames = 1, 4
    run += poke(0x388b8c,0,4)
    for i in range(frames):
        if limit and i == 39:
            bottom = 76 if blocked == "limit" else 78
            for y in range(5, bottom + 1):
                for x in range(4, 89):
                    if x in (4, 88) or y in (5, bottom):
                        cell = 0x4f1f28 + 2*(192*y + x)
                        run += f"andw $2047,{cell}\norw $0xe000,{cell}\n"
            # Only invalidate the crossing in the direct scan's pass map.
            run += call(0x416098, 24 + (bottom << 16))
        if enclosed and i == 39:
            center = 63 if blocked == "sealed" else 81
            for y in range(center - 1, center + 2):
                for x in range(23, 26):
                    if (x, y) != (24, center):
                        cell = 0x4f1f28 + 2*(192*y + x)
                        run += f"andw $2047,{cell}\norw $0xe000,{cell}\n"
                        run += call(0x416098, x + (y << 16))
            if fixed:
                run += poke(0x5044a0 + 124*2047, 0x501, 2)
                if surviving:
                    run += poke(0x5044a0 + 124*2047 + 25, 100, 2)
                run += poke(0x5044a0 + 124*2047 + 4, 24 + (80 << 16), 4)
                run += poke(0x4f1f28 + 2*(192*80 + 24), 0xe7ff, 2)
        if blocked == "removed" and i == 40:
            run += poke(0x4f1f28 + 2*(192*80 + 24), 0x800, 2)
            run += call(0x416098, 24 + (80 << 16))
        if health and i == 1:
            run += poke(0x4ea7a0 + 120*37 + 16, 20, 2)
            if blocked == "selected":
                run += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
        if leaving and i == 40:
            run += """
                movl $102,%eax
                movl $124,%edx
                movl $151,%ebx
                movl $0x4253ec,%esi
                call *%esi
                movl $102,%eax
                movl $64,%edx
                movl $190,%ebx
                movl $0x425210,%esi
                call *%esi
            """
            run += poke(0x5044a4 + 124*102, 64 + (190<<16), 4)
        if perimeter and not leaving and i >= 40:
            # Move an unlisted owner-4 unit across the two rows of the exit strip.
            t = 0x5044a0 + 124*2047
            run += poke(t+1, 2, 1) + poke(t+24, 4, 1) + poke(t+4, 64 + ((150+i)<<16), 4)
            run += poke(0x4f1f28 + 2*(192*190 + 64), 0xfff if i == 40 else 0x800, 2)
            if i == 41:
                run += poke(0x4f1f28 + 2*(192*191 + 64), 0xfff, 2)
        if (queued or successive) and i == 40:
            # Force a destination refresh while retaining unit 7's existing route.
            run += poke(0x4ea7a0 + 120*34 + 84, 0, 4)
            run += poke(0x57cd90 + 24*72 + 3, 0, 1)
            if successive:
                for y in (76, 72):
                    run += poke(0x4f1f28 + 2*(192*y + 24), 0xe000, 2)
        if radius and i == 39:
            run += f"orb $16,{0x5044a0 + 124*7 + 16}\n"
            run += poke(0x4b3c45 + 32*33, radius, 1)
        if retry and i in (153,154):
            cell = 0x4f1f28 + 2*(192*73+23)
            if i == 153:
                t = 0x5044a0 + 124*2047
                run += poke(t+1,2,1) + poke(t+2,254,2) + poke(t+4,23+(73<<16),4)
                run += f"orw $0x7ff,{cell}\n"
                if blocked == "direct":
                    run += """
                        movzwl 0x5044a2+124*218,%eax
                        imul $120,%eax
                        movl 0x4ea7a8(%eax),%eax
                        movl $0x480018,(%eax)
                    """
            else:
                run += f"andw $0xf800,{cell}\n"
        if blocked in ("fast","slow") and i in (6,7):
            # The next step of thing 219 is (24,83). Only expose the
            # synthetic moving unit to the cell chain for one tick.
            cell = 0x4f1f28 + 2*(192*83+24)
            if i == 6:
                t = 0x5044a0 + 124*2047
                run += poke(t+1,2,1) + poke(t+2,254,2) + poke(t+4,24+(83<<16),4)
                run += poke(t+16,2,1) + poke(0x4ea7a0+120*254+29,7 if slow else 10,1)
                run += f"orw $0x7ff,{cell}\n"
            else:
                run += f"andw $0xf800,{cell}\n"
        run += poke(0x4c29ec,1240+62*i,4) + call(0x41fd58,0x1401)
        if limit and i == 39:
            run += emit(0x612490,4) + emit(0x6124a0,1)
        if fixed and i >= 39:
            u = 0x4ea7a0 + 120*34
            t = 0x5044a0 + 124*7
            run += (emit(0x6124a0,1) + emit(u+84,4) + emit(u+97,23) + emit(u+2,2) +
                    emit(u+21,1) + emit(u+35,4) + emit(t+16,8) + emit(t+25,2))
            if impact:
                if i == 43:
                    run += emit(0x388bc0, 12)
                run += emit(0x5044a0 + 124*2047, 124) + emit(0x4f1f28 + 2*15384, 2)
        if retry and i in (152,153):
            # Compare node identity across the retry without storing guest addresses.
            run += """
                movzwl 0x5044a2+124*218,%eax
                imul $120,%eax
                movl 0x4ea7a4(%eax),%edx
                movl %edx,0x388b00
                movl 0x4ea7a8(%eax),%edx
                movl %edx,0x388b04
            """ + emit(0x388b00,8)
        if health and i >= first:
            run += emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b2704, 4)
        if i >= first:
            run += call(0x386000)
        if ordinary and i + 1 == IMPACT_FRAME:
            run += emit(0x388b70,28) + emit(0x388b90,40) + emit(0x5e0ad0,4) + emit(0x4b6d84,1)
        if ordinary and i == 151:
            run += emit(0x388bc0,12)
        if ordinary and i + 1 == SECOND_ORDER:
            run += emit(0x388b00,72) + emit(0x388bb8,1)
        if ordinary and i + 1 == PURSUIT_FRAME:
            run += emit(0x388b00,96) + emit(0x57f1a4,4)
        if ordinary and i + 1 == COUNT_FRAME:
            run += emit(0x388b60,12) + emit(0x4b6560,13*4)
        if ordinary and i + 1 == SIGHT_FRAME:
            # 0x45cb6c accepts position pointers in EAX/EDX, actor and target
            # in BX/CX. Sweep endpoints after frame 74, before the first in-range event.
            run += """
                movl $0x10001,0x388c00
            sight:
                movl $0x388c00,%edx
                movl $219,%ebx
                movl $681,%ecx
                movl $(0x5044a4+124*219),%eax
                movl $0x45cb6c,%esi
                call *%esi
                outb %al,$0xe9
                incw 0x388c00
                cmpw $96,0x388c00
                jb sight
                movw $1,0x388c00
                incw 0x388c02
                cmpw $96,0x388c02
                jb sight
            """
    if ordinary:
        capture_order(p)
    data = p.run(run, stubs=stubs, modules=modules, timeout=420)
    sums = struct.Struct(f"<{len(fields)-6+2}I")
    stride = sum(n for _,n in fields[:6]) + sums.size
    pos = 0
    variant = f" --blocked {blocked}" if blocked else ""
    if limit:
        assert struct.unpack_from("<IB", data) == (513, 4 if blocked == "moving" else 1)
        pos += 5
    if retry:
        old_head, old_tail, head, tail = struct.unpack_from("<4I", data)
        assert old_head and old_tail and old_head != old_tail
        if blocked == "direct":
            assert head == tail == old_tail
        else:
            assert head and tail and head != tail and tail != old_tail
        pos += 16
    if queued:
        variant = " --queued-turn"
    if radius:
        variant = f" --pursuit-radius {radius}"
    rows = [f"// Generated by checks/ww1/check-live-loop.py{variant} --generate"]
    for i in range(first, frames):
        if health:
            selected = int(blocked == "selected")
            assert struct.unpack_from("<HHI", data, pos) == (selected, selected, 0)
            pos += 8
        if perimeter and (not leaving or i == 40):
            for member in (101, 102, 103, 104, 106, 107, 266, 283, 673, 674, 675, 676, 680):
                assert struct.unpack_from("<5I", data, pos) == (8, member, 102 if leaving else 2047, 64, 150+i)
                pos += 20
        if fixed:
            order = struct.Struct("<BHHIIBHIIIHBIIIH")
            expected = (2, 24, 63 if i == 39 else 80, 11, 15384, 0, 0, 0, 0, 11927,
                        0 if i == 39 else 2047, int(i != 39), 9216, 0x80000080,
                        1 if i == 39 else 2, 0 if i == 39 else 15384)
            if blocked == "removed" and i >= 40:
                expected = (2, 23, 62, 0, 0, 0, 0, 0, 0, 11927, 0, 0, 9216, 0x80000082, 0, 0)
            if blocked == "fixed" and i >= 43:
                expected = (1, 23, 62, 0, 0, 0, 0, 0, 0, 11927, 0, 0, 9216, 0x80081090, 2, 15384)
            if surviving and i >= 43:
                flags = 0x80001090 if i == 43 else 0x800010d0
                expected = expected[:13] + (flags, 2, 15384)
            assert order.unpack_from(data, pos) == expected, (i, order.unpack_from(data, pos))
            pos += order.size
            if impact:
                if i == 43:
                    resource = 0x800201e0 if surviving else 0x800201e3
                    assert struct.unpack_from("<III", data, pos) == (0x5044a0 + 124*2047, 0, resource)
                    pos += 12
                destroyed = i >= 43 and not surviving
                obstacle = bytearray(124)
                if not destroyed:
                    struct.pack_into("<BBHHH", obstacle, 0, 1, 5, 0, 24, 80)
                if surviving:
                    struct.pack_into("<H", obstacle, 25, 100 if i < 43 else 84)
                    if i >= 43:
                        obstacle[17] = 16
                assert data[pos:pos+124] == obstacle, (i, data[pos:pos+124].hex())
                assert struct.unpack_from("<H", data, pos+124)[0] == (0xe000 if destroyed else 0xe7ff), i
                pos += 126
        assert len(data) >= pos + stride + 4
        flips,seed,frame,deadline = struct.unpack_from("<4I", data, pos)
        assert flips == i+2 and frame == i+1, (i,flips,frame)
        values = [seed,frame,deadline]
        pos += 16
        for base,size in fields[4:6]:
            block = bytearray(data[pos:pos+size])
            pos += size
            if leaving and base == 0x5044a0:
                assert block[124*102:124*103] == bytes(124)
            if leaving and base == 0x4ea7a0:
                # EBP still points at the old unit when 0x439d29 clamps speed.
                assert block[120*37:120*38] == bytes(89) + bytes([4]) + bytes(30)
            # Normalize heap addresses while keeping presence and route aliasing.
            if base == 0x5044a0:
                for field in (0x31,0x51):
                    for j in range(field,size,124):
                        struct.pack_into("<I",block,j,bool(struct.unpack_from("<I",block,j)[0]))
            if base == 0x4ea7a0:
                for j in range(4,size,120):
                    head,tail = struct.unpack_from("<II",block,j)
                    struct.pack_into("<II",block,j,bool(head),0 if not tail else 1 if tail == head else 2)
            values.append(zlib.crc32(block))
        values.extend(sums.unpack_from(data, pos))
        pos += sums.size
        length, = struct.unpack_from("<I", data, pos)
        pos += 4
        assert 0 < length <= 0x8000 and pos + length <= len(data)
        values.append(zlib.crc32(data[pos:pos+length]))
        pos += length
        rows.append("    {" + ", ".join(map(hex,values)) + "},")
        if ordinary and i + 1 == PURSUIT_FRAME:
            order = struct.unpack_from("<20I", data, pos)
            assert order[0] and order[1] and not order[2]
            assert order[18] == 0x5044a0 + 124 * order[19]
            route = struct.unpack_from("<5I", data, pos+80)
            assert route[0] == order[19] and route[3] == 0x42da38
            pos += 100
        if ordinary and i + 1 == COUNT_FRAME:
            count = struct.unpack_from("<16I", data, pos)
            assert 1 <= count[0] <= 12 and count[1] == 1
            pos += 64
        if ordinary and i + 1 == SIGHT_FRAME:
            sight = data[pos:pos+95**2]
            assert len(sight) == 95**2 and set(sight) == {0, 1}
            pos += len(sight)
        if ordinary and i + 1 == IMPACT_FRAME:
            sound = struct.unpack_from("<18IB", data, pos)
            assert sound[0] == 0x5044a0 + 124 * sound[4] and sound[2]
            pos += 73
        if ordinary and i == 151:
            death = struct.unpack_from("<3I", data, pos)
            pos += 12
        if ordinary and i + 1 == SECOND_ORDER:
            second = struct.unpack_from("<18IB", data, pos)
            assert second[0] == 218 and second[9:11] == (88, 0), second
            pos += 73
    if ordinary:
        for record in (order, route, count, (zlib.crc32(sight), sum(sight)), sound, second, death):
            rows.append("    {" + ", ".join(map(hex,record)) + "},")
    assert len(data) == pos
    output = "\n".join(rows)+"\n"
    if generate:
        generate.write_text(output)
    else:
        name = {None:"live_refs.inc", "fast":"blocked_refs.inc", "slow":"slow_refs.inc",
                "direct":"retry_direct_refs.inc", "detour":"retry_detour_refs.inc",
                "health":"health_refs.inc", "selected":"selected_refs.inc",
                "exit":"exit_refs.inc", "perimeter":"perimeter_refs.inc", "successive":"successive_refs.inc", "enclosed":"enclosed_refs.inc",
                "sealed":"sealed_refs.inc", "limit":"limit_refs.inc", "moving":"moving_refs.inc",
                "fixed":"fixed_refs.inc", "removed":"removed_refs.inc", "surviving":"surviving_refs.inc"}[blocked]
        if queued:
            name = "queued_turn_refs.inc"
        if radius:
            name = f"pursuit_{radius}_refs.inc"
        assert output == Path(__file__).resolve().parents[2].joinpath("source/ww1/core", name).read_text()
    if queued:
        print("PASS original level 1 queued turn")
        return
    if radius:
        print(f"PASS original level 1 pursuit radius {radius}")
        return
    print("PASS original blocked walk" if blocked else "PASS original level 1 through pursuit and response")



def campaign():
    """Mode 5, no tips or orders, through the appearance of ownerless thing 292."""
    dispatch = runpy.run_path(str(Path(__file__).with_name("check-trigger-dispatch.py")))
    loaded, emit = dispatch["loaded"], dispatch["emit"]
    level = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == 1)
    timer = loaded["timer_tick"]()
    mode = dispatch["poke"](0x4b6e84, 5, 4)
    crc, output = loaded["install_crc"]()
    setup = mode + f"""
        movl $14130,0x388fe8
    campaign_timer:
        {timer}
        movl 0x61de10,%eax
        movl 12(%eax),%eax
        movl %eax,0x387000
        {emit(0x542530, 4)}
        {emit(0x387000, 4)}
    """
    for address, size in ((0x57a990, 0x4800), (0x4f1f28, 0x12000), (0x545190, 0x480), (0x5425b8, 0x1a5e)):
        setup += f"""
            movl $-1,%eax
            movl ${address},%esi
            movl ${size},%ecx
            movl ${crc},%ebx
            call *%ebx
            {output}
        """
    setup += "decl 0x388fe8\njnz campaign_timer\n"
    raw = loaded["original"](0, scenario=level, ground_click=False, reset_visibility=True,
                             after_click=setup, timeout=360, memory_mb=128)
    assert zlib.crc32(raw[:14130 * 24]) == 0x4b394681
    # Present five frames around the minimap change. Capture AL at
    # the draw call before the timer advances the animation phase.
    thing = 0x5044a0 + 124 * 292
    setup = mode + f"""
    before_appearance:
        {timer}
        cmpl $14125,0x542530
        jb before_appearance
    """
    probe = dispatch["probe"]
    site, wrapper = 0x4206ba, 0x38b000
    original = probe.get(site, 5)
    probe.put(wrapper, probe.assemble(f"""
        cmpl ${thing},%eax
        je 1f
        pushl $0x42d344
        ret
    1:  movl $0x42d344,0x387004
        call *0x387004
        movb %al,0x387000
        ret
    """))
    probe.put(site, b"\xe8" + struct.pack("<i", wrapper - site - 5))
    after = "movb $255,0x387000\n" + timer + emit(0x542530, 4) + emit(0x387000, 1)
    after += emit(loaded["PRESENTED_PIXELS"], 307200)
    try:
        raw = loaded["original"](0, render="sequence", scenario=level, ground_click=False, reset_visibility=True,
                                 after_click=setup, after_presentation=after * 5, timeout=360)
    finally:
        probe.put(site, original)
    for i in range(5):
        at = 307205 * i
        frame, sprite = struct.unpack_from("<IB", raw, at)
        assert frame == 14126 + i
        if i == 2:
            assert sprite == 4
        rows = (at + 5 + 640 * y + 530 for y in range(136, 232))
        minimap = b"".join(raw[row:row + 96] for row in rows)
        assert zlib.crc32(minimap) == (0xfbe4830d if i < 2 else 0xd9484a1c)
    print("PASS original level 1 mode 5 through timer 14130, sprite and minimap")


if __name__ == "__main__":
    if sys.argv[1:] == ["--campaign"]:
        campaign()
        raise SystemExit(0)
    sys.argv.insert(1, "--live-loop")
    runpy.run_path(str(Path(__file__).with_name("check-game-entry.py")))
