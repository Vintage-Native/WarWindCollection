"""D3 under QEMU: the WARSAV save 0x47fad0 and the reads of the load 0x47f640.

For each case the guest builds a state on the level-13 probe image (seeded global regions, heap lists for every
list the format carries, trigger records, save kind, session mode), then:
  1. dumps the memory the save reads (tag 1) and the 128 × 128 minimap surface (tag 2);
  2. runs 0x47fad0 into an in-memory file (fopen / fwrite stand-ins) and emits the file (tag 3), the CRT bump
     allocator's next block 0x205ff8 (tag 4) and 0x47fad0's result (tag 9);
  3. runs 0x47f640(name, mode) from that file (fread stand-in) with the routines it calls around the reads stubbed
     (0x465b70, 0x4a74a0, 0x47f620, 0x480420, 0x47b3e0, 0x483070, 0x483660, 0x482ee0, 0x47fd40, 0x47f900,
     0x4613f0, 0x43aac0, 0x43a3e0, 0x443c10, 0x43a710; progress 0x44bef0 / 0x441220); srand 0x4a7960 emits its
     seed (tag 5); then the load's result (tag 6), the same ranges (tag 7) and the CRT heap it allocated (tag 8).
0x47fa70 and the view-rectangle tail stay live: Core ports them (Warsav.finishLoad).
Writes movement/d3-case<N>.bin (records: tag u8, address u32, length u32, bytes).
"""
import random, struct, sys
from pathlib import Path
import qemu_probe as q

STUBS = 0x207000
FILEPOS, SCRATCH = 0x206ff0, 0x206fe0
FILEBUF = 0x1000000
HEAP = 0x300000
STAGE = 0x220000
CRT = 0x920000

def jmp(src, dst): q.put(src, b'\xe9' + struct.pack('<i', dst - src - 5))

