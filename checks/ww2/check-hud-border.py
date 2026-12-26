"""0x46aab6 submenu border with real 0x44d3b0 clipping and fill strips."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v&0xffffffff},{a}\n'
q.put(0x46aafa,b'\xc3')
q.put(0x44d310,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
cases=[]
for phase in range(14):
 for rect in [[506,121,528,143],[508,121,532,145],[528,143,506,121],[0,0,0,0],[-1,-1,10,10],[638,478,650,490]]:
  for clip in [[0,0,640,480],[510,125,530,145]]:
   body=store(0x4dc8ec,phase)
   for a,v in zip(range(0x716070,0x716080,4),rect):body+=store(a,v)
   for a,v in zip([0x4dc490,0x4dc498,0x4dc494,0x4dc49c],[clip[0],clip[1],clip[2]-1,clip[3]-1]):body+=store(a,v)
   body+='mov $0x46aab6,%eax\ncall *%eax\n'
   data=q.run(body,setup=False,timeout=20);strips=[]
   for pos in range(0,len(data),21):
    assert data[pos]==0xa1
    strips.append(list(struct.unpack_from('<5i',data,pos+1)))
   cases.append(dict(phase=phase,rect=rect,clip=clip,strips=strips))
Path(__file__).with_name('movement').joinpath('original-hud-border.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original submenu border fill sequences')
