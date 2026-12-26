"""C8 under QEMU (archive entry 12, local side 1): the world queue's sprite picks in live play.

Writes movement/original-c8.json.

Sections:
- flush  The real queue: 0x47d9f0(0x400, 0x7d0, 0x743390) resets it, packets go in through the real 0x47dab0 /
         0x47dc00, 0x47daa0(0x479b70) selects the consumer and 0x47da40(0x743390) flushes it; the read bank 0x4c6750
         starts at 0 or 1 over a cleared table. 0x448df0 returns a header whose frame count is 0x7fff; the
         consumer's drawing calls return at once. The case records both 10240-byte banks and 0x4c6750.
- picks  After a flush, the frame start 0x46ccd0 cut off at 0x46ccfb (the clear and the bank toggle only), then
         0x479820(x, y, 1) over a grid that runs past the view to the right and below; also with no flush at all
         (a cleared table, both banks).
- world  One world update 0x40cca0 (rand 0x4a7970 returns 99) with the queue inserts logged in order: 0x47dab0
         (tag 0xfd: return address and its 11 arguments) and 0x47dc00 (tag 0xfb: return address and 9). Cameras
         and options vary; synthetic category-6 objects of types 0x10 / 0x11 (timer +0x10, target +0x14, owner,
         P(local) + 0x32e bit 0x8000000) go in front of the live list; every third case adds category-8 effects with
         and without +0x52, a carried item (+0x56 bit 0x20) and a unit in mode 0xad. The local side is 1 or 2; the sight grid is
         the real one or cleared, and the sight and detection memory 0x4df390 (0x602 words) is dumped first.
"""
import json, random, struct
from pathlib import Path
import os
os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

E = lambda e: 0x5c8d60 + 640 * e
P = lambda side: 0x8ee0de + 1762 * side
TABLE, BANK, Q = 0x4dc8f8, 0x4c6750, 0x743390
FAKE = 0x207000
rng = random.Random(0xc8)

def orig(va, n):
    off = q.file_offset(va - 0x400000)
    return q.exe[off:off + n]
def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a, n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def call(addr, *args):
    s = ''.join(f'push ${a & 0xffffffff}\n' for a in reversed(args))
    return s + f'mov ${addr},%eax\ncall *%eax\nadd ${4 * len(args)},%esp\n'
def mark(tag): return f'mov ${tag},%al\noutb %al,$0xe9\n'
CLEAR = f'mov ${TABLE},%edi\nxor %eax,%eax\nmov $0xa00,%ecx\nrep stosl\n'
FLIP = call(0x46ccd0)

# The frame start returns after its clear and bank toggle (as check-sprite-hits.py does).
q.put(0x46ccfb, bytes.fromhex("5d 5f 5e 5b 83 c4 64 c3"))
present = sorted(q.present)
def field(e, o):
    return struct.unpack('<i', q.get(E(e) + o, 4))[0]
cats = {e: field(e, 4) for e in present}
mobile = [e for e in present if cats[e] in (1, 2, 3)]
others = [e for e in present if cats[e] not in (1, 2, 3)]

# The game's allocator 0x4488d0 (0x47d9f0's pools) served from a zeroed bump region (as check-gather-loop.py).
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))

def flush_setup():
    # The real queue writers, a header for 0x448df0, and returning drawing calls.
    q.put(0x47dab0, orig(0x47dab0, 16))
    q.put(0x47dc00, orig(0x47dc00, 16))
    q.put(FAKE, bytes(0x18) + struct.pack('<H', 0x7fff) + bytes(6))
    # The queue's layer heads (+0xc, 0x400 × 8 bytes) and record pool (+0x10, 0x7d0 × 36 bytes), which the game
    # allocates at start-up.
    q.put(Q + 0xc, struct.pack('<II', 0x300000, 0x310000))
    q.put(0x448df0, q.assemble(f'mov ${FAKE},%eax\nret'))
    for a in (0x449f90, 0x44be50, 0x44d1b0, 0x44d310, 0x44d3b0, 0x44d500, 0x44d570, 0x4a9170):
        q.put(a, b'\xc3')

