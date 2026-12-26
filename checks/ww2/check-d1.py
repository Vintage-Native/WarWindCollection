"""D1 under QEMU (level 13, local side 1): the end of mission and the in-mission modals.

Runs the original routines with hooks on the drawing primitives and writes movement/original-d1.json.

Sections (each case records the hooked calls in order, the return value and the state dumped afterwards):
- panel     0x419b50(bank, x, y, rows, cols): sprites 0x44be50; [0x4c6d3c] / [0x4bbe94] select the fill-only mode.
- wrap      0x44c780(first, max, mode, x, y, lineHeight, width, str): cursor 0x44c490, text 0x44c5b0 (pointer, n).
            0x44c6a0 / 0x44c640 are stand-ins over a per-case width table (the font metrics).
- summary   0x41a0a0 after the outcome flags, the reason word 0x4c5e6c, 0x4bbe78 and the local player fields.
            0x44c920 is a stand-in that logs its arguments and returns the case's line count.
- objective 0x46da40 (campaign and tutorial), with the real 0x44c920 / 0x44c780 over case strings.
- message   0x46d8f0(e) with the entity text at e + 0x192; the sound 0x4497e0 is logged; side flags P + 0x32e.
- voice     0x424140(e) over every script id of the 0x4c617c table and the message prefixes.
- progress  0x465580 with the registry reads 0x448d40 / writes 0x448cb0 logged.
- wincheck  0x46cfad..0x46d22e (entered mid-function, left by a patch at 0x46d22e); 0x402260, 0x43c030 and
            0x46cc40 are logged stand-ins.
- check     0x402260(side) with 0x4012c0 and 0x43c030 logged stand-ins.
- gate      0x46cc40 over a seeded live list 0x4c60fc; class 0x44e7d0 over types and categories.
- byte      0x44fb30(source, e, …) up to 0x44fbc9 (the scenario byte 0x8cd440).
- cine      0x47c070(f, mission) and 0x47c380(f) with 0x44a9a0 logging the file name.
"""
import json, random, struct
from pathlib import Path
import qemu_probe as q

HOOKS = 0x205000          # hook code, 0x80 bytes per tag
WT = 0x206000             # width table, 256 dwords
RT = 0x206400             # 0x448df0 lookup: (id, pointer) pairs, 0-terminated
RBUF = 0x206800           # 0x448df0 fallback buffers (4 × 64)
QPTR, QDATA = 0x206c00, 0x206c10  # return-value queue for stand-ins
SAVED = 0x206bf0
STR = 0x220000            # case strings
P = lambda side: 0x8ee0de + 1762 * side
E = lambda e: 0x5c8d60 + 640 * e

