#!/usr/bin/env python3
"""Music at later campaign statistics, both movies and the next mission or menu."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
campaign = runpy.run_path(str(here / "check-campaign-results.py"))
music = runpy.run_path(str(here / "check-music.py"))
objectives, menu, loaded, probe, poke, emit, media, archives, call = (
    campaign[k] for k in ("objectives","menu","loaded","probe","poke","emit","media","archives","call"))
write = loaded["startup"]["poke_bytes"]
stubs = {**music["install_stubs"](), **objectives["registry_stubs"]()}
select, count, song = (music[k] for k in ("SELECT_MUSIC","COUNT","SONG_OPEN"))
# The loaded-mission logger replaces the entry on its first run.
select_bytes = probe.get(select,5)
markers = 0x38df00
movie = menu["MOVIE_TRACE"]
# Capture command counts before the callbacks return. There are two movie
# requests on a continuing campaign, one on a defeat or campaign ending.
probe.put(menu["MOVIE_HOOK"],probe.assemble(f"""
    pushal
    movl {movie},%ecx
    shll $5,%ecx
    movl {count},%esi
    movl %esi,{markers+16}(%ecx)
    movl {song},%esi
    movl %esi,{markers+20}(%ecx)
    incl {movie}
    movl %edx,{movie+4}
    movl %eax,%esi
    movl ${movie+8},%edi
1:  lodsb
    stosb
    testb %al,%al
    jne 1b
    popal
    xorl %eax,%eax
    ret
"""))
probe.jump(0x411d38,menu["MOVIE_HOOK"])
front = loaded["FRAME_SCREEN"]
probe.put(front + 0x12c,struct.pack("<I",front+0xd00))
probe.put(front + 0x108,struct.pack("<I",front+0xd80))
probe.put(front + 0xd80,probe.assemble("xor %eax,%eax;ret $4"))
page = front + 0xe00
probe.put(page,struct.pack("<3I",front+0x100,loaded["PRESENTED_PIXELS"],640))
layers = "".join(write(a,probe.get(a,5)) for a in (0x413ab4,0x413c40,0x413e30))
layers += poke(0x4c2c04,page,4) + poke(0x4c2dad,2,1)
layers += poke(0x4c2130,0,4) + poke(0x4c2134,639,4) + poke(0x4c2138,0,4) + poke(0x4c213c,479,4)
ack = poke(0x4c2c25,280|(240<<16),4) + menu["message"](0x100,13,1)
ack += menu["pointer"](0x201,(280,240)) + menu["pointer"](0x202,(280,240))
scenarios = [s for s in loaded["startup"]["scenarios"](True) if not s[3]]
names = archives[0].read_bytes()


def mark(stage):
    at = markers + 8 * stage
    return f"mov {count},%eax;mov %eax,{at};mov {song},%eax;mov %eax,{at+4}\n"


def capture(side, mission, loss, track):
    scenario = scenarios[side*10 + mission]
    level = scenario[2]
    assert 2 <= level <= 28 and mission in range(1,7)
    setup = (poke(0x542530,159,4)+poke(0x544192,0,2)) if loss else campaign["prepare"](scenario)[0]
    setup += write(0x5440f8,menu["resource_string"](names,0x435+side)+b"\0")
    setup += write(0x54410d,menu["resource_string"](names,0x439+side)+b"\0")
    body = media + poke(menu["PICK"],side,4) + poke(movie,0,4)
    body += write(select,select_bytes) + poke(music["HWND"],music["WINDOW"],4)
    body += poke(0x4b2718,music["DATA_ROOT"],4) + poke(music["MUSIC_ENABLED"],1,1)
    body += poke(0x4b76b4,track,1) + poke(0x4c2a30,0,4) + poke(song,0,4) + call(select,track)
    body += mark(0) + loaded["timer_tick"]()*2 + mark(1)
    main = loss or mission == 6
    handler = menu["MAIN"] if main else menu["BRIEFING"]
    body += emit(0x4b274e,6) + layers + ack + mark(3)
    body += emit(0x4b25a4,4) + emit(movie,40)
    body += "addl $160,0x4c29ec\n" + call(handler,0x1401) + mark(4)
    if not main:
        # A second scenario open needs a spare handle in the probe's fixed CRT table.
        body += """
            movl 0x61de1c,%ecx
            movl 0x61de20,%esi
            movl $0x389000,%edi
            rep movsl
            movl $0,(%edi)
            movl $0x389000,0x61de20
            incl 0x61de1c
        """
        advance = (510,420)
        for i,pos in enumerate([advance]*4 + [(350,250),(374,270),(374,270),advance,
                                               (375,270),(265,250),(297,270)]):
            events = (0x200,0x201,0x202) if pos == advance or i == 6 else (0x200,)
            body += "".join(menu["pointer"](event,pos) for event in events)
            body += menu["tick"](handler,400+80*i)
        body += poke(0x4c29ec,1200,4) + mark(5)
        body += menu["pointer"](0x201,pos)+menu["pointer"](0x202,pos)+mark(7)
    body += emit(0x4b25a4,4) + emit(movie,40)
    stages = 5 if main else 8
    body += emit(markers,stages*8) + emit(count,4) + emit(music["TRACE"],music["RECORD"].size*music["MAX_COMMANDS"])
    saved = probe.get(0x41aee6,5)
    if level == 28 and not loss:
        probe.put(0x38d700,probe.assemble("pushfl; addl $80,0x4c29ec; popfl; movl $0x41bb84,%eax; "
                                        "call *%eax; pushl $0x41aeeb; ret"))
        probe.jump(0x41aee6,0x38d700)
    try:
        raw = loaded["original"](0,render="sequence",variable_pitch=True,ground_click=False,
            scenario=scenario,after_click=setup,after_presentation=body,timeout=150,
            extra_stubs=stubs,extra_modules=archives)
    finally:
        probe.put(0x41aee6,saved)
    trace = raw[94+8*stages+4:]
    assert len(trace) == music["RECORD"].size * music["MAX_COMMANDS"], len(raw)
    points = list(struct.iter_unpack("<II",raw[94:94+8*stages]))
    commands, = struct.unpack_from("<I",raw,94+8*stages)
    first, n1, flags1, movie1 = struct.unpack_from("<3I32s",raw,6)
    last, n2, flags2, movie2 = struct.unpack_from("<3I32s",raw,50)
    assert struct.unpack_from("<3H",raw) == (int(not main),loss,int(mission == 6)), (level,raw[:6])
    assert (first,n1) == (handler,1), (level,hex(first),n1)
    assert (last,n2) == ((handler,1) if main else (0x41fd58,2)), (level,hex(last),n2)
    assert commands == (6 if main else 10) and commands == points[-1][0], (level,commands,points)
    print(f"    {{{side*10+mission}, {loss}, {track}, {{",end="")
    for flags, title in ((flags1,movie1),(flags2,movie2)):
        path = title.split(b"\0")[0].decode("ascii")
        print(f'{{{flags}, R"({path})"}},',end="")
    print("}, {")
    for n,opened in points:
        assert n <= commands
        prefix = trace[:n*music["RECORD"].size]
        print(f"        {{{n}, {opened}, 0x{zlib.crc32(prefix):08x}u}},")
    print("    }},",flush=True)


for side in range(4):
    for mission in range(1,7):
        capture(side,mission,0,(side*3 + mission-1) % 9)
    capture(side,1,1,7)
