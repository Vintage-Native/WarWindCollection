"""D2 under QEMU: the options handler 0x41a9d0 (campaign screen, in-mission Options, sound / game options, confirm box).

Runs the original routines with hooks on the drawing primitives and the outside calls, and writes
movement/original-d2.json.
No level is loaded (setup=False); 0x41f430's allocations come from a bump region.

Sections:
- register  each registration routine (0x420000, 0x41f6e0, 0x41efe0 with and without byte 0x4c603c, 0x41f9c0 at several
            (X78, Y74), 0x41fd60, 0x4201b0) from an empty list; the list 0x4bbe50 and the globals afterwards.
- draw      0x41ad80 over seeded states (campaign screen and its panels, Options list, sound, game, goal, tutorial
            goal, confirm box): every hooked call in order. 0x44c920 / 0x44c780 are logging stand-ins that return
            the case's queued line counts.
- input     sequences of 0x41eaf0 (press), 0x41cbf0 (tick), 0x41d810 (release) and 0x41d370 (key) with the cursor
            0x44c240 and the clock 0x449050 set per event; the outside calls each event makes and the state after it.
            The save / load (ids 0x13, 1) and cinematics (5) paths are D3 / D4 and are not driven.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

HOOKS = 0x205000          # hook code, 0x80 bytes per tag
RBUF = 0x206800           # 0x448df0 buffers (8 × 64)
QPTR, QDATA = 0x206c00, 0x206c10  # return-value queue for the wrap stand-ins
CURSOR, NOW, TIPS, PLAYING = 0x206bf0, 0x206bf4, 0x206bf8, 0x206bfc
STUBS = 0x204000

def jmp(src, dst): q.put(src, b'\xe9' + struct.pack('<i', dst - src - 5))
def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
def storeb(a, v): return f'movb ${v & 0xff},{a}\n'
def storew(a, v): return f'movw ${v & 0xffff},{a}\n'
def dump(a, n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def call(addr, *args):
    s = ''.join(f'push ${a & 0xffffffff}\n' for a in reversed(args))
    return s + f'mov ${addr},%eax\ncall *%eax\nadd ${4 * len(args)},%esp\n'
def mark(tag): return f'mov ${tag},%al\noutb %al,$0xe9\n'

NARGS, STRS = {}, {}
def hook(addr, tag, nargs, strings=(), ret=None, queue=False, stdcall=0):
    NARGS[tag] = nargs; STRS[tag] = len(strings)
    code = f'pushal\nmov ${tag},%al\noutb %al,$0xe9\n'
    if nargs:
        code += f'lea 36(%esp),%esi\nmov ${nargs * 4},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
    for k in strings:
        code += f'mov {36 + 4 * k}(%esp),%esi\n2: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 2b\n'
    code += 'popal\n'
    if queue:
        code += f'mov {QPTR},%edx\nmov (%edx),%eax\nadd $4,%edx\nmov %edx,{QPTR}\n'
    elif ret is not None:
        code += f'mov ${ret & 0xffffffff},%eax\n'
    code += f'ret ${stdcall}' if stdcall else 'ret'
    target = HOOKS + tag * 0x80
    blob = q.assemble(code)
    assert len(blob) <= 0x80, (tag, len(blob))
    q.put(target, blob)
    if addr is not None: jmp(addr, target)
    return target

# Drawing.
hook(0x44be50, 1, 5)                  # spr(res, frame, x, y, flag)
hook(0x44c490, 2, 2)                  # pos(x, y)
hook(0x44c560, 4, 0, strings=(0,))    # txt(str)
hook(0x44c590, 5, 1)                  # txtr(res)
hook(0x44c460, 6, 1, ret=0)           # font(res)
hook(0x44c6d0, 7, 3, strings=(3,))    # txtc(x, y, w, str)
hook(0x419b50, 8, 5)                  # panel(bank, x, y, rows, cols)
hook(0x4497e0, 9, 4)                  # sfx(res, 0, atten, 0)
hook(0x44c920, 17, 5, strings=(5,), queue=True)  # wrap6(mode, x, y, lh, w, str)
hook(0x44c780, 18, 7, strings=(7,), queue=True)  # wrap(first, max, mode, x, y, lh, w, str)
# Outside calls.
hook(0x481f80, 19, 1)                 # music
hook(0x449c50, 20, 1)                 # music attenuation
hook(0x449c10, 21, 1)                 # sfx attenuation
hook(0x465530, 22, 1)                 # speed tables
hook(0x448cb0, 23, 2, strings=(0,))   # registry write(name, value)
hook(0x499590, 24, 1)                 # tips write
hook(0x46ccd0, 25, 0)                 # the world under the panel
hook(0x44c950, 26, 1)                 # install handler
hook(0x44a280, 27, 1)                 # palette
hook(0x4a7960, 28, 1)                 # srand
hook(0x465b70, 29, 0)                 # end of mission
hook(0x4829f0, 30, 1)                 # reload scenario
hook(0x4208a0, 33, 1)                 # credits
hook(0x494110, 35, 0)                 # F9
hook(0x4a2d50, 31, 0, ret=0)          # save dialog (not driven; D3)
hook(0x4a2e90, 32, 0, ret=0)          # load dialog (not driven; D3)
POST = hook(None, 42, 4, stdcall=16)  # PostMessageA(hwnd, WM_CLOSE, 0, 0) through the import slot 0x8f55b8
q.put(0x8f55b8, struct.pack('<I', POST))
# Silent Win32 import stubs (stdcall, no log): the Load/Save button paths call GetCurrentDirectoryA 0x8f54e0 (8),
# SetCurrentDirectoryA 0x8f54e4 (4), LoadCursorA 0x8f55c4 (8, returns 0) and SetCursor 0x8f55f4 (4) around the file
# dialogs (D3, not driven here).
for k, (slot, pop) in enumerate(((0x8f54e0, 8), (0x8f54e4, 4), (0x8f55c4, 8), (0x8f55f4, 4))):
    stub = HOOKS + (60 + k) * 0x80
    q.put(stub, q.assemble(f'xor %eax,%eax\nret ${pop}'))
    q.put(slot, struct.pack('<I', stub))
for a in (0x44cef0, 0x44c380, 0x44c3d0, 0x44c420, 0x44c430, 0x44c260, 0x4a7b60, 0x449730, 0x419850, 0x4940d0,
          0x46ad80, 0x44d100, 0x4a2f90, 0x4a2fc0):
    q.put(a, b'\xc3')
q.put(0x44c240, q.assemble(f'mov 4(%esp),%eax\nmov {CURSOR},%edx\nmov %edx,(%eax)\nret'))
q.put(0x449050, q.assemble(f'mov {NOW},%eax\nret'))
q.put(0x4994c0, q.assemble(f'mov {TIPS},%eax\nret'))
q.put(0x449770, q.assemble(f'mov {PLAYING},%eax\nret'))
q.put(0x4493e0, q.assemble('mov $1,%eax\nret'))
# 0x41f430's allocations: a zeroed bump region from 0xc00000 (as check-c8.py).
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
jmp(0x4488d0, 0x200400)
# 0x448df0(id): "R" + 8 hex digits in eight rotating buffers.
q.put(STUBS, q.assemble(f'''push %ebx
push %edi
mov 12(%esp),%edx
mov 0x206ff8,%eax
inc %eax
mov %eax,0x206ff8
and $7,%eax
shl $6,%eax
lea {RBUF}(%eax),%edi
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
movb $0,(%edi)
mov %ebx,%eax
pop %edi
pop %ebx
ret'''))
jmp(0x448df0, STUBS)

rng = random.Random(0xd2)

def reader(data):
    pos = [0]
    def u8():
        v = data[pos[0]]; pos[0] += 1; return v
    def i32():
        v = struct.unpack_from('<i', data, pos[0])[0]; pos[0] += 4; return v
    def cstr():
        end = data.index(0, pos[0]); s = bytes(data[pos[0]:end]).decode('latin1'); pos[0] = end + 1; return s
    def peek(): return data[pos[0]]
    return u8, i32, cstr, peek, pos

def calls_until(u8, i32, cstr, peek, end):
    out = []
    while peek() != end:
        tag = u8()
        args = [i32() for _ in range(NARGS[tag])]
        strs = [cstr() for _ in range(STRS[tag])]
        out.append([tag, args, strs])
    u8()
    return out

# ---- the state ----
D_FIELDS = [0x4c6d3c, 0x4c6d40, 0x4bbe58, 0x4bbe44, 0x4bbe4c, 0x4bbe5c, 0x4bbe60, 0x4bbe64, 0x4bbe68, 0x4bbe6c,
            0x4bbe70, 0x4bbdc8, 0x4c6154, 0x4bbe78, 0x4bbe74, 0x4d3f80, 0x4d4000, 0x4bbe94, 0x4d4008, 0x4bbe54,
            0x4bbdfc, 0x4bbe00, 0x4bbe04, 0x4bbe08, 0x4bbdcc, 0x4bbdd0, 0x4bbdc0, 0x4b3034, 0x579450]
B_FIELDS = [0x4d3ffc, 0x4d400c, 0x4bbdd4, 0x4bbdd8, 0x4bbddc, 0x4bbde0, 0x4bbde4, 0x4bbde8, 0x4bbdec, 0x4bbdf0,
            0x4bbdf4, 0x4bbdf8]
LIST_WALK = '''mov 0x4bbe50,%ebx
1: test %ebx,%ebx
jz 2f
mov $0xfe,%al
outb %al,$0xe9
mov %ebx,%esi
mov $14,%ecx
3: lodsb
outb %al,$0xe9
loop 3b
mov 14(%ebx),%ebx
jmp 1b
2: mov $0xfd,%al
outb %al,$0xe9
'''
def state_dump():
    s = ''.join(dump(a, 4) for a in D_FIELDS) + ''.join(dump(a, 1) for a in B_FIELDS)
    s += dump(0x4d3f94, 2) + dump(0x4bbd50, 52) + dump(0x4bbd88, 52) + dump(0x4d3f98, 12)
    return s + LIST_WALK

def read_state(u8, i32, cstr, peek):
    st = {'d': [i32() for _ in D_FIELDS], 'b': [u8() for _ in B_FIELDS]}
    st['w'] = struct.unpack('<h', bytes([u8(), u8()]))[0]
    st['options'] = [i32() for _ in range(13)]
    st['snapshot'] = [i32() for _ in range(13)]
    raw = bytes(u8() for _ in range(12))
    st['prompt'] = raw.split(b'\0')[0].decode('latin1')
    lst = []
    while True:
        t = u8()
        if t == 0xfd: break
        assert t == 0xfe
        rec = bytes(u8() for _ in range(14))
        lst.append(list(struct.unpack('<5HI', rec)))
    st['list'] = lst
    return st

OPT_ADDR = [0x4bbd50 + 4 * i for i in range(13)]
def seed(c):
    """The case's globals, then its registration calls, then the post-registration globals."""
    s = store(0x4bbe50, 0) + store(0x4bbe48, 0) + store(0x4bbe94, 0)
    for a, v in c.get('d', {}).items(): s += store(int(a), v)
    for a, v in c.get('b', {}).items(): s += storeb(int(a), v)
    for i, v in enumerate(c['options']): s += store(OPT_ADDR[i], v)
    for i, v in enumerate(c.get('snapshot', c['options'])): s += store(0x4bbd88 + 4 * i, v)
    s += storeb(0x4c603c, c.get('food', 0)) + store(TIPS, c.get('tips', 1)) + store(PLAYING, c.get('playing', 0))
    for r in c.get('register', []): s += call(r)
    for a, v in c.get('post', {}).items(): s += store(int(a), v)
    for a, v in c.get('postb', {}).items(): s += storeb(int(a), v)
    if 'confirm' in c: s += call(0x419210, c['confirm'])
    if 'w' in c: s += storew(0x4d3f94, c['w'])
    s += store(QPTR, QDATA) + ''.join(store(QDATA + 4 * i, v) for i, v in enumerate(c.get('queue', [7] * 16)))
    return s

