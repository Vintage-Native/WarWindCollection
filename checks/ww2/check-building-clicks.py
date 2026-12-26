"""Original 0x472431 building record dispatch, with posts/notices captured."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for addr,tag,n in [(0x43c030,0xa1,5),(0x46acc0,0xa4,2)]:
 q.put(addr,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov ${4*n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
q.put(0x448df0,bytes.fromhex('8b442404c3'))
# Slot 12, right column row 1; reproduce frame established before 0x472431.
q.put(0x205000,q.assemble('sub $16,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmovl $121,16(%esp)\nmov $2,%ebp\nmov $1,%esi\nmov $12,%eax\nmov $36,%ecx\nmov $156,%edi\nmov $0x472431,%edx\njmp *%edx'))
cases=[dict(command=c,kind=k,mask=m,owner=o,network=n) for c,k,m,o,n in itertools.product([-1,0,1,0x3f,0x67,0x68,0x93,0x94,0x95,0xa0,0xa1,0xa2,0x7fffffff],[0,4,6,255],[0,0xf0200000],[1,2],[0,1])]
cases += [dict(command=0,kind=4,mask=m,owner=1,network=0) for m in [0x10000000,0x20000000,0x40000000,0x80000000,0x200000,0x400000]]
for start in range(0,len(cases),64):
 batch=cases[start:start+64];body=''
 for c in batch:
  for a in [0x4c94b4,0x4c94b8,0x4c94bc,0x5c44e4,0x716070,0x716074,0x716078,0x71607c]:body+=store(a,0x12345678)
  body+=store(0x4c5e58,4)+store(0x4b7a70,1)+store(0x4c5e7c,0x100)+store(0x4c2754,1-c['network'])
  b=0x5c8d60+640*4
  body+=store(b,1)+store(b+4,3)+store(b+0x4a,c['owner'])+store(b+0x56,5)
  slot=0x4c5cf8+156
  body+=store(slot,c['kind'])+store(slot+1,c['command'])+store(slot+5,c['mask'])
  body+='mov $0x205000,%eax\ncall *%eax\nmov $0xa3,%al\noutb %al,$0xe9\n'
  for a,n in [(0x4c94b4,12),(0x5c44e4,4),(0x716070,16),(0x4c5e7c,4),(b+0x56,4)]:body+=dump(a,n)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  events=[]
  while data[pos]!=0xa3:
   tag=data[pos];n={0xa1:5,0xa4:2}[tag]
   events.append([tag,*struct.unpack_from('<'+'I'*n,data,pos+1)]);pos+=1+4*n
  pos+=1;c['values']=list(struct.unpack_from('<10I',data,pos));pos+=40;c['events']=events
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-building-clicks.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original building clicks')
