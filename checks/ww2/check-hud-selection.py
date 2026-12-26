"""B1 HUD panel modes produced by real selection-list routines."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v&0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
cases=[];base=0x5c8d60
for op in [0,1,2]:
 for count in [0,1,2,7,12]:
  if op==1 and count==0:continue
  for cat in [1,2,3,7]:
   for page in [0,1,2]:
    c=dict(op=op,count=count,category=cat,page=page)
    body=''
    for e in range(4,18):
     for off,v in [(0,33),(4,cat),(0x4a,1),(0x56,1),(0x82,0),(0x86,0)]:body+=store(base+640*e+off,v)
    ids=list(range(5,5+count))
    for i,e in enumerate(ids):
     body+=store(base+640*e+0x82,ids[i-1] if i else 0)+store(base+640*e+0x86,ids[i+1] if i+1<count else 0)
    for a,v in [(0x4c5e58,ids[0] if ids else 0),(0x4c616c,count),(0x4c5e7c,0),
                (0x4c6168,3),(0x4c6170,2),(0x4c6160,page),(0x4b7a70,1)]:body+=store(a,v)
    for a in range(0x716070,0x716080,4):body+=store(a,19)
    for slot in range(27):body+=f'movb $9,{0x4c5cf8+13*slot}\n'
    fn,arg=[(0x470370,4),(0x470240,5),(0x470690,1)][op]
    body+=f'push ${arg}\nmov ${fn},%eax\ncall *%eax\nadd $4,%esp\n'
    for a in [0x4c5e58,0x4c616c,0x4c5e7c,0x4c6168,0x4c6170,0x4c6160]:body+=dump(a,4)
    body+=dump(0x716070,16)
    for slot in range(27):body+=dump(0x4c5cf8+13*slot,1)
    data=q.run(body,setup=False,timeout=20)
    assert len(data)==67,len(data)
    c['values']=list(struct.unpack_from('<10i',data));c['kinds']=list(data[40:]);cases.append(c)
Path(__file__).with_name('movement').joinpath('original-hud-selection.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original HUD selection-mode transitions')
