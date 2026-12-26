#!/usr/bin/env python3
"""Replay page zero briefing dialogs and the native stream in WW.EXE."""
from pathlib import Path
import argparse
import os
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
parser.add_argument("--compare", type=Path)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--short-write", action="store_true")
mode.add_argument("--roster", type=int, choices=(2, 6))
args = parser.parse_args()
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
failure = ""
if args.short_write:
    probe.put(0x41051c, fixture["report_error"])
    probe.put(0x49a35e, probe.assemble("xor %eax,%eax;ret"))
    stubs["MessageBoxA"] = """
        pushal
        mov $0xe9,%dx
        mov 40(%esp),%esi
        mov $64,%ecx
        rep outsb
        popal
        mov $7,%eax
        ret $16
    """
    probe.put(0x388b24, struct.pack("<I", 6))
    failure = "decl 0x388b24;jnz 2f;xor %eax,%eax;ret;2:"
probe.put(0x49ad84,probe.assemble(f"""
    {failure}
    pushal
    mov %eax,%esi
    mov 0x388b08,%edi
    mov %edx,%ecx
    imul %ebx,%ecx
    lea (%edi,%ecx),%eax
    cmp 0x388b10,%eax
    ja 1f
    cld
    rep movsb
    mov %edi,0x388b08
    popal
    mov %ebx,%eax
    ret
1:  popal
    xor %eax,%eax
    ret
"""))
crc, output = loaded["install_crc"]()
stubs["CreateDIBitmap"] = f"""
    pushal
    mov 48(%esp),%esi
    mov $307200,%ecx
    mov $-1,%eax
    mov ${crc},%ebx
    call *%ebx
    {output}
    popal
    mov $1,%eax
    ret $24
"""
for name in ("GetOpenFileNameA","GetSaveFileNameA"):
    stubs[name] = "mov 0x388b20,%eax;ret $4"
body += """
    mov $0x100000,%eax
    mov $0x49a397,%edx
    call *%edx
    mov %eax,0x388b04
    mov %eax,0x388b08
    mov %eax,0x388b0c
    add $0x100000,%eax
    mov %eax,0x388b10
"""
body += poke(0x4c2bf0,640,4) + poke(0x4c2bec,480,4) + menu["call"](0x41f454,1)
body += menu["tick"](menu["MAIN"],0) + menu["message"](0x100,0x70,1)
body += menu["tick"](menu["OPTIONS"],62)
for msg in (0x200,0x201,0x202):
    body += menu["pointer"](msg,(375,420))
body += menu["tick"](menu["BRIEFING"],124)
fields = [(0x4b25a4,4),(0x4b6e84,8),(0x4b74b8,5),(0x4b6f1c,1),(0x4b2744,4),
          (0x4b33c4,4),(0x4c2c24,1),(0x5e1d02,1),(0x4b271c,6),(0x4c29ec,4)]
if args.roster:
    # The sparse and full fixtures from check-briefing-roster.py.
    slots, marks = (129, 128) if args.roster == 2 else (255, 255)
    body += poke(0x4b66e8, args.roster, 4)
    for i, kind in enumerate((12,22,32,42,52,55,58,61)):
        body += poke(0x5e18a0+124*i, kind, 1)
        body += poke(0x5e18a0+124*i+1, 2, 1) + poke(0x5e18a0+124*i+24, 1, 1)
        body += poke(0x5e14e0+120*i+43, 77+i, 1)
        body += poke(0x4b6f20+4*i, slots >> i & 1, 4)
        body += poke(0x4b6f40+4*i, marks >> i & 1, 4)
    body += menu["tick"](menu["BRIEFING"],186)
    fields += [(0x4b66e8,4),(0x4b6f20,68),(0x5e14e0,960),(0x5e18a0,992)]
sample = "".join(emit(a,n) for a,n in fields)
for page in (front,fixture["back"]):
    sample += f"mov {page+4},%esi;mov $307200,%ecx;mov $-1,%eax;mov ${crc},%ebx;call *%ebx\n" + output
