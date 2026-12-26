"""Two-buffer DirectDraw fixture for the original main menu and campaign options."""
import os
from pathlib import Path
import runpy
import struct

menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
probe, loaded, terrain = (menu[k] for k in ("probe", "loaded", "terrain"))
poke, emit, call = (menu[k] for k in ("poke", "emit", "call"))
archives = (0, 1, 4)
modules = [probe.app / "Data" / f"RES.{n:03d}" for n in archives]
os.environ["QEMU_MEMORY"] = str(64 + (sum(p.stat().st_size for p in modules) >> 20))
restore = {a:probe.get(a,5) for a in (0x413c40,0x413ab4,0x413e30)}
report_error = probe.get(0x41051c, 5)
draw_things = probe.get(0x419880, 5)  # Restore for gameplay after a main-menu load.
body = menu["prepare_display"](archives)
for address, code in restore.items():
    probe.put(address, code)
screen = loaded["FRAME_SCREEN"]
front, back = screen, screen+0xc00
terrain["install_tile_decoder"](screen, variable_pitch=True)
probe.put(screen+0x100+0x2c, struct.pack("<I",screen+0xd00))
probe.put(screen+0xd00,probe.assemble(f"""
    incl {loaded['FLIP_COUNT']}
    movl {back+4},%eax
    xchgl %eax,{front+4}
    movl %eax,{back+4}
    xorl %eax,%eax
    ret $12
"""))
for obj, pixels in ((front,loaded["PRESENTED_PIXELS"]), (back,loaded["BACKBUFFER_PIXELS"])):
    probe.put(obj,struct.pack("<3I",screen+0x100,pixels,640))
    probe.put(pixels,bytes(640*480))
body += poke(0x4c2c04,front,4) + poke(0x4c2dad,2,1) + poke(0x4c2dae,0,1)
body += poke(0x4c2130,0,4)+poke(0x4c2134,639,4)+poke(0x4c2138,0,4)+poke(0x4c213c,479,4)
body += poke(0x4c2c24,0,1)+poke(0x4b66ec,1,4)+call(0x415a68)
