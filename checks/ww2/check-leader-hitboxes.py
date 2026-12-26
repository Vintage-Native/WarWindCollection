"""Capture ability-only 0x470e80 dispatch, stopping at next HUD region."""
import json,struct
from pathlib import Path
import qemu_probe as q
q.put(0x4710e2,q.assemble('pop %ebp\npop %edi\npop %esi\npop %ebx\nret'))
q.put(0x43c030,q.assemble('''push %esi
mov $0xa1,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
result=[]
for kind in [0,12,13,31,32,49,66,68]:
 for gate in [0,1]:
    cases=[(x,y) for x in [491,492,512,513,514,534,535] for y in [55,56,71,72,73,86,87,88,89]]
    body=f'movl $0,0x5c6d14\nmovl $1,0x4b7a70\nmovl $4,{0x8ee0de+0x6e2+0x37e}\nmovl ${kind},0x5c9760\nmovl ${gate},0x4c2754\n'
    for x,y in cases:
      body+=f'mov $0xa2,%al\noutb %al,$0xe9\npush $0\npush ${x+(y<<16)}\nmov $0x470e80,%eax\ncall *%eax\nadd $8,%esp\n'
    data=q.run(body,setup=False,timeout=20);pos=0
    for x,y in cases:
      assert data[pos]==0xa2;pos+=1;posts=[]
      if pos<len(data) and data[pos]==0xa1:
        posts.append(list(struct.unpack_from('<5i',data,pos+1)));pos+=21
      result.append(dict(kind=kind,gate=gate,x=x,y=y,posts=posts))
    assert pos==len(data)
p=Path(__file__).parent/'movement/original-leader-hitboxes.json';p.write_text(json.dumps(result,indent=2)+'\n')
print(f'Captured {len(result)} original leader hitbox/capability/queue cases')
