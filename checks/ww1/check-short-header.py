#!/usr/bin/env python3
"""Truncated save headers after the original menu or briefing cleanup, with Watcom fread."""
import argparse
import runpy
import struct
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
f = runpy.run_path(str(here / "menu-display.py"))
menu, probe, loaded, poke, emit = (f[k] for k in ("menu","probe","loaded","poke","emit"))
copied, box, stop = 0x38a000,0x38a400,0x38aa00
buffer = 0x38ad00
valid = b"WARSAV\x01\0\0\0"
fields = ((0x4b25a4,4),(0x4b6e84,8),(0x4c2c24,1),(0x4c2d57,1),(0x4c2b2c,4),(0x4b271c,6),(0x4c29ec,4))
size = sum(n for a,n in fields)


def install(records=False,clears=()):
    stubs = dict(menu["STUBS"])
    stubs["MapVirtualKeyA"] = runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"]
    stubs["timeGetTime"] = "mov 0x4c29ec,%eax;ret"
    for name,n in (("CreatePalette",1),("GetDC",1),("SelectPalette",3),("RealizePalette",1),
                   ("CreateDIBitmap",6),("ReleaseDC",2),("DeleteObject",1),("GetOpenFileNameA",1)):
        stubs[name] = f"mov $1,%eax;ret ${4*n}"
    probe.put(f["front"]+0x108,struct.pack("<I",0x388b60))
    probe.put(0x388b60,probe.assemble("xor %eax,%eax;ret $4"))
    # Retained DD surfaces in exclusive display mode, as in check-menu-resume.
    front = f["front"]
    for i,(slot,n) in enumerate(((front+0x538,1),(front+0x560,3),(front+0x160,1),(front+0x17c,2))):
        at = 0x388c00 + 16*i
        probe.put(slot,struct.pack("<I",at))
        probe.put(at,probe.assemble(f"xor %eax,%eax;ret ${4*n}"))
    probe.put(0x41051c,f["report_error"])
    probe.put(0x49a35e,probe.assemble("xor %eax,%eax;ret"))
    probe.put(0x4ba774,struct.pack("<2I",buffer+16,buffer+16))
    probe.put(buffer+16,b"\xc3")
    probe.put(0x49ce2d,probe.assemble("xor %eax,%eax;ret"))
    if records:
        # Keep the header reader untouched. It leaves the first two local
        # words used by 0x444bd4. Capture them before the interrupted read.
        # Tag both ends of each selected table on the first set read.
        # Record the two bytes when its own header is reached.
        tag = ""
        for start,end in clears:
            tag += f"""
                cmp $0x4da4e0,%edx
                jne 2f
                movb $0xa5,{start}
                movb $0x5a,{end}
            2:  cmp ${start},%edx
                jne 3f
                movb {start},%al
                movb %al,0x38a00c
                movb {end},%al
                movb %al,0x38a00d
            3:
            """
        probe.put(0x38d400,probe.assemble(f"""
            cmpl $0,0x38d200
            jne 1f
            mov %eax,0x38d280
            mov (%esp),%eax
            mov %eax,0x38a000
            mov 4(%esp),%eax
            mov %eax,0x38a004
            mov %edx,0x38a008
            {tag}
            mov 0x38d280,%eax
        1:  mov %eax,%edi
            mov %edx,8(%esp)
            push $0x444be0
            ret
        """))
        probe.jump(0x444bda,0x38d400)
    else:
        # Record all 12 local bytes before either read and at both comparisons.
        for i,(at,n) in enumerate(((0x444a2b,7),(0x444a54,5),(0x444aa1,5))):
            saved = probe.get(at,n)
            dest = 0x38ac00+64*i
            probe.jump(at,dest)
            probe.put(dest,probe.assemble(f"""
                pushal
                lea 32(%esp),%esi
                mov ${copied+12*i},%edi
                mov $12,%ecx
                rep movsb
                popal
            """)+saved+probe.assemble(f"push ${at+n};ret"))
    crc, output = loaded["install_crc"]()
    snapshot = "".join(emit(a,n) for a,n in fields)
    for page in (f["front"],f["back"]):
        snapshot += f"mov {page+4},%esi;mov $307200,%ecx;mov $-1,%eax;mov ${crc},%ebx;call *%ebx\n{output}"
    stubs["MessageBoxA"] = f"push ${box};ret"
    # Answer No on the first interrupted record read, then Yes to abort.
    # Header tests continue past warnings and abort at the first record.
    answer = """
        incl 0x38d200
        cmpl $1,0x38d200
        jne 1f
        inc %eax
    """ if records else """
        cmpl $0x14,16(%esp)
        jne 1f
        mov 8(%esp),%edx
        cmpb $67,(%edx)
        jne 1f
        inc %eax
    """
    probe.put(box,probe.assemble(f"""
        pushal
        mov $0xe9,%dx
        mov 40(%esp),%esi
        mov $112,%ecx
        rep outsb
        mov 44(%esp),%esi
        mov $32,%ecx
        rep outsb
        lea 48(%esp),%esi
        mov $4,%ecx
        rep outsb
        {snapshot}
        popal
        mov $6,%eax
        {answer}
    1:  ret $16
    """))
    probe.jump(0x49a37f,stop)
    probe.put(stop,probe.assemble(emit(copied,36)+"mov $1,%eax;out %eax,$0xf4;hlt"))
    return stubs


