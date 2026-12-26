#!/usr/bin/env python3
"""Generate pause_volume_refs.inc from Level 1 Q and Escape with occupied effects slots."""
from pathlib import Path
import runpy
import struct

p = runpy.run_path(str(Path(__file__).with_name("check-pause-menu.py")))
o, key, poke, emit = (p[k] for k in ("o", "key", "poke", "emit"))
write = p["loaded"]["startup"]["poke_bytes"]
# IDirectSoundBuffer::SetVolume receives the object and a signed volume.
# Report both arguments and the previous HRESULT, then return the object's test code.
method = p["probe"].assemble("""
    push %esi
    lea 8(%esp),%esi
    mov $8,%ecx
    mov $0xe9,%dx
    rep outsb
    mov $0x4c2c1c,%esi
    mov $4,%ecx
    rep outsb
    mov 8(%esp),%eax
    mov 4(%eax),%eax
    pop %esi
    ret $8
""")
setup = p["palette"] + p["setup"] + f"orb $1,{p['t']+16}\n"
setup += p["tick"] + key(0x100,ord("Q"),1)
setup += write(0x388a00,method) + poke(0x388b3c,0x388a00,4)
for mask,enabled,level in [(0,1,64),(0x423,1,31),(0x7ff,0,48),(0x204,1,64)]:
    body = setup + poke(0x4b76b0,enabled,1) + poke(0x4b76b2,level,1)
    for slot in range(11):
        obj = 0x388c00 + slot*8
        body += poke(obj,0x388b00,4) + poke(obj+4,(-slot)&0xffffffff,4)
        body += poke(0x4c2964+12*slot,obj if mask & (1<<slot) else 0,4)
    sample = emit(0x4c2c1c,4) + p["frame"]
    body += p["tick"] + sample + p["menu_tick"]*2 + key(0x100,0x1b,1) + sample
    data = o["present"](body,p["archive"],level=p["level"])
    print(f"    {{0x{mask:x}, {enabled}, {level}, {{{{")
    for _ in range(2):
        calls = []
        for i in range((mask & ~1).bit_count()):
            obj,volume,previous = struct.unpack_from("<Iii",data)
            calls.append(f"{{0x{obj:x}, {volume}, {previous}}}")
            data = data[12:]
        result,pixels = struct.unpack_from("<iI",data)
        data = data[8:]
        print(f"        {{{{{', '.join(calls)}}}, {result}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},")
