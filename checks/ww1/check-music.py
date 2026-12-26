#!/usr/bin/env python3
"""Check original MIDI requests at the Windows MCI boundary."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib


HERE = Path(__file__).resolve().parent
menu = runpy.run_path(str(HERE / "check-menu.py"))
probe, poke, call, emit, message = (menu[name] for name in ("probe", "poke", "call", "emit", "message"))
SELECT_MUSIC = 0x47c854
MUSIC_ENABLED, SONG_OPEN, HWND = 0x4b76b1, 0x4b263c, 0x4c2c20
WINDOW = 0x1234
MM_MCINOTIFY = 0x3b9
BASE = 0x38b000
COUNT, STATUS, QUIT = (BASE + offset for offset in (0, 4, 8))
COMMAND_HOOK, TRACE, DATA_ROOT = (BASE + offset for offset in (0x80, 0x200, 0x1e00))
CURRENT_ROOT = BASE + 0x1f00
RECORD = struct.Struct("<4I48s")
SNAPSHOT = struct.Struct("<5I10s")
MAX_COMMANDS = 72
TRACKS = (
    "stormgm.mid", "callgm.mid", "forestgm.mid", "hitgm.mid", "stormgm.mid", "kinggm.mid",
    "preludgm.mid", "shadowgm.mid", "callgm.mid", "darkgm.mid", "revoltgm.mid", "revoltgm.mid",
)
STOP = ("stop SONG", "close SONG")
PLAY = "play SONG notify"
SEEK = "seek SONG to start"
CLOSE_ALL = "close all"
MENU_ARCHIVES = (0, 1, 4)
BRIEFING_STATE = struct.Struct("<2IBH2I")
MOVIE_HOOK, MOVIE_TRACE = BASE + 0x1800, BASE + 0x1880
MOVIE = struct.Struct("<3I48s")


def start(track):
    return (f"open C:\\WW\\Data\\MIDI\\{track} alias SONG", PLAY)


def install_stubs():
    probe.put(DATA_ROOT, b"C:\\WW\\Data\0")
    probe.put(CURRENT_ROOT, b"C:\\Launch\0")
    probe.put(COMMAND_HOOK, probe.assemble(f"""
        pushal
        movl {COUNT},%edi
        cmpl ${MAX_COMMANDS},%edi
        jae 2f
        incl {COUNT}
        imull ${RECORD.size},%edi
        addl ${TRACE},%edi
        movl 40(%esp),%eax
        stosl
        movl 44(%esp),%eax
        stosl
        movl 48(%esp),%eax
        stosl
        movl {SONG_OPEN},%eax
        stosl
        movl 36(%esp),%esi
        movl $48,%ecx
    1:  lodsb
        stosb
        testb %al,%al
        loopne 1b
        popal
        movl {STATUS},%eax
        ret $16
    2:  movl $5,%eax
        outl %eax,$0xf4
        hlt
    """))
    return {
        **menu["STUBS"],
        "mciSendStringA": f"push ${COMMAND_HOOK}\nret",
        "GetCurrentDirectoryA": f"""
            pushl %esi
            pushl %edi
            movl ${CURRENT_ROOT},%esi
            movl %esi,%edx
            movl 16(%esp),%edi
            movl 12(%esp),%ecx
        1:  lodsb
            stosb
            testb %al,%al
            loopne 1b
            movl %esi,%eax
            subl %edx,%eax
            decl %eax
            popl %edi
            popl %esi
            ret $8
        """,
        "SetCurrentDirectoryA": f"""
            pushl %esi
            pushl %edi
            movl 12(%esp),%esi
            movl ${CURRENT_ROOT},%edi
            movl $260,%ecx
        1:  lodsb
            stosb
            testb %al,%al
            loopne 1b
            popl %edi
            popl %esi
            movl $1,%eax
            ret $4
        """,
        "PostQuitMessage": f"incl {QUIT}\nret $4",
    }


def boot_with_music():
    # Menu boot uses the startup fixture, which redirects the music
    # selector. Restore its original entry for both replays here.
    music_routine = probe.get(SELECT_MUSIC, 5)
    boot = menu["boot_menu"](MENU_ARCHIVES)
    probe.put(SELECT_MUSIC, music_routine)
    return boot + poke(HWND, WINDOW, 4) + poke(MUSIC_ENABLED, 1, 1) + poke(0x4b2718, DATA_ROOT, 4)


def check_commands(trace, index, label, commands, flags):
    for command, song_before in zip(commands, flags, strict=True):
        destination, length, callback, flag, buf = RECORD.unpack_from(trace, index * RECORD.size)
        observed = destination, length, callback, flag, buf.partition(b"\0")[0].decode("ascii")
        expected = 0, 0, 0 if command == CLOSE_ALL else WINDOW, song_before, command
        if observed != expected:
            raise SystemExit(f"FAIL {label} command {index}: {observed!r}, expected {expected!r}")
        index += 1
    return index


def check_trace_end(trace, index):
    if len(trace) != MAX_COMMANDS * RECORD.size or any(trace[index * RECORD.size:]):
        raise SystemExit("FAIL MIDI trace length or unexpected data after the final request")


def check_music():
    modules = tuple(probe.app / "Data" / f"RES.{index:03d}" for index in MENU_ARCHIVES)
    memory_mb = 64 + (sum(path.stat().st_size for path in modules) >> 20)
    os.environ.setdefault("QEMU_MEMORY", str(memory_mb))
    installed = {path.name.lower(): path for path in (probe.app / "Data" / "MIDI").iterdir()}
    for name in dict.fromkeys(TRACKS):
        if name not in installed:
            raise SystemExit(f"FAIL missing MIDI track {name}")
        with installed[name].open("rb") as track:
            if track.read(4) != b"MThd":
                raise SystemExit(f"FAIL {name} has no MIDI header")

    body = boot_with_music()
    stubs = install_stubs()
    snapshot = ("".join(emit(address, 4) for address in (COUNT, SONG_OPEN, HWND, QUIT, 0x4b25a4)) +
                emit(CURRENT_ROOT, 10))
    steps = []

    def step(label, action, commands, song, handler=menu["MAIN"], window=WINDOW, quit_count=0, flags=()):
        nonlocal body
        body += action + snapshot
        steps.append((label, commands, song, handler, window, quit_count, flags))

    step("disabled selection", poke(MUSIC_ENABLED, 0, 1) + call(SELECT_MUSIC, 2), (), 0)
    step("main-menu transition", poke(MUSIC_ENABLED, 1, 1) + poke(0x4b66ec, 1, 4) + call(0x415a68),
         start("revoltgm.mid"), 1, flags=(0, 0))
    step("superseded notification", message(MM_MCINOTIFY, 2, 0x77), (), 1)
    step("aborted notification", message(MM_MCINOTIFY, 4, 0x77), (), 1)
    step("failed notification", message(MM_MCINOTIFY, 8, 0x77), (), 1)
    step("successful notification", message(MM_MCINOTIFY, 1, 0x77), (SEEK, PLAY), 1, flags=(1, 1))
    options = menu["OPTIONS"]
    step("campaign options", message(0x100, 0x70, 1), STOP + start("revoltgm.mid"), 1, options,
         flags=(1, 1, 0, 0))
    step("stop on disable", poke(MUSIC_ENABLED, 0, 1) + call(SELECT_MUSIC, 2), STOP, 0, options, flags=(1, 1))
    step("already stopped", call(SELECT_MUSIC, -1), (), 0, options)
    step("successful notification while stopped", message(MM_MCINOTIFY, 1, 0x77),
         (SEEK, PLAY), 0, options, flags=(0, 0))
    body += poke(MUSIC_ENABLED, 1, 1)
    step("track 0", call(SELECT_MUSIC, 0), start(TRACKS[0]), 1, options, flags=(0, 0))
    for index, track in enumerate(TRACKS[1:], start=1):
        step(f"track {index}", call(SELECT_MUSIC, index), STOP + start(track), 1, options,
             flags=(1, 1, 0, 0))
    body += poke(STATUS, 1, 4)
    step("failed MCI requests", call(SELECT_MUSIC, 2), STOP + start("forestgm.mid"), 1, options,
         flags=(1, 1, 0, 0))
    body += poke(STATUS, 0, 4)
    # Exercise the window's destruction path with no active DirectDraw device.
    no_surfaces = "".join(poke(address, 0, 4) for address in (0x4c2b28, 0x4c2b30, 0x4c2b38, 0x4c2c00, 0x4c2c04))
    step("window destruction", no_surfaces + message(2, 0, 0),
         STOP + (CLOSE_ALL,), 0, options, window=0, quit_count=1, flags=(1, 1, 0))
    data = probe.run(body + emit(TRACE, MAX_COMMANDS * RECORD.size), stubs=stubs, modules=modules, timeout=40)
    traces = data[len(steps) * SNAPSHOT.size:]
    if len(traces) != MAX_COMMANDS * RECORD.size:
        raise SystemExit(f"FAIL MIDI trace length {len(traces)}")
    index = 0
    for stage, (label, commands, song, handler, window, quit_count, flags) in enumerate(steps):
        index = check_commands(traces, index, label, commands, flags)
        actual = SNAPSHOT.unpack_from(data, stage * SNAPSHOT.size)
        expected = index, song, window, quit_count, handler, b"C:\\Launch\0"
        if actual != expected:
            raise SystemExit(f"FAIL {label} state: {actual!r}, expected {expected!r}")
    check_trace_end(traces, index)
    print(f"PASS original MIDI command order, track table, notify handling and shutdown ({index} requests)")


def check_campaign_start():
    campaigns = (
        ("TH", 1, 0xdd65c437),
        ("OB", 8, 0xb7d2d6ec),
        ("EA", 15, 0x075a1100),
        ("SH", 22, 0x331dcc77),
    )
    data_dir = probe.app / "Data"
    level_file = data_dir / "SCENARIO" / "LEVELS.DAT"
    modules = tuple(data_dir / f"RES.{index:03d}" for index in MENU_ARCHIVES) + (level_file,)
    body = boot_with_music()
    stubs = {
        **probe.file_stubs(level_file, print_name=True),
        **install_stubs(),
        **runpy.run_path(str(HERE / "check-objectives.py"))["registry_stubs"](),
        "GetFileAttributesA": "movl $0x20,%eax\nret $4",
    }
    stubs["CreateFileA"] = ("pushal\n" + emit(COUNT, 4) + emit(SONG_OPEN, 4) +
                            "popal\n" + stubs["CreateFileA"])
    memory_mb = (sum(path.stat().st_size for path in modules) >> 20) + 64
    os.environ["QEMU_MEMORY"] = str(max(memory_mb, int(os.environ["QEMU_MEMORY"])))
    # Once boot has bound the three resource modules, let the file stubs
    # use the level archive as their input. CreateFileA emits its pathname.
    body += f"""
        movl {probe.MBI},%eax
        movl 24(%eax),%eax
        movl {16 * len(MENU_ARCHIVES)}(%eax),%eax
        movl %eax,{probe.MODULE0}
    """
    playback = probe.get(0x411d38, 5)
    probe.put(MOVIE_HOOK, probe.assemble(f"""
        pushal
        movl %eax,%esi
        movl ${MOVIE_TRACE},%edi
        incl (%edi)
        addl $4,%edi
        movl {COUNT},%eax
        stosl
        movl {SONG_OPEN},%eax
        stosl
        movl $48,%ecx
    1:  lodsb
        stosb
        testb %al,%al
        loopne 1b
        popal
        xorl %eax,%eax
        ret
    """))
    probe.jump(0x411d38, MOVIE_HOOK)
    # Capture the level in EAX before replaying the five displaced pushes.
    entry = probe.get(0x41f64c, 5)
    assert entry == bytes.fromhex("5351525657")
    level_hook = BASE + 0x1900
    level_slot = BASE + 0x1940
    probe.put(level_hook, probe.assemble(f"movl %eax,{level_slot}") + entry +
              probe.assemble("pushl $0x41f651\nret"))
    probe.jump(0x41f64c, level_hook)

    def click(position):
        return "".join(menu["pointer"](event, position) for event in (0x200, 0x201, 0x202))

    snapshot = "".join(emit(address, size) for address, size in (
        (0x4b25a4, 4), (0x4b6e84, 4), (0x4b6f1c, 1), (0x4b74cc, 2), (0x4b66ec, 4), (COUNT, 4),
    ))
    body += poke(0x4b66ec, 1, 4) + call(0x415a68)
    briefing = click((375, 420)) + menu["tick"](menu["BRIEFING"], 200) + snapshot
    briefing += click((530, 420)) + snapshot
    map_size = 0x12000
    path = b"SCENARIO\\LEVELS.DAT\0"
    try:
        cases = [(side, 5, True) for side in range(len(campaigns))]
        cases.extend(((0, 7, True), (0, 5, False)))
        for side, selection, enabled in cases:
            prefix, level, checksum = campaigns[side]
            choose = message(0x100, 0x70 + side, 1) + briefing
            label = f"F{side + 1} level {level}, selection {selection}, music {'on' if enabled else 'off'}"
            setup = poke(0x4b76b4, selection, 1) + poke(MUSIC_ENABLED, int(enabled), 1)
            finish = click((530, 420)) + snapshot + emit(MOVIE_TRACE, MOVIE.size)
            finish += emit(level_slot, 4) + emit(0x4f1f28, map_size)
            data = probe.run(body + choose + setup + finish +
                             emit(TRACE, MAX_COMMANDS * RECORD.size), stubs=stubs, modules=modules, timeout=40)
            for offset, page in ((0, 0), (BRIEFING_STATE.size, 2)):
                actual = BRIEFING_STATE.unpack_from(data, offset)
                if actual != (menu["BRIEFING"], 4, page, 0, 0, 6):
                    raise SystemExit(f"FAIL {label}, briefing page {page}: {actual!r}")
            offset = 2 * BRIEFING_STATE.size
            count = 10 if enabled else 8
            actual = struct.unpack_from("<2I", data, offset)
            if actual != (count, int(enabled)):
                raise SystemExit(f"FAIL {label}, music state at level archive open: {actual!r}")
            offset += 8
            if data[offset:offset + len(path)] != path:
                raise SystemExit(f"FAIL {label}: expected the original campaign level archive request")
            offset += len(path)
            actual = BRIEFING_STATE.unpack_from(data, offset)
            if actual != (menu["GAMEPLAY"], 5, 3, 0, 0, count):
                raise SystemExit(f"FAIL {label}, gameplay entry: {actual!r}")
            offset += BRIEFING_STATE.size
            calls, requests, song, name = MOVIE.unpack_from(data, offset)
            actual = calls, requests, song, name.partition(b"\0")[0]
            movie = f"VIDS\\{prefix}\\{prefix}1MS.AVI".encode("ascii")
            if actual != (1, 8, 0, movie):
                raise SystemExit(f"FAIL {label}, music at cinematic request: {actual!r}")
            offset += MOVIE.size
            observed_level, = struct.unpack_from("<I", data, offset)
            if observed_level != level:
                raise SystemExit(f"FAIL {label}: mission entry received level {observed_level}")
            offset += 4
            if zlib.crc32(data[offset:offset + map_size]) != checksum:
                raise SystemExit(f"FAIL {label}: map checksum")
            trace = data[offset + map_size:]
            index = check_commands(trace, 0, label, start("revoltgm.mid") + STOP + start("revoltgm.mid") + STOP,
                                   (0, 0, 1, 1, 0, 0, 1, 1))
            if enabled:
                index = check_commands(trace, index, label, start(TRACKS[selection]), (0, 0))
            check_trace_end(trace, index)
            print(f"PASS original {label}, briefing movie and level load")
    finally:
        probe.put(0x41f64c, entry)
        probe.put(0x411d38, playback)


def main():
    mutations = {
        "notification": (0x41506b, b"\x01", b"\x02"),
        "menu-track": (0x415ab6, b"\x0a", b"\x02"),
        "campaign-level": (0x4b27a0, b"\x08", b"\x09"),
        "mission-track": (0x4788ab, bytes.fromhex("a0b4764b00"), bytes.fromhex("b006909090")),
    }
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", choices=mutations)
    args = parser.parse_args()
    if args.mutate:
        address, original, replacement = mutations[args.mutate]
        assert probe.get(address, len(original)) == original
        probe.put(address, replacement)
    check_music()
    check_campaign_start()


if __name__ == "__main__":
    main()
