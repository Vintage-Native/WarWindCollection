"""Full 0x487af0 with real target gate and real 0x492330 building lookup."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
q.put(0x43c030,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
cases=[]
for command,t in [(16,87),(148,87),(149,87),(152,24),(155,87),(158,87)]:
 for flags in [0,0xfffbffff]:
  body=store(0x4b7a70,2)+store(0x4c5e58,4)+store(0x4b3034,0)+store(0x4c2754,0)+store(0x5c44e4,command)
  body+=store(0x8ee0de+1762+0x2a,2)+store(0x8ee0de+3524+0x2a,1)
  for i in range(12):body+=store(0x8ee0de+3524+0x332+4*i,6)+store(0x5c8d60+640*5+0x102+4*i,0)
  for e,values in [(4,{0:11,4:3,0x4a:2,0x4e:10|(10<<16)}),(5,{0:t,4:1,0x4a:2,0x14e:flags,0x4e:50|(60<<16),0x1ee:6}),(6,{0:11,4:3,0x4a:2,0x56:0,0x4e:50|(60<<16)})]:
   for off,v in values.items():body+=store(0x5c8d60+640*e+off,v)
  body+=f'movw $5,{0x72b190+6*(50+128*60)}\npush $5\npush ${command}\npush $4\nmov $0x487af0,%eax\ncall *%eax\nadd $12,%esp\n'
  data=q.run(body,setup=False,timeout=20);events=[]
  assert len(data)%21==0
  for pos in range(0,len(data),21):
   assert data[pos]==0xa1
   events.append(list(struct.unpack_from('<5I',data,pos+1)))
  cases.append(dict(command=command,type=t,flags=flags,events=events))
Path(__file__).with_name('movement').joinpath('original-building-target-full.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'full building target calls')
