"""B6: the original keyboard and right-button routines under QEMU (level 13, local side 1).

  key      the window procedure's WM_KEYDOWN tail 0x476fa3 (0x474920, then the chat submit), modifiers poked
  keyup    0x4747f0(vk, sys)
  rpress   0x476a80(lParam) with 0x44c240 returning the cursor WORDs at 0x206600
  rrelease 0x4741e0(0, lParam) with 0x479820 returning the WORD at 0x206604
Stubs (loggers): 0x46b8d0, 0x43c030, 0x46acc0, 0x465530, 0x481f80, 0x448cb0, 0x494110, 0x482720, 0x4497e0,
0x44c3d0, 0x44c430, 0x46ff60, 0x443c10, 0x443d60, and the submenu executors 0x488de0 / 0x4895e0 / 0x4896f0 /
0x489ce0 (their Core ports are verified by A-items; here only the call and its arguments are compared).
MapVirtualKeyA (IAT 0x8f5674) is a US-layout stand-in; 0x44c4b0 accepts 0x20..0x7d except '|'.
Writes movement/original-key-input.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def stub(address, target):
    q.put(address, b'\xe9' + struct.pack('<i', target - address - 5))

def out_dword(src):
    return f'movl {src},%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'

AT = [0x205000]
def logger(address, tag, nargs, ret=0, extra=''):
    """A cdecl stand-in: tag, the return address' low word is not logged, nargs dwords, then `extra` asm."""
    code = f'movb ${tag},%al\noutb %al,$0xe9\n' + ''.join(out_dword(f'{4 * (k + 1)}(%esp)') for k in range(nargs))
    code += extra + f'movl ${ret},%eax\nret'
    q.put(AT[0], q.assemble(code))
    stub(address, AT[0])
    AT[0] += 0x80

logger(0x46b8d0, 0xb8, 1)
logger(0x43c030, 0xc0, 5)
logger(0x465530, 0x55, 1)
logger(0x481f80, 0x1f, 1)
logger(0x448cb0, 0xcb, 2)
logger(0x494110, 0x41, 0)
logger(0x482720, 0x27, 1)
logger(0x4497e0, 0x97, 4)
logger(0x44c3d0, 0xd0, 0)
logger(0x44c430, 0xd4, 0)
logger(0x46ff60, 0xff, 0, extra='movl 4(%esp),%eax\nmovl (%eax),%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n')
logger(0x488de0, 0xe0, 2)
logger(0x4895e0, 0xe5, 2)
logger(0x4896f0, 0xe6, 2)
logger(0x489ce0, 0xec, 2)
for tag, address in ((0x3c, 0x443c10), (0x3d, 0x443d60)):
    logger(address, tag, 2, extra='pushl %esi\nmovl 16(%esp),%esi\nmovl 20(%esp),%ecx\n' + out_dword('%ecx') + '1: lodsb\noutb %al,$0xe9\nloop 1b\npopl %esi\n')
# 0x46acc0(line, duration): 0xac, duration, the bytes and the NUL.
logger(0x46acc0, 0xac, 0, extra='pushl %esi\n' + out_dword('12(%esp)') + 'movl 8(%esp),%esi\n1: lodsb\noutb %al,$0xe9\ntestb %al,%al\njnz 1b\npopl %esi\n')
# 0x448df0(id): "R" + the id's low byte in hex.
for low in range(256):
    q.put(0x206000 + 4 * low, b'R' + bytes(f'{low:02x}', 'ascii') + b'\0')
