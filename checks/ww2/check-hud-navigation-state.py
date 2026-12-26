"""B3 direct original top-panel transitions; camera sink records ID and cursor."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x5c8d60,bytes(2048*640))
q.put(0x479110,q.assemble('mov 4(%esp),%eax\nmov %eax,0x210000\nmovswl 0x4c6b94,%eax\nmov %eax,0x210004\nret'))
cases=[]
for cursor in [0,4,5,2047,2048]:
 for mode in [0,1,5,6]:
  for flags in [0,2,32]:
   cases.append(dict(x=537,y=25,right=0,cursor=cursor,mode=mode,flags=flags,override=0,portrait=4))
for x,y in [(536,25),(537,24),(537,25),(590,78),(591,78),(590,79),(496,28),(532,51),(495,28),(532,52),(65536+537,65536+25)]:
 for right in [0,1,-1]:
  cases.append(dict(x=x,y=y,right=right,cursor=0,mode=1,flags=32,override=0,portrait=4))
for portrait in [0,4,0x800,0x801]:
 for x,y in [(0,0),(540,40),(510,30)]:
  for right in [0,1]:cases.append(dict(x=x,y=y,right=right,cursor=0,mode=1,flags=0,override=4,portrait=portrait))
addresses=[0x4c6164,0x4c6168,0x4c6170,0x4c6160,0x4c5e7c,0x5c6d14,0x210000,0x210004]
for start in range(0,len(cases),32):
 batch=cases[start:start+32];body=''
 for c in batch:
  for a,v in [(0x4b7a70,1),(0x4c6b94,c['cursor']),(0x4c6164,2),(0x4c6168,0),(0x4c6170,4),(0x4c6160,3),(0x4c5e7c,0x100),(0x5c6d14,c['override']),(0x4c6178,c['portrait']),(0x210000,-1),(0x210004,-1),(0x8ee0de+1762+0x37e,4),(0x8ee0de+1762+0x38a,8)]:body+=store(a,v)
  for e,mode,flags in [(4,c['mode'],c['flags']),(2047,5,0)]:
   for off,v in [(4,1),(0x4a,1),(0x13a,mode),(0x56,flags)]:body+=store(0x5c8d60+640*e+off,v)
  body+=store(0x5c8d60+640*8+0xba,4)
  packed=(c['x']&65535)|((c['y']&65535)<<16)
  body+=f'push ${c["right"] & 0xffffffff}\npush ${packed}\nmov $0x470e80,%eax\ncall *%eax\nadd $8,%esp\n'
  body+='movswl 0x4c6b94,%eax\nmov %eax,0x210008\n'+dump(0x210008,4)
  for a in addresses:body+=dump(a,4)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  c['result']=list(struct.unpack_from('<9i',data,pos));pos+=36
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-hud-navigation-state.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original top-panel state transitions')