def run_cases(cases, body_for, parse_for, batch=12, label=''):
    for start in range(0, len(cases), batch):
        chunk = cases[start:start + batch]
        body = ''.join(body_for(c) for c in chunk)
        data = q.run(body, setup=False, timeout=300)
        u8, i32, cstr, peek, pos = reader(data)
        for c in chunk:
            parse_for(c, u8, i32, cstr, peek)
        assert pos[0] == len(data), (label, pos[0], len(data))
    print(label, len(cases), 'cases ok', flush=True)

def rand_options():
    return [rng.choice([0, 1]), rng.choice([0, 1]), rng.choice([0, 1, 31, 63, 64, rng.randrange(65)]),
            rng.choice([0, 33, 64, rng.randrange(65)]), rng.randrange(8), rng.randrange(6), rng.randrange(6),
            rng.randrange(6), rng.choice([0, 1]), rng.choice([0, 1]), rng.choice([0, 1]), rng.choice([0, 1]),
            rng.choice([0, 1])]

CAMPAIGN_B = [0x4bbdd4, 0x4bbdd8, 0x4bbddc, 0x4bbde0, 0x4bbde4, 0x4bbde8, 0x4bbdec, 0x4bbdf0, 0x4bbdf4, 0x4bbdf8]
def campaign_bytes(panel=None):
    b = {a: rng.choice([0, 1]) for a in CAMPAIGN_B}
    if panel is not None:
        b[0x4bbdd8] = 1 if panel else 0
    return b

