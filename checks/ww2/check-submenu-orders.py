"""A5 original spell/build dispatch. Post and sound boundaries captured."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for addr,tag,n in [(0x43c030,0xa1,5),(0x4497e0,0xa2,4)]:
 q.put(addr,q.assemble(f'''push %esi
mov ${tag},%al
outb %al,$0xe9
lea 8(%esp),%esi
mov ${4*n},%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
results=[]
for kind,entry,limit in [('spell',0x4895e0,9),('build',0x4896f0,52)]:
 for enabled in [0,1]:
  body='';indices=[-1,*range(limit+1),0x7fffffff]
  for index in indices:
   for a in [0x4c94b4,0x4c94b8,0x4c94bc]:body+=store(a,0x12345678)
   body+=store(0x4b7a70,2)+store(0x4bbd50,enabled)+store(0x4bbd58,32)+store(0x4c2754,0)
   body+=f'push $4\npush ${index}\nmov ${entry},%eax\ncall *%eax\nadd $8,%esp\n'
   body+='mov $0xa3,%al\noutb %al,$0xe9\n'+dump(0x4c94b4,12)
  data=q.run(body,setup=False,timeout=20);pos=0
  for index in indices:
   posts=[];sounds=[]
   while data[pos]!=0xa3:
    tag=data[pos];n=5 if tag==0xa1 else 4;assert tag in [0xa1,0xa2]
    values=list(struct.unpack_from('<'+'i'*n,data,pos+1));pos+=1+4*n
    (posts if tag==0xa1 else sounds).append(values)
   values=list(struct.unpack_from('<3i',data,pos+1));pos+=13
   results.append(dict(kind=kind,index=index,enabled=enabled,posts=posts,sounds=sounds,values=values))
  assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-submenu-orders.json').write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} original spell/build submenu dispatches')