cases = [(380,1)] if args.short_write else [(380,0),(355,0),(380,1),(355,1)]
if args.roster:
    cases = [(380,1),(355,1)]
for i,(y,accept) in enumerate(cases):
    if args.roster and i:
        body += poke(0x4b66e8, 0, 4)
        for at, size in fields[-3:]:
            body += f"mov ${at},%edi;mov ${size},%ecx;xor %eax,%eax;rep stosb\n"
    body += poke(0x388b20,accept,4)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(580,y))
    body += sample + menu["tick"](menu["BRIEFING"],(248 if args.roster else 186)+62*i) + sample
if args.roster:
    # 0x447572 calls 0x469884 without arguments. Prepare one marker
    # for each selected slot, leaving the restored roster untouched.
    placed = [(0x4b6f20,68),(0x5e14e0,960),(0x5e18a0,992)]
    for i in range(marks.bit_count()):
        t, u = 0x5044a0+124*(101+i), 0x4ea7a0+120*(36+i)
        body += poke(t+1,2,1)+poke(t+2,36+i,2)+poke(t+4,30+i,2)
        body += poke(t+6,50+i,2)+poke(t+14,201+i,2)+poke(t+24,90+i,1)
        placed.extend([(t,124),(u,120)])
    body += "mov $0x469884,%eax; call *%eax\n"
    body += "".join(emit(a,n) for a,n in placed)
body += emit(0x388b04,12) + """
    mov 0x388b04,%esi
    mov 0x388b08,%ecx
    sub %esi,%ecx
    mov $0xe9,%dx
    rep outsb
"""
os.environ["QEMU_MEMORY"] = "288"
data = probe.run(body, stubs=stubs,modules=modules,timeout=120)
n = sum(size for _,size in fields)
option = " --short-write" if args.short_write else ""
if args.roster:
    option = f" --roster {args.roster}"
rows = [f"// Generated by checks/ww1/check-briefing-files.py{option} --generate"]
for y,accept in cases:
    values = [y,accept,struct.unpack_from("<I",data)[0]]
    data = data[4:]
    if args.short_write:
        assert data[:64].split(b"\0")[0] == b"could not write base set array (03 1)\n\nAbort game?", data[:64]
        data = data[64:]
    for step in range(2):
        values.append(zlib.crc32(data[:n]))
        values.extend(struct.unpack_from("<II",data,n))
        data = data[n+8:]
    rows.append("    {" + ", ".join(map(hex,values)) + "},")
if args.roster:
    size = sum(n for _, n in placed)
    records, data = data[:size], data[size:]
    for i in range(marks.bit_count()):
        at = 2020 + 244*i
        slot = 7 if args.roster == 2 else i
        assert records[at+124+43] == 77+slot and records[at+124+83] == slot+1
        assert struct.unpack_from("<HHH", records, at+2) == (36+i,30+i,50+i)
    assert zlib.crc32(records) == {2: 0x0efbe342, 6: 0xdf6516a9}[args.roster]
start,end,cursor = struct.unpack_from("<III",data)
stream = data[12:]
assert end == start + len(stream)
if args.short_write:
    assert cursor == start
    assert len(stream) == 879168 and zlib.crc32(stream) == 0xc529afb7
else:
    assert cursor == end
    assert len(stream) == 879169
    if args.roster:
        assert zlib.crc32(stream) == {2: 0x0829ffa2, 6: 0xa6ad4580}[args.roster]
    else:
        assert zlib.crc32(stream) == 0xf4427b46
if args.compare:
    other = args.compare.read_bytes()
    assert len(other) == len(stream)
    if stream != other:
        raise AssertionError(next(i for i,(a,b) in enumerate(zip(stream,other)) if a != b))
result = "\n".join(rows)+"\n"
if args.generate:
    args.generate.write_text(result)
else:
    name = f"roster{args.roster}" if args.roster else "short" if args.short_write else "files"
    assert result == Path(__file__).resolve().parents[2].joinpath(f"source/ww1/core/briefing_{name}_refs.inc").read_text()
print("PASS WW.EXE briefing files",len(stream))
