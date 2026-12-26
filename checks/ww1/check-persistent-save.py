#!/usr/bin/env python3
"""F1 briefing Save with repeated low-level write failures and No up to the final Yes."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
f = runpy.run_path(str(here / "menu-display.py"))
menu, probe, loaded, poke, emit = (f[k] for k in ("menu","probe","loaded","poke","emit"))
control, stream, buffer, copied = 0x38a000,0x38a100,0x38a200,0x350000
write, box, stop = 0x38a400,0x38a600,0x38aa00
fields = ((0x4b25a4,4),(0x4b74b8,5),(0x4b2744,4),(0x4c2c24,1),(0x4c2d57,1),(0x4c2b2c,4),
          (0x4b271c,6),(0x4b33c4,4),(0x4c29ec,4))
size = sum(n for a,n in fields)


def install():
    stubs = dict(menu["STUBS"])
    stubs["MapVirtualKeyA"] = runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"]
    stubs["timeGetTime"] = "mov 0x4c29ec,%eax;ret"
    for name,n in (("CreatePalette",1),("GetDC",1),("SelectPalette",3),("RealizePalette",1),
                   ("CreateDIBitmap",6),("ReleaseDC",2),("DeleteObject",1),("GetSaveFileNameA",1)):
        stubs[name] = f"mov $1,%eax;ret ${4*n}"
    probe.put(f["front"]+0x108,struct.pack("<I",0x388b60))
    probe.put(0x388b60,probe.assemble("xor %eax,%eax;ret $4"))
    probe.put(0x41051c,f["report_error"])
    probe.put(0x49a35e,probe.assemble("xor %eax,%eax;ret"))
    probe.put(0x49aa70,probe.assemble(f"mov ${stream},%eax;ret"))
    # Binary, writable, one-byte buffer. Every nonempty fwrite reaches
    # 0x49d01a after locking. Use a negative result on every device call
    # after the limit, including the tail of an initially partial item.
    probe.put(stream,struct.pack("<6I",buffer,0,buffer,0x42,17,1))
    probe.put(0x4ba774,struct.pack("<2I",buffer+4,buffer+4))
    probe.put(buffer+4,b"\xc3")
    probe.jump(0x49d01a,write)
    probe.put(write,probe.assemble(f"""
        cmpl $17,%eax
        jne 4f
        incl {control}
        mov {control},%eax
        cmp {control+4},%eax
        jb 1f
        ja 3f
        mov {control+8},%eax
        test %eax,%eax
        je 3f
        cmp %ebx,%eax
        jae 4f
        jmp 2f
    1:  mov %ebx,%eax
    2:  pushal
        mov %edx,%esi
        mov {control+12},%edi
        mov %eax,%ecx
        rep movsb
        mov %edi,{control+12}
        popal
        ret
    3:  mov $-1,%eax
        ret
    4:  ud2
    """))
    crc, output = loaded["install_crc"]()
    snapshot = "".join(emit(a,n) for a,n in fields)
    for page in (f["front"],f["back"]):
        snapshot += f"mov {page+4},%esi;mov $307200,%ecx;mov $-1,%eax;mov ${crc},%ebx;call *%ebx\n{output}"
    stubs["MessageBoxA"] = f"push ${box};ret"
    probe.put(box,probe.assemble(f"""
        pushal
        mov $0xe9,%dx
        mov 40(%esp),%esi
        mov $96,%ecx
        rep outsb
        mov 44(%esp),%esi
        mov $32,%ecx
        rep outsb
        lea 48(%esp),%esi
        mov $4,%ecx
        rep outsb
        {emit(control,16)}
        {emit(stream+12,4)}
        {snapshot}
        popal
        mov $7,%eax
        decl {control+16}
        jnz 1f
        dec %eax
    1:  ret $16
    """))
    probe.jump(0x49a37f,stop)
    probe.put(stop,probe.assemble(f"""
        mov $0xe9,%dx
        mov $0xd7,%al
        out %al,%dx
        mov ${copied},%esi
        mov {control+12},%ecx
        sub %esi,%ecx
        rep outsb
        mov $1,%eax
        out %eax,$0xf4
        hlt
    """))
    return stubs


def sample(stubs,first,partial,prompts):
    probe.put(control,struct.pack("<5I",0,first,partial,copied,prompts))
    body = f["body"] + poke(0x4c2bf0,640,4)+poke(0x4c2bec,480,4)+menu["call"](0x41f454,1)
    body += menu["tick"](menu["MAIN"],0)+menu["message"](0x100,0x70,1)+menu["tick"](menu["OPTIONS"],62)
    for point in ((375,420),(580,380)):
        for msg in (0x200,0x201,0x202):
            body += menu["pointer"](msg,point)
        if point[0] == 375:
            body += menu["tick"](menu["BRIEFING"],124)
    data = probe.run(body,stubs=stubs,modules=f["modules"],timeout=90)
    stride = 152+size+8
    assert data[prompts*stride] == 0xd7, (len(data),stride,data[:96])
    saved = data[prompts*stride+1:]
    if first > 2:
        assert saved[:10] == b"WARSAV\x01\x00\x00\x00"
    rows = []
    for i in range(prompts):
        row = data[i*stride:(i+1)*stride]
        body,title,style,calls,index,part,end,flags = struct.unpack_from("<96s32s6I",row)
        body = body.split(b"\0",1)[0]
        title = title.split(b"\0",1)[0]
        assert title == b"An ERROR has occurred" and style == 0x14 and body.endswith(b"\n\nAbort game?")
        assert (calls,index,part,end) == (first+i+bool(partial),first,partial,copied+len(saved))
        assert flags & 0x20
        front,back = struct.unpack_from("<2I",row,-8)
        rows.append((first,partial,prompts,i,len(saved),zlib.crc32(saved),zlib.crc32(body),
                     zlib.crc32(row[152:-8]),front,back))
        print(first,i,body.split(b"\n")[0])
    return rows,saved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    parser.add_argument("--compare",type=Path,help="Directory of observed prefix files named by first write")
    args = parser.parse_args()
    stubs = install()
    lines = ["// Generated by checks/ww1/check-persistent-save.py --generate"]
    for case in ((1,0,6),(6,0,12),(25,1,4),(9243,0,3)):
        rows,data = sample(stubs,*case)
        for row in rows:
            lines.append("    {"+", ".join(map(str,row[:5]))+", "+", ".join(f"{v:#010x}" for v in row[5:])+"},")
        if args.compare:
            assert data == (args.compare/f"{case[0]}.sav").read_bytes()
        print("PASS persistent save",case,len(data),hex(zlib.crc32(data)))
    result = "\n".join(lines)+"\n"
    if args.generate:
        args.generate.write_text(result)
    else:
        assert result == (here.parents[1]/"source/ww1/core/persistent_save_refs.inc").read_text()


if __name__ == "__main__":
    main()
