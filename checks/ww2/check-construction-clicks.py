"""472189..47237e with the caller's established slot/column/row registers."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for addr,tag,n in [(0x43c030,0xa1,5),(0x4497e0,0xa2,4),(0x46acc0,0xa4,2)]:
 q.put(addr,q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov ${4*n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
q.put(0x448df0,bytes.fromhex('8b442404c3'))
q.put(0x205000,q.assemble('sub $16,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmovl $2,28(%esp)\nmov $1,%esi\nmov $6,%eax\nmov $18,%ecx\nmov $78,%edi\nmov $0x472189,%edx\njmp *%edx'))
cases=[dict(kind=k,index=i,mask=m,owner=o) for k,count in [(2,9),(3,52)] for i in range(count) for m in [0,0x20000000,0xf0000000,0x400000] for o in [1,2]]
cases += [dict(kind=k,index=0x12345678,mask=m,owner=o) for k in [0,1,4,255] for m in [0,0x02000000,0x20000000,0xf0000000,0xa5a5a5a5] for o in [1,2]]
cases += [dict(kind=5,index=0x12345678,mask=0xf0000000,owner=o) for o in [1,2]]
# Kind-5 caller: head guards differ from the saved caster's activation guards.
cases += [dict(kind=5,index=i,mask=0,owner=o,status=s,mana=m,saved=0x12340005)
          for i,s,o,m in itertools.product(range(31),[0,4,16,20,0x100,0x1400,0x8000,0xffff],[0,1,2],[-1,100000])]
refs=[]
for start in range(0,len(cases),32):
 batch=cases[start:start+32];body=''
 for c in batch:
  for a in [0x4c94b4,0x4c94b8,0x4c94bc,0x4c6158,0x4c615c,0x716070,0x716074,0x716078,0x71607c]:body+=store(a,0x12345678)
  body+=store(0x708d60,0x12345678)+store(0x4c5e58,4)+store(0x4b7a70,1)+store(0x4c5e7c,0)+store(0x4c94d8,7)+store(0x4bbd50,1)+store(0x4bbd58,32)
  for e,nextID in [(4,5),(5,0)]:
   b=0x5c8d60+640*e
   body+=store(b+0x86,nextID)+store(b+0x56,4)+store(b+0x4a,c['owner'])
  if 'status' in c:
   body+=store(0x4c5f70,c['saved'])+store(0x4c6178,0x801)+store(0x4c2754,1)+store(0x4bbd7c,1)
   body+=store(0x8ee0de+0x32e,0x30000000)+store(0x8ee0de+1762+0x32e,0x10000000)+store(0x8ee0de+3524+0x32e,0)
   for e in [4,5]:
    b=0x5c8d60+640*e
    body+=store(b,12)+store(b+4,1)+store(b+0xe6,c['mana'])+store(b+0x82,0 if e==4 else 4)+store(b+0x14e,0)
    for j in range(4):body+=store(b+0xba+4*j,0)
   body+=f"movw ${c['status']},0x{0x5c8d60+640*4+0x48:x}\n"
   body+=store(0x5c8d60+640*5+0x4a,2)+store(0x5c8d60+640*5+0x4e,0xfffe8000)
  slot=0x4c5cf8+78
  body+=store(slot,c['kind'])+store(slot+1,c['index'])+store(slot+5,c['mask'])
  body+='mov $0x205000,%eax\ncall *%eax\nmov $0xa3,%al\noutb %al,$0xe9\n'
  for a,n in [(0x4c94b4,12),(0x4c6158,8),(0x708d60,4),(0x716070,16),(0x5c8d60+640*4+0x56,4),(0x5c8d60+640*5+0x56,4),(0x4c5e7c,4),(0x4c94d8,4)]:body+=dump(a,n)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  events=[]
  while data[pos]!=0xa3:
   tag=data[pos];n={0xa1:5,0xa2:4,0xa4:2}[tag]
   events.append([tag,*struct.unpack_from('<'+'I'*n,data,pos+1)]);pos+=1+4*n
  pos+=1;c['values']=list(struct.unpack_from('<14I',data,pos));pos+=56;c['events']=events;refs.append(c)
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-construction-clicks.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original construction clicks')
