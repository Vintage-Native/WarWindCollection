"""Record mode-12 arrival and blocked steps from WARWIND2.EXE, archive entry 30."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE, TARGET, FIRST = 0x5c8d60, 180, 285
# Guest heap for real path work. The seeded waypoint lives outside that heap.
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                             "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9"+struct.pack("<i", 0x200400-0x4488d5))
q.put(0x448910, b"\xc3")
# Count original deposit entries and retain the local HUD message ID and duration.
q.put(0x200500, bytes.fromhex("ff0500702000")+q.get(0x42eb90,7)+b"\xe9"+struct.pack("<i",0x42eb97-0x200512))
q.put(0x42eb90, b"\xe9"+struct.pack("<i",0x200500-0x42eb95))
q.put(0x448df0,bytes.fromhex("8b442404 c3"))
q.put(0x46acc0,bytes.fromhex("8b442404 a304702000 8b442408 a308702000 c3"))

def call(addr,*args):
    return "".join(f"pushl ${v}\n" for v in reversed(args))+f"movl ${addr},%eax\ncall *%eax\naddl ${len(args)*4},%esp\n"

def dump(addr,n=4):
    return f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(case):
    entity,name=case
    r=BASE+640*entity
    x,y=struct.unpack("<hh",q.get(r+0x4e,4))
    index=x+128*y
    packed=x+(y<<16)
    side=2 if name=="foreign" else 0 if name=="neutral" or (entity==279 and name=="empty") else 1
    blocked=name.startswith("blocked")
    miss=name.startswith("miss") or name=="blocked_miss"
    selected=name in ("selected","foreign","return","capacity")
    flags=2+int(selected)
    resource={"gold":14,"gold7":14,"moneyzero":14,"retained":8,"alternate":9,"disabled":9,"fifteen":15}.get(name,0)
    variant=int(name in ("alternate","capacity"))
    cargo=[(FIRST,resource,0 if name in ("moneyzero","fifteen") else 9)]
    if name=="negative": cargo=[(FIRST,0,-7)]
    if name=="capacity_two": cargo=[(FIRST,0,9),(FIRST+1,14,5)]
    if name=="mixed": cargo=[(FIRST,0,1),(FIRST+1,14,5),(FIRST+2,8,3)]
    if name in ("empty","empty_owned"): cargo=[]
    fields=[(entity,8,3),(entity,12,0),(entity,0x4a,side),(entity,0x56,flags),(entity,0x13a,12),
            (entity,0x14e,0x80),(entity,0x17e,17 if name in ("standing","standing_flag") else 0),(entity,0xb6,TARGET),(entity,0xea,2),
            (entity,0xe2,packed+4 if name=="miss_path" else 0xff00ff),
            (entity,0xde,packed+3 if name in ("return","worker","standing","standing_flag") else 0xff00ff),
            (TARGET,4,3),(TARGET,0x4e,packed+1),(TARGET,0x56,0),(TARGET,0x1ee,0)]
    if name in ("worker","standing","standing_flag"): fields.append((entity,0,83))
    if name=="standing_flag": fields.append((entity,0x5a,4))
    if name=="dead": fields.append((entity,0xca,0))
    cells={index+1:0 if miss else TARGET}
    for j in range(4):
        fields.append((entity,0xba+4*j,cargo[j][0] if j<len(cargo) else 0))
    for j,(u,t,v) in enumerate(cargo):
        old=index+5+j
        fields.extend([(u,0,t),(u,4,7 if name=="gold7" else 6),(u,0x4e,packed+5+j),(u,0x56,32),(u,0x62,v),(u,0x1ee,0)])
        cells[old]=u
    if name in ("capacity","capacity_two"):
        # Force a free neighboring tile for 0x4293a0. The carried entity survives on the map.
        for dy in range(-1,2):
            for dx in range(-1,2):
                if dx or dy: cells.setdefault(index+dx+128*dy,0)
    initial_path=[[x+3,y]] if blocked else []
    if blocked: cells[index+3]=0
    terrain=[[index+1,36]] if blocked else []
    player=[(side,off,v) for off,v in ((0x2f2,11),(0x2fa,2000),(0x306,30),(0x30a,3),
            (0x31a,6 if name in ("capacity","capacity_two","flex") else 40),(0x31e,5),(0x32e,2 if name=="flex" else 0),(0x2fe,17))]
    body=call(0x465cb0)
    def write(addr,v):return f"movl ${v},{addr}\n"
    for u,off,v in fields: body+=write(BASE+640*u+off,v)
    for cell,head in cells.items(): body+=f"movw ${head},{0x72b190+6*cell}\n"
    for cell,word in terrain: body+=f"movw ${word},{0x72b192+6*cell}\n"
    for owner,off,v in player: body+=write(0x8ee0de+1762*owner+off,v)
    if initial_path:
        body+=write(0x207200,packed+3)+write(r+0xd6,0x207200)+write(r+0xda,0x207200)
    body+=write(0x4bbd7c,variant)+write(0x4c5e7c,0)+write(0x4d0f58,99)+write(0x5c44bc,1)
    body+=call(0x432a70,r,entity)
    observed=[(entity,o) for o in (8,12,0x4a,0x4e,0x56,0x5a,0xb6,0xba,0xbe,0xc2,0xc6,0xde,0xe2,0xea,0xf2,0xf6,0xfa,0xfe,0x13a,0x14e,0x17e)]
    observed.extend((u,o) for u,_,_ in cargo for o in (0,4,0x4e,0x56,0x62,0x92,0x96,0x1ee))
    body+="".join(dump(BASE+640*u+off) for u,off in observed)
    body+="".join(dump(0x8ee0de+1762*owner+off) for owner,off,_ in player)
    body+="".join(dump(0x72b190+6*c,2) for c in cells)
    body+=dump(0x4c5e7c)+dump(0x4d0f58)+dump(0x207000,12)
    def dump_list(head, size):
        return (f"movl {head},%edx\n2: test %edx,%edx\njz 3f\nmov %edx,%esi\nmov ${size},%ecx\n"
                f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmov {size}(%edx),%edx\njmp 2b\n3:\n")

    body+=dump_list(0x562e64,28)+"movb $0xff,%al\n"+"outb %al,$0xe9\n"*4+dump_list(r+0xd6,4)
    data=q.run(body,timeout=90)
    n=len(observed)+len(player)
    vals=struct.unpack_from(f"<{n}i{len(cells)}H iIiii",data)
    dirty,seed,hits,msg,duration=vals[-5:]
    # 0x432a70 calls the stepper only while +0x5a bit 4 is clear (0x433d3f), so "standing_flag" never reaches
    # 0x42eb90 either.
    assert hits==int(not miss and name not in ("empty_owned","dead","standing_flag")),(entity,name,hits)
    pos=4*n+2*len(cells)+20
    queue=[]
    while struct.unpack_from("<i",data,pos)[0]!=-1:
        queue.append(struct.unpack_from("<7i",data,pos))
        pos+=28
    pos+=4
    return dict(name=name,entity=entity,fields=fields,cells=list(cells.items()),terrain=terrain,player=player,
                queue=queue,variant=variant,initialPath=initial_path,expected=[[u,o,v] for (u,o),v in zip(observed,vals)],
                expectedPlayer=[[u,o,v] for (u,o,_),v in zip(player,vals[len(observed):])],
                heads=list(zip(cells,vals[n:])),path=list(struct.iter_unpack("<hh",data[pos:])),
                dirty=dirty,seed=seed,notice=[msg,duration])

names=("selected","foreign","neutral","gold","moneyzero","alternate","disabled","fifteen","retained","empty",
       "negative","gold7","worker","standing","miss","miss_path","return","blocked","blocked_miss","capacity","flex")
cases=[(e,n) for e in (2,279) for n in names]+[(279,"mixed"),(279,"capacity_two"),(279,"empty_owned"),(279,"dead"),(2,"standing_flag")]
with ThreadPoolExecutor(max_workers=4) as pool:
    cases=list(pool.map(sample,cases))
out=Path(__file__).parent/"movement"/"original-deposit-order.json"
out.write_text(json.dumps(cases,separators=(",",":"))+"\n")
print(f"Recorded {len(cases)} original mode-12 updates")
