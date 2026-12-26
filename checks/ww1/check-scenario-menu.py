#!/usr/bin/env python3
"""Compare the Built In Scenarios setting and the mode 2 briefing in WW.EXE."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

f = runpy.run_path(str(Path(__file__).with_name("menu-display.py")))
menu, probe, loaded, emit, poke = (f[k] for k in ("menu", "probe", "loaded", "emit", "poke"))
pointer, tick, message = (menu[k] for k in ("pointer", "tick", "message"))
main, options, brief = menu["MAIN"], menu["OPTIONS"], menu["BRIEFING"]
setting, capture = 0x38a000, 0x38a200
fields = ((0x4b25a4, 4), (0x4b6e84, 8), (0x4b66e8, 8), (0x4b7704, 8),
          (0x4b76f4, 12), (0x4b6f1c, 1), (0x4b74b8, 4), (0x4b74c0, 16),
          (0x4b342c, 3), (0x5e1d02, 1), (0x4c2c24, 1), (0x4b2744, 4),
          (0x4b271c, 4), (0x4b6f14, 8), (0x4b6f20, 68), (0x4b33c4, 4))
size = sum(count for _, count in fields)

def install():
    probe.put(f["front"] + 0x108, struct.pack("<I", 0x388b60))
    probe.put(0x388b60, probe.assemble("xor %eax,%eax;ret $4"))
    probe.put(0x478a6c, probe.assemble("""
        cmp $0x4b14a0,%eax
        jne 1f
        mov %edx,0x38a004
        incl 0x38a008
        mov 0x38a000,%eax
        ret
    1:  mov %edx,%eax
        ret
    """))
    probe.put(0x4789ec, probe.assemble("""
        cmp $0x4b14a0,%eax
        jne 1f
        mov %edx,0x38a000
        incl 0x38a00c
    1:  ret
    """))
    crc, output = loaded["install_crc"]()
    code = "pushal\n" + "".join(emit(a,n) for a,n in fields) + emit(setting,16)
    code += f"movl ${crc},%edi\n"
    for addr,n in ((str(f["front"]+4),307200),(str(f["back"]+4),307200),("$0x4c2140",1024)):
        code += f"movl $-1,%eax;movl {addr},%esi;movl ${n},%ecx;call *%edi\n{output}\n"
    code += "popal;ret"
    probe.put(capture,probe.assemble(code))
    # Capture the handler at the dispatch boundary. Movie dispatch would enter 0x4787c0.
    probe.put(0x46b8bd,probe.assemble(f"""
        mov %eax,0x38a010
        mov ${capture},%eax
        call *%eax
    """ + emit(0x38a010,4) + "mov $1,%eax;outl %eax,$0xf4;hlt"))
    probe.put(0x4787c0,probe.assemble("mov $2,%eax;outl %eax,$0xf4;hlt"))


def run(side, mask, start):
    body = f["body"] + tick(main,0) + message(0x100,0x70+side,1) + tick(options,62)
    body += poke(setting,mask,4) + poke(setting+4,0xffffffff,4)
    steps = [(0x200,501,126),(0x201,501,126),(0x202,501,126),(0,124,0),(0,186,0),
             (0x200,460,365),(0x201,460,365),(0,248,0),(0x202,460,365),(0,310,0)]
    x = 530 if start else 580
    steps.extend(((0x200,x,420),(0x201,x,420),(0,372,0),(0x202,x,420)))
    if not start:
        steps.extend(((0,434,0),(0,496,0)))
    for msg,x,y in steps:
        if msg:
            body += pointer(msg,(x,y))
        else:
            body += tick(brief if x < 434 else options,x)
        body += f"mov ${capture},%eax;call *%eax\n"
    data = probe.run(body, stubs=menu["STUBS"], modules=f["modules"], timeout=180)
    row = size+28
    assert len(data) == row*len(steps) + 4*start, (side, mask, start, len(data))
    if start:
        assert struct.unpack("<I", data[-4:])[0] == 0x41fd58
    saved = mask & 255
    mission, saved = {0:(7,1), 7:(7,1), 1:(8,3), 3:(9,7)}.get(saved,(0,saved))
    for i,(msg,x,y) in enumerate(steps):
        s = data[i*row:(i+1)*row]
        handler, mode, previous, index, game = struct.unpack_from("<5I", s)
        calls = struct.unpack_from("<4I", s, size)
        assert calls == ((mask,0xffffffff,0,0) if i < 2 else (saved,0,1,1))
        if i >= 2:
            assert (index, game) == (mission,2), (index,game)
            expected = (options,3,4) if not start and i >= 13 else (brief,4,3)
            assert (handler,mode,previous) == expected
        crc = zlib.crc32(s[:size])
        yield (msg,x,y,crc,*calls,*struct.unpack_from("<3I",s,size+16))


def check():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", type=Path)
    args = parser.parse_args()
    install()
    cases = [(side,mask,(side+i)%2 == 0) for side in range(4) for i,mask in enumerate((0,1,3))]
    cases += [(0,7,False),(1,0x103,True),(3,5,False)]
    rows = []
    for case,(side,mask,start) in enumerate(cases):
        for step,sample in enumerate(run(side,mask,start)):
            data = (case,side,mask,step,int(start and step == 13),*sample)
            rows.append("    {" + ", ".join(map(hex,data)) + "},\n")
        print(f"PASS faction {side}, setting {mask}, {'start' if start else 'return'}",flush=True)
    content = "".join(rows)
    if args.generate:
        args.generate.write_text(content)
    elif content != (Path(__file__).resolve().parents[2] / "source/ww1/core/scenario_menu_refs.inc").read_text():
        raise SystemExit("FAIL built-in scenario briefing changed")
    print(f"PASS {len(rows)} scenario briefing samples")


if __name__ == "__main__":
    check()