def jmp(src, dst): q.put(src, b'\xe9' + struct.pack('<i', dst - src - 5))
def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
def storeb(a, v): return f'movb ${v & 0xff},{a}\n'
def storew(a, v): return f'movw ${v & 0xffff},{a}\n'
def dump(a, n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def call(addr, *args):
    s = ''.join(f'push ${a & 0xffffffff}\n' for a in reversed(args))
    return s + f'mov ${addr},%eax\ncall *%eax\nadd ${4 * len(args)},%esp\n'
def mark(tag): return f'mov ${tag},%al\noutb %al,$0xe9\n'
def out_eax(): return 'outb %al,$0xe9\nshr $8,%eax\n' * 3 + 'outb %al,$0xe9\n'

def hook(addr, tag, nargs, strings=(), ret=None, queue=False):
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
    code += 'ret'
    target = HOOKS + tag * 0x80
    blob = q.assemble(code)
    assert len(blob) <= 0x80, (tag, len(blob))
    q.put(target, blob); jmp(addr, target)

# Drawing and support hooks (tags < 0x40).
hook(0x44be50, 1, 5)                  # spr(res, frame, x, y, flag)
hook(0x44c490, 2, 2)                  # pos(x, y)
hook(0x44c5b0, 3, 2)                  # txtn(str, n)
hook(0x44c560, 4, 0, strings=(0,))    # txt(str)
hook(0x44c590, 5, 1)                  # txtr(res)
hook(0x44c460, 6, 1, ret=0)           # font(res)
hook(0x44c6d0, 7, 3, strings=(3,))    # txtc(x, y, w, str)
hook(0x4497e0, 9, 4)                  # sfx(res, 0, atten, 0)
hook(0x448d40, 10, 2, strings=(0,), queue=True)   # registry read(name, default)
hook(0x448cb0, 11, 2, strings=(0,))   # registry write(name, value)
hook(0x402260, 12, 1, queue=True)     # (win-check section)
hook(0x43c030, 13, 5, ret=0)          # post
hook(0x46cc40, 14, 0)                 # side change (win-check section)
hook(0x4012c0, 15, 2, queue=True)     # objective(side − 1, address)
hook(0x44a9a0, 16, 2, strings=(0,))   # play(file, flags)
hook(0x44c920, 17, 6, strings=(5,), queue=True)  # wrap6 stand-in (summary only; restored afterwards)
for a in (0x44c380, 0x44c420, 0x44c3d0, 0x44c430):
    q.put(a, b'\xc3')
q.put(0x449050, q.assemble('mov $0x12345,%eax\nret'))
q.put(0x43a150, q.assemble('mov $0x77,%eax\nret'))
# Width stand-ins over WT.
q.put(0x44c6a0, q.assemble(f'movzbl 4(%esp),%eax\nmov {WT}(,%eax,4),%eax\nret'))
q.put(0x44c640, q.assemble(f'''push %esi
push %edi
push %ebx
xor %ebx,%ebx
mov 16(%esp),%esi
test %esi,%esi
jz 9f
cmpb $0,(%esi)
je 9f
mov 20(%esp),%edi
1: test %edi,%edi
jz 9f
movzbl (%esi),%eax
inc %esi
dec %edi
add {WT}(,%eax,4),%ebx
cmpb $0,(%esi)
jne 1b
9: mov %ebx,%eax
pop %ebx
pop %edi
pop %esi
ret'''))
# 0x448df0(id): the RT table, else "R" + 8 hex digits + ":%d" in four rotating buffers.
res = 0x205f00 - 0x200
q.put(res, q.assemble(f'''push %ebx
push %edi
mov 12(%esp),%edx
mov ${RT},%ebx
3: mov (%ebx),%eax
test %eax,%eax
jz 4f
cmp %edx,%eax
je 5f
add $8,%ebx
jmp 3b
5: mov 4(%ebx),%eax
pop %edi
pop %ebx
ret
4: mov 0x206ff8,%eax
inc %eax
mov %eax,0x206ff8
and $3,%eax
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
movl $0x0064253a,(%edi)
mov %ebx,%eax
pop %edi
pop %ebx
ret'''))
jmp(0x448df0, res)

exe = q.exe
def rd32(va):
    off = q.file_offset(va - 0x400000)
    return struct.unpack_from('<i', exe, off)[0]
script = lambda f, m: rd32(0x4c617c + 4 * (13 * f + m))
tut = lambda m: rd32(0x4c6280 + 4 * m)

rng = random.Random(0xd1)

def reader(data):
    pos = [0]
    def u8():
        v = data[pos[0]]; pos[0] += 1; return v
    def i32():
        v = struct.unpack_from('<i', data, pos[0])[0]; pos[0] += 4; return v
    def cstr():
        end = data.index(0, pos[0]); s = list(data[pos[0]:end]); pos[0] = end + 1; return s
    def peek(): return data[pos[0]]
    return u8, i32, cstr, peek, pos

NARGS = {1: 5, 2: 2, 3: 2, 5: 1, 6: 1, 8: 5, 9: 4, 12: 1, 13: 5, 15: 2, 16: 2, 17: 6, 10: 2, 11: 2, 7: 3, 14: 0}
STRS = {4: 1, 7: 1, 10: 1, 11: 1, 16: 1, 17: 1}

def calls_until(u8, i32, cstr, peek, end):
    out = []
    while peek() != end:
        tag = u8()
        args = [i32() for _ in range(NARGS.get(tag, 0))]
        strs = [cstr() for _ in range(STRS.get(tag, 0))]
        out.append([tag, args, strs])
    u8()
    return out

def run_cases(cases, body_for, parse_for, batch=16, label=''):
    for start in range(0, len(cases), batch):
        chunk = cases[start:start + batch]
        body = ''.join(body_for(c) for c in chunk)
        data = q.run(body, setup=False, timeout=180)
        u8, i32, cstr, peek, pos = reader(data)
        for c in chunk:
            parse_for(c, u8, i32, cstr, peek)
        assert pos[0] == len(data), (label, pos[0], len(data))
    print(label, len(cases), 'cases ok', flush=True)

def widths():
    t = [rng.randrange(3, 13) for _ in range(256)]
    t[0x20] = rng.randrange(2, 9)
    return t
def table_code(t):
    return ''.join(store(WT + 4 * i, v) for i, v in enumerate(t) if v)
def zero_table():
    return f'mov ${WT},%edi\nxor %eax,%eax\nmov $256,%ecx\nrep stosl\n'
def queue_code(values):
    s = store(QPTR, QDATA)
    for i, v in enumerate(values): s += store(QDATA + 4 * i, v)
    return s
def string_code(addr, b):
    data = bytes(b) + b'\0'
    s = ''
    for i in range(0, len(data), 4):
        s += store(addr + i, struct.unpack('<I', data[i:i + 4].ljust(4, b'\0'))[0])
    return s

def text(maxw, words=None):
    alphabet = b'abcdefghABCDEF'
    out = []
    for _ in range(words or rng.randrange(1, 30)):
        if out:
            k = rng.random()
            out += [1] if k < 0.08 else [0x20] * (2 if k < 0.15 else 1)
        w = rng.randrange(1, 9)
        out += [rng.choice(alphabet) if rng.random() > 0.04 else 2 for _ in range(w)]
    return out

def max_word(s, t):
    best = cur = 0
    for c in s + [0x20]:
        if c in (0x20, 1, 0):
            best = max(best, cur); cur = 0
        else:
            cur += t[c]
    return best

result = {}

# ---- panel ----
cases = []
for i in range(120):
    cases.append(dict(rows=rng.choice([-1, 0, 1, 2, 3, 6, 25, 2]), cols=rng.choice([-2, 0, 1, 2, 3, 9, 17, 18, 20]),
                      x=rng.choice([0, 0x70, 125, 168, -20]), y=rng.choice([0, 30, 94, 100, 300, -8]),
                      mode=rng.choice([0, 3, 3, 6]), confirm=rng.choice([0, 0, 1])))
def panel_body(c):
    return (store(0x4c6d3c, c['mode']) + store(0x4bbe94, c['confirm']) + store(0x4b3038, 0) +
            call(0x419b50, 0x8005004b, c['x'], c['y'], c['rows'], c['cols']) + mark(0xee) + dump(0x4d0f58, 4))
def panel_parse(c, u8, i32, cstr, peek):
    c['calls'] = calls_until(u8, i32, cstr, peek, 0xee); c['seed'] = i32()
run_cases(cases, panel_body, panel_parse, label='panel')
result['panel'] = cases
# The modal sections log the panel call instead of running it.
hook(0x419b50, 8, 5)                  # panel(bank, x, y, rows, cols)

# ---- wrap ----
cases = []
for i in range(400):
    t = widths()
    s = text(0) if i % 10 else [0x20, 0x20] + text(0) + [0x20, 1, 1, 0x20]
    width = max(max_word(s, t) + rng.randrange(0, 60), 1)
    cases.append(dict(t=t, s=s, first=rng.choice([0, 0, 1, 2, 5]), max=rng.choice([0x63, 0x63, 0, 1, 3]),
                      mode=rng.choice([0, 1, 2]), x=rng.choice([0, 150, 144, -5]), y=rng.choice([0, 194, 12, -30]),
                      lh=rng.choice([12, 20, 0, -3]), width=width))
def wrap_body(c):
    return (zero_table() + table_code(c['t']) + string_code(STR, c['s']) +
            call(0x44c780, c['first'], c['max'], c['mode'], c['x'], c['y'], c['lh'], c['width'], STR) +
            'push %eax\n' + mark(0xee) + 'pop %eax\n' + out_eax())
def wrap_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee)
    for k in calls:
        if k[0] == 3: k[1][0] -= STR
    c['calls'] = calls; c['ret'] = i32()
