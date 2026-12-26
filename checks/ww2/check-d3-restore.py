"""D3b step 3: the world restore after a savegame's reads under QEMU, 0x47fd40 then 0x47f900 (the load 0x47f640 calls
them at 0x47f801 / 0x47f806 when the save kind 0x575444 is not 0).

For each case the guest takes the probe image of one level (QEMU_LEVEL) after SETUP and sets the save kind to 1.
It applies the case's pokes and dumps the regions below. Then it calls 0x47fd40 and 0x47f900 and dumps the same
regions again. Nothing is stubbed beyond qemu_probe's own stand-ins.

Regions:
- the entity table;
- the cells;
- the shot table 0x5c4520;
- the passability bitmaps;
- the player blocks;
- the tile-class map 0x4eb070;
- the globals 0x47fd40 / 0x47f900 / 0x47b690 and the deletes read or write.

Cases:
- untouched levels (buildings, crossings, vehicles of every campaign);
- a scrambled level 13: shots, selection, cell heads, entity +0x82 / +0x86 / +0x56 bits 0–1 / cell links / list links;
- the first slot off the map (it heads the list with no test); a later slot off the map; a hidden slot;
- a type-0x18 unit and its type-0x13 unit; held and unheld type-0xb items (an unheld one is deleted and the walk
  ends);
- a hidden category-7 entity with slot 2047's type 0xb;
- network sessions (0x4b3038 = 1) with the slot bytes 0x8ea652 and dword 0x8d1da0, +0x56 cleared first;
- sprite option 1, owners 0x5a…, categories 4–7;
- the campaign boarding tables of 0x47b690 (faction dword 0x4b7a78, 0x4c617c[13 · P1 faction + mission]) with
  +0x56 bit 3.

Writes movement/d3-restore.bin (zlib-compressed dumps).
"""
import json, os, struct, subprocess, sys, tempfile, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

REGIONS = [(0x5c8d60, 0x140000), (0x72b190, 0x18000), (0x5c4520, 0x27d8), (0x8cdd00, 0x4020),
           (0x8ee0de, 0x6e2 * 13), (0x4eb070, 0x4000)]
GLOBALS = [(0x4c60fc, 4), (0x4c5e58, 4), (0x4c6178, 4), (0x4c6168, 4), (0x4cf954, 4), (0x5c6d10, 1),
           (0x8ee7ea, 4), (0x4b3034, 4), (0x4b3038, 4), (0x4b7a70, 4), (0x4b7a78, 4), (0x8d1da0, 4),
           (0x8ea652, 14 * 9), (0x4d0aec, 1), (0x575444, 4), (0x4c616c, 4), (0x4c6180, 4), (0x4c5e6c, 4),
           (0x4c5e7c, 4)]
ALL = REGIONS + GLOBALS

def ent(i, off): return 0x5c8d60 + 640 * i + off

def exe_table():
    exe = (installation("ww2") / "WARWIND2.EXE").read_bytes()
    pe = struct.unpack_from("<I", exe, 60)[0]
    table = pe + 24 + struct.unpack_from("<H", exe, pe + 20)[0]
    for i in range(struct.unpack_from("<H", exe, pe + 6)[0]):
        vsize, rva, size, offset = struct.unpack_from("<IIII", exe, table + 40 * i + 8)
        a = 0x4c617c - 0x400000
        if rva <= a < rva + size:
            return [struct.unpack_from("<i", exe, offset + a - rva + 4 * k)[0] for k in range(13 * 5)]

SCRIPT = exe_table()
def boarding(faction, value):
    """(P1 faction, mission) whose 0x4c617c entry is `value`, with the 0x4b7a78 faction."""
    for f in range(1, 5):
        for m in range(13):
            if SCRIPT[13 * f + m] == value:
                return [(0x8ee7ea, f, 4), (0x4b3034, m, 4), (0x4b7a78, faction, 4)]
    raise KeyError(value)