q.put(AT[0], q.assemble('movl 4(%esp),%eax\nandl $0xff,%eax\nleal 0x206000(,%eax,4),%eax\nret')); stub(0x448df0, AT[0]); AT[0] += 0x40
# 0x44c4b0(c): 0x20 <= c <= 0x7d and c != '|'.
q.put(AT[0], q.assemble('movzbl 4(%esp),%ecx\nxorl %eax,%eax\ncmpl $0x20,%ecx\njb 1f\ncmpl $0x7d,%ecx\nja 1f\ncmpl $0x7c,%ecx\nje 1f\nincl %eax\n1: ret'))
stub(0x44c4b0, AT[0]); AT[0] += 0x40
# 0x44c240(&point): the WORDs at 0x206600. 0x479820(x, y, 0): the WORD at 0x206604.
q.put(AT[0], q.assemble('movl 4(%esp),%ecx\nmovl 0x206600,%eax\nmovl %eax,(%ecx)\nret')); stub(0x44c240, AT[0]); AT[0] += 0x40
q.put(AT[0], q.assemble('movzwl 0x206604,%eax\nret')); stub(0x479820, AT[0]); AT[0] += 0x40
# MapVirtualKeyA(vk, 2), stdcall: table at 0x206400.
vkmap = bytearray(256)
for vk in list(range(0x41, 0x5b)) + list(range(0x30, 0x3a)) + [8, 9, 0xd, 0x1b, 0x20]:
    vkmap[vk] = vk
for vk, ch in {0xba: ';', 0xbb: '=', 0xbc: ',', 0xbd: '-', 0xbe: '.', 0xbf: '/', 0xc0: '`', 0xdb: '[', 0xdc: '\\', 0xdd: ']', 0xde: "'"}.items():
    vkmap[vk] = ord(ch)
q.put(0x206400, bytes(vkmap))
q.put(AT[0], q.assemble('movzbl 4(%esp),%eax\nmovzbl 0x206400(%eax),%eax\nret $8')); q.put(0x8f5674, struct.pack('<I', AT[0])); AT[0] += 0x40
assert AT[0] < 0x205fc0, hex(AT[0])

rng = random.Random(66)
BASE = 0x5c8d60
local_units = [e for e in range(1, 400) if struct.unpack_from('<I', q.get(BASE + 640 * e + 0x4a, 4))[0] == 1
               and struct.unpack_from('<I', q.get(BASE + 640 * e + 4, 4))[0] in (1, 2)]
others = [e for e in range(1, 400) if struct.unpack_from('<I', q.get(BASE + 640 * e + 4, 4))[0] in (1, 2) and e not in local_units]
assert len(local_units) >= 6, local_units
IDS = sorted(set(local_units[:24] + others[:6]))

def mov(a, v, size=4):
    v &= (1 << (8 * size)) - 1
    return {1: f'movb ${v},{a}\n', 2: f'movw ${v},{a}\n', 4: f'movl ${v},{a}\n'}[size]

def dump(a, n):
    return f'movl ${a},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'

GLOBALS = [(0x4c94b8, 4), (0x4c5e7c, 4), (0x4c94c0, 4), (0x4c94c4, 4), (0x4c94c8, 4), (0x4c94cc, 4), (0x4c94d0, 4),
           (0x4c94d4, 4), (0x4c95f0, 4), (0x4c95f4, 4), (0x4c95fc, 4), (0x4c9600, 4), (0x743314, 4), (0x743318, 4),
           (0x4c5e58, 4), (0x4c616c, 4), (0x4c6178, 4), (0x4c6158, 4), (0x4c615c, 4), (0x708d60, 1), (0x4c94b4, 4),
           (0x4bbd64, 4), (0x4bbd60, 4), (0x4c5e60, 4), (0x4c6118, 4), (0x4c5fa0, 1), (0x4dc878, 1), (0x4dc87c, 1),
           (0x4dc868, 1), (0x4c618c, 4), (0x4df100, 52), (0x4c5f70, 2), (0x7433a8, 4), (0x4c6198, 4), (0x729140, 1),
           (0x4c6168, 4), (0x4c6170, 4), (0x4c6128, 4), (0x4c6124, 4), (0x4c612c, 4), (0x4c67c4, 4), (0x4c5e88, 1),
           (0x4c94bc, 4)]
GLOBALS += [(0x8ee0de + 1762 * p + 0x32e, 4) for p in range(1, 9)]
FIELDS = (0x56, 0x86, 0x82, 0x14e)

def poke(c, a, size, v):
    c['pokes'].append((a, size, v & ((1 << (8 * size)) - 1)))

