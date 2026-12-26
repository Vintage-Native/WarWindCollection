"""D4 part 2c-2: Hall of Heroes rendering, stat helpers, tooltips & cursor under QEMU.

Covers: 0x40db10, 0x458db0, 0x458e00, 0x458e50, 0x458f30, 0x459cf0..0x45a540,
0x45aac0, 0x45b320, 0x45b440, 0x45bcf0, 0x45c2d0, 0x45c460, 0x45e810, 0x45e950, 0x45e9d0.

Writes movement/hall-render.bin.
Run from the collection root with python3 checks/ww2/check-hall-render.py
"""
import json, os, struct, zlib
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
STUBS = 0x207100
CURSOR = 0x206bf0      # word x, word y
CUR_INFO = 0x206bf4    # dword resID, byte anim
STRBUF = 0x206800      # 8 x 32-byte ring buffer for 0x448df0
STRIDX = 0x206900      # dword ring index
TMPBUF = 0x206910      # scratch for packing draw events with strings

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

stub_cursor = STUBS
stubs = {}
def add_stub(name, src):
    global stub_cursor
    code = q.assemble(src)
    assert len(code) <= 0x100, (name, len(code))
    q.put(stub_cursor, code)
    stubs[name] = stub_cursor
    stub_cursor += 0x100

def add_dword_hook(name, tag, nargs, retval=None):
    code = f"pushal\nmov ${tag},%al\nlea 36(%esp),%esi\nmov ${4 * nargs},%ecx\nmov ${DUMP},%edx\ncall *%edx\npopal\n"
    if retval is not None:
        code += f"mov ${retval},%eax\n"
    code += "ret"
    add_stub(name, code)

def add_str_hook(name, tag, prefix_dwords, retval=None):
    # Copies prefix_dwords from [esp+36..] into TMPBUF, then copies C string at [esp+36+4*prefix_dwords] (up to 96 bytes)
    code = f"""pushal
mov ${TMPBUF},%edi
lea 36(%esp),%esi
mov ${prefix_dwords},%ecx
cld
rep movsd
mov (%esi),%esi
xor %ecx,%ecx
1: mov (%esi,%ecx,1),%al
mov %al,(%edi,%ecx,1)
test %al,%al
je 2f
inc %ecx
cmp $95,%ecx
jb 1b
movb $0,(%edi,%ecx,1)
2: add ${4 * prefix_dwords},%ecx
mov ${TMPBUF},%esi
mov ${tag},%al
mov ${DUMP},%edx
call *%edx
popal
"""
    if retval is not None:
        code += f"mov ${retval},%eax\n"
    code += "ret"
    add_stub(name, code)

add_dword_hook("sprite", 0x60, 5)
add_dword_hook("fillRect", 0x61, 5)
add_dword_hook("frameRect", 0x62, 6)
add_dword_hook("setFont", 0x63, 1)
add_dword_hook("moveCursor", 0x64, 2)
add_dword_hook("drawChar", 0x65, 1)
add_str_hook("drawText", 0x66, 0)
add_dword_hook("drawStringID", 0x67, 1)
add_str_hook("drawCenteredText", 0x68, 3)
add_dword_hook("drawCenteredStringID", 0x69, 4)
add_str_hook("drawWrappedScroll", 0x6a, 7, retval=19)
add_str_hook("drawWrappedBox", 0x6b, 5, retval=3)
add_dword_hook("stonePanel", 0x6c, 5)
add_dword_hook("setCursor", 0x6d, 5)

add_stub("getCursor", f"mov 4(%esp),%eax\nmovw {CURSOR},%cx\nmovw %cx,(%eax)\nmovw {CURSOR + 2},%cx\nmovw %cx,2(%eax)\nret")
add_stub("getCursorInfo", f"""mov 4(%esp),%eax
mov {CUR_INFO},%ecx
mov %ecx,(%eax)
movb {CUR_INFO + 4},%cl
movb %cl,16(%eax)
ret""")

