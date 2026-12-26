#!/usr/bin/env python3
"""Level 1 pause menu through native file dialog cancellation and successful save."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p = c["p"]
probe, loaded, menu, emit = (p[k] for k in ("probe", "loaded", "menu", "emit"))
back = loaded["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
ranges = [(0x4b6e84,4),(0x4b76f4,12),(0x4b7708,4),(0x4b76bb,1),(0x61a1e0,4),
          (0x4c2c24,1),(0x5e1d97,1),(0x542530,4),(0x4b33c4,4)]
sample = "".join(emit(a,n) for a,n in ranges) + p["tail"] + pages
stubs = dict(menu["STUBS"])
stubs["MapVirtualKeyA"] = runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]
for name,n in [("CreatePalette",1),("GetDC",1),("SelectPalette",3),("RealizePalette",1),
               ("CreateDIBitmap",6),("ReleaseDC",2),("DeleteObject",1)]:
    stubs[name] = f"mov $1,%eax;ret ${4*n}"
stubs["CreateDIBitmap"] = "pushal;" + p["frame"].replace(f"mov {p['front']},%esi","mov 48(%esp),%esi") + "popal;mov $1,%eax;ret $24"
for name in ("GetSaveFileNameA","GetOpenFileNameA"):
    stubs[name] = """
        pushal
        mov 36(%esp),%esi
        mov $76,%ecx
        mov $0xe9,%dx
        rep outsb
        mov 36(%esp),%ebx
        mov 12(%ebx),%esi
        mov $55,%cl
        rep outsb
        mov 48(%ebx),%esi
        mov $33,%cl
        rep outsb
        mov 44(%ebx),%esi
        mov $7,%cl
        rep outsb
        mov 60(%ebx),%esi
        mov $4,%cl
        rep outsb
        popal
        xor %eax,%eax
        ret $4
    """
for y, accept in ((130, False), (150, False), (130, True)):
    body = c["setup"] + menu["bind_archive_module"](3,4)
    body += p["poke"](0x4c2bf0,640,4) + p["poke"](0x4c2bec,480,4)
    if accept:
        # Return success, then run the real writer with an in-memory CRT sink.
        stubs["GetSaveFileNameA"] = stubs["GetSaveFileNameA"].replace("xor %eax,%eax", "xor %eax,%eax;inc %eax")
        put = loaded["startup"]["poke_bytes"]
        body += put(0x4b6e98,bytes(4)) + p["poke"](0x4b6f1c,3,1)
        body += put(0x54410d,menu["resource_string"](p["archive"].read_bytes(),0x439)+b"\0")
        body += put(0x49aa70,probe.assemble("mov $0x388b00,%eax;ret"))
        body += put(0x49b0a0,probe.assemble("xor %eax,%eax;ret"))
        body += put(0x49ad84,probe.assemble("""
            pushal
            mov %eax,%esi
            mov %edx,%ecx
            imul %ebx,%ecx
            mov $0xe9,%dx
            cld
            rep outsb
            popal
            mov %ebx,%eax
            ret
        """))
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(300,y)) + sample
    body += (p["menu_tick"] + sample)*2
    data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
        ground_click=False,reset_visibility=True,after_click=p["poke"](0x4b6e84,5,4),
        after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
        extra_stubs=stubs,timeout=45)
    n = sum(size for _,size in ranges)
    at = 2*(n+12)
    bitmap, = struct.unpack_from("<I",data,at)
    fields = struct.unpack_from("<19I",data,at+4)
    assert fields[0] == 76 and fields[7:9] == (0x4b48e2 if y == 130 else 0x4b49e6,260)
    assert fields[13] == 0x28080e
    dialog = data[at+80:at+179]
    assert dialog.endswith(b"SAVES\\\0SAV\0")
    if accept:
        stream = data[at+179:at+179+889643]
        assert stream[:10] == b"WARSAV" + struct.pack("<I",1)
        print("// original save CRC32",hex(zlib.crc32(stream)))
        data = data[:at+179] + data[at+179+len(stream):]
    print(f"    {{{y}, {str(accept).lower()}, 0x{bitmap:08x}, 0x{zlib.crc32(dialog):08x}, {{{{")
    data = data[:at]+data[at+179:]
    for step in range(5):
        rng,front,back = struct.unpack_from("<3I",data,n)
        print(f"        {{0x{zlib.crc32(data[:n]):08x}, 0x{rng:08x}, 0x{front:08x}, 0x{back:08x}}},")
        data = data[n+12:]
    print("    }}},")
    assert not data
