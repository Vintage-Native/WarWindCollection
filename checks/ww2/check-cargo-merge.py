"""Run original mode-0x81 merges, including the original removal and status routines."""
import argparse
import json
import os
import struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE = 0x5c8d60
PILE = 281
BITMAPS = (0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520)
references = Path(__file__).resolve().parent / "movement"
initial_bitmaps = (references / "original-bitmaps-30.bin").read_bytes()

# A seeded path node is held in guest scratch memory, outside the Windows heap.
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                               "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9" + struct.pack("<i", 0x200400 - 0x4488d5))
q.put(0x448910, b"\xc3")

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def run_case(args):
    unit, cargo, amount, carried, mode, hidden, hp = args
    x, y = struct.unpack("<hh", q.get(BASE+640*unit+0x4e, 4))
    cur = x+128*y
    old = cur+3
    fields = [(unit, 8, 3), (unit, 12, 0), (unit, 0x56, 3), (unit, 0xba, cargo),
              (unit, 0x13a, 0x81), (unit, 0x14e, 0x80), (unit, 0x17e, 3),
              (unit, 0xe2, 0xff00ff), (unit, 0xb6, 77), (unit, 0x1ee, 0),
              (PILE, 0, 3), (PILE, 4, 6), (PILE, 0x4e, x+(y<<16)), (PILE, 0x56, 0),
              (PILE, 0x62, amount), (PILE, 0x1ee, unit),
              (cargo, 0, 3), (cargo, 4, 6), (cargo, 0x4e, x+3+(y<<16)), (cargo, 0x56, 0x20),
              (cargo, 0x62, carried), (cargo, 0x1ee, 0), (cargo, 0x1fa, 12345),
              (3, 0x13a, mode), (3, 0xb6, cargo), (3, 0x56, 0x10052 | (32 if hidden else 0)),
              (3, 0x14e, -2147483648), (3, 0x5a, 5), (3, 8, 3),
              (280, 0xb6, cargo), (280, 0xca, hp), (280, 0x56, 0x40d2), (280, 0x5a, 5),
              (280, 0x13a, mode), (280, 0x14e, -2147483520), (280, 0x17e, 3),
              (280, 0x186, 5), (280, 0x18a, 71)]
    cells = [[cur, PILE], [old, cargo]]
    statuses = [[cargo, 0], [3, 2], [280, 2], [cargo+2048, 9], [4, 0]]
    seed = 123
    if scripted:
        owner = 2 if hp else 0
        fields.extend([(3, 0, 0x53), (3, 0x4a, owner), (3, 0x18, 8), (3, 0x3c, 255),
                       (3, 0x56, 0xb0052 | (32 if hidden else 0)),
                       (280, 0, 0x53), (280, 0x4a, owner)])
    if options.script_move:
        fields.extend([(3,0x56,0x30052), (3,0x18,4), (3,0x2c,254), (3,0x1c,20),
                       (3,0x20,21), (3,0x24,255), (3,0x4a,1), (3,0x86,9)])
    if reactions:
        seed = mode % 2
        # Entry 30 has blocked ground at (52,0) and water at (54,5).
        if mode in (0x21, 0x22):
            fields.append((3, 0x4e, 52 if mode == 0x21 else 54 + (5 << 16)))
        fields.extend([(3, 0xea, mode % 8), (3, 0x56, 0x50052 | (32 if hidden else 0)),
                       (3, 0x14e, -2147475328), (3, 0x17e, 43), (3, 0x182, 29),
                       (3, 0x62, 77), (3, 0x1e4, 101), (3, 0x5a, 0xffff)])
        statuses.extend([3, kind] for kind in (3, 9, 10, 11, 12, 13, 14))
    b = "movl $0x465cb0,%eax\ncall *%eax\n"
    if scripted:
        # Both reacting units share this counter. Subtraction crosses INT32_MIN.
        b += f"movl $0x80000002,{0x8ee3f4+2*1762}\n"
    if options.script_move:
        b += (f"movl $370,{0x72b192+6*(20+128*21)}\nmovl $0,0x4b3038\nmovl $0,0x4c6190\n"
              "movl $127,0x743314\nmovl $127,0x743318\nmovl $9,0x4c5e58\n")
    for e, off, val in fields:
        b += f"movl ${val},{BASE+640*e+off}\n"
    for index, head in cells:
        b += f"movw ${head},{0x72b190+6*index}\n"
    for e, k in statuses:
        b += f"pushl ${k}\npushl $17\npushl ${e}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
    # A single waypoint lets us distinguish clearing a live path from leaving it alone.
    for offset in (0xd6, 0xda):
        b += f"movl $0x207200,{BASE+640*3+offset}\n"
    b += "movl $0x00080009,0x207200\nmovl $0,0x207204\n"
    b += f"movl $32,0x4c5e7c\nmovl ${seed},0x4d0f58\npushl ${unit}\npushl ${BASE+640*unit}\n"
    b += f"movl ${0x4319d0 if unit==2 else 0x49ca40},%eax\ncall *%eax\naddl $8,%esp\n"
    outputs = [(unit, off) for off in (8,12,0xba,0xb6,0x56,0x13a,0x14e,0x17e)]
    outputs += [(PILE,0x62)] + [(e,off) for e in (3,280) for off in (8,0x56,0x5a,0xb6,0xe2,0x13a,0x14e)]
    if scripted or options.script_move:
        outputs += [(3, off) for off in (0x18, 0x3c, 0x86, 0x8a, 0x8e)]
    if reactions:
        outputs += [(3, off) for off in (0x62, 0x17e, 0x182, 0x186, 0x18a, 0x1e4)]
    outputs += [(280,off) for off in (0x17e,0x182,0x186,0x18a)]
    outputs += [(e,off) for e in (cargo-1,cargo+1) if 0 < e <= 397 for off in (0x92,0x96)]
    b += ''.join(dump(BASE+640*e+off,4) for e,off in outputs)
    b += dump(BASE+640*3+0xd6,4) + dump(BASE+640*3+0xda,4)
    if options.script_move:
        b += (f"movl {BASE+640*3+0xd6},%edx\n2: testl %edx,%edx\njz 3f\n"
              "movl %edx,%esi\nmovl $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
              "movl 4(%edx),%edx\njmp 2b\n3: movl $-1,%eax\n" + "outb %al,$0xe9\n"*4)
    b += dump(BASE+640*cargo,640)
    for index, _ in cells:
        b += dump(0x72b190+6*index,2)
    for address in [0x4c60fc,0x4c5e7c,0x4d0f58,0x4b7df0]:
        b += dump(address,4)
    for i in range(len(statuses)):
        b += dump(0x716098+24*i,4) + dump(0x716098+24*i+16,4)
    if scripted:
        b += dump(0x8ee3f4+2*1762, 4)
    b += ''.join(dump(address,0x800) for address in BITMAPS)
    data = q.run(b,timeout=90)
    pos = 4*len(outputs)
    values = struct.unpack_from(f"<{len(outputs)}i",data)
    path = list(struct.unpack_from("<II",data,pos))
    pos += 8
    counters = {}
    if options.script_move:
        nodes = []
        while struct.unpack_from("<i", data, pos)[0] != -1:
            nodes.append(struct.unpack_from("<hh", data, pos))
            pos += 4
        counters["scriptPath"] = nodes
        pos += 4
    else:
        assert path in ([0,0],[0x207200,0x207200])
    assert data[pos:pos+640] == bytes(640)
    cell1,cell2,head,dirty,final_seed,count = struct.unpack_from("<HHIIII",data,pos+640)
    pos += 660
    remaining = list(struct.iter_unpack("<ii",data[pos:pos+8*count]))
    pos += 8*len(statuses)
    if scripted:
        counters["orderCounter"] = struct.unpack_from("<i", data, pos)[0]
        pos += 4
    assert len(data)-pos == len(initial_bitmaps)
    return dict(**counters,unit=unit,cargo=cargo,fields=fields,cells=cells,statuses=statuses,head=head,dirty=dirty,seed=final_seed,initialSeed=seed,
                remaining=remaining,keptPath=bool(path[0]),cellHeads=[cell1,cell2],
                expected=[[e,off,v] for (e,off),v in zip(outputs,values)],
                bitmapChanges=[[i,b] for i,b in enumerate(data[pos:]) if b!=initial_bitmaps[i]])

