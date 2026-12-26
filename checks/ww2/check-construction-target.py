"""Original cursor-20 bounds and pre-dispatch posts at 0x473329..0x473410."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
q.put(0x43c030,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
q.put(0x473410,q.assemble('mov $0xa2,%al\noutb %al,$0xe9\nlea 20(%esp),%esi\nmov $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npop %ebp\npop %edi\npop %esi\npop %ebx\nadd $44,%esp\nret'))
q.put(0x205000,q.assemble('sub $44,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov 64(%esp),%eax\nmov %eax,20(%esp)\nmovswl 20(%esp),%ebp\nmovswl 22(%esp),%edi\nmov $4,%esi\nmov $0x473329,%eax\njmp *%eax'))
points=[-32768,-1,0,1,2,3,63,125,126,127,128,188,189,190,32767]
cases=[dict(type=t,x=x,y=y,network=(t%2)) for t,x,y in itertools.product(range(40),points,points)]
for start in range(0,len(cases),128):
 batch=cases[start:start+128];body=''
 for c in batch:
  body+=store(0x708d60,c['type'])+store(0x4c2754,1-c['network'])
  for e,cat,flag,nxt in [(4,1,1,5),(5,2,1,6),(6,1,0,7),(7,1,-1,0)]:
   b=0x5c8d60+640*e
   body+=store(b+4,cat)+store(b+0x17e,flag)+store(b+0x86,nxt)
  body+=f"push ${(c['x']&65535)|((c['y']&65535)<<16)}\nmov $0x205000,%eax\ncall *%eax\nadd $4,%esp\n"
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  posts=[]
  while data[pos]==0xa1:
   posts.append(list(struct.unpack_from('<5i',data,pos+1)));pos+=21
  assert data[pos]==0xa2;pos+=1
  c['cell']=list(struct.unpack_from('<2h',data,pos));pos+=4;c['posts']=posts
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-construction-target.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original construction target preparations')
