#!/usr/bin/env python3
"""Startup and main-menu intro dispatch with real cursor pages and simulated hardware."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
f = runpy.run_path(str(here / "menu-display.py"))
menu, probe, loaded = (f[k] for k in ("menu","probe","loaded"))
poke, emit, call = (menu[k] for k in ("poke","emit","call"))
os.environ["QEMU_MEMORY"] = str(max(128,int(os.environ["QEMU_MEMORY"])))
bare = f["body"].removesuffix(call(0x415a68))
assert bare != f["body"]
records = 0x38a000
state_fields = ((0x4b25a4,4),(0x4b6e84,8),(0x4b6e98,8),(0x4c2950,4),
                (0x4c2c24,1),(0x4c2d57,1),(0x4b2638,4),(0x4b76b8,1),
                (0x4b76ba,1),(0x5e1da0,8),(0x4b2728,1))
snapshot = "".join(emit(a,n) for a,n in state_fields)
for handle in ("front","back"):
    snapshot += f"movl {f[handle]+4},%esi;movl $307200,%ecx;movw $0xe9,%dx;rep outsb\n"
snapshot += emit(0x4c2140,1024)
state_size = sum(n for _,n in state_fields)
size = state_size + 614400 + 1024


def install():
    probe.put(f["front"]+0x108,struct.pack("<I",0x388b60))
    probe.put(0x388b60,probe.assemble("xor %eax,%eax;ret $4"))
    # Log the display requests. Both dimensions and the bpp are preserved
    # at the caller's original save sites before any 320x240 switch.
    probe.jump(0x414214,0x38a200)
    probe.put(0x38a200,probe.assemble(f"""
        pushal
        movl {records},%edi
        movl %eax,(%edi)
        movl %edx,4(%edi)
        movl %ebx,8(%edi)
        addl $12,{records}
        movl %eax,0x4c2bf0
        movl %edx,0x4c2bec
        movl %ebx,0x4c2bfc
        popal
        movl $1,%eax
        ret
    """))
    # Run the prologue including the flag mask, both blanks and the
    # original cleanup at 0x412d52. Skip the codec and file operations.
    # The separate check-intro.py covers actual installed AVI input.
    probe.jump(0x411eeb,0x38a300)
    probe.put(0x38a300,probe.assemble(f"""
        pushal
        movl {records+4},%edi
        movl %ebp,(%edi)
        movl 0x384(%esp),%eax
        movl %eax,4(%edi)
        movl 0x5e1da0,%eax
        movl %eax,8(%edi)
        movl 0x4b25a4,%eax
        movl %eax,12(%edi)
        movl 0x4c2950,%eax
        movl %eax,16(%edi)
        movb 0x4c2c24,%al
        movb %al,20(%edi)
        movb 0x4c2d57,%al
        movb %al,21(%edi)
        addl $22,{records+4}
        testl $1,{records+8}
        jz 1f
        movl $0x411c54,%eax
        call *%eax
    1:  shrl $1,{records+8}
        popal
        pushl $0x412d52
        ret
    """))
    # The movie dispatcher requests music in EAX and Sleep on the stack.
    probe.put(0x47c854,probe.assemble(f"""
        pushl %edi
        movl {records+12},%edi
        movl %eax,(%edi)
        addl $4,{records+12}
        popl %edi
        ret
    """))
    sleep = f"""
        pushl %edi
        movl {records+12},%edi
        movl 8(%esp),%eax
        movl %eax,(%edi)
        addl $4,{records+12}
        popl %edi
        ret $4
    """
    # Settings lookup for DisplayHack and the no-device subtitle write.
    probe.put(0x478a6c,probe.assemble("movl %edx,%eax;ret"))
    probe.put(0x4789ec,probe.assemble(f"mov %eax,{records+16};mov %edx,{records+20};ret"))
    # The sound-device and primary-buffer boundary is independently
    # exercised by check-effects-start.py.
    probe.put(0x388a00,struct.pack("<II",0x388b00,0x388b00))
    for slot,pop in ((0x18,12),(0xc,16),(0x38,8),(0x48,4),(0x30,16)):
        at = 0x389000+slot*32
        probe.put(0x388b00+slot,struct.pack("<I",at))
        create = "mov 12(%esp),%eax;movl $0x388a04,(%eax);" if slot == 0xc else ""
        probe.put(at,probe.assemble(create + f"xor %eax,%eax;ret ${pop}"))
    return {**menu["STUBS"],"Sleep":sleep}


def replay(stubs, startup, audio, full, caption, skips, restricted):
    display = records+0x40
    clips = records+0x90
    sounds = records+0xd0
    body = bare if startup else f["body"]
    probe.put(records,struct.pack("<4I",display,clips,skips,sounds) + bytes(0xf0))
    body += poke(0x4c2bf0,640,4)+poke(0x4c2bec,480,4)+poke(0x4c2bfc,8,4)
    body += poke(0x4b76ba,full,1)+poke(0x4b76b8,caption,1)+poke(0x4b6e90,restricted,4)
    body += poke(0x4b2600,0x388a00 if audio else 0,4)
    body += poke(0x4c2a08,1,4)
    # Only requests made after this point enter the ordered music log.
    body += poke(records+12,sounds,4)+poke(sounds,0,4)
    if startup:
        body += call(0x4682e0,0x1402)
    else:
        body += "".join(menu["pointer"](evt,(320,80)) for evt in (0x200,0x201,0x202))
    body += emit(records,0xf0) + snapshot + menu["tick"](menu["MAIN"],200) + snapshot
    data = probe.run(body,stubs=stubs,modules=f["modules"],timeout=45)
    assert len(data) == 0xf0+2*size, len(data)
    d_end,c_end,_,s_end,key,value = struct.unpack_from("<6I",data)
    expected_display = [(640,480,8)] if startup else []
    if full and not restricted:
        expected_display += [(320,240,8),(640,480,8)]*2
    requests = list(struct.iter_unpack("<3I",data[0x40:d_end-records]))
    assert requests == expected_display, (requests,expected_display)
    assert (key,value) == ((0x4b1334,1) if startup and not audio else (0,0)), (key,value)
    flags = (0x140 if full else 0) | (0x2800 if caption or (startup and not audio) else 0)
    local = (flags & 0x1e00) | 0x40 if full else flags
    movies = list(struct.iter_unpack("<5IBB",data[0x90:c_end-records]))
    expected = [] if restricted else [(ptr,local,flags,0x4786c4,0,255,1) for ptr in (0x4b171c,0x4b1730)]
    assert movies == expected, (movies,expected)
    music = [n for n, in struct.iter_unpack("<I",data[0xd0:s_end-records])]
    assert music == ([] if restricted and not startup else [0xffffffff,20,0xffffffff,20,10]), music
    states = []
    for i in range(2):
        start = 0xf0 + i*size
        state = data[start:start+state_size]
        assert struct.unpack_from("<I",state)[0] == menu["MAIN"]
        pos = start+state_size
        states.append((zlib.crc32(state),zlib.crc32(data[pos:pos+307200]),
                       zlib.crc32(data[pos+307200:pos+614400]),zlib.crc32(data[pos+614400:pos+615424])))
    return flags,local,states


def check():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    args = parser.parse_args()
    stubs = install()
    rows = ["// Generated by checks/ww1/check-intro-dispatch.py --generate"]
    cases = [(0,1,1,0,3,0),(0,1,0,0,1,0),(0,1,0,1,0,0),(0,1,1,1,2,0),(0,1,1,0,0,1),
             (1,1,1,0,3,0),(1,0,0,0,1,0),(1,1,0,0,0,0),(1,0,1,0,2,0),(1,1,1,1,0,1)]
    for inputs in cases:
        flags,local,states = replay(stubs,*inputs)
        rows.append("    {" + ", ".join(map(str,inputs)) + f", {flags:#x}, {local:#x}, " +
                    ", ".join("{" + ", ".join(f"{n:#010x}" for n in s) + "}" for s in states) + "},")
        print("PASS intro dispatch",*inputs)
    output = "\n".join(rows)+"\n"
    if args.generate:
        args.generate.write_text(output)
    else:
        assert output == (here.parents[1]/"source/ww1/core/intro_refs.inc").read_text()


if __name__ == "__main__":
    check()
