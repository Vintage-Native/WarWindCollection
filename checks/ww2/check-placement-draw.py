"""A5 placement rectangle caller and real 0x44d3b0 strip generation."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
q.put(0x46d5bd,b'\xc3')
# End when the caller chooses the distinct wall-line drawing path.
q.put(0x46d576,b'\xc3')
q.put(0x44d310,q.assemble('''push %esi
movb $1,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
rects=[(8,25,56,73),(475,445,523,493),(-16,1,32,49),(200,200,248,248),(248,248,200,200),(8,25,8,49),(20,40,44,40),(488,100,512,124),(-100,-100,-20,-20)]
cases=[dict(rectangle=r,placement=p,line=l,drag=d,startX=x,pulse=phase,color=c) for r,p,l,d,x,phase,c in itertools.product(rects,[0,1,2,-1],[0,1],[0,1],[-1,499,500],[0,6,7,13],[10,15,77]) if p != 0]
# 3,888 cases cover normal callers; exercise all possible raw pulse bytes on one rectangle too.
cases += [dict(rectangle=(100,100,124,124),placement=1,line=0,drag=1,startX=100,pulse=p,color=77) for p in range(256)]
body=store(0x4dc490,8)+store(0x4dc494,487)+store(0x4dc498,25)+store(0x4dc49c,455)+store(0x4c5fa0,1)
for c in cases:
 for i,v in enumerate(c['rectangle']):body+=store(0x5c6d00+4*i,v)
 for a,k in [(0x4c6158,'placement'),(0x4c615c,'line'),(0x4c67c0,'drag'),(0x4c67c8,'startX'),(0x4dc8ec,'pulse'),(0x74338d,'color')]:body+=store(a,c[k])
 body+='mov $0x46d4e4,%eax\ncall *%eax\nxor %eax,%eax\noutb %al,$0xe9\n'
data=q.run(body,setup=False,timeout=60);pos=0
for c in cases:
 strips=[]
 while data[pos]:
  assert data[pos]==1;pos+=1
  strips.append(list(struct.unpack_from('<5i',data,pos)));pos+=20
 pos+=1;c['strips']=strips
assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-placement-draw.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original placement drawing cases')
