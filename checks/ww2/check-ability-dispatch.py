"""Original 0x489ce0 and 0x48c740, preserving gates and capturing downstream posts."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for addr,tag,n in [(0x43c030,0xa1,5),(0x4497e0,0xa2,4),(0x46acc0,0xa4,2)]:
 q.put(addr,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov ${4*n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
q.put(0x448df0,bytes.fromhex('8b442404c3'))
refs=[dict(index=i,flags=f,mana=m,network=n,direct=d) for i,f,m,n,d in itertools.product(range(31),[0,0x10000000,0x20000000,0x80,0x80000000],[-1,100000],[0,1],[0,1])]
for start in range(0,len(refs),64):
 batch=refs[start:start+64];body=''
 for c in batch:
  for a in [0x4c94b4,0x4c94b8,0x4c94bc]:body+=store(a,0x12345678)
  body+=store(0x4c5e58,4)+store(0x4c6178,0x801)+store(0x4c2754,1-c['network'])+store(0x8ee0de+1762+0x32e,c['flags'])+store(0x4bbd7c,1)
  for e in [4,5]:
   b=0x5c8d60+640*e
   body+=store(b,12)+store(b+4,1)+store(b+0x4a,1)+store(b+0xe6,c['mana'])+store(b+0x86,5 if e==4 else 0)+store(b+0x82,0 if e==4 else 4)+store(b+0x56,4)+store(b+0x14e,0)
   for j in range(4):body+=store(b+0xba+4*j,0)
  body+=store(0x5c8d60+640*5+0x4e,0xfffe8000)
  if c['direct']:body+=f"push ${c['index']}\npush $5\nmov $0x48c740,%eax\n"
  else:body+=f"push $5\npush ${c['index']}\nmov $0x489ce0,%eax\n"
  body+='call *%eax\nadd $8,%esp\nmov $0xa3,%al\noutb %al,$0xe9\n'+dump(0x4c94b4,12)+dump(0x5c8d60+640*5+0x56,4)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  events=[]
  while data[pos]!=0xa3:
   tag=data[pos];n={0xa1:5,0xa2:4,0xa4:2}[tag]
   events.append([tag,*struct.unpack_from('<'+'I'*n,data,pos+1)]);pos+=1+4*n
  pos+=1;c['values']=list(struct.unpack_from('<4I',data,pos));pos+=16;c['events']=events
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-ability-dispatch.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original ability activation/dispatch cases')
