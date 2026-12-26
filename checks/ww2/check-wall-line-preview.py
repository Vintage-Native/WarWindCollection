"""Original wall-line producer and draw caller; no replacement GDI pixel algorithm."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def pack(p):return (p[0]&65535)|((p[1]&65535)<<16)
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x205000,q.assemble('sub $8,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov 0x205100,%eax\nmov %eax,16(%esp)\nmov $0x46e6ab,%eax\njmp *%eax'))
q.put(0x205200,q.assemble('mov 0x4c67c0,%ecx\nmov $0x46d56d,%eax\njmp *%eax'))
q.put(0x46d5bd,b'\xc3')
q.put(0x44d1b0,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $12,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
starts=[(-32768,-32768),(-1,-1),(0,0),(8,25),(31,48),(32,49),(200,200),(487,455),(488,455),(65536+8,65536+25)]
ends=[(-32768,32767),(-1,-1),(0,0),(8,25),(31,48),(32,49),(200,200),(487,455),(504,480),(640,500)]
cameras=[((0,0),(0,0)),((50,60),(49,61)),((49,61),(50,60)),((0x7fffffff,-2147483648),(-32768,32767))]
cases=[dict(start=s,end=e,camera=c,oldCamera=o,cursor=p,held=h,hud=1,line=1) for s,e,(c,o),p,h in itertools.product(starts,ends,cameras,[25,0x12340019,24],[0,1])]
cases += [dict(start=(8,25),end=(504,480),camera=(0,0),oldCamera=(d,0),cursor=25,held=1,hud=h,line=l) for d,h,l in itertools.product([19,20,26,27],[0,1],[0,1,-1])]
for start in range(0,len(cases),64):
 batch=cases[start:start+64];body=''
 for c in batch:
  body+=store(0x205100,pack(c['end']))+store(0x4c94b8,c['cursor'])+store(0x4c67d0,pack(c['start']))+store(0x4c67d4,pack(c['oldCamera']))
  body+=store(0x743314,c['camera'][0])+store(0x743318,c['camera'][1])+store(0x4c5ff0,0x123456a5)+store(0x716060,0x12345678)
  body+=store(0x729168,0x12345678)+store(0x72916c,0x12345678)
  for i in range(4):body+=store(0x5c6d00+4*i,0x12345678)
  body+=store(0x4c615c,c['line'])+store(0x4c67c0,c['held'])+store(0x4c5fa0,c['hud'])
  if c['line']:body+='mov $0x205000,%eax\ncall *%eax\n'
  for a,n in [(0x729168,8),(0x5c6d00,16),(0x716060,4),(0x4c5ff0,4)]:body+=dump(a,n)
  body+='mov $0x205200,%eax\ncall *%eax\nmov $0xa3,%al\noutb %al,$0xe9\n'
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  c['values']=list(struct.unpack_from('<4h6i',data,pos));pos+=32;c['draw']=[]
  if data[pos]==0xa1:
   c['draw']=list(struct.unpack_from('<4hi',data,pos+1));pos+=13
  assert data[pos]==0xa3;pos+=1
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-wall-line-preview.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'wall-line preview states and draw calls')
