"""D4 part 2a: the Hall of Heroes setup under QEMU. Covers message 0x1402 of the Hall window procedure 0x45fec0
(0x460167…0x4604dd) and what it calls:
- 0x458f60 (resets);
- 0x4595c0 (the next level's cells and records into the shadow tables);
- 0x45a600 / 0x45a8c0 (the heroes on offer);
- 0x45afe0 (the roster, ported in D4 part 1);
- 0x459170 (the army that carries over).

For each case the guest takes the probe image of one level (QEMU_LEVEL) after SETUP and:
1. patches the drawing calls 0x44c380, 0x44a280, 0x44c260, 0x44c460 and 0x44c3d0 to `ret`;
2. replaces the text dialog 0x45b320 with a logger of dword 0x4c481c (to 0x206e00);
3. points the GetKeyState import (0x8f55cc) at a stub that returns 0;
4. applies the case's dword pokes;
5. dumps the state, calls 0x45fec0(0x1402) and dumps the state again.

LEVELS.DAT is served by file stand-ins: fopen 0x4839a0, fread 0x4a7d30, fseek 0x4a7e80 (SEEK_SET and SEEK_CUR),
0x4a7f20 and fclose 0x4a7cc0. The guest file is the archive's count and offset table with the entries the case
can reach (the campaign levels at missions m…m + 2, and level − 1 for save kind 3), with the offsets of those
entries rebased. 0x4595c0 only reads relative to an entry's offset, the next entry's offset and the count, so the
reads are those of the real file. Reports of 0x448680 are recorded (tag 0x70); none are expected.

The dumps cover:
- the entity table, the player blocks, the cells, the bitmaps, the roster and its cargo records;
- the Hall's globals and buffers;
- the dialog log;
- the globals the handler and its callees touch.

Writes movement/hall.bin (raw-deflate dumps).
"""
import json, os, struct, subprocess, sys, tempfile, zlib, pickle
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CORE = [(0x5c8d60, 0x140000), (0x8ee0de, 0x6e2 * 13), (0x72b190, 0x18000), (0x8cdd00, 0x4020),
        (0x8b0a30, 0xa00), (0x74d3e0, 0x1e00)]
HALL = [(0x4c4600, 0x300), (0x4c5560, 0xa0), (0x743900, 0x40), (0x743940, 0x3c00), (0x747540, 0x2000),
        (0x749540, 0x10), (0x749550, 0x284), (0x7497e0, 0x3c00), (0x74f1e0, 0x18000), (0x7671e0, 0x1420),
        (0x768600, 0x3c00), (0x76c200, 0x10), (0x76c210, 0x2000), (0x76e210, 0x1420), (0x76f630, 0x140000),
        (0x8af630, 0x1400), (0x8b1430, 0x2000), (0x8b3430, 0x2000), (0x8b5430, 0x4)]
GLOBALS = [(0x4c6d3c, 8), (0x4c6184, 4), (0x4b3034, 4), (0x575444, 4), (0x4b3040, 8), (0x4c5e9c, 1), (0x4c5ea4, 1),
           (0x4b7a70, 4), (0x4c60fc, 4), (0x4cf944, 4), (0x4c5e58, 4), (0x4c616c, 4), (0x4c6178, 4), (0x4c5e7c, 4),
           (0x206e00, 0x40)]
ALL = CORE + HALL + GLOBALS
FILEBASE = 0xa00000

def ent(i, off): return 0x5c8d60 + 640 * i + off
P1 = 0x8ee0de + 0x6e2
P2 = 0x8ee0de + 2 * 0x6e2

def base(level, kind=0, carried=0, extra=()):
    """P1's faction and the mission index that make `level` (1-based campaign level) the current one."""
    f, m = (level - 1) // 12 + 1, (level - 1) % 12
    return [(P1 + 0x2a, f, 4), (0x4b3034, m, 4), (0x575444, kind, 4), (0x4c5588, carried, 1)] + list(extra)

def unit(i, type, owner=1, cat=1, mode=0, cargo=(0, 0, 0)):
    p = [(ent(i, 0), type, 4), (ent(i, 4), cat, 4), (ent(i, 0x4a), owner, 4), (ent(i, 0x13a), mode, 4)]
    return p + [(ent(i, 0xba + 4 * s), c, 4) for s, c in enumerate(cargo)]