def rand_packet():
    if rng.random() < 0.1:
        return dict(kind='overlay', args=[rng.randrange(-50, 700), rng.randrange(-50, 500), rng.randrange(1, 30),
                                          rng.randrange(1, 60), rng.randrange(256), rng.randrange(0, 60),
                                          rng.choice([0, 1]), rng.randrange(0, 0x400)])
    k = rng.random()
    entity = (rng.choice(mobile) if k < 0.75 else rng.choice(others) if k < 0.85 and others else
              0 if k < 0.92 else 0x10000 + rng.choice(mobile))
    flags = 0
    for bit in (1, 2, 4, 8, 0x40, 0x100, 0x200):
        if rng.random() < 0.15: flags |= bit
    if rng.random() < 0.1: flags |= 0x10 | (0x20 if rng.random() < 0.5 else 0)
    cat = rng.choice([cats.get(entity & 0xffff, 1)] * 6 + [0, 0x10000, 1, 2, 3, 6])
    x = rng.choice([rng.randrange(-300, 900), rng.randrange(-300, 900), rng.randrange(-300, 900), 32760, -32760])
    y = rng.choice([rng.randrange(-200, 700), rng.randrange(-200, 700), rng.randrange(-200, 700), 32755, -32760])
    layer = rng.choice([rng.randrange(0, 0x400), rng.randrange(590, 660), -1, 600, 650, 0x3ff, 0])
    return dict(kind='sprite', args=[0x80010003, rng.randrange(0, 4), x, y, flags, layer, entity, cat,
                                     rng.randrange(0, 16384), rng.randrange(0, 9)])

def queue_code(packets, bank):
    s = store(BANK, bank) + CLEAR + call(0x47d9f0, 0x400, 0x7d0, Q)
    for p in packets:
        if p['kind'] == 'sprite': s += call(0x47dab0, *p['args'], Q)
        else: s += call(0x47dc00, *p['args'], Q)
    return s + call(0x47daa0, 0x479b70) + call(0x47da40, Q)

def rows(data):
    return [[i, *r] for i, r in enumerate(struct.iter_unpack('<5i', data)) if any(r)]

result = {}
flush_setup()

# ---- flush ----
cases = []
for i in range(48):
    n = rng.choice([1, 3, 8, 20, 40, 60, 90])
    pk = [rand_packet() for _ in range(n)]
    if i % 6 == 0:  # many packets at one bucket: collisions, including slot zero
        base = rng.choice(mobile)
        pk += [dict(kind='sprite', args=[0x80010003, 0, -139 + 24 * rng.randrange(3), -63, 0, 600, rng.choice(mobile),
                                         1, 0, 1]) for _ in range(rng.randrange(10, 40))]
    cases.append(dict(bank=i % 2, packets=pk))
for start in range(0, len(cases), 8):
    chunk = cases[start:start + 8]
    body = ''.join(queue_code(c['packets'], c['bank']) + dump(TABLE, 10240) + dump(BANK, 4) for c in chunk)
    data = q.run(body, setup=True, timeout=600)
    pos = 0
    for c in chunk:
        stream = data[pos:]
        # 0x448680 reports (tag 0xf9) never happen here: the header allows every frame and layers stay below 0x400.
        c['entries'] = rows(stream[:10240]); c['after'] = struct.unpack_from('<i', stream, 10240)[0]
        pos += 10244
    assert pos == len(data), (pos, len(data))
print('flush', len(cases), 'cases ok', flush=True)
result['flush'] = cases

# ---- picks ----
points = sorted({(x, y) for x in range(-16, 900, 31) for y in range(-10, 700, 23)}
                | {(8, 25), (7, 25), (8, 24), (639, 479), (640, 480), (644, 37), (20, 520), (728, 385), (775, 408),
                   (740, 400), (344, 769), (391, 792)})
