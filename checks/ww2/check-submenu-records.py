"""Capture all 27 raw construction slots, including hidden/stale bytes."""
import json,struct
from pathlib import Path
import qemu_probe as q
here=Path(__file__).parent
refs=json.loads((here/'movement/original-construction-submenu.json').read_text())
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for a in [0x44be50,0x44be80]:q.put(a,b'\xc3')
# Execute the original 27 kind-byte clear at 0x466dd0..0x466de7.
q.put(0x466de9,q.assemble('pop %ebp\npop %edi\npop %esi\npop %ebx\nadd $52,%esp\nret'))
body='';out=[]
for r in refs:
 body+='mov $0x8ee0de,%edi\nmov $3524,%ecx\nxor %eax,%eax\nrep stosb\n'
 body+='mov $0x4c5cf8,%edi\nmov $351,%ecx\nmov $0xa5,%al\nrep stosb\nmov $0x466dd0,%eax\ncall *%eax\n'
 for off,val in r['fields'].items():body+=store(0x8ee0de+1762+int(off),val)
 body+=store(0x4c5fcc,r['enabled'])+store(0x4bbd7c,1)+store(0x4b7a70,1)
 worker=0x5c9760
 for off,val in [(0,r['workerType']),(4,1),(0x4a,1),(0x13a,r['mode']),(0x10a,r['skill']),(0x10e,r['skill'])]:body+=store(worker+off,val)
 for i in range(4):body+=store(worker+0xba+4*i,0)
 entry=[0x469d90,0x46a030,0x46a2c0,0x46a5d0][r['faction']-1]
 body+=f'push $4\nmov ${entry},%eax\ncall *%eax\nadd $4,%esp\n'+dump(0x4c5cf8,351)
data=q.run(body,setup=False,timeout=60);assert len(data)==351*len(refs)
for i,r in enumerate(refs):
 record={k:r[k] for k in ['faction','workerType','skill','scenario','enabled','mode','fields']}
 record['records']=[list(struct.unpack_from('<Biii',data,351*i+13*j)) for j in range(27)]
 out.append(record)
(here/'movement/original-submenu-records.json').write_text(json.dumps(out,separators=(',',':'))+'\n')
print('Captured',len(out),'original complete slot arrays with stale-byte sentinels')
