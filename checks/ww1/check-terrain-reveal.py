#!/usr/bin/env python3
"""Draw WW.EXE terrain before and after a reveal with synthetic and installed tiles."""
from pathlib import Path
import runpy
import struct
import zlib


helpers = runpy.run_path(str(Path(__file__).with_name("check-visibility-reference.py")))
probe, emit, call = (helpers[name] for name in ("probe", "emit", "call"))

SCREEN = 0x3e0000
SCREEN_PIXELS = 0x300000
WIDTH, HEIGHT = 640, 480


def install_screen(screen=SCREEN, *, variable_pitch=False):
    advance = "movl 36(%esp),%ecx\naddl 8(%ecx),%edi" if variable_pitch else f"addl ${WIDTH},%edi"
    vtable = screen + 0x100
    blt_fast, get_key = screen + 0x200, screen + 0x300
    probe.put(screen, struct.pack("<3I", vtable, SCREEN_PIXELS, WIDTH))
    probe.put(vtable + 0x40, struct.pack("<I", get_key))
    probe.put(get_key, probe.assemble("""
        movl 12(%esp),%eax
        movl $0,(%eax)
        movl $0,4(%eax)
        xorl %eax,%eax
        ret $12
    """))
    # BltFast receives the already clipped source rectangle and destination x/y.
    # The stand-in copies palette indices and treats index zero as the source key.
    probe.put(vtable + 0x1c, struct.pack("<I", blt_fast))
    probe.put(blt_fast, probe.assemble(f"""
        pushal
        movl 36(%esp),%edi
        movl 44(%esp),%eax
        imull 8(%edi),%eax
        addl 40(%esp),%eax
        addl 4(%edi),%eax
        movl %eax,%edi
        movl 48(%esp),%esi
        movl 52(%esp),%ebp
        movl 8(%esi),%edx
        movl 4(%ebp),%eax
        imull %edx,%eax
        addl 0(%ebp),%eax
        addl 4(%esi),%eax
        movl %eax,%esi
        movl 8(%ebp),%ebx
        subl 0(%ebp),%ebx
        movl 12(%ebp),%eax
        subl 4(%ebp),%eax
        subl %ebx,%edx
    1:
        movl %ebx,%ecx
        testb $1,56(%esp)
        jnz 2f
        rep movsb
        jmp 4f
    2:
        pushl %eax
    3:
        lodsb
        testb %al,%al
        jz 5f
        movb %al,(%edi)
    5:
        incl %edi
        loop 3b
        popl %eax
    4:
        addl %edx,%esi
        {advance}
        subl %ebx,%edi
        decl %eax
        jnz 1b
        popal
        xorl %eax,%eax
        ret $24
    """))
    probe.put(SCREEN_PIXELS, b"\xa5" * (WIDTH * HEIGHT))
    return vtable


def install_tiles():
    vtable = install_screen()
    probe.put(0x542528, struct.pack("<I", SCREEN))
    archive, index = SCREEN + 0x400, SCREEN + 0x800
    base, overlay, transparent = SCREEN + 0x10, SCREEN + 0x20, SCREEN + 0x30
    base_pixels, overlay_pixels, transparent_pixels = (
        SCREEN + 0x1000, SCREEN + 0x2000, SCREEN + 0x2400,
    )
    probe.put(base, struct.pack("<3I", vtable, base_pixels, 48))
    probe.put(base_pixels, b"\x31" * (48 * 48))
    probe.put(overlay, struct.pack("<3I", vtable, overlay_pixels, 24))
    probe.put(overlay_pixels, b"\x72" * (24 * 24))
    probe.put(transparent, struct.pack("<3I", vtable, transparent_pixels, 24))
    probe.put(transparent_pixels, bytes(24 * 24))
    # Initialize resource lookup and its cached frame surfaces. Frame 0 of
    # the overlay is transparent, so selecting frame 2 is visible in the dump.
    probe.put(0x4c2a14, struct.pack("<2I", archive, index))
    probe.put(index + 12, struct.pack("<2I", 0, 0x100))
    for entry, size, x, y, frames in ((archive, 48, 0, 0, 1), (archive + 0x100, 24, 115, 88, 3)):
        probe.put(entry + 8, struct.pack("<I", 0x40))
        probe.put(entry + 0x18, struct.pack("<H", frames))
        probe.put(entry + 0x1c, bytes(frames * 4))
        probe.put(entry + 0x48, struct.pack("<4H", x, y, size, size))
    base_cache, overlay_cache = SCREEN + 0x900, SCREEN + 0x920
    base_frames, overlay_frames = SCREEN + 0x960, SCREEN + 0x970
    probe.put(base_cache, struct.pack("<IIIH", 0x80010003, base_frames, overlay_cache, 1))
    probe.put(overlay_cache, struct.pack("<IIIH", 0x80010004, overlay_frames, 0, 3))
    probe.put(base_frames, struct.pack("<I", base))
    probe.put(overlay_frames, struct.pack("<3I", transparent, transparent, overlay))
    probe.put(0x4c2940, struct.pack("<I", base_cache))
    probe.put(0x4b2768, struct.pack("<I", 0x80010004))


