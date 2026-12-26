"""Record mode-0x81 stack overflow using the original steppers, unload, stats and route."""
import json
import os
import struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE = 0x5c8d60
PILE, FIRST, SECOND = 281, 285, 286
out = Path(__file__).resolve().parent / "movement"
initial_maps = (out / "original-bitmaps-30.bin").read_bytes()
bitmap_addresses = (0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520)
# The same guest heap as the existing movement probes.
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                              "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9" + struct.pack("<i", 0x200400-0x4488d5))
q.put(0x448910, b"\xc3")

# Capture the four arguments and continue through the original sound-disabled path.
hook = 0x200500
code = bytes.fromhex("a1 00702000 c1e004 ff05 00702000")
for i in range(4):
    code += bytes([0x8b,0x54,0x24,4+4*i,0x89,0x90]) + struct.pack("<I",0x207010+4*i)
code += q.get(0x4497e0,5)
q.put(hook,code+b"\xe9"+struct.pack("<i",0x4497e5-(hook+len(code)+5)))
q.put(0x4497e0,b"\xe9"+struct.pack("<i",hook-0x4497e5))

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def dump_list(head, size):
    return (f"movl {head},%edx\n2: testl %edx,%edx\njz 3f\nmovl %edx,%esi\nmovl ${size},%ecx\n"
            f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmovl {size}(%edx),%edx\njmp 2b\n3:\n")

def sample(args):
    unit, mask, second, flags, equip, tech, variant, location, options = args
    x, y = location
    cell = x+128*y
    record = BASE + 640*unit
    unit_type = struct.unpack("<i",q.get(record,4))[0]
    unit_type = options.get("carrierType", unit_type)
    full = options.get("full", False)
    fields = [[unit,0,unit_type], [unit,0x4e,x+(y<<16)], [unit,8,2], [unit,12,0], [unit,0x56,0x200003 if unit_type == 28 else 3], [unit,0x13a,0x81],
              [unit,0xba,FIRST], [unit,0xbe,SECOND if second else 0], [unit,0xc2,0], [unit,0xc6,0],
              [unit,0xb6,77], [unit,0xe2,0xff00ff], [unit,0x14e,flags|0x80], [unit,0x17e,0 if full else 3],
              [unit,0xea,2], [unit,0x1ee,0], [unit,0x4a,1], [unit_type,0x4a,2],
              [PILE,0,3], [PILE,4,6], [PILE,0x4e,x+(y<<16)], [PILE,0x56,0], [PILE,0x1ee,unit],
              [PILE,0x62,65535 if variant else 65530],
              [FIRST,0,options.get("cargoType", 10 if variant else 3)], [FIRST,4,6], [FIRST,0x56,0x20], [FIRST,0x62,1 if variant else 15],
              [FIRST,0x1ee,0], [SECOND,0,8], [SECOND,4,6], [SECOND,0x56,0x02000020],
              [SECOND,0xf6,31], [SECOND,0x1ee,0]]
    if "building" in options:
        building_type, hp = options["building"]
        fields += [[unit,0x1ee,287], [287,4,3], [287,0,building_type], [287,0x4e,x+(y<<16)],
                   [287,0x56,0], [287,0xca,hp], [287,0x1ee,0]]
    cells = [[cell,PILE]]
    for i in range(8):
        dx,dy = struct.unpack("<hh",q.get(0x4b7d70+4*i,4))
        if not (0 <= x+dx < 128 and 0 <= y+dy < 128):
            continue
        cells.append([cell+dx+128*dy, 0 if mask & (1<<i) else PILE])
    # Write the equipment word separately: the neighboring dword is the player ID.
    b = "movl $0x4a9530,%eax\ncall *%eax\nmovl $0x465cb0,%eax\ncall *%eax\n"
    for e,off,v in fields:
        b += f"movl ${v},{BASE+640*e+off}\n"
    for c,h in cells:
        b += f"movw ${h},{0x72b190+6*c}\n"
    b += f"movw ${equip},{record+0x48}\nmovl ${tech},{0x8ee40c+2*1762}\n"
    b += f"movl $17,{0x8ee3dc+1762}\nmovl ${variant},0x4bbd7c\nmovl $32,0x4c5e7c\nmovl $123,0x4d0f58\n"
    b += f"pushl ${unit}\npushl ${record}\nmovl ${0x432a70 if full else (0x4319d0 if unit==2 else 0x49ca40)},%eax\ncall *%eax\naddl $8,%esp\n"
    outputs = [(unit,off) for off in (8,12,0x56,0x13a,0xb6,0xba,0xbe,0xc2,0xc6,0xe2,0xea,
                                      0x14e,0x17e,0x136,0xf2,0xf6,0xfa,0xfe)]
    outputs += [(PILE,0x62)] + [(e,off) for e in (FIRST,SECOND) for off in (0x4e,0x56,0x62,0x1ee)]
    b += ''.join(dump(BASE+640*e+off,4) for e,off in outputs)
    b += ''.join(dump(0x72b190+6*c,2) for c,_ in cells)
    b += dump(0x207000,4) + dump(0x207010,64)
    b += dump(0x4c5e7c,4)+dump(0x4d0f58,4)+dump(0x8ee3dc+1762,4)
    b += ''.join(dump(a,0x800) for a in bitmap_addresses)
    b += dump_list(0x562e64,28)+"movb $0xff,%al\n"+"outb %al,$0xe9\n"*4+dump_list(record+0xd6,4)
    data = q.run(b,timeout=90)
    values = struct.unpack_from(f"<{len(outputs)}i",data)
    pos = 4*len(outputs)
    heads = struct.unpack_from(f"<{len(cells)}H",data,pos)
    pos += 2*len(cells)
    n, = struct.unpack_from("<I",data,pos)
    assert n <= 4
    sounds = list(struct.iter_unpack("<Iiii",data[pos+4:pos+4+16*n]))
    assert all(s[1] == s[3] == 0 for s in sounds)
    pos += 68
    dirty,seed,counter = struct.unpack_from("<III",data,pos)
    pos += 12
    changes = [[i,b] for i,b in enumerate(data[pos:pos+len(initial_maps)]) if b!=initial_maps[i]]
    pos += len(initial_maps)
    queue = []
    while struct.unpack_from("<i",data,pos)[0] != -1:
        queue.append(struct.unpack_from("<7i",data,pos))
        pos += 28
    return dict(unit=unit,full=full,fields=fields,cells=cells,equip=equip,tech=tech,variant=variant,heads=heads,
                sounds=[[s[0],s[2]] for s in sounds],dirty=dirty,seed=seed,counter=counter,bitmapChanges=changes,queue=queue,
                path=list(struct.iter_unpack("<hh",data[pos+4:])),
                expected=[[e,off,v] for (e,off),v in zip(outputs,values)])

cases = [(u,m,True,4,0,0,0) for u in (2,279) for m in (255,4,0)]
cases += [(u,255,False,f,g,t,v) for u in (2,279) for f,g,t,v in
          [(0,0,0,0),(2|0x08000000,0xc08,0x30000000,1),(1|0x04000000,0x80,0,0),
           (0x10000000,8,0,1),(0x00200000,0x800,0x10000000,0)]]
cases = [(*c,(9,8)) for c in cases]
cases += [(279,255,True,4,0,0,0,(110,40)), (2,255,True,4,0,0,0,(0,0))]
cases = [(*c,{}) for c in cases]
for options, variant in [({"carrierType":28},0), ({"carrierType":24,"cargoType":10},0),
                         ({"carrierType":24,"cargoType":10},1), ({"building":(35,0)},0),
                         ({"building":(35,1)},0), ({"building":(4,0)},0), ({"full":True},0)]:
    cases.append((2,255,False,0,0,0,variant,(9,8),options))
with ThreadPoolExecutor(max_workers=4) as pool:
    results=list(pool.map(sample,cases))
(out/"original-cargo-overflow.json").write_text(json.dumps(results,separators=(",",":"))+"\n")
print(f"Recorded {len(results)} original overflow steps")
