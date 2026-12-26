#!/usr/bin/env python3
"""Observe WW.EXE frame deadlines and cursor waits in EA1CH."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

audio = runpy.run_path(str(Path(__file__).with_name("check-movie-audio.py")))
intro, menu, probe, poke, emit, device = (audio[key] for key in ("intro", "menu", "probe", "poke", "emit", "DEVICE"))
hook, counters = 0x38da00, 0x38db00
record = struct.Struct("<6I")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", action="store_true")
    parser.add_argument("--focus", action="store_true")
    args = parser.parse_args()
    files = probe.app / "Data"
    archives = (0, 1, 4)
    modules = tuple(files / f"RES.{i:03d}" for i in archives) + (files / "VIDS.CAP", files / "VIDS/EA/EA1CH.AVI")
    os.environ.setdefault("QEMU_MEMORY", "128")
    body = menu["prepare_display"](archives)
    intro["install_video_surfaces"]()
    stubs = intro["install_video_stubs"]()
    audio["install_sound"]()
    probe.put(intro["loaded"]["startup"]["LOGGER"], b"\xc3")
    stubs["PeekMessageA"] = "xorl %eax,%eax\nret $20"
    stubs["Sleep"] = f"incl {counters + 8}\naddl $32,0x4c29ec\nret $4"
    # This run emits timing records instead of PCM at Unlock.
    probe.put(device + 0x600, probe.assemble("xorl %eax,%eax\nret $20"))
    probe.put(device + 0x500, probe.assemble(f"""
        incl {counters + 4}
        movl {counters},%edx
        cmpl $0,{counters + 40}
        je 2f
        cmpl $2,{audio["LOG"] + 48}
        jne 2f
        cmpl $203,{counters + 4}
        jbe 1f
    2:  addl $490,%edx
        cmpl $88200,%edx
        jb 1f
        xorl %edx,%edx
    1:  movl %edx,{counters}
        movl 8(%esp),%eax
        movl %edx,(%eax)
        movl 12(%esp),%eax
        movl $0,(%eax)
        xorl %eax,%eax
        ret $12
    """))
    # Replay the original frame number store and sample after both increments.
    original = probe.get(0x412c24, 7)
    assert original == bytes.fromhex("899c24dc030000")
    probe.put(hook, original + probe.assemble(f"""
        pushal
        {emit(counters, 12)}
        {emit(0x4c29ec, 4)}
        leal 0x3f4(%esp),%esi
        movl $4,%ecx
        rep outsb
        leal 0x3d0(%esp),%esi
        movl $4,%ecx
        rep outsb
        popal
        pushl $0x412c2b
        ret
    """))
    probe.jump(0x412c24, hook)
    if args.mutate and args.focus:
        assert probe.get(0x412686, 7) == bytes.fromhex("89b424d4030000")
        probe.put(0x412686, b"\x90" * 7)
    elif args.mutate:
        assert probe.get(0x412a8c, 1) == b"\x77"
        probe.put(0x412a8c, b"\x73")
    body += poke(0x4c2bf0, 640, 4) + poke(0x4c2bec, 480, 4) + poke(0x4c2bfc, 8, 4)
    body += menu["call"](0x414048, menu["CINEMATIC"])
    probe.put(device + 0x900, b"VIDS\\EA\\EA1CH.AVI\0")
    body += poke(intro["OPENS"], 1, 4)
    if args.focus:
        check_focus(body, modules, stubs)
        return
    for sound, start, flags, cursor, expected in [
        (0, 0, 0, 0, 0x16da12b5),
        (0, 16777217, 0, 0, 0x94c95e32),
        (device, 0, 0, 0, 0xd6adedaa),
        (0, 0, 0x400, 0, 0x0fc70038),
        (device, 0, 0, 87710, 0xd024a098),
        (device, 0, 0, 44100, 0x7647d7b8),
    ]:
        setup = poke(counters, cursor, 4) + poke(0x4b2600, sound, 4) + poke(0x4c29ec, start, 4)
        data = probe.run(body + setup + menu["call"](0x411d38, device + 0x900, flags),
                         modules=modules, stubs=stubs, timeout=30)
        records = list(record.iter_unpack(data))
        crc = zlib.crc32(data)
        case = f"sound={bool(sound)} start={start} flags={flags:#x} cursor={cursor}"
        if len(records) != 132 or crc != expected:
            raise SystemExit(f"FAIL {case} frames={len(records)} CRC {crc:08x}, expected {expected:08x}")
        print(f"PASS {case} CRC {crc:08x}")


def check_focus(body, modules, stubs):
    # Deliver WM_ACTIVATEAPP after 30 decoded pictures. Leave one idle
    # message poll between the loss and gain and advance the clock 600 ms.
    phase = counters + 16
    stubs.update({
        "PeekMessageA": f"""
            xorl %eax,%eax
            cmpl $30,{intro["DECODES"] + 16}
            jne 1f
            incl {phase}
            cmpl $2,{phase}
            setne %al
            jne 1f
            addl $600,0x4c29ec
        1:  ret $20
        """,
        "GetMessageA": f"""
            movl 4(%esp),%edx
            xorl %eax,%eax
            cmpl $3,{phase}
            sete %al
            movl %eax,8(%edx)
            movl $0x1c,4(%edx)
            movl $0,12(%edx)
            movl $0,(%edx)
            movl $1,%eax
            ret $16
        """,
        "DispatchMessageA": """
            movl 4(%esp),%eax
            pushl 12(%eax)
            pushl 8(%eax)
            pushl 4(%eax)
            pushl (%eax)
            movl $0x414eec,%eax
            call *%eax
            ret $4
        """,
        "GetForegroundWindow": "movl 0x4c2c20,%eax\nret",
        "InvalidateRect": "movl $1,%eax\nret $12",
        "SetCursor": "xorl %eax,%eax\nret $4",
    })
    startup = intro["loaded"]["startup"]
    screen = intro["loaded"]["FRAME_SCREEN"]
    probe.put(screen + 0x160, struct.pack("<I", hook + 0x200))
    probe.put(hook + 0x200, probe.assemble("xorl %eax,%eax\nret $4"))
    probe.put(startup["VT_C"] + 0x7c, struct.pack("<I", hook + 0x220))
    probe.put(hook + 0x220, probe.assemble("xorl %eax,%eax\nret $8"))
    probe.put(menu["SET_ENTRIES"], probe.assemble(f"incl {phase + 4}\nxorl %eax,%eax\nret $20"))
    # First IsLost is in activation. Second is in the movie loop.
    probe.put(startup["VT_C"] + 0x60, struct.pack("<I", hook + 0x240))
    probe.put(hook + 0x240, probe.assemble(f"""
        incl {phase + 8}
        movl {phase + 8},%eax
        cmpl {phase + 16},%eax
        sete %al
        movzbl %al,%eax
        ret $4
    """))
    probe.put(startup["VT_C"] + 0x6c, struct.pack("<I", hook + 0x280))
    probe.put(hook + 0x280, probe.assemble(f"incl {phase + 12}\nxorl %eax,%eax\nret $4"))
    # Hold the cursor at 85260 for 29 polls after the second Play.
    for sound, lost, stalled in ((0, 0, False), (device, 2, False), (device, 1, False), (device, 2, True)):
        setup = poke(0x4b2600, sound, 4) + poke(0x4c29ec, 0, 4) + poke(phase + 16, lost, 4)
        setup += poke(counters + 40, int(stalled), 4)
        tail = emit(phase, 16) + emit(audio["LOG"] + 48, 12) + emit(0x4c2c14, 4)
        data = probe.run(body + setup + menu["call"](0x411d38, device + 0x900, 0) + tail,
                         modules=modules, stubs=stubs, timeout=20)
        records = list(record.iter_unpack(data[:-32]))
        state = struct.unpack("<8I", data[-32:])
        expected = (3, 2, 2, int(bool(lost)), *((2, 3, 1) if sound else (0, 0, 0)), 0)
        crc = zlib.crc32(data[:-32])
        reference = 0xefdda1bc if stalled else 0x34279ee8 if sound else 0x58d98d9d
        if len(records) != 132 or state != expected or crc != reference:
            raise SystemExit(f"FAIL focus sound={bool(sound)} lost={lost} state={state} CRC {crc:08x}")
        print(f"PASS focus sound={bool(sound)} lost={lost} stalled={stalled} CRC {crc:08x}")


if __name__ == "__main__":
    main()