run_cases(cases, wrap_body, wrap_parse, batch=20, label='wrap')
result['wrap'] = cases

# ---- summary ----
cases = []
for i in range(80):
    flags = rng.choice([(1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (0, 0, 0), (0, 1, 1)])
    cases.append(dict(f617c=flags[0], f6184=flags[1], f6180=flags[2], code=rng.choice([0, 1, 2, 3, 0x20, -1]),
                      x78=rng.choice([0x70, 0, 0x90]), n=rng.choice([0, 1, 2, 5]),
                      fields={str(o): rng.choice([0, 1, 7, 250, 99999, -3, 0x7fffffff, -0x80000000])
                              for o in (0x2f2, 0x36a, 0x36e, 0x372, 0x362)}))
def summary_body(c):
    s = (store(0x4c617c, c['f617c']) + store(0x4c6184, c['f6184']) + store(0x4c6180, c['f6180']) +
         store(0x4c5e6c, c['code']) + store(0x4bbe78, c['x78']) + store(0x4b7a70, 1) + queue_code([c['n']]))
    for o, v in c['fields'].items(): s += store(P(1) + int(o), v)
    return s + call(0x41a0a0) + mark(0xee)
def summary_parse(c, u8, i32, cstr, peek):
    c['calls'] = calls_until(u8, i32, cstr, peek, 0xee)
run_cases(cases, summary_body, summary_parse, label='summary')
result['summary'] = cases
# The modal sections run the real wrap6.
q.put(0x44c920, q.exe[q.file_offset(0x44c920 - 0x400000):q.file_offset(0x44c920 - 0x400000) + 5])

# ---- objective ----
pairs = [(f, m) for f in range(1, 5) for m in range(13)]
cases = []
for i in range(120):
    tutorial = i % 4 == 0
    f, m = rng.choice(pairs)
    if tutorial:
        m = rng.choice([0, 1, 2, 5, 6, 6, 7, 8])
        rid = (0x800004b1 + tut(m) + 1) & 0xffffffff
    else:
        rid = (0x800004b0 + script(f, m)) & 0xffffffff
    t = widths()
    s = text(0, rng.randrange(1, 60))
    w = max(max_word(s, t), 300)
    if w > 300:
        s = [c if t[c] * 0 == 0 else c for c in s]  # keep; widths below shrink words
        for c in set(s):
            if c not in (0x20, 1, 2): t[c] = 3
    if max_word(s, t) > 300:
        s = text(0, 5)
    cases.append(dict(f=f, m=m, tutorial=int(tutorial), rid=rid, t=t, s=s))
def objective_body(c):
    return (zero_table() + table_code(c['t']) + string_code(STR, c['s']) + store(RT, c['rid']) + store(RT + 4, STR) +
            store(RT + 8, 0) + storeb(0x4c5cec, c['tutorial']) + store(0x4b3034, c['m']) + store(0x8ee7ea, c['f']) +
            store(0x4b7a70, 1) + call(0x46da40) + mark(0xee) + dump(0x4c5e74, 8))
def objective_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee)
    for k in calls:
        if k[0] == 3: k[1][0] -= STR
    c['calls'] = calls; c['lines'] = i32(); c['top'] = i32()
