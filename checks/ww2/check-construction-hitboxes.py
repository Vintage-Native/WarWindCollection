"""Original panel-3 grid hit test through 0x471f00, stopping at slot dispatch."""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x472189,q.assemble('mov %eax,0x210000\nmov %esi,0x210008\nmov 28(%esp),%eax\nmov %eax,0x210004\npop %ebp\npop %edi\npop %esi\npop %ebx\nadd $16,%esp\nret'))
# The off-HUD tail is outside this panel's hit test.
q.put(0x472604,q.assemble('pop %ebp\npop %edi\npop %esi\npop %ebx\nadd $16,%esp\nret'))
xs=list(range(503,655))+[-32768,-1,32767,65536+505]
ys=list(range(94,318))+[-32768,-1,32767,65536+96]
points=[(x,y) for x in xs for y in ys]
refs=[]
for start in range(0,len(points),256):
 batch=points[start:start+256]
 body=store(0x4c5fa0,1)+store(0x4c6168,3)
 for x,y in batch:
  for i in range(3): body+=store(0x210000+4*i,-1)
  body+=f'push ${(x & 65535)|((y & 65535)<<16)}\nmov $0x471f00,%eax\ncall *%eax\nadd $4,%esp\n'+dump(0x210000,12)
 data=q.run(body,setup=False,timeout=20)
 assert len(data)==12*len(batch)
 for i,(x,y) in enumerate(batch): refs.append([x,y,*struct.unpack_from('<3i',data,12*i)])
Path(__file__).with_name('movement').joinpath('original-construction-hitboxes.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original construction hitbox coordinates')
