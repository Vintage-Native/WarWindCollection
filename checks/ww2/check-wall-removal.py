"""Record 0x40a1a0 wall removal through a real order-0x81 stack merge."""
import base64
import json
import os
import struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE = 0x5c8d60
WALL = (0x8c5440, 0x8bd440)  # indexed by type minus 0x1d
MAPS = (0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520)
refs = Path(__file__).resolve().parent / "movement"
passability = (refs / "original-bitmaps-30.bin").read_bytes()
p = q.pos + 9
for i in range(582):
    size, count = struct.unpack_from("<II", q.level, p)
    p += 8
    if i in (580, 581):
        assert (size, count) == (1, 16384)
        q.put(WALL[581-i], q.level[p:p+count])
    p += size*count

# Observe the localized allocation-failure notification without requiring UI resources.
# 0x448df0 returns its resource ID as a token; 0x46acc0 records count, token and argument.
q.put(0x448df0, bytes.fromhex("8b442404 c3"))
q.put(0x46acc0, bytes.fromhex("ff0500702000 8b442404 a304702000 8b442408 a308702000 c3"))

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(args):
    kind, x, y, pattern, seed, unit, cargo, filled = args
    pos = lambda x, y: x + (y << 16)
    ux, uy = struct.unpack("<hh", q.get(BASE+640*unit+0x4e,4))
    fields = [(unit,8,2),(unit,12,0),(unit,0x56,3),(unit,0x13a,129),(unit,0x14e,128),
              (unit,0xba,cargo),(unit,0xe2,0xff00ff),(unit,0xb6,77),(unit,0x17e,3),(unit,0x1ee,0),
              (281,0,3),(281,4,6),(281,0x4e,pos(ux,uy)),(281,0x56,0),(281,0x62,200),(281,0x1ee,unit),
              (cargo,0,kind),(cargo,4,6),(cargo,0x56,32),(cargo,0x4e,pos(x,y)),(cargo,0x4a,3),
              (cargo,0x62,9),(cargo,0x1ee,0)]
    cells = [(uy*128+ux,281),(y*128+x,cargo)]
    mask_cells = [(y*128+x,31)]
    watch = {unit,cargo,281,1}
    for i,(dx,dy) in enumerate(((1,0),(0,-1),(-1,0),(0,1))):
        nx, ny = x+dx, y+dy
        if not (0 <= nx < 128 and 0 <= ny < 128):
            continue
        c = ny*128+nx
        mask_cells.append((c, (29,15,31,31)[i] if pattern else 0))
        existing = 290+i
        watch.add(existing)
        fields += [(existing,0,kind if i != 3 else 3),(existing,4,6),(existing,8,555),
                   (existing,0x4e,pos(nx,ny)),(existing,0x56,32 if i==2 else 0),(existing,0x1ee,0)]
        cells.append((c,existing if i != 1 else 0))
    # A hole below the last loaded slot must be reused first.
    if pattern == 2:
        fields += [(391,4,0)]  # remove from live list as well
        fields += [(390,0x96,392),(392,0x92,390)]
        watch.add(391)
    b = "movl $0x465cb0,%eax\ncall *%eax\n"
    if filled >= 398:
        b += (f"movl ${BASE+640*398+4},%edi\nmovl ${filled-397},%ecx\n"
              "1: movl $7,(%edi)\naddl $640,%edi\nloop 1b\n")
    for e,o,v in fields:
        b += f"movl ${v},{BASE+640*e+o}\n"
    for c,h in cells:
        b += f"movw ${h},{0x72b190+6*c}\n"
    for c,value in mask_cells:
        for layer in WALL:
            b += f"movb ${value},{layer+c}\n"
    b += f"movb ${seed%2},0x4d0aec\nmovl ${seed},0x4d0f58\n"
    b += f"pushl ${unit}\npushl ${BASE+640*unit}\nmovl ${0x4319d0 if unit==2 else 0x49ca40},%eax\ncall *%eax\naddl $8,%esp\n"
    # Newly allocated slots, the removed slot and live/occupancy links.
    new_ids = list(range(398,403))
    if filled: new_ids.append(2047)
    if pattern == 2:
        new_ids.append(391)
    outputs = [(e,o) for e in sorted(watch) for o in (8,0x56,0x62,0x92,0x96,0xba,0x13a,0x1ee)]
    b += ''.join(dump(BASE+640*e+o,4) for e,o in outputs)
    b += ''.join(dump(BASE+640*e,640) for e in new_ids+[cargo])
    b += ''.join(dump(0x72b190+6*c,2) for c,_ in cells)
    b += dump(0x4c60fc,4)+dump(0x4d0f58,4)+dump(0x207000,12)
    b += ''.join(dump(layer,16384) for layer in WALL)
    b += ''.join(dump(layer,2048) for layer in MAPS)
    data = q.run(b,timeout=90)
    values = struct.unpack_from(f"<{len(outputs)}i",data)
    off = 4*len(outputs)
    records = {}
    for e in new_ids+[cargo]:
        record = data[off:off+640]
        if any(record):
            records[e] = base64.b64encode(record).decode()
        else:
            records[e] = ""
        off += 640
    heads = struct.unpack_from(f"<{len(cells)}H",data,off)
    off += 2*len(cells)
    head,final_seed,failures,message,argument = struct.unpack_from("<5I",data,off)
    if failures: assert (message,argument) == (0x80000431,160)
    off += 20
    changes = []
    for layer in WALL:
        orig = q.get(layer,16384)
        changes.append([[i,v] for i,v in enumerate(data[off:off+16384]) if orig[i]!=v])
        off += 16384
    assert len(data)-off == len(passability)
    return dict(unit=unit,cargo=cargo,filled=filled,failures=failures,fields=fields,cells=cells,maskCells=mask_cells,seed=seed,finalSeed=final_seed,
                heads=heads,head=head,records=records,layers=changes,
                expected=[[e,o,v] for (e,o),v in zip(outputs,values)],
                bitmapChanges=[[i,v] for i,v in enumerate(data[off:]) if passability[i]!=v])

cases = [(kind,x,y,pattern,seed,unit,cargo) for kind in (29,30)
         for x,y,pattern,seed,unit,cargo in [(20,20,0,3,2,285),(20,20,1,11,279,285),
                                             (0,0,2,88,2,1),(127,127,1,17,279,397)]]
cases = [(*c,0) for c in cases]
cases += [(29,20,20,1,17,2,285,2047),(30,20,20,1,17,279,285,2046)]
with ThreadPoolExecutor(max_workers=4) as pool:
    results = list(pool.map(sample,cases))
(refs/"original-wall-removal.json").write_text(json.dumps(results,separators=(",",":"))+"\n")
print(f"Recorded {len(results)} original wall removals")