def item(i, kind, cat=7):
    return [(ent(i, 0), 0x13, 4), (ent(i, 4), cat, 4), (ent(i, 8), kind, 4), (ent(i, 0x62), 1, 4)]

def carried(k, value):
    """A record of 0x76e210 whose byte +0x17a is 1, with +0x280 = value."""
    return [(0x76e210 + 0x284 * k + 0x17a, 1, 1), (0x76e210 + 0x284 * k + 0x280, value, 4)]

ARMY = (unit(1980, 0x34, cargo=(1990, 1991, 1992)) + item(1990, 0x13) + item(1991, 0x05) + item(1992, 0x1c) +
        [(ent(1980, 0xc6), 0x1234, 4), (ent(1980, 0x5a), 0x20000, 4)] +
        unit(1981, 0x18, cargo=(1993, 0, 1994)) + [(ent(1981, 0x1e8), 1982, 4)] + item(1993, 0x20) + item(1994, 0x02) +
        unit(1982, 0x3a, cat=2) +
        unit(1983, 0x36, mode=6) +
        unit(1984, 0x36, cargo=(1995, 0, 1996)) + item(1995, 0x02) + item(1996, 0x14) + [(ent(1984, 0xc6), 0x55, 4)] +
        unit(1978, 0x34, mode=7) +
        unit(1985, 0x2e) + unit(1986, 0x0b) + unit(1987, 0x56) + unit(1988, 0x34, owner=2) + unit(1989, 0x36) +
        [(P1 + 0x37e, 1989, 4)] + unit(1979, 0x36, cargo=(1997, 1998, 0)) + item(1997, 0x05) + item(1998, 0x19))

CASES = [
    (1, "L1 mission 0", base(1, carried=0xc)),
    (2, "L2 mission 1, carried records", base(2) + carried(0, 0x1111) + carried(3, 0x2222) +
     [(0x76e210 + 0x284 * 5 + 0x17a, 2, 1)]),
    (5, "L5 branch 0 (+1, latch)", base(5)),
    (5, "L5 branch 5", base(5, extra=[(0x4b3040, 5, 1)])),
    (6, "L6 +1", base(6)),
    (8, "L8 dialog 0", base(8)),
    (9, "L9 +1", base(9)),
    (10, "L10 flag 0x400", base(10, extra=[(P1 + 0x32e, 0x400, 4)])),
    (10, "L10 no flag", base(10)),
    (19, "L19 byte 0x4c5e9c", base(19, extra=[(0x4c5e9c, 1, 1)])),
    (19, "L19 clear", base(19)),
    (20, "L20 dialog 6", base(20)),
    (21, "L21 +2", base(21)),
    (27, "L27 byte 0x4c5e9c", base(27, extra=[(0x4c5e9c, 1, 1)])),
    (27, "L27 clear (+1)", base(27)),
    (30, "L30 kills 1", base(30, extra=[(0x4c5ea4, 1, 1)])),
    (30, "L30 kills 0", base(30)),
    (34, "L34 dialog 0x12", base(34)),
    (39, "L39 dialog 9", base(39)),
    (40, "L40 bit 0x200 (+1)", base(40, extra=[(P1 + 0x32e, 0x200, 4)])),
    (40, "L40 no bit (+2)", base(40)),
    (42, "L42 branch 0x2a (+1, carried offer)", base(42, carried=0x43, extra=[(0x4b3040, 0x2a, 1)])),
    (42, "L42 other branch (+2)", base(42, carried=0x43)),
    (44, "L44 flag 0 (+1)", base(44)),
    (44, "L44 flag 1", base(44, extra=[(0x4b3044, 1, 1)])),
    (13, "L13 save kind 3", base(13, kind=3, extra=[(0x7671e0 + 0x40, 0x77, 4), (0x7497e0 + 0x10, 0x88, 4),
                                                       (0x4c4720 + 4, 1, 4), (0x747540 + 8, 1, 4), (0x8b1430 + 8, 9, 4),
                                                       (0x4c55a4, 2, 4), (0x4c5590, 5, 4)] + carried(1, 0x3333))),
    (13, "L13 save kind 1", base(13, kind=1, extra=[(0x7671e0 + 0x40, 0x77, 4), (0x7497e0 + 0x10, 0x88, 4)])),
    (3, "L3 mission 2 with 0x4c4838", base(3, extra=[(0x4c4838, 1, 1), (0x76e210 + 0x17a, 1, 1)])),
    (3, "L3 word 0x4c6184 set", base(3, extra=[(0x4c6184, 1, 4)])),
    (4, "L4 byte 0x4c4820 keeps 0x4c4700", base(4, extra=[(0x4c4820, 1, 1), (0x4c4700 + 8, 1, 4), (0x4c4708, 7, 4)])),
    (25, "L25 army", base(25, carried=0x31) + ARMY),
    (26, "L26 army at mission 1", base(26, carried=0x32) + ARMY + carried(2, 0x4444)),
    (37, "L37 mission 0", base(37, carried=0x42)),
    (48, "L48 mission 11", base(48, carried=0x45)),
    (12, "L12 mission 11", base(12, carried=0xd)),
    (23, "L23 mission 10", base(23, carried=0x20)),
    (2, "L2 local 2, faction 3: a placed hero struck out", base(2) + [(0x4b7a70, 2, 4), (P2 + 0x2a, 3, 4)]),
    (16, "L16 local 2, faction 4: no strike-out at count 4", base(16) + [(0x4b7a70, 2, 4), (P2 + 0x2a, 4, 4)]),
    (1, "L1 local 2: marker hero of another owner", base(1, carried=0xc) + [(0x4b7a70, 2, 4), (P2 + 0x2a, 1, 4)]),
]

