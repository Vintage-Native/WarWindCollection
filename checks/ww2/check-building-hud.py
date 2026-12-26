"""0x490cd0 + real 0x468194 drawing branch; only the fill sink is intercepted."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
q.put(0x205000,q.assemble('mov $4,%ebx\nmov $0x468194,%edx\njmp *%edx'))
q.put(0x4681c8,b'\xc3')
q.put(0x44d100,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
cases=[]
for t in range(40):
 maximum=struct.unpack('<i',q.get(0x4ca5cc+110*t,4))[0]
 values=sorted(set([-2147483648,-1,0,1,2,maximum//2,maximum-1,maximum,maximum+1,2147483647]+list(range(0,max(0,maximum)+1))))
 for hp in values:
  if not -2147483648<=hp<=2147483647: continue
  cases.append(dict(type=t,hp=hp,maximum=maximum))
for start in range(0,len(cases),128):
 batch=cases[start:start+128];body=''
 for c in batch:
  body+=store(0x5c8d60+640*4,c['type'])+store(0x5c8d60+640*4+0xca,c['hp'])
  body+='push $4\nmov $0x490cd0,%eax\ncall *%eax\nadd $4,%esp\n'
  body+='mov %eax,0x210000\nmov $0x205000,%edx\ncall *%edx\nmov $0xa3,%al\noutb %al,$0xe9\n'
  body+='mov $0x210000,%esi\nmov $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  c['draw']=[]
  if data[pos]==0xa1:
   c['draw']=list(struct.unpack_from('<5i',data,pos+1));pos+=21
  assert data[pos]==0xa3;pos+=1
  c['scaled']=struct.unpack_from('<i',data,pos)[0];pos+=4
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-building-hud.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original building HP widths and fill calls')