def seed(c):
    poke(c, 0x4c5e64, 4, 0); poke(c, 0x4c5e68, 4, rng.choice([0] * 12 + [1]))
    poke(c, 0x4c6190, 4, rng.choice([0, 0, 0, 1])); poke(c, 0x4c619c, 4, rng.choice([0, 0, 1])); poke(c, 0x4c6194, 4, rng.choice([0, 0, 0, 1]))
    poke(c, 0x743314, 4, rng.randrange(0, 100)); poke(c, 0x743318, 4, rng.randrange(0, 100))
    poke(c, 0x4c5e7c, 4, rng.choice([0, 0x10])); poke(c, 0x4c5fa0, 1, rng.choice([0, 1, 1]))
    poke(c, 0x4c94b8, 4, rng.choice([0, 0, 2, 2, 3, 4, 5, 6, 0xd, 0xe, 0x18, 0x10002]))
    poke(c, 0x4c94b4, 4, rng.choice([0, 0x58, 0xb0]))
    poke(c, 0x4c6158, 4, rng.choice([0, 0, 1, 2])); poke(c, 0x4c615c, 4, rng.choice([0, 0, 1]))
    poke(c, 0x4bbd64, 4, rng.choice([0, 2, 5])); poke(c, 0x4bbd60, 4, rng.choice([0, 3, 9, -1]))
    poke(c, 0x4bbd50, 4, rng.choice([0, 1])); poke(c, 0x4bbd58, 4, rng.choice([0, 40, 64]))
    poke(c, 0x4bbd6c, 4, rng.choice([0, 1, 3])); poke(c, 0x4c6d4c, 4, rng.choice([0, 1]))
    poke(c, 0x4b3038, 4, rng.choice([0, 0, 1]))
    poke(c, 0x7433a8, 4, rng.choice([0, 0, 0, 3, 0xb]))
    poke(c, 0x4c6118, 4, rng.choice([0, 1])); poke(c, 0x4c5e60, 4, rng.choice([0, 1]))
    poke(c, 0x4c6198, 4, rng.choice([0, 1])); poke(c, 0x729140, 1, rng.choice([0, 2]))
    poke(c, 0x4c6168, 4, rng.choice([0, 2, 3, 4, 9])); poke(c, 0x4c6170, 4, rng.choice([4, 7]))
    poke(c, 0x4c95f0, 4, 0); poke(c, 0x4c95f4, 4, 0); poke(c, 0x4c95fc, 4, 0); poke(c, 0x4c9600, 4, 0)
    poke(c, 0x708d60, 1, 0)
    poke(c, 0x4c67c4, 4, 0); poke(c, 0x4c5e88, 1, 0); poke(c, 0x4c94bc, 4, 0)
    for k in range(0x4c94c0, 0x4c94d8, 4): poke(c, k, 4, rng.choice([0, 0, 1]) if k == 0x4c94c0 else rng.randrange(0, 1 << 28) if k == 0x4c94c4 else rng.randrange(0, 12))
    for p in range(1, 9):
        poke(c, 0x8ee0de + 1762 * p + 0x32e, 4, rng.choice([0, 1, 0x21, 0x20, 0x10000001]))
    for p in range(0, 9):
        poke(c, 0x8ee0de + 1762 * p + 0x37e, 4, rng.choice(IDS))
        poke(c, 0x8ee0de + 1762 * p, 1, 0)   # empty player names
    for k in range(90):
        poke(c, 0x4c3020 + 4 * k, 4, 0 if rng.random() < 0.5 else rng.choice(IDS) | rng.choice(IDS) << 16)
    # Panel records 0x4c5cf8 (27 × 13 bytes): kind, DWORD index, DWORD restrictions, DWORD frame.
    for r in range(27):
        kind = rng.choice([0, 2, 3, 5])
        poke(c, 0x4c5cf8 + 13 * r, 1, kind)
        poke(c, 0x4c5cf9 + 13 * r, 4, rng.randrange(0, 9) if kind == 2 else rng.randrange(0, 16) if kind == 3 else rng.randrange(0, 32))
        poke(c, 0x4c5cfd + 13 * r, 4, rng.choice([0, 0, 0, 1]))
    # Chat state.
    active = rng.random() < 0.3
    poke(c, 0x4dc878, 1, 1 if active else 0); poke(c, 0x4dc87c, 1, 0); poke(c, 0x4c618c, 4, 1 if active else rng.choice([0, 0, 1]))
    poke(c, 0x4dc868, 1, 0x32); poke(c, 0x4df168, 4, 0x4df100)
    text = bytes(rng.randrange(0x41, 0x5b) for _ in range(rng.choice([0, 1, 5, 48, 49]))) if active else b''
    for k in range(101): poke(c, 0x4df100 + k, 1, text[k] if k < len(text) else 0)
    # Entities: the selection chain over local (and some foreign) units, flags, the spell entity.
    for e in IDS:
        poke(c, BASE + 640 * e + 0x56, 4, struct.unpack_from('<I', q.get(BASE + 640 * e + 0x56, 4))[0] & ~0x25 | rng.choice([0, 0, 4]))
        poke(c, BASE + 640 * e + 0x86, 4, 0); poke(c, BASE + 640 * e + 0x82, 4, 0)
        poke(c, BASE + 640 * e + 0x14e, 4, struct.unpack_from('<I', q.get(BASE + 640 * e + 0x14e, 4))[0] & ~0x40000 | rng.choice([0, 0x80]))
        poke(c, BASE + 640 * e + 0x13a, 4, rng.choice([0, 0, 0, 1, 6, 0xad, 0x64]))
    pool = local_units[:24] if rng.random() < 0.85 else others[:6] + local_units[:3]
    sel = rng.sample(pool, rng.choice([0, 1, 1, 2, 3, 5]))
    for k, e in enumerate(sel):
        poke(c, BASE + 640 * e + 0x56, 4, (struct.unpack_from('<I', q.get(BASE + 640 * e + 0x56, 4))[0] & ~0x25) | 1 | rng.choice([0, 0, 4]))
        poke(c, BASE + 640 * e + 0x86, 4, sel[k + 1] if k + 1 < len(sel) else 0)
        poke(c, BASE + 640 * e + 0x82, 4, sel[k - 1] if k else 0)
    poke(c, 0x4c5e58, 4, sel[0] if sel else 0)
    poke(c, 0x4c616c, 4, len(sel))
    poke(c, 0x4c6178, 4, 0 if not sel else sel[0] if len(sel) == 1 else 0x801)
    poke(c, 0x4c5f70, 2, rng.choice(sel + [0]) if sel else rng.choice([0, IDS[0]]))
    return sel

