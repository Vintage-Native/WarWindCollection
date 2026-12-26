#!/usr/bin/env python3
"""Generate pause_restart_refs.inc for Level 1 Restart Scenario."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
write = loaded["startup"]["poke_bytes"]
setup = p["palette"] + p["setup"] + menu["bind_archive_module"](3,4)
setup += write(0x41468c,probe.get(0x41468c,5))
setup += f"orb $1,{p['t']+16}\n"
# Record the two EAX requests at the loaded mission logger's music boundary.
music = probe.assemble("pushal;push %eax;mov %esp,%esi;mov $4,%ecx;mov $0xe9,%dx;"
                       "rep outsb;pop %eax;popal;ret")
record = write(0x388a00,music) + poke(0x47c854,0xe9,1) + poke(0x47c855,(0x388a00-0x47c859)&0xffffffff,4)
# Spare CRT slot for the second LEVELS.DAT open (see check-result-display.py).
setup += """
    movl 0x61de1c,%ecx
    movl 0x61de20,%esi
    movl $0x389000,%edi
    rep movsl
    movl $0,(%edi)
    movl $0x389000,0x61de20
    incl 0x61de1c
"""
ranges = [(0x4b25a4,4),(0x4b6e84,4),(0x4b7704,4),(0x4b76f4,12),(0x4b7744,4),
          (0x4b2744,4),(0x4b274c,2),(0x4b2640,2),(0x4b60ee,2),(0x4b6168,2),
          (0x4b26ca,2),(0x4b3ae4,4),(0x4b2648,4),(0x4b6594,140),(0x542530,4),
          (0x5440e2,4),(0x544124,16),(0x4c2c24,1),(0x4c2d57,1),(0x4b2638,4),
          (0x4d5b78,0x4800),(0x4f1f28,0x12000)]
sample = "".join(emit(a,n) for a,n in ranges) + p["tail"] + p["frame"] + emit(loaded["MINIMAP"],0x3000)
size = sum(n for _,n in ranges)+8+0x3000
stubs = {**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"],
         "RegOpenKeyExA":"movl 20(%esp),%eax;movl $1,(%eax);xor %eax,%eax;ret $20",
         "RegQueryValueExA":"movl 20(%esp),%eax;movl $0,(%eax);xor %eax,%eax;ret $24",
         "RegCloseKey":"xor %eax,%eax;ret $4"}
for delay in (1,10):
    body = setup + p["tick"]*delay + p["key"](0x100,ord("Q"),1) + p["tick"] + p["menu_tick"]*2
    body += menu["pointer"](0x200,(300,210)) + menu["pointer"](0x201,(300,210)) + menu["pointer"](0x202,(300,210))
    body += p["menu_tick"] + menu["pointer"](0x200,(280,260)) + p["menu_tick"]
    body += poke(0x4b76b4,5,1) + poke(0x544124,12345,4)
    if delay == 10:
        body += poke(0x4b659a,0x00010201,4) + poke(0x4b659a+130,0x01010201,4)
    body += menu["pointer"](0x201,(280,260)) + record + menu["pointer"](0x202,(280,260)) + sample
    body += (p["tick"] + sample)*3
    data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
        extra_stubs=stubs,timeout=40)
    assert len(data)==8+4*size, (len(data),size,data[:20].hex())
    assert struct.unpack_from("<2I",data)==(0xffffffff,5)
    data = data[8:]
    print(f"    {{{delay}, {{{{")
    for step in range(4):
        block,data = data[:size],data[size:]
        rng,pixels = struct.unpack("<II",block[-0x3008:-0x3000])
        print(f"        {{0x{zlib.crc32(block[:-0x3008]):08x}, 0x{rng:08x}, 0x{pixels:08x}, 0x{zlib.crc32(block[-0x3000:]):08x}}},")
    print("    }}},")
