#!/usr/bin/env python3
"""Replay movie input through the original window procedure and EA1CH reader."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

audio = runpy.run_path(str(Path(__file__).with_name("check-movie-audio.py")))
intro, menu, probe, poke, emit, device = (audio[key] for key in ("intro", "menu", "probe", "poke", "emit", "DEVICE"))
events = 0x38da00
index = intro["EVENT_INDEX"]
decoded = intro["DECODES"] + 16


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", action="store_true")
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
    if args.mutate:
        assert probe.get(0x4786c6, 1) == b"\x01"
        probe.put(0x4786c6, b"\x02")
    stubs["GetMessageA"] = f"""
        movl 4(%esp),%edx
        movl {index},%ecx
        movl $0,(%edx)
        movl {events}(,%ecx,8),%eax
        movl %eax,4(%edx)
        movl {events+4}(,%ecx,8),%eax
        movl %eax,8(%edx)
        movl $0,12(%edx)
        incl {index}
        movl $1,%eax
        ret $16
    """
    stubs["DispatchMessageA"] = """
        movl 4(%esp),%eax
        pushl 12(%eax)
        pushl 8(%eax)
        pushl 4(%eax)
        pushl (%eax)
        movl $0x414eec,%eax
        call *%eax
        ret $4
    """
    body += poke(0x4c2bf0, 640, 4) + poke(0x4c2bec, 480, 4) + poke(0x4c2bfc, 8, 4)
    body += menu["call"](0x414048, menu["CINEMATIC"])
    probe.put(device + 0x900, b"VIDS\\EA\\EA1CH.AVI\0")
    body += poke(intro["OPENS"], 1, 4) + poke(0x4b2600, device, 4)
    body += menu["call"](0x411d38, device + 0x900, 0)
    for address in (index, decoded, audio["LOG"] + 36, intro["SKIP_FLAG"], intro["FILE_CLOSES"], intro["CODEC_CLOSES"]):
        body += emit(address, 4)
    cases = [
        ("lead", 0, [(0x100, 32)], 0, 1, 2954, 0x8b9c9df4),
        ("escape", 1, [(0x101, 27), (0x100, 27)], 3, 14, 41146, 0x61f5eedb),
        ("left", 1, [(0x202, 0), (0x201, 1)], 3, 14, 41146, 0x61f5eedb),
        ("other", 1, [(0x204, 2), (0x205, 0), (0x207, 16), (0x208, 0),
                      (0x104, 18), (0x105, 18), (0x100, 65)], 8, 19, 55874, 0x539026dc),
    ]
    for name, after, messages, frames, writes, size, crc in cases:
        probe.put(events, b"".join(struct.pack("<II", *event) for event in messages))
        stubs["PeekMessageA"] = f"""
            xorl %eax,%eax
            cmpl ${after},{decoded}
            jb 1f
            cmpl ${len(messages)},{index}
            setb %al
        1:  ret $20
        """
        data = probe.run(body, modules=modules, stubs=stubs, timeout=25)
        state = struct.unpack("<6I", data[-24:])
        if (state != (len(messages), frames, writes, 1, 1, 1) or len(data) != size + 24
                or zlib.crc32(data[:-24]) != crc):
            raise SystemExit(f"FAIL {name} events, decodes, writes, skip, file and codec closes {state}")
        print(f"PASS {name} {frames} pictures, {writes} audio writes, {size} PCM bytes")


if __name__ == "__main__":
    main()
