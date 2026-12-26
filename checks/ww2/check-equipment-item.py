"""A4 equipment consumable: actual status/stat helpers, deletion and audio boundaries recorded."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for address,scratch in [(0x40a360,0x210000),(0x4818f0,0x210010)]:
 q.put(address,q.assemble(f'''push %esi
push %edi
lea 12(%esp),%esi
mov ${scratch},%edi
mov $3,%ecx
rep movsl
pop %edi
pop %esi
ret'''))
results=[]
for equipment in [0,1,3,0x100,0x300,0x8000,0xffff]:
 for marked in [0,1]:
  for biased in [0,1]:
   base=0x5c9760
   body=f'xor %eax,%eax\nmov ${base},%edi\nmov $480,%ecx\nrep stosl\n'
   for off,v in [(0,5),(4,1),(0x48,equipment),(0x5a,0x30000),(0xba,5),(0xbe,6),(0x1ec,0x12345678),(0xfa,99),(0xf2,99)]:body+=store(base+off,v)
   body+=store(base+640+0x56,0x20000000 if marked else 0)
   body+=store(0x8ee0de+0x32e,0)+store(0x4b7df0,biased)+store(0x4c5e7c,0x55)
   for i,v in enumerate([2052,0,17,17,17,0]):body+=store(0x716098+4*i,v)
   for scratch in [0x210000,0x210010]:
    for i in range(3):body+=store(scratch+4*i,-1)
   body+='push $4\nmov $0x4586c0,%eax\ncall *%eax\nadd $4,%esp\n'
   fields=[base+o for o in [0x10,0x48,0x5a,0xfa,0xf2,0x1ec]]+[0x4b7df0,0x4c5e7c]
   for a in fields:body+=dump(a,4)
   body+=dump(0x716098,24)+dump(0x210000,12)+dump(0x210010,12)
   data=q.run(body,setup=False,timeout=20)
   assert len(data)==80
   results.append(dict(equipment=equipment,marked=marked,biased=biased,values=list(struct.unpack('<20i',data))))
Path(__file__).with_name('movement').joinpath('original-equipment-item.json').write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} equipment cases')