run_cases(cases, objective_body, objective_parse, label='objective')
result['objective'] = cases

# ---- message ----
cases = []
for i in range(120):
    f, m = rng.choice(pairs)
    t = widths()
    for c in range(256): t[c] = min(t[c], 9)
    s = text(0, rng.randrange(1, 25))[:200]
    if max_word(s, t) > 300: s = text(0, 3)
    pre = [rng.choice(b'NIBYxx'), rng.choice(b'NIBYxx')]
    s = pre + s[2:] if len(s) > 2 else pre
    cases.append(dict(f=f, m=m, t=t, s=s, e=rng.choice([40, 41, 200]), type=rng.choice([0x66, 0x66, 3, 0x20]),
                      played=rng.choice([0, 0, 1]), sfx=rng.choice([0, 1]), vol=rng.choice([0, 32, 64]),
                      f40c=rng.choice([0, 0x200, 0x41])))
def message_body(c):
    e = c['e']
    return (zero_table() + table_code(c['t']) + f'mov ${E(e)},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n' +
            string_code(E(e) + 0x192, c['s']) + store(E(e), c['type']) + store(0x4b3034, c['m']) +
            store(0x8ee7ea, c['f']) + store(0x4b7a70, 1) + storeb(0x4c5fec, c['played']) + store(0x4bbd50, c['sfx']) +
            store(0x4bbd58, c['vol']) + store(P(1) + 0x32e, c['f40c']) + call(0x46d8f0, e) + mark(0xee) +
            dump(0x4c5e74, 8) + dump(P(1) + 0x32e, 4) + dump(0x4c5fec, 1))
