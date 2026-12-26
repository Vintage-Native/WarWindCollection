"""B6: the original chat line / cheat routines under QEMU.

  hash    0x479070(text, limit)          eax
  eval    0x479190(text, sender)         the 0x46acc0 line, sight / 0x47bbc0 calls, player fields, globals
  submit  0x479630(text)                 as eval, plus the 0x443c10 / 0x443d60 packets
0x448df0(id) returns "R" + the id's low byte in hex; 0x46acc0, 0x483090, 0x483070, 0x483660, 0x482ee0, 0x47bbc0,
0x443c10 and 0x443d60 are loggers. Texts are written to 0x206000 + 64·k.
Writes movement/original-cheats.json.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

def stub(address, target):
    q.put(address, b'\xe9' + struct.pack('<i', target - address - 5))

def out_dword(src):
    return f'movl {src},%eax\n' + 'outb %al,$0xe9\nshrl $8,%eax\n' * 3 + 'outb %al,$0xe9\n'

# 0x448df0(id): returns the string at 0x205f00 + 4·(id & 0xff) - only ids 0x800003c1/c2/ea/eb are used.
for low in (0xc1, 0xc2, 0xea, 0xeb):
    q.put(0x205c00 + 4 * low - 0x300, b'R' + bytes(f'{low:02x}', 'ascii') + b'\0')
q.put(0x205000, q.assemble('movl 4(%esp),%eax\nandl $0xff,%eax\nleal 0x205900(,%eax,4),%eax\nret'))
stub(0x448df0, 0x205000)
# 0x46acc0(line, duration): 0xac, duration dword, the bytes and their NUL.
q.put(0x205100, q.assemble('pushl %esi\nmovb $0xac,%al\noutb %al,$0xe9\n' + out_dword('12(%esp)') +
                           'movl 8(%esp),%esi\n1: lodsb\noutb %al,$0xe9\ntestb %al,%al\njnz 1b\npopl %esi\nret'))
stub(0x46acc0, 0x205100)
# Sight helpers: 0x5c and a code byte.
for code, address in enumerate((0x483090, 0x483070, 0x483660, 0x482ee0)):
    q.put(0x205200 + 16 * code, q.assemble(f'movb $0x5c,%al\noutb %al,$0xe9\nmovb ${code},%al\noutb %al,$0xe9\nret'))
    stub(address, 0x205200 + 16 * code)
# 0x47bbc0(a, b, c, d): 0xbb and four dwords.
q.put(0x205300, q.assemble('movb $0xbb,%al\noutb %al,$0xe9\n' + ''.join(out_dword(f'{4 * k}(%esp)') for k in (1, 2, 3, 4)) + 'ret'))
stub(0x47bbc0, 0x205300)
# 0x443c10 / 0x443d60(kind, target, buffer, length): tag, kind, target, length, then the bytes.
for tag, address, at in ((0x3c, 0x443c10, 0x205400), (0x3d, 0x443d60, 0x205500)):
    q.put(at, q.assemble(f'pushl %esi\npushl %ecx\nmovb ${tag},%al\noutb %al,$0xe9\n' + out_dword('12(%esp)') +
                         out_dword('16(%esp)') + out_dword('24(%esp)') +
                         'movl 20(%esp),%esi\nmovl 24(%esp),%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopl %ecx\npopl %esi\nret'))
    stub(address, at)

rng = random.Random(61)
PLAYER = 0x8ee0de
FIELDS = [0x2f2, 0x2f6, 0x30a, 0x30e, 0x31e, 0x322, 0x326, 0x32e]
GLOBALS = [(0x4c5e7c, 4), (0x4c5fa4, 1), (0x4c5fa8, 1), (0x4c5fac, 1), (0x4c5fb4, 1), (0x4c617c, 4), (0x4c6184, 4)]
CHEATS = ['!aaao{}{y', '!aaaaaas|', '!aaaa~{}{}', '!aaaaaaaaaaa{{}}u', '!aaaaaaat{{{{{{|}{', '!aa{{{{{{{|}',
          '!aaaaaaaaaaai{{{||}{~', '!aaaaaaaaaaaa{{{d', '!aaaa~v{z']

def mov(a, v, size=4):
    v &= (1 << (8 * size)) - 1
    return {1: f'movb ${v},{a}\n', 2: f'movw ${v},{a}\n', 4: f'movl ${v},{a}\n'}[size]

def dump(a, n):
    return f'movl ${a},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'

def variant(s):
    """Mixed case of a cheat (the hash upper-cases), sometimes with a trailing NUL-separated tail."""
    return ''.join(ch.upper() if ch.isalpha() and rng.random() < 0.5 else ch for ch in s)

def text_for():
    r = rng.random()
    if r < 0.6:
        return variant(rng.choice(CHEATS)).encode()
    if r < 0.75:
        return b'!' + bytes(rng.randrange(0x20, 0x7f) for _ in range(rng.randrange(0, 10)))
    if r < 0.85:
        return bytes(rng.randrange(0x20, 0x7f) for _ in range(rng.randrange(0, 12)))
    return rng.choice([b'', b'!', b'hello there', b'!\xe9\xff\x80a', b'\xe0abc'])

def seed(c):
    p = c['pokes']
    p.append((0x4b3038, 4, rng.choice([0, 0, 1, 1, 2])))
    p.append((0x4b7a70, 4, rng.choice([1, 1, 2, 3, 4])))
    p.append((0x4b3034, 4, rng.choice([0, 1, 4, 0xb, 0xb, 5, 12, rng.randrange(0, 13)])))
    p.append((0x4b3044, 1, rng.choice([0, 1])))
    p.append((0x4c5e7c, 4, rng.choice([0, 2, 0x10])))
    for a, n in GLOBALS[1:]:
        p.append((a, n, rng.choice([0, 0, 1]) if n == 1 else 0))
    for side in range(0, 5):
        base = PLAYER + 1762 * side
        for off in FIELDS[:-1]:
            p.append((base + off, 4, rng.choice([0, 1, 100, 4999, 5000, 0x7fffff00, -5, rng.randrange(-10**6, 10**6)])))
        p.append((base + 0x32e, 4, rng.choice([0, 1, 0x20, 0x21, 0x23, 0x40000021])))
        name = bytes(rng.randrange(0x41, 0x5b) for _ in range(rng.randrange(0, 10))) + b'\0'
        for k, b in enumerate(name):
            p.append((base + k, 1, b))
    p.append((PLAYER + 1762 + 0x2a, 4, rng.choice([1, 2, 3, 4])))
    for side in range(4):
        p.append((0x8ea661 + 14 * side, 4, rng.randrange(0, 1 << 31)))

cases = []
for i in range(200):
    t = text_for() if rng.random() < 0.7 else b'!' + bytes(rng.randrange(1, 256) for _ in range(rng.randrange(0, 20)))
    cases.append(dict(kind='hash', text=list(t), limit=rng.choice([-1, -1, 0, 1, 3, 5, 100, -2])))
for i in range(300):
    c = dict(kind='eval', text=list(text_for()), sender=rng.choice([1, 2, 3, 4]), pokes=[]); seed(c); cases.append(c)
for i in range(300):
    c = dict(kind='submit', text=list(text_for()), pokes=[]); seed(c); cases.append(c)

def tail():
    s = 'movl %eax,%ebx\nmovb $0xee,%al\noutb %al,$0xe9\n' + out_dword('%ebx')
    for a, n in GLOBALS:
        s += dump(a, n)
    for side in range(5):
        for off in FIELDS:
            s += dump(PLAYER + 1762 * side + off, 4)
    return s

def body(c, slot):
    at = 0x206000 + 64 * slot
    s = ''
    for a, size, v in c.get('pokes', []):
        s += mov(a, v, size)
    k = c['kind']
    if k == 'hash':
        s += f"pushl ${c['limit'] & 0xffffffff}\npushl ${at}\nmovl $0x479070,%eax\ncall *%eax\naddl $8,%esp\n"
    elif k == 'eval':
        s += f"pushl ${c['sender']}\npushl ${at}\nmovl $0x479190,%eax\ncall *%eax\naddl $8,%esp\n"
    else:
        s += f"pushl ${at}\nmovl $0x479630,%eax\ncall *%eax\naddl $4,%esp\n"
    return s + tail()

def take_dword(data, pos):
    return struct.unpack_from('<i', data, pos)[0], pos + 4

BATCH = 25
for start in range(0, len(cases), BATCH):
    batch = cases[start:start + BATCH]
    for slot, c in enumerate(batch):
        q.put(0x206000 + 64 * slot, bytes(c['text']) + b'\0')
    data = q.run(''.join(body(c, slot) for slot, c in enumerate(batch)), setup=False, timeout=120)
    pos = 0
    for c in batch:
        events = []
        while data[pos] != 0xee:
            tag = data[pos]; pos += 1
            if tag == 0xac:
                d, pos = take_dword(data, pos)
                end = data.index(0, pos)
                events.append(['line', d, list(data[pos:end])]); pos = end + 1
            elif tag == 0x5c:
                events.append(['sight', data[pos]]); pos += 1
            elif tag == 0xbb:
                args = list(struct.unpack_from('<4i', data, pos)); pos += 16
                events.append(['bbc0'] + args)
            elif tag in (0x3c, 0x3d):
                kind, pos = take_dword(data, pos); target, pos = take_dword(data, pos); n, pos = take_dword(data, pos)
                events.append(['send', tag, kind, target, list(data[pos:pos + n])]); pos += n
            else:
                raise SystemExit(f'unexpected byte {tag:#x} at {pos - 1} in {c["kind"]}')
        pos += 1
        c['eax'], pos = take_dword(data, pos)
        g = {}
        for a, n in GLOBALS:
            g[hex(a)] = int.from_bytes(data[pos:pos + n], 'little', signed=True); pos += n
        c['globals'] = g
        c['players'] = [list(struct.unpack_from(f'<{len(FIELDS)}i', data, pos + 4 * len(FIELDS) * side)) for side in range(5)]
        pos += 4 * len(FIELDS) * 5
        c['events'] = events
    assert pos == len(data), (pos, len(data))

counts = {}
for c in cases:
    key = c['kind'] + ('' if c['kind'] == 'hash' else f":{c['globals']}")
    counts[c['kind']] = counts.get(c['kind'], 0) + 1
hits = sum(1 for c in cases if c['kind'] != 'hash' and any(e[0] in ('sight', 'bbc0') for e in c['events']))
Path(__file__).with_name('movement').joinpath('original-cheats.json').write_text(json.dumps(cases, separators=(',', ':')) + '\n')
print('wrote', len(cases), 'cases', counts, 'with sight/0x47bbc0 calls:', hits)
