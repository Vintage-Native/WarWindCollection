"""Original Hall Continue-dialog latch, 0x45cf39..0x45cfcd.

Execute the original renderer's pressed-control branch with its PE initial value
(-1), Continue (0), and Quit (9). Stub only sprite drawing and return at the end
of this branch; this is a bounded branch probe, not a full Hall renderer replay.
"""
import struct
import qemu_probe as q

initial = struct.unpack('<i', q.get(0x4c5560, 4))[0]
assert initial == -1
q.put(0x44be50, b'\xc3')
q.put(0x45cfcd, b'\xc3')
body = ''
for pressed in (initial, 0, 9):
    body += f'''movl ${pressed},0x4c5560
movw $0,0x4c55ac
movw $0,0x4c55b4
movl $0x45cf39,%eax
call *%eax
movzwl 0x4c55ac,%eax
outb %al,$0xe9
movzwl 0x4c55b4,%eax
outb %al,$0xe9
'''
result = q.run(body, setup=False, timeout=20)
assert result == bytes([0,0,1,0,0,1]), list(result)
print('Original Hall: initial -1 opens no confirmation; Continue opens continue dialog; Quit opens quit dialog')
