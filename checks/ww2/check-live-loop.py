"""End-to-end multi-frame live mission loop QEMU differential capture:
Startup (0x480420 -> 0x47b3e0 -> 0x464cf0(2) -> 0x476358 -> 0x422a80 -> 0x47bbc0(0/11) -> 0x4768ec)
+ 0x465cb0 (passability bitmaps) + 0x482ff0 (high ground) + initial sight
+ 30 full live frames:
  - 0x489ee0 (mana regen, % 28)
  - 0x483070 + (0x483660 % 16) + 0x40cb50 (sight)
  - 0x46caf0 (% 720), 0x46cb80 (% 1200), 0x46cc10 (% 16) (economy)
  - 0x47d9f0 (orders) + 0x40cca0 (world update) + 0x49e650 (path pass)
  - 0x47bb40 (all active AI sides 0..11)

Captures Levels 1 (Sun M0), 8 (Sun M7, mode-4 RTS AI), 13 (Overlord M0), 14 (Overlord M1, mode-3 RTS AI).
Writes movement/live-loop-original.bin.
Run from the collection root with python3 checks/ww2/check-live-loop.py
"""
import os, struct, subprocess, sys
from pathlib import Path

MARKERS = {1: (52, 37), 8: (64, 127), 13: (3, 7), 14: (59, 117)}
DEFAULT_LEADER = {1: 0xc, 2: 0x1f, 3: 0x31, 4: 0x42}
LEVELS = [1, 8, 13, 14]
FRAMES = 30

