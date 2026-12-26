"""Record single calls of the damage routine 0x44fb30(source, e, amount, armor, hit) from WARWIND2.EXE,
archive entry 12, for attackers other than the contact object: units (category 1), vehicles (2) and category 8.

Each case starts the mission setup (0x465cb0), writes its fields and status rows, dumps the watched records,
the status rows, the detection memory 0x4df390 (0x602 dwords, dword 10 preset to all ones) and players 0–8, calls 0x44fb30 once with rand
0x4a7970 fixed at 99, and dumps the same state again plus the return value. Unit 5 (type 33, (9,10)) and unit 4
(type 33, (11,9)) start on side 1; the cases set owners. Output movement/original-damage.json.
"""
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

BASE, MEMORY, WORDS = 0x5c8d60, 0x4df390, 0x602
# (name, source, target, amount, armor, hit, fields, statuses, local, watch extras)
CASES = []
def case(name, source, target, amount=5, armor=1, hit=1, fields=(), statuses=(), player=(), local=1, watch=(), ff=0, cells=()):
    CASES.append(dict(name=name, source=source, target=target, amount=amount, armor=armor, hit=hit, ff=ff, cells=list(cells),
                      fields=list(fields), statuses=list(statuses), player=list(player), local=local,
                      watch=[source, target] + [w for w in watch if w not in (source, target)]))

enemy = [(4, 0x4a, 2), (4, 0xf2, 0)]
# A unit attacks: detection bit when a local unit is involved, the fighting row and flag on the attacker.
case("unit", 5, 4, fields=enemy)
case("unit_foreign", 5, 4, fields=enemy + [(5, 0x4a, 3)])          # neither side local
case("unit_victim_local", 5, 4, fields=[(4, 0xf2, 0), (5, 0x4a, 3)])  # only the victim is local
case("unit_restart", 5, 4, fields=enemy, statuses=[(5 + 0x800, 30, 0x10)])   # an existing row restarts
case("unit_armor", 5, 4, fields=[(4, 0x4a, 2), (4, 0xf2, 3)])
case("unit_no_armor_arg", 5, 4, armor=0, fields=[(4, 0x4a, 2), (4, 0xf2, 3)])
case("unit_no_hit", 5, 4, hit=0, fields=enemy)
case("unit_zero", 5, 4, amount=0, fields=enemy)
case("unit_same_owner", 5, 4)
# Friendly fire DWORD 0x4bbd80 (global message 0x8d) lets same-owner damage through at 0x44fc23.
case("unit_same_owner_ff", 5, 4, ff=1)
case("lethal_same_owner_ff", 5, 4, ff=1, fields=[(4, 0xca, 4)])
# C3: unit-flags-0x80 types (28, 29, 59) not flying post 0xab to themselves at their cell (0x44fc92).
case("flag80_unit", 5, 4, fields=enemy + [(4, 0, 28)])
case("flag80_flying", 5, 4, fields=enemy + [(4, 0, 28), (4, 0x56, 0x200000)])
# C3: categories 4 / 5 (0x450a5f). Record 60 is a crossing on (11, 9)–(12, 10), unit 4's cell. Item 70 (category 7)
# heads cell (12, 10), so the walk deletes record 60 again (0x450b93 uses esi = e). Cell heads are written directly.
CROSS = [(60, 0, 1), (60, 8, 0), (60, 0x4a, 0), (60, 0x4e, 11 | 9 << 16)]
ITEM = [(70, 0, 1), (70, 4, 7), (70, 0x4e, 12 | 10 << 16)]
case("crossing_hit", 5, 60, fields=CROSS + [(60, 4, 4), (60, 0xca, 50)], watch=[4])
case("crossing_kill", 5, 60, fields=CROSS + [(60, 4, 4), (60, 0xca, 3)] + ITEM, watch=[4, 70], cells=[(12, 10, 70)])
case("crossing_kill_targeted", 5, 60, fields=CROSS + [(60, 4, 4), (60, 0xca, 3), (5, 0xb6, 60), (5, 0x13a, 0x0b)] + ITEM,
     watch=[4, 70], cells=[(12, 10, 70)])
case("bridge_kill", 5, 60, fields=CROSS + [(60, 4, 5), (60, 0xca, 1)], watch=[4])
case("item_target", 5, 70, fields=ITEM + [(70, 0xca, 9)], watch=[4])
# Lethal hits: the attacker targeting the victim goes through 0x453f40(source, 0) and steps once.
case("lethal", 5, 4, fields=enemy + [(4, 0xca, 4)])
case("lethal_targeting", 5, 4, fields=enemy + [(4, 0xca, 4), (5, 0xb6, 4), (5, 0x13a, 0x0b)])
case("lethal_moving", 5, 4, fields=enemy + [(4, 0xca, 4), (5, 0xb6, 4), (5, 0x56, 0x80000082 - (1 << 32)), (5, 0xc, 2)])
case("lethal_stance5", 5, 4, fields=enemy + [(4, 0xca, 4), (5, 0xb6, 4), (5, 0x186, 5), (5, 0x18a, 3)])
# A vehicle attacks, and a vehicle is hit by a unit (surviving and destroyed).
case("vehicle_source", 3, 4, fields=enemy + [(3, 0x4a, 1)])
case("vehicle_target", 5, 3, fields=[(3, 0x4a, 2), (3, 0xf2, 0)])
case("vehicle_destroyed", 5, 3, fields=[(3, 0x4a, 0), (3, 0xf2, 0), (3, 0xca, 4), (5, 0xb6, 3)])
# A category-8 source: the victim gets the fighting row, armor is not subtracted.
case("category8", 80, 4, fields=enemy + [(4, 0xf2, 3), (80, 0, 1), (80, 4, 8), (80, 0x4a, 1)])
# A category-8 source hitting a computer-side victim (+0x32e bit 2 on victim's owner) runs aiHitReaction(e, source.+0x62, 0).
case("category8_ai", 80, 4, fields=enemy + [(4, 0xf2, 3), (80, 0, 1), (80, 4, 8), (80, 0x4a, 1), (80, 0x62, 5)],
     player=[(2, 0x32e, 2)], watch=[5, 10])
