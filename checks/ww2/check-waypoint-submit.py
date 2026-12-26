"""Compare-ready captures of 0x472b90, with post intercepted at the call boundary."""
import json
import struct
from pathlib import Path
import qemu_probe as q

q.put(0x43c030, q.assemble("""
push %esi
mov $0xa1,%al
outb %al,$0xe9
lea 8(%esp),%esi
mov $20,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
pop %esi
ret
"""))

def store(address, value):
    return f"movl ${value & 0xffffffff},{address}\n"

results=[]
original_occupant = q.get(0x408610, 6)
for group, selected_endpoint in [(False,False),(True,False),(False,True),(True,True)]:
    q.put(0x408610, original_occupant)
    body=store(0x4c5e58,4)+store(0x4c6178,0x801 if group else 4)+store(0x4c2754,1)+store(0x4c6198,1)
    body+="movb $4,0x729140\n"
    points=[(255,255),(12,10),(14,11),(11,9) if selected_endpoint else (16,12),(0,0)]
    if selected_endpoint:
        body += f"movw $4,{0x72b190 + 6*(9*128+11)}\n"
    for index,(x,y) in enumerate(points):
        body+=store(0x729150+4*index,x|(y<<16))
    for entity,link in [(4,5 if group else 0),(5,0)]:
        base=0x5c8d60+640*entity
        body+=store(base+0x86,link)+store(base+0x56,0x30001)
        for offset in range(0x18,0x48,4):
            body+=store(base+offset,offset)
    body+="mov $0x472b90,%eax\ncall *%eax\nmov $0xa2,%al\noutb %al,$0xe9\n"
    for address,size in [(0x4c6198,4),(0x5c8d60+4*640+0x18,48),(0x5c8d60+5*640+0x18,48)]:
        body+=f"mov ${address},%esi\nmov ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    data=q.run(body,setup=False,timeout=20)
    posts=[];offset=0
    while data[offset]==0xa1:
        posts.append(list(struct.unpack_from("<5i",data,offset+1)));offset+=21
    assert data[offset]==0xa2 and len(data)==offset+101,data.hex()
    fields=list(struct.unpack_from("<25i",data,offset+1))
    results.append(dict(group=group,selectedEndpoint=selected_endpoint,posts=posts,patrol=fields[0],fields=fields[1:]))
path=Path(__file__).parent/"movement/original-waypoint-submit.json"
path.write_text(json.dumps(results,indent=2)+"\n")
print("Captured four waypoint submission cases")