VKS = ([0x41 + k for k in range(26)] * 3 + [0x30 + k for k in range(10)] + [0x70 + k for k in range(12)] +
       [8, 8, 0xd, 0xd, 0x1b, 0x1b, 0x20, 0x23, 0x24, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0, 0xdb, 0xdc, 0xdd, 0xde, 0x13, 0x2d])

cases = []
for i in range(700):
    c = dict(kind='key', vk=rng.choice(VKS), pokes=[]); seed(c); cases.append(c)
for i in range(300):
    c = dict(kind='key', vk=rng.choice([0x41 + k for k in range(26)]), pokes=[]); sel = seed(c)
    poke(c, 0x4c5e68, 4, 0); poke(c, 0x4dc878, 1, 0); poke(c, 0x4c6190, 4, 0); poke(c, 0x4c6194, 4, 0)
    poke(c, 0x4c94b8, 4, rng.choice([0, 0, 2]))
    if not sel:
        e = rng.choice(local_units[:24])
        poke(c, BASE + 640 * e + 0x56, 4, (struct.unpack_from('<I', q.get(BASE + 640 * e + 0x56, 4))[0] & ~0x25) | 1)
        poke(c, BASE + 640 * e + 0x13a, 4, rng.choice([0, 0, 0xb]))
        poke(c, 0x4c5e58, 4, e); poke(c, 0x4c616c, 4, 1); poke(c, 0x4c6178, 4, e)
    cases.append(c)
for i in range(60):
    c = dict(kind='keyup', vk=rng.choice([0xdb, 0xdd, 0x4e, 0x59, 0x41, 0x30]), sys=rng.choice([0, 1]), pokes=[]); seed(c); cases.append(c)
for i in range(80):
    c = dict(kind='rpress', pokes=[]); seed(c)
    c['x'] = rng.choice([536, 537, 560, 590, 591, rng.randrange(0, 640)]); c['y'] = rng.choice([24, 25, 50, 78, 79, rng.randrange(0, 480)])
    cases.append(c)
