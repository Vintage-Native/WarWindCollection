#!/usr/bin/env python3
"""WW.EXE references for the first no-tips mission of the other three factions."""
from pathlib import Path
import runpy
import struct
import zlib

ai = runpy.run_path(str(Path(__file__).with_name("check-level4-ai.py")))
dispatch = ai["dispatch"]
loaded, probe, emit = dispatch["loaded"], ai["probe"], ai["emit"]
# prepare_original installs startup loggers in the shared probe image.
CURSOR_CODE = {a: probe.get(a, 5) for a in (0x413ab4, 0x413c40, 0x413e30)}


def opening(level, frame, sites, checksum):
    scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == level)
    timers = max(2000, frame)
    timer = loaded["timer_tick"]()
    crc, output = loaded["install_crc"]()
    # Use the briefing caller's mode. All timers are uninterrupted.
    setup = dispatch["poke"](0x4b6e84, 5, 4) + f"""
        movl ${timers},0x388fe8
    campaign_timer:
        movl $0,{ai["COUNT"]}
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
    extra = {(8, 1120): 0x4b274e, (22, 1450): 0x5044a0 + 124 * 13 + 29}.get((level, frame), 0x38d000)
    detail = emit(extra, 28)
    if (level, frame) == (15, 18474):
        detail = emit(0x4ea7a0 + 120 * 28, 4) + emit(0x5044a0 + 124 * 337 + 25, 4) + emit(0x4ea7a0 + 120 * 28 + 20, 20)
    if (level, frame) == (15, 18494):
        detail = emit(0x5044a0 + 124 * 337 + 4, 20) + emit(0x4ea7a0 + 120 * 28 + 35, 4) + emit(0x542530, 4)
    if (level, frame) == (15, 18527):
        detail = emit(0x5044a0 + 124 * 337 + 4, 20) + emit(0x4ea7a0 + 120 * 28 + 16, 8)
    if (level, frame) == (15, 18549):
        detail = emit(0x5044a0 + 124 * 337, 8) + emit(0x4ea7a0 + 120 * 28, 4) + emit(0x4ea7a0 + 120 * 28 + 20, 16)
    if (level, frame) == (22, 18612):
        detail = emit(0x4ea7a0 + 120 * 3 + 22, 4) + emit(0x5044a0 + 124 * 87, 24)
    setup += f"""
        cmpl ${timers + 1 - frame},0x388fe8
        jne skip_calls
        {emit(ai["COUNT"], 4)}
        {emit(ai["TRACE"], ai["ROW"].size * ai["LIMIT"])}
        {detail}
    skip_calls:
        decl 0x388fe8
        jnz campaign_timer
    """
    # Save the seven 0x444478 stack arguments just before the sprite
    # request, or the race returned by 0x42b3c0 inside the special order.
    probe.put(0x38d000, bytes([0xff]) * 28)
    saved = {}
    try:
        if (level, frame) == (15, 18451):
            # DI identifies the thing. Save the sprite request before the
            # final resource load, preserving the caller's registers.
            saved[0x4210ec] = probe.get(0x4210ec, 6)
            probe.put(0x38c300, probe.assemble("""
                sar $16,%edx
                mov -0x20(%ebp),%eax
                pushfl
                cmp $337,%di
                jne other_sprite
                mov %eax,0x38d000
                mov %edx,0x38d004
                mov %ebx,0x38d008
                mov %ecx,0x38d00c
                pushal
                lea 36(%esp),%esi
                mov $0x38d010,%edi
                mov $3,%ecx
                rep movsl
                popal
            other_sprite:
                popfl
                pushl $0x4210f2
                ret
            """))
            probe.jump(0x4210ec, 0x38c300)
        elif level == 15:
            saved[0x4203c0] = probe.get(0x4203c0, 5)
            probe.put(0x38c300, probe.assemble("""
                pushal
                lea 32(%esp),%esi
                mov $0x38d000,%edi
                mov $7,%ecx
                rep movsl
                popal
                mov $0x8001010f,%eax
                pushl $0x4203c5
                ret
            """))
            probe.jump(0x4203c0, 0x38c300)
        if level == 22:
            saved[0x493f62] = probe.get(0x493f62, 7)
            probe.put(0x38c200, probe.assemble("""
                mov %eax,0x38d000
                mov %eax,%ebp
                mov %ebx,%eax
                shl $5,%eax
                pushl $0x493f69
                ret
            """))
            probe.jump(0x493f62, 0x38c200)
        for i, site in enumerate(sites):
            saved[site] = ai["instrument"](site, 0x388500 + i * 96)
        raw = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                                 after_click=setup, timeout=320, memory_mb=128)
    finally:
        for site, code in saved.items():
            probe.put(site, code)
    at = 24 * frame
    size = 4 + ai["ROW"].size * ai["LIMIT"] + 28
    count, = struct.unpack_from("<I", raw, at)
    assert count <= ai["LIMIT"], count
    records = raw[:at] + raw[at + size:timers * 24 + size]
    assert zlib.crc32(records) == checksum, (level, hex(zlib.crc32(records)))
    if level == 8:
        assert records[1119 * 24:] == records[1119 * 24:1120 * 24] * 881
    rows = list(ai["ROW"].iter_unpack(raw[at + 4:at + 4 + count * ai["ROW"].size]))
    return rows, struct.unpack_from("<7I", raw, at + size - 28)


def opening_layers(faction, archive, menu):
    """Restore the briefing player name and cursor drawing after the startup logger."""
    poke = dispatch["poke"]
    write = loaded["startup"]["poke_bytes"]
    screen = loaded["FRAME_SCREEN"]
    # The startup logger replaces the three cursor layer calls. Restore them
    # after it finishes and keep the front page separate from the Flip copy.
    page = screen + 0xe00
    probe.put(page, struct.pack("<3I", screen + 0x100, 0x390000, 640))
    probe.put(screen + 0x12c, struct.pack("<I", screen + 0xd00))
    probe.put(screen + 0x108, struct.pack("<I", screen + 0xd80))
    probe.put(screen + 0xd80, probe.assemble("xorl %eax,%eax\nret $4"))
    layers = "".join(write(addr, code) for addr, code in CURSOR_CODE.items())
    layers += poke(0x4c2c04, page, 4) + poke(0x4c2dad, 2, 1)
    for index, edge in enumerate((0, 639, 0, 479)):
        layers += poke(0x4c2130 + 4 * index, edge, 4)
    name = menu["resource_string"](archive, 0x435 + faction)
    layers += write(menu["NAME"], name + b"\0")
    return layers


def opening_pixels(faction, archive, menu):
    """Replay the first Flip with the briefing's default player name and centered mouse."""
    level = 1 + faction * 7
    scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == level)
    layers = opening_layers(faction, archive, menu)
    poke = dispatch["poke"]
    setup = poke(0x4b6e84, 5, 4) + poke(0x4c2c25, 320 | (240 << 16), 4)
    # Saved cursor backgrounds are narrower than the 640-byte display.
    return loaded["original"](0, render="sequence", variable_pitch=True, scenario=scenario,
                              ground_click=False, reset_visibility=True, after_click=setup,
                              after_presentation=layers + loaded["timer_tick"]() +
                              emit(loaded["PRESENTED_PIXELS"], 640 * 480), timeout=120)[:640 * 480]


