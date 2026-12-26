#!/usr/bin/env python3
"""Run WinMain through the first mission of each campaign with installed archives.

The clock, file mapping, window, sound and movie devices are simulated.
The actual selectors, file readers and menu callbacks run in the guest.
"""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
intro = runpy.run_path(str(here / "check-intro-dispatch.py"))
f, probe, records, poke, emit = (intro[k] for k in ("f","probe","records","poke","emit"))
front, back = f["front"], f["back"]
modules = [probe.app / "Data" / f"RES.{n:03d}" for n in range(5)]
modules.append(probe.app / 'Data/SCENARIO/LEVELS.DAT')
state, sound, code, ring = 0x38b000, 0x388a00, 0x3a0000, 0x360000
fields = intro["state_fields"] + ((0x4b76b0,11),(0x4b26a0,40),(0x4b6e90,8),
            (0x4c2bec,8),(0x4c2bfc,4),(0x4b2744,4),(0x4b6ea4,1),(0x4b263c,4),(0x4c2d8c,33))
size = sum(n for a,n in fields)


# Sound mode, zero-based campaign and requested mission music slot.
# Reuse the same slot in the digital and MIDI cases for each side.
launches = [(mode, 0, 5) for mode in range(6)]
launches += [(mode, side, 5 + side) for side in (1, 2, 3) for mode in (0, 4)]
mci, record_size = 0x38b800, 52

# F1 to F4 with a fresh setting, then the next two choices on F1.
scenarios = ((0,0),(1,0),(2,0),(3,0),(0,1),(0,3))
scenario_fields = ((0x4b66e8,8),(0x4b7704,4),(0x4b6f18,4),(0x4b74b8,24),
                   (0x4b342c,3),(0x544122,1),(0x4b2648,4),(0x4b6f1c,1))


# First tips frame. The last three ranges include player 3's request
# words, construction task 5 and the worker assigned on the F3 map.
tick_fields = ((0x542530,4),(0x5440dd,1),(0x556980,9),(0x4b2744,4),
               (0x59dd82,8),(0x59de03,11),(0x521d60,32))
tier_log, max_calls = 0x38c000, 16


def install_tips(imports):
    probe.put(0x419880,f["draw_things"])
    imports["MapVirtualKeyA"] = runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"]
    # 0x45d39c preserves the searcher at ESP+32 and candidate in EBP.
    # Replay the two instructions before the comparison and record the
    # branch operand for the tier 5 calls, including the original return site.
    probe.put(tier_log,bytes(4+16*max_calls))
    probe.put(0x38bb00,probe.assemble(f"""
        xor %eax,%eax
        mov %bx,%ax
        cmp $5,%eax
        jne 1f
        push %ecx
        push %edx
        mov {tier_log},%ecx
        incl {tier_log}
        cmp ${max_calls},%ecx
        jae 2f
        shl $4,%ecx
        mov 40(%esp),%edx
        mov %edx,{tier_log+4}(%ecx)
        mov %ebp,{tier_log+8}(%ecx)
        mov 28(%esp),%edx
        mov %edx,{tier_log+12}(%ecx)
        mov 0x1a0(%esp),%edx
        mov %edx,{tier_log+16}(%ecx)
    2:  pop %edx
        pop %ecx
    1:  pushl $0x45d54d
        ret
    """))
    probe.jump(0x45d548,0x38bb00)


