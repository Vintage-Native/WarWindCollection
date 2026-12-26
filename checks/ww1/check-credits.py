#!/usr/bin/env python3
"""Replay the two Credits callers, portrait hit boxes and final-page return."""
import argparse
import os
from pathlib import Path
import runpy
import struct

here = Path(__file__).resolve().parent
fixture = runpy.run_path(str(here / "menu-display.py"))
menu = fixture["menu"]
probe, loaded, emit = (menu[name] for name in ("probe", "loaded", "emit"))
pointer, tick, message = (menu[name] for name in ("pointer", "tick", "message"))
main, options, credits = (menu[name] for name in ("MAIN", "OPTIONS", "CREDITS"))


def replay(campaign):
    files = fixture["modules"]
    path = probe.app / "Data" / "CREDITS.TXT"
    modules = (*files, path)
    os.environ["QEMU_MEMORY"] = str(max(128, int(os.environ.get("QEMU_MEMORY", "32"))))
    boot = fixture["body"]
    stubs, bind = menu["credit_file"](modules, path)
    # 0x413ab4 releases the previous cursor surfaces at both transitions.
    probe.put(fixture["front"] + 0x108,struct.pack("<I",0x388b60))
    probe.put(0x388b60,probe.assemble("xorl %eax,%eax;ret $4"))
    crc, output_crc = loaded["install_crc"]()
    # Use a guest helper for the frame CRC so no image leaves the guest.
    capture = 0x388d00
    probe.put(capture, probe.assemble(f"""
        pushal
        movl $-1,%eax
        movl {fixture["front"]+4},%esi
        movl ${menu["FRAME_BYTES"]},%ecx
        movl ${crc},%edi
        call *%edi
        {output_crc}
        movl $-1,%eax
        movl {fixture["back"]+4},%esi
        movl ${menu["FRAME_BYTES"]},%ecx
        call *%edi
        {output_crc}
        movl $-1,%eax
        movl ${menu["PALETTE"]},%esi
        movl $1024,%ecx
        call *%edi
        {output_crc}
        popal
        ret
    """))
    # Handler, mode, return handler, signed position, previous clock, count,
    # option records, cursor counter and suppression, both pages and palette.
    fields = menu["CREDITS_FIELDS"][:6] + ((0x4b76f8,4),(0x4c2c24,1),(0x4c2d57,1),
                                         (0x4c2c2d,4),(0x4c2d58,4))
    snapshot = "".join(emit(a, n) for a, n in fields) + f"movl ${capture},%eax;call *%eax\n"
    record = struct.Struct("<IIIiIIIBBIIIII")
    button = (501,343) if campaign else (510,270)
    body = boot + bind
    if campaign:
        body += message(0x100,0x70,1) + tick(options,0)
    body += menu["poke"](menu["CLOCK"],100,4)
    body += "".join(pointer(event,button) for event in (0x200,0x201,0x202))
    body += snapshot
    # Signed 31/32 ms boundary, late frame, and a partially visible line.
    stages = [("open",*button)]
    if not campaign:
        for now in (131,132,163,164,1000):
            body += tick(credits,now) + snapshot
            stages.append(("idle",now,0))
        body += menu["credits_ticks"](60) + snapshot
        stages.append(("ticks",60,0))
    # A left press during the scroll jumps. Releasing it does nothing.
    body += pointer(0x201,button) + pointer(0x202,button) + menu["credits_ticks"](7)
    body += snapshot
    stages.append(("jump",*button))
    rectangles = list(struct.iter_unpack("<4i",probe.get(0x4b7748,35*16)))
    positions = [(x,y) for x,y,_,_ in rectangles]
    positions += [(95,195),(96,195),(401,201),(405,201),(51,107),(0,0)]
    if campaign:
        positions = [(52,107)]
    # The generated guest entry is size-limited. Put mouse records in a
    # table and dispatch them through the original window procedure in a loop.
    coords = 0x388e00
    probe.put(coords,b"".join(struct.pack("<HH",*xy) for xy in positions))
    at = 0x389000
    probe.put(at, probe.assemble(snapshot+"ret"))
    body += f"""
        movl ${coords},%esi
        movl ${len(positions)},%ecx
    1:  pushl %ecx
        pushl %esi
        pushl (%esi)
        pushl $0
        pushl $0x200
        pushl $0
        movl $0x414eec,%eax
        call *%eax
        addl $32,{menu["CLOCK"]}
        {menu["call"](credits,0x1401)}
        movl ${at},%eax
        call *%eax
        popl %esi
        popl %ecx
        addl $4,%esi
        decl %ecx
        jnz 1b
    """
    body += message(0x100,13,1) + snapshot
    body += tick(options if campaign else main, 2200) + snapshot
    stages += [("hover",x,y) for x,y in positions]
    stages += [("exit",0,0),("redraw",2200,0)]
    data = probe.run(body,stubs=stubs,modules=modules,timeout=50)
    assert data.startswith(b"credits.txt\0"), data[:12]
    states = list(record.iter_unpack(data[len(b"credits.txt\0"):]))
    assert len(states) == len(stages)
    previous = options if campaign else main
    mode = 3 if campaign else 1
    rows = []
    for index,(action,x,y) in enumerate(stages):
        state = states[index]
        active = action not in ("exit","redraw")
        assert state[:3] == (credits if active else previous,mode,previous), (index,state)
        assert state[5] == 228, (index,state)
        if action not in ("idle","ticks"):
            assert state[3] == (480 if action == "open" else -3228), (index,state)
        if active:
            assert state[-1] == 0xfaecb69e, (index,state)
        rows.append(f"    {{{int(campaign)}, Action::{action}, {x}, {y}, " +
                    ", ".join(str(n) for n in state[3:9]) + ", " +
                    ", ".join(f"{n:#010x}" for n in state[9:]) + "},")
    print(f"PASS {'campaign options' if campaign else 'main menu'} Credits, {len(states)} frames")
    return rows


def check():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    args = parser.parse_args()
    original = bytes(probe.memory)
    rows = ["// Generated by checks/ww1/check-credits.py --generate"]
    for campaign in (False,True):
        probe.memory[:] = original
        rows += replay(campaign)
    text = "\n".join(rows) + "\n"
    if args.generate:
        args.generate.write_text(text)
    else:
        assert text == (here.parents[1]/"source/ww1/core/credits_refs.inc").read_text()


if __name__ == "__main__":
    check()
