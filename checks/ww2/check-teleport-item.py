"""A4 original teleport decision/field writes; capture landing/deletion boundaries."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
for addr,scratch,count in [(0x40a360,0x210000,3),(0x435e70,0x210010,1)]:
 q.put(addr,q.assemble(f'''push %esi
push %edi
lea 12(%esp),%esi
mov ${scratch},%edi
mov ${count},%ecx
rep movsl
pop %edi
pop %esi
ret'''))
q.put(0x40e730,q.assemble('incl 0x210024\nmov 0x210028,%eax\nret'))
kind=next(t for t in range(90) if struct.unpack('<i',q.get(0x4bc57c+184*t,4))[0]==2)
results=[]
fixtures=[]
for delta in [0,1,6,7,8,9]:
 for special in [0,1]:
  for passable in [0,1]:
   for vehicle in [0,1]:fixtures.append((5,101,1,delta,special,passable,vehicle))
for hp in [-2147483648,-3,-1,0,1,2,2147483647]:
 for special in [0,1]:fixtures.append((5,hp,1,1,special,1,0))
fixtures += [(5,101,0,1,0,1,0),(kind,101,1,1,0,1,0)]
body='';base=0x5c9760
for t,hp,marked,delta,special,passed,vehicle in fixtures:
 body+=f'xor %eax,%eax\nmov ${base},%edi\nmov $480,%ecx\nrep stosl\n'
 for off,v in [(0,t),(4,1),(0x4e,20|(20<<16)),(0xba,5),(0xbe,0),(0xca,hp),(0x13a,0xde),(0x14e,0x80),(0xe2,0x12345678)]:body+=store(base+off,v)
 body+=store(base+640+0x56,(0x20000000 if marked else 0)|(0x2000000 if special else 0))
 body+=store(base+1280+4,2 if vehicle else 0)
 target=(20+delta)|(20<<16)
 body+=f'movw $6,{0x72b190+6*(20*128+20+delta)}\n'
 for a in [0x210000,0x210004,0x210008,0x210010]:body+=store(a,-1)
 body+=store(0x210024,0)+store(0x210028,passed)
 body+=f'push ${target}\npush $4\nmov $0x458940,%eax\ncall *%eax\nadd $8,%esp\n'
 for a in [base+0xca,base+0xe2,base+0x13a,base+0x14e,base+0x56,0x210024]:body+=dump(a,4)
 body+=dump(0x210000,12)+dump(0x210010,4)
data=q.run(body,setup=False,timeout=20)
assert len(data)==40*len(fixtures)
for i,(t,hp,marked,delta,special,passed,vehicle) in enumerate(fixtures):
 results.append(dict(type=t,hp=hp,marked=marked,delta=delta,special=special,passable=passed,vehicle=vehicle,values=list(struct.unpack_from('<10i',data,40*i))))
Path(__file__).with_name('movement').joinpath('original-teleport-item.json').write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} teleport decisions and field transitions')