def install(scenario=False):
    imports = intro["install"]()
    # Restore the song dispatcher. The intro fixture normally logs requests
    # at this address and leaves the DirectSound calls out.
    offset = probe.file_offset(0x47c854-probe.image_base)
    probe.put(0x47c854,probe.exe[offset:offset+64])
    # Effect clicks are checked separately by check-effects-start.py.
    probe.put(0x4111f8,probe.assemble("xor %eax,%eax;ret"))
    for name, n in (("LoadCursorA",2),("GetStockObject",1),
                    ("CreateWindowExA",12),("UpdateWindow",1),("SetFocus",1),("SetThreadPriority",2)):
        imports[name] = f"mov $1,%eax;ret ${4*n}"
    # 0x415449 passes a WNDCLASSA pointer. Preserve the guest's icon,
    # cursor and brush fields before returning the simulated class atom.
    imports["RegisterClassA"] = """
        push %esi
        mov 8(%esp),%esi
        mov $40,%ecx
        mov $0xe9,%dx
        rep outsb
        pop %esi
        mov $1,%eax
        ret $4
    """
    imports["FindWindowA"] = "xor %eax,%eax;ret $8"
    imports["GetVersionExA"] = "mov 4(%esp),%eax; movl $1,16(%eax);mov $1,%eax;ret $4"
    imports["GetSystemMetrics"] = "mov $640,%eax;cmpl $0,4(%esp);je 1f;mov $480,%eax;1: ret $4"
    imports["DirectDrawCreate"] = f"mov 8(%esp),%eax;movl ${front+0x500},(%eax);xor %eax,%eax;ret $12"
    probe.put(front+0x53c,struct.pack("<I",code))
    probe.put(code,probe.assemble("xor %eax,%eax;ret $12"))
    imports["DirectSoundCreate"] = f"""
        cmpl $1,{state}
        je 1f
        mov 8(%esp),%eax
        movl ${sound},(%eax)
        xor %eax,%eax
        ret $12
    1:  mov $-1,%eax
        ret $12
    """
    imports["CreateThread"] = f"""
        mov 12(%esp),%eax
        mov %eax,{state+4}
        mov 24(%esp),%eax
        movl $2,(%eax)
        mov $3,%eax
        ret $24
    """
    imports["GetDriveTypeA"] = "mov $3,%eax;ret $4"
    # The current directory contains RES.000 through RES.004. In case 4
    # every path for RES.003 fails. No developer files are present.
    imports["GetLastError"] = "mov $2,%eax;ret"
    imports["GetFileAttributesA"] = f"""
        mov 4(%esp),%edx
        cmpb $0,(%edx)
        je 2f
    3:  inc %edx
        cmpb $0,(%edx)
        jne 3b
        sub $7,%edx
        mov (%edx),%eax
        or $0x202020,%eax
        cmp $0x2e736572,%eax
        je 4f
        cmpl $0x5441442e,3(%edx)
        je 1f
        jmp 2f
    4:  cmpl $4,{state}
        jne 5f
        cmpb $51,6(%edx)
        je 2f
    5:
        cmpb $48,5(%edx)
        jne 2f
        cmpb $52,6(%edx)
        ja 2f
    1:  mov $32,%eax
        ret $4
    2:  mov $-1,%eax
        ret $4
    """
    level = probe.file_stubs(modules[-1],print_name=True)
    os.environ["QEMU_MEMORY"] = str(72+(sum(p.stat().st_size for p in modules)>>20))
    imports["CreateFileA"] = f"""
        mov 4(%esp),%eax
        cmpl $0x2e534552,(%eax)
        jne 1f
        movzbl 6(%eax),%eax
        sub $48,%eax
        cmp $4,%eax
        ja 1f
        add $256,%eax
        ret $28
    1:  mov {probe.MBI},%eax
        mov 24(%eax),%eax
        mov 80(%eax),%eax
        mov %eax,{probe.MODULE0}
        {level["CreateFileA"]}
    """
    module = f"""
        mov 4(%esp),%eax
        and $255,%eax
        shl $4,%eax
        mov {probe.MBI},%edx
        add 24(%edx),%eax
    """
    imports["GetFileSize"] = module+"mov 4(%eax),%edx;sub (%eax),%edx;mov %edx,%eax;ret $8"
    imports["CreateFileMappingA"] = "mov 4(%esp),%eax;add $256,%eax;ret $24"
    imports["MapViewOfFile"] = module+"mov (%eax),%eax;ret $20"
    imports["SetFilePointer"] = f"mov 8(%esp),%eax;mov %eax,{state+8};ret $16"
    imports["ReadFile"] = f"""
        push %esi
        push %edi
        mov {state+8},%esi
        add 0x4c2a3c,%esi
        mov 16(%esp),%edi
        mov 20(%esp),%ecx
        add %ecx,{state+8}
        mov 24(%esp),%eax
        mov %ecx,(%eax)
        rep movsb
        pop %edi
        pop %esi
        mov $1,%eax
        ret $20
    """
    # 0x103 is the music archive, 0x100 the level archive in file_stubs.
    for name in ("ReadFile","SetFilePointer"):
        imports[name] = "cmpl $259,4(%esp);je 5f\n"+level[name]+"\n5: "+imports[name]
    for name in ("GetFileType","CloseHandle"):
        imports[name] = level[name]
    # The MIDI fallback uses a synthetic current directory. Record the
    # command strings and song-open flag before the driver returns.
    imports["GetCurrentDirectoryA"] = """
        mov 8(%esp),%eax
        movl $0x445c3a43,(%eax)
        movl $0x00617461,4(%eax)
        mov $7,%eax
        ret $8
    """
    imports["SetCurrentDirectoryA"] = "mov $1,%eax;ret $4"
    imports["mciSendStringA"] = f"""
        pushal
        mov {state+100},%edi
        incl {state+100}
        cmp $10,%edi
        jae 2f
        imul ${record_size},%edi
        add ${mci},%edi
        mov 0x4b263c,%eax
        stosl
        mov 36(%esp),%esi
        mov $48,%ecx
    1:  lodsb
        stosb
        test %al,%al
        loopne 1b
    2:  popal
        xor %eax,%eax
        ret $16
    """
    probe.put(0x478a6c,probe.assemble(f"""
        cmpl $3,{state}
        jne 1f
        cmpl $0x4b12ac,%eax
        jne 1f
        xor %eax,%eax
        ret
    1:  mov %edx,%eax
        ret
    """))
    if scenario:
        install_tips(imports)
        # Music remains disabled. 0x478a6c reads the scenario byte from
        # the supplied DWORD. The write is logged by the intro fixture.
        probe.put(0x478a6c,probe.assemble(f"""
            cmp $0x4b14a0,%eax
            jne 1f
            mov {state+108},%eax
            ret
        1:  cmp $0x4b12ac,%eax
            je 2f
            mov %edx,%eax
            ret
        2:  xor %eax,%eax
            ret
        """))
    for i,(name,stub) in enumerate(imports.items()):
        b = probe.assemble(stub)
        if len(b)>64:
            assert len(b)<256
            at = code+0x5000+256*i
            probe.put(at,b)
            imports[name] = f"push ${at};ret"
    # Keep the ring separate from the presentation fixture's 0xa5 fill.
    assert probe.get(ring,0x18000) == bytes(0x18000)
    # DirectSound device, primary buffer and secondary music buffer.
    probe.put(sound+8,struct.pack("<I",sound+0x100))
    for slot,body,n in (
        (8,"",1),
        (0xc,f"""
            mov 8(%esp),%edx
            mov ${sound+4},%eax
            cmpl $0,8(%edx)
            je 1f
            mov ${sound+8},%eax
        1:  mov 12(%esp),%edx
            mov %eax,(%edx)
        """,4),
        (0x18,f"""
            mov 12(%esp),%eax
            mov %eax,{state+16}
            movb %al,1(%edx)
            incl {state+12}
            cmpl $2,{state}
            jne 1f
            mov $-1,%eax
            ret $12
        1:
        """,3),
        (0x24,f"mov {state+28},%edx;mov 8(%esp),%eax;mov %edx,(%eax)",2),
        (0x2c,f"""
            mov 16(%esp),%edx
            movl ${ring},(%edx)
            mov 12(%esp),%eax
            mov 20(%esp),%edx
            mov %eax,(%edx)
            mov 24(%esp),%edx
            movl $0,(%edx)
            mov 28(%esp),%edx
            movl $0,(%edx)
        """,8),
        (0x30,f"cmpl ${sound+8},4(%esp);jne 1f;movl $1,{state+28};1:",4),(0x38,f"cmpl $5,{state};jne 1f;mov $-1,%eax;ret $8;1:",2),
        (0x3c,f"mov 8(%esp),%eax;mov %eax,{state+20}",2),
        (0x48,f"movl $0,{state+28}",1),(0x4c,"",5)):
        at = code+0x1000+slot*32
        probe.put(sound+0x100+slot,struct.pack("<I",at))
        event = f"""
            mov {state+12},%edx
            movb ${slot},(%edx)
            incl {state+12}
        """
        probe.put(at,probe.assemble(event+body+"\nxor %eax,%eax;"+f"ret ${4*n}"))
    # The default empty queue leads to the first idle call. Sample before
    # and after it, ignoring polls made by the cinematics.
    crc,output = f["loaded"]["install_crc"]()
    observed = fields + (scenario_fields if scenario else ())
    snapshot = "".join(emit(a,n) for a,n in observed)
    if not scenario:
        snapshot += emit(state+100,4)
    for ptr,n in ((front+4,307200),(back+4,307200),("$0x4c2140",1024),(f"${ring}",0x18000)):
        snapshot += f"mov {ptr},%esi;mov ${n},%ecx;mov $-1,%eax;mov ${crc},%ebx;call *%ebx\n{output}"
    snap = code+0x3000
    probe.put(snap,probe.assemble("pushal\n"+snapshot+"popal\nret"))
    take = f"mov ${snap},%eax;call *%eax\n"
    menu = f["menu"]
    def click(p):
        return "".join(menu["pointer"](msg,p) for msg in (0x200,0x201,0x202))
    choose = f"pushl $1;pushl {state+104};pushl $0x100;pushl $0\n" + menu["call"](0x414eec)
    choose += menu["tick"](menu["OPTIONS"],62)+take
    if scenario:
        choose += click((501,126)) + menu["tick"](menu["BRIEFING"],124)+take
        choose += menu["tick"](menu["BRIEFING"],186)+take
        choose += click((530,420))
    else:
        choose += click((375,420)) + menu["tick"](menu["BRIEFING"],124)+take
        choose += click((530,420)) + menu["tick"](menu["BRIEFING"],186)+take
        choose += f"mov {state+108},%al; mov %al,0x4b76b4\n" + click((530,420))
    imports["PeekMessageA"] = f"push ${code+0x200};ret"
    probe.put(code+0x200,probe.assemble(f"""
        cmpl $0x41572c,(%esp)
        jne 1f
        {take}
        incl {state+24}
        cmpl $2,{state+24}
        je 2f
    1:  xor %eax,%eax
        ret $20
    2:  {choose}
        push ${code+0x2000}
        ret
    """))
    first_tick = ""
    if scenario:
        first_tick = menu["tick"](menu["GAMEPLAY"],266) + take
        first_tick += "".join(emit(a,n) for a,n in tick_fields)
        first_tick += emit(tier_log,4+16*max_calls)
    probe.put(code+0x2000,probe.assemble(f"""
        {take}
        {first_tick}
        {emit(mci,10*record_size)}
        {emit(state,104)}
        {emit(records,0xf0)}
        {emit(0x4c29f4,300)}
        movl $1,%eax
        out %eax,$0xf4
        hlt
    """))
    return imports


