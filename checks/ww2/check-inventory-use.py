"""A4 pickup -> slot click -> real post/consumption. Only audio is intercepted."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for a in [0x4497e0,0x4818f0]:q.put(a,b'\xc3')
results=[]
for kind in [1,3]:
 for charges in [0,1,3]:
  for hp in [10,64,65]:
   base=0x5c9760;item=base+640
   body=f'xor %eax,%eax\nmov ${base},%edi\nmov $320,%ecx\nrep stosl\n'
   for off,v in [(0,5),(4,1),(0x4a,1),(0x4e,20|(20<<16)),(0x56,1),(0x96,5),(0xca,hp)]:body+=store(base+off,v)
   for off,v in [(4,7),(8,kind),(0x4e,20|(20<<16)),(0x62,charges),(0x92,4)]:body+=store(item+off,v)
   for a,v in [(0x4c60fc,4),(0x4c2754,1),(0x4b7a70,1),(0x4b7df0,0),(0x4c5e7c,0),(0x4d0f58,1234),(0x8ee0de+0x32e,0),(0x8ee0de+0x6e2+0x32e,0)]:body+=store(a,v)
   # A simple existing occupant chain at the pickup cell.
   body+=f'movw $4,{0x72b190+6*(20*128+20)}\n'+store(base+0x1ee,5)
   body+=f'push $5\npush ${0x4bc4d0+184*5}\npush ${base}\npush $4\nmov $0x4326c0,%eax\ncall *%eax\nadd $16,%esp\n'
   body+=dump(base,1280)
   body+='push $0\npush $4\npush $5\nmov $0x4712f0,%eax\ncall *%eax\nadd $12,%esp\n'
   body+=dump(base,1280)
   for a in [0x4c60fc,0x4c5e7c,0x4d0f58,0x4b7df0]:body+=dump(a,4)
   body+=dump(0x716098,24)
   data=q.run(body,setup=False,timeout=20)
   assert len(data)==2600,(kind,charges,hp,len(data),data[-50:].hex())
   results.append(dict(kind=kind,charges=charges,hp=hp,pickup=list(data[:1280]),used=list(data[1280:2560]),globals=list(struct.unpack_from('<4i',data,2560)),status=list(struct.unpack_from('<6i',data,2576))))
Path(__file__).with_name('movement').joinpath('original-inventory-use.json').write_text(json.dumps(results,separators=(',',':'))+'\n')
print(f'Captured {len(results)} complete pickup/use/deletion cases')
