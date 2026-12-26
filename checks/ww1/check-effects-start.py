#!/usr/bin/env python3
"""Check WW.EXE primary sound format, fallback and F1 effect request."""
from pathlib import Path
import os
import runpy
import struct

menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
probe = menu["probe"]
archives = (0,1,4)
modules = tuple(probe.app / "Data" / f"RES.{i:03d}" for i in archives)
os.environ["QEMU_MEMORY"] = str(max(128,int(os.environ.get("QEMU_MEMORY","32"))))
boot = menu["boot_menu"](archives)
# These two startup blocks use no local stack slots. Stop before the next
# display and window calls. Both the device and primary use this vtable.
probe.put(0x4155a8,b"\xc3")
probe.put(0x468573,b"\xc3")
probe.put(0x388a00,struct.pack("<I",0x388b00))
probe.put(0x388a04,struct.pack("<I",0x388b00))
def method(offset,pop,source):
    addr = 0x389000 + offset*64
    probe.put(0x388b00+offset,struct.pack("<I",addr))
    probe.put(addr,probe.assemble(f"""
        push %esi
        mov $0xe9,%dx
        mov ${offset},%al
        out %al,%dx
        xor %eax,%eax
        {source}
        pop %esi
        ret ${pop}
    """))
method(0x18,12,"mov 16(%esp),%ecx; mov %ecx,%eax; out %al,%dx; xor %eax,%eax")
method(0xc,16,"mov 12(%esp),%esi;mov $20,%ecx;rep outsb;mov 16(%esp),%ecx;movl $0x388a04,(%ecx)")
method(0x38,8,"mov 12(%esp),%esi;mov $16,%ecx;rep outsb;mov 0x388a08,%eax")
method(0x48,4,"")
method(0x30,16,"lea 12(%esp),%esi;mov $12,%ecx;rep outsb")
stubs = {**menu["STUBS"],"DirectSoundCreate":"mov 8(%esp),%eax;movl $0x388a00,(%eax);xor %eax,%eax;ret $12"}
for failure in (0,1):
    body = f"""movl ${failure},0x388a08
        mov $0x415575,%eax
        call *%eax
        mov $0x468542,%eax
        call *%eax
    """
    data = probe.run(body,stubs=stubs)
    expected = bytes([0x18,1,0x18,2,0xc])+struct.pack("<5I",20,1,0,0,0)
    expected += bytes([0x38])+struct.pack("<HHIIHH",1,1,22050,44100,2,16)
    if failure:
        expected += bytes([0x48,0x18,1])
    expected += bytes([0x30])+struct.pack("<III",0,0,1)
    assert data == expected, (data.hex(), expected.hex())
    print("PASS primary format" if not failure else "PASS format fallback")
probe.put(0x4111f8,probe.assemble("""
    push %ebx
    push %edx
    push %eax
    pushal
    lea 32(%esp),%esi
    mov $12,%ecx
    mov $0xe9,%dx
    rep outsb
    popal
    add $12,%esp
    xor %eax,%eax
    ret
"""))
for enabled,level in [(1,64),(1,31),(0,64)]:
    body = boot + menu["tick"](menu["MAIN"],0)
    body += menu["poke"](0x4b76b0,enabled,1) + menu["poke"](0x4b76b2,level,1)
    body += menu["message"](0x100,0x70,1)
    data = probe.run(body,stubs=menu["STUBS"],modules=modules,timeout=40)
    assert data == struct.pack("<IIi",0x800201e6,0,20*level-1280 if enabled else -10000),data.hex()
    print("PASS F1", enabled, level)
