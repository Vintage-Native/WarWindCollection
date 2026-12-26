"""B3 original camera, project hit and carrier helpers; graphics callback only stubbed."""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def call(a,arg): return f'push ${arg & 0xffffffff}\nmov ${a},%eax\ncall *%eax\nadd $4,%esp\n'
def result(): return 'mov %eax,0x210010\n'+dump(0x210010,4)
cases=[]
q.put(0x46b8d0,q.assemble('mov 4(%esp),%eax\nmov %eax,0x210014\nret'))
for width,height in [(128,128),(19,17),(20,18),(-2147483648,2147483647)]:
 for x in [-32768,-1,0,11,12,13,119,120,127,32767,65548]:
  for y in [-32768,0,9,10,11,119,120,127,32767]:
   cases.append(dict(kind='camera',x=x,y=y,width=width,height=height))
for x in [505,506,621,622,65536+506,-32768]:
 for y in list(range(85,331))+[-32768,32767,65536+98]:
  cases.append(dict(kind='hit',x=x,y=y))
for carried in [0,32]:
 for head in [0,8,9]:
  for slot in [-1,0,1,2,3]:
   cases.append(dict(kind='carrier',carried=carried,head=head,slot=slot))
for start in range(0,len(cases),64):
 batch=cases[start:start+64];body=''
 for c in batch:
  if c['kind']=='camera':
   body+=store(0x5c8d60+640*4+0x4e,(c['x']&65535)|((c['y']&65535)<<16))
   body+=store(0x4c61a8,c['width'])+store(0x4c61ac,c['height'])+call(0x479110,4)
   for a in [0x743314,0x743318,0x72b184,0x72b180,0x210014]:body+=dump(a,4)
  elif c['kind']=='hit':
   body+=store(0x210000,(c['x']&65535)|((c['y']&65535)<<16))+call(0x471530,0x210000)+result()
  else:
   body+=store(0x4b7a70,1)+store(0x8ee0de+1762+0x38a,c['head'])+store(0x5c8d60+640*4+0x56,c['carried'])
   for e in [8,9]:
    body+=store(0x5c8d60+640*e+0x76,9 if e==8 else 0)
    for slot in range(4):body+=store(0x5c8d60+640*e+0xba+4*slot,4 if slot==c['slot'] else 0)
   body+=call(0x470e10,4)+result()
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  n=5 if c['kind']=='camera' else 1
  c['result']=list(struct.unpack_from('<'+'i'*n,data,pos));pos+=4*n
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-hud-navigation.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original HUD navigation helper cases')
