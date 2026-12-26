"""0x468410: real gates and upgrade-site query, capturing packed records and ordered blits."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for address,tag in [(0x44be50,0xa1),(0x44be80,0xa2)]:
 q.put(address,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
refs=[]
for t,scenario in itertools.product(range(40),range(12)):
 faction=1 if t<10 else 2 if t<21 else 3 if t<31 else 4
 fields={0x2a:faction,0x2f2:100000,0x31e:100000,0x30a:100000,0x326:100000,0x32a:0x7ffffff,0x34a:2,0x34e:2}
 fields.update({0x36+4*i:1 for i in range(40)})
 if scenario==1:fields[0x32a]=0
 if scenario==2:fields[0x2f2]=0
 if scenario==3:fields[0x326]=0
 if scenario==4:fields[0x34a]=6;fields[0x34e]=4
 if scenario==5:fields[0x34a]=1;fields[0x34e]=6
 if scenario==6:fields[0x34a]=-1;fields[0x34e]=0
 if scenario==7:fields[0x32a]=0x10000
 if scenario==8:fields[0x32a]=0x30000
 busy=int(scenario==9);active=int(scenario!=10);owner=2 if scenario==11 else 1
 body='mov $0x8ee0de,%edi\nmov $3524,%ecx\nxor %eax,%eax\nrep stosb\nmov $0x4c5cf8,%edi\nmov $351,%ecx\nmov $0xa5,%al\nrep stosb\n'
 # The parent clears only kind bytes before invoking the panel.
 for i in range(27):body+=f'movb $0,{0x4c5cf8+13*i}\n'
 for off,v in fields.items():body+=store(0x8ee0de+1762+off,v)
 body+=store(0x4b7a70,1)+store(0x4c5fcc,1)+store(0x4bbd7c,1)
 e=0x5c8d60+640*4
 for off,v in {0:t,4:3,0x4a:owner,0x4e:50|(50<<16),0xca:active,0x14e:busy*0x80000,0x13a:0}.items():body+=store(e+off,v)
 body+='push $4\nmov $0x468410,%eax\ncall *%eax\nadd $4,%esp\nmov $0xa3,%al\noutb %al,$0xe9\n'+dump(0x4c5cf8,351)
 data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
 while data[pos]!=0xa3:
  tag=data[pos];assert tag in [0xa1,0xa2],(t,scenario,data[pos:pos+20])
  draws.append([tag,*struct.unpack_from('<5I',data,pos+1)]);pos+=21
 pos+=1
 slots=[list(struct.unpack_from('<Biii',data,pos+13*i)) for i in range(27)]
 assert len(data)==pos+351
 refs.append(dict(type=t,scenario=scenario,fields=fields,busy=busy,active=active,owner=owner,draws=draws,slots=slots))
 if scenario==11:print('Captured building type',t,flush=True)
Path(__file__).with_name('movement').joinpath('original-building-panel.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'building panels')
