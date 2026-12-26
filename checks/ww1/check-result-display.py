#!/usr/bin/env python3
"""Compare WW.EXE result frames, acknowledgement, briefing confirmation and the second map load."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
options = parser.add_mutually_exclusive_group()
options.add_argument("--generate", type=Path)
options.add_argument("--music", nargs="?", const=True, type=Path, metavar="OUTPUT",
                     help="compare result MIDI commands or write their references to OUTPUT")
options.add_argument("--hero", action="store_true", help="select a surviving hero and load Level 2")
options.add_argument("--tier5", choices=("original", "tag", "zero"),
                     help="trace the minimap stack slot reused by the level 2 AI")
options.add_argument("--blocked", type=int, choices=(1, 2, 3),
                     help="emit level 2 blocked vehicle references for one case")
options.add_argument("--cargo", type=int, choices=(1, 2, 3, 4, 5),
                     help="emit level 2 vehicle boarding and unloading references for one case")
options.add_argument("--approach", type=int, choices=(99, 100),
                     help="click the stopped level 2 vehicle with this starting balance")
options.add_argument("--hero-save", action="store_true", help="save and reload the survivor before advancing")
parser.add_argument("--hero-world", action="store_true", help="emit the first 124 Level 2 timers for either hero route")
parser.add_argument("--compare-save", type=Path)
args = parser.parse_args()
args.hero |= args.hero_save
if args.hero_world and not args.hero:
    parser.error("--hero-world requires --hero or --hero-save")
if args.compare_save and not args.hero_save:
    parser.error("--compare-save requires --hero-save")
here = Path(__file__).resolve().parent
menu = runpy.run_path(str(here / "check-menu.py"))
objectives = runpy.run_path(str(here / "check-objectives.py"))
loaded, probe, poke, call, emit = (menu[k] for k in ("loaded","probe","poke","call","emit"))
scenarios = {row[2]: row for row in loaded["startup"]["scenarios"](all_campaign=True) if not row[3]}
archives = tuple(probe.app / "Data" / f"RES.{i:03d}" for i in (0,4))
os.environ["QEMU_MEMORY"] = str(max(128,int(os.environ.get("QEMU_MEMORY","32"))))
media = menu["bind_archive_module"](2,0)+menu["bind_archive_module"](3,4)+menu["install_palette"]()
media += loaded["startup"]["poke_bytes"](0x41191c,probe.get(0x41191c,5))
media += poke(menu["PICK"],0,4)+call(0x41191c,0x80010000)
music_start = music_movie = ""
music_rows = []
if args.music:
    music = runpy.run_path(str(here / "check-music.py"))
    music_io = music["install_stubs"]()
    select = music["SELECT_MUSIC"]
    count, song = music["COUNT"], music["SONG_OPEN"]
    markers = 0x38df00
    music_start = loaded["startup"]["poke_bytes"](select, probe.get(select, 5))
    music_start += poke(music["HWND"], music["WINDOW"], 4) + poke(0x4b2718, music["DATA_ROOT"], 4)
    music_start += poke(music["MUSIC_ENABLED"], 1, 1) + poke(0x4b76b4, 5, 1)
    music_start += poke(0x4c2a30, 0, 4) + poke(song, 0, 4) + call(select, 5)
    # The two video requests occupy slots 2 and 6, before the callback returns.
    music_movie = f"""
        movl {menu['MOVIE_TRACE']},%ecx
        shll $5,%ecx
        movl {count},%esi
        movl %esi,{markers+16}(%ecx)
        movl {song},%esi
        movl %esi,{markers+20}(%ecx)
    """


def music_point(index):
    if not args.music:
        return ""
    base = markers + index*8
    return f"movl {count},%eax; movl %eax,{base}; movl {song},%eax; movl %eax,{base+4}\n"


# Record the request at the video boundary, as in check-menu.py.
movie = menu["MOVIE_TRACE"]
probe.put(menu["MOVIE_HOOK"], probe.assemble(f"""
    pushal
    {music_movie}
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
fields = [(0x4b2663,4),(0x4b26ca,2),(0x4b274e,6),(0x4b2744,4),(0x542530,4),
          (0x544124,4),(0x54418e,4),(0x5441e1,2),(0x544130,2),(0x4b3ae4,4),
          (0x4b60ee,2),(0x4b274c,2),(0x4c2d57,1),(0x5440dd,1),(0x4b33ac,1)]
