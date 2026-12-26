#!/usr/bin/env python3
"""Level 1 state 105 arrival, original dialog replies and collection."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
opening, archive, level, front = overlay["camera_setup"](1, (156, 132), 0)
tick, call = loaded["timer_tick"](), loaded["call"]
opening += call(0x412ea8, 0x80010002, 0, 0, 0) + tick * 2
things, cells = 0x5044a0, 0x4f1f28
t, u = things + 124 * 4, 0x4ea7a0 + 120 * 25
item = things + 124 * 671
probe = overlay["probe"]
write = loaded["startup"]["poke_bytes"]
opening += write(0x41051c, probe.get(0x41051c, 5))
opening += write(0x49a35e, probe.assemble("xor %eax,%eax;ret"))
opening += write(0x49a37f, probe.assemble("mov $0xe9,%dx;mov $1,%al;out %al,%dx;mov $1,%eax;out %eax,$0xf4;hlt"))
keys = runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]
crc, output = loaded["install_crc"]()


def checksum(ranges):
    code = "mov $-1,%eax\n"
    for at, size in ranges:
        code += f"mov ${at},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code + output


# Skip host-specific route pointers. Check the unit, the first free thing and the cell links.
sample = checksum(((t,124),(u,4),(u+12,108),(item,124),(0x4b264c,1),(0x4b26d0,2),(0x4c2b2c,4)))
sample += checksum(((0x57a990,0x4800),(cells,0x12000),(0x4b3ae4,4),(0x5425b8,9*32)))
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
# The dialog hides the pointer after Flip. Read the page that is on screen.
sample += f"mov $-1,%eax;mov {front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
sample += emit(0x544124,4) + emit(item+25,2) + emit(u+22,2) + emit(u+21,1) + emit(t+16,1)
row = struct.Struct("<5I2H2B")


def capture(answer, near, balance, selected, home, exclusive):
    # The stdcall dialog gets the body, title and flags at ESP+8, +12 and +16.
    dialog = f"""
        pushal
        mov $0xe9,%dx
        mov 40(%esp),%esi; mov $64,%ecx; rep outsb
        mov 44(%esp),%esi; mov $20,%ecx; rep outsb
        lea 48(%esp),%esi; mov $4,%ecx; rep outsb
        {sample}
        popal
        mov ${answer},%eax
        ret $16
    """
    body = opening + write(0x388900, probe.assemble(dialog))
    # Keep the DirectDraw surfaces when switching to the GDI dialog and back.
    body += poke(0x4c2c08, exclusive, 4) + poke(0x4c2bf0, 640, 4) + poke(0x4c2bec, 480, 4)
    for i, (device, offset, count) in enumerate(((0x4c2b28,0x28,1),(0x4c2b28,0x50,3),
                                                  (0x4c2c04,0x60,1),(0x4c2c04,0x7c,2))):
        stub = 0x388e80 + 16*i
        body += write(stub, probe.assemble(f"xor %eax,%eax;ret ${4*count}"))
        body += f"mov {device},%eax;mov (%eax),%eax;movl ${stub},{offset}(%eax)\n"
    if near:
        body += call(0x4253ec, 1, 24, 57, 0)
        body += poke(things+124+4, 28 | (58 << 16), 4)
        body += call(0x425210, 1, 28, 58, 0)
    body += poke(0x544124, balance, 4)
    body += poke(u+21, 105, 1) + poke(u+2, 1, 2) + poke(u+12, home, 4)
    body += poke(t+9, 0, 1) + f"orb ${3 if selected else 2},{t+16}\n"
    body += "mov $16,%eax; 7: push %eax\n" + tick + sample + "pop %eax; dec %eax; jnz 7b\n"
    data = loaded["original"](0, render="sequence", variable_pitch=True, scenario=level,
        ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84,5,4),
        after_presentation=body, extra_modules=(archive,), timeout=90,
        extra_stubs={"MessageBoxA":"push $0x388900; ret", "DefWindowProcA":"xor %eax,%eax;ret $16",
                     "MapVirtualKeyA":keys, "SetCursor":"xor %eax,%eax;ret $4"})
    assert data[:64].split(b"\0")[0] == b"Using old dinge vermin code\n\nContinue game?"
    assert data[64:84].split(b"\0")[0] == b"Warning message"
    assert data[84:88] == struct.pack("<I", 0x44)
    if answer == 7:
        assert len(data) == 88 + row.size + 1 and data[-1] == 1
        data = data[:-1]
    else:
        assert len(data) == 88 + 17 * row.size
    return list(row.iter_unpack(data[88:]))


cases = [(7,0,500,0,27),(7,1,500,1,30),(6,0,500,0,27),(6,0,500,1,30)]
cases += [(6,1,b,s,x) for b in (0,50,500) for s,x in ((0,27),(1,30))]
variants = [(*case, 1) for case in cases]
variants += [(*cases[i], 0) for i in (0, 2, 3, 8, 9)]
for answer, near, balance, selected, x, exclusive in variants:
    home = x | (58 << 16)
    rows = capture(answer, near, balance, selected, home, exclusive)
    assert rows[0][4:8] == (balance, 0, 0, 105)
    if answer == 6:
        value = min(109, balance) if near else 0
        assert rows[1][4:8] == (balance - value, value, 671 if near else 0, 106)
    print(f"    {{{answer}, {near}, {balance}, {selected}, 0x{home:08x}, {exclusive}, {{")
    for values in rows:
        print("        {" + ", ".join(f"0x{n:08x}" for n in values[:5]) + "},")
    print("    }},", flush=True)
