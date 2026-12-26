#!/usr/bin/env python3
"""Replay F9 and gameplay Ctrl+S in WW.EXE with a padded front page and in-memory file operations."""
from pathlib import Path
import sys
import struct
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe as p


# Keep the original formatter, allocator, header conversion and pitched copy.
def stub(at, base, body):
    p.put(base, p.assemble(body))
    p.jump(at, base)


# Fake front surface, vtable, Lock and Unlock. Each row ends in 32 padding bytes.

p.put(0x4c2c04, struct.pack('<I', 0x380000))
p.put(0x380000, struct.pack('<I', 0x380100))
p.put(0x380164, struct.pack('<I', 0x380200))
p.put(0x380180, struct.pack('<I', 0x380240))
p.put(0x380200, p.assemble("""
    incl 0x380820
    mov 12(%esp),%eax
    movl $672,16(%eax)
    movl $0x300000,36(%eax)
    xor %eax,%eax
    ret $20
"""))
p.put(0x380240, p.assemble("incl 0x380824\nxor %eax,%eax\nret $8"))

# Access, open, write and close. Route written bytes to the QEMU debug port.
stub(0x49a514, 0x380300, """
    incl 0x380810
    mov 0x380810,%eax
    cmp 0x380800,%eax
    seta %al
    movzbl %al,%eax
    ret
""")
stub(0x49b22a, 0x380400, """
    incl 0x380814
    pushal
    mov 36(%esp),%esi
    mov $0x380840,%edi
    mov $12,%ecx
    rep movsb
    mov 40(%esp),%eax
    mov %eax,0x38084c
    mov 44(%esp),%eax
    mov %eax,0x380850
    popal
    mov 0x380804,%eax
    ret
""")
stub(0x49b405, 0x380500, """
    incl 0x380818
    pushal
    mov %edx,%esi
    mov %ebx,%ecx
    mov $0xe9,%edx
    rep outsb
    popal
    mov %ebx,%eax
    ret
""")
stub(0x49b6bd, 0x380600, "incl 0x38081c\nxor %eax,%eax\nret")
p.put(0x300000, bytes(range(256)) * 1260)
p.put(0x4c2140, bytes(range(256)) * 4)


def capture(handler, n, fd=9, game=False):
    """Use the menu key handler or the in-game WM_KEYDOWN dispatcher."""
    invoke = (f"mov $0x100,%eax; mov $0x53,%edx; mov $1,%ebx; mov ${handler},%esi; call *%esi"
              if game else f"mov $0x78,%eax; mov ${handler},%edx; call *%edx")
    return f"""
        mov $0x380810,%edi
        mov $17,%ecx
        xor %eax,%eax
        rep stosl
        movl ${n},0x380800
        movl ${fd},0x380804
        {invoke}
        mov %eax,0x380828
        mov 0x4b4af8,%eax
        mov %eax,0x38082c
        mov $0x380810,%esi
        mov $68,%ecx
        mov $0xe9,%edx
        rep outsb
    """

# Two successful writes in one process must retain the big-endian header
# while refreshing palette and pixels. Do not write either capture to disk.
main, options, briefing = 0x4687a8, 0x46e7b8, 0x46c018
body = capture(main, 100) + capture(options, 0, -1) + capture(briefing, 2)
body += "movb $0x11,0x4c2140\nmovb $0x22,0x300000\n" + capture(main, 99)
raw = p.run(body)
# Access/open/write/close, lock/unlock, key result, remaining allocation,
# followed by the twelve-byte name and both open flags.
stats = struct.Struct("<8I16x12sII")
assert stats.unpack_from(raw) == (100, 0, 0, 0, 0, 0, 1, 0, bytes(12), 0, 0)
assert stats.unpack_from(raw, stats.size) == (1, 1, 0, 0, 1, 1, 1, 0, b"c:\\WW00.lbm\0", 0x261, 0x80)
offset = 2 * stats.size
first_capture = raw[offset:offset+308024]
palette = bytearray(x % 256 for x in range(1024) if x % 4 != 3)
pixels = bytearray((672 * y + x) % 256 for y in range(480) for x in range(640))
for number in (2, 99):
    header = (b"FORM" + struct.pack(">I", 308016) + b"PBM BMHD" +
              struct.pack(">I4H4BH2B2H", 20, 640, 480, 0, 0, 8, 0, 0, 0, 0, 5, 6, 230, 200) +
              b"CMAP" + struct.pack(">I", 768) + palette + b"BODY" + struct.pack(">I", 307200))
    assert raw[offset:offset+824] == header
    assert zlib.crc32(header[:48] + header[816:]) == 0x4ea5a369
    offset += 824
    assert raw[offset:offset+307200] == pixels
    offset += 307200
    name = f"c:\\WW{number:02}.lbm\0".encode()
    assert stats.unpack_from(raw, offset) == (number + 1, 1, 2, 1, 1, 1, 1, 0, name, 0x261, 0x80)
    offset += stats.size
    palette[0], pixels[0] = 0x11, 0x22
assert offset == len(raw)
print("PASS WW.EXE F9 name exhaustion, open failure and two indexed PBM captures")

# 0x41fd58 takes the message in EAX, wParam in EDX and lParam in EBX.
# GetKeyState returns the sign bit for Ctrl, Shift and Alt independently.
keyboard = {
    "GetKeyState": "mov 4(%esp),%ecx; movzbl 0x380860(%ecx),%eax; shl $15,%eax; ret $4",
    "MapVirtualKeyA": "xor %eax,%eax; cmpl $2,8(%esp); jne 1f; mov 4(%esp),%eax; 1: ret $8",
}
cases = (
    # Shift, Ctrl, Alt, tips, occupied names, open result
    (0,0,0,0,0,9), (0,1,1,0,0,9), (0,1,0,1,0,9),
    (0,1,0,0,100,9), (1,1,0,0,0,-1), (0,1,0,0,1,9), (1,1,0,0,3,9),
)
body = ""
for shift, ctrl, alt, tips, taken, fd in cases:
    body += f"movl ${shift + 256*ctrl + 65536*alt},0x380870\nmovl ${tips},0x4b2648\n"
    body += capture(0x41fd58, taken, fd, game=True)
raw = p.run(body, stubs=keyboard)
assert len(raw) == len(cases) * stats.size + 2 * 308024
for i in range(3):
    assert stats.unpack_from(raw, i * stats.size) == (0, 0, 0, 0, 0, 0, 0, 0, bytes(12), 0, 0)
assert stats.unpack_from(raw, 3 * stats.size) == (100, 0, 0, 0, 0, 0, 1, 0, bytes(12), 0, 0)
assert stats.unpack_from(raw, 4 * stats.size) == (1, 1, 0, 0, 1, 1, 1, 0, b"c:\\WW00.lbm\0", 0x261, 0x80)
offset = 5 * stats.size
for number in (1, 3):
    assert raw[offset:offset+308024] == first_capture
    offset += 308024
    name = f"c:\\WW{number:02}.lbm\0".encode()
    assert stats.unpack_from(raw, offset) == (number + 1, 1, 2, 1, 1, 1, 1, 0, name, 0x261, 0x80)
    offset += stats.size
assert offset == len(raw)
print("PASS WW.EXE game Ctrl+S, Ctrl+Shift+S, modifier and tip gates, file errors and both PBMs")