def check_reveal():
    install_tiles()
    helpers["install_minimap"](trace=False)
    probe.put(0x54252c, struct.pack("<I", helpers["SURFACE"]))
    probe.put(0x5440e2, bytes([4, 30, 8, 60]))
    probe.put(0x4b2677, bytes(1))
    probe.put(0x4d5b78, b"\x00\x80" * (96 * 96))
    probe.put(0x4da4e0, bytes(1))
    probe.put(helpers["THING_MAP"], bytes(0x12000))
    probe.put(helpers["EXPLORED"], bytes(helpers["SIZE"]))
    probe.put(helpers["FOG"], b"\xff" * helpers["SIZE"])
    probe.put(helpers["CELL_CACHE"], bytes(500 * 4))
    cell = helpers["THING_MAP"] + 2 * (10 * 192 + 64)
    probe.put(cell, struct.pack("<3H", 0x1000, 0, 0x1000))
    clip = (4, 520, 7, 460)
    probe.put(0x4c2120, struct.pack("<4I", *clip))
    fog_word = helpers["FOG"] + 5 * 12 + 4
    snapshot = emit(SCREEN_PIXELS, WIDTH * HEIGHT) + emit(cell, 6) + emit(0x4c2120, 16) + emit(fog_word, 4)
    draw = call(0x41913c, 1)
    reveal = call(0x42a578, 5, 32, 32)
    actual = probe.run(draw + snapshot + reveal + snapshot + draw + snapshot, timeout=10)

    layout = struct.Struct(f"<{WIDTH * HEIGHT}s3H5I")
    if len(actual) != 3 * layout.size:
        raise SystemExit(f"FAIL terrain reveal: expected three frames, got {len(actual)} bytes")
    expected = bytearray(b"\xa5" * (WIDTH * HEIGHT))
    for y in range(453):
        expected[y * WIDTH:y * WIDTH + 518] = b"\x31" * 518
    phases = (
        ("before reveal", (), 0x1000, 0xffffffff),
        ("clipped redraw", ((84, 88),), 0x2000, 0x7fffffff),
        ("full redraw", ((64, 88), (112, 136)), 0x2000, 0x7fffffff),
    )
    for (label, spans, ground, fog), (pixels, *state) in zip(phases, layout.iter_unpack(actual)):
        for left, right in spans:
            for y in range(48, 72):
                expected[y * WIDTH + left:y * WIDTH + right] = b"\x72" * (right - left)
        if tuple(state) != (ground, 0, 0x1000, *clip, fog):
            raise SystemExit(f"FAIL terrain reveal {label}: ground, clip or fog state {state}")
        if pixels != expected:
            i = next(i for i, (found, want) in enumerate(zip(pixels, expected)) if found != want)
            raise SystemExit(f"FAIL terrain reveal {label} at ({i % WIDTH}, {i // WIDTH}): "
                             f"expected {expected[i]:#04x}, observed {pixels[i]:#04x}")
    print("PASS original terrain pixels before reveal, after clipped redraw and after full redraw")


