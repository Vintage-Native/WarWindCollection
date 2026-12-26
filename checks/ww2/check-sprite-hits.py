"""Capture original bounds banks and sprite picks after each render pass, archive entry 12."""
import json
import os
import struct
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
import qemu_probe as q

# Return after the original clear and bank toggle, before unrelated frame work.
q.put(0x46ccfb, bytes.fromhex("5d 5f 5e 5b 83 c4 64 c3"))
table = 0x4dc8f8
base = 0x5c8d60
fields = [[25,0x4e,0], [25,0x1ee,55], [55,4,6], [55,0,17],
          [2,0x13a,6], [3,0x56,2], [4,0x13a,7]]
# Use ordinary IDs and repeat placements to force collisions, including at slot zero.
frames = [
    [[25,-139,-63],[1,-139,-63],[3,-91,-39],[2,-92,-39],[4,10,21],
     [5,-140,-64],[55,25,25],[25,32755,32750]],
    [[1,-139,-63],[25,-139,-63],[2,-139,-63],[3,-139,-63],
     [25,-69,21],[5,-160,-120],[4,580,310]],
    [[25,60,40]]*23 + [[3,60,40],[1,-139,-63]],
    []
]
points = sorted({(x,y) for x in range(4,490,12) for y in range(13,292,12)}
                | {(8,25),(7,25),(8,24),(20,37),(39,56),(40,57),(55,49),(56,49),
                   (286,265),(327,296),(328,297),(59,100),(50,64)})
q.put(0x206000,b"".join(struct.pack("<hh",*p) for p in points))
def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
body = "movl $0,0x743314\nmovl $0,0x743318\nmovl $0,0x4c6750\n"
for e,off,v in fields:
    body += f"movl ${v},{base+640*e+off}\n"
for render in frames:
    for e,x,y in render:
        body += f"pushl ${y}\npushl ${x}\npushl ${e}\nmovl $0x4799c0,%eax\ncall *%eax\naddl $12,%esp\n"
    body += dump(table,10240)
    body += "movl $0x46ccd0,%eax\ncall *%eax\n"
    body += dump(0x4c6750,4)
    body += f"""movl $0x206000,%esi
movl ${len(points)},%edi
2: pushl $1
movswl 2(%esi),%eax
pushl %eax
movswl (%esi),%eax
pushl %eax
movl $0x479820,%eax
call *%eax
addl $12,%esp
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
addl $4,%esi
decl %edi
jnz 2b
"""
data = q.run(body)
pos = 0
results = []
for render in frames:
    rows = list(struct.iter_unpack("<5i",data[pos:pos+10240]))
    pos += 10240
    bank, = struct.unpack_from("<i",data,pos)
    pos += 4
    hits = struct.unpack_from(f"<{len(points)}H",data,pos)
    pos += 2*len(points)
    results.append(dict(draw=render,entries=[[i,*row] for i,row in enumerate(rows) if any(row)],
                        bank=bank,hits=hits))
assert pos == len(data)
# Run the original dispatcher with the starting camera and collect eligible world
# insertions. Feed their real coordinates, in draw order, to the original writer.
def opening_scene(pokes):
    body = "movl $0,0x743314\nmovl $0,0x743318\n"
    for e,off,value in pokes:
        body += f"movl ${value},{base+640*e+off}\n"
    body += """xorl %edi,%edi
1: movl %edi,%eax
shrl $6,%eax
pushl %eax
movl %edi,%eax
andl $63,%eax
pushl %eax
movl $0x4830c0,%eax
call *%eax
addl $8,%esp
testl %eax,%eax
setne %al
outb %al,$0xe9
incl %edi
cmpl $4096,%edi
jne 1b
"""
    for entity in sorted(q.present):
        record = base+640*entity
        category, = struct.unpack("<i",q.get(record+4,4))
        if category in (1,2,3):
            body += (f"pushl ${record+0x52}\npushl ${entity}\npushl ${record}\npushl ${category}\n"
                     "movl $0x40d890,%eax\ncall *%eax\naddl $16,%esp\n")
    data = q.run(body)
    sight = [i for i,v in enumerate(data[:4096]) if v == 0]
    pos, draws = 4096, []
    while pos < len(data):
        tag = data[pos]
        pos += 1
        if tag == 0xfa:
            continue
        assert tag == 0xfd, tag
        _,_,_,x,y,flags,layer,entity,category,_,_,queue = struct.unpack_from("<12i", data, pos)
        pos += 48
        if queue == 0x743390 and entity and category and not flags & 0x40 and layer >= 0:
            draws.append((layer,entity,x,y))
    body = "movl $0,0x4c6750\n"
    for e,off,value in pokes:
        body += f"movl ${value},{base+640*e+off}\n"
    for _,e,x,y in sorted(draws,key=lambda draw:-draw[0]):
        body += f"pushl ${y}\npushl ${x}\npushl ${e}\nmovl $0x4799c0,%eax\ncall *%eax\naddl $12,%esp\n"
    rows = list(struct.iter_unpack("<5i",q.run(body + dump(table,10240))))
    return dict(fields=pokes,visible=sight,entries=[[i,*row] for i,row in enumerate(rows) if any(row)])

scenes = [opening_scene([]), opening_scene([[16,0x4e,4+(8 << 16)]])]
for phase in (1,2,3,4):
    pokes = []
    for facing,e in enumerate((1,2,4,5,6,7,8,9)):
        pokes.extend([[e,0x56,2],[e,0xc,phase],[e,0xea,facing],[e,0x17c,5]])
    scenes.append(opening_scene(pokes))
out = Path(__file__).resolve().parent/"movement"/"original-sprite-hits.json"
out.write_text(json.dumps(dict(fields=fields,points=points,frames=results,scenes=scenes),separators=(",",":"))+"\n")
print(f"Captured {len(results)} bounds tables and {len(results)*len(points)} original sprite hits")
