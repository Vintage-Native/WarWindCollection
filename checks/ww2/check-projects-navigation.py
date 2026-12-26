"""B3 original mode9 press/release and lookup; camera records target only."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x479110,q.assemble('mov 4(%esp),%eax\nmov %eax,0x210000\nret'))
q.put(0x5c8d60,bytes(2048*640))
q.put(0x716080,bytes(24*24))
rows=[]
for i in range(20):
 e=40+i;kind=[8,9,10,11,12,27,28,31,32,99][i%10];timer=0 if i%7==0 else i+1;owner=2 if i%6==0 else 1
 rows.append([e,kind,timer,owner])
 for a,v in [(0x716098+24*i,e),(0x7160a0+24*i,timer),(0x7160a8+24*i,kind),(0x5c8d60+640*e+0x4a,owner)]:q.put(a,struct.pack('<i',v))
q.put(0x4b7df0,struct.pack('<i',20));q.put(0x4b7a70,struct.pack('<i',1))
cases=[]
for requested in range(-5,30):cases.append(dict(kind='lookup',requested=requested))
for page in [0,1,2]:
 for x in [487,488,505,506,609,621,622,623,624,640]:
  for y in [86,87,97,98,99,119,120,301,302,303,304,305,315,316,317,325,327,328]:
   cases.append(dict(kind='press',page=page,x=x,y=y))
for page in [0,1,2,2147483647]:
 for x in [608,609,623,624]:
  for y in [301,302,316,317]:cases.append(dict(kind='release',page=page,x=x,y=y))
for start in range(0,len(cases),64):
 batch=cases[start:start+64];body=''
 for c in batch:
  for a,v in [(0x4c6168,9),(0x4c6164,c.get('page',0)),(0x4c5e7c,0x100),(0x5c6d14,0),(0x210000,-1)]:body+=store(a,v)
  if c['kind']=='lookup':
   body+=f'push ${c["requested"] & 0xffffffff}\nmov $0x4714d0,%eax\ncall *%eax\nadd $4,%esp\nmov %eax,0x210000\n'
  else:
   packed=(c['x']&65535)|((c['y']&65535)<<16)
   addr=0x471570 if c['kind']=='press' else 0x471f00
   body+=f'push $0\npush ${packed}\nmov ${addr},%eax\ncall *%eax\nadd $8,%esp\n'
  for a in [0x210000,0x5c6d14,0x4c6164,0x4c5e7c]:body+=dump(a,4)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:c['result']=list(struct.unpack_from('<4i',data,pos));pos+=16
 assert pos==len(data),(start,len(data),pos)
Path(__file__).with_name('movement').joinpath('original-projects-navigation.json').write_text(json.dumps(dict(rows=rows,cases=cases),separators=(',',':'))+'\n')
print('Captured',len(cases),'original project lookup/press/release cases')