cases = [(2,285,100,7,0,False,0),(279,1,65534,1,6,False,0),(2,397,-1,1,7,False,0),
         (279,285,0,0,0,True,0),(2,285,65000,535,0,False,0)]
cases += [(2,285,300,9,m,False,1) for m in (0,6,7,0x81)]
parser = argparse.ArgumentParser(description=__doc__)
variants = parser.add_mutually_exclusive_group()
variants.add_argument("--reactions", action="store_true")
variants.add_argument("--script-end", action="store_true")
variants.add_argument("--script-move", action="store_true")
options = parser.parse_args()
reactions, scripted = options.reactions, options.script_end
name = "original-cargo-merge.json"
if reactions:
    name = "original-target-loss.json"
    cases = [(2,285,300,9,mode,hidden,1)
             for mode in (0,6,7,0xb,0x11,0x12,0x14,0x1e,0x21,0x22,0x4d,0x4f,0x50,
                          0x60,0x62,0x73,0x81,0xb0,0xd7,0xf0,0xf1)
             for hidden in (False, True)]
if scripted:
    name = "original-script-merge.json"
    cases = [(unit,285,300,9,mode,hidden,hp) for unit in (2,279)
             for mode,hidden,hp in ((0,False,1),(0xf1,False,1),(0xf1,True,1),(0xf1,False,0))]
if options.script_move:
    name = "original-script-move-merge.json"
    cases = [(unit,285,300,9,0,False,1) for unit in (2,279)]
with ThreadPoolExecutor(max_workers=4) as pool:
    results = list(pool.map(run_case,cases))
(references/name).write_text(json.dumps(results,separators=(",",":"))+"\n")
print(f"Recorded {len(results)} original cargo merges")
