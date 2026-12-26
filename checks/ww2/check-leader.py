"""The campaign leader at mission start under QEMU: 0x476358–0x47679b of the start routine (0x4762fa loads the level).

For each case the guest takes the probe image of one level (QEMU_LEVEL), sets P1's leader 0x8eeb3e, P1's faction
0x8ee7ea, the mission 0x4b3034, dword 0x4c5fb8, the carried type byte 0x4c5588, the start marker words 0x4e9e20 /
0x4e9e22 and any extra dword pokes, then calls 0x476358 with 0x47679b patched to `ret` and the hero roster routines
0x45afe0 / 0x45abe0 stubbed (D4; Core logs them). It dumps the entity table, the player blocks 0x8ee0de + 0x6e2·k,
the cells 0x72b190 and the passability bitmaps 0x8cdd00… before and after; this script keeps the bytes that changed,
and the player blocks and bitmaps as they were before (the replay loads them into Core: the probe image has no
player blocks from the level and SETUP builds no bitmaps, unlike Core's world).

Cases: every LEVELS.DAT campaign level with its own marker (the loader 0x485d60
reads it with 0x47f470) and its own mission and faction, plus edge cases (mission 0 creation, cold carried type 0,
dword 0x4c5fb8, mission −1, faction 5, a leader already set, a leader riding in the marker's vehicle, the vehicle
boarding branch 0x476669).

Writes movement/original-leader.json.
Run from the collection root with python3 checks/ww2/check-leader.py
"""
import json, os, struct, subprocess, sys
from pathlib import Path

# Start markers of LEVELS.DAT entries 1…48.
MARKERS = {1: (52, 37), 2: (52, 124), 3: (46, 6), 4: (114, 11), 5: (125, 123), 6: (122, 68), 7: (5, 6), 8: (64, 127),
           9: (66, 68), 10: (21, 113), 11: (3, 125), 12: (82, 63), 13: (3, 7), 14: (59, 117), 15: (9, 46),
           16: (17, 6), 17: (12, 120), 18: (22, 8), 19: (123, 121), 20: (125, 2), 21: (4, 109), 22: (24, 6),
           23: (99, 89), 24: (5, 69), 25: (120, 124), 26: (125, 3), 27: (4, 4), 28: (3, 37), 29: (124, 2),
           30: (10, 8), 31: (7, 7), 32: (101, 93), 33: (106, 122), 34: (118, 121), 35: (68, 84), 36: (7, 5),
           37: (110, 123), 38: (39, 116), 39: (29, 121), 40: (87, 123), 41: (112, 12), 42: (15, 110), 43: (51, 120),
           44: (12, 114), 45: (111, 97), 46: (12, 8), 47: (20, 106), 48: (23, 7)}
CARRIED = {1: 0xd, 2: 0x20, 3: 0x32, 4: 0x43, 5: 0x20}

def case(level, mission=None, faction=None, carried=None, flag=0, preset=0, marker=None, pokes=(), name=""):
    f = faction if faction is not None else (level - 1) // 12 + 1
    return dict(level=level, mission=(level - 1) % 12 if mission is None else mission, faction=f,
                carried=CARRIED[f] if carried is None else carried, flag=flag, preset=preset,
                marker=list(marker or MARKERS[level]), real_marker=marker is None, pokes=[list(p) for p in pokes],
                name=name or f"L{level}")

def ent(i, off): return 0x5c8d60 + 640 * i + off

CASES = [case(n) for n in range(1, 49)] + [
    case(4, mission=0, name="L4 mission 0: new faction leader"),
    case(4, carried=0, name="L4 cold carried type 0"),
    case(4, flag=1, name="L4 dword 0x4c5fb8 set"),
    case(4, mission=-1, name="L4 mission -1"),
    case(4, mission=0, faction=5, name="L4 faction 5"),
    case(13, preset=5, name="L13 leader already set"),
    case(17, mission=0, name="L17 mission 0: create on the vehicle"),
    case(17, pokes=[(ent(3, 0xba), 40), (ent(40, 0), 0x20)], name="L17 leader 40 in the vehicle's cargo"),
    case(17, pokes=[(ent(3, 0x56), 2)], name="L17 vehicle +0x56 bit 2"),
    case(13, mission=2, marker=(10, 10), name="L13 empty cell, carried type"),
    case(25, mission=4, name="L25 mission 4 on the vehicle"),
]

