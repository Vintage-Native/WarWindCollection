"""Differential check for 0x46e8e0 (mission cursor resolver) under QEMU.

Writes movement/cursor-46e8e0.bin.
Run from the collection root with python3 checks/ww2/check-cursor.py
"""
import os, struct
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
STUBS = 0x207100
OUT_RES = 0x206c00
OUT_ANIM = 0x206c04
OUT_CALLED = 0x206c08
STUB_HIT = 0x206c0c
STUB_MX = 0x206c10
STUB_MY = 0x206c12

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

def jmp(src, dst):
    return f"movb $0xe9,{src}\nmovl ${(dst - src - 5) & 0xffffffff},{src + 1}\n"

# Stub 0x44c240(&xy): write STUB_MX, STUB_MY
s_mouse = STUBS
q.put(s_mouse, q.assemble(f"""mov 4(%esp),%eax
movw {STUB_MX},%cx
movw %cx,(%eax)
movw {STUB_MY},%cx
movw %cx,2(%eax)
ret"""))

# Stub 0x44beb0(&cur): return sentinel resId=0x11111111, animated=0xff so 0x44c260 is always called unless early return
s_getcur = s_mouse + 0x40
q.put(s_getcur, q.assemble("""mov 4(%esp),%eax
movl $0x11111111,(%eax)
movb $0xff,0x10(%eax)
ret"""))

# Stub 0x44c260(resId, start, end, loop, anim): record (resId, anim, called=1)
s_setcur = s_getcur + 0x40
q.put(s_setcur, q.assemble(f"""mov 4(%esp),%eax
mov %eax,{OUT_RES}
mov 20(%esp),%eax
mov %eax,{OUT_ANIM}
movl $1,{OUT_CALLED}
ret"""))

# Stub 0x479820(mx, my, z): return STUB_HIT
s_hit = s_setcur + 0x40
q.put(s_hit, q.assemble(f"""mov {STUB_HIT},%eax
ret"""))

def call(addr):
    return f"mov ${addr},%eax\ncall *%eax\n"

def E(i): return 0x5c8d60 + 640 * i

patches = jmp(0x44c240, s_mouse) + jmp(0x44beb0, s_getcur) + jmp(0x44c260, s_setcur) + jmp(0x479820, s_hit)

def run_case(name, mx, my, hit, extra_asm=""):
    s = (
        patches
        + "movl $1,0x4b7a70\n"
        + "movl $0,0x743314\nmovl $0,0x743318\n"
        + "movb $1,0x4c5fa0\n"
        + "movw $0,0x4c94b8\nmovl $0,0x4c94b4\n"
        + "movl $0,0x4c5e58\nmovl $0,0x4c6178\n"
        + "movl $0,0x4df390\n"
        + call(0x482ff0)
        + call(0x47dd30)
        # Clear entire sight grid 0x4df390 (all visible) so hit tests aren't shrouded
        + "mov $0x4df390,%edi\nmov $0x80,%ecx\nxor %eax,%eax\ncld\nrep stosl\n"
        + f"movw ${mx},{STUB_MX}\nmovw ${my},{STUB_MY}\nmovl ${hit},{STUB_HIT}\n"
        + f"movl $0,{OUT_RES}\nmovl $0,{OUT_ANIM}\nmovl $0,{OUT_CALLED}\n"
        + extra_asm
        + call(0x46e8e0)
        + f"mov $1,%al\nmov ${OUT_RES},%esi\nmov $12,%ecx\nmov ${DUMP},%edx\ncall *%edx\n"
    )
    raw = q.run(s, setup=True, timeout=180)
    assert raw[0] == 1
    res, anim, called = struct.unpack_from("<III", raw, 5)
    return res, anim, called

# Level 13: id=1 is Overlord leader (cat=1, type=31, own=1, pos=(3,7)),
#           id=3 is Hover Pod (cat=2, type=43, own=0, pos=(6,10), hp=90),
#           id=4 is Imperial Guard (cat=1, own=1)
sel1 = "movl $1,0x4c5e58\nmovl $1,0x4c6178\n"
cases = [
    ("sidebar",          500, 100, 0,  sel1),
    ("outside_top",      100,  10, 0,  sel1),
    ("unsel_own_unit",    80, 193, 1,  ""),
    ("unsel_ground",     100, 100, 0,  ""),
    ("sel_ground_pass",  104, 193, 0,  sel1),
    ("sel_friendly",      80, 193, 1,  sel1),
    ("sel_enemy_unit",   104, 193, 62, sel1),
    ("sel_board_pod",    152, 265, 3,  sel1),
    ("veh_on_pod",       152, 265, 3,  f"movl $1,{E(2)+0x4a}\nmovl $2,0x4c5e58\nmovl $2,0x4c6178\n"),
    ("sel_wrecked_pod",  152, 265, 3,  sel1 + f"movl $0,{E(3)+0xca}\n"),
    ("sel_flying_pod",   152, 265, 3,  sel1 + f"orl $0x200000,{E(3)+0x56}\n"),
    ("pm_facing_ne",     200,  50, 0,  sel1 + "movw $7,0x4c94b8\n"),
    ("pm_attack_unit",   104, 193, 1,  sel1 + "movw $0xb,0x4c94b8\n"),
    ("pm_move_inv",      104, 193, 0,  sel1 + "movw $0xc,0x4c94b8\n"),
    ("pm_harvest",       104, 193, 0,  sel1 + "movw $8,0x4c94b8\n"),
    ("pm_spell_31",      104, 193, 0,  sel1 + "movw $0xf,0x4c94b8\nmovl $0x31,0x4c94b4\n"),
]

out = bytearray(struct.pack("<I", len(cases)))
for name, mx, my, hit, asm in cases:
    res, anim, called = run_case(name, mx, my, hit, asm)
    nb = name.encode()
    out += struct.pack("<I", len(nb)) + nb + struct.pack("<III", res, anim, called)
    print(f"  {name:18s}: called={called} res=0x{res:08x} anim={anim}")

Path("movement/cursor-46e8e0.bin").write_bytes(out)
print(f"wrote movement/cursor-46e8e0.bin ({len(out)} bytes)")
