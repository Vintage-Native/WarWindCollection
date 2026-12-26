#!/usr/bin/env python3
"""Generate voice_requests.inc from the three WW.EXE acknowledgement branches."""
import struct
import qemu_probe as probe

# These blocks use no caller stack locals. Return at the call to 0x4111f8
# with its three register arguments and the resulting toggle.
probe.put(0x388a00,probe.assemble("""
    push %ebx
    push %edx
    push %eax
    mov %esp,%esi
    mov $0xe9,%dx
    mov $12,%ecx
    rep outsb
    mov 0x4b2659,%al
    out %al,%dx
    add $12,%esp
    ret
"""))
for call in (0x41d23f,0x41e229,0x41ea50):
    assert probe.get(call,1) == b"\xe8"
    probe.jump(call,0x388a00)
cases = []
body = ""
for subtype in (0,12,13,14,15,22,32,42,52,70,255,None):
    for entry,number,toggle in [(0x41d0c6,1,0),(0x41d0c6,19,0),(0x41d0c6,5,1),
                                (0x41dfe4,0,0),(0x41dfe4,0,1),(0x41e80c,0,0),(0x41e80c,0,1)]:
        id = 2049 if subtype is None else 1
        cases.append((entry,id,subtype or 0,number,toggle))
        body += f"""movw ${id},0x4b274c
            movb ${subtype or 0},0x50451c
            movw ${number},0x4b60f0
            movb ${toggle},0x4b2659
            movb $2,0x4b342e
            movb $1,0x4b76b0
            movb $31,0x4b76b2
            mov ${entry},%eax
            call *%eax
        """
data = probe.run(body)
assert len(data)==len(cases)*13,len(data)
for args,(resource,loop,volume,after) in zip(cases,struct.iter_unpack("<IIiB",data)):
    assert loop==0 and volume==-660
    print(f"    {{0x{args[0]:x}, {', '.join(map(str,args[1:]))}, 0x{resource:x}, {after}}},")
