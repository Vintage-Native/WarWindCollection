"""Record 0x47a310 click sequences, including full-list and distance rejection."""
import json
import struct
from pathlib import Path
import qemu_probe as q

q.put(0x448df0, bytes.fromhex("8b442404c3"))
q.put(0x46acc0, bytes.fromhex("c3"))
sequences = [
    [(12,10),(15,10),(15,10)],
    [(12,10),(13,10),(14,10),(15,10),(16,10)],
    [(120,120),(12,10),(12,10)],
    [(11,9)],
]
results = []
for group in [False, True]:
    for points in sequences:
        body = f"movl $4,0x4c5e58\nmovl ${0x801 if group else 4},0x4c6178\nmovl $1,0x4b7a70\nmovb $0,0x729140\nmovl $1,0x4c6198\n"
        for entity, link in [(4,5 if group else 0),(5,0)]:
            base=0x5c8d60+640*entity
            body += f"movl ${link},{base+0x86}\nmovl $1,{base+0x4a}\nmovl $1,{base+4}\nmovl $1,{base+0x56}\n"
        for x,y in points:
            body += f"push ${x|(y<<16)}\nmov $0x47a310,%eax\ncall *%eax\nadd $4,%esp\n"
            body += "outb %al,$0xe9\n"
            for address,size in [(0x729140,1),(0x74338c,1),(0x716064,1),(0x4c6198,4),(0x729150,20)]:
                body += f"mov ${address},%esi\nmov ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
        data=q.run(body,setup=False,timeout=20)
        assert len(data)==28*len(points),data.hex()
        states=[]
        for offset in range(0,len(data),28):
            state=data[offset:offset+28]
            states.append(dict(ready=state[0],count=state[1],limit=state[2],full=state[3],
                               patrol=struct.unpack_from("<i",state,4)[0],
                               points=list(struct.unpack_from("<10h",state,8))))
        results.append(dict(group=group,clicks=points,states=states))
path=Path(__file__).parent/"movement/original-command-waypoints.json"
path.write_text(json.dumps(results,indent=2)+"\n")
print(f"Captured {sum(len(r['clicks']) for r in results)} waypoint clicks")
