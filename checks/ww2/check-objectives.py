"""QEMU differential check for 0x4012c0 (all 64 tutorial + campaign + alternate objective records)
across 4 world states (256 evaluations total).

Writes movement/objectives-4012c0.bin.
Run from the collection root with python3 checks/ww2/check-objectives.py
"""
import os, struct
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"  # Level 13 (Overlord M0)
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

# Build table of all 64 objective addresses at 0x205000
ADDRS = (
    [0x4b3048 + 263 * m for m in range(12)]                          # 12 tutorial objectives
    + [0x4b325c + 263 * (12 * f + m) for f in range(1, 5) for m in range(12)]  # 48 campaign objectives
    + [0x4b3a90 + 263 * a for a in range(4)]                         # 4 alternate objectives
)
assert len(ADDRS) == 64
q.put(0x205000, struct.pack("<64I", *ADDRS))

# Stub 0x44bef0 for 0x480420
q.put(0x44bef0, b"\x31\xc0\xc3")
q.put(0x47679b, b"\xc3")

def call(a): return f"movl ${a},%eax\ncall *%eax\n"

# Loop calling 0x4012c0(0, ADDRS[i]) for i=0..63, storing 1-byte results at 0x206000
EVAL_ALL = """
mov $0,%ebx
1:
mov 0x205000(,%ebx,4),%eax
push %eax
push $0
movl $0x4012c0,%ecx
call *%ecx
add $8,%esp
mov %al,0x206000(%ebx)
inc %ebx
cmp $64,%ebx
jl 1b
mov $1,%al
mov $0x206000,%esi
mov $64,%ecx
mov $0x206f00,%edx
call *%edx
"""

BASE_SETUP = (
    "movl $1,0x4b7a70\n"
    "movl $0,0x4b3038\n"
    "movl $0,0x4b3034\n"
    "movl $2,0x8ee7ea\n"
    "movw $3,0x4e9e20\n"
    "movw $7,0x4e9e22\n"
    "movb $0,0x4c6174\n"
    "movb $0,0x4c5cec\n"
    "movl $0,0x4c5fb8\n"
    + call(0x480420)
    + call(0x47b3e0)
    + "push $2\n" + call(0x464cf0) + "add $4,%esp\n"
    + call(0x476358)
)

# State 1: remove all non-P1 entities (owner != 1), give P1 high resources/tech, place goal at leader's cell (3,7)
CLEAR_ENEMIES = """
mov $1,%ebx
2:
mov %ebx,%eax
imul $640,%eax,%eax
cmpl $0,0x5c8d64(%eax)
je 3f
cmpl $1,0x5c8daa(%eax)
je 3f
movl $0,0x5c8d64(%eax)
3:
inc %ebx
cmp $2048,%ebx
jl 2b
movl $0x47dd30,%eax
call *%eax
movl $50000,0x8eeab2
movl $5000,0x8eeae6
movl $0xffffffff,0x8eeaea
movl $3,0x8ee7b8
movl $7,0x8ee7ba
"""

# State 2: kill P1 leader
KILL_LEADER = "movl $0,0x8eeb3e\n"

# State 3: leader at goal cell (3,7) with enemies still alive, plus some buildings/resources
PARTIAL_STATE = """
movl $3,0x8ee7b8
movl $7,0x8ee7ba
movl $10000,0x8eeab2
movl $5000,0x8eeae6
movl $10,0x8eeb32
movl $10,0x8eeb36
movl $0x200,0x8eeaee
"""

states = [
    ("fresh_lvl13", ""),
    ("all_enemies_cleared", CLEAR_ENEMIES),
    ("leader_dead", KILL_LEADER),
    ("partial_goal_and_res", PARTIAL_STATE),
]

out = bytearray(struct.pack("<II", len(states), len(ADDRS)))
out += struct.pack("<64I", *ADDRS)
for name, extra in states:
    raw = q.run(BASE_SETUP + extra + EVAL_ALL, setup=False, timeout=180)
    # skip any 0xfd/0xfa/0xf9 hook packets before tag 1
    pos = 0
    res = None
    while pos < len(raw):
        tag = raw[pos]
        if tag == 0xfd: pos += 49; continue
        if tag in (0xfa, 0xf9): pos += 1; continue
        if tag == 0xf8: raise RuntimeError(f"{name}: unstubbed import #{raw[pos+1]}: {q.import_names[raw[pos+1]]}")
        n = struct.unpack_from("<I", raw, pos + 1)[0]
        if tag == 1:
            res = raw[pos + 5:pos + 5 + n]
            break
        pos += 5 + n
    assert res is not None and len(res) == 64
    ones = sum(1 for b in res if b != 0)
    print(f"state {name:22s}: {ones}/64 objectives true")
    nb = name.encode()
    out += struct.pack("<I", len(nb)) + nb + res

Path("movement/objectives-4012c0.bin").write_bytes(out)
print(f"wrote movement/objectives-4012c0.bin ({len(out)} bytes)")
