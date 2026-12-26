"""Original faction construction panels: actual gates, ordered blits and slot records."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for address,tag in [(0x44be50,0xa1),(0x44be80,0xa2)]:
 q.put(address,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
refs=[]
for faction,entry,workerType in [(1,0x469d90,12),(2,0x46a030,33),(3,0x46a2c0,52),(3,0x46a2c0,62),(4,0x46a5d0,70)]:
 for skill,scenario in itertools.product([-1,0,1,2,3],range(7)):
  body='mov $0x8ee0de,%edi\nmov $3524,%ecx\nxor %eax,%eax\nrep stosb\nmov $0x4c5cf8,%edi\nmov $351,%ecx\nrep stosb\n'
  fields={0x2a:faction,0x2f2:100000,0x31e:100000,0x30a:100000,0x32a:-1}
  fields.update({0x36+4*i:1 for i in range(40)})
  if scenario==1:fields[0x2f2]=0
  if scenario==2:fields[0x31e]=0
  if scenario==3:fields[0x30a]=0
  if scenario==4:fields.update({0x36+4*i:0 for i in range(40)})
  for off,val in fields.items():body+=store(0x8ee0de+1762+off,val)
  enabled=int(scenario!=5);mode=0x60 if scenario==6 else 0
  body+=store(0x4c5fcc,enabled)+store(0x4bbd7c,1)+store(0x4b7a70,1)
  worker=0x5c8d60+640*4
  body+=store(worker,workerType)+store(worker+4,1)+store(worker+0x4a,1)+store(worker+0x13a,mode)+store(worker+0x10a,skill)+store(worker+0x10e,skill)
  for i in range(4):body+=store(worker+0xba+4*i,0)
  body+=f'push $4\nmov ${entry},%eax\ncall *%eax\nadd $4,%esp\nmov $0xa3,%al\noutb %al,$0xe9\n'+dump(0x4c5cf8,351)
  data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
  while data[pos]!=0xa3:
   tag=data[pos];assert tag in [0xa1,0xa2]
   draws.append([tag,*struct.unpack_from('<5I',data,pos+1)]);pos+=21
  slots=[];pos+=1
  for i in range(27):
   kind,index,mask,frame=struct.unpack_from('<Biii',data,pos+13*i)
   if kind:slots.append([kind,index,mask,frame])
  assert len(data)==pos+351
  refs.append(dict(faction=faction,workerType=workerType,skill=skill,scenario=scenario,enabled=enabled,mode=mode,fields=fields,draws=draws,slots=slots))
 print('captured faction',faction,'worker',workerType,flush=True)
Path(__file__).with_name('movement').joinpath('original-construction-submenu.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original construction panels')