def script_globals():
    f, m = rng.randrange(1, 5), rng.randrange(12)
    return {0x8ee7ea: f, 0x4b3034: m}

result = {}

# ---- register ----
reg_cases = []
for r in (0x420000, 0x41f6e0, 0x41fd60):
    reg_cases.append(dict(options=rand_options(), register=[r]))
for food in (0, 1):
    for _ in range(3):
        reg_cases.append(dict(options=rand_options(), food=food, register=[0x41efe0],
                              d={0x4bbe7c: rng.choice([0x86, rng.randrange(0, 300)]),
                                 0x4bbe80: rng.choice([0x1e, rng.randrange(0, 200)])}))
for _ in range(6):
    reg_cases.append(dict(options=rand_options(), register=[0x41f9c0],
                          d={0x4bbe78: rng.choice([0x90, 0x148, rng.randrange(0, 400)]),
                             0x4bbe74: rng.choice([0x19, rng.randrange(0, 200)])}))
for x in (0x90, 0x148, 0x10):
    reg_cases.append(dict(options=rand_options(), register=[0x4201b0], d={0x4bbe78: x, 0x4b3038: 0}))
def reg_body(c): return seed(c) + mark(0xee) + state_dump() + mark(0xef)
def reg_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee)
    c['calls'] = calls
    c['state'] = read_state(u8, i32, cstr, peek)
    assert u8() == 0xef