if __name__ == "__main__":
    sites = (0x45fd76, 0x428104, 0x427b07, 0x427b17, 0x427b4f,
             0x42849a, 0x42865c, 0x4286c4, 0x428705, 0x428748, 0x45fdb1, 0x45fdb8)
    rows, _ = opening(8, 1, sites, 0x2ca67b57)
    assert len(rows) == 45
    for index, actor in enumerate((6, 7, 72, 73, 75)):
        group = rows[9 * index:9 * index + 9]
        assert group[0][:5] == (0x45fd76, 19, 186, 1, 0x0174018c)
        assert group[1][:5] == (0x428104, 396, 372, 186, 19)
        assert group[2][:4] == (0x427b07, 396, 372, 0)
        assert group[3][:4] == (0x427b17, 5, 186, 19)
        assert group[4][:4] == (0x427b4f, 4, 186, 19)
        assert group[5] == (0x42865c, 1, actor, 0, 0, 0xefa)
        assert group[6] == (0x428748, 1, actor, 117, 0, 0)
        assert group[7][0] == 0x45fdb1 and group[7][2:4] == (0x1000, 1)
        assert group[8][:2] == (0x45fdb8, actor)
    print("PASS WW.EXE level 8 through 2000 timers and five pairs of orders on timer 1")

    rows, stack = opening(15, 1, (0x4203b6, 0x4203c5), 0xb3356293)
    assert len(rows) == 2 and rows[0][:2] == (0x4203b6, 304)
    assert rows[1][:5] == (0x4203c5, 0x8001010f, 2, 141, 176)
    assert stack == (0, 346, 304, 2, 12771, 1, 0x5425a0), stack
    print("PASS WW.EXE level 15 through 2000 timers and thing 304 overlay on timer 1")

    rows, race = opening(22, 1408, (0x494aec, 0x49436f, 0x494439, 0x4944a9, 0x4943df), 0x34febf46)
    assert len(rows) == 1 and rows[0][:4] == (0x494aec, 13, 7, 8)
    assert race[0] == 0, race
    print("PASS WW.EXE level 22 through 2000 timers and actor 13 special order on timer 1408")

    rows, _ = opening(8, 17, (0x474243, 0x47424c), 0x2ca67b57)
    assert len(rows) == 2 and rows[0][:2] == (0x474243, 0x49007f)
    assert rows[1][:2] == (0x47424c, 721)
    rows, _ = opening(8, 926, (0x477385, 0x4773af, 0x4773cb), 0x2ca67b57)
    assert [r[1:4] for r in rows if r[0] == 0x4773af] == [
        (actor, 17, 0) for actor in (75, 7, 6, 72)]
    assert rows[-1][:4] == (0x4773cb, 73, 17, 0)
    print("PASS WW.EXE level 8 direct waypoint and group orders")

    _, outcome = opening(8, 1120, (), 0x2ca67b57)
    assert outcome[0] == 0x10000 and outcome[1] & 0xffff == 0
    print("PASS WW.EXE level 8 loss on timer 1120 and unchanged world through timer 2000")

    rows, offsets = opening(22, 1450, (0x43410f, 0x4341bf), 0x34febf46)
    assert len(rows) == 1 and rows[0][:3] == (0x43410f, 13, 7)
    assert offsets[:2] == (24, 36) and offsets[2] & 255 == 1
    print("PASS WW.EXE level 22 actor 13 pursuit offsets")

    menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
    archive = (probe.app / "Data" / "RES.000").read_bytes()
    for faction, expected in enumerate((0x2b37f8d9, 0xd7e8cfad, 0x97dcac66, 0x13159847)):
        pixels = opening_pixels(faction, archive, menu)
        assert zlib.crc32(pixels) == expected, (faction, hex(zlib.crc32(pixels)))
        if faction == 2:
            crop = b"".join(pixels[640*y+90:640*y+200] for y in range(120, 230))
            assert zlib.crc32(crop) == 0xa545ad67
        print(f"PASS WW.EXE level {1 + 7 * faction} full first frame with HUD and cursor")

    _, sprite = opening(15, 18451, (), 0x5451ebc3)
    assert sprite == (0x80010027, 18, 405, 0xfffffffc, 2, 489, 337), sprite
    print("PASS WW.EXE level 15 ownerless thing 337 frame on timer 18451")

    sites = (0x472981, 0x4732f3, 0x473349, 0x48ca80, 0x48ca94, 0x48d18a)
    rows, actor = opening(15, 18474, sites, 0x4b352116)
    assert [r[1] for r in rows if r[0] == 0x472981] == [106, 64, 128, 58, 72, 100, 34, 17]
    assert [r[0] for r in rows[8:]] == list(sites[1:5])
    assert rows[9] == (0x473349, 1, 337, 1, 305, 18122)
    assert rows[10][1:3] == (337, 305) and rows[11][3:5] == (337, 305)
    assert actor[0] == (305 << 16 | 337) and actor[1] & 0xffff == 18122 and actor[2] >> 8 & 255 == 1
    print("PASS WW.EXE level 15 neutral order against 305 on timer 18474")

    sites = (0x439492, 0x48bae2, 0x43902b, 0x439036, 0x439069, 0x43909a, 0x4390b3)
    rows, item = opening(22, 18612, sites, 0xa7c0c6fb)
    assert [r[0] for r in rows] == list(sites)
    assert rows[0] == (0x439492, 1, 4, 110, 87, 0x611a)
    assert rows[1][1:5] == (4, 0x4ea908, 0x4b4198, 87)
    assert rows[4][1:4] == (0x5044a0 + 124 * 4, 0, 0x800201cc)
    assert rows[5][1:4] == (87, 90, 129) and rows[6][1:4] == (0x5044a0 + 124 * 87 + 16, 32, 1)
    assert item[0] == 87 and item[2] == (129 << 16 | 90) and item[5] == 32
    print("PASS WW.EXE level 22 item 87 pickup, sound and unlink on timer 18612")

    sites = (0x434943, 0x43494f, 0x4349a7, 0x4349b2, 0x4349da, 0x434a17, 0x434a30, 0x434a41)
    rows, actor = opening(15, 18494, sites, 0xefaa835a)
    assert [r[0] for r in rows] == list(sites)
    assert rows[0][1:3] == (0x5044a4 + 124 * 337, 0x5044a4 + 124 * 305)
    assert rows[1][1] == 337 and rows[1][2] & 255 == 10
    assert rows[2][1:5] == (337, 0x5d004e, 0x5d0051, 0x42da38)
    assert rows[3][1] == 337
    assert [r[2:4] for r in rows[4:7]] == [(64, 2), (0x100000, 1), (512, 2)]
    assert rows[7][1:4] == (337, 160, 9)
    assert actor == (0x5d004e, 0x270000, 0x8001, 0x80001092, 2, 0x100000, 18494)
    print("PASS WW.EXE level 15 thing 337 route and event 9 on timer 18494")

    sites = (0x45b2ee, 0x45a49d, 0x45a4a8, 0x47c35e, 0x45a7e9)
    rows, dead = opening(15, 18527, sites, 0xad98c460)
    assert [r[0] for r in rows] == list(sites)
    assert rows[0][1:3] == (337, 1) and rows[1][1] == rows[2][1] == rows[4][1] == 337
    assert rows[3][1:4] == (0x5044a0 + 124 * 337, 0, 0x80020088)
    assert dead[1] & 255 == dead[4] == dead[5] & 0xffff == 0 and dead[6] >> 8 & 255 == 2
    _, removed = opening(15, 18549, (), 0xc0b4592e)
    assert removed[:3] == (0, 0, 0) and removed[3] >> 8 & 255 == 0
    print("PASS WW.EXE level 15 thing 337 death sound on timer 18527 and removal on timer 18549")
