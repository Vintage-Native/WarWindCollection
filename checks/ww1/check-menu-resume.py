#!/usr/bin/env python3
"""Load a Level 1 save from the main menu, campaign options or briefing."""
from pathlib import Path
import argparse
import os
import runpy
import struct
import sys
import tempfile
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate",type=Path)
parser.add_argument("--requests", action="store_true", help="resume with two pending route requests")
parser.add_argument("--briefing", action="store_true", help="load a briefing save")
origin = parser.add_mutually_exclusive_group()
origin.add_argument("--from-campaign", action="store_true", help="open Load on campaign options")
origin.add_argument("--from-briefing", action="store_true", help="open Load on the briefing screen")
parser.add_argument("--warnings", action="store_true", help="accept both header warnings in fullscreen")
args = parser.parse_args()
if args.briefing:
    if args.requests:
        parser.error("--requests requires a mission save")
    sys.argv = sys.argv[:1]
    stream = runpy.run_path(str(Path(__file__).with_name("check-briefing-files.py")))["stream"]
else:
    sys.argv.append("--campaign")
    stream = runpy.run_path(str(Path(__file__).with_name("check-save.py")))["stream"]
# The save replay patched DirectDraw and notice entry points in its own guest.
del sys.modules["qemu_probe"]

fixture = runpy.run_path(str(Path(__file__).with_name("menu-display.py")))
menu, probe, poke, emit, body, front, modules = (
    fixture[k] for k in ("menu", "probe", "poke", "emit", "body", "front", "modules"))
loaded = menu["loaded"]
probe.put(0x419880, fixture["draw_things"])
stubs = dict(menu["STUBS"])
stubs["timeGetTime"] = "mov 0x4c29ec,%eax;ret"
for name, n in [("CreatePalette",1),("GetDC",1),("SelectPalette",3),("RealizePalette",1),
                ("CreateDIBitmap",6),("ReleaseDC",2),("DeleteObject",1),("GetOpenFileNameA",1),
                ("SetThreadPriority",2),("CreateThread",6)]:
    stubs[name] = f"mov $1,%eax;ret ${4*n}"
stubs["MapVirtualKeyA"] = runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]
probe.put(front+0x108,struct.pack("<I",0x388b60))
probe.put(0x388b60,probe.assemble("xor %eax,%eax;ret $4"))
probe.put(0x49aa70,probe.assemble("mov $0x388b00,%eax;ret"))
probe.put(0x49b0a0,probe.assemble("xor %eax,%eax;ret"))
probe.put(0x49ab5c,probe.assemble("""
    pushal
    mov %eax,%edi
    mov 0x388b0c,%esi
    mov %edx,%ecx
    imul %ebx,%ecx
    lea (%esi,%ecx),%eax
    cmp 0x388b08,%eax
    ja 1f
    cld
    rep movsb
    mov %esi,0x388b0c
    popal
    mov %ebx,%eax
    ret
1:  popal
    xor %eax,%eax
    ret
"""))
body += f"""
    mov {probe.MBI},%eax
    mov 24(%eax),%eax
    mov 48(%eax),%edx
    mov %edx,0x388b0c
    mov 52(%eax),%edx
    mov %edx,0x388b08
"""
body += poke(0x4c2bf0,640,4) + poke(0x4c2bec,480,4)
if args.warnings:
    stream = b"BADHDR" + struct.pack("<I",2) + stream[10:]
    probe.put(0x41051c,fixture["report_error"])
    probe.put(0x49a35e,probe.assemble("xor %eax,%eax;ret"))
    warnings = runpy.run_path(str(Path(__file__).with_name("save-warning-display.py")))
    stubs["MessageBoxA"] = warnings["install"](probe)
    # DirectDraw in exclusive mode, surfaces retained during the OS dialog.
    body += poke(0x4c2c08,1,4)
    for i,(slot,n) in enumerate(((front+0x510+0x28,1),(front+0x510+0x50,3),
                                 (front+0x100+0x60,1),(front+0x100+0x7c,2))):
        at = 0x388c00 + 16*i
        probe.put(slot,struct.pack("<I",at))
        probe.put(at,probe.assemble(f"xor %eax,%eax;ret ${4*n}"))
