"""D4 part 3: Credits (0x4208c0/0x420710), Cinematics replay (0x420540/0x4204c0), and Tutorials (0x40e140/0x40e540) under QEMU.

Writes movement/d4-extras.bin.
Run from the collection root with python3 checks/ww2/check-d4-extras.py
"""
import json, os, struct, zlib
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
STUBS = 0x207100
CURSOR = 0x206bf0
NOW = 0x206bf4
TMPBUF = 0x206910
CREDITS_BUF = 0x206000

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
    if retval is not None: code += f"mov ${retval},%eax\n"
    code += "ret"
    add_stub(name, code)

def add_str_hook(name, tag, prefix_dwords, retval=None):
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
    if retval is not None: code += f"mov ${retval},%eax\n"
    code += "ret"
    add_stub(name, code)

add_dword_hook("sprite", 0x60, 5)
add_dword_hook("blitOpaque", 0x61, 5)
add_dword_hook("fillRect", 0x62, 5)
add_dword_hook("present", 0x63, 0)
add_dword_hook("fadeOut", 0x64, 3)
add_str_hook("drawCenteredText", 0x65, 3)
add_dword_hook("stonePanel", 0x66, 5)
add_dword_hook("wrapBox", 0x67, 5, retval=4)
add_dword_hook("moveCursor", 0x68, 2)
add_dword_hook("drawStringID", 0x69, 1)
add_dword_hook("music", 0x6a, 1)
add_dword_hook("sound", 0x6b, 4)
add_dword_hook("transition", 0x6c, 1)
add_dword_hook("cinePlay", 0x6d, 2)
add_dword_hook("palette", 0x6e, 1)
add_dword_hook("setFont", 0x6f, 1)
add_stub("getCursor", f"mov 4(%esp),%eax\nmovw {CURSOR},%cx\nmovw %cx,(%eax)\nmovw {CURSOR + 2},%cx\nmovw %cx,2(%eax)\nret")
add_stub("clock", f"mov {NOW},%eax\nret")
add_stub("nop_ret", "xor %eax,%eax\nret")
add_stub("resolveStr", "mov $0x4bc224,%eax\nret")

HOOKS = [
    (0x44be50, "sprite"),
    (0x44be80, "blitOpaque"),
    (0x44d100, "fillRect"),
    (0x44cef0, "present"),
    (0x44a2c0, "fadeOut"),
    (0x44c6d0, "drawCenteredText"),
    (0x419b50, "stonePanel"),
    (0x44c920, "wrapBox"),
    (0x44c490, "moveCursor"),
    (0x44c590, "drawStringID"),
    (0x481f80, "music"),
    (0x4497e0, "sound"),
    (0x44c950, "transition"),
    (0x47c520, "cinePlay"),
    (0x44a280, "palette"),
    (0x44c460, "setFont"),
    (0x44c240, "getCursor"),
    (0x449050, "clock"),
    (0x44c380, "nop_ret"),
    (0x44c3d0, "nop_ret"),
    (0x44c420, "nop_ret"),
    (0x44c430, "nop_ret"),
    (0x44c260, "nop_ret"),
    (0x448df0, "resolveStr"),
    (0x474e00, "nop_ret"),
    (0x4940d0, "nop_ret"),
    (0x46ad80, "nop_ret"),
]

def base_asm():
    return "".join(jmp(a, stubs[n]) for a, n in HOOKS)

def parse_events(raw):
    pos, out = 0, []
    while pos < len(raw):
        tag = raw[pos]
        ln = struct.unpack_from("<I", raw, pos + 1)[0]
        data = raw[pos + 5:pos + 5 + ln]
        pos += 5 + ln
        if tag == 0x65:
            x, y, w = struct.unpack_from("<3i", data, 0)
            out.append([tag, x, y, w, data[12:].decode("latin1")])
        elif tag == 0x70:
            out.append([tag] + list(struct.unpack(f"<{ln // 4}i", data)))
        else:
            out.append([tag] + list(struct.unpack(f"<{ln // 4}i", data)))
    return out

def dump_dwords(addrs):
    s = ""
    for i, a in enumerate(addrs):
        s += f"mov {a},%eax\nmov %eax,{TMPBUF + 4 * i}\n"
    s += f"mov $0x70,%al\nmov ${TMPBUF},%esi\nmov ${4 * len(addrs)},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"
    return s

cases = []

# 1. Credits drawFrame 0x420710 (3 frames: start, mid-scroll, past-end auto-close)
credits_bytes = b"Line One\r\nLine Two\r\nLine Three\n\x1b"
parsed = bytearray()
for b in credits_bytes:
    if b == 0x1b:
        parsed.append(0x1b); break
    elif b == 0x0a: parsed.append(0)
    elif b == 0x0d: parsed.append(0x20)
    else: parsed.append(b)