def record_prompts(length,point,entry,table=None):
    # Each short fread leaves the unread bytes of its own local word.
    if table:
        start,label,unit,limit,expected = table
        if label in (b"thing",b"unit",b"house",b"car"):
            assert entry[12:14] == bytes(2), (label,entry[12:14].hex())
    elif length < 26:
        start,label,unit,limit = 10,b"base set array",1,8
        expected = (0,point[0] | point[1]<<16,0x4da4e0)
    elif length < 42:
        start,label,unit,limit = 26,b"border set array",1,8
        expected = (1,8,0x4da4f0)
    elif length < 18482:
        start,label,unit,limit = 42,b"terrain map",2,0x2400
        expected = (8,0x4da4f0,0x4d5b78)
    else:
        start,label,unit,limit = 18482,b"thing map",2,0x9000
        expected = (2,0x2400,0x4f1f28)
    actual = struct.unpack_from("<3I",entry)
    assert all(want is None or got == want for want,got in zip(expected,actual)), (length,expected,actual)
    words = bytearray(struct.pack("<2I",*expected[:2]))
    words[:length-start] = struct.pack("<2I",unit,limit)[:length-start]
    size,count = struct.unpack("<2I",words)
    if length-start < 4:
        second = label+b" size too large (00)" if size > unit else b"could not read "+label+b" info (01)"
        return [b"could not read "+label+b" info (00)",second]
    second = label+b" size too large (01)" if count > limit else b"Could not read "+label+b" (02\t0)"
    if not count:
        assert label == b"endtimer"
        second = b"could not read timer info (00)"
    return [b"could not read "+label+b" info (01)",second]


