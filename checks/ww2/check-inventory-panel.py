"""Original inline inventory hitboxes and draw submissions."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x4712f0,q.assemble('''push %esi
push %edi
lea 12(%esp),%esi
mov $0x210000,%edi
mov $3,%ecx
rep movsl
pop %edi
pop %esi
ret'''))
base=0x5c9760;clicks=[]
for owner in [1,2]:
 for page in [0,1]:
  for panel in [0,1]:
   body=store(0x4c5e58,4)+store(0x4b7a70,1)+store(base+0x4a,owner)+store(0x729178,page)+store(0x4c6168,panel)
   for i in range(3):body+=store(base+0xba+4*i,5+i)
   points=[(x,y) for x in [507,508,528,529,552,553,573,574,597,598,618,619] for y in [253,254,274,275]]
   for x,y in points:
    for i in range(3):body+=store(0x210000+4*i,-1)
    body+=f'push ${x|(y<<16)}\nmov $0x471130,%eax\ncall *%eax\nadd $4,%esp\n'+dump(0x210000,12)
   data=q.run(body,setup=False,timeout=20)
   for i,(x,y) in enumerate(points):clicks.append(dict(owner=owner,page=page,panel=panel,x=x,y=y,call=list(struct.unpack_from('<3i',data,12*i))))
q.put(0x4675a6,b'\xc3')
q.put(0x44be50,q.assemble('''push %esi
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
draws=[]
for flag in [0,4]:
 for mask in range(8):
  body=store(base,5)+store(base+0x14e,flag)+store(0x4b7a70,1)+store(0x8ee108+0x6e2,0)
  for i in range(3):
   body+=store(base+0xba+4*i,5+i if mask&(1<<i) else 0)
   body+=store(0x5c8d60+(5+i)*640+0x52,0x800102b6)+store(0x5c8d60+(5+i)*640+8,2+i)
  body+=f'mov $4,%ebx\nmov ${base},%esi\nmov $0x467524,%eax\ncall *%eax\n'
  data=q.run(body,setup=False,timeout=20)
  assert len(data)%20==0
  draws.append(dict(flag=flag,mask=mask,calls=[list(struct.unpack_from('<5i',data,i)) for i in range(0,len(data),20)]))
Path(__file__).with_name('movement').joinpath('original-inventory-panel.json').write_text(json.dumps(dict(clicks=clicks,draws=draws),indent=2)+'\n')
print(f'Captured {len(clicks)} panel clicks and {len(draws)} inventory draw sequences')
