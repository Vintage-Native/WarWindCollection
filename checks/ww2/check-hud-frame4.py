"""B1 frame-4 gate producer: raw global message 0x90 and its notice."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v&0xffffffff},{a}\n'
q.put(0x448df0,q.assemble('mov 4(%esp),%eax\nret'))
q.put(0x46acc0,q.assemble('pushal\nmovb $1,0x210000\nlea 36(%esp),%esi\nmov $0x210004,%edi\nmov $2,%ecx\nrep movsl\npopal\nret'))
cases=[]
for local in [1,2]:
 for blocked in [0,0x40000]:
  for value in [-2147483648,-1,0,1,2,2147483647]:
   body=store(0x4b7a70,local)+store(0x5c8d60+640*4+0x14e,blocked)+store(0x4c5f9c,19)+store(0x210000,0)
   body+=f'push $0\npush ${value}\npush $0x90\npush $4\npush $1\nmov $0x43c030,%eax\ncall *%eax\nadd $20,%esp\n'
   for a,n in [(0x4c5f9c,4),(0x210000,12)]:body+=f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
   data=q.run(body,setup=False,timeout=20);gate,notice,resource,timer=struct.unpack('<iIII',data)
   cases.append(dict(local=local,blocked=blocked,value=value,gate=gate,notice=[resource,timer] if notice else []))
Path(__file__).with_name('movement').joinpath('original-hud-frame4.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original frame-4 gate messages')
