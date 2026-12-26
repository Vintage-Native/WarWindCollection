"""Compare order 0x1e arrival, command delivery, and its next standing update on archive entry 30."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

# Observe the level and format pointer and take the diagnostic's Continue branch.
q.put(0x448680, bytes.fromhex("ff0500702000 8b442404 a304702000 8b442408 a308702000 c3"))
q.put(0x448910, b"\xc3")  # injected path nodes have no Windows heap allocation
offsets = [0,4,8,12,0x4e,0x56,0x5a,0x62,0xb6,0xea,0x13a,0x14e,0x17c,0x17e]
cases = []
for entity in (2,279):
    for name in ("arrive","existing","biased","forward","reached","hidden","queued","standing_move","standing_wait","deferred","wrap"):
        cases.append((entity,name,30))
    for arg in (30,32,33):
        for name in ("post","repeat","masked","dead"):
            cases.append((entity,name,arg))

def sample(case):
    entity,name,arg = case
    rec = 0x5c8d60 + 640*entity
    x,y = struct.unpack("<hh",q.get(rec+0x4e,4))
    fields = {8:3,12:0,0x56:0x84002,0x5a:0xc00,0x13a:30,0x14e:0x8000,0x17e:0}
    path = []
    actions = ["update"]
    initial_status = []
    deferred = name in ("deferred","wrap")
    tick = 0xffffffff if name=="wrap" else 65
    if name in ("forward","reached"): path = [[x+int(name=="forward"),y]]
    if name=="hidden": fields[0x56] |= 0x100000
    if name in ("standing_move","standing_wait"):
        fields[0x17e] = 19
        if name=="standing_move": path = [[x+1,y]]
        else: fields[0x5a] |= 4
    if name=="queued":
        fields[0x56],fields[0x14e],fields[0x17e] = 0,0x2000,19
    if name in ("arrive","existing","biased"): actions += ["update"]
    if name in ("post","repeat","masked","dead"):
        actions = ["post","post"]
        fields[0x17e] = 73
        fields[0x13a] = 6 if name=="dead" else 20
        if name=="masked": fields[0x14e] |= 0x40000
    if name in ("existing","biased","repeat"):
        initial_status = [[entity+(2048 if name=="biased" else 0),11 if arg==33 else 10,17,23]]
    if deferred: actions += ["disabled","early","due","update"]
    body = []
    def write(addr,v): body.append(f"movl ${v},{addr}\n")
    def call(addr,*args):
        body.extend(f"pushl ${v}\n" for v in reversed(args))
        body.append(f"movl ${addr},%eax\ncall *%eax\naddl ${len(args)*4},%esp\n")
    def dump(addr,n): body.append(f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n")
    call(0x465cb0)
    call(0x43aac0)
    write(0x4c2754,int(not deferred))
    write(0x8ea6e0,tick)
    body.append("movw $2,0x4db680\n")
    write(0x4d0f58,99)
    for off,v in fields.items(): write(rec+off,v)
    if path:
        write(0x207200,path[0][0]+(y<<16))
        write(rec+0xd6,0x207200)
        write(rec+0xda,0x207200)
    if initial_status:
        u,k,t,c = initial_status[0]
        call(0x40a590,u,t,k)
        write(0x716098+12,c)
    for a in actions:
        if a=="update": call(0x432a70,rec,entity)
        elif a=="post": call(0x43c030,1,entity,0x76,arg,entity+1)
        else:
            write(0x8ea6e0,(tick+(1 if a=="early" else 2)) & 0xffffffff)
            body.append(f"movb ${int(a!='disabled')},0x8d1dc0\n")
            call(0x43a760)
        for off in offsets: dump(rec+off,4)
        for addr in (rec+0xd6,0x4d0f58,0x4b7df0): dump(addr,4)
        dump(0x716098,24)
        dump(0x207000,12)
        dump(0x4d4048+4,2)
        dump(0x8ea6e4,13)
        dump(0x4d7078,12)
    data=q.run("".join(body),timeout=90)
    layout=struct.Struct("<"+"i"*len(offsets)+"iII6i3ihBI4HI4H")
    assert len(data)==len(actions)*layout.size,(case,len(data),layout.size)
    states=[]
    for r in layout.iter_unpack(data):
        f=r[:len(offsets)]
        pathptr,seed,count,u,_,t,c,k,_,reports,level,fmt,head,outcount,*records=r[len(offsets):]
        if reports: assert (level,fmt)==(1,0x4b7168)
        assert count in (0,1) and head in (-1,0)
        states.append(dict(fields=list(zip(offsets,f)),hasPath=bool(pathptr),seed=seed,
                           statuses=[[u,k,t,c]] if count else [], reports=reports,
                           pending=records[5:] if head==0 else [],outgoing=records[:5] if outcount else []))
    return dict(entity=entity,fields=list(fields.items()),path=path,statuses=initial_status,
                deferred=deferred,tick=tick,arg=arg,actions=actions,states=states)

with ThreadPoolExecutor(max_workers=4) as pool:
    rows=list(pool.map(sample,cases))
out=Path(__file__).parent/"movement"/"original-training-arrival.json"
out.write_text(json.dumps(rows,separators=(",",":"))+"\n")
print(f"Recorded {len(rows)} cases, {sum(len(r['states']) for r in rows)} original states")

# Exercise mixed sender lists, the final pool slot, and the outbound byte counter.
def queue_limits():
    asm = "movl $0x43aac0,%eax\ncall *%eax\nmovw $2,0x4db680\n"
    # The first slot-zero command is in the future. Slots zero and one have due commands.
    for slot,tick,u in [(1,4,2),(0,6,3),(0,4,4),(2,5,5)]:
        bp = 0x5c8d60+640*u
        asm += f"movl $1,{bp+4}\nmovl $0,{bp+0x14e}\nmovl $0,{bp+0x56}\nmovl $0,{bp+0x13a}\n"
        asm += (f"pushl $0\npushl $30\npushl $118\npushl ${u}\npushl ${tick}\npushl ${slot}\n"
                "movl $0x43a640,%eax\ncall *%eax\naddl $24,%esp\n")
    asm += "movl $5,0x8ea6e0\nmovb $1,0x8d1dc0\n"
    # Late delivery for an active peer also calls the Windows debug logger.
    for side in range(4): asm += f"movl $255,{0x8ea66a+14*side}\n"
    asm += "movl $0x43a760,%eax\ncall *%eax\n"
    def dump(addr,n):
        return f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    asm += dump(0x4b7df0,4)
    for i in range(3): asm += dump(0x716098+24*i,4)
    asm += dump(0x4d4048,8)
    asm += "movl $0x43aac0,%eax\ncall *%eax\nmovb $0,0x8ea6e4\nmovl $0,0x207000\nxorl %edi,%edi\n"
    asm += ("2: pushl %edi\npushl $30\npushl $118\npushl $2\npushl $17\npushl $2\n"
            "movl $0x43a640,%eax\ncall *%eax\naddl $24,%esp\nincl %edi\ncmpl $1281,%edi\njb 2b\n")
    asm += dump(0x207000,4)+dump(0x4d7074,2)+dump(0x4d4048+4,2)+dump(0x4d4020+4,2)
    asm += dump(0x8ea6e4,1)+dump(0x8ea6e5,12)+dump(0x8ea6e5+255*12,12)
    q.put(0x448df0,b"\x31\xc0\xc3")  # no Windows error-string resource for the full pool
    values=struct.unpack("<4i4hihhhBI4HI4H",q.run(asm,setup=False,timeout=30))
    count,*ids=values[:4]
    assert count==3 and values[4:8]==(1,-1,-1,-1)
    reports,free,first,last,byte_count=values[8:13]
    assert free==-1 and first==0
    return dict(delivered=ids,remaining=[3],capacity=last+1,reports=reports,outgoingCount=byte_count,
                firstOutgoing=values[13:18],lastOutgoing=values[18:23])

limits=queue_limits()
out.with_name("original-training-queue.json").write_text(json.dumps(limits)+"\n")