DUMP = STUBS
q.put(DUMP, q.assemble('''pushal
mov $0xe9,%dx
outb %al,%dx
mov %esi,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
outb %al,%dx
shr $8,%eax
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
import os
TRACE = os.environ.get('D3_TRACE') == '1'
def io_trace(tag):
    if not TRACE: return ''
    return f'''pushal
mov 32(%esp),%eax
mov %eax,0x206e00
mov 40(%esp),%eax
imull 44(%esp),%eax
mov %eax,0x206e04
mov ${tag},%al
mov $0x206e00,%esi
mov $8,%ecx
mov $0x207000,%edx
call *%edx
popal
'''
FWRITE = STUBS + 0x400
q.put(FWRITE, q.assemble(io_trace(12) + f'''push %esi
push %edi
push %ecx
mov 16(%esp),%esi
mov 20(%esp),%eax
imul 24(%esp),%eax
mov %eax,%ecx
mov {FILEPOS},%edi
cld
rep movsb
mov %edi,{FILEPOS}
mov 24(%esp),%eax
pop %ecx
pop %edi
pop %esi
ret'''))
FREAD = STUBS + 0x600
q.put(FREAD, q.assemble(io_trace(11) + f'''push %esi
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
ret'''))
FOPEN = STUBS + 0x180
q.put(FOPEN, q.assemble('mov $0x206f00,%eax\nret'))
FILL = STUBS + 0x200   # xorshift32 bytes into [esi, esi + ecx), state at SCRATCH + 8
q.put(FILL, q.assemble(f'''push %eax
push %edx
1: mov {SCRATCH + 8},%eax
mov %eax,%edx
shl $13,%edx
xor %edx,%eax
mov %eax,%edx
shr $17,%edx
xor %edx,%eax
mov %eax,%edx
shl $5,%edx
xor %edx,%eax
mov %eax,{SCRATCH + 8}
mov %al,(%esi)
inc %esi
loop 1b
pop %edx
pop %eax
ret'''))
SRAND = STUBS + 0x1a0
q.put(SRAND, q.assemble(f'''mov 4(%esp),%eax
mov %eax,{SCRATCH}
push %esi
push %ecx
push %eax
mov $5,%al
mov ${SCRATCH},%esi
mov $4,%ecx
mov ${DUMP},%edx
call *%edx
pop %eax
pop %ecx
pop %esi
ret'''))
ERR = STUBS + 0x280   # 0x448680(level, message, ...): record 10 with the return address, level and message pointer
q.put(ERR, q.assemble(f'''pushal
lea 32(%esp),%esi
mov $10,%al
mov $16,%ecx
mov ${DUMP},%edx
call *%edx
popal
ret'''))
jmp(0x448680, ERR)
FSEEK = STUBS + 0x300   # fseek(fp, offset, whence): only SEEK_CUR (0x485abb) is reached
q.put(FSEEK, q.assemble(f'''mov 8(%esp),%eax
addl %eax,{FILEPOS}
xor %eax,%eax
ret'''))
jmp(0x4a7e80, FSEEK)
jmp(0x4a91b0, FWRITE); jmp(0x4a7d30, FREAD); jmp(0x4a8e00, FOPEN); jmp(0x4a7960, SRAND)
# Patched by the guest after SETUP (which itself calls 0x483070 and 0x483660), just before the save.
RET_STUBS = (0x4a7cc0, 0x4b1850, 0x448870, 0x448df0, 0x465b70, 0x4a74a0, 0x47f620, 0x480420, 0x47b3e0, 0x483070,
             0x483660, 0x482ee0, 0x47fd40, 0x47f900, 0x4613f0, 0x43aac0, 0x43a3e0, 0x443c10, 0x43a710, 0x44bef0, 0x441220)
# fseek 0x4a7e80 is a stand-in: 0x485a70 skips its block with it when 0x4c5b88 is clear.

RANGES = [(0x4b3000, 0x1000), (0x4b7000, 0x1000), (0x4bb000, 0x2000), (0x4c2000, 0xf000), (0x4d4000, 0xc000),
          (0x4e1000, 0x12080), (0x4f3080, 0x5af80), (0x560000, 0x65000), (0x5c5000, 0x3d60), (0x5c8d60, 0x140000),
          (0x708d60, 0x300), (0x716000, 0x2000), (0x729000, 0x1000), (0x72b000, 0x18400), (0x743000, 0xc400),
          (0x767000, 0x2000), (0x8af000, 0x5000), (0x8b5000, 0x18800), (0x8ea000, 0xa000), (HEAP, 0x10000),
          (0x201000, 0x4000), (CRT, 0x10000)]

def emit(tag, a, n): return f'mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n'

def ent(i): return 0x5c8d60 + 640 * i

class Heap:
    def __init__(s): s.next = HEAP; s.blobs = []
    def alloc(s, data):
        a = s.next; s.blobs.append((a, bytes(data))); s.next += (len(data) + 15) & ~15; return a
    def list8(s, rng, n):
        head = 0
        for _ in range(n):
            head = s.alloc(struct.pack('<II', rng.getrandbits(32), head))
        return head
    def values(s, rng, n, depth=0):
        head = 0
        for _ in range(n):
            kind = rng.choice([1, 2, 3, 4, 5] if depth < 2 else [1, 2, 3, 4])
            if kind == 1: v = s.list8(rng, rng.randint(1, 3))
            elif kind == 3: v = s.alloc(rng.randbytes(8))
            elif kind == 4: v = s.alloc(rng.randbytes(4))
            elif kind == 5: v = s.values(rng, rng.randint(1, 3), depth + 1)
            else: v = rng.getrandbits(32)
            head = s.alloc(struct.pack('<III', v, kind, head))
        return head

SAFE = [(0x8ee690, 0x40), (0x8ee3f0, 0x100), (0x4bb500, 0xc0), (0x4cd1a0, 0x10e0), (0x4b7df0, 4), (0x716080, 0x1770),
        (0x5c44bc, 4), (0x4dc71c, 4), (0x8ee7c0, 0x6e2 * 12), (0x4c6154, 4), (0x4c8930, 0x150), (0x4bc38c, 4),
        (0x4c6124, 6), (0x5c4460, 0x5a), (0x7177f0, 1), (0x729174, 1), (0x4c6158, 1), (0x708d60, 2), (0x74338d, 2),
        (0x4c67c8, 4), (0x7671e0, 0x1420), (0x7497e0, 0x3c00), (0x8b0a30, 0xa00), (0x74d3e0, 0x1e00),
        (0x8af630, 0x1400), (0x743940, 0x3c00), (0x4c558c, 4), (0x4c4720, 0x20), (0x747540, 0x2000), (0x4c55a4, 4),
        (0x8b1430, 0x2000), (0x4c5594, 4), (0x4c559c, 4), (0x4c88fc, 4), (0x573850, 0x30), (0x4c8b34, 4),
        (0x4c6d3c, 8), (0x4c4688, 8), (0x4c4698, 1), (0x4c60f8, 4), (0x5c8d50, 4), (0x4cf0c4, 2), (0x4c3020, 0x168),
        (0x4c5e80, 4), (0x4c6d34, 1), (0x579460, 0x4b000), (0x8ea660, 0x70), (0x4df190, 0x600), (0x4eb070, 0x400),
        (0x8b5440, 0x18000), (0x4d0400, 8), (0x4d04c8, 0xc0), (0x4e5b80, 0x4000), (0x560e50, 0x400),
        (0x4ea230, 0x400), (0x4cfd7c, 1), (0x8ee670, 0x1b), (0x8ee550, 0x1b), (0x8ee6f0, 0x18), (0x8ee600, 0x19),
        (0x8ee730, 2), (0x8ee66c, 1), (0x8ee52c, 1), (0x8ea6e0, 0x3c05), (0x4d7078, 0x3c00), (0x4d4048, 0x10),
        (0x4d4020, 0x10), (0x4d7074, 2), (0x4dac80, 0xa00), (0x8ea6d4, 4), (0x4c5cec, 1)]
SAFE += [(a, 1) for a in (0x4b3040, 0x4b3044, 0x4c5cf0, 0x4c5cf1, 0x4c5cf2, 0x4c5cf3, 0x4c5e9c, 0x4c5ea4, 0x4c5588,
                          0x4c4824, 0x4c4838, 0x4bbd7c, 0x8cd440, 0x4c5eac)]

def case_setup(k):
    """Python-side puts for case k (applied before the run) and the guest-side mode argument."""
    rng = random.Random(0xd3 * 1000 + k)
    puts = []
    if k in (0, 5):
        return puts, 0  # 5: the same state, with the file's version changed to 2 before the load
    h = Heap()
    puts.append((0x4b7a70, struct.pack('<I', rng.randint(1, 4))))
    puts.append((0x4b7a78, struct.pack('<I', rng.getrandbits(32))))
    puts.append((0x4c61a8, struct.pack('<II', rng.randint(64, 128), rng.randint(64, 128))))
    puts.append((0x4e5980, struct.pack('<hh', rng.randint(0, 127), rng.randint(0, 127))))
    puts.append((0x4e9e20, struct.pack('<hh', rng.randint(0, 127), rng.randint(0, 127))))
    if k == 3:
        puts.append((0x4e5980, struct.pack('<hh', 0xc8, 5)))
    puts.append((0x575444, struct.pack('<I', [0, 1, 3, 0, 2, 0, 1][k])))
    puts.append((0x4b3038, struct.pack('<I', 1 if k == 2 else 0)))
    puts.append((0x5c44c0, bytes([1 if k == 2 else 0])))
    puts.append((0x4c5b88, struct.pack('<I', 0)))
    puts.append((0x562ed4, struct.pack('<I', 1 if k in (2, 3) else 0)))
    puts.append((0x4b3034, struct.pack('<i', -1 if k == 4 else rng.randint(0, 20))))
    puts.append((0x8ee300, bytes([1 if k == 4 else 0])))
    # Entity records: categories and lists.
    cats = {i: struct.unpack_from('<I', q.memory, ent(i) + 4 - q.base)[0] for i in range(2048)}
    cat12 = [i for i in range(1, 2048) if cats[i] in (1, 2)]
    for i in rng.sample(cat12, min(6, len(cat12))):
        node = h.list8(rng, rng.randint(1, 4))
        puts.append((ent(i) + 0xd6, struct.pack('<I', node)))
    others = [i for i in range(1, 2048) if cats[i] not in (1, 2)][:3]
    for i in others:  # a path on a record of another category is not saved
        puts.append((ent(i) + 0xd6, struct.pack('<I', h.list8(rng, 2))))
    live = [i for i in range(1, 2048) if cats[i] != 0]
    for i in rng.sample(live, 4):
        puts.append((ent(i) + 0xaa, struct.pack('<I', h.values(rng, rng.randint(1, 4)))))
    for i in rng.sample(live, 4):
        puts.append((ent(i) + 0xb2, struct.pack('<I', h.list8(rng, rng.randint(1, 3)))))
    for i in rng.sample(live, 3):
        puts.append((ent(i) + 0xae, struct.pack('<I', h.list8(rng, rng.randint(1, 3)))))
    # The request list 0x562e64 (0x20-byte nodes, next at +0x1c).
    head = 0
    for _ in range(3):
        head = h.alloc(rng.randbytes(0x1c) + struct.pack('<I', head))
    puts.append((0x562e64, struct.pack('<I', head)))
    # Teams 0x8ee310.
    teams = [0] * 50
    for s in rng.sample(range(50), 3):
        teams[s] = h.alloc(rng.randbytes(8) + struct.pack('<II', h.values(rng, rng.randint(0, 3)),
                                                           h.list8(rng, rng.randint(0, 3))) + rng.randbytes(8))
    puts.append((0x8ee310, struct.pack('<50I', *teams)))
    # 0x49da10's 500 heads (0x14-byte nodes, next at +0x10).
    heads = [0] * 500
    for s in rng.sample(range(500), 7):
        node = 0
        for _ in range(rng.randint(1, 3)):
            node = h.alloc(rng.randbytes(0x10) + struct.pack('<I', node))
        heads[s] = node
    puts.append((0x4cf0d8, struct.pack('<500I', *heads)))
    # Network pointers.
    ptrs = [h.alloc(rng.randbytes(0xc00)) for _ in range(4)] + [h.alloc(rng.randbytes(4)) for _ in range(8)]
    puts.append((0x4c2788, struct.pack('<12I', *ptrs)))
    # Trigger records: first bytes.
    trig = bytearray(200)
    for s in rng.sample(range(200), [0, 3, 1, 0, 5, 0, 2][k]):
        trig[s] = rng.randint(1, 255)
    for s in range(200):
        puts.append((0x4f3080 + s * 0x732, bytes([trig[s]]) + rng.randbytes(0x20)))
    # Coverage for the finish and chain rules: camera bytes (mode 8 zeroes the dwords), 0x47fa70's two cases,
    # and (case 4) a live record 0, which the save's chain starts from but the written head skips.
    puts.append((0x743314, bytes([0x21, 0, 0, 0]))); puts.append((0x743318, bytes([0x13, 0, 0, 0])))
    cat1 = [i for i in range(1, 2048) if cats[i] == 1]
    puts.append((ent(cat1[0]) + 0x4a, struct.pack('<i', 0x60)))
    puts.append((ent(cat1[1]) + 0x4a, struct.pack('<i', 0)))
    puts.append((ent(cat1[1]), struct.pack('<I', 2))); puts.append((ent(cat1[1]) + 8, struct.pack('<I', 1)))
    if k == 6:  # save only: the original cannot load this file
        puts.append((ent(0) + 4, struct.pack('<I', 3)))
    # Minimap surface.
    puts.append((0x201000, rng.randbytes(0x4000)))
    # A dead record id 0 stays empty; one more record gets category 0 to break the chain order.
    for a, data in h.blobs:
        puts.append((a, data))
    assert h.next < HEAP + 0x10000
    return puts, [0, 8, 3, 0, 8, 0, 0][k]

def run_case(k):
    snapshot = bytes(q.memory)
    puts, mode = case_setup(k)
    # Heap blobs go straight into the image (SETUP never touches 0x300000); every other put is staged and copied
    # after SETUP, after the seeded fill of the SAFE regions.
    prog = ''
    if k:
        prog += f'movl ${0x9e3779b9 ^ (k * 0x10001)},{SCRATCH + 8}\n'
        prog += ''.join(f'mov ${a},%esi\nmov ${n},%ecx\nmov ${FILL},%edx\ncall *%edx\n' for a, n in SAFE)
    stage = STAGE
    for a, data in puts:
        if HEAP <= a < HEAP + 0x10000:
            q.put(a, data); continue
        q.put(stage, data)
        prog += f'mov ${stage},%esi\nmov ${a},%edi\nmov ${len(data)},%ecx\ncld\nrep movsb\n'
        stage += len(data)
    assert stage < HEAP
    prog += ''.join(f'movb $0xc3,{a}\n' for a in RET_STUBS)
    body = prog + ''.join(emit(1, a, n) for a, n in RANGES) + emit(2, 0x201000, 0x4000)
    body += f'''movl ${FILEBUF},{FILEPOS}
push $0x206f00
mov $0x47fad0,%eax
call *%eax
add $4,%esp
mov %eax,{SCRATCH}
{emit(9, SCRATCH, 4)}
mov {FILEPOS},%ecx
sub ${FILEBUF},%ecx
mov $3,%al
mov ${FILEBUF},%esi
mov ${DUMP},%edx
call *%edx
mov 0x205ff8,%eax
test %eax,%eax
jnz 2f
mov ${CRT},%eax
2: mov %eax,{SCRATCH + 4}
{emit(4, SCRATCH + 4, 4)}
{'jmp 9f' if k == 6 else ''}
{'movl $2,%d' % (FILEBUF + 6) if k == 5 else ''}
{'movl $0x12345678,0x4c6d3c' if k else ''}
{'movl $0xa4a3a2a1,0x4c5cf0' if k else ''}
movl ${FILEBUF},{FILEPOS}
push ${mode}
push $0x206f00
mov $0x47f640,%eax
call *%eax
add $8,%esp
mov %eax,{SCRATCH}
{emit(6, SCRATCH, 4)}
'''
    body += ''.join(emit(7, a, n) for a, n in RANGES)
    body += f'''mov 0x205ff8,%ecx
mov {SCRATCH + 4},%esi
sub %esi,%ecx
jbe 1f
mov $8,%al
mov ${DUMP},%edx
call *%edx
1:
9:
'''
    data = q.run(body, setup=True, timeout=int(os.environ.get("D3_TIMEOUT", "900")))
    q.memory[:] = snapshot
    # Validate the record structure.
    i, tags = 0, []
    while i < len(data):
        t = data[i]
        if t not in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12):
            print('records so far:', [(tt, hex(aa), nn) for tt, aa, nn in tags[-6:]])
            raise RuntimeError(f'case {k}: stray tag {t:#x} at {i} (tail {data[i:i+8].hex()})')
        a, n = struct.unpack_from('<II', data, i + 1)
        tags.append((t, a, n)); i += 9 + n
    assert i == len(data), f'case {k}: truncated'
    for t, a, n in tags:
        pass
    errs = []
    j = 0
    while j < len(data):
        t = data[j]; a, n = struct.unpack_from('<II', data, j + 1)
        if t == 10: errs.append(struct.unpack_from('<4I', data, j + 9))
        j += 9 + n
    if TRACE:
        recs = []
        j = 0
        while j < len(data):
            t = data[j]; a, n = struct.unpack_from('<II', data, j + 1)
            if t in (11, 12): recs.append((t,) + struct.unpack_from('<2I', data, j + 9))
            j += 9 + n
        w = [r for r in recs if r[0] == 12]; rd = [r for r in recs if r[0] == 11]
        pw = pr = 0
        for i in range(max(len(w), len(rd))):
            a = w[i] if i < len(w) else None; b = rd[i] if i < len(rd) else None
            if a is None or b is None or a[2] != b[2]:
                print(f'  first IO divergence at #{i}: file offset write {pw:#x} read {pr:#x}; write {a and (hex(a[1]), hex(a[2]))} read {b and (hex(b[1]), hex(b[2]))}')
                for r in w[max(0, i - 4):i + 3]: print('    w', hex(r[1]), hex(r[2]))
                for r in rd[max(0, i - 4):i + 3]: print('    r', hex(r[1]), hex(r[2]))
                break
            pw += a[2]; pr += b[2]
    for e in errs: print(f'  0x448680 from {e[0]:#x} level {e[1]} message {e[2]:#x} arg {e[3]:#x}')
    file_len = next(n for t, a, n in tags if t == 3)
    seeds = [t for t, a, n in tags if t == 5]
    out = Path(__file__).resolve().parent / 'movement' / f'd3-case{k}.bin'
    out.write_bytes(struct.pack('<i', mode) + data)
    print(f'case {k}: mode {mode}, file {file_len} bytes, {len(seeds)} srand, {len(tags)} records -> {out.name}')

if __name__ == '__main__':
    cases = [int(x) for x in sys.argv[1:]] or [0, 1, 2, 3, 4, 5, 6]
    for k in cases:
        run_case(k)
