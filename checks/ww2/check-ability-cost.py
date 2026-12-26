"""Original selected-ability mana check 0x48cf10; no gate/helper interception."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
refs=[]
# Keep a nonempty valid selection: the empty index-21 branch reads an uninitialized local.
for index,group,mana,half,cargo in itertools.product(range(31),[0,1],[-2147483648,-1,0,1,50,100000,2147483647],[0,1],[0,1]):
 refs.append(dict(index=index,group=group,mana=mana,half=half,cargo=cargo))
for start in range(0,len(refs),128):
 batch=refs[start:start+128];body=''
 for c in batch:
  body+=store(0x4c5e58,4)+store(0x4c6178,0x801 if c['group'] else 4)+store(0x8ee0de+1762+0x32e,0x80000000 if c['half'] else 0)
  for e in [4,5]:
   b=0x5c8d60+640*e
   body+=store(b,12)+store(b+4,1)+store(b+0x4a,1)+store(b+0xe6,c['mana'])+store(b+0x86,5 if e==4 and c['group'] else 0)
   for slot in range(4):body+=store(b+0xba+4*slot,6 if c['cargo'] else 0)
  body+=f"push $4\npush ${c['index']}\nmov $0x48cf10,%eax\ncall *%eax\nadd $8,%esp\noutb %al,$0xe9\n"
 data=q.run(body,setup=False,timeout=20);assert len(data)==len(batch)
 for c,result in zip(batch,data):c['result']=result
Path(__file__).with_name('movement').joinpath('original-ability-cost.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original selected-ability mana gates')
