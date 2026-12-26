"""Shared active DirectSound fixture and caller trace."""
from pathlib import Path
import runpy

c = runpy.run_path(str(Path(__file__).with_name("check-pause-preview.py")))
p, probe, loaded, menu, poke, emit, write = (c[k] for k in ("p","probe","loaded","menu","poke","emit","write"))
device = c["device_setup"]
for addr in (0x388bf4,0x388be4,0x388bf8,0x388c00,0x388bdc,0x388be0):
    device += poke(addr,0,4)
# Record the caller and replay the first seven bytes of 0x4111f8.
device += write(0x4111f8,probe.assemble("push $0x38b000;ret"))
device += write(0x38b000,probe.assemble("""
    push %ecx
    mov 4(%esp),%ecx
    cmpl $0,0x388bdc
    jne 1f
    mov %ecx,0x388bdc
1:  mov %ecx,0x388be0
    push %esi
    push %edi
    push %ebp
    sub $0x30,%esp
    push $0x4111ff
    ret
"""))
