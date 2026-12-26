"""Exercise the original full unit update at vehicle contact on archive entry 30."""
import argparse
import json
import os
from pathlib import Path
import struct
from concurrent.futures import ThreadPoolExecutor

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE = 0x5c8d60
UNIT, VEHICLE = 2, 280
references = Path(__file__).resolve().parent / "movement"
initial_maps = (references / "original-bitmaps-30.bin").read_bytes()
q.put(0x448910, b"\xc3")  # guest path and request nodes live in probe memory

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(config, multiplayer=None):
    i, faction, override, loading, save_kind, cell, tagged = config
    vehicle = 21 if i in (12,13) else VEHICLE
    x, y = struct.unpack("<hh", q.get(BASE + 640*UNIT + 0x4e, 4))
    neutral = i >= 3
    owner = 0 if neutral else 1
    selected = i % 2
    occupied = i % 4
    target_flags = 4 | (0x8000000 if i == 6 else 0) | (0x400000 if i == 7 else 0)
    fields = [(UNIT,0x4a,1),(UNIT,8,3),(UNIT,12,0),(UNIT,0x56,2+5*selected),
              (UNIT,0x5a,0),(UNIT,0xb6,vehicle),(UNIT,0x13a,10),(UNIT,0x14e,0x2080),
              (UNIT,0x17e,4),(UNIT,0x1ee,0),(UNIT,0x82,0),(UNIT,0x86,0),
              (vehicle,0x4a,owner),(vehicle,0x4e,x+1+(y<<16)),(vehicle,0x56,0),
              (vehicle,8,12),(vehicle,0x14e,target_flags|0x30),(vehicle,0xf6,95)]
    fields += [(vehicle,off,3 if n<occupied else 0) for n,off in enumerate((0xba,0xbe,0xc2,0xc6))]
    fields += [(3,0x6e,11),(4,0x76,12)]
    fields += [(vehicle,off,7) for off in (0x6a,0x6e,0x72,0x76)]
    player = 0x8ee7c0
    vehicle_type = 25 if i in (4,5) else 78
    fields.append((vehicle,0,vehicle_type))
    player_fields = [(0x106 + vehicle_type*4,99),(0x2fe,13),(0x312,27),
                     (0x382,3 if i%2 else 0),(0x386,3 if i%2 else 0),
                     (0x38a,4 if i%3 else 0),(0x38e,4 if i%3 else 0)]
    rejected = i in (8,9,10,11,12,14)
    if 8 <= i <= 11:
        fields += [(UNIT,0x56,0),(UNIT,0x17e,0),(vehicle,0x4a,2 if i==9 else 1)]
        if i==8: fields.extend((vehicle,off,3) for off in (0xba,0xbe,0xc2,0xc6))
        if i==10: fields.append((vehicle,0x56,0x200000))
        if i==11: fields.append((UNIT,0x56,0x200000))
        selected = 0
    local = 2 if i == 14 else 1
    if i >= 12:
        selected = 0
        fields += [(UNIT,0x56,0),(UNIT,0x17e,0),(vehicle,4,2),(vehicle,0x4a,0),
                   (vehicle,0xba,0),(vehicle,0xbe,0),(vehicle,0xc2,0),(vehicle,0xc6,0)]
        if i == 13: fields += [(UNIT,0xc6,3),(3,0,22)]
        if i == 14: fields += [(vehicle,0,0x67)]
        occupied = 0
    cells = [(y*128+x,UNIT),(y*128+x+1,vehicle)]
    if cell is not None: cells.append((cell,UNIT))
    if tagged: fields.append((UNIT,0x56,2+5*selected+8))
    if multiplayer:
        local, participant, leader_type, other_type, active_side = multiplayer
        # Slots 3 and 4 compete for side one. Slot 3 is hidden and has zero HP.
        for slot,side,t in [(3,1,leader_type),(4,1,31),(5,2,other_type),(6,3,51)]:
            fields.extend([(slot,0,t),(slot,4,1),(slot,0x4a,side)])
        fields.extend([(3,0x56,0x20),(3,0xca,0)])
    body = "movl $0x465cb0,%eax\ncall *%eax\n"
    def write(addr, value): return f"movl ${value},{addr}\n"
    for e,off,v in fields: body += write(BASE+640*e+off,v)
    for off,v in player_fields: body += write(player+off,v)
    for c,v in cells: body += f"movw ${v},{0x72b190+6*c}\n"
    selection = [UNIT*selected,selected,UNIT*selected,32]
    sel_addrs = [0x4c5e58,0x4c616c,0x4c6178,0x4c5e7c]
    for addr,v in zip(sel_addrs,selection): body += write(addr,v)
    mission = (26 if i in (12,13) else 33) if i >= 12 else [13,20,21,24,31,21,24,13][i%8]
    mission = override or mission
    body += write(0x575444,save_kind)+f"movb ${loading},0x5c6d10\n"
    body += write(0x4b7a70,local)+write(0x4c6180,0)+write(0x4c5e6c,0)
    body += write(0x8ee7ea,0)+write(0x4b3034,0)+write(0x4b3038,0)+f"movb ${i%2},0x4d0aec\n"
    body += write(0x4bbd7c,i%2)+write(0x4d0f58,123)+write(0x4b7a78,faction)+write(0x4c617c,mission)
    session_inputs = []
    session_output = ""
    if multiplayer:
        body += write(0x4b3038,1)
        for side in range(1,5):
            p = player + (side-1)*0x6e2
            values = [side,88,99,81,82,participant if side==active_side else 255]
            session_inputs.append(values)
            addresses = [p+0x2a,p+0x2e,p+0x37e,0x7434df+51*side,0x8ea65b+14*side,0x8ea66a+14*(side-1)]
            for j,(addr,value) in enumerate(zip(addresses,values)):
                size = 1 if j in (3,4) else 4
                body += f"movb ${value},{addr}\n" if size==1 else write(addr,value)
                session_output += dump(addr,size)
    # A live path and duplicate queued requests separated by a different passenger's node.
    path = 0x207200
    body += write(path,x+1+(y<<16))+write(path+4,0)
    for off in (0xd6,0xda): body += write(BASE+640*UNIT+off,path)
    req = 0x207300
    body += write(0x562e64,req)
    for n,e in enumerate([UNIT,3,UNIT]):
        body += write(req+32*n,e)+write(req+32*n+28,0 if n==2 else req+32*(n+1))
    record = BASE+640*UNIT
    body += f"pushl ${UNIT}\npushl ${record}\nmovl $0x432a70,%eax\ncall *%eax\naddl $8,%esp\n"
    outputs = [(UNIT,off) for off in (0,8,12,0x4a,0x4e,0x56,0x5a,0xb6,0x82,0x86,0x8a,0x8e,0xea,0x13a,0x14e,0x17c,0x17e,0x1ee)]
    outputs += [(vehicle,off) for off in (8,0x4a,0x52,0x56,0x6a,0x6e,0x72,0x76,0xba,0xbe,0xc2,0xc6,0xf6,0x14e,0x1ec)]
    outputs += [(3,0x6e),(4,0x76)]
    body += ''.join(dump(BASE+640*e+off,4) for e,off in outputs)
    body += ''.join(dump(player+off,4) for off,v in player_fields)
    body += ''.join(dump(addr,4) for addr in sel_addrs)
    body += dump(0x4c6180,4)+dump(0x4c5e6c,4)
    body += dump(0x4d0f58,4)+dump(record+0xd6,8)+dump(0x562e64,4)+dump(req+32+28,4)
    body += ''.join(dump(0x72b190+6*c,2) for c,v in cells)
    for addr in (0x8cdd00,0x8ce510,0x8ced20,0x8cf520,0x8cfd20,0x8d0520,0x8d0d20,0x8d1520):
        body += dump(addr,2048)
    data = q.run(body+session_output,timeout=120)
    session_result = {}
    if multiplayer:
        state = list(struct.iter_unpack("<iiiBBi",data[-72:]))
        data = data[:-72]
        session_result = dict(sessionInputs=session_inputs,sessionExpected=state)
    n = len(outputs)+len(player_fields)+11
    assert len(data)==4*n+2*len(cells)+len(initial_maps)
    values = list(struct.unpack_from(f"<{n}i",data))
    expected = [[e,off,values.pop(0)] for e,off in outputs]
    expected_player = [[off,values.pop(0)] for off,_ in player_fields]
    after_selection = values[:4]
    mission_flags = values[4:6]
    kept = i in (8,9,12,14)
    assert values[6:] == ([123,path,path,req,req+64] if kept else [123,0,0,req+32,0]), (i,values)
    if not rejected:
        assert dict((off,v) for e,off,v in expected if e==vehicle)[0xba+4*occupied]==UNIT
    heads = struct.unpack_from(f"<{len(cells)}H",data,4*n)
    return dict(**session_result,faction=faction,loading=loading,saveKind=save_kind,local=local,missionFlags=mission_flags,kept=kept,mission=mission,fields=fields,player=player_fields,selected=selected,alternate=i%2,cells=cells,
                expected=expected,expectedPlayer=expected_player,selection=after_selection,heads=heads,
                bitmaps=[[k,v] for k,v in enumerate(data[-len(initial_maps):]) if v!=initial_maps[k]])