run_cases(reg_cases, reg_body, reg_parse, label='register')
result['register'] = reg_cases

# ---- draw ----
def draw_case():
    k = rng.randrange(9)
    c = dict(options=rand_options(), food=rng.choice([0, 1]), tips=rng.choice([0, 1]), playing=rng.choice([0, 1]),
             queue=[rng.randrange(0, 30) for _ in range(16)])
    d = {0x4b3038: 0}
    d.update(script_globals())
    if k <= 2:   # the campaign screen, with a panel in 1 / 2
        c['register'] = [0x420000] + ([0x41fd60] if k == 1 else [0x41f6e0] if k == 2 else [0x41ffe0])
        c['b'] = campaign_bytes(panel=k != 0)
        d.update({0x4bbdfc: rng.randrange(0, 40), 0x4bbe00: rng.randrange(0, 40), 0x4bbe04: rng.randrange(-3, 40)})
        if k == 0 and rng.random() < 0.3: c['confirm'] = 0xf; c['w'] = rng.choice([0, 1, 2])
    elif k == 3:  # the in-mission Options list with a hover
        d[0x4bbe78] = rng.choice([0x90, 0x148])
        c['register'] = [0x4201b0]
        c['post'] = {0x4bbe4c: rng.choice([-1, 0x13, 1, 0xd, 0xe, 0x10, 0x11, 7, 0x14, 0xf, 0x21])}
    elif k == 4:  # sound options
        d.update({0x4c6d3c: 6, 0x4bbe78: rng.choice([0x90, 0x148, rng.randrange(0, 300)]), 0x4bbe74: rng.choice([0x19, 40])})
        c['register'] = [0x41f9c0]
        c['post'] = {0x4bbe44: rng.choice([-1, 0x21, 0x22, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x30]),
                     0x4bbe60: rng.choice([0, 0, 1, 3])}
    elif k == 5:  # game options
        d.update({0x4c6d3c: 6})
        c['register'] = [0x41efe0]
        c['post'] = {0x4bbe44: rng.choice([-1, 0x21, 0x22, 0x39, 0x3a, 0x3c, 0x3e, 0x41, 0x44])}
    elif k == 6:  # the goal (sub-mode 5)
        d.update({0x4c6d3c: 6, 0x4bbe78: rng.choice([0x90, 0x148, rng.randrange(0, 0x12d)])})
        c['register'] = [0x4201b0]
        c['post'] = {0x4bbe58: 5}
        c['b'] = {0x4c5cec: rng.choice([0, 0, 1])}
        d[0x4b3034] = rng.randrange(0, 12)
    elif k == 7:  # the confirm box over the Options list
        d[0x4bbe78] = 0x90
        c['register'] = [0x4201b0]
        c['confirm'] = rng.choice([7, 0xf, 0x10]); c['w'] = rng.choice([0, 1, 2, 3])
    else:         # sound / game panels of the campaign screen without the campaign controls
        c['register'] = [0x420000, rng.choice([0x41fd60, 0x41f6e0])]
        c['b'] = campaign_bytes(panel=True)
        c['post'] = {0x4bbe44: rng.choice([-1, 0x2a, 0x2d, 0x39, 0x3a])}
    c['d'] = d
    return c
