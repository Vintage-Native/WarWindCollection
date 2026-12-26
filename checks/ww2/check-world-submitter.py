"""B5: original world entity submitter 0x477620, entered through the dispatcher 0x40d890.

Every occupant head word is cleared and the sight and detection memory 0x4df390..0x4e0b98 starts from a
seeded array. Each case resets and seeds entity records 60..86 (dword pokes), occupant heads, the sight grid,
detection bits, the status list 0x716098 and the globals 0x477620 reads, then calls
0x40d890(d[R+4], R, id, R+0x52). 0x46bbf0 (post-dispatch update) is stubbed.
Hooks log the return address and arguments:
  0x47dab0  tag 0xfd, return + 11 dwords
  0x47dc00  tag 0xfa, return + 9 dwords
  0x448680  tag 0xf9, return + 2 dwords
After the call tag 0xee and the dwords +8, +0xea, +0x21d, +0x56, +0x9a of every seeded entity of the case.
Writes movement/original-world-submitter.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def stub(address, target):
    q.put(address, b'\xe9' + struct.pack('<i', target - address - 5))
def logger(at, tag, nbytes):
    q.put(at, bytes.fromhex(f"56 b0{tag:02x} e6e9 8d742404 b9") + struct.pack('<I', nbytes) + bytes.fromhex("ac e6e9 e2fb 5e c3"))
logger(0x205000, 0xfd, 48); stub(0x47dab0, 0x205000)
logger(0x205040, 0xfa, 40); stub(0x47dc00, 0x205040)
logger(0x205080, 0xf9, 12); stub(0x448680, 0x205080)
q.put(0x46bbf0, b'\xc3')
for cell in range(128 * 128):
    q.put(0x72b190 + 6 * cell, b'\0\0')

def rd(a, n=4):
    return int.from_bytes(q.get(a, n), 'little', signed=True)

rng = random.Random(5)
VIS_WORDS = 0x602
initial_vis = [0xffffffff] * VIS_WORDS
for i in range(0x80, 0xe2):           # high-ground mask: random but fixed
    initial_vis[i] = rng.getrandbits(32)
q.put(0x4df390, b''.join(struct.pack('<I', v) for v in initial_vis))

unit_types = [t for t in range(0x60) if rd(0x4bc4d4 + 184 * t) and t not in (0x3d,)]
leader_types = [0xf, 0x11, 0x13, 0x15, 0x17, 0x22, 0x24, 0x26, 0x28, 0x2a, 0x35, 0x37, 0x39, 0x47, 0x49, 0x4b, 0x4d]
flash_types = [t for t in unit_types if rd(0x4bc548 + 184 * t) == 8]
building_types = list(range(0, 45))

def bits(choices, p=0.3):
    v = 0
    for b in choices:
        if rng.random() < p: v |= b
    return v

class Case:
    def __init__(self):
        self.pokes = []     # (address, size, value)
        self.status = []    # (entity, kind, timer)
        self.ids = []
    def poke(self, a, size, v): self.pokes.append((a, size, v & ((1 << (8 * size)) - 1)))
    def field(self, e, off, size, v): self.poke(0x5c8d60 + 640 * e + off, size, v)
    def occ(self, x, y, e): self.poke(0x72b190 + 6 * (y * 128 + x), 2, e)
    def fresh(self, e):
        for off in range(0, 640, 4): self.field(e, off, 4, 0)
        self.ids.append(e)

def seed_sight(c, cx, cy, mode):
    """Sight grid around coarse cell (cx, cy): 0 all visible, 1 all hidden, 2 random."""
    for row in range(64):
        for half in range(2):
            v = 0 if mode == 0 else 0xffffffff if mode == 1 else rng.getrandbits(32)
            if mode == 2 and abs(row - cy) > 3: v = 0xffffffff
            c.poke(0x4df390 + 4 * (2 * row + half), 4, v)

def seed_detection(c):
    for level in range(1, 6):
        for w in range(32 * 4):  # side 0 only, the local side 1 − 1 for most cases
            pass
    # Only side 0 matters for local player 1; randomise a band of words per level.
    for level in range(1, 6):
        base = 0x4df390 + 4 * (0xe2 + (5 * 0 + level) * 32)
        for w in range(32):
            v = 0xffffffff if rng.random() < 0.6 else rng.getrandbits(32)
            c.poke(base + 4 * w, 4, v)

def globals_(c, camx, camy, ent):
    c.poke(0x743314, 4, camx); c.poke(0x743318, 4, camy)
    c.poke(0x4b7a70, 4, rng.choice([1, 1, 1, 2, 0]))
    c.poke(0x4c5e90, 4, ent if rng.random() < 0.3 else 0)
    c.poke(0x4c5e94, 4, rng.randrange(0, 8))
    c.poke(0x4bbd74, 4, rng.choice([0, 1, 1]))
    c.poke(0x4dc8ec, 1, rng.choice(list(range(15)) + [0xff]))
    c.poke(0x4c5fb0, 1, rng.choice([0, 0, 1]))
    c.poke(0x4d0aec, 1, rng.choice([0, 1]))

def unit(c, e, cat, x, y):
    c.fresh(e)
    if cat == 1:
        t = rng.choice(unit_types + leader_types + flash_types + [8, 8, 0x42, 0x55, 0x1a])
    else:
        t = rng.choice([0x19, 0x1b, 0x2c, 0x2e, 0x30, 0x3a, 0x3a, 0x3b, 0x3c, 0x4e, 0x50, 0x51, 0x52, 0x1a, 0x2b])
    hpmax = rd(0x4bc4d4 + 184 * t)
    c.field(e, 0, 4, t); c.field(e, 4, 4, cat)
    c.field(e, 8, 4, rng.randrange(0, 13))
    c.field(e, 0xc, 1, rng.choice([0, 0, 1, 2, 3]))
    k = rng.choice([0] * 6 + list(range(1, 14)))
    c.field(e, 0x10, 4, k)
    c.field(e, 0x14, 4, rng.choice([0, (x + rng.randrange(-2, 3)) * 1000 + y + rng.randrange(-2, 3)]))
    c.field(e, 0x48, 2, bits([1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x400, 0x800], 0.12))
    c.field(e, 0x4a, 4, rng.choice([1, 1, 2, 2, 3, 9, 0]))
    c.field(e, 0x4e, 2, x); c.field(e, 0x50, 2, y)
    c.field(e, 0x52, 4, 0x80010100 + t)
    c.field(e, 0x56, 4, bits([1, 2, 0x10, 0x40, 0x800, 0x2000, 0x200000, 0x40000000], 0.2))
    c.field(e, 0x5a, 4, bits([1, 2], 0.4))
    c.field(e, 0x62, 4, rng.randrange(1, 60))
    c.field(e, 0xca, 4, rng.choice([0, 1, hpmax // 2, hpmax, rng.randrange(0, hpmax + 1)]) if cat == 2 else rng.randrange(1, hpmax + 1))
    c.field(e, 0xd6, 4, rng.choice([0, 0, 1]))
    c.field(e, 0xea, 4, rng.randrange(0, 8))
    c.field(e, 0x126, 4, rng.choice([0, 0, 1, 2, 3, 4, 5, -1]))
    c.field(e, 0x13a, 4, rng.choice([0, 0, 1, 1, 2, 6, 6, 7, 0x66, 0x43, 0xab, 0xae, 3, 0x22]))
    c.field(e, 0x142, 4, y + rng.randrange(-3, 4)); c.field(e, 0x146, 4, x + rng.randrange(-3, 4))
    c.field(e, 0x14e, 4, bits([1, 4, 0x200, 0x400, 0x800, 0x2000, 0x40000, 0x1000000, 0x10000000], 0.1))
    c.field(e, 0x17c, 1, rng.randrange(0, 6))
    for off in range(0x20e, 0x214): c.field(e, off, 1, rng.choice([0, 0, 1, 2]))
    c.field(e, 0x214, 1, rng.choice([0, 1]))
    c.field(e, 0x21d, 4, rng.choice([0, rng.randrange(0, 100000), 40202, rng.randrange(-50000, 50000)]))
    c.field(e, 0x34, 4, rng.randrange(1, 8)); c.field(e, 0x38, 4, rng.randrange(0, 2))
    c.occ(x, y, e)
    if rng.random() < 0.3:
        c.status.append((e, rng.choice([2, 0x11, 0, 3]), rng.randrange(0, 300)))
    return t

def building(c, e, x, y, t=None):
    c.fresh(e)
    t = rng.choice(building_types) if t is None else t
    d = 0x4ca5c8 + 110 * t
    w, h, hp = rd(d + 0x10), rd(d + 0xc), rd(d + 4)
    c.field(e, 0, 4, t); c.field(e, 4, 4, 3)
    c.field(e, 0x4a, 4, rng.choice([1, 2, 0]))
    c.field(e, 0x4e, 2, x); c.field(e, 0x50, 2, y)
    c.field(e, 0x52, 4, 0x80030000 + t)
    c.field(e, 0x56, 4, bits([1], 0.3))
    c.field(e, 0xca, 4, rng.choice([0, hp // 2, hp // 2 + 1, hp]))
    c.field(e, 0x14e, 4, bits([0x10000000], 0.3))
    c.field(e, 0x10, 4, rng.choice([0, 0, 2, 6, 10]))
    c.field(e, 0x48, 2, bits([1, 2, 4], 0.15))
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            c.occ(xx, yy, e)
    return t, w, h

cases = []
def make(kind, i):
    c = Case(); e0 = 60 + (i * 4) % 24
    x, y = rng.randrange(4, 120), rng.randrange(4, 120)
    camx = x - rng.choice([12, 12, 0, 24, 26, -1, 2]); camy = y - rng.choice([10, 10, 0, 20, 22, -1, 1])
    globals_(c, camx, camy, e0)
    seed_sight(c, x // 2, y // 2, rng.choice([0, 0, 1, 2, 2]))
    seed_detection(c)
    if kind in (1, 2):
        unit(c, e0, kind, x, y)
        if kind == 1 and rng.random() < 0.4:
            # Corpse layering and the type-8 flag test: a bridge / crossing / building under the unit.
            under = rng.choice([3, 4, 5])
            c.fresh(e0 + 1)
            c.field(e0 + 1, 0, 4, 9 if under == 3 else 1); c.field(e0 + 1, 4, 4, under)
            c.field(e0 + 1, 0x4e, 2, x); c.field(e0 + 1, 0x50, 2, y)
            c.field(e0, 0x1ee, 4, e0 + 1)
    elif kind == 3:
        t, w, h = building(c, e0, x, y)
        d = 0x4ca5c8 + 110 * t
        doorx, doory = x + rd(d + 8, 2), y + rd(d + 0xa, 2)
        r = rng.random()
        if r < 0.5:
            # A unit or vehicle at the door or inside (chain: unit, then the building at that cell).
            ux, uy = (doorx, doory) if rng.random() < 0.5 else (x + rng.randrange(1, max(2, w - 1)), y + rng.randrange(1, max(2, h - 1)))
            u = e0 + 1
            unit(c, u, rng.choice([1, 2]), ux, uy)
            c.field(u, 0x1ee, 4, e0 if x <= ux < x + w and y <= uy < y + h else 0)
    else:
        c.fresh(e0)
        t = rng.choice([0x1f, 0x20, 0x1d, 5, 1]) if kind == 6 else rng.randrange(0, 12)
        c.field(e0, 0, 4, t); c.field(e0, 4, 4, kind)
        c.field(e0, 8, 4, rng.randrange(0, 6))
        c.field(e0, 0x10, 4, rng.choice([0, 0] + list(range(1, 14))))
        c.field(e0, 0x14, 4, rng.choice([0, x * 1000 + y]))
        c.field(e0, 0x48, 2, bits([1, 2], 0.2))
        c.field(e0, 0x4a, 4, rng.choice([1, 2, 0]))
        c.field(e0, 0x4e, 2, x); c.field(e0, 0x50, 2, y)
        c.field(e0, 0x52, 4, 0x80080006 if kind == 6 else 0x80010200 + kind)
        c.field(e0, 0x56, 4, bits([0x20, 0x40000000], 0.3))
        c.field(e0, 0x62, 4, rng.randrange(1, 40))
        c.field(e0, 0x13a, 4, rng.choice([0, 1]))
        c.occ(x, y, e0)
        if rng.random() < 0.3: c.status.append((e0, 2, rng.randrange(0, 200)))
    return c, e0

def focus(kind, i):
    """In-window, in-sight cases aimed at the muzzle flashes, bars, stealth modes and hover."""
    c = Case(); e0 = 60 + (i * 4) % 24
    x, y = rng.randrange(14, 110), rng.randrange(12, 110)
    globals_(c, x - 12, y - 10, e0)
    c.poke(0x4bbd74, 4, 1)
    seed_sight(c, x // 2, y // 2, 0)
    seed_detection(c)
    if kind == 3:
        t, w, h = building(c, e0, x, y, rng.choice([1, 2, 4, 5, 6, 7, 8, 11, 12, 14, 16, 17, 18, 22, 37]))
        c.field(e0, 0xca, 4, rd(0x4ca5c8 + 110 * t + 4))
        c.poke(0x4c5fb0, 1, 0)
        if rng.random() < 0.3:
            # Mode-4 detection inside the footprint blocks the roof.
            c.poke(0x4df390 + 4 * (0xe2 + 5 * 32 + 2 * ((y + 1) // 2) + (x + 1) // 64), 4, 0)
        return c, e0
    unit(c, e0, kind, x, y)
    c.field(e0, 0x13a, 4, rng.choice([1, 1, 1, 0, 2]))
    c.field(e0, 0x14e, 4, rng.choice([0, 0, 0, 0x800, 0x40000]))
    c.field(e0, 0x56, 4, rng.choice([0x10, 0x10, 0x11, 0, 0x200000, 1]))
    c.field(e0, 0x5a, 4, rng.choice([2, 2, 0, 1]))
    c.field(e0, 8, 4, rng.randrange(0, 5))
    c.field(e0, 0x4a, 4, rng.choice([1, 2, 2]))
    if kind == 1:
        t = rng.choice([0xc, 0x25, 0x26, 0xc, 0x10, 0x1f, 0x22])
        c.field(e0, 0, 4, t)
        c.field(e0, 0xca, 4, rng.randrange(1, rd(0x4bc4d4 + 184 * t) + 1))
        c.field(e0, 0x126, 4, rng.choice([0, 1, 2, 3, 4, 5]))
        if rng.random() < 0.5: c.status.append((e0, rng.choice([2, 0x11]), rng.randrange(0, 300)))
    else:
        t = rng.choice([0x3a, 0x3a, 0x1b, 0x2c, 0x52])
        c.field(e0, 0, 4, t)
        c.field(e0, 0xca, 4, rng.randrange(1, rd(0x4bc4d4 + 184 * t) + 1))
        if rng.random() < 0.3:
            c.field(e0, 0x13a, 4, 0); c.field(e0, 0x56, 4, 0x200000); c.field(e0, 0xd6, 4, 0)
    return c, e0

kinds = [1] * 160 + [2] * 90 + [3] * 90 + [4] * 15 + [5] * 15 + [6] * 25 + [7] * 30 + [8] * 15
for i, kind in enumerate(kinds):
    c, e = make(kind, i)
    cases.append(dict(entity=e, ids=c.ids, pokes=c.pokes, status=c.status))
for i, kind in enumerate([1] * 100 + [2] * 80 + [3] * 60):
    c, e = focus(kind, i)
    cases.append(dict(entity=e, ids=c.ids, pokes=c.pokes, status=c.status))

def body(case):
    s = ''
    for a, size, v in case['pokes']:
        s += {1: f'movb ${v},{a}\n', 2: f'movw ${v},{a}\n', 4: f'movl ${v},{a}\n'}[size]
    s += f"movl ${len(case['status'])},0x4b7df0\n"
    for k, (e, kind, timer) in enumerate(case['status']):
        a = 0x716098 + 24 * k
        s += f'movl ${e},{a}\nmovl ${timer},{a+8}\nmovl ${timer},{a+12}\nmovl ${kind},{a+16}\n'
    e = case['entity']; rec = 0x5c8d60 + 640 * e
    s += f'pushl ${rec+0x52}\npushl ${e}\npushl ${rec}\npushl {rec+4}\nmovl $0x40d890,%eax\ncall *%eax\naddl $16,%esp\n'
    s += 'movb $0xee,%al\noutb %al,$0xe9\n'
    for i in case['ids']:
        for off in (8, 0xea, 0x21d, 0x56, 0x9a):
            a = 0x5c8d60 + 640 * i + off
            s += f'movl {a},%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'
    return s

BATCH = 40
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    data = q.run(''.join(body(c) for c in batch), setup=False, timeout=60)
    pos = 0
    for c in batch:
        calls = []
        while data[pos] != 0xee:
            tag = data[pos]
            n = {0xfd: 12, 0xfa: 10, 0xf9: 3}[tag]
            vals = list(struct.unpack_from(f'<{n}i', data, pos + 1)); pos += 1 + 4 * n
            kind = {0xfd: 'sprite', 0xfa: 'overlay', 0xf9: 'error'}[tag]
            args = vals[1:-1] if tag != 0xf9 else vals[1:2]
            calls.append([kind, vals[0] & 0xffffffff, args])
        pos += 1
        fields = []
        for i in c['ids']:
            fields.append(list(struct.unpack_from('<5i', data, pos))); pos += 20
        c['calls'] = calls; c['fields'] = fields
    assert pos == len(data), (pos, len(data))
out = dict(visibility=initial_vis, cases=cases)
Path(__file__).with_name('movement').joinpath('original-world-submitter.json').write_text(json.dumps(out, separators=(',', ':')) + '\n')
print('Captured', len(cases), 'cases,', sum(len(c['calls']) for c in cases), 'queue calls',
      sum(1 for c in cases for k in c['calls'] if k[0] == 'overlay'), 'overlays',
      sum(1 for c in cases for k in c['calls'] if k[0] == 'error'), 'errors')
