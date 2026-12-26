#!/usr/bin/env python3
"""Generate pause_preview_refs.inc for the Level 1 effects slider."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
write = loaded["startup"]["poke_bytes"]
base = c["setup"] + menu["bind_archive_module"](3,4) + menu["bind_archive_module"](4,2)
base += poke(0x4b76b0,0x40400101,4) + poke(0x4b76b4,5,1)
for msg in (0x200,0x201,0x202):
    base += menu["pointer"](msg,(300,170))
base += p["menu_tick"]*2 + poke(0x4b76b0,1,1) + poke(0x4b76b2,32,1)
base += menu["pointer"](0x200,(340,65)) + menu["pointer"](0x201,(340,65))
panel, base = base, ""
# Store (method, object, argument) at each COM boundary. Use scratch in the
# QEMU copy of RES.002 past its index and well before the preview entry.
table,device,new = 0x388a00,0x388b00,0x388bf0
base += poke(device,table,4) + poke(new,table,4) + poke(0x4b2600,device,4)
base += "mov 0x4c2a28,%eax; add $0x10000,%eax; mov %eax,0x388bfc\n"
def method(tag,n,argument,body):
    code = f"""pushal
        mov 36(%esp),%ebx
        mov 40(%esp),%esi
        mov 44(%esp),%edi
        mov 0x388c00,%ecx
        movl ${tag},0x388c04(%ecx)
        mov %ebx,0x388c08(%ecx)
        {argument}
        mov %eax,0x388c0c(%ecx)
        addl $12,0x388c00
        xor %eax,%eax
        {body}
        mov %eax,28(%esp)
        popal
        ret ${4*n}
    """
    address = 0x389000 + tag*64
    return poke(table+tag,address,4) + write(address,probe.assemble(code))

base += method(0x24,2,"mov 4(%ebx),%eax","mov 4(%ebx),%eax;mov %eax,(%esi);mov $-7,%eax")
base += method(8,1,"mov 0x4c29e4,%eax","")
base += method(0x14,3,"mov %esi,%eax",f"mov 0x388bf4,%eax;test %eax,%eax;jnz 1f;movl ${new},(%edi);1:")
base += method(0xc,4,"mov 8(%esi),%eax",f"""mov 0x388bf4,%eax;test %eax,%eax;jnz 1f;movl ${new},(%edi)
    cmpl $20,(%esi); jne 2f; cmpl $0xc2,4(%esi);je 1f
2:  ud2
1:""")
base += method(0x2c,8,"mov %edi,%eax","""mov 0x388be4,%eax;cmp $-2,%eax;je 1f
    mov 0x388bfc,%eax;mov 48(%esp),%edx;mov %eax,(%edx)
    sub $7,%edi;mov 52(%esp),%edx;mov %edi,(%edx)
    add %edi,%eax;add $16,%eax;mov 56(%esp),%edx;mov %eax,(%edx)
    mov 60(%esp),%edx;movl $7,(%edx);xor %eax,%eax
1:""")
base += method(0x4c,5,"mov 52(%esp),%eax","mov $-8,%eax")
base += method(0x34,2,"mov %esi,%eax","mov $-3,%eax")
base += method(0x3c,2,"mov %esi,%eax","mov $-4,%eax")
base += method(0x30,4,"mov 48(%esp),%eax","mov 0x388bf8,%eax")
device_setup = base
base = panel + device_setup
back = loaded["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
cases = [
    (0,0,0,0,0),(0x7fe,0,0x7fe,0,0),(0x426,0x422,0x404,0,0),
    (0x400,0x400,0,0,0),(0x406,0x400,2,0,0),(0x407,0x400,2,1,0),
    (0x400,0x400,0,0,-1),(0,0,0,0,-1),(0,0,0,0,-2),(0,0,0,0,-3)]
for occupied,matching,playing,sweep,fail in cases if __name__ == "__main__" else ():
    body = base + poke(0x388c00,0,4) + poke(0x4c2c1c,42,4)
    body += poke(0x4c29e4,1000,4) + poke(0x4b2634,1000 if sweep else 1001,4)
    body += poke(0x388bf4,0xffffffff if fail == -1 else 0,4)
    body += poke(0x388bf8,0xfffffffd if fail == -3 else 0,4)
    body += poke(0x388be4,0xfffffffe if fail == -2 else 0,4)
    for slot in range(11):
        if not occupied & (1<<slot): continue
        obj = device + 8*(slot+1)
        body += poke(obj,table,4)+poke(obj+4,3 if playing & (1<<slot) else 2,4)
        at = 0x4c2960+slot*12
        body += poke(at,0x800201e6 if matching & (1<<slot) else 0x80020001,4)
        body += poke(at+4,obj,4)+poke(at+8,slot+10,4)
    body += p["menu_tick"] + emit(0x388c00,4)
    body += "mov 0x388c00,%ecx;mov $0x388c04,%esi;mov $0xe9,%dx;rep outsb\n"
    body += emit(0x4c2960,132)+emit(0x4c29e4,4)+emit(0x4c2c1c,4)+emit(0x4b76b2,1)+p["tail"]+pages
    body += "mov 0x388bfc,%esi;mov $0x43028,%ecx;mov $0xe9,%dx;rep outsb\n"
    data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004",probe.app/"Data"/"RES.002"),
        extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=60)
    size, = struct.unpack_from("<I",data)
    calls = list(struct.iter_unpack("<IIi",data[4:4+size]))
    state = data[4+size:4+size+141]
    rng,front,back_crc = struct.unpack_from("<III",data,4+size+141)
    pcm = data[4+size+153:]
    assert len(pcm)==0x43028
    checksum = zlib.crc32(pcm[:-23]+pcm[-7:]) if any(t==0x4c for t,_,_ in calls) else 0
    events = ", ".join(f"{{0x{t:x}, 0x{obj:x}, {arg}}}" for t,obj,arg in calls)
    print(f"    {{0x{occupied:x}, 0x{matching:x}, 0x{playing:x}, {sweep}, {fail}, {{{events}}},")
    print(f"     0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{front:08x}, 0x{back_crc:08x}, 0x{checksum:08x}}},",flush=True)
