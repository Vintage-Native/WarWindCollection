"""End-to-end QEMU differential capture for fresh mission startup:
0x480420 -> 0x47b3e0 -> 0x464cf0(2) -> 0x476358..0x47679b -> 0x422a80 -> 0x47bbc0(0/11) -> 0x4768ec..0x47691b.

Captures across 7 representative campaign levels (1, 8, 13, 14, 24, 25, 37) the full 12 x 1762-byte
player table (0x8ee7c0..0x8f3a58), all 12 AI side headers (mode, side, flags, attackEnabled),
and all live entity records (category, type, owner, x, y, hp, flags +0x56, flags +0x14e,
standing order +0x17e/+0x182, cargo +0xba..+0xc6, links +0x6a..+0x7e/+0x92/+0x96).

Writes movement/startup-original.bin.
Run from the collection root with python3 checks/ww2/check-startup.py
"""
import os, struct, subprocess, sys
from pathlib import Path

MARKERS = {
    1: (52, 37), 8: (64, 127), 13: (3, 7), 14: (59, 117),
    24: (5, 69), 25: (120, 124), 37: (110, 123),
}
DEFAULT_LEADER = {1: 0xc, 2: 0x1f, 3: 0x31, 4: 0x42}
LEVELS = [1, 8, 13, 14, 24, 25, 37]

def parse_level_players(level_bytes):
    """Scan past entity records. This helper returns no player block."""
    pos = 107027
    while pos + 656 <= len(level_bytes) and struct.unpack_from("<I", level_bytes, pos + 4)[0] == 644:
        pos += 652
    return None