def table(q, idx): return struct.unpack('<i', q.get(0x4c617c + 4 * idx, 4))[0]

def guest_file(q, pokes):
    """The count, the rebased offset table and the entries the case can reach."""
    get = {a: v for a, v, _ in pokes}
    f, m, kind = get[P1 + 0x2a], get[0x4b3034], get[0x575444]
    levels = [table(q, 13 * f + m + d) for d in range(3) if m + d <= 12]
    levels = [v for v in levels if v > 0] + ([table(q, 13 * f + m) - 1] if kind == 3 else [])
    a, b = min(levels), max(levels)
    arc = q.archive
    n = struct.unpack_from('<I', arc, 0)[0]
    offs = list(struct.unpack_from(f'<{n + 1}I', arc, 4))
    head = 4 + 4 * (n + 1)
    lo, hi = offs[a], offs[b + 1]
    new = [o - lo + head if a <= i <= b + 1 else 0 for i, o in enumerate(offs)]
    return struct.pack(f'<I{n + 1}I', n, *new) + arc[lo:hi]

def worker(level, out_path):
    import qemu_probe as q
    DUMP, STUBS, FILEPOS = 0x207000, 0x207100, 0x206ff0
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
    stubs = {}
    def stub(name, src):
        a = STUBS + 0x80 * len(stubs)
        code = q.assemble(src)
        assert len(code) <= 0x80
        q.put(a, code); stubs[name] = a
    stub('fopen', f'movl ${FILEBASE},{FILEPOS}\nmov $0x206f00,%eax\nret')
    stub('fread', f'''push %esi
push %edi
push %ecx
mov 16(%esp),%edi
mov 20(%esp),%eax
imul 24(%esp),%eax
mov %eax,%ecx
mov {FILEPOS},%esi
cld
rep movsb
mov %esi,{FILEPOS}
mov 24(%esp),%eax
pop %ecx
pop %edi
pop %esi
ret''')
    stub('fseek', f'''mov 8(%esp),%eax
cmpl $0,12(%esp)
jne 1f
add ${FILEBASE},%eax
mov %eax,{FILEPOS}
xor %eax,%eax
ret
1: addl %eax,{FILEPOS}
xor %eax,%eax
ret''')
    stub('err', f'''pushal
lea 32(%esp),%esi
mov $0x70,%al
mov $16,%ecx
mov ${DUMP},%edx
call *%edx
popal
ret''')
    stub('dialog', '''push %eax
push %ecx
mov 0x206e00,%eax
mov 0x4c481c,%ecx
mov %ecx,0x206e04(,%eax,4)
incl 0x206e00
pop %ecx
pop %eax
ret''')
    stub('keystate', 'xor %eax,%eax\nret $4')
    def emit(tag, a, n): return f'mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n'
    def poke(a, v, size):
        return {4: f'movl ${v & 0xffffffff},{a}\n', 2: f'movw ${v & 0xffff},{a}\n', 1: f'movb ${v & 0xff},{a}\n'}[size]
    def jmp(src, dst): return f'movb $0xe9,{src}\nmovl ${(dst - src - 5) & 0xffffffff},{src + 1}\n'
    patch = ''.join(f'movb $0xc3,{a}\n' for a in (0x44c380, 0x44a280, 0x44c260, 0x44c460, 0x44c3d0, 0x4a7f20, 0x4a7cc0))
    patch += jmp(0x4839a0, stubs['fopen']) + jmp(0x4a7d30, stubs['fread']) + jmp(0x4a7e80, stubs['fseek'])
    patch += jmp(0x448680, stubs['err']) + jmp(0x45b320, stubs['dialog'])
    patch += f'movl ${stubs["keystate"]},0x8f55cc\n'
    patch += 'movl $0x206e00,%edi\nxor %eax,%eax\nmov $16,%ecx\ncld\nrep stosl\n'
    original = bytes(q.memory)
    out = []
    for lv, name, pokes in CASES:
        if lv != level: continue
        blob = guest_file(q, pokes)
        q.memory[:] = original
        need = FILEBASE + len(blob) - q.base
        q.memory.extend(bytes(need - len(q.memory)))
        q.put(FILEBASE, blob)
        struct.pack_into('<II', q.memory, 20, q.base + len(q.memory), q.base + len(q.memory))
        body = patch + ''.join(poke(*p) for p in pokes)
        body += ''.join(emit(k, a, n) for k, (a, n) in enumerate(ALL))
        body += 'push $0\npush $0\npush $0\npush $0x1402\nmovl $0x45fec0,%eax\ncall *%eax\nadd $16,%esp\n'
        body += ''.join(emit(0x80 + k, a, n) for k, (a, n) in enumerate(ALL))
        data = q.run(body, setup=True, timeout=900)
        dumps, errors, pos = {}, [], 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from('<I', data, pos + 1)[0]
            if tag == 0x70: errors.append(data[pos + 5:pos + 5 + n].hex())
            else: dumps[tag] = data[pos + 5:pos + 5 + n]
            pos += 5 + n
        want = list(range(len(ALL))) + [0x80 + k for k in range(len(ALL))]
        assert sorted(dumps) == want, (name, sorted(dumps))
        assert not errors, (name, errors)
        changed_bytes = sum(1 for k in range(len(ALL)) for x, y in zip(dumps[k], dumps[0x80 + k]) if x != y)
        print(f"{name}: {changed_bytes} bytes changed", file=sys.stderr)
        out.append((dict(level=lv, name=name, pokes=[list(p) for p in pokes]),
                    [dumps[k] for k in range(len(ALL))], [dumps[0x80 + k] for k in range(len(ALL))]))
    Path(out_path).write_bytes(pickle.dumps(out))

