"""Replay phase-zero stepper orders on archive entry 30. The guest runs the original CRT rand."""
import json
import os
import struct
import argparse
from pathlib import Path

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

def jump(source, target):
    return b"\xe9" + struct.pack("<i", target - source - 5)

# The original list allocator uses the Windows heap. Use the other movement probes' bump heap.
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                               "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, jump(0x4488d0, 0x200400))
q.put(0x448910, b"\xc3")
# Count arrival dispatches and execute the displaced prologue.
q.put(0x200500, bytes.fromhex("ff0500702000") + q.get(0x42fc60, 5) + jump(0x20050b, 0x42fc65))
q.put(0x42fc60, jump(0x42fc60, 0x200500))

def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def dump_list(head, size):
    return (f"movl {head},%edx\n2: testl %edx,%edx\njz 3f\nmovl %edx,%esi\nmovl ${size},%ecx\n"
            f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmovl {size}(%edx),%edx\njmp 2b\n3:\n")

parser = argparse.ArgumentParser(description=__doc__)
variants = parser.add_mutually_exclusive_group()
variants.add_argument("--simple-arrivals", action="store_true", help="record modes 0x1f–0x21 and 0x60 through the unit update")
variants.add_argument("--orders", action="store_true", help="record orders 0x81 and 0x82")
variants.add_argument("--script-end", action="store_true", help="record scripted stops and session-mode skips")
variants.add_argument("--script-move", action="store_true", help="record ordinary scripted coordinate orders")
variants.add_argument("--script-hits", action="store_true", help="record on-screen scripted moves through the sprite picker")
variants.add_argument("--boarding", action="store_true", help="record scripted vehicle orders and rejection paths")
variants.add_argument("--boarding-steps", action="store_true", help="record phase-zero movement after a boarding order")
variants.add_argument("--approach", action="store_true", help="record full unit updates while approaching a vehicle")
variants.add_argument("--boarding-block", action="store_true", help="record a blocked step toward a full or partly full vehicle")
options = parser.parse_args()
on_screen = options.script_hits or options.boarding
script_move = options.script_move or on_screen
orders = options.orders or options.boarding_steps or options.simple_arrivals
script_end = options.script_end
cases = []
for entity in ((2,) if options.approach or options.boarding_block else (2, 279) if orders or script_end or script_move else (2, 62, 279)):
    record = 0x5c8d60 + 640 * entity
    x, y = struct.unpack("<hh", q.get(record + 0x4e, 4))
    inputs = [
        (1, [], False, 5, 3), (1, [(x+1, y)], False, 5, 3),
        (1, [(x, y)], False, 5, 3), (19, [(x, y), (x+1, y)], False, 5, 77),
        (41, [], False, 5, 77), (0, [(x+1, y)], True, 4, 3),
        (0, [(x, y)], True, 5, 3),
        (73, [(x+1, y)], False, 5, 77), (74, [], False, 5, 3)]
    trials = []
    if options.approach or options.boarding_block:
        for seed in range(2 if options.boarding_block else 4):
            trials.append((seed, [(x+1,y)], {8:0,12:0,0x56:2,0x5a:0,0xb6:280,0x13a:10,0x14e:0,
                                              0x17c:5,0x17e:4,0xe2:(x+3)+(y<<16)}))
    elif script_move:
        scripts = ((0,False,False,1,False),
                (4,False,True,1,False), (8,True,False,1,False), (10,True,True,1,False),
                (2,False,True,2,False), (2,False,True,2,True))
        if options.boarding:
            scripts = [(0,False,i != 0,1,False) for i in range(9)]
        for n, (cursor, loop, last, owner, allow) in enumerate(scripts):
            if options.script_hits and n >= 2:
                continue
            i = 0 if loop else cursor
            fields = {8:3, 12:0, 0x4a:owner, 0x56:0x30002 | (0x400 if allow else 0),
                      0x13a:0, 0x14e:0, 0x17c:5, 0x17e:5, 0x86:9, 0x18:cursor,
                      0x1c+4*i:x+2, 0x20+4*i:y, 0x24+4*i:255 if last else 4}
            if loop:
                fields[0x1c+4*cursor] = 254
            trials.append((n, [], fields))
    elif script_end:
        for session, cursor, busy in ((0,0,False), (0,8,True), (2,10,True), (1,4,False), (1,2,True)):
            fields = {8: 3, 12: 0, 0x56: 0x30002 | (0x80000 if busy else 0),
                      0x13a: 0, 0x14e: 0, 0x17c: 5, 0x18: cursor,
                      0x1c + 4*cursor: 39 if session == 1 and busy else 255}
            trials.append((session, [], fields))
    elif options.simple_arrivals:
        for mode in (0x1f,0x20,0x21,0x60):
            for path in ([], [(x+1,y)], [(x,y),(x+1,y)], [(x+1,y),(x,y)]):
                trials.append((1,path,{8:3,12:0,0x5a:0,0xb6:3,0x13a:mode,0x17e:0}))
    elif orders:
        def add_order(mode, goal, path, target=3):
            fields = {8: 3, 12: 0, 0x56: 0x940da, 0x5a: 1, 0xba: 0,
                      0xb6: target, 0x13a: mode, 0x14e: 0x80, 0xe2: goal[0] + (goal[1] << 16),
                      0x17c: 5, 0x17e: 4, 0x186: 5, 0x18a: 91}
            trials.append((1, path, fields))
        for mode in ((10,) if options.boarding_steps else (0x81, 0x82)):
            for goal in [(255, 255), (x, y+2), (x+2, y), (x+2, y+2), (255, y+2), (x+2, 255)]:
                add_order(mode, goal, [])
            for path in [[(x, y)], [(x+1, y)], [(x, y), (x+1, y)], [(x+1, y), (x, y)]]:
                add_order(mode, (255, 255), path)
        for target in (0, entity, -1):
            add_order(10 if options.boarding_steps else 0x82, (255, 255), [(x+1, y), (x, y)], target)
    else:
        for seed, path, cancel, saved, target in inputs:
            fields = {8: 3, 12: 0, 0x56: 0x840d2, 0x5a: 0x8001 if cancel else 1,
                      0xb6: target, 0x13a: 8, 0x14e: -2147483516 if cancel else 0x80,
                      0x17c: 5, 0x186: saved, 0x18a: 91}
            trials.append((seed, path, fields))
    for seed, path, fields in trials:
        enclosed = seed == 73
        unit_update = seed == 74 or options.approach or options.simple_arrivals
        body = "movl $0x465cb0,%eax\ncall *%eax\n"
        if options.approach or options.boarding_block:
            target_fields = [(0x4a,seed%2),(0x56,2 if seed == 3 else 0),(0xf6,99),
                             (0xba,3 if seed >= 2 else 0),(0xbe,0),(0xc2,0),(0xc6,0)]
            if options.boarding_block:
                target_fields = [(off,3) for off in (0xba,0xbe,0xc2)] + [(0xc6,0 if seed else 3)]
            for off,v in target_fields:
                body += f"movl ${v},{0x5c8d60+640*280+off}\n"
        if script_end:
            body += f"movl ${seed},0x4b3038\n"
        if script_move:
            camera = (x+3, y) if seed % 2 == 0 else (x, y+1)
            if on_screen:
                camera = (x,y)
                draw = [] if seed == 0 else [[3,-91,-63]]
                cell_head = 0
                target_fields = []
                if options.boarding:
                    draw = [[280,-91,-63]] if seed in (0,1) else []
                    cell_head = 280
                    owner,hp,flags,cargo = [(1,1,0,0),(1,1,0,0),(1,0,0,0),(1,1,2,0),(1,1,0x200000,0),
                                            (0,1,0,0),(0,1,0,2),(0,1,2,0),(1,-1,0,0)][seed]
                    target_fields = [(0x4a,owner),(0xca,hp),(0x56,flags),(0xc6,cargo),(0x4e,(x+3)+(y<<16))]
                    for off,v in target_fields:
                        body += f"movl ${v},{0x5c8d60+640*cell_head+off}\n"
                for e,sx,sy in draw:
                    body += f"pushl ${sy}\npushl ${sx}\npushl ${e}\nmovl $0x4799c0,%eax\ncall *%eax\naddl $12,%esp\n"
                body += f"movl $1,0x4c6750\nmovw ${0 if draw else cell_head},{0x72b190+6*(128*y+x+2)}\n"
            body += ("movl $0,0x4b3038\nmovl $0,0x4c6190\nmovl $9,0x4c5e58\n"
                     f"movl ${camera[0]},0x743314\nmovl ${camera[1]},0x743318\nmovl $0,0x4c6754\n"
                     f"movl $370,{0x72b192 + 6*(128*y + x+2)}\n")
        if on_screen:
            body += ("pushl $1\npushl $37\npushl $68\nmovl $0x479820,%eax\ncall *%eax\n"
                     "addl $12,%esp\nmovl %eax,0x207010\n")
        blockers = []
        if options.boarding_block:
            b, bx, by = 180, x+1, y
            bp = 0x5c8d60 + 640*b
            for off,v in [(0,0),(4,3),(0x56,0),(0xca,1),(0x4e,bx+(by<<16))]:
                body += f"movl ${v},{bp+off}\n"
            body += f"movw ${b},{0x72b190+6*(by*128+bx)}\n"
            body += f"movw $36,{0x72b192+6*(by*128+bx)}\n"
            blockers.append((b,bx,by))
        if enclosed:
            # Place a living category-3 occupant on each of the eight candidate cells.
            for i in range(8):
                dx, dy = struct.unpack("<hh", q.get(0x4b7d70 + 4*i, 4))
                bx, by = x + 3*dx, y + 3*dy
                b = 180 + i
                bp = 0x5c8d60 + 640*b
                body += (f"movl $0,{bp}\nmovl $3,{bp+4}\nmovl $0,{bp+0x56}\n"
                         f"movl $1,{bp+0xca}\nmovl ${bx + (by<<16)},{bp+0x4e}\n"
                         f"movw ${b},{0x72b190+6*(by*128+bx)}\n")
                blockers.append((b, bx, by))
        if unit_update:
            fields[0x56] = 2
            fields[0x14e] = 0
        for offset, value in fields.items():
            body += f"movl ${value},{record+offset}\n"
        body += f"movl ${seed},0x4d0f58\n"
        skip_status = options.approach and seed >= 2
        if not script_end and not script_move and not skip_status:
            body += f"pushl $0\npushl $10\npushl ${entity}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
        for i, (px, py) in enumerate(path):
            p = 0x207200 + 8*i
            body += f"movl ${px + (py << 16)},{p}\nmovl ${p+8 if i+1<len(path) else 0},{p+4}\n"
        for offset, ptr in [(0xd6, 0x207200), (0xda, 0x207200 + 8*(len(path)-1))]:
            body += f"movl ${ptr if path else 0},{record+offset}\n"
        routine = 0x4319d0 if entity == 2 else 0x49ca40
        if unit_update:
            routine = 0x432a70
        body += f"pushl ${entity}\npushl ${record}\nmovl ${routine},%eax\ncall *%eax\naddl $8,%esp\n"
        offsets = [8, 12, 0x4e, 0x56, 0x5a, 0xb6, 0xe2, 0xea, 0x13a, 0x14e, 0x17e, 0x182, 0x186, 0x18a]
        if script_move:
            offsets.extend((0x18,0x62,0x86,0x8a,0x8e))
        if script_end:
            offsets.extend((0x18, 0x1c + 4*fields[0x18], 0x8a, 0x8e))
        body += "".join(dump(record+off, 4) for off in offsets)
        body += dump(0x4d0f58, 4) + dump(0x207000, 4) + dump(0x4b7df0, 4)
        if script_move:
            body += dump(0x4c5e58,4) + dump(0x4c6754,4) + dump(0x5c8d54,4)
        if on_screen:
            body += dump(0x207010,4)
            if options.boarding:
                body += dump(0x4c5e90,8)
        if options.approach or options.boarding_block:
            body += dump(0x5c8d60+640*280+0xf6,4)
        body += dump_list(0x562e64, 28) + "movb $0xff,%al\n" + "outb %al,$0xe9\n"*4
        body += dump_list(record+0xd6, 4)
        data = q.run(body, timeout=90)
        count = len(offsets)
        values = struct.unpack_from(f"<{count}i", data)
        end_seed, arrivals, statuses = struct.unpack_from("<III", data, count*4)
        assert arrivals == int(orders and not path), (entity, fields, path, arrivals)
        pos = (count+3)*4
        script_result = {}
        if script_move:
            head, mark, xy = struct.unpack_from("<3i", data, pos)
            pos += 12
            script_result = dict(sessionMode=0, scriptMove=[head,mark,xy,x+2,y,*camera])
            if on_screen:
                hit, = struct.unpack_from("<i", data, pos)
                pos += 4
                assert hit == (draw[0][0] if draw else cell_head)
                if options.boarding:
                    script_result.update(cellHead=0 if draw else cell_head, hitTarget=280, targetFields=target_fields, targetMarker=struct.unpack_from("<2i",data,pos))
                    pos += 8
                script_result["hitDraw"] = draw
                script_result["hitEntity"] = hit
        if options.approach or options.boarding_block:
            script_result.update(skipStatus=skip_status,approachTarget=280,targetFields=target_fields,targetRank=struct.unpack_from("<i",data,pos)[0])
            pos += 4
        if options.boarding_block:
            script_result["blockedCell"] = [x+1,y]
        queue = []
        while struct.unpack_from("<i", data, pos)[0] != -1:
            queue.append(struct.unpack_from("<7i", data, pos))
            pos += 28
        cases.append(dict(**script_result,entity=entity, blockers=blockers, unitUpdate=unit_update, fields=list(fields.items()), path=path, seed=seed, endSeed=end_seed,
                          **({"sessionMode": seed} if script_end else {}),
                          statuses=statuses, queue=queue, finalPath=list(struct.iter_unpack("<hh", data[pos+4:])),
                          expected=list(zip(offsets, values))))

name = "original-order-steps.json" if orders else "original-mode-eight.json"
if script_move:
    name = "original-script-move.json"
if options.script_hits:
    name = "original-script-hits.json"
if options.boarding:
    name = "original-script-boarding.json"
if options.simple_arrivals:
    name = "original-simple-arrivals.json"
if options.boarding_steps:
    name = "original-boarding-steps.json"
if options.boarding_block:
    name = "original-boarding-block.json"
if options.approach:
    name = "original-boarding-approach.json"
if script_end:
    name = "original-script-end.json"
out = Path(__file__).resolve().parent / "movement" / name
out.write_text(json.dumps(cases, separators=(",", ":")) + "\n")
print(f"Recorded {len(cases)} original phase-zero steps in {name}")
