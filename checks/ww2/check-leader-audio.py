"""Original 0x482200 voice and music resource dispatch (digital audio available)."""
import json,struct
from pathlib import Path
import qemu_probe as q
q.put(0x448dc0,q.assemble('mov $1,%eax\nret'))
for address,tag,count in [(0x449c80,0xa1,2),(0x4497e0,0xa2,4)]:
 q.put(address,q.assemble(f'''push %esi
mov ${tag},%al
outb %al,$0xe9
lea 8(%esp),%esi
mov ${count*4},%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
results=[]
for kind in [12,13,31,32,49,50,65,66,67,68,69]:
 for event in range(1,5):
    body=f'movl $1,0x4b7a70\nmovl $4,{0x8ee0de+0x6e2+0x37e}\nmovl ${kind},0x5c9760\nmovl $1,0x5c9764\n'
    body+=f'push $4\nmov $0x465460,%eax\ncall *%eax\nadd $4,%esp\npush ${event}\npush %eax\nmov $0x482200,%eax\ncall *%eax\nadd $8,%esp\n'
    data=q.run(body,setup=False,timeout=20);events=[];pos=0
    while pos<len(data):
      tag=data[pos];n={0xa1:2,0xa2:4}[tag];args=list(struct.unpack_from('<'+'I'*n,data,pos+1));events.append([tag,*args]);pos+=1+4*n
    results.append(dict(kind=kind,event=event,events=events))
p=Path(__file__).parent/'movement/original-leader-audio.json';p.write_text(json.dumps(results,indent=2)+'\n')
print(f'Captured {len(results)} original leader voice/music cases')