def worker(level_num):
    import qemu_probe as q

    # The fixture sets the P1 faction before 0x480420. Comparisons must use
    # matching initial values for the player fields the routine preserves
    # at +0x2f2, +0x30a, +0x31e and +0x326.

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

    # Patch 0x47679b (end of leader placement block) to ret so we can call 0x476358 cleanly.
    q.put(0x47679b, b"\xc3")
    # Stub 0x44bef0 (sound/resource preloader called inside 0x480420) and 0x480320 (screen/palette reset)
    # Wait: let's check if 0x44bef0 or 0x480320 need stubbing!
    # 0x44bef0 is sprite preload -> return 0; 0x480320 is clear map/sprites -> check if safe.
    q.put(0x44bef0, b"\x31\xc0\xc3")
    q.put(0x47b690, b"\x31\xc0\xc3")  # Wait: 0x47b690 is sprite option check, safe to run natively? Let's keep native!
    # Restore 0x47b690 from exe!
    q.put(0x47b690, q.exe[q.file_offset(0x7b690):q.file_offset(0x7b690)+3])

    faction = (level_num - 1) // 12 + 1
    mission = (level_num - 1) % 12
    mx, my = MARKERS[level_num]
    carried = DEFAULT_LEADER[faction] if mission > 0 else 0

    def call(a): return f"movl ${a},%eax\ncall *%eax\n"
    def emit(tag, a, n): return f"mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"

    # Build AI summary table in scratch 0x206000 (12 x 16 bytes: mode, side, flags, attackEnabled)
    ai_collect = """
mov $0,%ebx
mov $0x206000,%edi
1:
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
add $16,%edi
inc %ebx
cmp $12,%ebx
jl 1b
"""

    body = (
        f"movl $1,0x4b7a70\n"          # localPlayer = 1
        f"movl $0,0x4b3038\n"          # sessionMode = 0 (campaign)
        f"movl ${mission},0x4b3034\n"  # missionIndex
        f"movl ${faction},0x8ee7ea\n"  # P1 faction (+0x2a)
        f"movl ${faction},0x8ee7ee\n"  # P1 faction (+0x2e)
        f"movb ${carried},0x4c5588\n"  # carried leader type
        f"movw ${mx},0x4e9e20\n"       # start marker x
        f"movw ${my},0x4e9e22\n"       # start marker y
        f"movb $0,0x4c6174\n"          # customScenario = 0
        f"movb $0,0x4c5cec\n"          # flag4c5cec = 0
        f"movl $0,0x4c5fb8\n"          # flag4c5fb8 = 0
        f"movl $0,0x4c558c\n"          # hall carry count = 0
        f"movl $1,0x4c55b0\n"          # RNG seed = 1 (deterministic)
        + call(0x480420)               # fresh mission setup (entities, lists, carry-marker cleanup, player counts)
        + call(0x47b3e0)               # recount + discoverLeaders(2)
        + "push $2\n" + call(0x464cf0) + "add $4,%esp\n"
        + call(0x476358)               # placeMissionLeader + heroRoster
        + call(0x422a80)               # per-mission AI setup (48-way jump table)
        + "push $0\npush $1\npush $1\npush $0\n" + call(0x47bbc0) + "add $16,%esp\n"
        + "push $0\npush $1\npush $8\npush $11\n" + call(0x47bbc0) + "add $16,%esp\n"
        # 0x4768ec..0x47691b: human flags on P1 + Marines 0x10000 tech bit
        + "orl $1,0x8eeaee\nandl $-3,0x8eeaee\n"
        + (f"orl $0x10000,0x8eeaea\n" if faction == 3 else "")
        + ai_collect
        + emit(1, 0x8ee7c0, 12 * 1762) # all 12 player blocks
        + emit(2, 0x206000, 12 * 16)   # all 12 AI side headers
        + emit(3, 0x5c8d60, 2048 * 640)# full entity table
        + emit(4, 0x4c60fc, 4)         # liveEntityHead
    )

    data = q.run(body, setup=False, timeout=180)
    dumps, pos = {}, 0
    while pos < len(data):
        tag = data[pos]
        if tag in (0xf8, 0xf9, 0xfa, 0xfd):
            if tag == 0xf8:
                idx = data[pos + 1]
                raise RuntimeError(f"Level {level_num}: hit unstubbed import #{idx}: {q.import_names[idx]}")
            elif tag == 0xf9:
                pos += 1; continue
            elif tag == 0xfa:
                pos += 1; continue
            elif tag == 0xfd:
                pos += 1 + 48; continue
        n = struct.unpack_from("<I", data, pos + 1)[0]
        dumps[tag] = data[pos + 5:pos + 5 + n]
        pos += 5 + n
    assert set(dumps.keys()) == {1, 2, 3, 4}, f"Level {level_num}: got tags {sorted(dumps.keys())}"

    # Compact live entities (category != 0) into (id, 640 bytes) records to keep fixture small
    ent_bytes = dumps[3]
    live_ents = bytearray()
    live_count = 0
    for i in range(1, 2048):
        rec = ent_bytes[i * 640:(i + 1) * 640]
        cat = struct.unpack_from("<i", rec, 4)[0]
        if cat != 0:
            live_ents += struct.pack("<I", i) + rec
            live_count += 1

    out = struct.pack("<IIII", level_num, faction, mission, live_count)
    out += dumps[4]     # 4 bytes: liveEntityHead
    out += dumps[1]     # 12 * 1762 bytes: players
    out += dumps[2]     # 12 * 16 bytes: AI headers
    out += live_ents    # live_count * 644 bytes
    sys.stdout.buffer.write(out)
    print(f"Level {level_num:2d} (F{faction} M{mission}): live={live_count}, head={struct.unpack_from('<I', dumps[4])[0]}", file=sys.stderr)

def main():
    if len(sys.argv) == 3 and sys.argv[1] == "level":
        worker(int(sys.argv[2]))
        return
    blob = bytearray(struct.pack("<I", len(LEVELS)))
    for lvl in LEVELS:
        env = dict(os.environ, QEMU_LEVEL=str(lvl - 1), PYTHONPATH=".")
        p = subprocess.run([sys.executable, __file__, "level", str(lvl)], env=env, stdout=subprocess.PIPE, check=True)
        blob += struct.pack("<I", len(p.stdout)) + p.stdout
    dest = Path(__file__).resolve().parent / "movement/startup-original.bin"
    dest.write_bytes(blob)
    print(f"wrote {dest} ({len(blob)} bytes)")

if __name__ == "__main__":
    main()