snapshot = "".join(emit(a,n) for a,n in fields)
snapshot += emit(loaded["PRESENTED_PIXELS"],307200)+emit(menu["PALETTE"],menu["PALETTE_BYTES"])
if args.music:
    snapshot = ""
frame = struct.Struct(f"<4B4H3I4HI2H3B307200s{menu['PALETTE_BYTES']}s")
rows = []
destinations = []
# Restore cursor layers stubbed by the loaded mission logger.
front = loaded["FRAME_SCREEN"]
# Use a lockable front surface as in menu-display.py. Keep Flip capture.
probe.put(front + 0x12c, struct.pack("<I", front + 0xd00))
probe.put(front + 0x108, struct.pack("<I", front + 0xd80))
probe.put(front + 0xd80, probe.assemble("xorl %eax,%eax\nret $4"))
layers = "".join(loaded["startup"]["poke_bytes"](addr, probe.get(addr, 5))
                 for addr in (0x413ab4, 0x413c40, 0x413e30))
# Keep the terrain surface at FRAME_SCREEN independent of both display pages.
page = front + 0xe00
probe.put(page, struct.pack("<3I", front + 0x100, loaded["PRESENTED_PIXELS"], 640))
layers += poke(0x4c2c04,page,4)+poke(0x4c2dad,2,1)
layers += poke(0x4c2130,0,4)+poke(0x4c2134,639,4)+poke(0x4c2138,0,4)+poke(0x4c213c,479,4)
ack = poke(0x4c2c25,280 | (240 << 16),4)+menu["message"](0x100,13,1)+menu["pointer"](0x201,(280,240))
ack += emit(0x4b26ca,2)+emit(movie,4)+menu["pointer"](0x202,(280,240))
ack += emit(0x4b26ca,2)+emit(0x4b25a4,4)+emit(0x4b6e84,8)+emit(0x4b66e8,4)
ack += emit(objectives["REGISTRY"],20)+emit(movie,40)

# Capture the looping request for vehicle 33 at the shared sound call.
sound = 0x389100
vehicle = 0x5044a0 + 124*33
wrapper = 0x389200
probe.put(wrapper, probe.assemble(f"""
    pushfl
    cmpl ${vehicle},%eax
    jne 1f
    movl %edx,{sound}
    movl %ebx,{sound+4}
1:  popfl
    pushl $0x47c264
    ret
"""))
probe.put(0x47c849, b"\xe8" + struct.pack("<i", wrapper - 0x47c84e))
# The one-shot departure sound precedes the loop on the wake-up tick.
depart = 0x389120
probe.put(wrapper + 0x40, probe.assemble(f"""
    movl %eax,{depart}
    movl %edx,{depart+4}
    movl %ebx,{depart+8}
    pushl $0x47c264
    ret
"""))
probe.put(0x43e685, b"\xe8" + struct.pack("<i", wrapper+0x40 - 0x43e68a))
ticks = 8106 if args.tier5 else 160 if args.approach else 124
if args.tier5:
    # Read the tier 5 dword before CMP at 0x45d54d. Account for PUSH EDX.
    probe.put(0x389300, probe.assemble("""
        xor %eax,%eax
        mov %bx,%ax
        cmp $5,%eax
        jne 1f
        push %edx
        mov 0x389168,%edx
        mov %edx,0x389160
        mov 0x38916c,%edx
        mov %edx,0x389164
        mov 0x18(%esp),%edx
        mov %edx,0x389150
        mov 0x24(%esp),%edx
        mov %edx,0x389154
        mov %ebp,0x389158
        incl 0x38915c
        pop %edx
    1:  pushl $0x45d54d
        ret
    """))
    probe.put(0x45d548,b"\xe9"+struct.pack("<i",0x389300-0x45d54d))
    # RET 24 restored the caller's stack. Only modify the abandoned
    # EBX save, then replay the first three instructions at 0x4185c1.
    replacement = {"original": "", "tag": "movl $0x17654321,-32(%esp)",
                   "zero": "movl $0,-32(%esp)"}[args.tier5]
    probe.put(0x389600,probe.assemble(f"""
        mov %esp,0x389168
        mov %ebx,0x38916c
        {replacement}
        add $0x30,%esp
        pop %ebp
        pop %edi
        pushl $0x4185c6
        ret
    """))
    probe.put(0x4185c1,b"\xe9"+struct.pack("<i",0x389600-0x4185c6))
