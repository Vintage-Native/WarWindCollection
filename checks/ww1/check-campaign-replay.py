#!/usr/bin/env python3
"""Campaign movie replay from a menu click through the first options redraw."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
intro = runpy.run_path(str(here / "check-intro-dispatch.py"))
f, menu, probe, loaded, poke, emit, records = (
    intro[k] for k in ("f","menu","probe","loaded","poke","emit","records"))
message, pointer, tick = (menu[k] for k in ("message","pointer","tick"))
capture, display, clips, sounds, names = 0x38a800, 0x38b000, 0x38b300, 0x38b800, 0x38ba00
fields = ((0x4b25a4,4),(0x4b7734,12),(0x4b66e8,4),(0x4b6e84,8),(0x4b6e98,4),
          (0x4b342e,1),(0x4b76f4,12),(0x4b7704,8),(0x4c2950,4),(0x4c2c24,1),
          (0x4c2d57,1),(0x4b2638,4),(0x5e1da0,8),(0x4b2744,4),(0x4b33c4,4))
state_bytes = sum(n for _,n in fields)
clip = struct.Struct("<5IBB")


def install():
    stubs = intro["install"]()
    # The format routines pass a stack buffer which is reused after the call.
    probe.jump(0x411eeb,0x38a500)
    probe.put(0x38a500,probe.assemble(f"""
        pushal
        mov %ebp,%esi
        mov {records+24},%edi
        mov $32,%ecx
        rep movsb
        mov %edi,{records+24}
        popal
        push $0x38a300
        ret
    """))
    # Only the Scenario Victories key gets a nondefault result.
    probe.put(0x478a6c,probe.assemble(f"""
        cmp $0x4b1578,%eax
        jne 1f
        incl {records+28}
        mov %edx,{records+32}
        mov {records+36},%eax
        ret
    1:  mov %edx,%eax
        ret
    """))
    crc, output = loaded["install_crc"]()
    code = "pushal\n" + "".join(emit(a,n) for a,n in fields) + emit(records,36)
    code += f"movl ${crc},%edi\n"
    for at,n in ((str(f["front"]+4),307200),(str(f["back"]+4),307200),("$0x4c2140",1024)):
        code += f"movl $-1,%eax;movl {at},%esi;movl ${n},%ecx;call *%edi\n{output}\n"
    probe.put(capture,probe.assemble(code+"popal;ret"))
    return stubs


def replay(stubs, side, victories, full, captions, skips, restricted, cancel):
    probe.put(records,struct.pack("<10I",display,clips,skips,sounds,0,0,names,0,0,victories))
    body = f["body"] + message(0x100,0x70+side,1) + tick(menu["OPTIONS"],0)
    body += poke(0x4c2bf0,640,4)+poke(0x4c2bec,480,4)+poke(0x4c2bfc,8,4)
    body += poke(0x4b76ba,full,1)+poke(0x4b76b8,captions,1)+poke(0x4b6e90,restricted,4)
    body += poke(0x4b2600,0,4)+poke(0x4c2a08,1,4)+poke(records+12,sounds,4)
    body += pointer(0x200,(501,300))
    chosen = 0 if cancel else (victories >> (8*side)) & 255
    timers = (chosen & 63).bit_count() + bool(chosen & 192) + 2
    for index in range(2+timers):
        body += poke(menu["CLOCK"],62*(index+1),4)
        if index == 0:
            body += pointer(0x201,(501,300))
        elif index == 1:
            body += pointer(0x202,(300 if cancel else 501,300))
        else:
            body += "mov $0x1401,%eax;xor %edx,%edx;xor %ebx,%ebx;call *0x4b25a4\n"
        body += f"mov ${capture},%eax;call *%eax\n"
    body += emit(display,0xc00)
    data = probe.run(body,stubs=stubs,modules=f["modules"],timeout=60)
    step = state_bytes+48
    assert len(data) == (2+timers)*step+0xc00, len(data)
    log = data[-0xc00:]
    rows = []
    first_clip, first_sound, first_display = clips, sounds, display
    for index in range(2+timers):
        offset = index*step
        state = data[offset:offset+state_bytes]
        handler, remaining, good, bad, mission = struct.unpack_from("<5I",state)
        d,c,_,s,key,value,n,reads,default,front,back,palette = struct.unpack_from("<12I",data,offset+state_bytes)
        assert (key,value,reads,default) == (0,0,int(index > 0 and not cancel),0), (key,value,reads,default)
        assert n == names+(c-clips)//clip.size*32 and n <= display+len(log)
        movies = []
        for pos in range(first_clip,c,clip.size):
            which = names-display+(pos-clips)//clip.size*32
            path = log[which:which+32].split(b"\0")[0].decode("ascii")
            _,local,flags,target,skip,cursor,lock = clip.unpack_from(log,pos-display)
            expected = (0x140 if full else 0) | (0x2800 if captions else 0)
            assert (flags,target,skip,cursor,lock) == (expected,0x4786c4,0,0,1)
            assert local == ((flags & 0x1e00) | 0x40 if full else flags)
            movies.append(path)
        modes = list(struct.iter_unpack("<3I",log[first_display-display:d-display]))
        assert modes == [(320,240,8),(640,480,8)]*(full*len(movies)), modes
        assert len(movies) <= 2
        assert handler == (0x47182c if chosen and 0 < index < timers else menu["OPTIONS"]), (
            side,index,hex(handler),hex(remaining),good,bad,mission,movies)
        calls = log[first_sound-display:s-display]
        rows.append((index, zlib.crc32(state), front, back, palette, zlib.crc32(calls), movies))
        first_clip,first_sound,first_display = c,s,d
    return rows


def check():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    args = parser.parse_args()
    stubs = install()
    cases = [(0,0,1,0,0,0,0), (1,0xffff00ff,0,1,0,0,0), (3,0xffffffff,1,1,0,0,1),
             (0,0xff,1,0,0x55,0,0), (1,0x006a5ff0,0,1,2,0,0), (2,0xa50000,1,1,5,0,0),
             (3,0xc0000000,0,0,1,0,0), (3,0x81000000,1,1,3,0,0), (0,0x64,1,0,0,1,0)]
    lines = ["// Generated by checks/ww1/check-campaign-replay.py --generate"]
    for inputs in cases:
        rows = replay(stubs,*inputs)
        for index,state,front,back,palette,sound,movies in rows:
            paths = ", ".join('"' + path.replace("\\","\\\\") + '"' for path in movies + [""]*(2-len(movies)))
            lines.append("    {" + ", ".join(map(str,(inputs[0],hex(inputs[1]),*inputs[2:],index))) + ", " +
                         ", ".join(f"{n:#010x}" for n in (state,front,back,palette,sound)) + ", {" + paths + "}},")
        print("PASS movie replay",inputs[0],hex(inputs[1]),len(rows),"checks",*[p for r in rows for p in r[-1]])
    output = "\n".join(lines)+"\n"
    if args.generate:
        args.generate.write_text(output)
    else:
        assert output == (here.parents[1]/"source/ww1/core/campaign_replay_refs.inc").read_text()


if __name__ == "__main__":
    check()