def message_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee)
    for k in calls:
        if k[0] == 3: k[1][0] -= E(c['e']) + 0x192
    c['calls'] = calls; c['lines'] = i32(); c['top'] = i32(); c['f40cAfter'] = i32(); c['playedAfter'] = u8()
run_cases(cases, message_body, message_parse, label='message')
result['message'] = cases

# ---- voice ----
cases = []
for f, m in pairs:
    for pre in [b'NN', b'xN', b'Ix', b'xI', b'Bx', b'xB', b'IB', b'Yx', b'xY', b'xx']:
        cases.append(dict(f=f, m=m, s=list(pre)))
def voice_body(c):
    return (string_code(E(42) + 0x192, c['s']) + store(0x4b3034, c['m']) + store(0x8ee7ea, c['f']) +
            call(0x424140, 42) + out_eax())
def voice_parse(c, u8, i32, cstr, peek): c['ret'] = i32()
run_cases(cases, voice_body, voice_parse, batch=60, label='voice')
result['voice'] = cases

# ---- progress ----
cases = []
for f in range(0, 6):
    for m in [0, 3, 11, 12, 13, 31, 33, -1]:
        for flags in [(1, 0), (0, 1), (0, 0), (1, 1)]:
            cases.append(dict(f=f, m=m, f617c=flags[0], f6184=flags[1], session=rng.choice([0, 0, 0, 2]),
                              value=rng.choice([0, 5, 0x80000000, 0xffff])))
def progress_body(c):
    return (store(0x4b3038, c['session']) + store(0x4c617c, c['f617c']) + store(0x4c6184, c['f6184']) +
            store(0x4b3034, c['m']) + store(P(1) + 0x2a, c['f']) + store(0x4b7a70, 1) + queue_code([c['value']] * 4) +
            call(0x465580) + mark(0xee))
def progress_parse(c, u8, i32, cstr, peek): c['calls'] = calls_until(u8, i32, cstr, peek, 0xee)
run_cases(cases, progress_body, progress_parse, batch=40, label='progress')
result['progress'] = cases

# ---- wincheck ----
entry = 0x205f80
q.put(entry, q.assemble(f'mov %esp,{SAVED}\nmov $0x46cfad,%eax\njmp *%eax'))
exitstub = 0x205fc0
q.put(exitstub, q.assemble(f'mov {SAVED},%esp\nret'))
saved_46d22e = q.get(0x46d22e, 5)
jmp(0x46d22e, exitstub)
s17 = [(f, m) for f, m in pairs if script(f, m) == 0x17]
special = [(f, m) for f, m in pairs if script(f, m) in (0xb, 0x16, 0x23, 0x2c)]
cases = []
for i in range(300):
    session = rng.choice([0, 0, 0, 2])
    f, m = rng.choice(s17 if i % 3 == 0 else special if i % 3 == 1 else pairs)
    if rng.random() < 0.1: m = 11
    cases.append(dict(session=session, f=f, m=m if rng.random() > 0.05 else -1, custom=rng.choice([0, 0, 0, 1]),
                      frame=rng.choice([159, 160, 320, 161, 480, 0, 1]), gate=rng.choice([0, 0, 1]),
                      p2=rng.choice([0, 0, 5]), p3=rng.choice([0, 0, 7]), byte=rng.choice([0, 0, 1]),
                      leader=rng.choice([9, 9, 0]), b3044=rng.choice([0, 1]),
                      flags={str(s): rng.choice([0, 2, 3]) for s in range(1, 5)},
                      rets=[rng.choice([0, 1, 1, 2]) for _ in range(6)]))
