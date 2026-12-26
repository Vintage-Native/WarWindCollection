"""Run full order-0x22 unit updates on both movement classes in archive entry 30."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE, TARGET = 0x5c8d60, 180
q.put(0x448910, b"\xc3")  # injected path nodes do not belong to the Windows heap
# Count calls to the contact helper while executing all displaced instructions.
q.put(0x200500,bytes.fromhex("ff0500702000")+q.get(0x431800,5)+b"\xe9"+struct.pack("<i",0x431805-0x200510))
q.put(0x431800,b"\xe9"+struct.pack("<i",0x200500-0x431805))
# Record completion sound / resource notice without entering Windows.
q.put(0x448df0,bytes.fromhex("8b442404 c3"))  # retain the resource ID in place of a string pointer
q.put(0x46acc0,bytes.fromhex("8b442404 a30c702000 8b442408 a310702000 c3"))
q.put(0x4497e0,bytes.fromhex("8b442404 a314702000 8b44240c a318702000 c3"))
cases = [(e,c) for e in (2,279) for c in ("building","vehicle","other","miss","biased","fast","corner","reached","wait")]
cases += [(2,"blocked"),(2,"blocked_biased")]
cases += [(e,c) for e in (2,279) for c in ("work","done","cycle","denied","short2","short4","flex","lost","new_vehicle","vehicle_done","upgrade","ineligible","free")]
cases += [(2,"revive"+str(t)) for t in (0,1,9,19,40)]
def sample(case):
    e,name=case
    rec=BASE+640*e
    x,y=struct.unpack("<hh",q.get(rec+0x4e,4))
    category=2 if name=="vehicle" else 1 if name=="other" else 3
    typ={1:57,2:78,3:40}[category]
    revival=name.startswith("revive")
    working=revival or name in ("work","done","cycle","denied","short2","short4","flex","lost","new_vehicle","vehicle_done","upgrade","ineligible","free")
    if working:
        if name in ("new_vehicle","vehicle_done","upgrade","ineligible"):
            category,typ=2,0 if name=="ineligible" else 26
        else:
            category,typ=3,int(name[6:]) if revival else 6
    if name=="building": typ=6
    speed=0 if name=="building" else 3
    dx,dy=(-1,1) if name=="corner" else (1,0)
    cx,cy=x+dx,y+dy
    fields=[(e,8,3),(e,12,0),(e,0x56,2),(e,0x5a,0x4020),(e,0x13a,34),
            (e,0x14e,0x80),(e,0x17e,0),(e,0xb6,TARGET),(e,0xea,6),
            (TARGET,0,typ),(TARGET,4,category),(TARGET,0xca,12),(TARGET,0x4e,cx+(cy<<16)),
            (TARGET,0x56,0),(TARGET,0x14e,0),(TARGET,0x4a,1)]
    cells=[(cx+128*cy,0 if name=="miss" else TARGET)]
    path=[]
    blocked=name.startswith("blocked")
    if blocked: path=[[x+2,y]]
    if name=="reached": path=[[x,y]]
    if path: cells.append((path[0][0]+128*path[0][1],e if name=="reached" else 0))
    status=[(e+2048 if name in ("biased","blocked_biased") else e,14,81,79),(3,2,22,21)]
    actions=["update","idle"] if name=="wait" else ["update"]
    hpmax=int.from_bytes(q.get(0x4ca5cc+110*typ if category==3 else 0x4bc4d4+184*typ,4),"little")
    side=0 if name=="free" else 1
    old=2 if revival and typ!=40 else 1
    fields.extend([(e,0x4a,side),(TARGET,0x4a,old),(TARGET,0x72,3),(TARGET,0x76,4),
                   (3,0x76,TARGET),(4,0x72,TARGET),(TARGET,0x5a,0x100)])
    if working:
        fields.extend([(TARGET,0xca,0 if revival or name=="new_vehicle" else hpmax-1 if name in ("done","vehicle_done","upgrade") else 10),
                       (TARGET,0x14e,int(name=="upgrade"))])
        # Expire the real timer after arrival. Move the target after expiry in the loss case.
        actions=["update","expire","lost" if name=="lost" else "idle"]
        if name=="revive40": actions=["update"]+["expire"]*6+["idle"]
        if name=="cycle": actions+=["expire","idle"]
        if revival: status.append((TARGET,8,90,90))
    costs={0x2f2:2 if name=="denied" else 20,0x31e:-2 if name in ("short4","flex") else 8,
           0x326:-3 if name in ("short2","flex") else 5}
    sideflags=2 if name=="flex" else 0
    player=[(1,off,v) for off,v in costs.items()]
    player += [(1,off,2) for off in (0x302,0x306,0x2fa,0x31a,0x316,0x372,0x376,0x36+typ*4)]
    player += [(1,0x392,5),(1,0x396,5),(2,0x392,3),(2,0x396,4)]
    fields.append((5,0x76,0))
    observe=[(TARGET,off) for off in (8,0x4a,0x52,0x56,0x5a,0x72,0x76,0xca)]+[(3,0x76),(4,0x72),(5,0x76)]
    asm=[]
    def write(a,v): asm.append(f"movl ${v},{a}\n")
    def call(a,*args):
        asm.extend(f"pushl ${v}\n" for v in reversed(args))
        asm.append(f"movl ${a},%eax\ncall *%eax\naddl ${4*len(args)},%esp\n")
    def dump(a,n): asm.append(f"movl ${a},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n")
    call(0x465cb0)
    call(0x465530,speed+1)
    write(0x4c5e7c,0)
    write(0x4b3038,0)
    write(0x4b7a78,0)
    write(0x8ee7c0+0x32e,sideflags)
    for owner,off,v in player: write(0x8ee0de+1762*owner+off,v)
    for u,off,v in fields: write(BASE+640*u+off,v)
    for idx,u in cells: asm.append(f"movw ${u},{0x72b190+6*idx}\n")
    if blocked: asm.append(f"movw $36,{0x72b192+6*(cx+128*cy)}\n")
    if path:
        write(0x207200,path[0][0]+(path[0][1]<<16))
        write(rec+0xd6,0x207200);write(rec+0xda,0x207200)
    asm.append(f"movb ${int(name=='fast')},0x4c5fa8\n")
    write(0x4d0f58,99)
    for i,(u,k,t,c) in enumerate(status):
        call(0x40a590,u,t,k);write(0x716098+i*24+12,c)
    offsets=(8,12,0x4e,0x56,0x5a,0xb6,0xca,0xea,0x13a,0x14e,0x17c,0x17e)
    expected=[]
    for a in actions:
        if a=="expire":
            # Advance the original status service by one tick.
            call(0x40d6b0)
        else:
            if a=="lost": asm.append(f"movw $0,{0x72b190+6*cells[0][0]}\n")
            write(0x5c44bc,e if a in ("idle","lost") else 1)
            call(0x432a70,rec,e)
        for off in offsets: dump(rec+off,4)
        for addr in (0x200000+0x7000,0x4d0f58,rec+0xd6,0x8ee2fc,0x4b7df0): dump(addr,4)
        dump(0x716098,96)
        for u,off in observe: dump(BASE+640*u+off,4)
        for owner,off,_ in player: dump(0x8ee0de+1762*owner+off,4)
        dump(0x4c5e7c,4)
        dump(0x20700c,16)
    data=q.run("".join(asm),timeout=90)
    layout=struct.Struct("<"+"i"*(len(offsets)+5+24+len(observe)+len(player)+5))
    assert len(data)==layout.size*len(actions),(name,len(data))
    for row in layout.iter_unpack(data):
        calls,seed,ptr,animated,n,*entries=row[len(offsets):]
        assert 0<=n<=4
        if name!="reached": assert calls==1,(name,calls)
        rest=entries[24:]
        extra=[[u,off,v] for (u,off),v in zip(observe,rest)]
        ps=[[side,off,v] for (side,off,_),v in zip(player,rest[len(observe):])]
        expected.append(dict(other=extra,player=ps,feedback=rest[-5:],fields=list(zip(offsets,row)),seed=seed,hasPath=bool(ptr),animated=bool(animated),
                         statuses=[[entries[6*j+i] for i in (0,4,2,3)] for j in range(n)]))
    return dict(entity=e,fields=fields,cells=cells,path=path,statuses=status,blocked=blocked,fast=name=="fast",
                actions=actions,states=expected,player=player,sideflags=sideflags,speed=speed)
with ThreadPoolExecutor(max_workers=4) as pool:
    rows=list(pool.map(sample,cases))
out=Path(__file__).parent/"movement"/"original-repair-order.json"
out.write_text(json.dumps(rows,separators=(",",":"))+"\n")
print(f"Recorded {len(rows)} original repair orders")
