"""B7: the original floating list overlay 0x482720 under QEMU (level 13, local side 1).

Each case seeds the status list 0x716098 (count 0x4b7df0), zeroed entity records 40.. with type, owner, cell,
mode and name, buildings 2.. on the kind-12 cells (occupant heads 0x72b190), DWORD 0x4c8b34 and the mouse
WORD 0x4dc0e3, then calls 0x482720(arg).
Hooks log 0x44c490 (cursor), 0x44c560 (text), 0x44c590 (resource text) and 0x44d100 (fill) in order.
0x44c5f0 (text width with the ambient font) is a stand-in returning `glyph` (13 or 3) per byte.
0x448df0 and the sprintf 0x4a7bb0 are the real routines. After the call the count 0x4c88fc, the mode 0x4c8b34
and the records 0x573880 + 0xcc·i (text, +0xc8 percent) are dumped.
Writes movement/original-list-overlay.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a, n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'

def hook(addr, tag, nargs, string=False):
    code = f'pushal\nmov ${tag},%al\noutb %al,$0xe9\n'
    if nargs:
        code += f'lea 36(%esp),%esi\nmov ${nargs * 4},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
    if string:
        code += 'mov 36(%esp),%esi\n2: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 2b\n'
    code += 'popal\nret'
    target = 0x205000 + tag * 0x100
    q.put(target, q.assemble(code)); q.put(addr, b'\xe9' + struct.pack('<i', target - addr - 5))

hook(0x44c490, 1, 2); hook(0x44c560, 2, 0, True); hook(0x44c590, 3, 1); hook(0x44d100, 4, 5)
width = 0x205600
q.put(width, q.assemble('mov 4(%esp),%edx\nxor %eax,%eax\n1: cmpb $0,(%edx)\nje 2f\nadd 0x206f04,%eax\ninc %edx\njmp 1b\n2: ret'))
q.put(0x44c5f0, b'\xe9' + struct.pack('<i', width - 0x44c5f0 - 5))

# 0x448df0(id) stand-in: no RES.000 in the guest, so it returns 'R' + 8 hex digits of id + ':%s' in one of four
# rotating buffers (the name and the format are both live at the sprintf).
res = 0x205700
q.put(res, q.assemble('''push %ebx
push %edi
mov 12(%esp),%edx
mov 0x206f00,%eax
inc %eax
mov %eax,0x206f00
and $3,%eax
shl $6,%eax
lea 0x206000(%eax),%edi
mov %edi,%ebx
movb $0x52,(%edi)
inc %edi
mov $8,%ecx
1: rol $4,%edx
mov %edx,%eax
and $15,%eax
cmp $10,%eax
jb 2f
add $7,%eax
2: add $0x30,%eax
mov %al,(%edi)
inc %edi
loop 1b
movl $0x0073253a,(%edi)
mov %ebx,%eax
pop %edi
pop %ebx
ret'''))
q.put(0x448df0, b'\xe9' + struct.pack('<i', res - 0x448df0 - 5))
q.put(0x206f00, b'\0\0\0\0')

rng = random.Random(0xb7)
cases = []
for index in range(240):
    n = rng.choice([28, 29, 30, 35]) if index >= 220 else rng.choice([0, 1, 3, 5, 6, 8, 12, 20, 29, 35])
    rows = []
    for i in range(n):
        full = index >= 220  # every row eligible: the 0x1d record cap and long lists
        kind = rng.choice([10, 11]) if full else rng.choice([9, 10, 11, 12, 12, 13, 10, 28])
        timer = rng.choice([1, 3, 25, 50]) if full else rng.choice([0, 1, 3, 25, 50, 60, 99])
        total = rng.choice([1, 2, 7, 50, 99, 100])
        owner = 1 if full or rng.random() < 0.8 else 2
        raw = 40 + i + (0x800 if rng.random() < 0.25 else 0)
        etype = rng.choice([1, 5, 9, 0xc, 0x10, 0x17, 0x1e, 0x30])
        mode = rng.randrange(6)
        named = rng.random() < 0.5
        building = -1 if kind != 12 or rng.random() < 0.35 else rng.choice([0, 0, 3])
        rows.append(dict(raw=raw, kind=kind, timer=timer, total=total, owner=owner, type=etype, mode=mode,
                         named=named, building=building, x=10 + i, y=20 + (i % 3)))
    cases.append(dict(rows=rows, glyph=13 if index % 2 == 0 else 3, arg=rng.choice([1, 0, -1, 1]), initMode=rng.choice([0, 1, -1]),
                      mouseY=rng.choice([0, 50, 100, 240, 300, 479])))

def body_for(c):
    b = ''
    for a, v in [(0x4b7a70, 1), (0x4b7df0, len(c['rows'])), (0x4c8b34, c['initMode']), (0x4c88fc, 0x77)]:
        b += store(a, v)
    b += f'movw ${c["mouseY"]},0x4dc0e3\nmovw $300,0x4dc0e1\n'
    b += store(0x206f04, c['glyph'])
    for e in [0] + [40 + i for i in range(len(c['rows']))] + [2 + i for i in range(len(c['rows']))]:
        b += f'mov ${0x5c8d60 + 640 * e},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
    for i, r in enumerate(c['rows']):
        e = 40 + i; base = 0x5c8d60 + 640 * e; row = 0x716098 + 24 * i
        cell = 0x72b190 + 6 * (r['y'] * 128 + r['x'])
        b += f'movw $0,{cell}\n'
        for a, v in [(row, r['raw']), (row + 8, r['timer']), (row + 12, r['total']), (row + 16, r['kind']),
                     (base, r['type']), (base + 4, 1), (base + 0x4a, r['owner']), (base + 0x4e, r['x'] | r['y'] << 16),
                     (base + 0x13a, r['mode']), (base + 0x152, 0x00434241 if r['named'] else 0)]:
            b += store(a, v)
        if r['building'] >= 0:
            bb = 0x5c8d60 + 640 * (2 + i)
            for a, v in [(bb, 3), (bb + 4, 3), (bb + 0x4a, 1), (bb + 0x4e, r['x'] | r['y'] << 16), (bb + 0xca, r['building'])]:
                b += store(a, v)
            b += f'movw ${2 + i},{cell}\n'
    b += f'push ${c["arg"] & 0xffffffff}\nmov $0x482720,%eax\ncall *%eax\nadd $4,%esp\nmov $0xee,%al\noutb %al,$0xe9\n'
    b += dump(0x4c88fc, 4) + dump(0x4c8b34, 4)
    return b

def parse(data, pos):
    draws = []
    while data[pos] != 0xee:
        tag = data[pos]; pos += 1
        if tag == 1:
            draws.append(['cursor', *struct.unpack_from('<2i', data, pos)]); pos += 8
        elif tag == 2:
            end = data.index(0, pos); draws.append(['text', list(data[pos:end])]); pos = end + 1
        elif tag == 3:
            draws.append(['res', struct.unpack_from('<I', data, pos)[0]]); pos += 4
        else:
            draws.append(['fill', *struct.unpack_from('<5i', data, pos)]); pos += 20
    pos += 1
    count, mode = struct.unpack_from('<Ii', data, pos); pos += 8
    return draws, count, mode, pos

BATCH = 12
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    body = ''
    for c in batch:
        body += body_for(c)
        # the records, count from 0x4c88fc (at most 29)
        body += ('mov 0x4c88fc,%ebx\nmov $0x573880,%edx\n3: test %ebx,%ebx\njz 4f\nmov %edx,%esi\n'
                 '5: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 5b\n'
                 'mov 0xc8(%edx),%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'
                 'add $0xcc,%edx\ndec %ebx\njmp 3b\n4:\n')
    data = q.run(body, setup=False, timeout=120)
    pos = 0
    for c in batch:
        draws, count, mode, pos = parse(data, pos)
        recs = []
        for _ in range(count):
            end = data.index(0, pos); text = list(data[pos:end]); pos = end + 1
            pct = struct.unpack_from('<i', data, pos)[0]; pos += 4
            recs.append([text, pct])
        c.update(draws=draws, count=count, mode=mode, records=recs)
    assert pos == len(data), (pos, len(data))
    print('batch', start // BATCH, 'ok', flush=True)

out = Path(__file__).with_name('movement') / 'original-list-overlay.json'
out.write_text(json.dumps(cases, separators=(',', ':')) + '\n')
print('Captured', len(cases), 'overlay cases;', sum(len(c['draws']) for c in cases), 'draw calls;',
      sum(c['count'] for c in cases), 'records')