def worker(level_num):
    os.environ.setdefault("QEMU_MEMORY", "512")
    import qemu_probe as q

    DUMP = 0x207000
    q.put(DUMP, q.assemble("""pushal
mov $0xe9,%dx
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
ret"""))

    # Load runtimeBlock(5) (starting player records) from q.level into 0x8ee7c0 before 0x480420,
    # matching the runtime block 5 read in 0x485d60.
    rec_end = 107027
    while rec_end + 656 <= len(q.level) and struct.unpack_from("<I", q.level, rec_end + 4)[0] == 644:
        rec_end += 652
    off = rec_end + 9
    for blk_idx in range(6):
        if off > len(q.level) - 8: break
        sz, cnt = struct.unpack_from("<II", q.level, off)
        off += 8
        if blk_idx == 5 and sz >= 0x32a:
            for pi in range(min(12, cnt)):
                rec = q.level[off + pi * sz:off + (pi + 1) * sz]
                q.put(0x8ee7c0 + pi * 1762, rec[:min(len(rec), 1762)])
            break
        off += sz * cnt

    # Stub UI/audio-only calls that have no simulation effect under headless QEMU
    q.put(0x47679b, b"\xc3")
    q.put(0x44bef0, b"\x31\xc0\xc3")
    q.put(0x4497e0, b"\x31\xc0\xc3")  # playSound

    faction = (level_num - 1) // 12 + 1
    mission = (level_num - 1) % 12
    mx, my = MARKERS[level_num]
    carried = DEFAULT_LEADER[faction] if mission > 0 else 0

    def call(a): return f"movl ${a},%eax\ncall *%eax\n"
    def emit(tag, a, n): return f"mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"

    # Frame loop (ebx = frame 1..FRAMES)
    frame_loop = f"""
movl $1,%ebx
L_frame:
movl %ebx,0x5c44bc

# mana regen every 28 frames (0x46d2f2)
movl %ebx,%eax
xorl %edx,%edx
movl $28,%ecx
divl %ecx
testl %edx,%edx
jnz L_no_mana
movl $0x489ee0,%eax
call *%eax
L_no_mana:

# sight every frame; detection reset every 16 frames (0x46d2ce..0x46d2fa)
movl $0x483070,%eax
call *%eax
movl %ebx,%eax
andl $15,%eax
jnz L_no_det
movb $0,0x4c8c48
movl $0x483660,%eax
call *%eax
L_no_det:
movl $0x40cb50,%eax
call *%eax

# influence tick every 16 frames (0x46d34b)
movl %ebx,%eax
andl $15,%eax
jnz L_no_inf
movl $0x46cc10,%eax
call *%eax
L_no_inf:

# movementFrame: 0x47d9f0(5, 1500, 0x5c44d0) -> 0x40cca0 -> AI (0x46fde7) -> 0x49e650 (0x46fdf7)
pushl $0x5c44d0
pushl $1500
pushl $5
movl $0x47d9f0,%eax
call *%eax
addl $12,%esp
movl $0x40cca0,%eax
call *%eax

# AI tick: 0x46fdde..0x46fdf5
movl $0,%esi
L_ai:
movl %esi,%eax
imul $0x6400,%eax,%eax
cmpl $12,0x579464(%eax)
jge L_ai_next
pushl %esi
movl $0x47bb40,%eax
call *%eax
addl $4,%esp
L_ai_next:
incl %esi
cmpl $12,%esi
jl L_ai

# pathPass runs AFTER AI (0x46fdc1 / 0x46fdf7)
movl $0x49e650,%eax
call *%eax

incl %ebx
cmpl ${FRAMES},%ebx
jle L_frame
"""

    ai_collect = """
mov $0,%ebx
mov $0x206000,%edi
L_aic:
mov %ebx,%eax
imul $0x6400,%eax,%eax
mov 0x579460(%eax),%ecx
mov %ecx,0(%edi)
mov 0x579464(%eax),%ecx
mov %ecx,4(%edi)
mov 0x579468(%eax),%ecx
mov %ecx,8(%edi)
mov 0x57ed20(%eax),%ecx
mov %ecx,12(%edi)
mov 0x57c670(%eax),%ecx
mov %ecx,16(%edi)
mov 0x57c674(%eax),%ecx
mov %ecx,20(%edi)
mov 0x57c66c(%eax),%ecx
mov %ecx,24(%edi)
add $28,%edi
inc %ebx
cmp $12,%ebx
jl L_aic
"""

    body = (
        f"movl $1,0x4b7a70\n"
        f"movl $0,0x4b3038\n"
        f"movl ${mission},0x4b3034\n"
        f"movl ${faction},0x8ee7ea\n"
        f"movl ${faction},0x8ee7ee\n"
        f"movb ${carried},0x4c5588\n"
        f"movw ${mx},0x4e9e20\n"
        f"movw ${my},0x4e9e22\n"
        f"movb $0,0x4c6174\n"
        f"movb $0,0x4c5cec\n"
        f"movl $0,0x4c5fb8\n"
        f"movl $0,0x4c558c\n"
        f"movl $1,0x4d0f58\n"
        + call(0x480420)
        + call(0x47b3e0)
        + "push $2\n" + call(0x464cf0) + "add $4,%esp\n"
        + call(0x476358)
        + call(0x465cb0)               # passability bitmaps
        + call(0x482ff0)               # high ground
        + call(0x483070)               # sight reset
        + "movb $0,0x4c8c48\n"
        + call(0x483660)               # detection reset
        + call(0x40cb50)               # initial sight
        + call(0x422a80)               # per-mission AI setup
        + "push $0\npush $1\npush $1\npush $0\n" + call(0x47bbc0) + "add $16,%esp\n"
        + "push $0\npush $1\npush $8\npush $11\n" + call(0x47bbc0) + "add $16,%esp\n"
        + "orl $1,0x8eeaee\nandl $-3,0x8eeaee\n"
        + (f"orl $0x10000,0x8eeaea\n" if faction == 3 else "")
        + frame_loop
        + ai_collect
        + emit(1, 0x8ee7c0, 12 * 1762)
        + emit(2, 0x206000, 12 * 28)
        + emit(3, 0x5c8d60, 2048 * 640)
        + emit(4, 0x4d0f58, 4)
    )

    data = q.run(body, setup=False, timeout=240)
    dumps, pos = {}, 0
    while pos < len(data):
        tag = data[pos]
        if tag == 0xf8:
            idx = data[pos + 1]
            raise RuntimeError(f"Level {level_num}: unstubbed import #{idx}: {q.import_names[idx]}")
        if tag in (0xf9, 0xfa): pos += 1; continue
        if tag == 0xfd: pos += 49; continue
        n = struct.unpack_from("<I", data, pos + 1)[0]
        dumps[tag] = data[pos + 5:pos + 5 + n]
        pos += 5 + n
    assert set(dumps.keys()) == {1, 2, 3, 4}, f"Level {level_num}: tags {sorted(dumps.keys())}"

    ent_bytes = dumps[3]
    live_ents = bytearray()
    live_count = 0
    for i in range(1, 2048):
        rec = ent_bytes[i * 640:(i + 1) * 640]
        cat = struct.unpack_from("<i", rec, 4)[0]
        if cat != 0:
            # pack (id, type, cat, owner, x, y, hp, mana, mode, order, orderArg, flags56, flags14e)
            typ = struct.unpack_from("<i", rec, 0)[0]
            own = struct.unpack_from("<i", rec, 0x4a)[0]
            x, y = struct.unpack_from("<hh", rec, 0x4e)
            hp = struct.unpack_from("<i", rec, 0xca)[0]
            mana = struct.unpack_from("<i", rec, 0xe6)[0]
            mode = struct.unpack_from("<i", rec, 0x08)[0]
            ord_ = struct.unpack_from("<i", rec, 0x17e)[0]
            oarg = struct.unpack_from("<i", rec, 0x182)[0]
            f56 = struct.unpack_from("<i", rec, 0x56)[0]
            f14e = struct.unpack_from("<i", rec, 0x14e)[0]
            live_ents += struct.pack("<IiiiiiiiiiIII", i, typ, cat, own, x, y, hp, mana, mode, ord_,
                                     oarg & 0xffffffff, f56 & 0xffffffff, f14e & 0xffffffff)
            live_count += 1

    out = struct.pack("<IIII", level_num, faction, mission, live_count)
    out += dumps[4]  # RNG seed after FRAMES
    out += dumps[1]  # 12 * 1762 players
    out += dumps[2]  # 12 * 28 AI blocks
    out += live_ents
    sys.stdout.buffer.write(out)
    rng_after = struct.unpack_from("<I", dumps[4])[0]
    print(f"Level {level_num:2d} after {FRAMES}f: live={live_count}, rng=0x{rng_after:08x}", file=sys.stderr)

def main():
    if len(sys.argv) == 3 and sys.argv[1] == "level":
        worker(int(sys.argv[2]))
        return
    blob = bytearray(struct.pack("<II", len(LEVELS), FRAMES))
    for lvl in LEVELS:
        env = dict(os.environ, QEMU_LEVEL=str(lvl - 1), PYTHONPATH=".")
        p = subprocess.run([sys.executable, __file__, "level", str(lvl)], env=env, stdout=subprocess.PIPE, check=True)
        blob += struct.pack("<I", len(p.stdout)) + p.stdout
    dest = Path(__file__).resolve().parent / "movement/live-loop-original.bin"
    dest.write_bytes(blob)
    print(f"wrote {dest} ({len(blob)} bytes)")

if __name__ == "__main__":
    main()