BITMAPS = (0x8cdd00, 0x8d1d20)
REGIONS = [(0x5c8d60, 0x140000), (0x8ee0de, 0x6e2 * 13), (0x72b190, 0x18000), (BITMAPS[0], BITMAPS[1] - BITMAPS[0])]

def worker(level):
    import qemu_probe as q
    DUMP = 0x207000
    q.put(DUMP, q.assemble('''pushal
mov $0xe9,%dx
outb %al,%dx
mov %ecx,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
cld
rep outsb
popal
ret'''))
    for a in (0x45afe0, 0x45abe0, 0x47679b):
        q.put(a, b'\xc3')
    def emit(tag, a, n): return f'mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n'
    out = []
    for c in CASES:
        if c["level"] != level: continue
        body = (f'movl ${c["preset"]},0x8eeb3e\nmovl ${c["faction"]},0x8ee7ea\nmovl ${c["mission"]},0x4b3034\n'
                f'movl ${c["flag"]},0x4c5fb8\nmovb ${c["carried"]},0x4c5588\n'
                f'movw ${c["marker"][0]},0x4e9e20\nmovw ${c["marker"][1]},0x4e9e22\n')
        body += ''.join(f'movl ${v},{a}\n' for a, v in c["pokes"])
        body += ''.join(emit(k, a, n) for k, (a, n) in enumerate(REGIONS))
        body += 'movl $0x476358,%eax\ncall *%eax\n'
        body += ''.join(emit(4 + k, a, n) for k, (a, n) in enumerate(REGIONS))
        body += emit(8, 0x4c5588, 1)
        data = q.run(body, setup=True, timeout=600)
        dumps, pos = {}, 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from('<I', data, pos + 1)[0]
            dumps[tag] = data[pos + 5:pos + 5 + n]
            pos += 5 + n
        assert sorted(dumps) == list(range(9)), (c["name"], sorted(dumps))
        changes = []
        for k, (a, n) in enumerate(REGIONS):
            pre, post = dumps[k], dumps[4 + k]
            changes += [[a + i, pre[i], post[i]] for i in range(n) if pre[i] != post[i]]
        out.append(dict(c, changes=changes, carried_after=dumps[8][0], pre_players=dumps[1].hex(),
                        pre_bitmaps=dumps[3].hex(),
                        leader_after=struct.unpack_from('<i', dumps[5], 0x8eeb3e - 0x8ee0de)[0]))
        print(f"{c['name']}: leader {out[-1]['leader_after']}, {len(changes)} changed bytes", file=sys.stderr)
    print(json.dumps(out))

def main():
    if len(sys.argv) == 3 and sys.argv[1] == "level":
        worker(int(sys.argv[2]))
        return
    levels = sorted({c["level"] for c in CASES})
    if len(sys.argv) > 1: levels = [int(x) for x in sys.argv[1:]]
    results = []
    for n in levels:
        env = dict(os.environ, QEMU_LEVEL=str(n - 1), PYTHONPATH=".")
        p = subprocess.run([sys.executable, __file__, "level", str(n)], env=env, stdout=subprocess.PIPE, check=True)
        results += json.loads(p.stdout)
    path = Path(__file__).resolve().parent / "movement/original-leader.json"
    if len(sys.argv) > 1 and path.exists():
        old = [r for r in json.loads(path.read_text()) if r["level"] not in levels]
        results = old + results
    order = {c["name"]: i for i, c in enumerate(CASES)}
    results.sort(key=lambda r: order[r["name"]])
    path.write_text(json.dumps(results))
    print(f"leader: {len(results)} cases written to {path}")

if __name__ == "__main__":
    main()
