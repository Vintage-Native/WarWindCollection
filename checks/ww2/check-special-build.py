"""Exercise original 454260 with real 426050/425f40 helpers (no hooks)."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
refs=[]
for index in range(9):
 cost=struct.unpack('<i',q.get(0x4c3d08+16*index,4))[0]
 cases=[]
 for faction,category,skill,cargo,resources in itertools.product([1,2,3,4],[1,2],[-1,0,1,2,3,0x7fffffff],[0,1,4],[cost-1,cost,cost+1]):
  cases.append(dict(index=index,faction=faction,category=category,skill=skill,cargo=cargo,resources=resources,side=1,enabled=1))
 for side,enabled in [(0,1),(1,0)]:
  cases.append(dict(index=index,faction=1,category=1,skill=0,cargo=0,resources=-2147483648,side=side,enabled=enabled))
 # Keep each probe's generated code under its reserved code-buffer size.
 for start in range(0,len(cases),64):
  batch=cases[start:start+64];body=''
  for r in batch:
   player=0x8ee0de+1762*r['side'];worker=0x5c8d60+640*4
   body+=store(0x4c5fcc,r['enabled'])+store(player+0x2a,r['faction'])+store(player+0x2f2,r['resources'])
   body+=store(worker+4,r['category'])+store(worker+0x10a,r['skill'])+store(worker+0x10e,r['skill'])
   for slot in range(4):
    item=10+slot;address=0x5c8d60+640*item
    body+=store(worker+0xba+4*slot,item)+store(address,13 if slot<r['cargo'] else 0)+store(address+0x56,0x2000000 if slot%2==0 else 0)
   body+=f'push $4\npush ${index}\npush ${r["side"]}\nmov $0x454260,%eax\ncall *%eax\nadd $12,%esp\n'
   body+='mov $4,%ecx\n1: outb %al,$0xe9\nshr $8,%eax\nloop 1b\n'
  data=q.run(body,setup=False,timeout=20);assert len(data)==4*len(batch)
  for r,(result,) in zip(batch,struct.iter_unpack('<I',data)):r['result']=result;refs.append(r)
 print('gate',index,'captured',flush=True)
Path(__file__).with_name('movement').joinpath('original-special-build.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'special construction gates')
