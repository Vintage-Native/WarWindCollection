"""A3 original post effects, HUD dispatch and border draw arguments."""
import json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def hook(a,n):
 q.put(a,q.assemble(f'''push %esi
lea 8(%esp),%esi
mov ${n*4},%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret'''))
base=0x5c9760
posts=[]
body='';fixtures=[]
for msg in [0xd8,0xd9,0xdb,0xda]:
 for cat in [1,2,3]:
  for mode in [0,6,7]:
   for flags in [0,0x80000038,0x40038]:
    fixtures.append((msg,cat,mode,flags))
    body+=store(base+4,cat)+store(base+0x13a,mode)+store(base+0x14e,flags)+store(base+0x1ec,0x12345678)
    body+=f'push $0\npush $1\npush ${msg}\npush $4\npush $1\nmov $0x43c030,%eax\ncall *%eax\nadd $20,%esp\n'
    body+=dump(base+0x14e,4)+dump(base+0x1ec,4)
data=q.run(body,setup=False,timeout=20)
for i,(msg,cat,mode,flags) in enumerate(fixtures):posts.append(dict(message=msg,category=cat,mode=mode,flags=flags,values=list(struct.unpack_from('<2i',data,i*8))))
# Stop at the next HUD region; nonlocal/page exits use the routine's original epilogue.
q.put(0x471253,q.assemble('pop %edi\npop %esi\npop %ebx\nret'))
q.put(0x43c030,q.assemble('movb $1,0x210000\nret'))
# Capture arguments into scratch, marking whether post ran.
q.put(0x43c030,q.assemble('''movb $1,0x210000
push %esi
push %edi
lea 12(%esp),%esi
mov $0x210004,%edi
mov $5,%ecx
rep movsl
pop %edi
pop %esi
ret'''))
clicks=[]
for owner in [1,2]:
 for gate in [0,1]:
  body=store(0x4c5e58,4)+store(base+0x4a,owner)+store(0x4b7a70,1)+store(0x729178,0)+store(0x4c2754,gate)
  points=[(x,y) for x in [504,505,532,533,534,535,562,563,564,565,592,593,594,595,622,623] for y in [222,223,250,251]]
  for x,y in points:
   body+=store(0x210000,0)+f'push ${x+(y<<16)}\nmov $0x471130,%eax\ncall *%eax\nadd $4,%esp\n'+dump(0x210000,24)
  data=q.run(body,setup=False,timeout=20)
  for i,(x,y) in enumerate(points):
   values=struct.unpack_from('<6i',data,24*i)
   clicks.append(dict(owner=owner,gate=gate,x=x,y=y,posts=[list(values[1:])] if values[0] else []))
# Run the original unit and vehicle active-border blocks, then capture their fill strips.
rectangle_code=q.get(0x44d3b0,64)
q.put(0x467748,q.assemble('ret'));q.put(0x46814a,q.assemble('ret'))
rectangles=[]
for entry in [0x467673,0x468065]:
 fixtures=[(flags,pulse) for flags in [0,0x10,8,0x18] for pulse in range(14)]
 body=store(0x4c5e58,4)
 for flags,pulse in fixtures:
  body+=store(base+0x14e,flags)+store(0x4dc8ec,pulse)+f'mov ${base+0x14e},%edi\nmov ${entry},%eax\ncall *%eax\n'
 hook(0x44d3b0,6)
 data=q.run(body,setup=False,timeout=20)
 q.put(0x44d3b0,rectangle_code);hook(0x44d310,5)
 # Clip bounds encompass the stance region.
 clip=store(0x4dc490,0)+store(0x4dc494,639)+store(0x4dc498,0)+store(0x4dc49c,479)
 strips=q.run(clip+body,setup=False,timeout=20)
 for i,(flags,pulse) in enumerate(fixtures):
  rectangles.append(dict(entry=entry,flags=flags,pulse=pulse,rectangle=list(struct.unpack_from('<6i',data,i*24)),
   strips=[list(struct.unpack_from('<5i',strips,i*80+j*20)) for j in range(4)]))
# Execute byte increment/division directly, including all UInt8 overflow cases.
q.put(0x46d631, b'\xc3')
body = ''
for pulse in range(256):
 body += store(0x4dc8ec, pulse) + 'mov $0x46d613,%eax\ncall *%eax\n' + dump(0x4dc8ec,1)
pulse_next = list(q.run(body,setup=False,timeout=20))
assert len(pulse_next) == 256
p=Path(__file__).parent/'movement/original-stances.json'
p.write_text(json.dumps(dict(posts=posts,clicks=clicks,rectangles=rectangles,pulseNext=pulse_next),indent=2)+'\n')
print(f'Captured {len(posts)} stance post cases, {len(clicks)} clicks, {len(rectangles)} original border/strip cases')