# 0x448df0(resID): format "S%08x" into STRBUF[(STRIDX++ & 7)*32]; for 0x80000296..0x80000299 append " %d"
add_stub("resolveString", f"""push %ebx
push %esi
push %edi
mov {STRIDX},%eax
mov %eax,%ecx
inc %eax
and $7,%eax
mov %eax,{STRIDX}
shl $5,%ecx
add ${STRBUF},%ecx
mov %ecx,%edi
mov 16(%esp),%ebx
movb $0x53,(%edi)
inc %edi
mov $8,%esi
1: mov %ebx,%eax
shr $28,%eax
cmp $10,%al
jb 2f
add $0x57,%al
jmp 3f
2: add $0x30,%al
3: mov %al,(%edi)
inc %edi
shl $4,%ebx
dec %esi
jne 1b
mov 16(%esp),%ebx
cmp $0x80000296,%ebx
jb 4f
cmp $0x80000299,%ebx
ja 4f
movb $0x20,(%edi)
movb $0x25,1(%edi)
movb $0x64,2(%edi)
add $3,%edi
4: movb $0,(%edi)
mov %ecx,%eax
pop %edi
pop %esi
pop %ebx
ret""")

HOOKS = [
    (0x44be50, "sprite"),
    (0x44d100, "fillRect"),
    (0x44d3b0, "frameRect"),
    (0x44c460, "setFont"),
    (0x44c490, "moveCursor"),
    (0x44c500, "drawChar"),
    (0x44c560, "drawText"),
    (0x44c590, "drawStringID"),
    (0x44c6d0, "drawCenteredText"),
    (0x44c710, "drawCenteredStringID"),
    (0x44c780, "drawWrappedScroll"),
    (0x44c920, "drawWrappedBox"),
    (0x419b50, "stonePanel"),
    (0x44c260, "setCursor"),
    (0x44c240, "getCursor"),
    (0x44beb0, "getCursorInfo"),
    (0x448df0, "resolveString"),
]

# Tracked regions for state verification
TRACKED = [
    (0x4c467c, 0x10),   # 0x4c467c..0x4c468b
    (0x4c4810, 0x2c),   # 0x4c4810..0x4c483b (incl. 4c4830, 4c4834)
    (0x4c5560, 0x80),   # 0x4c5560..0x4c55df
    (0x4c6124, 0x0c),   # 0x4c6124..0x4c612f (status bar)
    (0x4dc740, 0x80),   # 0x4dc740..0x4dc7bf (name buffers)
    (0x5c4460, 0x5a),   # status text buffer
    (0x743910, 0x28),   # collected skills
]

def dump_all():
    s = ""
    for i, (a, n) in enumerate(TRACKED):
        s += f"mov ${i + 1},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"
    return s

def read_stream(raw):
    pos = 0
    regs = {}
    draws = []
    ret_vals = []
    while pos < len(raw):
        tag = raw[pos]
        ln = struct.unpack_from("<I", raw, pos + 1)[0]
        data = raw[pos + 5 : pos + 5 + ln]
        pos += 5 + ln
        if 1 <= tag <= len(TRACKED):
            regs[TRACKED[tag - 1][0]] = data
        elif tag == 0x70:
            ret_vals.append(struct.unpack("<i", data)[0])
        elif 0x60 <= tag <= 0x6d:
            draws.append((tag, data))
    return regs, draws, ret_vals

def encode_draws(draws):
    out = []
    for tag, data in draws:
        if tag in (0x60, 0x61, 0x6c, 0x6d):
            vals = list(struct.unpack("<5i", data))
            out.append([tag] + vals)
        elif tag == 0x62:
            vals = list(struct.unpack("<6i", data))
            out.append([tag] + vals)
        elif tag in (0x63, 0x65, 0x67):
            vals = list(struct.unpack("<1i", data))
            out.append([tag] + vals)
        elif tag == 0x64:
            vals = list(struct.unpack("<2i", data))
            out.append([tag] + vals)
        elif tag == 0x66:
            out.append([tag, data.decode("latin1")])
        elif tag == 0x68:
            x, y, w = struct.unpack_from("<3i", data, 0)
            s = data[12:].decode("latin1")
            out.append([tag, x, y, w, s])
        elif tag == 0x69:
            vals = list(struct.unpack("<4i", data))
            out.append([tag] + vals)
        elif tag == 0x6a:
            vals = list(struct.unpack_from("<7i", data, 0))
            s = data[28:].decode("latin1")
            out.append([tag] + vals + [s])
        elif tag == 0x6b:
            vals = list(struct.unpack_from("<5i", data, 0))
            s = data[20:].decode("latin1")
            out.append([tag] + vals + [s])
    return out