# Only the source's owner having bit 2 does NOT trigger aiHitReaction (0x44fd1d reads victim.+0x4a).
case("category8_src_bit2", 80, 4, fields=enemy + [(4, 0xf2, 3), (80, 0, 1), (80, 4, 8), (80, 0x4a, 1), (80, 0x62, 5)],
     player=[(1, 0x32e, 2)], watch=[5, 10])
case("hud_lethal_local_victim",5,4,fields=[(5,0x4a,2),(4,0x4a,1),(4,0xca,4),(4,0xf2,0)])
case("hud_vehicle_local_survives",5,3,fields=[(5,0x4a,2),(3,0x4a,1),(3,0xca,20),(3,0xf2,0)])
case("hud_vehicle_local_dies",5,3,fields=[(5,0x4a,2),(3,0x4a,1),(3,0xca,4),(3,0xf2,0)])
for hp in [0,4,20]:
 case(f"hud_building_local_{hp}",5,14,fields=[(5,0x4a,2),(14,0x4a,1),(14,0xca,hp),(14,0xf2,0)])


def dump(address, n):
    return f"movl ${address},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"


def state(watch):
    return ("".join(dump(BASE + 640 * w, 640) for w in watch) + dump(0x4b7df0, 4)
            + "movl $1,%ebx\n83: cmpl 0x4b7df0,%ebx\njg 93f\nimull $24,%ebx,%esi\naddl $0x716080,%esi\n"
              "movl $24,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nincl %ebx\njmp 83b\n93:\n"
            + dump(MEMORY, 4 * WORDS) + dump(0x8ee0de, 1762 * 9))


def parse(data, at, watch):
    records = [data[at + 640 * k:at + 640 * (k + 1)].hex() for k in range(len(watch))]
    at += 640 * len(watch)
    n = struct.unpack_from("<i", data, at)[0]
    rows = [list(struct.unpack_from("<iiii", data, at + 4 + 24 * k)[:1]) + list(struct.unpack_from("<iii", data, at + 4 + 24 * k + 8))
            for k in range(n)]
    at += 4 + 24 * n
    memory = list(struct.unpack_from(f"<{WORDS}I", data, at)); at += 4 * WORDS
    players = data[at:at + 1762 * 9]; at += 1762 * 9
    return dict(records=records, rows=rows, memory=memory, players=players.hex()), at


q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
results = []
for c in CASES:
    body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\nmovl $0,0x4c398c\nmovl $0,0x4c3990\n"
    for u, off, v in c["fields"]: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
    for side, off, v in c.get("player", []): body += f"movl ${v & 0xffffffff},{0x8ee0de + 1762 * side + off}\n"
    for u, time, kind in c["statuses"]:
        body += f"pushl ${kind}\npushl ${time}\npushl ${u}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
    # Set the memory dwords of both attackers' half-resolution cells (unit 5: (4,5) → dword 10; vehicle 3 at
    # (6,10): (3,5) → dword 10) so that a cleared bit shows.
    body += f"movl $0xffffffff,{MEMORY + 4 * 10}\n"
    for x, y, v in c["cells"]: body += f"movw ${v},{0x72b190 + 6 * (y * 128 + x)}\n"
    body += f"movl ${c['ff']},0x4bbd80\nmovl ${c['local']},0x4b7a70\n" + state(c["watch"])
    body += (f"pushl ${c['hit']}\npushl ${c['armor']}\npushl ${c['amount']}\npushl ${c['target']}\npushl ${c['source']}\n"
             "movl $0x44fb30,%eax\ncall *%eax\naddl $20,%esp\noutb %al,$0xe9\n" + state(c["watch"]))
    body += dump(0x4c398c,8)
    data = q.run(body, timeout=600)
    before, at = parse(data, 0, c["watch"])
    result = data[at]; at += 1
    after, at = parse(data, at, c["watch"])
    hud = list(struct.unpack_from('<2I',data,at));at+=8
    assert at == len(data), (c["name"], at, len(data))
    changed = [w for k, w in enumerate(c["watch"]) if before["records"][k] != after["records"][k]]
    mem = [i for i in range(WORDS) if before["memory"][i] != after["memory"][i]]
    print(f"{c['name']}: return {result}, records changed {changed}, rows {before['rows']} -> {after['rows']}, memory words {mem}")
    results.append(dict(c, before=before, after=after, result=result, hud=hud))
out = Path(__file__).resolve().parent / "movement/original-damage.json"
out.write_text(json.dumps(results, separators=(",", ":")) + "\n")