q.put(CREDITS_BUF, bytes(parsed))

for name, scroll_y in [("credits_start", 480), ("credits_mid", 200), ("credits_end", 120)]:
    s = base_asm()
    s += f"movl ${CREDITS_BUF},0x4bbe0c\nmovl $3,0x4bbe90\nmovl ${scroll_y},0x4d4014\nmovl $0x424f00,0x8ee3dc\n"
    s += "mov $0x420710,%eax\ncall *%eax\n"
    s += dump_dwords([0x4d4014])
    ev = parse_events(q.run(s, setup=True, timeout=120))
    cases.append({"name": name, "kind": "credits", "scrollY": scroll_y, "events": ev})
    print(f"  {name}: {len(ev)} events")

# 2. Cinematics replay queue 0x420540(0x1401): mask=0x5 (bits 0, 2), then mask=0x4, then mask=0
for name, mask in [("cine_mask5", 5), ("cine_mask4", 4), ("cine_mask0", 0)]:
    s = base_asm()
    s += f"movl ${mask},0x4bbe84\nmovl $0,0x4b3034\n"
    s += "push $0\npush $0\npush $0x1401\nmov $0x420540,%eax\ncall *%eax\nadd $12,%esp\n"
    s += dump_dwords([0x4bbe84, 0x4b3034])
    ev = parse_events(q.run(s, setup=True, timeout=120))
    cases.append({"name": name, "kind": "cine", "mask": mask, "events": ev})
    print(f"  {name}: {len(ev)} events")

# 3. Tutorial slideshow: draw slide 0 (with hover on btn 2, mouseDown=1), key Right, key Left, lButtonUp btn 1 wrap, btn 2, btn 0, btn 3
for name, slide, cx, cy, down in [
    ("tut_draw_s0", 0, 10, 10, 0),
    ("tut_draw_s5_hover", 5, 110, 95, 1),
]:
    s = base_asm()
    s += f"movl ${slide},0x8ee7a8\nmovb $2,0x8ee7a4\nmovb ${down},0x8ee7ac\n"
    s += f"movw ${cx},{CURSOR}\nmovw ${cy},{CURSOR + 2}\n"
    s += "mov $0x40e540,%eax\ncall *%eax\n"
    s += dump_dwords([0x8ee7a8, 0x8ee7b0])
    ev = parse_events(q.run(s, setup=True, timeout=120))
    cases.append({"name": name, "kind": "tut_draw", "slide": slide, "cx": cx, "cy": cy, "down": down, "events": ev})
    print(f"  {name}: {len(ev)} events")

for name, slide, op, arg1, arg2 in [
    ("tut_key_right", 0, "key", 0x27, 0),
    ("tut_key_left_clamp", 0, "key", 0x25, 0),
    ("tut_btn1_wrap", 0, "up", 160, 95),
    ("tut_btn2_next", 0, "up", 190, 95),
    ("tut_btn0_menu", 0, "up", 90, 95),
    ("tut_btn3_play", 0, "up", 250, 95),
]:
    s = base_asm()
    # Set hitboxes y1=80, y2=128 (from 4 lines -> 14*4+0x24 = 92..140; use 95 which hits y1..y2 after draw40e540!)
    s += f"movl ${slide},0x8ee7a8\nmovb $0,0x8ee7a4\nmovb $1,0x8ee7ac\n"
    s += "movw $0,{c}\nmovw $0,{c2}\n".format(c=CURSOR, c2=CURSOR+2)
    s += "mov $0x40e540,%eax\ncall *%eax\n"  # updates hitbox y1/y2 to 92..140!
    if op == "key":
        s += f"push $0\npush ${arg1}\npush $0x100\nmov $0x40e140,%eax\ncall *%eax\nadd $12,%esp\n"
    else:
        s += f"movw ${arg1},{CURSOR}\nmovw ${arg2},{CURSOR + 2}\n"
        s += "push $0\npush $0\npush $0x202\nmov $0x40e140,%eax\ncall *%eax\nadd $12,%esp\n"
    s += dump_dwords([0x8ee7a8, 0x4c6d3c, 0x4bc38c])
    ev = parse_events(q.run(s, setup=True, timeout=120))
    cases.append({"name": name, "kind": "tut_act", "slide": slide, "op": op, "a1": arg1, "a2": arg2, "events": ev})
    print(f"  {name}: {len(ev)} events")

out_path = Path("movement/d4-extras.bin")
out_path.write_bytes(zlib.compress(json.dumps({"cases": cases}).encode("utf-8"), 6))
print(f"Wrote {out_path} ({len(cases)} cases)")
