"""Record the mode-0x0b pickup in the idle routine 0x429780 → 0x429b8b from WARWIND2.EXE, archive entry 30.

The probe calls 0x429780(p, e) directly for mover 2 (1x1, one slot, owner 1 = local) or 279 (2x2, three
slots, owner 3) in mode 11 with flag 2 clear and no path. +8 starts at 2, so the routine's animation makes it
3 and the pickup body runs. The faced cell (facing 2, east) holds resource scenery 1, 4 or 7. Resource cells
within 17 cells are cleared first. This check leaves pickup behavior for scenery >= 9 unverified.
`t2` / `t2_depot` make mover 2 type 2. 0x42a080 empties slot +0xba and deletes that cargo (C5). Output
movement/original-gather-pickup.json.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE, DEPOT = 0x5c8d60, 180
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                             "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9"+struct.pack("<i", 0x200400-0x4488d5))
q.put(0x448910, b"\xc3")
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
    entity, name = case
    r = BASE + 640 * entity
    x, y = struct.unpack("<hh", q.get(r + 0x4e, 4))
    owner = struct.unpack("<i", q.get(r + 0x4a, 4))[0]
    terrain = {}
    for cy in range(max(0, y - 17), min(128, y + 18)):
        for cx in range(max(0, x - 17), min(128, x + 18)):
            if 0 <= scen(cx + 128 * cy) < 9: terrain[cx + 128 * cy] = 0x172
    tx, ty = x + 1, y
    s = {"s0": 1, "s4": 4}.get(name.split("_")[0], 7)
    if name != "gone": terrain[tx + 128 * ty] = s
    if name in ("w_continue", "w_fast", "w_flag20000"): terrain[(x + 1) + 128 * (y - 1)] = 2   # a second resource at f − 1
    expired = name not in ("waiting", "no_timer", "no_timer_s5", "gone", "not3", "tail")
    fields = [(entity, 8, 0 if name == "not3" else 2), (entity, 12, 0), (entity, 0x56, 0), (entity, 0x13a, 11),
              (entity, 0x14e, 0x80 | (0x20000 if name in ("flag20000", "w_flag20000") else 0)), (entity, 0x17e, 5 if name == "no_timer_s5" else 0), (entity, 0xb6, 0),
              (entity, 0xea, 2), (entity, 0xde, x + (y << 16)), (entity, 0x178, 0x02000000), (entity, 0xd2, 7),
              (entity, 0x5a, 8 if expired else 0), (entity, 0x10a, 0 if name in ("tools", "flag20000") else -1),
              (entity, 0x10e, -1)]
    if name.startswith("w_"): fields.append((entity, 0, 0x53))   # a worker type 0x426050/0x425f40 accept
    if name.startswith("t2"): fields.append((entity, 0, 2))
    slots = [286, 287, 288, 289] if name == "full" else []
    for j in range(4): fields.append((entity, 0xba + 4 * j, slots[j] if j < len(slots) else 0))
    for u in slots: fields.extend([(u, 0, 14), (u, 4, 7), (u, 0x4e, 0), (u, 0x56, 0x20), (u, 0x62, 5), (u, 0x1ee, 0)])
    player = [(owner, 0x32e, 0), (owner, 0x392, DEPOT if name in ("depot", "s0_depot", "t2_depot") else 0)]
    if name in ("depot", "s0_depot", "t2_depot"):
        bx, by = x + 5, y - 1
        fields.extend([(DEPOT, 0, 9), (DEPOT, 4, 3), (DEPOT, 0x4a, owner), (DEPOT, 0x4e, (bx & 0xffff) + (by << 16)),
                       (DEPOT, 0xca, 100), (DEPOT, 0x76, 0), (DEPOT, 0x56, 0), (DEPOT, 0x1ee, 0)])
    status = [] if name in ("no_timer", "no_timer_s5") or expired else [(entity, 90, 90, 3)]
    tail = name == "tail"
    body = call(0x465cb0)
    for u, off, v in fields: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
    for cell, word in terrain.items(): body += f"movl ${word},{0x72b192 + 6 * cell}\n"
    for o, off, v in player: body += f"movl ${v},{0x8ee0de + 1762 * o + off}\n"
    body += f"movl ${len(status)},0x4b7df0\n"
    for k, (u, t, c, kind) in enumerate(status):
        a = 0x716080 + 24 * (k + 1)
        body += f"movl ${u},{a}\nmovl ${t},{a + 8}\nmovl ${c},{a + 12}\nmovl ${kind},{a + 16}\n"
    if tail:
        body += f"movl ${(x + 3) + (y << 16)},0x207200\nmovl $0,0x207204\nmovl $0x207200,{r + 0xd6}\nmovl $0x207200,{r + 0xda}\n"
    body += f"movb ${1 if name == 'w_fast' else 0},0x4c5fa8\n"
    body += "movl $0,0x4c5e7c\nmovl $99,0x4d0f58\nmovl $1,0x5c44bc\nmovl $0,0x207004\nmovl $0,0x207008\n"
    body += "movl 0x4c60fc,%eax\nmovl %eax,0x207010\n"
    body += call(0x429780, r, entity)
    observed = [(entity, o) for o in (8, 12, 0x56, 0x5a, 0xb6, 0xba, 0xbe, 0xc2, 0xc6, 0xd2, 0xde, 0xe2, 0xea,
                                      0x13a, 0x14e, 0x178, 0x17e)]
    body += "".join(dump(BASE + 640 * u + off) for u, off in observed)
    # The item in the first slot (if any): its record fields.
    item_offsets = (0, 4, 8, 0x4a, 0x4e, 0x52, 0x56, 0x62, 0xca, 0x92, 0x96)
    body += f"movl {r + 0xba},%ebx\n" + "".join(
        f"imull $640,%ebx,%edx\nmovl {BASE + o}(%edx),%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n"
        for o in item_offsets)
    cx, cy = tx >> 1, ty >> 1
    body += dump(0x4c60fc) + dump(0x72b192 + 6 * (tx + 128 * ty)) + dump(0x4df590 + 4 * (cx // 32 + 2 * cy))
    body += dump(0x4c5e7c) + dump(0x4d0f58) + dump(0x207004, 8)
    def dump_list(head, size):
        return (f"movl {head},%edx\n2: test %edx,%edx\njz 3f\nmov %edx,%esi\nmov ${size},%ecx\n"
                f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmov {size}(%edx),%edx\njmp 2b\n3:\n")
    status_dump = dump(0x4b7df0) + ("movl $1,%ebx\n5: cmpl 0x4b7df0,%ebx\njg 6f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n"
        + "".join(f"movl {o}(%edx),%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n" for o in (0, 8, 0xc, 0x10))
        + "incl %ebx\njmp 5b\n6:\n")
    body += status_dump + dump_list(0x562e64, 28) + "movb $0xff,%al\n" + "outb %al,$0xe9\n" * 4 + dump_list(r + 0xd6, 4)
    data = q.run(body, timeout=120)
    n = len(observed) + len(item_offsets)
    vals = struct.unpack_from(f"<{n}i 3i 2i 2i", data)
    item = vals[len(observed):n]
    head, scen_after, mask, dirty, seed, msg, duration = vals[n:]
    pos = 4 * n + 28
    count = struct.unpack_from("<i", data, pos)[0]; pos += 4
    rows = [list(struct.unpack_from("<4i", data, pos + 16 * k)) for k in range(count)]; pos += 16 * count
    queue = []
    while struct.unpack_from("<i", data, pos)[0] != -1:
        queue.append(list(struct.unpack_from("<7i", data, pos))); pos += 28
    pos += 4
    return dict(name=name, entity=entity, fields=fields, terrain=list(terrain.items()), player=player,
                status0=status, tail=[(x + 3, y)] if tail else [], faced=[tx, ty],
                expected=[[u, o, v] for (u, o), v in zip(observed, vals)], item=list(item),
                liveHead=head, scenery=scen_after, mask=mask & 0xffffffff, dirty=dirty, seed=seed & 0xffffffff,
                notice=[msg, duration], status=rows, queue=queue, path=list(struct.iter_unpack("<hh", data[pos:])))

names = ("s0", "s4", "s7", "depot", "s0_depot", "tools", "full", "flag20000", "waiting", "no_timer", "gone", "not3", "tail",
         "w_continue", "w_research", "w_fast", "w_flag20000", "no_timer_s5", "t2", "t2_depot")
# Vehicle 279 counts +8 modulo 2, so it never reaches the pickup: two cases keep that visible.
cases = [(2, n) for n in names] + [(279, "s7"), (279, "waiting")]
with ThreadPoolExecutor(max_workers=4) as pool:
    cases = list(pool.map(sample, cases))
(Path(__file__).parent / "movement" / "original-gather-pickup.json").write_text(json.dumps(cases, separators=(",", ":")) + "\n")
for c in cases:
    f = {o: v for u, o, v in c["expected"]}
    print(c["entity"], c["name"], "mode", f[0x13a], "+8", f[8], "slot", f[0xba], "item", c["item"][:4], c["item"][7],
          "scen", c["scenery"], "mask", hex(c["mask"]), "seed", c["seed"], "status", c["status"], "q", len(c["queue"]), "path", c["path"][:1])