def launch(imports, audio, side, selection, timeout=90):
    probe.put(state,struct.pack("<4I",audio,0,0,state+32)+bytes(96))
    probe.put(records,struct.pack("<4I",records+0x40,records+0x94,3,records+0xd8)+bytes(0xf0))
    probe.put(state+104, struct.pack("<II", 0x70+side, selection))
    probe.put(mci,bytes(10*record_size))
    # Let WinMain open the archives itself. Use the original 0x1400 and
    # 0x1402 messages, and create display objects through the host boundary.
    body = intro["bare"]
    for n in range(15):
        body += "".join(poke(0x4c29f4+20*n+i,0,4) for i in range(0,20,4))
    body += poke(0x4c2b28,0,4)+poke(0x4b66ec,0,4)
    body += f"""
        push $10
        push ${state+96}
        push $0
        push $1
        mov $0x4156e8,%eax
        call *%eax
        ud2
    """
    data = probe.run(body,stubs=imports,modules=modules,timeout=timeout)
    window = struct.unpack_from("<10I",data)
    assert window == (8,0x414eec,0,0,1,0,1,1,0,0x4b02fc),window
    return data[40:]


def run(imports, index, scenario=False):
    if scenario:
        side, mask = scenarios[index]
        audio, selection = 3, 0
    else:
        audio, side, selection = launches[index]
    data = launch(imports, audio, side, mask if scenario else selection)
    stride = size + 16 + (0 if scenario else 4)
    if scenario:
        stride += sum(n for a,n in scenario_fields)
    name = b"SCENARIO\\LEVELS.DAT\0"
    assert data.startswith(name,5*stride)
    data = data[:5*stride] + data[5*stride+len(name):]
    extra = b""
    if scenario:
        cursor = 7*stride
        n = sum(count for _,count in tick_fields)
        extra = data[cursor:cursor+n]
        count, = struct.unpack_from("<I",data,cursor+n)
        assert count == (4 if index == 5 else 0)
        for i in range(count):
            actor,target,value,caller = struct.unpack_from("<4I",data,cursor+n+4+i*16)
            assert caller == 0x4775d6 and value == struct.unpack_from("<H",extra,7)[0]
            extra += struct.pack("<3I",actor,target,int(value!=0))
        data = data[:cursor] + data[cursor+n+4+16*max_calls:]
    end = (7 if scenario else 6)*stride
    commands = data[end:end+10*record_size]
    data = data[:end] + data[end+10*record_size:]
    assert len(data)==end+644,(len(data),data[:80].hex())
    trace,log,slots = data[end:end+104],data[end+104:end+344],data[end+344:]
    assert struct.unpack_from("<I",trace,4)[0] == 0x410b00
    assert struct.unpack_from("<I",trace,24)[0] == 2
    count, = struct.unpack_from("<I",trace,100)
    assert count == (10 if audio==4 else 0), count
    for archive,slot in enumerate(struct.iter_unpack("<5I",slots)):
        if archive>4 or archive==3 and audio==4:
            assert slot == (0,0,0,0,0)
            continue
        with modules[archive].open("rb") as file:
            entries, = struct.unpack("<I",file.read(4))
        assert slot == (0x100+archive,0x200+archive,entries,slot[3],slot[3]+4) and slot[3]
    d_end,c_end,_,s_end,key,value = struct.unpack_from("<6I",log)
    if scenario:
        assert (key,value) == (0x4b14a0,{0:1,1:3,3:7}[mask])
        assert (d_end,c_end,s_end) == (records+0x7c,records+0xc0,records+0xe4)
        assert struct.unpack_from("<3I",log,0xd8) == (20,20,20)
        assert struct.unpack_from("<II",data,5*stride+size) == ({0:7,1:8,3:9}[mask],2)
        assert struct.unpack_from("<II",data,5*stride) == (0x41fd58,5)
    else:
        assert (key,value) == ((0x4b1334,1) if audio in (1,2) else (0,0))
        assert (d_end,c_end,s_end) == (records+0x94,records+0xd6,records+0xec)
        assert struct.unpack_from("<5I",log,0xd8) == (20,20,20,20,20),log[0xd8:].hex()
    movies = 2 if scenario else 3
    assert list(struct.iter_unpack("<3I",log[0x40:d_end-records])) == [(640,480,8)]+[(320,240,8),(640,480,8)]*movies
    expected = [] if audio==1 else [0x18,1]
    if audio==2:
        expected += [8]
    elif audio!=1:
        expected += [0x18,2,0xc,0x38]
        if audio==5:
            expected += [0x48,0x18,1]
        expected += [0x30]
    if audio in (0,5):
        fill = [0xc,0x3c,0x24,0x2c,0x4c,0x30]
        expected += fill + [0x48,8] + fill + [0x48,8] + fill
    limit = struct.unpack_from("<I",trace,12)[0] - state
    assert trace[32:limit] == bytes(expected),trace.hex()
    rows = []
    for i,wanted in enumerate((10,10,11,11,11,selection) + ((0,) if scenario else ())):
        sample = data[stride*i:stride*(i+1)]
        track, = struct.unpack_from("<I",sample,size-9)
        assert track == (0x80030000+wanted if audio in (0,5) else 0), (i,hex(track),wanted)
        assert sample[size-4] == int(track!=0)
        if scenario:
            observed = sample[:-16] + (extra if i == 6 else b"")
        else:
            sent, = struct.unpack_from("<I", sample, size)
            assert sent == ((2, 2, 6, 6, 6, 10)[i] if audio == 4 else 0), (index, i, sent)
            observed = sample[:size] + commands[:sent*record_size]
        row = (zlib.crc32(observed),) + struct.unpack_from("<4I",sample,stride-16)
        if not track:
            assert row[-1] == zlib.crc32(bytes(0x18000))
        rows.append("    {"+str(index)+", "+str(i)+", "+", ".join(f"{x:#010x}" for x in row)+"},")
    print("PASS application",index if not scenario else f"scenario {index}",len(rows),"snapshots",flush=True)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    parser.add_argument("--scenarios",action="store_true",help="play the built-in scenarios from campaign options")
    args = parser.parse_args()
    imports = install(args.scenarios)
    if args.scenarios:
        name = "scenario_start_refs.inc"
        lines = ["// Generated by checks/ww1/check-application.py --scenarios --generate"]
        for case in range(len(scenarios)):
            lines.extend(run(imports, case, True))
    else:
        name = "application_refs.inc"
        lines = ["// Generated by checks/ww1/check-application.py --generate"]
        # Installed, no device, normal cooperation failure, disabled music,
        # missing music archive, failed 16-bit format.
        for index in range(len(launches)):
            lines.extend(run(imports,index))
    text = "\n".join(lines)+"\n"
    if args.generate:
        args.generate.write_text(text)
    else:
        assert text == (here.parents[1]/"source/ww1/sdl3"/name).read_text()


if __name__ == "__main__":
    main()