def write_u8(addr, v): return f"movb ${v & 0xff},{addr}\n"
def write_u16(addr, v): return f"movw ${v & 0xffff},{addr}\n"
def write_u32(addr, v): return f"movl ${v & 0xffffffff},{addr}\n"
def write_str(addr, s):
    out = ""
    for i, b in enumerate(s.encode("latin1") + b"\x00"):
        out += write_u8(addr + i, b)
    return out

def zero_range(addr, n):
    return f"mov ${addr},%edi\nxor %eax,%eax\nmov ${n // 4},%ecx\ncld\nrep stosl\n"

def common_reset():
    s = ""
    for addr, name in HOOKS:
        s += jmp(addr, stubs[name])
    s += write_u32(STRIDX, 0)
    s += zero_range(0x4c467c, 0x1c4)
    s += zero_range(0x4c5560, 0x80)
    s += zero_range(0x4c6124, 0x10)
    s += zero_range(0x4dc740, 0x80)
    s += zero_range(0x5c4460, 0x60)
    s += zero_range(0x743910, 0x28)
    s += zero_range(0x76c200, 0x40)
    s += zero_range(0x8b3430, 0x40)
    s += zero_range(0x749540, 0x10)
    s += zero_range(0x8b5430, 0x10)
    s += write_u32(0x4c4810, -1)
    s += write_u32(0x4c4818, -1)
    s += write_u32(0x4c5560, -1)
    s += write_u32(0x4c67c0, 0)
    s += write_u32(0x4b3034, 1)    # missionIndex = 1
    s += write_u32(0x4b7a70, 1)    # localPlayer = 1
    s += write_u32(0x8ee7ea, 1)    # P1 faction = 1
    s += write_u32(0x4c4684, 1)    # screenMode = 1
    s += write_u16(0x4c55bc, 1)    # briefing tab active
    s += write_u16(CURSOR, 10)
    s += write_u16(CURSOR + 2, 10)
    return s

def seed_unit_at(base, utype, exp=5, equip=2, skills=(1, -1, 2, 0, 3, 2, 1, 1, 0, 2, 1, 1), name="", flags48=0, cargo=(0, 0, 0)):
    s = zero_range(base, 0x280)
    s += write_u32(base + 0x00, utype)
    s += write_u32(base + 0x04, 1)
    s += write_u32(base + 0x4a, 1)
    s += write_u16(base + 0x48, flags48)
    s += write_u32(base + 0x11e, exp)
    s += write_u32(base + 0x14e, equip)
    for i, v in enumerate(skills):
        s += write_u32(base + 0x102 + 4 * i, v)
    for i, c in enumerate(cargo):
        s += write_u32(base + 0xba + 4 * i, c)
    if name:
        s += write_str(base + 0x152, name)
    return s

def call_render(setup_asm, cursor=(10, 10)):
    s = common_reset()
    s += write_u16(CURSOR, cursor[0]) + write_u16(CURSOR + 2, cursor[1])
    s += setup_asm
    s += "mov $0x45c460,%eax\ncall *%eax\n"
    s += dump_all()
    raw = q.run(s, setup=True, timeout=300)
    regs, draws, _ = read_stream(raw)
    return regs, encode_draws(draws)

