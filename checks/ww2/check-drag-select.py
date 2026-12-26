"""B7: the original drag-select resolve 0x46ff60(pt) under QEMU (level 13, local side 1).

Each case seeds the camera 0x743314 / 0x743318, the press WORDs 0x4c67c8..0x4c67ce, the HUD byte 0x4c5fa0, Shift
DWORD 0x4c619c, possession WORD 0x4c94b8 = 5 and an empty selection, clears the occupant heads around the camera
and places zeroed entity records 40.. (category, owner, flags, mode) one per cell. It then calls 0x46ff60 twice:
  rect  with 0x4700ab patched to log minX (WORD [esp+0x10]), minY (bx), maxX (si), maxY (bp) and skip the scan;
  full  the real routine; then the selection chain (0x4c5e58, DWORD +0x86), WORDs 0x4c5f70, 0x4c94b8,
        0x4c67c8 / 0x4c67ca, portrait 0x4c6178 and refresh 0x4c5e7c are dumped.
DWORD 0x4bbd78 = 0, so the pending selection sound path (0x4940a0 / 0x4497e0) is not taken.
Writes movement/original-drag-select.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
def word(a, v): return f'movw ${v & 0xffff},{a}\n'
def out_word(src): return f'movw {src},%ax\noutb %al,$0xe9\nmov %ah,%al\noutb %al,$0xe9\n'

W = struct.unpack('<i', q.get(0x4c61a8, 4))[0]; H = struct.unpack('<i', q.get(0x4c61ac, 4))[0]
original = q.get(0x4700ab, 5)
logger = 0x205000
q.put(logger, q.assemble('push %eax\nmov $0xaa,%al\noutb %al,$0xe9\n' + out_word('0x14(%esp)') + out_word('%bx') +
                         out_word('%si') + out_word('%bp') + 'pop %eax\nmov $0x4701c7,%eax\njmp *%eax'))
patch = b'\xe9' + struct.pack('<i', logger - 0x4700ab - 5)

rng = random.Random(0x46ff60)
cases = []
for index in range(600):
    camX = rng.choice([0, 1, 5, 40, W - 26, W - 20])
    camY = rng.choice([0, 3, 30, H - 18])
    press = [rng.choice([-1, 0, 8, 100, 487, 488, 500, 600, 631]), rng.choice([-1, 0, 25, 100, 300, 455, 479]),
             camX + rng.choice([0, 0, 1, -2, 3]), camY + rng.choice([0, 0, -1, 2])]
    x = rng.choice([0, 7, 8, 31, 300, 487, 488, 489, 600, 631, 632, 633, 639])
    y = rng.choice([0, 24, 25, 48, 200, 455, 456, 479])
    units = []
    used = set()
    dense = index >= 360  # 24 eligible units: scan order and long chains
    for k in range(24 if dense else rng.choice([0, 3, 8, 16])):
        while True:
            cx = max(0, min(W - 1, camX + rng.randrange(-2, 28))); cy = max(0, min(H - 1, camY + rng.randrange(-2, 21)))
            if (cx, cy) not in used: used.add((cx, cy)); break
        if dense:
            units.append(dict(e=40 + k, x=cx, y=cy, cat=rng.choice([1, 2]), owner=1, flags=0, f14e=0, f48=0, mode=0))
            continue
        units.append(dict(e=40 + k, x=cx, y=cy, cat=rng.choice([1, 1, 2, 3]), owner=1 if rng.random() < 0.8 else 2,
                          flags=rng.choice([0, 0, 0, 2, 1]), f14e=rng.choice([0, 0, 0x40000, 0x200]),
                          f48=rng.choice([0, 0, 0x200]), mode=rng.choice([0, 0, 1, 6, 7])))
    cases.append(dict(cam=[camX, camY], press=press, x=x, y=y, hud=rng.choice([0, 1]), shift=rng.choice([0, 1]),
                      units=units))

def setup(c):
    b = ''
    for a, v in [(0x743314, c['cam'][0]), (0x743318, c['cam'][1]), (0x4c619c, c['shift']), (0x4c5e58, 0),
                 (0x4b7a70, 1), (0x4bbd78, 0), (0x4c6178, 0), (0x4c5e7c, 0)]:
        b += store(a, v)
    b += word(0x4c94b8, 5) + word(0x4c5f70, 0x1234) + f'movb ${c["hud"]},0x4c5fa0\n'
    for k, v in enumerate(c['press']): b += word(0x4c67c8 + 2 * k, v)
    x0 = max(0, c['cam'][0] - 3); x1 = min(W, c['cam'][0] + 31)
    for cy in range(max(0, c['cam'][1] - 3), min(H, c['cam'][1] + 24)):
        b += f'mov ${0x72b190 + 6 * (cy * 128 + x0)},%edi\nmov ${x1 - x0},%ecx\n1: movw $0,(%edi)\nadd $6,%edi\nloop 1b\n'
    for u in c['units']:
        base = 0x5c8d60 + 640 * u['e']
        b += f'mov ${base},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
        for a, v in [(base, 1), (base + 4, u['cat']), (base + 0x48, u['f48']), (base + 0x4a, u['owner']),
                     (base + 0x4e, u['x'] | u['y'] << 16), (base + 0x56, u['flags']), (base + 0x14e, u['f14e']),
                     (base + 0x13a, u['mode'])]:
            b += store(a, v)
        b += word(0x72b190 + 6 * (u['y'] * 128 + u['x']), u['e'])
    return b

def call(c):
    return f'subl $4,%esp\nmovw ${c["x"]},(%esp)\nmovw ${c["y"]},2(%esp)\npush %esp\nmov $0x46ff60,%eax\ncall *%eax\nadd $8,%esp\n'

def patch_asm(data):
    return ''.join(f'movb ${byte},{0x4700ab + k}\n' for k, byte in enumerate(data))

BATCH = 20
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    body = ''
    for c in batch:
        body += setup(c) + patch_asm(patch) + call(c) + patch_asm(original)
        body += setup(c) + call(c) + 'mov $0xbb,%al\noutb %al,$0xe9\n'
        body += ('mov 0x4c5e58,%ebx\nmov $20,%edx\n3: test %ebx,%ebx\njz 4f\ntest %edx,%edx\njz 4f\nmov %ebx,%eax\n'
                 + 'outb %al,$0xe9\nmov %ah,%al\noutb %al,$0xe9\n'
                 + 'imul $640,%ebx\nmov 0x5c8de6(%ebx),%ebx\ndec %edx\njmp 3b\n4: movw $0xffff,%ax\noutb %al,$0xe9\noutb %al,$0xe9\n')
        for a in [0x4c5f70, 0x4c94b8, 0x4c67c8, 0x4c67ca]: body += out_word(a)
        body += 'mov 0x4c6178,%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'
        body += 'movb 0x4c5e7c,%al\noutb %al,$0xe9\n'
    data = q.run(body, setup=False, timeout=120)
    pos = 0
    for c in batch:
        assert data[pos] == 0xaa, (start, pos); pos += 1
        c['rect'] = list(struct.unpack_from('<4h', data, pos)); pos += 8
        assert data[pos] == 0xbb; pos += 1
        sel = []
        while True:
            v = struct.unpack_from('<H', data, pos)[0]; pos += 2
            if v == 0xffff: break
            sel.append(v)
        f = struct.unpack_from('<4h', data, pos); pos += 8
        c.update(selection=sel, spell=f[0] & 0xffff, possession=f[1], pressAfter=[f[2], f[3]],
                 portrait=struct.unpack_from('<i', data, pos)[0], refresh=data[pos + 4]); pos += 5
    assert pos == len(data), (pos, len(data))

out = Path(__file__).with_name('movement') / 'original-drag-select.json'
out.write_text(json.dumps(dict(width=W, height=H, cases=cases), separators=(',', ':')) + '\n')
print('Captured', len(cases), 'drag-select cases on a', W, 'x', H, 'map;', sum(len(c['selection']) for c in cases),
      'selected;', sum(1 for c in cases if c['selection']), 'non-empty')