def wincheck_body(c):
    s = (store(0x4b3038, c['session']) + store(0x4b3034, c['m']) + storeb(0x4c6174, c['custom']) +
         store(0x8ee7ea, c['f']) + store(0x4c5eac, c['gate']) + store(P(2) + 0x39a, c['p2']) +
         store(P(3) + 0x39a, c['p3']) + storeb(0x8cd440, c['byte']) + store(P(1) + 0x37e, c['leader']) +
         store(0x5c44bc, c['frame'] - 1) + storeb(0x4b3044, c['b3044']) + store(0x4b7a70, 1) +
         store(0x4c617c, 0) + store(0x4c6184, 0) + store(0x4c6180, 0) + queue_code(c['rets']))
    for side, v in c['flags'].items(): s += store(P(int(side)) + 0x32e, v)
    return s + f'mov ${entry},%eax\ncall *%eax\n' + mark(0xee) + dump(0x4c617c, 4) + dump(0x4c6184, 4) + dump(0x4c5eac, 4)
def wincheck_parse(c, u8, i32, cstr, peek):
    c['calls'] = calls_until(u8, i32, cstr, peek, 0xee)
    c['out617c'] = i32(); c['out6184'] = i32(); c['outGate'] = i32()
run_cases(cases, wincheck_body, wincheck_parse, batch=25, label='wincheck')
result['wincheck'] = cases
q.put(0x46d22e, saved_46d22e)
# The real 0x402260 and 0x46cc40 for the next sections.
q.put(0x402260, q.exe[q.file_offset(0x402260 - 0x400000):q.file_offset(0x402260 - 0x400000) + 5])
q.put(0x46cc40, q.exe[q.file_offset(0x46cc40 - 0x400000):q.file_offset(0x46cc40 - 0x400000) + 5])

# ---- check (0x402260) ----
alt = [(f, m) for f, m in pairs if script(f, m) in (5, 0xa, 0x2a, 0x2c)]
cases = []
for i in range(200):
    f, m = rng.choice(alt if i % 2 else pairs)
    cases.append(dict(f=f, m=m, session=rng.choice([0, 0, 2, 3]), tutorial=rng.choice([0, 0, 1]),
                      faction=rng.choice([0, 1, 2, 3]), side=rng.choice([1, 1, 2, 4]), leader=rng.choice([5, 5, 0]),
                      rets=[rng.choice([0, 1, 2]) for _ in range(3)]))
def check_body(c):
    return (store(0x4b3038, c['session']) + storeb(0x4c5cec, c['tutorial']) + store(0x4b3034, c['m']) +
            store(0x8ee7ea, c['f']) + store(0x4b7a78, c['faction']) + store(0x4b7a70, 1) +
            store(P(c['side']) + 0x37e, c['leader']) + queue_code(c['rets']) + call(0x402260, c['side']) +
            'push %eax\n' + mark(0xee) + 'pop %eax\n' + out_eax())
def check_parse(c, u8, i32, cstr, peek):
    c['calls'] = calls_until(u8, i32, cstr, peek, 0xee); c['ret'] = i32()
run_cases(cases, check_body, check_parse, batch=25, label='check')
result['check'] = cases

# ---- gate (0x46cc40) and class (0x44e7d0) ----
cases = []
for i in range(60):
    n = rng.randrange(1, 9)
    ents = []
    for k in range(n):
        cat = rng.choice([1, 1, 2, 3])
        typ = rng.choice([0x23, 0x24, 0x25, 0x27, 0x28, 0x29, 0x0c, 0x0d, 0x2a, 0x10, 0x56, 0x58]) if cat != 3 else rng.randrange(0, 0x30)
        ents.append(dict(id=60 + k, cat=cat, type=typ, owner=rng.choice([1, 1, 2, 0]),
                         f14e=rng.choice([0x38, 0xff, 0x10, 0]), f1ec=rng.choice([0, 3, 0x1234])))
    cases.append(dict(ents=ents))
def gate_body(c):
    s = ''
    ids = [e['id'] for e in c['ents']]
    for k, e in enumerate(c['ents']):
        b = E(e['id'])
        s += f'mov ${b},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
        s += store(b, e['type']) + store(b + 4, e['cat']) + store(b + 0x4a, e['owner']) + store(b + 0x14e, e['f14e'])
        s += storew(b + 0x1ec, e['f1ec']) + store(b + 0x96, ids[k + 1] if k + 1 < len(ids) else 0)
    s += store(0x4c60fc, ids[0]) + store(0x4b7a70, 1) + call(0x46cc40) + mark(0xee)
    for e in c['ents']:
        s += dump(E(e['id']) + 0x4a, 4) + dump(E(e['id']) + 0x14e, 4) + dump(E(e['id']) + 0x1ec, 2)
    return s