def main():
    if len(sys.argv) == 4 and sys.argv[1] == "level":
        worker(int(sys.argv[2]), sys.argv[3])
        return
    levels = sorted({c[0] for c in CASES})
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        def run(n):
            path = os.path.join(tmp, f"{n}.pickle")
            env = dict(os.environ, QEMU_LEVEL=str(n - 1), PYTHONPATH=".")
            subprocess.run([sys.executable, __file__, "level", str(n), path], env=env, check=True)
            return pickle.loads(Path(path).read_bytes())
        with ThreadPoolExecutor(4) as pool:
            for r in pool.map(run, levels): results += r
    order = {c[1]: i for i, c in enumerate(CASES)}
    results.sort(key=lambda r: order[r[0]["name"]])
    blob = bytearray(b"HAL1" + struct.pack("<I", len(results)))
    def deflate(b):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return c.compress(b) + c.flush()
    for header, pre, post in results:
        h = json.dumps(header).encode()
        blob += struct.pack("<I", len(h)) + h + struct.pack("<I", len(ALL))
        for (a, n), x, y in zip(ALL, pre, post):
            cx, cy = deflate(x), deflate(y)
            blob += struct.pack("<IIII", a, n, len(cx), len(cy)) + cx + cy
    path = Path(__file__).resolve().parent / "movement/hall.bin"
    path.write_bytes(blob)
    print(f"hall: {len(results)} cases, {len(blob)} bytes written to {path}")

if __name__ == "__main__":
    main()
