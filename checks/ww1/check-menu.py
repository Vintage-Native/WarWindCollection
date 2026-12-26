#!/usr/bin/env python3
"""Replay original menus, briefings, credits, and mission results."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib


HERE = Path(__file__).resolve().parent
loaded = runpy.run_path(str(HERE / "check-loaded-move.py"))
terrain = runpy.run_path(str(HERE / "check-terrain-reveal.py"))
probe, poke, call, emit, message = (loaded[k] for k in ("probe", "poke", "call", "emit", "click_message"))
MAIN, OPTIONS, BRIEFING = 0x468bf0, 0x4713e8, 0x46c06c
CREDITS = 0x471d54
GAMEPLAY, CINEMATIC = 0x41fd58, 0x4786c4
PICK, PRESSED, LEFT_BUTTON = 0x4b6e98, 0x4b6e9c, 0x4b33c4
DEADLINE, PENDING, CLOCK = 0x4b2744, 0x4b6ea4, 0x4c29ec
NAME, SECOND_NAME, NAME_BYTES = 0x5440f8, 0x54410d, 21
PALETTE, PALETTE_BYTES = 0x4c2140, 1024
FRAME_BYTES = loaded["TERRAIN_SIZE"]
PALETTE_OBJECT, PALETTE_VTABLE, SET_ENTRIES = 0x388800, 0x388810, 0x388850
MENU_PALETTE_CRC = 0x6604b705
BLACK_FRAME_CRC = 0x82ecc096
STATE = struct.Struct("<3I2iI2B3IBiB2IH")
CREDITS_STATE = struct.Struct("<IIIiIIII")
CREDITS_FIELDS = (
    (0x4b25a4, 4), (0x4b6e84, 4), (0x5e1d80, 4), (0x5e1d90, 4),
    (0x5e1d98, 4), (0x4b7740, 4), (0x4b76bc, 4), (loaded["FLIP_COUNT"], 4),
)
RESULT_FIELDS = (
    (0x4b25a4, 4), (0x4b6e84, 8), (0x4b26ca, 2), (0x4b274e, 6),
    (0x4b66e8, 4), (0x542530, 4), (loaded["FLIP_COUNT"], 4), (CLOCK, 4),
    (DEADLINE, 4), (0x5e1d78, 4), (0x4b7728, 4),
)
RESULT_STATE = struct.Struct("<3I4H7I")
RESULT_REGISTRY = struct.Struct("<5I")
MOVIE_HOOK, MOVIE_TRACE = 0x388a00, 0x388a80
MOVIE = struct.Struct("<4I32s")
STATE_FIELDS = (
    (0x4b25a4, 4), (0x4b6e84, 8), (PICK, 4), (PRESSED, 4), (LEFT_BUTTON, 4),
    (0x544122, 1), (0x4b342e, 1), (0x4b76f8, 4), (loaded["FLIP_COUNT"], 4),
    (DEADLINE, 4), (PENDING, 1), (0x4b66e8, 4), (0x4b342c, 1), (0x4b7704, 4),
    (0x4b271c, 4), (0x4b2720, 2),
)
STUBS = {
    "SetCursor": "xorl %eax,%eax\nret $4",
    "GetKeyState": "xorl %eax,%eax\nret $4",
    "DefWindowProcA": "xorl %eax,%eax\nret $16",
    "Sleep": "ret $4",
    "PeekMessageA": "xorl %eax,%eax\nret $20",
}
FACTIONS = (
    ((100, 90), 0xa337d547, 0x6ff4a9ad, 0xae0ca8ad),
    ((510, 90), 0xe3bdc405, 0x960b7146, 0xc712c6b8),
    ((100, 380), 0x23080129, 0x342eae80, 0x5745cbc8),
    ((510, 400), 0xc308690f, 0x31976061, 0xd9379246),
)


def bind_archive_module(module, archive):
    slot = 0x4c2a00 + 20 * archive
    return f"""
        movl {probe.MBI},%eax
        movl 24(%eax),%eax
        movl {16 * module}(%eax),%eax
        movl %eax,{slot}
        addl $4,%eax
        movl %eax,{slot + 4}
    """


def install_palette():
    probe.put(PALETTE_OBJECT, struct.pack("<I", PALETTE_VTABLE))
    probe.put(PALETTE_VTABLE + 0x18, struct.pack("<I", SET_ENTRIES))
    probe.put(SET_ENTRIES, probe.assemble("xorl %eax,%eax\nret $20"))
    return poke(0x4c2c00, PALETTE_OBJECT, 4)


def prepare_display(archives):
    startup = loaded["startup"]
    restored = {address: probe.get(address, 5) for address in (0x4138b0, 0x414a54, 0x41191c)}
    startup["build_stubs"]()
    for address, original in restored.items():
        probe.put(address, original)
    screen = loaded["FRAME_SCREEN"]
    direct_draw = terrain["install_tile_decoder"](screen)
    terrain["install_mirror_blt"](screen)
    probe.put(direct_draw + 0x10 + 0x58, struct.pack("<I", screen + 0xc80))
    body = "".join(bind_archive_module(module, archive) for module, archive in enumerate(archives))
    body += poke(0x4c2b28, direct_draw, 4) + poke(0x4c2c04, startup["OBJ_C"], 4)
    body += install_palette() + poke(0x4c2c24, 1, 1)
    return body + loaded["install_presentation"](terrain, {})


def boot_menu(archives):
    return prepare_display(archives) + call(0x414048, MAIN)


def pointer(event, position):
    x, y = position
    return message(event, int(event == 0x201), (y << 16) | x)


def tick(handler, now):
    return poke(CLOCK, now, 4) + call(handler, 0x1401)


def resource_string(archive, index):
    offset, = struct.unpack_from("<I", archive, 4 + 4 * index)
    return archive[offset:archive.index(0, offset)]


def frame_checksums(data, offset):
    end = offset + FRAME_BYTES
    palette_end = end + PALETTE_BYTES
    return (zlib.crc32(data[offset:end]), zlib.crc32(data[end:palette_end])), palette_end


def check_campaign(boot, modules, text_archive, faction, use_key):
    position, hover_crc, options_crc, briefing_crc = FACTIONS[faction]
    hint = 0x8000025f + faction
    state = "".join(emit(address, size) for address, size in STATE_FIELDS)
    frame = emit(loaded["PRESENTED_PIXELS"], FRAME_BYTES) + emit(PALETTE, PALETTE_BYTES)
    names = emit(NAME, NAME_BYTES) + emit(SECOND_NAME, NAME_BYTES)
    briefing_palette = 0xe222bff8
    pristine = (MAIN, 1, 0, -1, -1, 0, 0, 1, 0, 0, 0, 0, -1, 1, 0xffffffff, 0, 0)
    first_flip = (*pristine[:9], 1, 62, 0, *pristine[12:])
    pending = (*pristine[:9], 1, 62, 1, *pristine[12:15], hint, 0xffff)
    hovered = (*pending[:9], 2, 124, 0, *pending[12:])
    options = (OPTIONS, 3, 1, faction, -1, 0, faction, faction, 12, 2, 124, 0,
               -1, 1, 0xffffffff, hint, 0xffff)
    brief = (BRIEFING, 4, 3, faction, -1, 0, faction, faction, 0, 5, 186, 0, 0, 1, 4, 0, 0)
    steps = [
        ("main menu entry", "", pristine, None),
        ("main menu frame", tick(MAIN, 0), first_flip, (0x0c7dcc4c, MENU_PALETTE_CRC)),
        ("hover before deadline", pointer(0x200, position) + tick(MAIN, 61), pending, None),
        ("hover at deadline", tick(MAIN, 62), hovered, (hover_crc, MENU_PALETTE_CRC)),
    ]
    if use_key:
        select = message(0x100, 0x70 + faction, 1)
    else:
        outside = (10, 10)
        pressed = (*hovered[:4], faction + 1, 1, *hovered[6:])
        steps.extend((
            ("press faction", pointer(0x201, position), pressed, None),
            ("release outside", pointer(0x202, outside), hovered, None),
        ))
        select = pointer(0x201, position) + pointer(0x202, position)
    steps.extend((
        ("options entry", select, options, None),
        ("options frame", tick(OPTIONS, 124), (*options[:9], 3, 186, 0, *options[12:]),
         (options_crc, MENU_PALETTE_CRC)),
        ("briefing entry", pointer(0x200, (375, 420)) + pointer(0x201, (375, 420)) + pointer(0x202, (375, 420)),
         brief, (BLACK_FRAME_CRC, briefing_palette)),
        ("briefing frame", tick(BRIEFING, 200), (*brief[:9], 6, 262, 0, *brief[12:]),
         (briefing_crc, briefing_palette)),
    ))
    body = boot
    expected_names = tuple(resource_string(text_archive, entry + faction) for entry in (0x435, 0x439))
    for label, events, _, checksums in steps:
        body += events + state
        if label == "options entry":
            body += names
        if checksums is not None:
            body += frame
    data = probe.run(body, stubs=STUBS, modules=modules, timeout=40)
    offset = 0
    route = f"faction {faction} {'F-key' if use_key else 'mouse'}"
    for label, _, expected, checksums in steps:
        observed = STATE.unpack_from(data, offset)
        offset += STATE.size
        if observed != expected:
            raise SystemExit(f"FAIL {route} {label}: observed {observed!r}, expected {expected!r}")
        if label == "options entry":
            observed_names = tuple(data[offset + start:offset + start + NAME_BYTES].split(b"\0", 1)[0]
                                   for start in (0, NAME_BYTES))
            offset += 2 * NAME_BYTES
            if observed_names != expected_names:
                raise SystemExit(f"FAIL {route} campaign names: observed {observed_names!r}, expected {expected_names!r}")
        if checksums is not None:
            actual, offset = frame_checksums(data, offset)
            if actual != checksums:
                raise SystemExit(f"FAIL {route} {label}: frame and palette CRCs {actual!r}, expected {checksums!r}")
    if offset != len(data):
        raise SystemExit(f"FAIL {route} capture length {len(data)}, parsed {offset}")


def credits_ticks(count):
    return f"""
        movl ${count},%ecx
    1:  pushl %ecx
        addl $32,{CLOCK}
        {call(CREDITS, 0x1401)}
        popl %ecx
        loop 1b
    """


def credit_file(modules, path):
    guest_memory = os.environ["QEMU_MEMORY"]
    stubs = {**STUBS, **probe.file_stubs(path, print_name=True),
             "GetFileAttributesA": "movl $0x20,%eax\nret $4"}
    os.environ["QEMU_MEMORY"] = guest_memory
    # Reserve two descriptor slots. Growing the CRT table through
    # realloc would interpret the probe bump heap as a Watcom heap.
    return stubs, f"""
        movl $2,0x61de1c
        movl $0x388c00,0x61de20
        movl {probe.MBI},%eax
        movl 24(%eax),%eax
        movl {16 * (len(modules) - 1)}(%eax),%eax
        movl %eax,{probe.MODULE0}
    """


def check_credits(boot, modules, path, *, natural):
    original = path.read_bytes()
    terminator = original.index(0x1b)
    lines = original[:terminator].count(b"\n")
    parsed = original[:terminator].replace(b"\r", b" ").replace(b"\n", b"\0") + original[terminator:]
    stubs, bind_credit_file = credit_file(modules, path)
    button = (510, 270)
    open_credits = pointer(0x200, button)
    open_credits += pointer(0x201, button) + pointer(0x202, button)
    credits_palette = 0xfaecb69e
    # At equality the original still runs the scroll branch for six ticks.
    jump_offset = -(480 + 12 * lines)
    final_offset = jump_offset - 12
    stages = [("open", poke(CLOCK, 100, 4) + open_credits, CREDITS, 480, 100, 2, BLACK_FRAME_CRC)]
    if natural:
        ticks = (480 - final_offset) // 2 + 1
        final_time, flips = 100 + 32 * ticks, 2 + ticks
        stages.append(("natural finish", credits_ticks(ticks), CREDITS,
                       final_offset, final_time, flips, 0xdf973aee))
        exit_event = message(0x100, 13, 1)
    else:
        stages.extend((
            ("31 ms", tick(CREDITS, 131), CREDITS, 480, 100, 2, None),
            ("32 ms", tick(CREDITS, 132), CREDITS, 478, 132, 3, 0xd4f77f59),
            ("31 ms again", tick(CREDITS, 163), CREDITS, 478, 132, 3, None),
            ("second scroll step", tick(CREDITS, 164), CREDITS, 476, 164, 4, 0x6d06bd16),
            ("late tick", tick(CREDITS, 1000), CREDITS, 474, 1000, 5, 0x27e6ccca),
            ("continued scroll", credits_ticks(60), CREDITS, 354, 2920, 65, 0x3975d1f4),
            ("Escape jumps forward", message(0x100, 27, 1), CREDITS, jump_offset, 2920, 65, None),
            ("first tick after jump", credits_ticks(1), CREDITS, jump_offset - 2, 2952, 66, BLACK_FRAME_CRC),
            ("last empty scroll frame", credits_ticks(5), CREDITS, final_offset, 3112, 71, BLACK_FRAME_CRC),
            ("final credits page", credits_ticks(1), CREDITS, final_offset, 3144, 72, 0xdf973aee),
        ))
        final_time, flips = 3144, 72
        exit_event = pointer(0x201, button)
    stages.extend((
        ("return to main menu", exit_event, MAIN, final_offset, final_time, flips + 2, BLACK_FRAME_CRC),
        ("main menu redraw", tick(MAIN, final_time + 100), MAIN, final_offset, final_time, flips + 3, 0x5a13605c),
    ))
    if not natural:
        reopen_time = final_time + 200
        second_jump = -(480 + 24 * lines)
        stages.extend((
            ("reopen", poke(CLOCK, reopen_time, 4) + open_credits, CREDITS,
             480, reopen_time, flips + 5, BLACK_FRAME_CRC),
            ("scroll again", credits_ticks(1), CREDITS, 478, reopen_time + 32, flips + 6, 0xd4f77f59),
            ("jump again", message(0x100, 27, 1), CREDITS, second_jump, reopen_time + 32, flips + 6, None),
            ("Enter at jump boundary", message(0x100, 13, 1), CREDITS, second_jump, reopen_time + 32,
             flips + 6, None),
            ("second final page", credits_ticks(7), CREDITS, second_jump - 12, reopen_time + 256,
             flips + 13, 0xdf973aee),
            ("second return", message(0x100, 13, 1), MAIN, second_jump - 12, reopen_time + 256,
             flips + 15, BLACK_FRAME_CRC),
        ))
    snapshot = "".join(emit(address, size) for address, size in CREDITS_FIELDS)
    frame = emit(loaded["PRESENTED_PIXELS"], FRAME_BYTES) + emit(PALETTE, PALETTE_BYTES)
    text = f"""
        movl 0x4b76bc,%esi
        movl ${len(parsed)},%ecx
        movw $0xe9,%dx
        rep outsb
    """
    body = boot + bind_credit_file
    for label, events, _, _, _, _, pixels in stages:
        body += events + snapshot
        if label in ("open", "reopen"):
            body += text
        if pixels is not None:
            body += frame
    data = probe.run(body, stubs=stubs, modules=modules, timeout=40)
    offset = 0
    visits = 0
    for label, _, handler, y, now, count, pixels in stages:
        if label in ("open", "reopen"):
            request = b"credits.txt\0"
            if not data.startswith(request, offset):
                raise SystemExit(f"FAIL credits {label} file request")
            offset += len(request)
            visits += 1
            buffer_address = CREDITS_STATE.unpack_from(data, offset)[6]
            if not buffer_address:
                raise SystemExit(f"FAIL credits {label} buffer is null")
        expected = (handler, 1, MAIN, y, now, lines * visits, buffer_address, count)
        observed = CREDITS_STATE.unpack_from(data, offset)
        offset += CREDITS_STATE.size
        if observed != expected:
            raise SystemExit(f"FAIL credits {label}: observed {observed!r}, expected {expected!r}")
        if label in ("open", "reopen"):
            end = offset + len(parsed)
            if data[offset:end] != parsed:
                raise SystemExit("FAIL credits CR/LF conversion or escape terminator")
            offset = end
        if pixels is not None:
            expected_frame = (pixels, credits_palette if handler == CREDITS else MENU_PALETTE_CRC)
            actual, offset = frame_checksums(data, offset)
            if actual != expected_frame:
                raise SystemExit(f"FAIL credits {label}: frame and palette CRCs {actual!r}, expected {expected_frame!r}")
    if offset != len(data):
        raise SystemExit(f"FAIL credits capture length {len(data)}, parsed {offset}")
    route = "natural scroll and keyboard return" if natural else "mouse return, re-entry and keyboard return"
    print(f"PASS original credits {route}")


def movie_channel():
    # Slot ten is occupied only after the earlier result-screen stop.
    # At Stop entry the object is at ESP+4. The return to the caller
    # of 0x410f58 is at ESP+32 after both register saves and calls.
    stop = probe.assemble("""
        pushal
        mov $0xe9,%dx
        lea 36(%esp),%esi
        mov $4,%ecx
        rep outsb
        lea 64(%esp),%esi
        mov $4,%ecx
        rep outsb
        popal
        mov $-10,%eax
        ret $4
    """)
    return (loaded["startup"]["poke_bytes"](0x388b80, stop) + poke(0x388b48,0x388b80,4)
            + poke(0x388d50,0x388b00,4) + poke(0x4c29d8,0x80020064,4)
            + poke(0x4c29dc,0x388d50,4))


def check_mission_results(archives):
    objectives = runpy.run_path(str(HERE / "check-objectives.py"))
    startup = loaded["startup"]
    scenarios = {row[2]: row for row in startup["scenarios"](all_campaign=True) if not row[3]}
    palette_routine = probe.get(0x41191c, 5)
    assert palette_routine == bytes.fromhex("5352e829f0")
    # Keep the cinematic dispatcher and trace the request at the video playback boundary.
    probe.put(MOVIE_HOOK, probe.assemble(f"""
        pushal
        incl {MOVIE_TRACE}
        movl 0x4b25a4,%ecx
        movl %ecx,{MOVIE_TRACE + 4}
        movl %edx,{MOVIE_TRACE + 8}
        movl 0x4b66e8,%ecx
        movl %ecx,{MOVIE_TRACE + 12}
        movl %eax,%esi
        movl ${MOVIE_TRACE + 16},%edi
        movl $32,%ecx
    1:  lodsb
        stosb
        testb %al,%al
        loopne 1b
        popal
        xorl %eax,%eax
        ret
    """))
    playback = probe.get(0x411d38, 5)
    probe.jump(0x411d38, MOVIE_HOOK)
    try:
        media = bind_archive_module(2, 0) + bind_archive_module(3, 4) + install_palette()
        media += startup["poke_bytes"](0x41191c, palette_routine)
        media += poke(PICK, 0, 4) + call(0x41191c, 0x80010000)
        cases = (
            ("level 1 victory", 1, objectives["RACE2_THINGS"], (1, 0, 0), 0, 1, 1,
             BRIEFING, b"VIDS\\TH\\TH1CH.AVI", 0x5cc4a6ed, 0xacd8ad89, 0x273de426),
            ("level 1 defeat", 1, (1,), (0, 1, 0), 0, 0, 0x80,
             MAIN, b"VIDS\\TH\\THBAD.AVI", 0x5ae6d6f6, 0x5cec53bb, 0x561c0f7e),
            ("level 7 campaign completion", 7, (*objectives["LEVEL7_RACE2"], *objectives["LEVEL7_RACE3"]),
             (0, 0, 1), 6, 6, 0x40, MAIN, b"VIDS\\TH\\THGOODB.AVI", 0xd070ae76, 0xacd8ad89, 0x561c0f7e),
        )
        for (label, level, casualties, flags, mission, next_mission, registry_bit, destination,
             filename, result_crc, result_palette, destination_crc) in cases:
            start = "".join(call(0x42bfb4, thing, 0) for thing in casualties) + poke(0x542530, 159, 4)
            snapshot = "".join(emit(address, size) for address, size in RESULT_FIELDS)
            snapshot += emit(objectives["REGISTRY"], RESULT_REGISTRY.size) + emit(MOVIE_TRACE, MOVIE.size)
            frame = emit(loaded["PRESENTED_PIXELS"], FRAME_BYTES) + emit(PALETTE, PALETTE_BYTES)
            briefing_palette = 0xe222bff8
            destination_mode, destination_palette = (4, briefing_palette) if destination == BRIEFING else (1, MENU_PALETTE_CRC)
            shown = (GAMEPLAY, 5, 0, 1, *flags, mission, 160, 4, 160, 142, 0x800100c5, 112)
            acknowledged = (destination, destination_mode, 5, 0, *flags, next_mission,
                            160, 4, 160, 142, 0x800100c5, 112)
            steps = (
                ("before poll", "", (GAMEPLAY, 5, 0, 0, 0, 0, 0, mission, 159, 0, 0, 0, 0, 308),
                 (BLACK_FRAME_CRC, briefing_palette), False),
                ("result raised", loaded["timer_tick"](),
                 (GAMEPLAY, 5, 0, 1, *flags, mission, 160, 3, 80, 142, 0, 308),
                 (BLACK_FRAME_CRC, result_palette), False),
                ("result shown", loaded["timer_tick"](), shown, (result_crc, result_palette), False),
                ("Enter", message(0x100, 13, 1), shown, None, False),
                ("left press", pointer(0x201, (280, 240)), shown, None, False),
                ("left release", movie_channel() + pointer(0x202, (280, 240)), acknowledged,
                 (result_crc, destination_palette), True),
                ("destination frame", tick(destination, 320), (*acknowledged[:9], 5, 320, 382, *acknowledged[12:]),
                 (destination_crc, destination_palette), True),
            )
            replay = media + "".join(events + snapshot + (frame if checksums is not None else "")
                                     for _, events, _, checksums, _ in steps)
            data = loaded["original"](
                0, render="sequence", ground_click=False, scenario=scenarios[level],
                after_click=start, after_presentation=replay,
                extra_stubs={**STUBS, **objectives["registry_stubs"]()}, extra_modules=archives,
            )
            offset = 0
            key = objectives["VICTORY_KEY"]
            written = (1, 1, key, key, objectives["REGISTRY_INITIAL"] | registry_bit)
            for stage, _, expected, checksums, ended in steps:
                if stage == "left release":
                    stop = struct.unpack_from("<II", data, offset)
                    if stop != (0x388d50, 0x478808):
                        raise SystemExit(f"FAIL {label} movie Stop object and return address {stop!r}")
                    offset += 8
                actual = RESULT_STATE.unpack_from(data, offset)
                offset += RESULT_STATE.size
                if actual != expected:
                    raise SystemExit(f"FAIL {label} {stage}: result state {actual!r}, expected {expected!r}")
                registry = RESULT_REGISTRY.unpack_from(data, offset)
                offset += RESULT_REGISTRY.size
                if registry != (written if ended else (0,) * 5):
                    raise SystemExit(f"FAIL {label} {stage}: registry trace {registry!r}")
                requests, handler, video_options, index, path = MOVIE.unpack_from(data, offset)
                offset += MOVIE.size
                actual_movie = (requests, handler, video_options, index, path.split(b"\0", 1)[0])
                expected_movie = (1, CINEMATIC, 320, next_mission, filename) if ended else (0, 0, 0, 0, b"")
                if actual_movie != expected_movie:
                    raise SystemExit(f"FAIL {label} {stage}: movie {actual_movie!r}, expected {expected_movie!r}")
                if checksums is not None:
                    actual, offset = frame_checksums(data, offset)
                    if actual != checksums:
                        raise SystemExit(f"FAIL {label} {stage}: frame and palette CRCs {actual!r}, expected {checksums!r}")
            if offset != len(data):
                raise SystemExit(f"FAIL {label} capture length {len(data)}, parsed {offset}")
            print(f"PASS original {label}, cinematic request and destination screen")
    finally:
        probe.put(0x411d38, playback)


def main():
    mutations = {
        "present-deadline": (0x468daf, b"\x72\x1f", b"\x76\x1f"),
        "faction": (0x4689a8, b"\x48", b"\x90"),
        "hover": (0x46869d, b"\xa2", b"\xa1"),
        "briefing": (0x46b25e, bytes.fromhex("e879f3ffff"), b"\x90" * 5),
        "credits-interval": (0x471e04, b"\x7e\x0b", b"\x7c\x0b"),
        "credits-line-ending": (0x47197f, b"\xc6\x00\x20", b"\xc6\x00\x09"),
        "credits-final-page": (0x471b91, b"\x7e\x3b", b"\x7c\x3b"),
        "credits-return": (0x471cc9, bytes.fromhex("e87a23faff"), b"\x90" * 5),
        "credits-jump-boundary": (0x471c8b, b"\x8e", b"\x8c"),
        "result-art": (0x41a5c7, b"\xed", b"\xec"),
        "result-next-mission": (0x415b79, b"\x41", b"\x90"),
    }
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", choices=mutations)
    args = parser.parse_args()
    if args.mutate:
        address, original, replacement = mutations[args.mutate]
        assert probe.get(address, len(original)) == original
        probe.put(address, replacement)
    archives = (0, 1, 4)
    modules = tuple(probe.app / "Data" / f"RES.{archive:03d}" for archive in archives)
    credits = probe.app / "Data" / "CREDITS.TXT"
    credits_modules = (*modules, credits)
    memory_mb = (sum(module.stat().st_size for module in credits_modules) >> 20) + 64
    guest_memory = str(max(memory_mb, int(os.environ.get("QEMU_MEMORY", "32"))))
    os.environ["QEMU_MEMORY"] = guest_memory
    boot = boot_menu(archives)
    if not args.mutate or not args.mutate.startswith(("credits-", "result-")):
        text_archive = modules[0].read_bytes()
        for faction in range(len(FACTIONS)):
            for use_key in (False, True):
                check_campaign(boot, modules, text_archive, faction, use_key)
        print("PASS original main menu, campaign options and mission zero briefings for all four factions")
    if not args.mutate or args.mutate.startswith("credits-"):
        for natural in (False, True):
            check_credits(boot, credits_modules, credits, natural=natural)
    if not args.mutate or args.mutate.startswith("result-"):
        # The mission loader installs its own palette stub before the result replay.
        check_mission_results((modules[0], modules[2]))


if __name__ == "__main__":
    main()