def gate_parse(c, u8, i32, cstr, peek):
    assert u8() == 0xee
    for e in c['ents']:
        e['ownerAfter'] = i32(); e['f14eAfter'] = i32(); e['f1ecAfter'] = u8() | u8() << 8
run_cases(cases, gate_body, gate_parse, batch=20, label='gate')
result['gate'] = cases
cases = [dict(cat=cat, type=t) for cat in (1, 2, 3, 6) for t in range(-1, 0x62)]
def class_body(c):
    return (store(E(43), c['type']) + store(E(43) + 4, c['cat']) + call(0x44e7d0, 43) + out_eax())
def class_parse(c, u8, i32, cstr, peek): c['ret'] = i32()
run_cases(cases, class_body, class_parse, batch=120, label='class')
result['class'] = cases

# ---- byte (0x44fb30 up to 0x44fbc9) ----
bytestub = 0x205fe0
q.put(bytestub, q.assemble('mov $0xee,%al\noutb %al,$0xe9\nmovb 0x8cd440,%al\noutb %al,$0xe9\n'
                           'pop %ebp\npop %edi\npop %esi\npop %ebx\nadd $0x20,%esp\nret'))
jmp(0x44fbc9, bytestub)
cases = []
for i in range(160):
    f, m = rng.choice(s17 if i % 2 else pairs)
    cases.append(dict(f=f, m=m, session=rng.choice([0, 0, 1, 2]), before=rng.choice([0, 1]),
                      sowner=rng.choice([1, 1, 2]), eowner=rng.choice([1, 1, 3]), target=rng.choice([45, 45, 46]),
                      ecat=rng.choice([1, 2, 3]), etype=rng.choice([0x23, 0x24, 0x25, 0x28, 0x0d, 0x30])))
def byte_body(c):
    s = ''
    for e in (44, 45):
        s += f'mov ${E(e)},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
    s += (store(E(44) + 0x4a, c['sowner']) + store(E(44) + 0xb6, c['target']) + store(E(44) + 4, 1) +
          store(E(45), c['etype']) + store(E(45) + 4, c['ecat']) + store(E(45) + 0x4a, c['eowner']) +
          store(0x4b3038, c['session']) + store(0x4b3034, c['m']) + store(0x8ee7ea, c['f']) + store(0x4b7a70, 1) +
          storeb(0x8cd440, c['before']))
    return s + call(0x44fb30, 44, 45, 10, 0, 0)
def byte_parse(c, u8, i32, cstr, peek):
    assert u8() == 0xee; c['after'] = u8()
run_cases(cases, byte_body, byte_parse, batch=40, label='byte')
result['byte'] = cases

# ---- cine ----
cases = [dict(f=f, m=m, branch=b, flag=fl) for f in range(1, 5) for m in range(13) for b in (0, 5, 0xb, 0x2a) for fl in (0, 1)]
def cine_body(c):
    return (storeb(0x4b3040, c['branch']) + storeb(0x4b3044, c['flag']) + store(0x579450, 0x2800) +
            call(0x47c070, c['f'], c['m']) + mark(0xee))
def cine_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee)
    c['file'] = calls[0][2][0] if calls else None
run_cases(cases, cine_body, cine_parse, batch=60, label='cine')
loss = [dict(f=f) for f in range(1, 5)]
def loss_body(c): return store(0x579450, 0) + call(0x47c380, c['f']) + mark(0xee)
def loss_parse(c, u8, i32, cstr, peek):
    calls = calls_until(u8, i32, cstr, peek, 0xee); c['file'] = calls[0][2][0]
run_cases(loss, loss_body, loss_parse, label='loss')
result['cine'] = cases
result['loss'] = loss

out = Path(__file__).with_name('movement') / 'original-d1.json'
out.write_text(json.dumps(result, separators=(',', ':')) + '\n')
print('Captured', {k: len(v) for k, v in result.items()})
