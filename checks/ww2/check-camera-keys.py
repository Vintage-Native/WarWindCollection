"""B6: original camera keys and hotkey groups under QEMU.

Every case seeds its globals and entity fields by guest code, runs one original routine and dumps the state:
  arrow   0x474920(vk 0x25..0x28)       camera, coarse camera, refresh, the 0x46b8d0 arguments, eax
  f11     0x4479f0(0x7a)                HUD byte, camera, coarse x, refresh, 0x46b8d0 arguments, eax
  drag    0x46de00 entered with cursor words at [esp+0x10]/[esp+0x12]; 0x46df17 and 0x46e885 return to the probe
  edge    (B7) the edge scroll, entered at 0x46df1c with eax 0 and the same frame; 0x46e0d5 returns to the probe
  assign  0x4471d0(g)                   the 180 group WORDs
  recall  0x447240(g)                   group WORDs, selection globals, +0x56/+0x86/+0x82 of the entities, camera
  tab     0x435d40()                    the 0x43c030 calls (q, e, msg, a, b)
0x46b8d0 and 0x43c030 are replaced by loggers. Occupant heads are cleared for the Tab cases.
Writes movement/original-camera-keys.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def stub(address, target):
    q.put(address, b'\xe9' + struct.pack('<i', target - address - 5))
# 0x46b8d0(arg): tag 0xb8 + arg.
q.put(0x205000, q.assemble('movb $0xb8,%al\noutb %al,$0xe9\nmovl 4(%esp),%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\nret'))
stub(0x46b8d0, 0x205000)
# 0x43c030(q, e, msg, a, b): tag 0xc0 + 5 dwords.
q.put(0x205100, bytes.fromhex("56 b0c0 e6e9 8d742404 b918000000 ac e6e9 e2fb 5e c3"))
stub(0x43c030, 0x205100)
# Drag exits: restore the saved stack and return to the probe.
q.put(0x205200, q.assemble('movl 0x207000,%esp\nret'))
stub(0x46df17, 0x205200)
stub(0x46e885, 0x205200)
stub(0x46e0d5, 0x205200)
for cell in range(128 * 128):
    q.put(0x72b190 + 6 * cell, b'\0\0')

rng = random.Random(6)
BASE = 0x5c8d60
IDS = list(range(60, 80))

def mov(a, v, size=4):
    v &= (1 << (8 * size)) - 1
    return {1: f'movb ${v},{a}\n', 2: f'movw ${v},{a}\n', 4: f'movl ${v},{a}\n'}[size]

def dump(a, n):
    return f'movl ${a},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'

GLOBALS = [(0x743314, 4), (0x743318, 4), (0x72b184, 4), (0x72b180, 4), (0x4c5e7c, 4), (0x4c5fa0, 1),
           (0x4c5e58, 4), (0x4c616c, 4), (0x4c6178, 4), (0x4c6168, 4), (0x4c94b8, 4)]

def common(c):
    s = ''
    for a, size, v in c['pokes']:
        s += f'movl ${a},%edi\nmovl $160,%ecx\nxorl %eax,%eax\nrep stosl\n' if size == 0 else mov(a, v, size)
    return s

def tail():
    s = 'movl %eax,%ebx\nmovb $0xee,%al\noutb %al,$0xe9\n'
    s += 'movl %ebx,%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'
    for a, n in GLOBALS:
        s += dump(a, n)
    s += dump(0x4c3020, 360)
    for i in IDS:
        for off in (0x56, 0x86, 0x82):
            s += dump(BASE + 640 * i + off, 4)
    return s

def poke(c, a, size, v):
    c['pokes'].append((a, size, v & ((1 << (8 * size)) - 1) if size else 0))
def zero_record(c, e):
    c['pokes'].append((BASE + 640 * e, 0, 0))

def base_state(c):
    poke(c, 0x4c5e64, 4, 0); poke(c, 0x4c5e68, 4, 0); poke(c, 0x4dc878, 1, 0)
    poke(c, 0x743314, 4, rng.choice([0, 1, 5, 50, 100, 108, 114, 127, 128, 140, -1, -7]))
    poke(c, 0x743318, 4, rng.choice([0, 1, 5, 50, 100, 110, 127, 128, 140, -1, -9]))
    poke(c, 0x72b184, 4, 0x5555); poke(c, 0x72b180, 4, 0x5555)
    poke(c, 0x4c5e7c, 4, rng.choice([0, 1, 0x10]))
    poke(c, 0x4c5fa0, 1, rng.choice([0, 1, 1]))
    poke(c, 0x4c94b8, 4, rng.choice([0, 2, 2, 0x10002, 5, 0xfffe0002]))
    poke(c, 0x4c6d4c, 4, rng.choice([0, 1, 7]))
    poke(c, 0x4bbd6c, 4, rng.choice([-3, -1, 0, 1, 2, 4, 5]))   # Core keeps the camera in 16-bit cells

def seed_entities(c):
    """Fresh entities 60..79 with random categories, owners, flags and cells; a DWORD selection chain."""
    for i in IDS:
        zero_record(c, i)
        cat = rng.choice([1, 1, 1, 2, 3])
        poke(c, BASE + 640 * i, 4, rng.choice([1, 2, 7, 0x1b]) if cat != 3 else 5)
        poke(c, BASE + 640 * i + 4, 4, cat)
        poke(c, BASE + 640 * i + 0x4a, 4, rng.choice([1, 1, 2, 9, 0xb]))
        poke(c, BASE + 640 * i + 0x4e, 2, rng.randrange(0, 128)); poke(c, BASE + 640 * i + 0x50, 2, rng.randrange(0, 128))
        poke(c, BASE + 640 * i + 0x56, 4, rng.choice([0, 0, 0x20, 4, 0x100000]))
        poke(c, BASE + 640 * i + 0x13a, 4, rng.choice([0, 0, 6, 1]))
    sel = rng.sample(IDS, rng.choice([0, 1, 2, 5, 12, 19]))
    for k, e in enumerate(sel):
        poke(c, BASE + 640 * e + 0x56, 4, rng.choice([1, 5, 0x21]))
        poke(c, BASE + 640 * e + 0x86, 4, sel[k + 1] if k + 1 < len(sel) else 0)
        poke(c, BASE + 640 * e + 0x82, 4, sel[k - 1] if k else 0)
    poke(c, 0x4c5e58, 4, sel[0] if sel else 0)
    poke(c, 0x4c616c, 4, len(sel))
    poke(c, 0x4c6178, 4, 0 if not sel else sel[0] if len(sel) == 1 else 0x801)
    poke(c, 0x4c6168, 4, rng.choice([0, 4, 7]))
    poke(c, 0x4b7a70, 4, rng.choice([1, 1, 2]))
    for grp in range(10):
        members = rng.sample(IDS, 18)
        for k in range(18):
            r = rng.random()
            poke(c, 0x4c3020 + 36 * grp + 2 * k, 2, 0 if r < 0.15 else members[k] if r < 0.9 else rng.randrange(-200, 0x4000))
    return sel

cases = []
for i in range(160):
    c = dict(kind='arrow', vk=0x25 + i % 4, pokes=[]); base_state(c); cases.append(c)
for i in range(24):
    c = dict(kind='f11', pokes=[]); base_state(c); cases.append(c)
for i in range(200):
    c = dict(kind='drag', pokes=[]); base_state(c)
    c['x'] = rng.choice([498, 499, 500, 501, 512, 520, 560, 627, 628, 629, 630, rng.randrange(480, 640)])
    c['y'] = rng.choice([323, 324, 325, 326, 335, 340, 400, 452, 453, 454, 455, rng.randrange(300, 480)])
    poke(c, 0x4c67c8, 2, rng.choice([-1, 499, 500, 600, 628]))
    poke(c, 0x4c67c0, 4, rng.choice([0, 1, 1, 1]))
    poke(c, 0x4c67c4, 4, rng.choice([0, 0, 0, 1]))
    poke(c, 0x4c6134, 2, rng.choice([0, 8, 100, -1])); poke(c, 0x4c6138, 2, rng.choice([0, 10, 100, -1]))
    cases.append(c)
for i in range(60):
    c = dict(kind='assign', g=rng.randrange(0, 10), pokes=[]); base_state(c)
    sel = seed_entities(c)
    if 18 * c['g'] + len(sel) + 2 > 180:
        c['g'] = 0
    cases.append(c)
for i in range(80):
    c = dict(kind='recall', g=rng.randrange(0, 10), pokes=[]); base_state(c)
    seed_entities(c)
    if rng.random() < 0.25:
        poke(c, 0x4c3020 + 36 * c['g'], 2, 0)   # bookmark case
    else:
        others = [rd for rd in IDS]
        rng.shuffle(others)
        for k in range(18):
            poke(c, 0x4c3020 + 36 * c['g'] + 2 * k, 2, others[k] if k < rng.choice([1, 3, 18]) else 0)
    cases.append(c)
for i in range(60):
    c = dict(kind='tab', pokes=[]); base_state(c)
    cx, cy = rng.randrange(-5, 130), rng.randrange(-5, 130)
    poke(c, 0x743314, 4, cx); poke(c, 0x743318, 4, cy)
    poke(c, 0x4b7a70, 4, rng.choice([1, 2]))
    poke(c, 0x4c2754, 4, 1)
    for k, e in enumerate(IDS):
        x = min(127, max(0, cx + rng.randrange(-30, 50))); y = min(127, max(0, cy + rng.randrange(-25, 45)))
        zero_record(c, e)
        poke(c, BASE + 640 * e, 4, 1); poke(c, BASE + 640 * e + 4, 4, rng.choice([1, 1, 2]))
        poke(c, BASE + 640 * e + 0x4a, 4, rng.choice([1, 2, 0]))
        poke(c, BASE + 640 * e + 0x4e, 2, x); poke(c, BASE + 640 * e + 0x50, 2, y)
        poke(c, BASE + 640 * e + 0x56, 4, rng.choice([0, 0, 0x20]))
        poke(c, 0x72b190 + 6 * (y * 128 + x), 2, e)
    c['cleanup'] = True
    cases.append(c)

for i in range(240):
    c = dict(kind='edge', pokes=[]); base_state(c)
    c['x'] = rng.choice([-5, 0, 1, 2, 300, 637, 638, 639, 640, 700])
    c['y'] = rng.choice([-3, 0, 1, 2, 240, 477, 478, 479, 480, 600])
    cases.append(c)

def body(c):
    s = common(c)
    k = c['kind']
    if k == 'arrow':
        s += f"pushl ${c['vk']}\nmovl $0x474920,%eax\ncall *%eax\naddl $4,%esp\n"
    elif k == 'f11':
        s += "pushl $0x7a\nmovl $0x4479f0,%eax\ncall *%eax\naddl $4,%esp\n"
    elif k == 'drag':
        s += (f"call 1f\njmp 2f\n1: movl %esp,0x207000\nsubl $0x40,%esp\nmovw ${c['x']},0x10(%esp)\n"
              f"movw ${c['y']},0x12(%esp)\nmovl $0x46de00,%eax\njmp *%eax\n2:\nxorl %eax,%eax\n")
    elif k == 'edge':
        s += (f"call 1f\njmp 2f\n1: movl %esp,0x207000\nsubl $0x40,%esp\nmovw ${c['x'] & 0xffff},0x10(%esp)\n"
              f"movw ${c['y'] & 0xffff},0x12(%esp)\npushl $0x46df1c\nxorl %eax,%eax\nret\n2:\nxorl %eax,%eax\n")
    elif k == 'assign':
        s += f"pushl ${c['g']}\nmovl $0x4471d0,%eax\ncall *%eax\naddl $4,%esp\n"
    elif k == 'recall':
        s += f"pushl ${c['g']}\nmovl $0x447240,%eax\ncall *%eax\naddl $4,%esp\n"
    elif k == 'tab':
        s += "movl $0x435d40,%eax\ncall *%eax\n"
    s += tail()
    if c.get('cleanup'):
        for a, size, v in c['pokes']:
            if 0x72b190 <= a < 0x72b190 + 6 * 16384: s += mov(a, 0, 2)
    return s

BATCH = 30
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    data = q.run(''.join(body(c) for c in batch), setup=False, timeout=120)
    pos = 0
    for c in batch:
        calls = []
        while data[pos] != 0xee:
            if data[pos] == 0xb8:
                calls.append(['redraw', struct.unpack_from('<i', data, pos + 1)[0]]); pos += 5
            elif data[pos] == 0xc0:
                calls.append(['post', list(struct.unpack_from('<6i', data, pos + 1))[1:]]); pos += 25
            else:
                raise SystemExit(f'unexpected byte {data[pos]:#x} at {pos} in {c["kind"]}')
        pos += 1
        c['eax'] = struct.unpack_from('<i', data, pos)[0]; pos += 4
        g = {}
        for a, n in GLOBALS:
            g[hex(a)] = int.from_bytes(data[pos:pos + n], 'little', signed=True); pos += n
        c['globals'] = g
        c['groups'] = list(struct.unpack_from('<180h', data, pos)); pos += 360
        c['entities'] = [list(struct.unpack_from('<3i', data, pos + 12 * k)) for k in range(len(IDS))]; pos += 12 * len(IDS)
        c['calls'] = calls
    assert pos == len(data), (pos, len(data))
Path(__file__).with_name('movement').joinpath('original-camera-keys.json').write_text(json.dumps(cases, separators=(',', ':')) + '\n')
from collections import Counter
print('Captured', len(cases), 'cases', dict(Counter(c['kind'] for c in cases)),
      'redraws', sum(1 for c in cases for k in c['calls'] if k[0] == 'redraw'),
      'posts', sum(1 for c in cases for k in c['calls'] if k[0] == 'post'))
