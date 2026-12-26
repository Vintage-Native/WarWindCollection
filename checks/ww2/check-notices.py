"""B4: original notice queue push 0x46acc0, tick tail 0x46ac12..0x46acad, clear 0x46ad80.

Each case runs one operation sequence in one QEMU run, starting with the real
0x46ad80. A tick enters 0x46ac12 through a synthetic frame matching its
epilogue (pop edi/esi/ebx, add esp 4, ret). Only the string sink 0x44c560 is
hooked; it reports the cursor that the real 0x44c490 set and the bytes it
would draw. After every operation the whole 368-byte region is dumped.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q
sink=('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nmov $0x4dc6dc,%esi\nmov $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
      'mov 36(%esp),%esi\n2: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 2b\npopal\nret')
q.put(0x205000,q.assemble(sink));q.put(0x44c560,b'\xe9'+struct.pack('<i',0x205000-0x44c560-5))
rng=random.Random(4)
durations=[1,2,3,5,0,-1,0x10001,160,4,7]
def text(n):return bytes(rng.choice(b'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghij 0123456789.,') for _ in range(n))
cases=[]
for n in range(48):
 ops=[]
 for k in range(14):
  if rng.random()<0.45 or not ops:
   length=rng.choice([0,1,5,20,40,89,90,91,95,97]) if n%3==0 else rng.choice([1,6,12,30])
   ops.append(['push',list(text(length)),rng.choice(durations if n%2 else [1,2,3,4])])
  else:ops.append(['tick'])
 cases.append(dict(ops=ops))
for c in cases:
 body='mov $0x46ad80,%eax\ncall *%eax\n'
 for k,op in enumerate(c['ops']):
  if op[0]=='push':
   addr=0x208000+k*0x80;q.put(addr,bytes(op[1])+b'\0')
   body+=f'push ${op[2] & 0xffffffff}\npush ${addr}\nmov $0x46acc0,%eax\ncall *%eax\nadd $8,%esp\n'
  else:
   body+=f'call 1f\njmp 2f\n1: sub $4,%esp\npush %ebx\npush %esi\npush %edi\nmov $0x46ac12,%eax\njmp *%eax\n2:\n'
  body+='mov $0xee,%al\noutb %al,$0xe9\nmov $0x743190,%esi\nmov $368,%ecx\n3: lodsb\noutb %al,$0xe9\nloop 3b\n'
 data=q.run(body,setup=False,timeout=20);pos=0;results=[]
 for op in c['ops']:
  draws=[]
  while data[pos]==0xa1:
   x,y=struct.unpack_from('<hh',data,pos+1);end=data.index(0,pos+5)
   draws.append([x,y,list(data[pos+5:end])]);pos=end+1
  assert data[pos]==0xee,(pos,data[pos:pos+8]);pos+=1
  results.append(dict(draws=draws,region=list(data[pos:pos+368])));pos+=368
 assert pos==len(data)
 c['results']=results
Path(__file__).with_name('movement').joinpath('original-notices.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original notice-queue sequences,',sum(len(c['ops']) for c in cases),'operations')
