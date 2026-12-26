#!/usr/bin/env python3
"""Capture result stops through the first briefing or main-menu frame."""
from pathlib import Path
import runpy
import struct
import zlib

campaign = runpy.run_path(str(Path(__file__).with_name("check-campaign-results.py")))
objectives, menu, loaded, probe, poke, emit, media, archives = (
    campaign[k] for k in ("objectives","menu","loaded","probe","poke","emit","media","archives"))
write = loaded["startup"]["poke_bytes"]
movie = menu["MOVIE_TRACE"]
probe.put(menu["MOVIE_HOOK"], probe.assemble(f"""
    pushal
    incl {movie}
    mov %edx,{movie+4}
    mov %eax,%esi
    mov ${movie+8},%edi
1:  lodsb
    stosb
    test %al,%al
    jne 1b
    popal
    push %ebx
    push %ecx
    push %esi
    push %edi
    push %ebp
    push $0x411d3d
    ret
"""))
# Preserve the original cursor hide and both post-movie clears and
# Flips. Skip only mode switching, file access and playback.
probe.jump(0x411d38,menu["MOVIE_HOOK"])
probe.jump(0x411e3f,0x412d76)
# The movie hook and palette live below the device table. At Stop entry
# the buffer is at ESP+4 and the caller of 0x410f58 is at ESP+32.
trace = 0x38a000
stop = probe.assemble(f"""
    pushal
    mov {trace},%ecx
    mov 36(%esp),%eax
    mov %eax,{trace+4}(%ecx)
    mov 0x4c2c1c,%edx
    mov %edx,{trace+8}(%ecx)
    mov 64(%esp),%edx
    mov %edx,{trace+12}(%ecx)
    addl $12,{trace}
    sub $0x388d00,%eax
    shr $3,%eax
    neg %eax
    mov %eax,28(%esp)
    popal
    ret $4
""")
device = write(0x388b80,stop) + poke(0x388b48,0x388b80,4) + poke(trace,0,4)
device += poke(0x4c2c1c,0,4) + poke(movie,0,4)
# As in check-result-display.py, leave Flip capture in place and make
# the visible page lockable between result acknowledgement and the movie.
front = loaded["FRAME_SCREEN"]
probe.put(front + 0x12c,struct.pack("<I",front+0xd00))
probe.put(front + 0x108,struct.pack("<I",front+0xd80))
probe.put(front + 0xd80,probe.assemble("xor %eax,%eax;ret $4"))
page = front + 0xe00
probe.put(page,struct.pack("<3I",front+0x100,loaded["PRESENTED_PIXELS"],640))
layers = "".join(write(a,probe.get(a,5)) for a in (0x413ab4,0x413c40,0x413e30))
layers += poke(0x4c2c04,page,4) + poke(0x4c2dad,2,1)
layers += poke(0x4c2130,0,4) + poke(0x4c2134,639,4) + poke(0x4c2138,0,4) + poke(0x4c213c,479,4)
point = (280,240)
ack = poke(0x4c2c25,280|(240<<16),4) + menu["message"](0x100,13,1) + menu["pointer"](0x201,point)
ack += emit(0x4b26ca,2) + emit(movie,4) + menu["pointer"](0x202,point)
ack += emit(0x4b26ca,2)+emit(0x4b25a4,4)+emit(0x4b6e84,8)+emit(0x4b66e8,4)
ack += emit(objectives["REGISTRY"],20)+emit(movie,40)
fields = [(0x4c2960,136),(0x4c2c1c,4),(0x4b26ca,2),(0x4b274e,6),(0x4c29ec,4),(0x4b2744,4),(0x5e1d02,1)]
snapshot = "".join(emit(a,n) for a,n in fields)
snapshot += emit(trace,4)+f"mov {trace},%ecx;mov ${trace+4},%esi;mov $0xe9,%dx;rep outsb\n"+poke(trace,0,4)
frame = emit(loaded["PRESENTED_PIXELS"],307200)+emit(menu["PALETTE"],menu["PALETTE_BYTES"])
scenarios = [s for s in loaded["startup"]["scenarios"](True) if not s[3]]
for side in range(4):
    for mission,loss,mask,pending in ((0,0,0x423,0),(0,1,0x7ff,0),(6,0,0x401,0),(0,0,0x423,1)):
        index = side*10+mission
        scenario = scenarios[index]
        level = scenario[2]
        setup = (poke(0x542530,159,4)+poke(0x544192,0,2)) if loss else campaign["prepare"](scenario)[0]
        setup += write(0x5440f8,menu["resource_string"](archives[0].read_bytes(),0x435+side)+b"\0")
        setup += write(0x54410d,menu["resource_string"](archives[0].read_bytes(),0x439+side)+b"\0")
        # As on F1 through F4, movie selection reads the menu faction.
        channels = device + poke(menu["PICK"],side,4) + poke(0x5e1d02,pending,1)
        channels += poke(0x4c2bf0,640,4) + poke(0x4c2bec,480,4) + poke(0x4c2bfc,8,4)
        for i in range(11):
            if not mask & (1<<i):
                continue
            obj = 0x388d00+8*i
            channels += poke(obj,0x388b00,4) + write(0x4c2960+12*i,struct.pack("<3I",0x80020056+i,obj,100+i))
        channels += poke(0x4c29e4,sum(100+i for i in range(11) if mask & (1<<i)),4)
        destination = menu["MAIN"] if loss or mission == 6 else menu["BRIEFING"]
        body = media + channels + (loaded["timer_tick"]()+snapshot)*2 + frame
        # Level 28 advances the clock during its nested sequence.
        # Wait 160 ms from the statistics page, then require a new Flip.
        flips = emit(loaded["FLIP_COUNT"],4)
        body += layers + ack + snapshot + flips
        body += "addl $160,0x4c29ec\n" + loaded["call"](destination,0x1401) + flips + snapshot + frame
        body += flips + "addl $62,0x4c29ec\n" + loaded["call"](destination,0x1401) + flips + snapshot + frame
        saved = probe.get(0x41aee6,5)
        if level == 28:
            probe.put(0x38d700,probe.assemble("pushfl; addl $80,0x4c29ec; popfl; movl $0x41bb84,%eax; "
                                            "call *%eax; pushl $0x41aeeb; ret"))
            probe.jump(0x41aee6,0x38d700)
        try:
            data = loaded["original"](0,render="sequence",variable_pitch=True,ground_click=False,
                scenario=scenario,after_click=setup,after_presentation=body,timeout=150,
                extra_stubs={**menu["STUBS"],**objectives["registry_stubs"]()},extra_modules=archives)
        finally:
            probe.put(0x41aee6,saved)
        checks = []
        for step in range(5):
            if step == 2:
                header = struct.Struct("<HIH4I5I2I32s")
                before,old,after,handler,mode,previous,target,reads,writes,key1,key2,record,calls,flags,path = header.unpack_from(data)
                data = data[header.size:]
                path = path.split(b"\0",1)[0].decode("ascii")
                assert (before,old,after,handler,reads,writes,calls)==(1,0,0,destination,1,1,1),(level,loss,before,old,after,hex(handler),reads,writes,calls)
                assert key1==key2==objectives["VICTORY_KEY"]
                destination_values = (handler,mode,previous,target,record,flags)
            if step >= 3:
                old_flips,new_flips = struct.unpack_from("<2I",data)
                assert new_flips == old_flips + 1,(level,old_flips,new_flips)
                data = data[8:]
            length = sum(n for _,n in fields)
            state = data[:length]
            size, = struct.unpack_from("<I",data,length)
            assert size <= 32 * 12 and size % 12 == 0
            data = data[length+4:]
            stops = list(struct.iter_unpack("<IiI",data[:size]))
            data = data[size:]
            pixels = palette = 0
            if step in (1,3,4):
                pixels = zlib.crc32(data[:307200])
                palette = zlib.crc32(data[307200:307200+menu["PALETTE_BYTES"]])
                data = data[307200+menu["PALETTE_BYTES"]:]
            events = ", ".join(f"{{0x48, 0x{obj:x}, {hr}}}" for obj,hr,_ in stops)
            callers = sorted({hex(caller) for _,_,caller in stops})
            text = f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}, 0x{palette:08x}, {{{events}}}}},"
            checks.append(text + (" // " + ", ".join(callers) if callers else ""))
        assert not data,(len(data),level)
        dest = ", ".join(hex(v) for v in destination_values)
        print(f'    {{{index}, {loss}, 0x{mask:x}, {pending}, {dest}, R"({path})", {{')
        print("\n".join(checks))
        print("    }},",flush=True)