player_name = menu["resource_string"](archives[0].read_bytes(), 0x435)

for level,casualties in [(1,objectives["RACE2_THINGS"]),(1,None),
                         (7,(*objectives["LEVEL7_RACE2"],*objectives["LEVEL7_RACE3"]))]:
    if args.music and level != 1:
        continue
    # Prepare identical objective inputs in both engines before the poll.
    start = poke(0x542530,159,4)
    # The orders page substitutes the campaign leader name from options.
    start += loaded["startup"]["poke_bytes"](0x5440f8,player_name+b"\0")
    if args.hero_save:
        # F1 seeds the full leader name before the fixture overwrites its prefix.
        name = menu["resource_string"](archives[0].read_bytes(), 0x439)
        start += loaded["startup"]["poke_bytes"](0x54410d, name + b"\0")
    start += loaded["startup"]["poke_bytes"](0x54410d,b"Varan\0")
    if casualties is None:
        start += poke(0x544192,0,2)
    else:
        for t in casualties:
            start += f"andb $0x7f,{0x5044b0+124*t}\n"

    destination = menu["BRIEFING"] if level == 1 and casualties is not None else menu["MAIN"]
    after = music_point(1)+layers+ack+music_point(3)+menu["tick"](destination,320)+music_point(4)
    if not args.music:
        after += emit(loaded["PRESENTED_PIXELS"],307200)
        after += emit(menu["PALETTE"],menu["PALETTE_BYTES"])
    if destination == menu["BRIEFING"]:
        # Reserve spare file handles for the second open. The CRT's realloc
        # at 0x49d3f5 cannot resize the probe's bump-allocated handle table.
        after += """
            movl 0x61de1c,%ecx
            movl 0x61de20,%esi
            movl $0x389000,%edi
            rep movsl
            movl $0,(%edi)
            movl $0x389000,0x61de20
            incl 0x61de1c
        """
        step = emit(0x4b6f1c,1)+emit(0x4b74cc,4)+emit(0x5e1d00,2)+emit(loaded["PRESENTED_PIXELS"],307200)
        if args.music:
            step = ""
        advance = (510,420)
        actions = [advance]*4 + [(350,250),(374,270),(374,270),advance,
                                  (375,270),(265,250),(297,270)]
        if args.hero:
            actions = [(520,350),advance,advance,(30,400),advance,advance,(297,270)]
            step += emit(0x4b6f14,8)+emit(0x4b6f20,68)+emit(0x5e18a0,124)
        save_stubs = {}
        if args.hero_save:
            actions[1:1] = [(580,380),(580,355)]
            save_stubs = runpy.run_path(str(here / "save-stream.py"))["STUBS"]
        for i,pos in enumerate(actions):
            if args.hero_save and i == 1:
                after += """
                    mov $0x100000,%eax
                    mov $0x49a397,%edx
                    call *%edx
                    mov %eax,0x388b04
                    mov %eax,0x388b08
                    mov %eax,0x388b0c
                    add $0x100000,%eax
                    mov %eax,0x388b10
                """
                for j,(at,asm) in enumerate(save_stubs.items()):
                    code = probe.assemble(asm)
                    after += f"mov ${at},%esi;mov ${0x389800+128*j},%edi;mov ${len(code)},%ecx;rep movsb\n"
                    after += loaded["startup"]["poke_bytes"](at, code)
            if args.hero_save and i == 2:
                after += poke(0x4b6f20,0,4)+poke(0x5e18a0,0,1)
            if args.hero_save and i == 3:
                for j,(at,asm) in enumerate(save_stubs.items()):
                    after += f"mov ${0x389800+128*j},%esi;mov ${at},%edi;mov ${len(probe.assemble(asm))},%ecx;rep movsb\n"
            events = (0x200,0x201,0x202) if (i < len(actions)-1 if args.hero else pos == advance or i == 6) else (0x200,)
            after += "".join(menu["pointer"](event,pos) for event in events)
            after += menu["tick"](destination,400+80*i)+step
        if args.hero_save:
            after += emit(0x388b04,12) + """
                mov 0x388b04,%esi
                mov 0x388b08,%ecx
                sub %esi,%ecx
                mov $0xe9,%dx
                rep outsb
            """
        after += poke(0x4c29ec,1200,4)+music_point(5)
        after += menu["pointer"](0x201,pos)+menu["pointer"](0x202,pos)
        after += music_point(7)
    if destination == menu["BRIEFING"] and not args.music:
        after += emit(movie,40)+emit(0x4b25a4,4)+emit(0x4b6e84,4)
        after += emit(0x4d5b78,0x4800)+emit(0x4f1f28,0x12000)+emit(0x542530,4)
        if args.hero:
            hero_after = after + emit(0x5044a0,124*2048) + emit(0x4ea7a0,120*255)
            if args.hero_world:
                after = hero_after
        after += poke(0x4b2648,0,4)
        after += loaded["startup"]["poke_bytes"](0x41af08, probe.get(0x41af08,5))
        crc, output_crc = loaded["install_crc"]()
        if args.blocked:
            # Impassable ground one footprint ahead. Preserve each cell's chain.
            # Case 2 starts at the phase reached after reversing at 0x43e7ad.
            if args.blocked == 2:
                after += poke(vehicle+9, 4, 1)
            cells = [0x4f1f28 + 2*(192*39+x) for x in ((59, 56) if args.blocked == 3 else (59,))]
            for i, addr in enumerate(cells):
                after += f"movw {addr},%ax; movw %ax,{0x389300+2*i}; andw $2047,{addr}; orw $0xe000,{addr}\n"
        if args.cargo:
            # Leave vehicle 33 stationary for one timer. Move the waiting units
            # beside it and set state 6 with target 33 for the normal entity pass.
            riders = (1, 3, 3, 3, 5)[args.cargo-1]
            funds = (100, 5000, 99, 200, 500)[args.cargo-1]
            after += f"andb $0xfd,{vehicle+16}\n"
            passengers = [(4,4,36,56,38), (2,4,37,56,39), (4,2,38,56,40),
                          (28,40,4,57,38), (41,42,11,58,38)]
            for i, (ox, oy, slot, x, y) in enumerate(passengers[:riders]):
                actor = 4+i
                t, u = 0x5044a0+124*actor, 0x4ea7a0+120*slot
                after += f"mov ${actor},%eax; mov ${ox},%edx; mov ${oy},%ebx; mov $0x4253ec,%esi; call *%esi\n"
                if i >= 3:
                    after += poke(t+24, 1, 1)  # Neutral units 7 and 8 join the local queue.
                after += poke(t+4, x | y << 16, 4)
                after += f"mov ${actor},%eax; mov ${x},%edx; mov ${y},%ebx; mov $0x425210,%esi; call *%esi\n"
                after += poke(u+2, 33, 2) + poke(u+21, 6, 1)
            after += poke(0x544124, funds, 4)
        if args.approach:
            # Put unit 4 on the east bank and redraw the viewport. Vehicle 33
            # follows its normal schedule, including the stop at timer 9.
            actor = 0x5044a0 + 124 * 4
            unit = 0x4ea7a0 + 120 * 36
            after += "mov $4,%eax; mov $4,%edx; mov $4,%ebx; mov $0x4253ec,%esi; call *%esi\n"
            after += poke(actor + 4, 66 | (39 << 16), 4)
            after += "mov $4,%eax; mov $66,%edx; mov $39,%ebx; mov $0x425210,%esi; call *%esi\n"
            after += poke(0x544124, args.approach, 4) + poke(0x5440e2, 0x321d190e, 4) + call(0x41913c, 1)
            approach_fields = [(0x544124, 4), (0x4e9834, 8), (0x4b2640, 2), (0x4b274c, 2),
                               (actor, 124), (unit, 4), (unit + 12, 108), (0x4b2659, 5),
                               (0x4b271c, 6), (0x4da378, 360), (0x4da4e8, 8), (0x5440e2, 4)]
        # Capture the first crossing, turnaround and countdown to expiry.
        after += f"movl ${ticks},0x389110\n7:\n"
        if args.approach:
            for at, x, y in ((11, 396, 252), (13, 296, 262)):
                after += f"cmpl ${ticks + 1 - at},0x389110; jne 8f\n"
                for msg in (0x200, 0x201, 0x202):
                    after += loaded["click_message"](msg, int(msg == 0x201), x | (y << 16))
                after += "8:\n"
            after += poke(depart + 4, 0, 4) + poke(depart + 8, 0, 4)
        if args.blocked == 3:
            # Both directions stay blocked for three timers after expiry.
            after += "cmpl $9,0x389110; jne 8f\n"
            for i, addr in enumerate(cells):
                after += f"movw {0x389300+2*i},%ax; movw %ax,{addr}\n"
            after += "8:\n"
        if args.cargo:
            after += poke(depart+4, 0, 4) + poke(depart+8, 0, 4)
            after += "cmpl $123,0x389110; jne 8f; mov $33,%eax; mov $0x43fb08,%esi; call *%esi; 8:\n"
        after += poke(depart,0,4) + poke(sound,0,4) + poke(sound+4,0,4) + loaded["timer_tick"]()
        after += emit(sound,8) + emit(depart,12)
        after += "movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,0x387000\n"
        after += emit(0x542530,4)+emit(0x387000,4)
        for addr,size in ((vehicle,124),(0x4e9800+40,40),(0x57a990,0x4800),(0x4f1f28,0x12000),
                          (loaded["PRESENTED_PIXELS"],307200),(0x5425b8,0x1a5e),(0x544098,8)):
            after += f"movl $-1,%eax\nmovl ${addr},%esi\nmovl ${size},%ecx\nmovl ${crc},%ebx\ncall *%ebx\n"
            after += output_crc
        after += emit(0x4b3ae4,4) + emit(0x54403d,1)
        if args.cargo:
            after += emit(0x544124, 4) + emit(0x4e9834, 8) + emit(vehicle+24, 1)
            after += emit(0x5044a0+124*4, 372) + emit(0x4ea7a0+120*36, 360)
            after += emit(0x54413e, 1) + emit(0x544199, 8) + emit(0x4b271c, 6)
            after += emit(0x4da378, 360) + emit(0x4da4e8, 8)
            if args.cargo == 5:
                after += emit(0x5044a0+124*7, 248) + emit(0x4ea7a0+120*4, 120) + emit(0x4ea7a0+120*11, 120)
        if args.approach:
            after += "".join(emit(a, n) for a, n in approach_fields)
        if args.hero_world:
            after += emit(0x5044a0+124*41,124) + emit(0x4ea7a0+120*59,120)
        after += "decl 0x389110\njnz 7b\n"
        if args.tier5:
            after += emit(0x389150,24)
    io = {}
    if args.music:
        io = music_io
        stages = 8 if destination == menu["BRIEFING"] else 5
        trace_bytes = music["RECORD"].size * music["MAX_COMMANDS"]
        after += emit(markers, stages*8) + emit(music["TRACE"], trace_bytes) + emit(count, 4)
    if args.hero_save:
        io = {"DeleteObject":"mov $1,%eax;ret $4","SetThreadPriority":"mov $1,%eax;ret $8","CreateThread":"mov $1,%eax;ret $24",
              "MapVirtualKeyA":runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"]}
    data = loaded["original"](0,render="sequence",variable_pitch=True,timeout=300 if args.tier5 else 60,ground_click=False,scenario=scenarios[level],
            reset_visibility=args.hero,after_click=start,after_presentation=media+music_start+music_point(0)+snapshot+(loaded["timer_tick"]()+snapshot)*2+(hero_after if args.hero and not args.hero_world else after),
            extra_stubs={**menu["STUBS"],**objectives["registry_stubs"](),**io},extra_modules=archives)
    if args.music:
        tail = data[-(stages*8+trace_bytes+4):]
        commands, = struct.unpack_from("<I", tail, len(tail)-4)
        points = list(struct.iter_unpack("<II", tail[:stages*8]))
        assert points[-1][0] == commands <= music["MAX_COMMANDS"]
        assert all(n <= commands for n, _ in points)
        for n, opened in points:
            prefix = tail[stages*8:stages*8 + music["RECORD"].size*n]
            music_rows.append(f"    {{{n}, {opened}, 0x{zlib.crc32(prefix):08x}u}},\n")
        continue
    result = struct.Struct(f"<HIH11I32s307200s{menu['PALETTE_BYTES']}s")
    extra = data[frame.size*3+result.size:]
    if destination == menu["BRIEFING"]:
        if args.hero:
            if args.hero_world:
                fmt = struct.Struct("<15IB124s120s")
                records = extra[-ticks*fmt.size:]
                extra = extra[:-ticks*fmt.size]
            frame_hero = struct.Struct("<BHHH307200s200s")
            frames = len(actions)*frame_hero.size
            for page,confirm,notice,button,pixels,roster in frame_hero.iter_unpack(extra[:frames]):
                if not args.hero_world: print("    {" + ",".join(map(hex, (page,confirm,notice,button,zlib.crc32(pixels),
                                                     zlib.crc32(roster)))) + "},")
            if args.hero_save:
                start,end,cursor = struct.unpack_from("<III",extra,frames)
                assert end == cursor and end > start
                frames += 12
                stream = extra[frames:frames+end-start]
                frames += len(stream)
                if not args.hero_world: print("// save", len(stream), hex(zlib.crc32(stream)))
                if args.compare_save:
                    other = args.compare_save.read_bytes()
                    assert len(other) == len(stream), len(other)
                    assert stream == other, [i for i,(a,b) in enumerate(zip(stream,other)) if a != b][:20]
            calls,flags,path,handler,mode,terrain,occupancy,timer,things,units = struct.unpack(
                "<II32sII18432s73728sI253952s30600s",extra[frames:])
            assert (calls,flags,path.rstrip(b"\0"),handler,mode,timer)==(2,320,br"VIDS\TH\TH2MS.AVI",0x41fd58,5,0)
            assert [i for i in range(255) if units[120*i+83]] == [59]
            thing = struct.unpack_from("<H", units, 120*59)[0]
            assert things[124*thing] == roster[76] and units[120*59+83] == 1
            if args.hero_world:
                assert thing == 41
                for i,row in enumerate(fmt.iter_unpack(records),1):
                    assert row[5] == i and row[-1][83] == 1
                    values = (*row[5:-2],zlib.crc32(row[-2]),zlib.crc32(row[-1]))
                    print("    {" + ",".join(map(hex,values)) + "},")
                raise SystemExit(0)
            print("    {" + ",".join(map(hex, (thing,59,zlib.crc32(terrain),zlib.crc32(occupancy),
                   zlib.crc32(things[124*thing:124*(thing+1)]),zlib.crc32(units[120*59:120*60])))) + "},")
            raise SystemExit(0)
        prompt = struct.Struct("<BHHH307200s")
        prompts = []
        for *values,pixels in prompt.iter_unpack(extra[:len(actions)*prompt.size]):
            prompts.append('    {'+','.join(map(str,values))+f',0x{zlib.crc32(pixels):08x}u}},\n')
        world = struct.Struct("<15IB")
        if args.tier5:
            observed = struct.unpack("<6I", extra[-24:])
            expected = {"original": 0x1feec4, "tag": 0x17654321, "zero": 0}[args.tier5]
            assert observed == (expected,0x5053a4,0x504e50,1,0x1feea4,0x1feec4), observed
            records = extra[-24-ticks*world.size:-24]
            replay = b"".join(struct.pack("<11I", *row[5:]) for row in world.iter_unpack(records))
            assert zlib.crc32(replay) == 0x25f3addb, hex(zlib.crc32(replay))
            last = world.unpack_from(records, len(records)-world.size)
            print(f"PASS tier 5 {args.tier5} slot {observed[0]:#x} timer {last[5]} RNG {last[6]:#x}")
            raise SystemExit(0)
        if args.approach:
            fmt = struct.Struct(f"<15IB{sum(n for _, n in approach_fields)}s")
            for loop, resource, source, once, effect, *values, rider in fmt.iter_unpack(extra[-ticks*fmt.size:]):
                at = values[0]
                moving = at <= 8 or 121 <= at <= 147
                assert (loop, resource) == ((1, 0x80020063) if moving else (0, 0)), at
                assert (source, once, effect) == ((vehicle, 0, 0x800200b8) if at == 121 else (0, 0, 0))
                paid = args.approach == 100 and at >= 31
                balance, seat, _, _, _, head, focus = struct.unpack_from("<I6H", rider)
                assert balance == args.approach - 100 * paid
                assert seat == (4 if paid and at < 148 else 0)
                selected = 4 if at >= 11 and not paid else 0
                assert head == focus == selected
                if at == 31 or at == 148:
                    assert struct.unpack_from("<HH", rider, 20) == (47 if paid and at == 148 else 63, 39)
                print("    {" + ",".join(hex(n) for n in (*values, zlib.crc32(rider))) + "},")
            raise SystemExit(0)
        if args.blocked:
            for loop, resource, source, once, effect, *values in world.iter_unpack(extra[-ticks*world.size:]):
                moving = values[0] >= (116 if args.blocked == 3 else 113)
                assert (loop, resource) == ((1, 0x80020063) if moving else (0, 0)), (values[0], loop, resource)
                assert (source, once, effect) == (0, 0, 0)
                print("    {" + ",".join(hex(n) for n in values) + "},")
            raise SystemExit(0)
        if args.cargo:
            fmt = struct.Struct("<15IB1616s" if args.cargo == 5 else "<15IB1128s")
            paid = min(riders, funds//100)
            for loop, resource, source, once, effect, *values, cargo in fmt.iter_unpack(extra[-ticks*fmt.size:]):
                at = values[0]
                moving = 2 <= at <= 9 or at >= 122
                assert (loop, resource) == ((1, 0x80020063) if moving else (0, 0))
                assert (source, once, effect) == ((vehicle, 0, 0x800200b8) if at == 122 else (0, 0, 0))
                balance, *seats, owner = struct.unpack_from("<I4HB", cargo)
                assert balance == funds - 100*paid, (at, balance)
                aboard = min(4, paid) if at < 10 else 0
                assert seats == list(range(4, 4+aboard)) + [0]*(4-aboard) and owner == bool(aboard)
                if args.cargo == 5:
                    assert struct.unpack_from("<HH", cargo, 1256) == (58,38)
                    if at == 10:
                        assert struct.unpack_from("<HH", cargo, 1132) == (64,40)
                if at == 10:
                    for i, pos in enumerate([(63,39), (63,40), (64,39)][:paid]):
                        assert struct.unpack_from("<HH", cargo, 17+124*i) == pos
                print("    {" + ",".join(hex(n) for n in (*values, zlib.crc32(cargo))) + "},")
            raise SystemExit(0)
        world_rows = []
        for loop,resource,source,once,effect,frame_no,rng,*records in world.iter_unpack(extra[-124*world.size:]):
            assert (loop,resource) == ((1,0x80020063) if frame_no <= 8 or frame_no >= 121 else (0,0)), (loop,resource,frame_no)
            if frame_no == 121:
                assert (source,once,effect) == (vehicle,0,0x800200b8)
            else:
                assert not source
            values = [frame_no,rng,*records]
            world_rows.append("    {"+",".join(hex(n) for n in values)+"},\n")
        extra = extra[:-124*world.size]
        calls,flags,path,handler,mode,terrain,occupancy,timer = struct.unpack(
            "<II32sII18432s73728sI", extra[len(actions)*prompt.size:])
        assert (calls,flags,path.rstrip(b"\0"),handler,mode,timer)==(2,320,br"VIDS\TH\TH2MS.AVI",0x41fd58,5,0)
        assert (zlib.crc32(terrain),zlib.crc32(occupancy)) == (0xc76b241b,0x7296f7aa)
    else:
        assert not extra
    phase,requests,cleared,handler,mode,previous,mission,reads,writes,key1,key2,word,calls,flags,path,pixels,palette = result.unpack_from(data,frame.size*3)
    assert (phase,requests,cleared,handler,reads,writes,calls)==(1,0,0,destination,1,1,1)
    assert key1==key2==objectives["VICTORY_KEY"]
    name = path.split(b"\0",1)[0].decode("ascii")
    destinations.append(f'    {{0x{handler:x},{mode},{previous},{mission},0x{word:x}u,{flags},R"({name})",'
                        f'0x{zlib.crc32(pixels):08x}u,0x{zlib.crc32(palette):08x}u}},\n')
    data = data[:frame.size*3]
    for *values,pixels,palette in frame.iter_unpack(data):
        rows.append('    {'+','.join(map(str,values))+f',0x{zlib.crc32(pixels):08x}u,0x{zlib.crc32(palette):08x}u}},\n')

if args.music:
    output = "".join(music_rows)
    if args.music is True:
        assert output == (here.parents[1] / "source/ww1/core/result_music_refs.inc").read_text()
    else:
        args.music.write_text(output)
    print(f"PASS Level 1 result MIDI ({len(music_rows)} checkpoints)")
    raise SystemExit

target = args.generate or here.parents[1] / "source/ww1/core/result_display_refs.inc"
for path, records in ((target, rows), (target.with_name("result_destination_refs.inc"), destinations),
                      (target.with_name("result_prompt_refs.inc"), prompts),
                      (target.with_name("result_world_refs.inc"), world_rows)):
    output = "".join(records)
    if args.generate:
        path.write_text(output)
    elif output != path.read_text():
        raise SystemExit(f"FAIL original results differ from {path.name}")
    print(f"PASS {path.name} ({len(records)} records)")
print("PASS level 2 cinematic, mode, terrain and occupancy after victory")