for i in range(300):
    c = dict(kind='rrelease', pokes=[]); sel = seed(c)
    c['x'] = rng.choice([100, 300, 488, 489, 560, 600]); c['y'] = rng.choice([50, 100, 300])
    c['hover'] = rng.choice([0, 0] + sel + IDS[:3])
    cases.append(c)

def tail():
    s = 'movl %eax,%ebx\nmovb $0xee,%al\noutb %al,$0xe9\n' + out_dword('%ebx')
    for a, n in GLOBALS: s += dump(a, n)
    s += dump(0x4c3020, 360)
    for e in IDS:
        for off in FIELDS: s += dump(BASE + 640 * e + off, 4)
    return s

def body(c):
    s = ''.join(mov(a, v, size) for a, size, v in c['pokes'])
    k = c['kind']
    if k == 'key':
        s += (f"pushl ${c['vk']}\npushl $0\ncall 1f\njmp 2f\n1: subl $4,%esp\npushl %ebx\npushl %esi\npushl %edi\npushl %ebp\n"
              f"movl $0x476fa3,%eax\njmp *%eax\n2: addl $8,%esp\n")
    elif k == 'keyup':
        s += f"pushl ${c['sys']}\npushl ${c['vk']}\nmovl $0x4747f0,%eax\ncall *%eax\naddl $8,%esp\n"
    elif k == 'rpress':
        s += mov('0x206600', c['x'], 2) + mov('0x206602', c['y'], 2)
        s += f"pushl $0\nmovl $0x476a80,%eax\ncall *%eax\naddl $4,%esp\n"
    else:
        s += mov('0x206604', c['hover'], 2)
        s += f"pushl ${(c['y'] << 16) | c['x']}\npushl $0\nmovl $0x4741e0,%eax\ncall *%eax\naddl $8,%esp\n"
    return s + tail()

TAGS = {0xb8: ('redraw', 1), 0xc0: ('post', 5), 0x55: ('speed', 1), 0x1f: ('music', 1), 0xcb: ('musicName', 2),
        0x41: ('shot', 0), 0x27: ('overlay', 1), 0x97: ('sound', 4), 0xd0: ('cursor', 0), 0xd4: ('cursor2', 0),
        0xff: ('box', 1), 0xe0: ('bar', 2), 0xe5: ('spell', 2), 0xe6: ('build', 2), 0xec: ('ability', 2)}
BATCH = 12
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    data = q.run(''.join(body(c) for c in batch), setup=False, timeout=180)
    pos = 0
    for c in batch:
        events = []
        while data[pos] != 0xee:
            tag = data[pos]; pos += 1
            if tag in TAGS:
                name, n = TAGS[tag]
                events.append([name] + list(struct.unpack_from(f'<{n}i', data, pos))); pos += 4 * n
            elif tag == 0xac:
                d = struct.unpack_from('<i', data, pos)[0]; pos += 4
                end = data.index(0, pos); events.append(['line', d, list(data[pos:end])]); pos = end + 1
            elif tag in (0x3c, 0x3d):
                a, b, n = struct.unpack_from('<3i', data, pos); pos += 12
                events.append(['send', tag, a, b, list(data[pos:pos + n])]); pos += n
            else:
                raise SystemExit(f'unexpected byte {tag:#x} at {pos - 1} in {c["kind"]}')
        pos += 1
        c['eax'] = struct.unpack_from('<i', data, pos)[0]; pos += 4
        g = {}
        for a, n in GLOBALS:
            g[hex(a)] = list(data[pos:pos + n]) if n > 4 else int.from_bytes(data[pos:pos + n], 'little', signed=True); pos += n
        c['globals'] = g
        c['groups'] = list(struct.unpack_from('<180h', data, pos)); pos += 360
        c['entities'] = {str(e): list(struct.unpack_from('<4i', data, pos + 16 * k)) for k, e in enumerate(IDS)}; pos += 16 * len(IDS)
        c['events'] = events
    assert pos == len(data), (pos, len(data))

out = Path(__file__).with_name('movement').joinpath('original-key-input.json')
out.write_text(json.dumps({'ids': IDS, 'cases': cases}, separators=(',', ':')) + '\n')
from collections import Counter
print('wrote', len(cases), 'cases;', Counter(e[0] for c in cases for e in c['events']))