# Each case: level, name, and a function of the level's present slots giving (address, value, size) pokes.
def scrambled(ids):
    p = [(0x5c4520 + 4 * k, 0x5a5a5a5a, 4) for k in range(0x27d8 // 4)]
    p += [(0x4c5e58, ids[3], 4), (0x4c6178, ids[3], 4), (0x4c6168, 3, 4), (0x4c616c, 2, 4), (0x4cf954, 77, 4)]
    p += [(0x72b190 + 6 * c, 0x1234, 2) for c in (0, 129, 5000, 16383)]
    for i in ids[1:12]:
        p += [(ent(i, 0x82), 0x11111111, 4), (ent(i, 0x86), 0x22222222, 4), (ent(i, 0x1ee), 0x333, 4),
              (ent(i, 0x1f6), 0x444, 4), (ent(i, 0x92), 1999, 4), (ent(i, 0x96), 1998, 4)]
    p += [(ent(ids[0], 0x92), 1500, 4), (ent(ids[0], 0x96), 1501, 4)]      # the head keeps these
    p += [(ent(i, 0x56), 3, 4) for i in ids[12:16]]                         # bit 0 goes, bit 1 stays
    return p

def units(slot0, owner=3):
    """Slots 2000 (type 0x18) and 2001 (type 0x13), both category 1, the first pointing at the second."""
    return [(ent(2000, 0), 0x18, 4), (ent(2000, 4), 1, 4), (ent(2000, 0x4a), owner, 4), (ent(2000, 0x4e), 60, 2),
            (ent(2000, 0x50), 60, 2), (ent(2000, 0x1e8), 2001, 4),
            (ent(2001, 0), 0x13, 4), (ent(2001, 4), 1, 4), (ent(2001, 0x4a), 7, 4), (ent(2001, 0x4e), 62, 2),
            (ent(2001, 0x50), 60, 2)]

def item(slot, x, y, type=0xb, flags=0):
    return [(ent(slot, 0), type, 4), (ent(slot, 4), 7, 4), (ent(slot, 0x4e), x, 2), (ent(slot, 0x50), y, 2),
            (ent(slot, 0x56), flags, 4)]

def free(ids):
    return next(i for i in range(1, 2048) if i not in ids)

def network(ids):
    p = [(0x4b3038, 1, 4), (0x8d1da0, 1, 4)] + [(0x8ea652 + 14 * s, v, 1) for s, v in ((2, 1), (3, 0), (4, 1))]
    owners = [2, 3, 4, 9, 0, 1, 8]
    p += [(ent(i, 0x4a), owners[k % len(owners)], 4) for k, i in enumerate(ids[:20])]
    p += [(ent(i, 0x56), 0, 4) for i in ids[:20]]                           # bit 31 clear before the call
    return p

def sprites(ids):
    p = [(0x4d0aec, 1, 1), (ent(ids[0], 0x4a), 0x5a, 4), (ent(ids[1], 0x4a), 0x63, 4)]
    for k, (cat, typ) in enumerate([(6, 0x10), (6, 0x1c), (6, 0x1f), (6, 0x20), (6, 0x05), (4, 0), (5, 0), (8, 3)]):
        s = 1900 + k
        p += [(ent(s, 0), typ, 4), (ent(s, 4), cat, 4), (ent(s, 0x4e), 10 + 2 * k, 2), (ent(s, 0x50), 100, 2)]
    return p

def flag8(ids):
    return [(ent(i, 0x56), 8, 4) for i in ids[::2]]

CASES = [(n, f"L{n}", lambda ids: []) for n in (1, 4, 9, 13, 17, 21, 25, 30, 33, 38, 41, 45)] + [
    (13, "L13 scrambled", scrambled),
    (13, "L13 first slot off the map", lambda ids: [(ent(ids[0], 0x4e), 200, 2)]),
    (13, "L13 later slot off the map, hidden slot", lambda ids: [(ent(ids[2], 0x4e), 200, 2),
                                                                 (ent(ids[3], 0x56), 0x20, 4)]),
    (13, "L13 hidden off-map slot", lambda ids: [(ent(ids[4], 0x50), 300, 2), (ent(ids[4], 0x56), 0x20, 4)]),
    (13, "L13 type 0x18 hands its owner", lambda ids: units(ids)),
    (13, "L13 type 0x18 pointing at a non-0x13", lambda ids: units(ids) + [(ent(2001, 0), 0x12, 4)]),
    (13, "L13 held item", lambda ids: units(ids) + item(2002, 64, 64) + [(ent(2000, 0xbe), 2002, 4)]),
    (13, "L13 unheld item ends the walk", lambda ids: item(free(ids), 70, 70)),
    (13, "L13 hidden item, slot 2047 type 0xb", lambda ids: item(2004, 72, 72, type=5, flags=0x20)
         + [(ent(2047, 0), 0xb, 4)]),
    (13, "L13 hidden item, slot 2047 type 0", lambda ids: item(2004, 72, 72, type=5, flags=0x20)),
    (13, "L13 network session", network),
    (13, "L13 network session, 0x8d1da0 clear", lambda ids: network(ids) + [(0x8d1da0, 0, 4)]),
    (13, "L13 network session, local side 2", lambda ids: network(ids) + [(0x4b7a70, 2, 4)]),
    (13, "L13 sprites, option 1", sprites),
    (13, "L13 sprites, option 0", lambda ids: sprites(ids) + [(0x4d0aec, 0, 1)]),
    (10, "L10 boarding f1 table 9", lambda ids: boarding(1, 9) + flag8(ids)),
    (12, "L12 boarding f1 table 11", lambda ids: boarding(1, 11) + flag8(ids)),
    (24, "L24 boarding f2 table 23", lambda ids: boarding(2, 23) + flag8(ids)),
    (21, "L21 boarding f2 table 20", lambda ids: boarding(2, 20)),
    (22, "L22 boarding f2 table 21", lambda ids: boarding(2, 21)),
    (25, "L25 boarding f2 table 24", lambda ids: boarding(2, 24)),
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
    ids = sorted(i for i in q.present if 0 < i < 2048)
    def emit(tag, a, n): return f'mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n'
    out = []
    for lv, name, pokes in CASES:
        if lv != level: continue
        applied = [(0x575444, 1, 4)] + pokes(ids)
        body = ''
        for a, v, size in applied:
            body += {4: f'movl ${v & 0xffffffff},{a}\n', 2: f'movw ${v & 0xffff},{a}\n', 1: f'movb ${v & 0xff},{a}\n'}[size]
        body += ''.join(emit(k & 0xff, a, n) for k, (a, n) in enumerate(ALL))
        body += 'movl $0x47fd40,%eax\ncall *%eax\nmovl $0x47f900,%eax\ncall *%eax\n'
        body += ''.join(emit((0x80 + k) & 0xff, a, n) for k, (a, n) in enumerate(ALL))
        data = q.run(body, setup=True, timeout=900)
        dumps, pos = {}, 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from('<I', data, pos + 1)[0]
            dumps[tag] = data[pos + 5:pos + 5 + n]
            pos += 5 + n
        want = list(range(len(ALL))) + [0x80 + k for k in range(len(ALL))]
        assert sorted(dumps) == want, (name, sorted(dumps))
        changed = sum(1 for k in range(len(ALL)) for x, y in zip(dumps[k], dumps[0x80 + k]) if x != y)
        print(f"{name}: {changed} bytes changed", file=sys.stderr)
        out.append((dict(level=lv, name=name, pokes=applied),
                    [dumps[k] for k in range(len(ALL))], [dumps[0x80 + k] for k in range(len(ALL))]))
    import pickle
    Path(out_path).write_bytes(pickle.dumps(out))

def main():
    if len(sys.argv) == 4 and sys.argv[1] == "level":
        worker(int(sys.argv[2]), sys.argv[3])
        return
    import pickle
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
    # File: "D3R1", case count; per case: header JSON, then per region address, size, and the before / after dumps
    # as raw deflate streams.
    blob = bytearray(b"D3R1" + struct.pack("<I", len(results)))
    def deflate(b):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return c.compress(b) + c.flush()
    for header, pre, post in results:
        h = json.dumps(header).encode()
        blob += struct.pack("<I", len(h)) + h + struct.pack("<I", len(ALL))
        for (a, n), x, y in zip(ALL, pre, post):
            cx, cy = deflate(x), deflate(y)
            blob += struct.pack("<IIII", a, n, len(cx), len(cy)) + cx + cy
    path = Path(__file__).resolve().parent / "movement/d3-restore.bin"
    path.write_bytes(blob)
    print(f"d3-restore: {len(results)} cases, {len(blob)} bytes written to {path}")

if __name__ == "__main__":
    main()
