"""Original building-action hover function 0x456130, panel 2.

Capture RES.000 requests for every icon frame in all three columns, including
empty/disabled records. Cursor and status sink are the only stubbed functions.
"""
from pathlib import Path
import struct
import qemu_probe as q
q.put(0x44c240,q.assemble('mov 4(%esp),%eax\nmov 0x206000,%edx\nmov %edx,(%eax)\nret'))
q.put(0x4940a0,q.assemble('push %eax\nmov 8(%esp),%eax\nmov %eax,0x206004\npop %eax\nret'))
body='movl $2,0x4c6168\n';expected=[]
for column,(x,y,slot) in enumerate([(508,121,0),(552,190,7),(596,121,11)]):
 for kind in (0,4):
  for frame in range(113):
   rid=0 if kind==0 else 0x8000002b+frame+(22 if column==2 and 34<=frame<=36 else 0)
   expected.append(rid)
   rec=0x4c5cf8+13*slot
   body+=f'''movl ${x+(y<<16)},0x206000
movl $0,0x206004
movl $0,0x4c6124
movb ${kind},{rec}
movl $0,{rec+1}
movl $0x10000000,{rec+5}
movl ${frame},{rec+9}
mov $0x456130,%eax
call *%eax
mov $0x206004,%esi
mov $4,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
'''
raw=q.run(body,setup=False,timeout=30)
assert raw==struct.pack('<'+'I'*len(expected),*expected)
Path(__file__).with_name('building-hover.bin').write_bytes(raw)
print(f'Original building hover: {len(expected)} column/kind/frame cases matched')
