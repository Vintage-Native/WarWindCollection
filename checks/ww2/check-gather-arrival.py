"""Record mode-0x0b (gathering) and mode-0x86 (walking to a search line) arrivals from WARWIND2.EXE, archive entry 30.

Each case runs the original unit update 0x432a70 once on mover 2 (1x1, owner 1) or 279 (2x2, owner 3) in
mode 11 with an empty path at phase 0, so the stepper reaches the arrival 0x42fc60 → 0x42fcd3 (a hook counts
the entries). Resource cells (scenery 0–8) within 17 cells of the mover are cleared to 0x172 first, then each
case places its own. Output movement/original-gather-arrival.json in the deposit fixture's format, plus the
status list rows.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE, DEPOT, CARGO = 0x5c8d60, 180, 285
D = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                             "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9"+struct.pack("<i", 0x200400-0x4488d5))
q.put(0x448910, b"\xc3")
# Count entries to the arrival dispatcher 0x42fc60 (its first 5 bytes: sub esp,0xc; push ebx; push esi).
q.put(0x200500, bytes.fromhex("ff0500702000")+q.get(0x42fc60,5)+b"\xe9"+struct.pack("<i",0x42fc65-0x200510))
q.put(0x42fc60, b"\xe9"+struct.pack("<i",0x200500-0x42fc65))
q.put(0x448df0,bytes.fromhex("8b442404 c3"))
q.put(0x46acc0,bytes.fromhex("8b442404 a304702000 8b442408 a308702000 c3"))

level = q.level
def scen(c):
    return struct.unpack_from("<i", level, 8725 + 6 * c)[0]

def call(addr,*args):
    return "".join(f"pushl ${v}\n" for v in reversed(args))+f"movl ${addr},%eax\ncall *%eax\naddl ${len(args)*4},%esp\n"

def dump(addr,n=4):
    return f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(case):
    entity,full=case
    # "l86_*" cases: mode 0x86 (walking to a search line, 0x43034e) with the geometry of the named 0x0b case.
    mode=0x86 if full.startswith("l86_") else 11
    name=full[4:] if mode==0x86 else full
    r=BASE+640*entity
    x,y=struct.unpack("<hh",q.get(r+0x4e,4))
    owner=struct.unpack("<i",q.get(r+0x4a,4))[0]
    packed=x+(y<<16)
    f=2
    terrain={}
    for cy in range(max(0,y-17),min(128,y+18)):
        for cx in range(max(0,x-17),min(128,x+18)):
            if 0 <= scen(cx+128*cy) < 9: terrain[cx+128*cy]=0x172
    def put(cx,cy,v=4): terrain[cx+128*cy]=v
    side={"ahead":0,"left":-1,"right":1,"behind":4}
    if name in side: put(x+D[(f+side[name])&7][0], y+D[(f+side[name])&7][1])
    if name in ("spot_set","fast","owner0","full"): put(x+1,y)
    if name=="far3": put(x+1,y+4)
    if name=="far6": put(x+2,y+7)
    if name=="on_resource": put(x,y)
    fields=[(entity,8,3),(entity,12,0),(entity,0x56,2),(entity,0x13a,mode),(entity,0x14e,0x80),
            (entity,0x17e,0),(entity,0xb6,0),(entity,0xea,f),
            (entity,0xe2,packed+1),(entity,0xde,(x-5)+((y-5)<<16) if name=="spot_set" else 0x800080),
            (entity,0x178,0)]
    if name=="owner0": fields.append((entity,0x4a,0))
    slots=[CARGO,CARGO+1,CARGO+2,CARGO+3] if name=="full" else [CARGO] if name.startswith("depot") or name=="nodepot" else []
    for j in range(4): fields.append((entity,0xba+4*j,slots[j] if j<len(slots) else 0))
    for u in slots: fields.extend([(u,0,14),(u,4,7),(u,0x4e,0),(u,0x56,0x20),(u,0x62,5),(u,0x1ee,0)])
    player=[(owner,0x32e,0x40000000 if name=="fast" else 0),(owner,0x392,DEPOT if name.startswith("depot") else 0)]
    if name.startswith("depot"):
        # A 3x3 type-9 depot (descriptor +0x39 set) on one of eight sides; owner 0 keeps no list.
        side_d = int(name[5:])
        bx, by = x + 6 * D[side_d][0] - 1, y + 6 * D[side_d][1] - 1
        fields.extend([(DEPOT,0,9),(DEPOT,4,3),(DEPOT,0x4a,owner),(DEPOT,0x4e,(bx & 0xffff)+(by<<16)),(DEPOT,0xca,100),
                       (DEPOT,0x76,0),(DEPOT,0x56,0),(DEPOT,0x1ee,0)])
    body=call(0x465cb0)
    def write(addr,v):return f"movl ${v},{addr}\n"
    for u,off,v in fields: body+=write(BASE+640*u+off,v)
    for cell,word in terrain.items(): body+=f"movw ${word},{0x72b192+6*cell}\n"
    for o,off,v in player: body+=write(0x8ee0de+1762*o+off,v)
    body+=write(0x4c5e7c,0)+write(0x4d0f58,99)+write(0x5c44bc,1)+write(0x207000,0)
    body+=call(0x432a70,r,entity)
    observed=[(entity,o) for o in (8,12,0x4a,0x4e,0x56,0x5a,0xb6,0xba,0xbe,0xc2,0xc6,0xde,0xe2,0xea,0x13a,0x14e,0x178,0x17e)]
    body+="".join(dump(BASE+640*u+off) for u,off in observed)
    body+="".join(dump(0x8ee0de+1762*o+off) for o,off,_ in player)
    body+=dump(0x4c5e7c)+dump(0x4d0f58)+dump(0x207000,12)
    def dump_list(head, size):
        return (f"movl {head},%edx\n2: test %edx,%edx\njz 3f\nmov %edx,%esi\nmov ${size},%ecx\n"
                f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmov {size}(%edx),%edx\njmp 2b\n3:\n")
    # Status rows 1..count of 0x716080 (entity, timer, copy, kind).
    status=dump(0x4b7df0)+("movl $1,%ebx\n5: cmpl 0x4b7df0,%ebx\njg 6f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n"
            +"".join(f"movl {o}(%edx),%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n" for o in (0,8,0xc,0x10))
            +"incl %ebx\njmp 5b\n6:\n")
    body+=status+dump_list(0x562e64,28)+"movb $0xff,%al\n"+"outb %al,$0xe9\n"*4+dump_list(r+0xd6,4)
    data=q.run(body,timeout=120)
    n=len(observed)+len(player)
    vals=struct.unpack_from(f"<{n}i iIiii",data)
    dirty,seed,hits,msg,duration=vals[-5:]
    pos=4*n+20
    count=struct.unpack_from("<i",data,pos)[0]; pos+=4
    rows=[list(struct.unpack_from("<4i",data,pos+16*k)) for k in range(count)]; pos+=16*count
    queue=[]
    while struct.unpack_from("<i",data,pos)[0]!=-1:
        queue.append(list(struct.unpack_from("<7i",data,pos))); pos+=28
    pos+=4
    return dict(name=full,entity=entity,fields=fields,cells=[],terrain=list(terrain.items()),player=player,
                queue=queue,variant=0,initialPath=[],expected=[[u,o,v] for (u,o),v in zip(observed,vals)],
                expectedPlayer=[[u,o,v] for (u,o,_),v in zip(player,vals[len(observed):])],
                heads=[],path=list(struct.iter_unpack("<hh",data[pos:])),
                dirty=dirty,seed=seed,notice=[msg,duration],status=rows,arrivals=hits)

# Standing order 5 is dispatched by 0x4063d0 before any stepper (task 2.3), so the arrival's own +0x17e test
# is left to the idle fixture.
names=("ahead","left","right","behind","spot_set","fast","owner0","full","none_empty","far3","far6",
       "nodepot","on_resource")+tuple(f"depot{d}" for d in range(8))
cases=[(e,n) for e in (2,279) for n in names]+[(e,"l86_"+n) for e in (2,279) for n in ("ahead","left","none_empty","far3","far6","nodepot","depot2","on_resource")]
with ThreadPoolExecutor(max_workers=4) as pool:
    cases=list(pool.map(sample,cases))
out=Path(__file__).parent/"movement"/"original-gather-arrival.json"
out.write_text(json.dumps(cases,separators=(",",":"))+"\n")
for c in cases:
    print(c["entity"], c["name"], "arrivals", c["arrivals"], "mode", [v for u,o,v in c["expected"] if o==0x13a][0],
          "status", c["status"], "queue", len(c["queue"]), "path", c["path"][:3])