body += menu["call"](0x41f454,1)
if args.from_campaign:
    body += menu["tick"](menu["MAIN"],0) + menu["message"](0x100,0x70,1)
    body += menu["tick"](menu["OPTIONS"],62)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(501,85))
elif args.from_briefing:
    body += menu["tick"](menu["MAIN"],0) + menu["message"](0x100,0x70,1)
    body += menu["tick"](menu["OPTIONS"],62)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(375,420))
    body += menu["tick"](menu["BRIEFING"],124)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(580,355))
else:
    body += menu["pointer"](0x200,(100,240)) + menu["tick"](menu["MAIN"],62)
    body += menu["pointer"](0x201,(100,240)) + menu["pointer"](0x202,(100,240))
body += emit(0x388b08,8) + emit(0x5e1dc0,4)
fields = [(0x4b25a4,4),(0x4b6e84,8),(0x4b7704,4),(0x4b6e98,12),(0x556984,5),(0x4b76bb,1),
          (0x4c2c24,1),(0x542530,4),(0x4b33c4,4),(0x4b2744,16),(0x4b271c,12),
          (0x5440dd,1),(0x5440e2,4),(0x50451c,2),(0x57a990,0x4800),(0x545610,0x10e00),
          (0x61a150,112),(0x5425b8,0x1a5e),(0x5440f8,3084),(0x4d5b78,0x4800),(0x4f1f28,0x12000)]
snapshot = "".join(emit(a,n) for a,n in fields)
snapshot += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;movw $0xe9,%dx;rep outsb\n"
for page in (front,fixture["back"]):
    snapshot += f"mov {page+4},%esi;mov $307200,%ecx;mov $0xe9,%dx;rep outsb\n"
tick = loaded["timer_tick"]()
if args.briefing:
    tick = "addl $62,0x4c29ec\n" + menu["call"](menu["BRIEFING"],0x1401)
body += snapshot + (tick+snapshot)*4
os.environ["QEMU_MEMORY"] = "288"
with tempfile.TemporaryDirectory() as directory:
    save = Path(directory) / "campaign.sav"
    save.write_bytes(stream)
    data = probe.run(body, stubs=stubs,modules=[*modules,save],timeout=120)
if args.warnings:
    restored = 0xa308a715 if args.from_briefing else 0xdd365a7d if args.from_campaign else 0x8946d210
    data = warnings["check_dialogs"](data, restored)
end,cursor,head = struct.unpack_from("<III",data)
assert end == cursor and head == 0
data = data[12:]
different_pages = args.warnings and args.briefing and args.from_briefing
flags = (" --briefing" if args.briefing else "") + (" --from-briefing" if args.from_briefing else "")
if args.from_campaign:
    flags += " --from-campaign"
if different_pages:
    flags += " --warnings"
rows = ["// Generated by checks/ww1/check-menu-resume.py" + flags + " --generate"]
for step in range(5):
    n = sum(size for _, size in fields)
    state = data[:n]
    rng, = struct.unpack_from("<I",data,n)
    data = data[n+4:]
    assert len(data) >= 614400
    values = (zlib.crc32(state),rng,zlib.crc32(data[:307200]),zlib.crc32(data[307200:614400]))
    rows.append("    {" + ", ".join(map(hex,values)) + "},")
    data = data[614400:]
assert not data
output = "\n".join(rows)+"\n"
if args.generate:
    args.generate.write_text(output)
else:
    source = "briefing" if args.from_briefing else "campaign" if args.from_campaign else "menu"
    target = "warning" if different_pages else "briefing" if args.briefing else "resume"
    assert output == Path(__file__).resolve().parents[2].joinpath(f"source/ww1/core/{source}_{target}_refs.inc").read_text()
print("PASS WW.EXE load replay")