def install_tile_decoder(screen=SCREEN, *, variable_pitch=False):
    vtable = install_screen(screen, variable_pitch=variable_pitch)
    direct_draw = screen + 0x500
    create, lock, unlock = screen + 0x700, screen + 0x800, screen + 0x850
    probe.put(direct_draw, struct.pack("<I", direct_draw + 0x10))
    probe.put(direct_draw + 0x10 + 0x18, struct.pack("<I", create))
    probe.put(vtable + 0x64, struct.pack("<I", lock))
    probe.put(vtable + 0x80, struct.pack("<I", unlock))
    # CreateSurface allocates a descriptor plus a tightly pitched pixel buffer.
    # The original 0x412dc8 fills it through Lock/Unlock.
    probe.put(create, probe.assemble(f"""
        pushl %ebx
        pushl %esi
        movl 16(%esp),%edx
        movl 12(%edx),%esi
        movl %esi,%eax
        imull 8(%edx),%eax
        addl $12,%eax
        movl $0x41056c,%ebx
        call *%ebx
        movl ${vtable},(%eax)
        leal 12(%eax),%edx
        movl %edx,4(%eax)
        movl %esi,8(%eax)
        movl 20(%esp),%edx
        movl %eax,(%edx)
        popl %esi
        popl %ebx
        xorl %eax,%eax
        ret $16
    """))
    probe.put(lock, probe.assemble("""
        movl 4(%esp),%edx
        movl 12(%esp),%eax
        movl 8(%edx),%ecx
        movl %ecx,0x10(%eax)
        movl 4(%edx),%ecx
        movl %ecx,0x24(%eax)
        xorl %eax,%eax
        ret $20
    """))
    probe.put(unlock, probe.assemble("xorl %eax,%eax\nret $8"))
    return direct_draw


def install_mirror_blt(screen):
    """Serve the foreground's equal-size, horizontally mirrored Blt calls."""
    vtable, blt = screen + 0x100, screen + 0x900
    probe.put(vtable + 0x14, struct.pack("<I", blt))
    probe.put(blt, probe.assemble(f"""
        pushal
        movl 52(%esp),%eax
        andl $~0x8000,%eax
        cmpl $0x1000800,%eax
        jne 5f
        movl 56(%esp),%eax
        cmpl $2,4(%eax)
        jne 5f
        movl 36(%esp),%edi
        movl 40(%esp),%ebp
        movl 8(%edi),%eax
        imull 4(%ebp),%eax
        addl (%ebp),%eax
        addl 4(%edi),%eax
        movl %eax,%edi
        movl 44(%esp),%esi
        movl 48(%esp),%ebp
        movl 8(%esi),%edx
        movl 4(%ebp),%eax
        imull %edx,%eax
        addl 8(%ebp),%eax
        decl %eax
        addl 4(%esi),%eax
        movl %eax,%esi
        movl 8(%ebp),%ebx
        subl (%ebp),%ebx
        jle 5f
        movl 12(%ebp),%eax
        subl 4(%ebp),%eax
        jle 5f
        movl 40(%esp),%ebp
        movl 8(%ebp),%ecx
        subl (%ebp),%ecx
        cmpl %ecx,%ebx
        jne 5f
        movl 12(%ebp),%ecx
        subl 4(%ebp),%ecx
        cmpl %ecx,%eax
        jne 5f
        movl %eax,%ebp
        addl %ebx,%edx
    1:
        movl %ebx,%ecx
    2:
        movb (%esi),%al
        decl %esi
        testb %al,%al
        jnz 3f
        testl $0x8000,52(%esp)
        jnz 4f
    3:
        movb %al,(%edi)
    4:
        incl %edi
        loop 2b
        addl %edx,%esi
        addl ${WIDTH},%edi
        subl %ebx,%edi
        decl %ebp
        jnz 1b
        popal
        xorl %eax,%eax
        ret $24
    5:
        movl $5,%eax
        outl %eax,$0xf4
        hlt
    """))


def install_color_fill_blt(screen):
    """Handle the HUD's solid rectangles and forward other calls to the mirror shim."""
    vtable, mirror, fill = screen + 0x100, screen + 0x900, screen + 0xb00
    probe.put(vtable + 0x14, struct.pack("<I", fill))
    probe.put(fill, probe.assemble(f"""
        cmpl $0x1000400,20(%esp)
        je 1f
        movl ${mirror},%eax
        jmp *%eax
    1:
        pushal
        movl 36(%esp),%edi
        movl 40(%esp),%ebp
        movl 8(%edi),%edx
        movl 4(%ebp),%eax
        imull %edx,%eax
        addl (%ebp),%eax
        addl 4(%edi),%eax
        movl %eax,%edi
        movl 8(%ebp),%ebx
        subl (%ebp),%ebx
        jle 3f
        movl 12(%ebp),%esi
        subl 4(%ebp),%esi
        jle 3f
        subl %ebx,%edx
        movl 56(%esp),%eax
        movl 0x50(%eax),%eax
    2:
        movl %ebx,%ecx
        rep stosb
        addl %edx,%edi
        decl %esi
        jnz 2b
    3:
        popal
        xorl %eax,%eax
        ret $24
    """))