draw_cases = [draw_case() for _ in range(160)]
def draw_body(c): return seed(c) + mark(0xee) + state_dump() + mark(0xed) + call(0x41ad80) + mark(0xef) + state_dump() + mark(0xec)
def draw_parse(c, u8, i32, cstr, peek):
    calls_until(u8, i32, cstr, peek, 0xee)
    c['before'] = read_state(u8, i32, cstr, peek)
    assert u8() == 0xed
    c['calls'] = calls_until(u8, i32, cstr, peek, 0xef)
    c['after'] = read_state(u8, i32, cstr, peek)
    assert u8() == 0xec
run_cases(draw_cases, draw_body, draw_parse, label='draw')
result['draw'] = draw_cases

# ---- input ----
def in_rect(rec):
    l, t, r, b = rec[:4]   # interior points: neighbouring rows share their edges (0x41cb90 is inclusive)
    return [rng.randrange(l + 1, r), rng.randrange(t + 1, b)]

def input_case():
    k = rng.randrange(5)
    c = dict(options=rand_options(), food=rng.choice([0, 1]), tips=rng.choice([0, 1]), playing=rng.choice([0, 1]),
             queue=[rng.randrange(0, 30) for _ in range(64)])
    d = {0x4b3038: 0, 0x4bbdc8: 0, 0x4c6154: 0}
    d.update(script_globals())
    if k == 0:   # campaign
        c['register'] = [0x420000, 0x41ffe0]
        c['b'] = campaign_bytes(panel=False)
        d.update({0x4bbdfc: rng.randrange(0, 40), 0x4bbe00: rng.randrange(0, 40), 0x4bbe04: rng.randrange(0, 10)})
        ids = [0, 2, 0xa, 0xe, 0xf, 0x12, 0x15, 0x1f, 0x20, 4]
    elif k == 1:  # campaign with a panel
        c['register'] = [0x420000, rng.choice([0x41fd60, 0x41f6e0])]
        c['b'] = campaign_bytes(panel=True)
        c['b'][0x4bbddc] = 1 if c['register'][1] == 0x41fd60 else 0
        c['b'][0x4bbde0] = 1 - c['b'][0x4bbddc]
        ids = [0, 0xa, 0xe, 0xf, 0x12, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2d, 0x30, 0x35, 0x39, 0x3a, 0x3c, 0x3d,
               0x41, 0x42, 0x43, 0x3f, 0x40, 0x44, 0x46, 0x47, 0x4c, 0x4d]
    elif k == 2:  # the Options list
        d.update({0x4c6d3c: 5})
        c['register'] = [0x4201b0]
        d[0x4bbe78] = 0x90
        ids = [0xd, 0xe, 0x10, 0x11, 7, 0x14, 0xf]
    elif k == 3:  # sound
        d.update({0x4c6d3c: 6, 0x4bbe78: 0x90, 0x4bbe74: 0x19})
        c['register'] = [0x41f9c0]
        ids = list(range(0x25, 0x37)) + [0x21, 0x22]
    else:         # game
        d.update({0x4c6d3c: 6})
        c['register'] = [0x41efe0]
        ids = list(range(0x39, 0x4e)) + [0x21, 0x22]
    c['d'] = d
    return c, ids

