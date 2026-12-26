"""Original 0x456130 construction hover -> 0x4940a0 status-text request.

Use panel 3 (0x4c6168), cursor at first slot, and 13-byte records at 0x4c5cf8.
Stub cursor acquisition and faction lookup; record status string resource IDs.
"""
import struct
from pathlib import Path
import qemu_probe as q
q.put(0x44c240,q.assemble('mov 4(%esp),%eax\nmovl $0x006101fa,(%eax)\nret'))
q.put(0x465460,q.assemble('mov 0x206000,%eax\nret'))
q.put(0x4940a0,q.assemble('push %eax\nmov 8(%esp),%eax\nmov %eax,0x206004\npop %eax\nret'))
body='movl $3,0x4c6168\n'
expected=[]
for faction in range(1,5):
 for kind in (2,3,5):
  for index in range(64):
   rid=(2 if faction in (1,2) else 3) if kind==2 and index==0 else index+{2:3,3:0x82,5:0xc}[kind]
   expected.append(0x80000000+rid)
   body+=f'''movl ${faction},0x206000
movl $0,0x206004
movl $0,0x4c6124
movb ${kind},0x4c5cf8
movl ${index},0x4c5cf9
movl $0x456130,%eax
call *%eax
mov $0x206004,%esi
mov $4,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
'''
raw=q.run(body,setup=False,timeout=30)
assert raw==struct.pack('<'+'I'*len(expected),*expected)
Path(__file__).with_name('construction-hover.bin').write_bytes(raw)
print(f'Original construction status text: {len(expected)} faction/kind/index combinations matched')