q.put(0x206000, b''.join(struct.pack('<hh', *p) for p in points))
PICK = f'''movl $0x206000,%esi
movl ${len(points)},%edi
2: pushl $1
movswl 2(%esi),%eax
pushl %eax
movswl (%esi),%eax
pushl %eax
movl $0x479820,%eax
call *%eax
addl $12,%esp
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
addl $4,%esi
decl %edi
jnz 2b
'''
pick_cases = []
for i in range(16):
    full = i % 4 != 0
    c = dict(full=full, bank=(i // 2) % 2, camera=[rng.randrange(0, 80), rng.randrange(0, 70)],
             packets=[rand_packet() for _ in range(rng.choice([20, 60, 120]))] if full else [])
    for p in c['packets']:
        if p['kind'] == 'sprite' and rng.random() < 0.7:   # coordinates a drawn sprite can have
            p['args'][2] = rng.randrange(-160, 760); p['args'][3] = rng.randrange(-100, 560)
    pick_cases.append(c)
for c in pick_cases:
    body = store(0x743314, c['camera'][0]) + store(0x743318, c['camera'][1])
    body += queue_code(c['packets'], c['bank']) if c['full'] else store(BANK, c['bank']) + CLEAR
    body += FLIP + dump(BANK, 4) + PICK
    data = q.run(body, setup=True, timeout=600)
    c['after'] = struct.unpack_from('<i', data, 0)[0]
    c['hits'] = list(struct.unpack_from(f'<{len(points)}H', data, 4))
    assert 4 + 2 * len(points) == len(data)
print('picks', len(pick_cases), 'cases ok', flush=True)
result['points'] = points
result['picks'] = pick_cases

# ---- world ----
# Logged queue inserts, rand 99, no allocation trouble (as check-gather-loop.py).
q.put(0x200300, q.assemble('push %esi\nmov $0xfd,%al\noutb %al,$0xe9\nlea 4(%esp),%esi\nmov $48,%ecx\n'
                           '1: lodsb\noutb %al,$0xe9\nloop 1b\npop %esi\nret'))
q.put(0x47dab0, bytes.fromhex('e9') + struct.pack('<i', 0x200300 - (0x47dab0 + 5)))
q.put(0x200380, q.assemble('push %esi\nmov $0xfb,%al\noutb %al,$0xe9\nlea 4(%esp),%esi\nmov $40,%ecx\n'
                           '1: lodsb\noutb %al,$0xe9\nloop 1b\npop %esi\nret'))
q.put(0x47dc00, bytes.fromhex('e9') + struct.pack('<i', 0x200380 - (0x47dc00 + 5)))
q.put(0x4a7970, bytes.fromhex('b863000000c3'))
free = [e for e in range(1, 0x800) if e not in q.present][:62]  # 60 for timed objects, the last 2 for effects
# The minimap queue 0x5c44d0 (0x478a80's markers) gets pools and the reset 0x46d283 gives it, so its inserts do not
# report "TOO HIGH OF A PRIORITY" (0x47dbb2) as an unreset queue does.
q.put(0x5c44d0 + 0xc, struct.pack('<II', 0x330000, 0x331000))
MINIMAP_RESET = call(0x47d9f0, 5, 0x5dc, 0x5c44d0)
world_cases = []
for i in range(30):
    lead = rng.choice([e for e in mobile if field(e, 0x4a) == 2] if i % 2 else mobile)  # side 2 draws its own
    lx, ly = field(lead, 0x4e) & 0xffff, field(lead, 0x4e) >> 16
    cam = [max(0, min(103, lx - rng.randrange(2, 24))), max(0, min(107, ly - rng.randrange(2, 20)))]
    if i % 5 == 4: cam = [rng.randrange(0, 100), rng.randrange(0, 100)]
    objs = []
    for k in range(rng.choice([0, 2, 4, 6])):
        e = free[(6 * i + k) % 60]
        ox = cam[0] + rng.choice([rng.randrange(-2, 27), 0, 24, 25, -1])
        oy = cam[1] + rng.choice([rng.randrange(-2, 23), 0, 20, 21, -1])
        x, y = max(0, min(127, ox)), max(0, min(127, oy))
        # 0x40ccfa adds one to +0x10 first and clears it at 5, 9 or 13: timers 5–7 and 9–11 draw.
        objs.append(dict(id=e, fields=[[0, rng.choice([0x10, 0x11])], [4, 6], [0x4e, x | (y << 16)],
                                       [0x10, rng.choice([5, 6, 7, 9, 10, 11, 5, 9, 0, 4, 8, 12, 13, rng.randrange(1, 15)])],
                                       [0x14, rng.choice([0, 0, 1000 * rng.randrange(0, 128) + rng.randrange(0, 128)])],
                                       [0x4a, rng.choice([1, 2, 3, 0, 3, 0])]]))
    pokes = []
    if i % 3 == 1:  # the other gates: an effect with and without +0x52, a carried item, a unit in mode 0xad
        for k, p52 in enumerate((0, 0x55)):
            e = free[60 + k]  # never one of the timed objects: a record linked twice makes the live list a cycle
            x, y = cam[0] + rng.randrange(0, 24), cam[1] + rng.randrange(0, 20)
            objs.append(dict(id=e, fields=[[0, 0x1b], [4, 8], [0x4e, x | (y << 16)], [8, rng.randrange(0, 3)], [0x52, p52]]))
        window = lambda e: 0 <= (field(e, 0x4e) & 0xffff) - cam[0] <= 24 and 0 <= (field(e, 0x4e) >> 16) - cam[1] <= 20
        items = [e for e in present if cats[e] == 7 and window(e)]
        units = [e for e in present if cats[e] == 1 and window(e)]
        if items: pokes.append([items[0], 0x56, field(items[0], 0x56) | 0x20])
        if units: pokes.append([units[0], 0x13a, 0xad])
    world_cases.append(dict(camera=cam, allVisible=i % 3 != 0, local=1 if i % 2 == 0 else 2, health=rng.choice([0, 1]), pulse=rng.randrange(0, 14),
                            flags=rng.choice([0, 0, 0x8000000]), objects=objs, pokes=pokes))
for c in world_cases:
    body = call(0x465cb0) + MINIMAP_RESET + store(0x743314, c['camera'][0]) + store(0x743318, c['camera'][1])
    body += store(0x4bbd74, c['health']) + f'movb ${c["pulse"]},0x4dc8ec\nmovb $0,0x4c5fb0\n'
    body += store(0x4b7a70, c['local']) + store(P(c['local']) + 0x32e, c['flags'])
    for o in c['objects']:  # each goes in front of the list 0x47dd30 built (head 0x4c60fc, links +0x92 / +0x96)
        r = E(o['id'])
        body += CLEAR.replace(f'${TABLE}', f'${r}').replace('$0xa00', '$160')
        body += ''.join(store(r + off, v) for off, v in o['fields'])
        body += (f'mov 0x4c60fc,%eax\nmov %eax,{r + 0x96}\ntest %eax,%eax\njz 3f\nimul $640,%eax,%edx\n'
                 f'movl ${o["id"]},{0x5c8d60 + 0x92}(%edx)\n3: movl ${o["id"]},0x4c60fc\n')
    body += ''.join(store(E(e) + off, v) for e, off, v in c['pokes'])
    if c['allVisible']:  # the whole sight grid 0x4df390 clear (visible), so more of the map draws
        body += 'mov $0x4df390,%edi\nxor %eax,%eax\nmov $128,%ecx\nrep stosl\n'
    # The sight and detection memory 0x4df390..0x4e0b98 as 0x40cca0 reads it, then the update.
    body += dump(0x4df390, 4 * 0x602) + mark(0xee) + call(0x40cca0) + mark(0xef)
    data = q.run(body, setup=True, timeout=900)
    c['visibility'] = list(struct.unpack_from('<1538I', data, 0))
    assert data[4 * 0x602] == 0xee
    pos, draws = 4 * 0x602 + 1, []
    while data[pos] != 0xef:
        tag = data[pos]; pos += 1
        if tag == 0xfd:
            v = struct.unpack_from('<12i', data, pos); pos += 48
            assert v[11] == Q, v
            draws.append(['sprite', v[0], list(v[1:11])])
        elif tag == 0xfb:
            v = struct.unpack_from('<10i', data, pos); pos += 40
            assert v[9] == Q, v
            draws.append(['overlay', v[0], list(v[1:9])])
        elif tag == 0xf9:
            draws.append(['error', 0, []])
        else:
            raise AssertionError(f'tag {tag:#x} at {pos}')
    assert pos + 1 == len(data), (pos, len(data))
    c['draws'] = draws
print('world', len(world_cases), 'cases ok', flush=True)
result['world'] = world_cases

out = Path(__file__).resolve().parent / 'movement' / 'original-c8.json'
out.write_text(json.dumps(result, separators=(',', ':')) + '\n')
print('wrote', out, sum(len(c['packets']) for c in cases), 'flush packets,',
      len(points) * len(pick_cases), 'picks,', sum(len(c['draws']) for c in world_cases), 'world inserts')