def event_list(c, ids):
    """Events against the registered list; positions come from the captured registration."""
    return [rng.choice(ids) for _ in range(rng.randrange(1, 7))]

input_cases = []
for _ in range(220):
    c, ids = input_case()
    c['picks'] = event_list(c, ids)
    input_cases.append(c)

# The rectangles come from a registration run first (the same routines from the same state).
def pre_body(c): return seed(c) + mark(0xee) + state_dump() + mark(0xef)
def pre_parse(c, u8, i32, cstr, peek):
    calls_until(u8, i32, cstr, peek, 0xee)
    c['_list'] = read_state(u8, i32, cstr, peek)['list']
    assert u8() == 0xef
run_cases(input_cases, pre_body, pre_parse, label='input-layout')

def build_events(c):
    recs = {rec[4]: rec for rec in c['_list']}
    events, now = [], 1000
    for pid in c['picks']:
        rec = recs.get(pid)
        x, y = in_rect(rec) if rec else [rng.randrange(0, 640), rng.randrange(0, 480)]
        now += rng.choice([16, 30, 81, 200])
        events.append(['press', x, y, now])
        drag = pid in (0x2d, 0x2e, 0x41, 0x42, 0x43)
        for _ in range(rng.choice([2, 4, 6, 8] if drag else [0, 0, 1, 2, 4])):   # held: ticks, maybe dragging
            now += rng.choice([20, 50, 80, 81, 120])   # 80: the hold step's unsigned `now > t + 0x50` edge
            dx = rng.randrange(-90, 90) if drag else rng.choice([0, 0, rng.randrange(-80, 80)])
            events.append(['tick', x + dx, y, now])
        if rng.random() < 0.1:
            x, y = rng.randrange(0, 640), rng.randrange(0, 480)  # released elsewhere
        events.append(['release', x, y, now])
        r = rng.random()
        if r < 0.15:   # the confirm box: Yes / No / outside, by hover then press and release
            choice = rng.choice([(0x110, 0x100), (0x160, 0x100), (0x110, 0x118), (10, 10)])
            events += [['tick', choice[0], choice[1], now + 5], ['press', choice[0], choice[1], now + 6],
                       ['release', choice[0], choice[1], now + 7]]
        elif r < 0.25:
            events.append(['key', rng.choice([0x1b, 0x0d, 0x78, 0x41]), 0, now])
        elif r < 0.4:
            events.append(['tick', rng.randrange(0, 640), rng.randrange(0, 480), now + 3])
    c['events'] = events
for c in input_cases: build_events(c)

def ev_code(e):
    kind, x, y, now = e
    s = store(CURSOR, (y & 0xffff) << 16 | (x & 0xffff)) + store(NOW, now)
    if kind == 'press': s += call(0x41eaf0, (y & 0xffff) << 16 | (x & 0xffff))
    elif kind == 'release': s += call(0x41d810, 0, (y & 0xffff) << 16 | (x & 0xffff))
    elif kind == 'tick': s += call(0x41cbf0)
    else: s += call(0x41d370, x)
    return s
def input_body(c):
    s = seed(c) + mark(0xee) + state_dump() + mark(0xed)
    for e in c['events']:
        s += ev_code(e) + mark(0xef) + state_dump() + mark(0xec)
    return s + mark(0xeb)
def input_parse(c, u8, i32, cstr, peek):
    calls_until(u8, i32, cstr, peek, 0xee)
    c['before'] = read_state(u8, i32, cstr, peek)
    assert u8() == 0xed
    steps = []
    for _ in c['events']:
        calls = calls_until(u8, i32, cstr, peek, 0xef)
        steps.append({'calls': calls, 'state': read_state(u8, i32, cstr, peek)})
        assert u8() == 0xec
    assert u8() == 0xeb
    c['steps'] = steps
    del c['_list']
run_cases(input_cases, input_body, input_parse, batch=8, label='input')
result['input'] = input_cases

out = Path(__file__).resolve().parent / 'movement' / 'original-d2.json'
out.write_text(json.dumps(result, separators=(',', ':')) + '\n')
print('wrote', out, len(reg_cases), 'registrations,', len(draw_cases), 'draws,', len(input_cases), 'input sequences,',
      sum(len(c['events']) for c in input_cases), 'events')