def sample(stubs,briefing,length,wrong,cleanup=True,save=None,table=None):
    stream = 0x4ba592 if save else (0x38b100 if briefing else 0x38b000)
    header = bytearray(valid[:length])
    if wrong:
        header[-1] ^= 1
    probe.put(0x49aa70,probe.assemble(f"mov ${stream},%eax;ret"))
    if length >= 10 and not save:
        # First F1 briefing, both arrays empty, followed by terrain metadata.
        sets = struct.pack("<II",1,8)+bytes(8)
        terrain = struct.pack("<II",2,0x2400)+bytes(0x4800)
        header = (valid + sets*2 + terrain + struct.pack("<II",2,0x9000))[:length]
    source = 0x3b0000
    probe.put(stream,struct.pack("<6I",source,length,source,0x41,0,1))
    if not save:
        probe.put(source,bytes(header).ljust(10,b"\xaa"))
    body = f["body"] + poke(0x4c2bf0,640,4)+poke(0x4c2bec,480,4)
    body += poke(0x4c2c08,1,4)+menu["call"](0x41f454,1)
    if briefing == 2:
        body += menu["tick"](menu["MAIN"],0)+menu["message"](0x100,0x70,1)+menu["tick"](menu["OPTIONS"],62)
        point = (501,85)
    elif briefing:
        body += menu["tick"](menu["MAIN"],0)+menu["message"](0x100,0x70,1)+menu["tick"](menu["OPTIONS"],62)
        for msg in (0x200,0x201,0x202):
            body += menu["pointer"](msg,(375,420))
        body += menu["tick"](menu["BRIEFING"],124)
        point = (580,355)
    else:
        body += menu["tick"](menu["MAIN"],62)
        point = (100,240)
    if not cleanup:
        body += poke(0x4b2663,0,1)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,point)
    modules = f["modules"]
    if save:
        # The fourth multiboot module is the complete WW.EXE briefing save.
        # Only the prefix of length bytes is available to the Watcom reader.
        modules = [*modules,save]
        body = f"""
            mov {probe.MBI},%eax
            mov 24(%eax),%eax
            mov 48(%eax),%edx
            mov %edx,{stream}
            mov %edx,{stream+8}
        """ + body
    data = probe.run(body,stubs=stubs,modules=modules,timeout=60)
    stride = 148+size+8
    assert len(data)%stride == 36, (len(data),data[:72])
    if length >= 10:
        prompts = record_prompts(length,point,data[-36:],table)
    else:
        initial,tag,version = struct.unpack_from("<12s12s12s",data,-36)
        assert initial == struct.pack("<3I",0 if cleanup else stream,1,0x415f0f), initial.hex()
        expected = bytearray(initial)
        expected[:min(6,length)] = header[:6]
        assert tag == expected, (tag.hex(),expected.hex())
        expected[8:8+len(header[6:])] = header[6:]
        assert version == expected, (version.hex(),expected.hex())
        prompts = []
        if length < 6:
            prompts.append(b"Could not read save info (00)")
        if tag[:6] != valid[:6]:
            prompts.append(b"This is not a valid save game.")
        prompts.append(b"Could not read save info (01)")
        if version[8:12] != valid[6:]:
            prompts.append(b"Save versions do not sync.  Game may not operate properly.")
        prompts.append(b"could not read base set array info (00)")
    assert len(data) == len(prompts)*stride+36, (len(data),len(prompts))
    rows = []
    for index,prompt in enumerate(prompts):
        entry = data[index*stride:(index+1)*stride]
        body,title,style = struct.unpack_from("<112s32sI",entry)
        body = body.split(b"\0",1)[0]
        title = title.split(b"\0",1)[0]
        assert (style,title) in ((0x14,b"An ERROR has occurred"),(0x44,b"Warning message"))
        assert body == prompt+(b"\n\nAbort game?" if style == 0x14 else b"\n\nContinue game?"),body
        front,back = struct.unpack_from("<2I",entry,-8)
        rows.append((briefing,length,wrong,len(prompts),index,style,zlib.crc32(body),
                     zlib.crc32(entry[148:-8]),front,back))
    print("PASS", ("menu","briefing","campaign")[briefing],length,wrong,len(rows),flush=True)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    parser.add_argument("--records", action="store_true",help="interrupt the size or count read after the header")
    args = parser.parse_args()
    stubs = install(args.records)
    if args.records:
        name = "short_record_refs.inc"
        lines = ["// Generated by checks/ww1/check-short-header.py --records --generate"]
        cases = [(0,start+n,0) for start in (10,26,42,18482) for n in range(8)]
        cases += [(route,n,0) for route in (1,2) for n in (10,14,16,17,30,42,49)]
    else:
        # Skipping the ESI clear at 0x415e24 changes the first DWORD of the
        # signature buffer. Byte 5 still cannot match the installed signature.
        sample(stubs,0,0,0,False)
        name = "short_header_refs.inc"
        lines = ["// Generated by checks/ww1/check-short-header.py --generate"]
        cases = [(route,n,wrong) for route in (0,1) for n in range(10)
                 for wrong in range(2 if n in (6,9) else 1)]
    for case in cases:
        for row in sample(stubs,*case):
            lines.append("    {"+", ".join(map(str,row[:6]))+", "+", ".join(f"{v:#010x}" for v in row[6:])+"},")
    result = "\n".join(lines)+"\n"
    if args.generate:
        args.generate.write_text(result)
    else:
        assert result == (here.parents[1]/"source/ww1/core"/name).read_text()


if __name__ == "__main__":
    main()