def bind_second_module():
    """Bind archive slot 1 to the next module and its resource table at +4."""
    return f"""
        movl {probe.MBI},%eax
        movl 24(%eax),%eax
        movl 16(%eax),%eax
        movl %eax,0x4c2a14
        addl $4,%eax
        movl %eax,0x4c2a18
    """


def check_loaded_reveal():
    direct_draw = install_tile_decoder()
    probe.put(0x4c2b28, struct.pack("<I", direct_draw))
    probe.put(0x542528, struct.pack("<I", SCREEN))
    helpers["install_minimap"](trace=False)
    probe.put(0x54252c, struct.pack("<I", helpers["SURFACE"]))
    probe.put(0x4b2677, bytes(1))
    probe.put(0x4b2768, struct.pack("<I", 0x800100b2))  # campaign overlay set for levels 1 and 11
    probe.put(0x4c2940, bytes(4))  # discard the synthetic cache
    probe.put(0x4b66ec, bytes(4))
    probe.put(helpers["CELL_CACHE"], bytes(500 * 4))
    data = probe.app / "Data"
    levels, archive = data / "SCENARIO" / "LEVELS.DAT", data / "RES.001"
    name = SCREEN + 0x900
    probe.put(name, b"LEVELS.DAT\0")
    stubs = probe.file_stubs(levels)
    stubs.update({
        "PeekMessageA": "xorl %eax,%eax\nret $20",
        "GetFileAttributesA": "movl $0x20,%eax\nret $4",
    })
    bind_archive = bind_second_module()
    # These are the same three post-load call sites isolated by check-passability.py.
    originals = {address: probe.get(address, 5) for address in (0x446c04, 0x446c09, 0x446c23)}
    cases = (
        (1, 28, 44, (0x1000, 0xf800, 0xf800, 0xf800), 0xfffdffff,
         (0xb01ade9f, 0x4838048f, 0x4838048f), (740, 0)),
        (11, 58, 44, (0x4000, 0xf800, 0x4000, 0xf800), 0xfffffffb,
         (0xafe64697, 0xbda10ee5, 0x530f2202), (1153, 46)),
    )
    try:
        for address in originals:
            probe.put(address, b"\x90" * 5)
        for level, x, y, ground, fog, checksums, changes in cases:
            probe.put(0x5440e2, bytes([(y - 8) // 2, (x - 8) // 2, y - 8, x - 8]))
            cell = helpers["THING_MAP"] + 2 * (y * 192 + x)
            fog_word = helpers["FOG"] + 4 * ((y // 2) * 3 + x // 64)
            snapshot = (emit(SCREEN_PIXELS, WIDTH * HEIGHT) + emit(cell, 4) +
                        emit(cell + 384, 4) + emit(fog_word, 4))
            init = call(0x446a20, level, name) + bind_archive + call(0x42a1bc) + call(0x42a42c)
            draw = call(0x41913c, 1)
            reveal = call(0x42a578, y // 2, x // 2, x // 2)
            actual = probe.run(init + draw + snapshot + reveal + snapshot + draw + snapshot,
                               stubs=stubs, modules=[levels, archive], timeout=15)
            layout = struct.Struct(f"<{WIDTH * HEIGHT}s4HI")
            if len(actual) != 3 * layout.size:
                raise SystemExit(f"FAIL loaded terrain reveal level {level}: incomplete dump")
            states = list(layout.iter_unpack(actual))
            after = tuple(word + 0x1000 if word in (0x1000, 0x4000) else word for word in ground)
            for label, (pixels, *state), expected, crc in zip(
                ("before reveal", "clipped redraw", "full redraw"), states,
                ((*ground, 0xffffffff), (*after, fog), (*after, fog)), checksums,
            ):
                observed_crc = zlib.crc32(pixels)
                if tuple(state) != expected or observed_crc != crc:
                    raise SystemExit(f"FAIL loaded terrain reveal level {level}, {label}: "
                                     f"state {state}, screen CRC {observed_crc:#010x}")
            differences = tuple(sum(a != b for a, b in zip(left[0], right[0]))
                                for left, right in zip(states, states[1:]))
            if differences != changes:
                raise SystemExit(f"FAIL loaded terrain reveal level {level}: changed pixels {differences}")
            print(f"PASS level {level} installed terrain pixels, {changes[0]} clipped and "
                  f"{changes[1]} additional full-redraw changes")
    finally:
        for address, code in originals.items():
            probe.put(address, code)


if __name__ == "__main__":
    check_reveal()
    check_loaded_reveal()
