"""D4: the campaign hero roster under QEMU. Covers 0x45afe0 (save, with mission 0's creation loop) and 0x45abe0
(restore), which the mission-start block 0x476358 calls.

For each case the guest takes the probe image of one level (QEMU_LEVEL) after SETUP and runs the case's steps:
- dword pokes;
- calls of 0x45afe0 / 0x45abe0.

It dumps these before the first step and after the last:
- the entity table, the player blocks, the cells and the passability bitmaps;
- the roster 0x8b0a30 and its cargo records 0x74d3e0;
- the globals the routines and their callees touch.

The probe has no player blocks from the level, so each case sets P1's faction (0x8ee7ea).

Cases:
- the 13 campaign levels with a side-1 hero, saving at mission 0, with the carried type 0x4c5588 set to the
  faction's first hero type;
- a cold carried type 0; mission 3, where nothing is created;
- the leader already set; faction 5;
- a hero carrying items (at mission 0, where the creation loop overwrites its slot, and at mission 2);
- save then restore with changed records;
- a restore from a crafted roster (cargo values, +0x102… stats, +0x14e bit 0, bytes +0x17c / +0x17d);
- a hero of another owner; a hero of category 2.

Writes movement/heroes.bin (raw-deflate dumps).
"""
import json, os, struct, subprocess, sys, tempfile, zlib, pickle
from pathlib import Path

REGIONS = [(0x5c8d60, 0x140000), (0x8ee0de, 0x6e2 * 13), (0x72b190, 0x18000), (0x8cdd00, 0x4020),
           (0x8b0a30, 0xa00), (0x74d3e0, 0x1e00)]
GLOBALS = [(0x4c5588, 1), (0x4b3034, 4), (0x4b7a70, 4), (0x4c60fc, 4), (0x4cf944, 4), (0x4c5e58, 4),
           (0x4c616c, 4), (0x4c6178, 4), (0x4c5e7c, 4), (0x8ee7ea, 4), (0x8eeb3e, 4)]
ALL = REGIONS + GLOBALS
SAVE, RESTORE = 0x45afe0, 0x45abe0
FIRST = {1: 0xc, 2: 0x1f, 3: 0x31, 4: 0x42, 5: 0}
HERO_LEVELS = {1: 1, 2: 1, 3: 1, 9: 1, 13: 2, 19: 2, 20: 2, 23: 2, 24: 2, 25: 3, 37: 4, 45: 4, 48: 4}

def ent(i, off): return 0x5c8d60 + 640 * i + off
def roster(k, off): return 0x8b0a30 + 640 * k + off
def cargo(k, s, off): return 0x74d3e0 + 0x780 * k + 0x280 * s + off

def base(faction, mission, carried, leader=0):
    return [(0x8ee7ea, faction, 4), (0x4b3034, mission, 4), (0x4c5588, carried, 1), (0x8eeb3e, leader, 4)]

def items(hero, slots):
    """Items in free slots 1990… carried by `hero` in cargo slots 0…: (type, quantity) each."""
    p = []
    for s, (t, q) in enumerate(slots):
        i = 1990 + s
        p += [(ent(i, 0), t, 4), (ent(i, 4), 7, 4), (ent(i, 0x62), q, 4), (ent(i, 0x56), 0x20, 4),
              (ent(hero, 0xba + 4 * s), i, 4)]
    return p

def changed(hero):
    """What a later mission's level might hold for the hero: other stats, a mode, flags."""
    return [(ent(hero, 0x102 + 4 * j), 0x100 + j, 4) for j in range(12)] + [
        (ent(hero, 0x13a), 3, 4), (ent(hero, 0x56), 0x11, 4), (ent(hero, 0xca), 7, 4), (ent(hero, 0xe6), 9, 4),
        (ent(hero, 0x14e), 1, 4), (ent(hero, 0x5a), 0x55, 4), (ent(hero, 0x1c), 0x66, 4), (ent(hero, 0x44), 0x77, 4)]

def crafted(k, type):
    p = [(roster(k, 0), type, 4), (roster(k, 0xba), 1, 4), (roster(k, 0xc2), 1, 4), (roster(k, 0x62), 0x1234, 4),
         (cargo(k, 0, 0), 0x13, 4), (cargo(k, 0, 0x62), 4, 4), (cargo(k, 2, 0), 0x15, 4), (cargo(k, 2, 0x62), 9, 4),
         (roster(k, 0x14e), 0x10000001, 4), (roster(k, 0x17c), 0x0504, 2)]
    p += [(roster(k, off), 0x40 + off, 4) for off in (0xe6, 0xee, 0xf2, 0xf6, 0xfa, 0xfe, 0x132, 0x136)]
    p += [(roster(k, 0x102 + 4 * j), 0x200 + j, 4) for j in range(12)]
    return p

CASES = []
for n, f in HERO_LEVELS.items():
    CASES.append((n, f"L{n} save at mission 0", [("poke", base(f, 0, FIRST[f] + 1)), ("call", SAVE)]))