def call_stats():
    s = common_reset()
    # Hero 0 (type 0x0c), Veteran 0 (type 0x0d), Deploy 0 (type 0x0e)
    s += seed_unit_at(0x8b0a30, 0x0c, exp=7, equip=5, flags48=0x0408)
    s += seed_unit_at(0x76e210, 0x0d, exp=4, equip=0x10000000, flags48=0x0800)
    s += seed_unit_at(0x8af630, 0x0e, exp=2, equip=0x00800000, flags48=0x0400)
    # Also set entity[0x0c]+0x14e |= 1 for 0x45b440 test, and player 2 +0x5a = 0xa0000000
    s += write_u32(0x5c8d60 + 640 * 0x0c + 0x14e, 1)
    s += write_u32(0x5c8d60 + 640 * 0x0d + 0x4a, 2)
    s += write_u32(0x5c8d60 + 640 * 0x0e + 0x4a, 2)
    s += write_u32(0x8eeaee, 0xa0000000)

    def rec_call(asm):
        return asm + f"mov %eax,{TMPBUF}\nmov $0x70,%al\nmov ${TMPBUF},%esi\nmov $4,%ecx\nmov ${DUMP},%edx\ncall *%edx\n"

    def icall(addr): return f"mov ${addr},%eax\ncall *%eax\n"
    s += rec_call(f"push $0x30\npush $100\npush $50\n{icall('0x40db10')}add $12,%esp\n")
    s += rec_call(f"push $0x30\npush $100\npush $120\n{icall('0x40db10')}add $12,%esp\n")
    s += rec_call(f"push $0x0c\n{icall('0x45b440')}add $4,%esp\n")
    s += rec_call(f"push $0x0d\n{icall('0x45b440')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a0c0')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a1c0')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a2c0')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a3c0')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a480')}add $4,%esp\n")
    s += rec_call(f"push $0\n{icall('0x45a540')}add $4,%esp\n")
    raw = q.run(s, setup=True, timeout=300)
    _, _, rets = read_stream(raw)
    return rets

def call_cursor(marker, cur_res, cur_anim):
    s = common_reset()
    s += write_u16(0x4c94b8, marker)
    s += write_u32(CUR_INFO, cur_res)
    s += write_u8(CUR_INFO + 4, cur_anim)
    s += write_u32(0x4c5e58, 0)
    s += "mov $0x45c2d0,%eax\ncall *%eax\n"
    raw = q.run(s, setup=True, timeout=300)
    _, draws, _ = read_stream(raw)
    return encode_draws(draws)

# Build cases
cases = []
def add_case(name, setup_desc, asm, cursor=(10, 10)):
    regs, draws = call_render(asm, cursor=cursor)
    cases.append({
        "name": name,
        "kind": "render",
        "setup": setup_desc,
        "cursor": list(cursor),
        "draws": draws,
        "state": {f"0x{a:x}": regs[a].hex() for a, _ in TRACKED},
    })
    print(f"  {name}: {len(draws)} draws")

print("Recording Hall render QEMU reference...")

# 1. Stat helpers
stat_rets = call_stats()
cases.append({"name": "stats_helpers", "kind": "stats", "rets": stat_rets})
print(f"  stats_helpers: {stat_rets}")

# 2. Story dialog (hover 0, 1, 2)
for hov in (0, 1, 2):
    add_case(
        f"story_hover_{hov}",
        {"storyActive": 1, "storyIdx": 3, "storyHover": hov},
        write_u32(0x4c4828, 1) + write_u32(0x4c481c, 3) + write_u8(0x4c482c, hov),
    )

# 3. Normal Hall: briefing tab + first-measure flags + 2 heroes offered
add_case(
    "briefing_and_heroes",
    {"heroesAvail": 2, "heroOffers": [0x0c, 0x0d, 0, 0], "briefInit": 1, "briefScroll": 2},
    write_u32(0x4c47d4, 2) + write_u32(0x4c47b0, 0x0c) + write_u32(0x4c47b4, 0x0d)
    + write_u32(0x4c467c, 1) + write_u32(0x4c5570, 2),
)

# 4. Help tab active + first-measure flag
add_case(
    "help_tab_init",
    {"briefTab": 0, "helpTab": 1, "helpInit": 1, "helpScroll": 1},
    write_u16(0x4c55bc, 0) + write_u16(0x4c55b8, 1) + write_u32(0x4c4680, 1) + write_u32(0x4c557c, 1),
)

# 5. Selected hero card (with items, skills, bio)
hero_card_asm = (
    write_u32(0x4c47d4, 2)
    + write_u32(0x4c47a0, 1)
    + write_u32(0x4c47b0, 0x0c)
    + write_u8(0x4c5584, 0x0c)
    + write_u8(0x4c5588, 0x0c)
    + write_u32(0x4c67c0, 1)
    + write_u8(0x4c55a8, 1)
    + seed_unit_at(0x8b0a30, 0x0c, exp=9, equip=2, cargo=(1, 0, 0))
    + write_u32(0x74d3e0 + 0x08, 4)
    + write_u32(0x74d3e0 + 0x52, 0x80010123)
)
add_case("hero_card_inspect", {"heroCard": True}, hero_card_asm)

