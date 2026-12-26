"""Original 4543f0, all switch entries and resource/prerequisite boundaries."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
refs=[]
for command in [-2147483648,-1,*range(105),2147483647]:
 scenarios=[(x,5000,0x30000) for cost in [100,150,200,300,500,700,800,1000,5000] for x in [cost-1,cost,cost+1]]
 scenarios += [(r,t,b) for r in [4999,5000] for t in [4999,5000] for b in [0,0x10000,0x20000,0x30000]]
 scenarios += [(-2147483648,-2147483648,0),(2147483647,2147483647,-1)]
 cases=[dict(command=command,resources=r,technology=t,bits=b,side=1,enabled=1) for r,t,b in scenarios]
 cases += [dict(command=command,resources=0,technology=0,bits=0,side=s,enabled=e) for s,e in [(0,1),(1,0)]]
 body=''
 for c in cases:
  base=0x8ee0de+1762*c['side']
  body+=store(0x4c5fcc,c['enabled'])+store(base+0x2f2,c['resources'])+store(base+0x326,c['technology'])+store(base+0x32a,c['bits'])
  body+=f'push ${command}\npush ${c["side"]}\nmov $0x4543f0,%eax\ncall *%eax\nadd $8,%esp\nmov $4,%ecx\n1: outb %al,$0xe9\nshr $8,%eax\nloop 1b\n'
 data=q.run(body,setup=False,timeout=20);assert len(data)==4*len(cases)
 for c,(result,) in zip(cases,struct.iter_unpack('<I',data)):c['result']=result;refs.append(c)
Path(__file__).with_name('movement').joinpath('original-building-action-gates.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'building action gates')