CASES += [
    (1, "L1 cold carried type 0", [("poke", base(1, 0, 0)), ("call", SAVE)]),
    (1, "L1 carried type of the level's hero", [("poke", base(1, 0, 0xd)), ("call", SAVE)]),
    (13, "L13 mission 3 creates nothing", [("poke", base(2, 3, 0x20)), ("call", SAVE)]),
    (13, "L13 leader already set", [("poke", base(2, 0, 0x1f, leader=7)), ("call", SAVE)]),
    (13, "L13 faction 5", [("poke", base(5, 0, 0x1f)), ("call", SAVE)]),
    (48, "L48 four heroes, carried 0x43", [("poke", base(4, 0, 0x43)), ("call", SAVE)]),
    (25, "L25 hero with items", [("poke", base(3, 0, 0x32) + items(49, [(0x13, 3), (0x15, 1)])), ("call", SAVE)]),
    (25, "L25 hero with items, mission 2", [("poke", base(3, 2, 0x32) + items(49, [(0x13, 3), (0x15, 1), (0x14, 2)])), ("call", SAVE)]),
    (25, "L25 save, then restore", [("poke", base(3, 0, 0x32) + items(49, [(0x13, 3), (0x15, 1)])), ("call", SAVE),
                                   ("poke", changed(49) + [(0x4b3034, 1, 4)]), ("call", RESTORE)]),
    (48, "L48 save, then restore", [("poke", base(4, 0, 0x43)), ("call", SAVE),
                                   ("poke", changed(3) + changed(5) + [(0x4b3034, 4, 4)]), ("call", RESTORE)]),
    (13, "L13 restore from a crafted roster", [("poke", base(2, 2, 0x20) + crafted(0, 0x1f)), ("call", RESTORE)]),
    (13, "L13 restore: hero of another owner", [("poke", base(2, 2, 0x20) + crafted(0, 0x1f) + [(ent(1, 0x4a), 2, 4)]),
                                                ("call", RESTORE)]),
    (13, "L13 restore: hero of category 2", [("poke", base(2, 2, 0x20) + crafted(0, 0x1f) + [(ent(1, 4), 2, 4)]),
                                             ("call", RESTORE)]),
    (37, "L37 restore from a crafted roster", [("poke", base(4, 5, 0x43) + crafted(0, 0x42)), ("call", RESTORE)]),
]

def worker(level, out_path):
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
    def emit(tag, a, n): return f'mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n'
    def poke(a, v, size):
        return {4: f'movl ${v & 0xffffffff},{a}\n', 2: f'movw ${v & 0xffff},{a}\n', 1: f'movb ${v & 0xff},{a}\n'}[size]
    out = []
    for lv, name, steps in CASES:
        if lv != level: continue
        body = ''.join(emit(k, a, n) for k, (a, n) in enumerate(ALL))
        for kind, arg in steps:
            body += ''.join(poke(*p) for p in arg) if kind == "poke" else f'movl ${arg},%eax\ncall *%eax\n'
        body += ''.join(emit(0x80 + k, a, n) for k, (a, n) in enumerate(ALL))
        data = q.run(body, setup=True, timeout=900)
        dumps, pos = {}, 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from('<I', data, pos + 1)[0]
            dumps[tag] = data[pos + 5:pos + 5 + n]
            pos += 5 + n
        want = list(range(len(ALL))) + [0x80 + k for k in range(len(ALL))]
        assert sorted(dumps) == want, (name, sorted(dumps))
        changed_bytes = sum(1 for k in range(len(ALL)) for x, y in zip(dumps[k], dumps[0x80 + k]) if x != y)
        print(f"{name}: {changed_bytes} bytes changed", file=sys.stderr)
        js = [[k, [list(p) for p in a] if k == "poke" else a] for k, a in steps]
        out.append((dict(level=lv, name=name, steps=js),
                    [dumps[k] for k in range(len(ALL))], [dumps[0x80 + k] for k in range(len(ALL))]))
    Path(out_path).write_bytes(pickle.dumps(out))

def main():
    if len(sys.argv) == 4 and sys.argv[1] == "level":
        worker(int(sys.argv[2]), sys.argv[3])
        return
    levels = sorted({c[0] for c in CASES})
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        for n in levels:
            path = os.path.join(tmp, f"{n}.pickle")
            env = dict(os.environ, QEMU_LEVEL=str(n - 1), PYTHONPATH=".")
            subprocess.run([sys.executable, __file__, "level", str(n), path], env=env, check=True)
            results += pickle.loads(Path(path).read_bytes())
    order = {c[1]: i for i, c in enumerate(CASES)}
    results.sort(key=lambda r: order[r[0]["name"]])
    blob = bytearray(b"HER1" + struct.pack("<I", len(results)))
    def deflate(b):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return c.compress(b) + c.flush()
    for header, pre, post in results:
        h = json.dumps(header).encode()
        blob += struct.pack("<I", len(h)) + h + struct.pack("<I", len(ALL))
        for (a, n), x, y in zip(ALL, pre, post):
            cx, cy = deflate(x), deflate(y)
            blob += struct.pack("<IIII", a, n, len(cx), len(cy)) + cx + cy
    path = Path(__file__).resolve().parent / "movement/heroes.bin"
    path.write_bytes(blob)
    print(f"heroes: {len(results)} cases, {len(blob)} bytes written to {path}")

if __name__ == "__main__":
    main()