# 6. Pressed buttons: 0 (continue), 9 (quit), 0x22 (main menu), 0x10 (help), 0x11 (briefing)
for p in (0, 9, 0x22, 0x10, 0x11):
    add_case(f"pressed_0x{p:x}", {"pressed": p}, write_u32(0x4c5560, p))

# 7. Army card: normal + custom name + cargo + skills + equip
army_asm = (
    write_u32(0x4c55a0, 2)
    + write_u32(0x4c5590, 1)
    + write_u32(0x8b3430, 1)
    + write_u32(0x8b3434, 1)
    + write_u32(0x76c214, 10)
    + seed_unit_at(0x5c8d60 + 640 * 10, 0x0c, exp=6, equip=1, name="Alpha", cargo=(11, 0, 0))
    + write_u32(0x5c8d60 + 640 * 11 + 0x08, 3)
    + write_u32(0x5c8d60 + 640 * 11 + 0x52, 0x80010150)
)
add_case("army_card_custom", {"armyCard": "custom"}, army_asm)

# 8. Army card in rename mode
add_case("army_card_rename", {"armyCard": "rename"}, army_asm + write_u8(0x4c5564, 1))

# 9. Confirm modals (continue hover 1, discard hover 2, menu hover 0)
add_case("modal_cont_h1", {"modal": "cont", "hov": 1}, write_u16(0x4c55ac, 1) + write_u16(0x749540, 1))
add_case("modal_disc_h2", {"modal": "disc", "hov": 2}, write_u16(0x4c55d4, 1) + write_u16(0x8b5430, 2))
add_case("modal_menu_h0", {"modal": "menu", "hov": 0}, write_u16(0x4c55d0, 1))

# 10. Veteran slot + inspection
vet_asm = (
    write_u32(0x4c4700, 1)
    + write_u32(0x4c4810, 0)
    + seed_unit_at(0x76e210, 0x0d, exp=3, equip=4, name="VetOne", cargo=(1, 0, 0))
    + write_u32(0x768600 + 0x08, 2)
    + write_u32(0x768600 + 0x52, 0x80010160)
)
add_case("veteran_inspect", {"vet": True}, vet_asm)

# 11. Deploy slot (mode 2) + inspection
dep_asm = (
    write_u32(0x4c4684, 2)
    + write_u8(0x4c47fc, 0x5c)  # cap = 2
    + write_u32(0x4c4740, 1)
    + write_u32(0x4c4818, 0)
    + write_u32(0x4c46c0, 10)
    + seed_unit_at(0x5c8d60 + 640 * 10, 0x0c)
    + seed_unit_at(0x8af630, 0x0c, exp=8, equip=0, name="DepOne", cargo=(1, 0, 0))
    + write_u32(0x743940 + 0x08, 5)
    + write_u32(0x743940 + 0x52, 0x80010170)
)
add_case("deploy_inspect", {"dep": True}, dep_asm)

# 12. Notice popup (returns early)
add_case("notice_popup", {"notice": 1}, write_u16(0x4c55b0, 1))

# 13. Tooltips: button (Continue at x=20,y=440 -> id 0), veteran slot 0x53 (x=30,y=20), skill badge (x=270,y=215)
add_case("tooltip_vet_slot", {"tooltip": "vet"}, write_u32(0x4c4700, 1) + write_u32(0x4c46e0, 1), cursor=(35, 25))
add_case("tooltip_skill_badge", {"tooltip": "skill"}, army_asm, cursor=(0x110, 0xd8))

# 14. Cursor helper 0x45c2d0
for m in (2, 0, 9, 12, 27):
    cdraws = call_cursor(m, 0x80010260, 0)
    cases.append({"name": f"cursor_m{m}", "kind": "cursor", "marker": m, "curRes": 0x80010260, "curAnim": 0, "draws": cdraws})
    print(f"  cursor_m{m}: {len(cdraws)} draws")

out_path = Path("movement/hall-render.bin")
out_path.parent.mkdir(parents=True, exist_ok=True)
out_path.write_bytes(zlib.compress(json.dumps({"cases": cases}).encode("utf-8"), 6))
print(f"Wrote {out_path} ({len(cases)} cases)")
