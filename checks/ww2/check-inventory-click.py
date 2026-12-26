"""A4: original 0x4712f0 dispatch, recording posts and full cursor dword."""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x43c030,q.assemble('''push %esi
mov $0xa1,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
# Exercise actual executable descriptors on both sides of the class==3 test.
types = [next(t for t in range(90) if (struct.unpack('<i',q.get(0x4bc548+184*t,4))[0]==3)==match) for match in (False,True)]
results=[]
for carrier_type in types:
 for gate in [0,1]:
  fixtures=[]; body=''
  for item_type in [-1,0,*range(1,14)]:
   for slot in [-1,0,1,2,3]:
    fixtures.append((item_type,slot))
    body+=store(0x5c8d60+4*640,carrier_type)+store(0x5c8d60+5*640,item_type)
    body+=store(0x4c94b4,0x12345678)+store(0x4c94b8,0x12345678)+store(0x4c2754,gate)+store(0x4b7a70,1)
    body+=f'push ${slot}\npush $4\npush $5\nmov $0x4712f0,%eax\ncall *%eax\nadd $12,%esp\n'
    body+='mov $0xa2,%al\noutb %al,$0xe9\n'+dump(0x4c94b4,8)
  data=q.run(body,setup=False,timeout=20); offset=0
  for item_type,slot in fixtures:
   posts=[]
   while data[offset]==0xa1:
    posts.append(list(struct.unpack_from('<5i',data,offset+1)));offset+=21
   assert data[offset]==0xa2
   mode,cursor=struct.unpack_from('<2i',data,offset+1);offset+=9
   results.append(dict(carrierType=carrier_type,itemType=item_type,slot=slot,gate=gate,posts=posts,mode=mode,cursor=cursor))
  assert offset==len(data)
p=Path(__file__).parent/'movement/original-inventory-click.json'
p.write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} original inventory click cases')
