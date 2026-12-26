"""Capture 0x46a820 with original role helper and table, intercepting only draws."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for address,tag in [(0x44be50,0xa1),(0x44be80,0xa2)]:
 q.put(address,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
def role(t):
 flags=struct.unpack('<H',q.get(0x4bc586+184*t,2))[0]
 return 0 if flags&128 else 2 if flags&256 else 3 if flags&512 else 1 if flags&64 else 4
representatives={}
for t in range(137):representatives.setdefault(role(t),t)
cases=[]
for r,t in sorted(representatives.items()):
 for skill in [-2147483648,-1,0,1,2,3,4,5,6,7,2147483647]:
  cases.append([(t,skill)])
  for rr,tt in sorted(representatives.items()):cases.append([(t,skill),(tt,3)])
refs=[]
for members in cases:
 body=store(0x4c5e58,4)+store(0x4c6168,3)+store(0x4c6170,7)+store(0x4b7a70,1)+store(0x8ee0de+1762+0x2a,1)
 body+='mov $0x4c5cf8,%edi\nmov $351,%ecx\nmov $0x5a,%al\nrep stosb\n'
 for i,(t,skill) in enumerate(members):
  b=0x5c8d60+640*(4+i)
  body+=store(b,t)+store(b+0x11e,skill)+store(b+0x86,5+i if i+1<len(members) else 0)
 body+='mov $0x46a820,%eax\ncall *%eax\nmov $0xa3,%al\noutb %al,$0xe9\n'+dump(0x4c5cf8,351)+dump(0x4c6170,4)
 data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
 while data[pos]!=0xa3:
  tag=data[pos];assert tag in [0xa1,0xa2]
  draws.append([tag,*struct.unpack_from('<5I',data,pos+1)]);pos+=21
 pos+=1
 slots=[list(struct.unpack_from('<Biii',data,pos+13*i)) for i in range(27)]
 assert len(data)==pos+355
 refs.append(dict(members=members,draws=draws,slots=slots,panel=struct.unpack_from('<i',data,pos+351)[0]))
Path(__file__).with_name('movement').joinpath('original-ability-submenu.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original ability panels; representative types',representatives)
