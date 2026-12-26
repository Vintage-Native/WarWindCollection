"""D4 part 2b: carry-in to the next mission (0x480622..0x48072b, 0x47dd30, 0x47ddd0, 0x459900, 0x480240) under QEMU.

Writes movement/hall-carry.bin.
Run from the collection root with python3 checks/ww2/check-hall-carry.py
"""
import json, os, struct, zlib
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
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

REGIONS = [
    (0x5c8d60, 0x140000),
    (0x8ee0de, 0x6e2 * 13),
    (0x72b190, 0x18000),
    (0x76f630, 0x140000),
    (0x8af630, 0x1400),
    (0x743940, 0x3c00),
    (0x4c6d3c, 4),
    (0x4b3038, 4),
    (0x4b3034, 4),
    (0x4c5cec, 4),
    (0x4c5fb8, 4),
    (0x4bbdc4, 1),
    (0x4b7a70, 4),
    (0x4e9e20, 4),
    (0x4c60fc, 4),
    (0x4cf954, 4),
    (0x4cf944, 4),
]

def ent(i, off): return 0x5c8d60 + 640 * i + off
def shad(i, off): return 0x76f630 + 640 * i + off
def carry(k, off): return 0x8af630 + 640 * k + off
def citem(k, s, off): return 0x743940 + 0x780 * k + 640 * s + off
P1 = 0x8ee0de + 0x6e2

def base(mission=1, local=1, leader=4, mx=15, my=20, pokes=()):
    return [
        (0x4c6d3c, 4, 4),
        (0x4b3038, 0, 4),
        (0x4b3034, mission, 4),
        (0x4c5cec, 0, 4),
        (0x4c5fb8, 0, 4),
        (0x4bbdc4, 0, 1),
        (0x4b7a70, local, 4),
        (P1 + 0x37e, leader, 4),
        (0x4e9e20, mx, 2),
        (0x4e9e22, my, 2),
    ] + list(pokes)

def carried_unit(k, type_id, owner=1, x=10, y=12, items=()):
    p = [
        (carry(k, 0), type_id, 4),
        (carry(k, 4), 1, 4),
        (carry(k, 0x4a), owner, 4),
        (carry(k, 0x4e), x, 2),
        (carry(k, 0x50), y, 2),
        (carry(k, 0x56), 0x200001, 4),
        (carry(k, 0x14e), 0x140, 4),
        (carry(k, 0xca), 1, 4),
    ]
    for s, (itype, qty) in enumerate(items):
        p += [
            (carry(k, 0xba + 4 * s), 1, 4),
            (citem(k, s, 0), itype, 4),
            (citem(k, s, 4), 7, 4),
            (citem(k, s, 0x62), qty, 4),
        ]
    return p

