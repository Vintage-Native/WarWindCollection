"""A2 original activation reference. Payment/status/HP execute unmodified."""
import json, struct
from pathlib import Path
import qemu_probe as q

# Intercept presentation boundaries and record ordered call arguments.
for address, tag, count in [(0x481f80, 0xa1, 1), (0x482200, 0xa2, 2)]:
    q.put(address, q.assemble(f'''push %esi
mov ${tag},%al
outb %al,$0xe9
lea 8(%esp),%esi
mov ${4*count},%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret
'''))
q.put(0x448df0, q.assemble('mov 4(%esp),%eax\nret'))
q.put(0x46acc0, q.assemble('ret'))
def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
speed=struct.unpack('<i',q.get(0x4bbd64,4))[0]
divisor=(speed+2)//2
timer=(struct.unpack('<i',q.get(0x4c6084,4))[0]+divisor//2)//divisor
result=[]
for i, address in enumerate([0x4885d0,0x488790,0x4889d0,0x488ba0]):
 for dispatch in [False, True]:
  for variant in ['normal','poor','computer_early','computer_late','remote','repeat','overflow','neutral','expired','computer_expired']:
     owner=0 if variant=='neutral' else 2 if variant=='remote' else 1
     player=0x8ee0de+owner*0x6e2
     body='xor %eax,%eax\nmov $0x5c9760,%edi\nmov $320,%ecx\nrep stosl\n'
     body+=store(0x4b7a70,1)+store(0x4b3038,0)+store(0x4b3034,2 if variant in ('computer_late','computer_expired') else 0)
     body+=store(0x4c2754,1)+store(0x4bbd60,3)+store(0x4c94b8,0x12345678)
     body+=store(0x4c5e7c,0)+store(0x4c60fc,4)+store(0x4b7df0,0)+store(0x4c60d4,timer)+store(0x4d0f58,123)
     body+=store(player+0x32e,2 if variant.startswith('computer') else 0)
     for off in [0x2f2,0x326,0x31e,0x30a]:body+=store(player+off,100 if variant=='poor' else 10000)
     for e,n in [(4,5),(5,0)]:
       base=0x5c8d60+640*e
       for off,v in [(0,12),(4,1),(0x4a,owner),(0x56,1),(0x5a,0xf0000000),(0x96,n),(0xca,0x7fffffff if variant=='overflow' else 20),(0xe6,0x7fffffff if variant=='overflow' else 10)]:body+=store(base+off,v)
     for _ in range(2 if variant=='repeat' else 1):
      if dispatch: body+=f'push $0\npush $0\npush ${0x6a+i}\npush $4\npush $1\nmov $0x43c030,%eax\ncall *%eax\nadd $20,%esp\n'
      else: body+=f'push $4\nmov ${address},%eax\ncall *%eax\nadd $4,%esp\n'
     if variant.endswith('expired'): body+=store(0x7160a0,1)+'mov $0x40d6b0,%eax\ncall *%eax\n'
     body+='mov $0xa3,%al\noutb %al,$0xe9\n'
     fields=[player+0x326,player+0x32e,0x4c5e7c,0x4d0f58,0x4b7df0,0x4c94b8]
     fields += [0x5c8d60+640*e+off for e in [4,5] for off in [0x5a,0xca,0xe6]]
     for a in fields:body+=dump(a,4)
     body+=dump(0x716098,24)
     data=q.run(body,setup=False,timeout=20);pos=0;music=[]
     while data[pos]!=0xa3:
       tag=data[pos];n={0xa1:1,0xa2:2}[tag];music.append([tag,*struct.unpack_from('<'+'i'*n,data,pos+1)]);pos+=1+4*n
     values=list(struct.unpack_from('<'+'i'*len(fields),data,pos+1));pos+=1+4*len(fields)
     status=list(struct.unpack_from('<6i',data,pos)) if values[4] else []
     result.append(dict(dispatch=dispatch,message=0x6a+i,variant=variant,owner=owner,values=values,status=status,music=music))

p=Path(__file__).parent/'movement/original-leader-abilities.json';p.write_text(json.dumps(result,indent=2)+'\n')
print(f'Captured {len(result)} leader ability cases')