configs = [(i,2,None,0,0,None,False) for i in range(15)]
# Use the absolute operand addresses from the three comparison sequences.
for faction,mission,addresses in [
        (2,23,[0x72f810,0x72fe1c,0x731310,0x73131c]),
        (1,9,[0x739a1c,0x73a604,0x73a622,0x73af3a,0x73b522,0x73a640,0x73a34c,
              0x73b834,0x73b210,0x73be3a,0x739a34,0x73aef8,0x73af28]),
        (1,11,[0x742bb4])]:
    indices = [(addr-0x72b190)//6 for addr in addresses]
    configs.extend((0,faction,mission,1,0,c,False) for c in indices)
    for loading,kind,cell,tag in [(0,0,indices[0],False),(1,0,None,True),
                                  (1,1,None,True),(1,2,indices[0],False),(0,2,None,True)]:
        configs.append((0,faction,mission,loading,kind,cell,tag))

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--multiplayer", action="store_true", help="exercise live session records")
if parser.parse_args().multiplayer:
    network_cases = [(1,p,31,32,2) for p in (255,0,253,254,-1,511)]
    network_cases += [(2,0,31,32,1),(1,0,12,32,2),(1,0,13,12,2),(1,0,49,50,3),
                      (1,0,66,69,4),(1,0,67,68,1),(1,0,14,32,2)]
    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(lambda case: sample(configs[0],case),network_cases))
    output = "original-multiplayer-transfer.json"
else:
    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(sample,configs))
    output = "original-passenger-transfer.json"
(references/output).write_text(json.dumps(rows,separators=(",",":"))+"\n")
print(f"Recorded {len(rows)} cases in {output}")
