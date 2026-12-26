"""Execute 0x458800; intercept deletion only to compare its invocation separately."""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x40a360,q.assemble('''push %esi
push %edi
lea 12(%esp),%esi
mov $0x210000,%edi
mov $3,%ecx
rep movsl
pop %edi
pop %esi
ret'''))
carrier_type=next(t for t in range(90) if struct.unpack('<i',q.get(0x4bc53c+184*t,4))[0]>=2)
maximum=struct.unpack('<i',q.get(0x4bc4d4+184*carrier_type,4))[0]
base=0x5c8d60+4*640; item=0x5c8d60+5*640; second=0x5c8d60+6*640
results=[]
for special in [0,0x2000000]:
 body='';cases=[]
 for hp in [-1,0,maximum-35,maximum-15,maximum-1,maximum,maximum+1,0x7fffffff]:
  for charges in [-1,0,1,2,3,4]:
   for marked in [0,1]:
    cases.append((hp,charges,marked))
    body+=store(base,carrier_type)+store(base+4,1)+store(base+0x14e,0)+store(base+0xca,hp)
    for i in range(4):body+=store(base+0xba+4*i,5 if i==0 else 6)
    body+=store(item+0x56,special|(0x20000000 if marked else 0))+store(item+0x62,charges)+store(second+0x56,0)
    body+=store(0x4d0f58,1234)+store(0x4c5e7c,0x55)
    for i in range(3):body+=store(0x210000+4*i,-1)
    body+='push $4\nmov $0x458800,%eax\ncall *%eax\nadd $4,%esp\n'
    for a in [base+0xca,item+0x56,item+0x62,second+0x56,0x4d0f58,0x4c5e7c]:body+=dump(a,4)
    body+=dump(0x210000,12)
 data=q.run(body,setup=False,timeout=20)
 assert len(data)==36*len(cases)
 for i,(hp,charges,marked) in enumerate(cases):
  results.append(dict(type=carrier_type,hp=hp,charges=charges,marked=marked,special=special,values=list(struct.unpack_from('<9i',data,36*i))))
Path(__file__).with_name('movement').joinpath('original-healing-item.json').write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} healing cases, carrier type {carrier_type}, max HP {maximum}')