CASES = [
    ("gate_mode8", base(pokes=[(0x4c6d3c, 8, 4)])),
    ("gate_network", base(pokes=[(0x4b3038, 1, 4)])),
    ("gate_mission0", base(mission=0)),
    ("gate_tutorial", base(pokes=[(0x4c5cec, 1, 4)])),
    ("gate_flag4c5fb8", base(pokes=[
        (0x4c5fb8, 1, 4),
        (ent(10, 0x4a), 0x5a, 4),
        (ent(10, 4), 1, 4),
    ])),
    ("leader_normal", base(mission=0, mx=25, my=30)),
    ("leader_sentinel_x", base(mission=0, mx=0xc8, my=30)),
    ("leader_sentinel_y", base(mission=0, mx=25, my=0xc8)),
    ("reload_flag_copies_shadow", base(pokes=[
        (0x4bbdc4, 1, 1),
        (ent(10, 0), 0x0c, 4),
        (ent(10, 4), 1, 4),
        (ent(10, 0x4a), 0x5a, 4),
        (ent(10, 0x4e), 11, 2),
        (ent(10, 0x50), 12, 2),
    ] + carried_unit(0, 0x0d, x=20, y=22))),
    ("carry_units_and_items", base(pokes=[
        (shad(10, 4), 1, 4), (shad(10, 0x4a), 0x5a, 4), (shad(10, 0x4e), 14, 2), (shad(10, 0x50), 15, 2),
        (shad(11, 4), 1, 4), (shad(11, 0x4a), 0x5b, 4), (shad(11, 0x4e), 16, 2), (shad(11, 0x50), 17, 2),
        (shad(12, 4), 1, 4), (shad(12, 0x4a), 0x63, 4), (shad(12, 0x4e), 18, 2), (shad(12, 0x50), 19, 2),
    ] + carried_unit(0, 0x0c, items=[(0x13, 3), (0x15, 1)])
      + carried_unit(1, 0x0e, items=[(0x14, 2)]))),
    ("carry_vehicle_boarding", base(pokes=[
        (ent(30, 0), 0x2b, 4), (ent(30, 4), 2, 4), (ent(30, 0x4a), 0, 4),
        (ent(30, 0x4e), 22, 2), (ent(30, 0x50), 24, 2),
        (shad(10, 4), 1, 4), (shad(10, 0x4a), 0x5a, 4), (shad(10, 0x4e), 22, 2), (shad(10, 0x50), 24, 2),
    ] + carried_unit(0, 0x0c))),
    ("carry_vehicle_neutralized", base(pokes=[
        (ent(30, 0), 0x2b, 4), (ent(30, 4), 2, 4), (ent(30, 0x4a), 0x5a, 4),
        (ent(30, 0x4e), 22, 2), (ent(30, 0x50), 24, 2),
        (ent(30, 0xba), 31, 4),
        (ent(31, 0), 0x0c, 4), (ent(31, 4), 1, 4), (ent(31, 0x4a), 0x5b, 4),
        (ent(32, 0), 0x2b, 4), (ent(32, 4), 2, 4), (ent(32, 0x4a), 0, 4),
        (ent(32, 0x4e), 26, 2), (ent(32, 0x50), 26, 2),
        (ent(32, 0xba), 33, 4),
        (ent(33, 0), 0x0c, 4), (ent(33, 4), 1, 4), (ent(33, 0x4a), 1, 4),
    ])),
    ("carry_overflow_8", base(pokes=sum([
        [(shad(20 + k, 4), 1, 4), (shad(20 + k, 0x4a), 0x5a, 4), (shad(20 + k, 0x4e), 10 + k, 2), (shad(20 + k, 0x50), 10, 2)]
        for k in range(9)
    ], []) + sum([carried_unit(k, 0x0c) for k in range(8)], []))),
    ("rebuild_links_and_occupants", base(pokes=[
        (ent(40, 0), 0x0c, 4), (ent(40, 4), 1, 4), (ent(40, 0x4a), 1, 4), (ent(40, 0x4e), 30, 2), (ent(40, 0x50), 30, 2),
        (ent(41, 0), 0x0c, 4), (ent(41, 4), 1, 4), (ent(41, 0x4a), 1, 4), (ent(41, 0x4e), 128, 2), (ent(41, 0x50), 10, 2),
        (ent(42, 0), 0x0c, 4), (ent(42, 4), 1, 4), (ent(42, 0x4a), 1, 4), (ent(42, 0x4e), 0xffff, 2), (ent(42, 0x50), 10, 2),
    ])),
]

def emit(tag, a, n):
    return f"mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"

def poke_asm(a, v, size):
    return {4: f"movl ${v & 0xffffffff},{a}\n", 2: f"movw ${v & 0xffff},{a}\n", 1: f"movb ${v & 0xff},{a}\n"}[size]

def main():
    q.put(0x48072b, b"\xc3")
    q.put(0x448680, q.assemble(f"pushal\nlea 32(%esp),%esi\nmov $0x70,%al\nmov $16,%ecx\nmov ${DUMP},%edx\ncall *%edx\npopal\nret"))
    original = bytes(q.memory)
    blob = bytearray(b"HCY1" + struct.pack("<I", len(CASES)))
    def deflate(b):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return c.compress(b) + c.flush()

    for name, pokes in CASES:
        q.memory[:] = original
        body = "".join(poke_asm(*p) for p in pokes)
        body += "".join(emit(k, a, n) for k, (a, n) in enumerate(REGIONS))
        body += "pushal\nmov $0x480622,%eax\ncall *%eax\npopal\n"
        body += "".join(emit(0x80 + k, a, n) for k, (a, n) in enumerate(REGIONS))
        data = q.run(body, setup=True, timeout=300)
        dumps, errors, pos = {}, [], 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from("<I", data, pos + 1)[0]
            if tag == 0x70:
                errors.append(data[pos + 5:pos + 5 + n].hex())
            else:
                dumps[tag] = data[pos + 5:pos + 5 + n]
            pos += 5 + n
        assert not errors, (name, errors)
        assert sorted(dumps) == list(range(len(REGIONS))) + [0x80 + k for k in range(len(REGIONS))], (name, sorted(dumps))
        changed = sum(1 for k in range(len(REGIONS)) for x, y in zip(dumps[k], dumps[0x80 + k]) if x != y)
        print(f"{name}: {changed} bytes changed")
        h = json.dumps(dict(name=name)).encode()
        blob += struct.pack("<II", len(h), len(REGIONS)) + h
        for (a, n), x, y in zip(REGIONS, [dumps[k] for k in range(len(REGIONS))], [dumps[0x80 + k] for k in range(len(REGIONS))]):
            cx, cy = deflate(x), deflate(y)
            blob += struct.pack("<IIII", a, n, len(cx), len(cy)) + cx + cy
    out = Path(__file__).resolve().parent / "movement/hall-carry.bin"
    out.write_bytes(blob)
    print(f"hall-carry: {len(CASES)} cases, {len(blob)} bytes written to {out}")

if __name__ == "__main__":
    main()
