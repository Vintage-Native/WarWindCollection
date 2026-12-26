"""D4 part 2c-1: Hall of Heroes input, state, hero pick, drag-drop, rename, dialogs, tick & teardown under QEMU.

Covers: 0x45ea50, 0x45eb10, 0x45edc0 (0x1401), 0x45ee10 (WM_LBUTTONUP), 0x45f770 (WM_LBUTTONDOWN),
0x45fb70 (WM_RBUTTONUP), 0x45fb90 (WM_RBUTTONDOWN), 0x45fcc0, 0x45fd10, 0x45fdf0 (WM_KEYDOWN),
0x45ab90, 0x45b470, and 0x4604ea (0x1403).

Writes movement/hall-input.bin.
Run from the collection root with python3 checks/ww2/check-hall-input.py
"""
import json, os, struct, zlib
from pathlib import Path

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

DUMP = 0x206f00
STUBS = 0x207100
FILEPOS = 0x206ff0
FILEBASE = 0xa00000
CURSOR = 0x206bf0  # word x, word y
NOW = 0x206bf4     # dword ms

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

# Build event-logging stubs at STUBS
stub_cursor = STUBS
stubs = {}
def add_stub(name, src):
    global stub_cursor
    code = q.assemble(src)
    assert len(code) <= 0x80, (name, len(code))
    q.put(stub_cursor, code)
    stubs[name] = stub_cursor
    stub_cursor += 0x80

def add_event_hook(name, tag, nargs=0, stdcall=0):
    code = f"pushal\nmov ${tag},%al\nlea 36(%esp),%esi\nmov ${4 * nargs},%ecx\nmov ${DUMP},%edx\ncall *%edx\npopal\n"
    code += f"ret ${stdcall}" if stdcall else "ret"
    add_stub(name, code)

add_event_hook("render", 0x50, 0)
add_event_hook("present", 0x51, 0)
add_event_hook("hideCursor", 0x52, 0)
add_event_hook("showCursor", 0x53, 0)
add_event_hook("palette", 0x54, 1)
add_event_hook("fillRect", 0x55, 5)
add_event_hook("updateCursor", 0x56, 0)
add_event_hook("resetHUD", 0x57, 0)
add_event_hook("sound", 0x58, 4)
add_event_hook("transition", 0x59, 1)
add_event_hook("closeApp", 0x5a, 0, stdcall=16)
add_event_hook("screenshot", 0x5b, 0)
add_stub("cursor", f"mov 4(%esp),%eax\nmovw {CURSOR},%cx\nmovw %cx,(%eax)\nmovw {CURSOR + 2},%cx\nmovw %cx,2(%eax)\nret")
add_stub("clock", f"mov {NOW},%eax\nret")
add_stub("charW", "mov $8,%eax\nret")
add_stub("strW", """push %esi
mov 8(%esp),%esi
xor %eax,%eax
1: cmpb $0,(%esi)
je 2f
add $8,%eax
inc %esi
jmp 1b
2: pop %esi
ret""")
add_stub("keyChar", """mov 4(%esp),%eax
cmp $0x41,%eax
jb 1f
cmp $0x5a,%eax
ja 1f
cmpl $0,0x4c619c
jne 1f
add $0x20,%eax
1: ret""")
add_stub("fopen", f"movl ${FILEBASE},{FILEPOS}\nmov $0x206ee0,%eax\nret")
add_stub("fread", f"""push %esi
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
ret""")
add_stub("fseek", f"""mov 8(%esp),%eax
cmpl $0,12(%esp)
jne 1f
add ${FILEBASE},%eax
mov %eax,{FILEPOS}
xor %eax,%eax
ret
1: addl %eax,{FILEPOS}
xor %eax,%eax
ret""")
add_stub("err", f"pushal\nlea 32(%esp),%esi\nmov $0x70,%al\nmov $16,%ecx\nmov ${DUMP},%edx\ncall *%edx\npopal\nret")
add_stub("keystate", "xor %eax,%eax\nret $4")

# Regions dumped before and after each case
REGIONS = [
    (0x5c8d60, 0x140000),
    (0x4c4600, 0x300),
    (0x4c5560, 0xa0),
    (0x743900, 0x40),
    (0x743940, 0x3c00),
    (0x747540, 0x2000),
    (0x749540, 0x10),
    (0x7497e0, 0x3c00),
    (0x7671e0, 0x1420),
    (0x768600, 0x3c00),
    (0x76c200, 0x10),
    (0x76c210, 0x2000),
    (0x76e210, 0x1420),
    (0x8af630, 0x1400),
    (0x8b1430, 0x2000),
    (0x8b3430, 0x2000),
    (0x8b5430, 0x4),
    (0x4b3034, 4),
    (0x575444, 4),
    (0x4c6d3c, 8),
    (0x4c5e68, 4),
    (0x4c94b8, 2),
    (0x4c6154, 4),
    (0x4dc798, 1),
    (0x4c67c0, 8),
    (0x4b7a70, 4),
    (0x4bbd50, 12),
]

def ent(i, off): return 0x5c8d60 + 640 * i + off
P1 = 0x8ee0de + 0x6e2

def build_levels_blob():
    raw = (q.app / "DATA/SCENARIO/LEVELS/LEVELS.DAT").read_bytes()
    count = struct.unpack_from("<I", raw, 0)[0]
    offs = list(struct.unpack_from(f"<{count + 1}I", raw, 4))
    keep = sorted({0, 1, 7, 8, 9, 19, 20, 21, 22, 26, 27, 28, 33, 34, 35})
    out = bytearray(4 + 4 * (count + 1))
    struct.pack_into("<I", out, 0, count)
    new_offs = [0] * (count + 1)
    for k in keep:
        if k < count:
            new_offs[k] = len(out)
            out += raw[offs[k]:offs[k + 1]]
            new_offs[k + 1] = len(out)
    for i, o in enumerate(new_offs):
        struct.pack_into("<I", out, 4 + 4 * i, o)
    return bytes(out)

def lp(x, y): return (x & 0xffff) | ((y & 0xffff) << 16)

# Each case: (name, action, pokes)
# action dicts:
#   {"op": "scroll"}
#   {"op": "hover", "cx": x, "cy": y}
#   {"op": "tick", "now": ms, "cx": x, "cy": y}
#   {"op": "ldown", "x": x, "y": y}
#   {"op": "lup", "x": x, "y": y}
#   {"op": "rdown", "x": x, "y": y}
#   {"op": "rup"}
#   {"op": "key", "vk": vk, "shift": 0/1}
#   {"op": "teardown"}
SFX_ON = [(0x4bbd50, 1, 4), (0x4bbd58, 64, 4), (0x4b7a70, 1, 4), (P1 + 0x2a, 1, 4)]

CASES = [
    ("scroll_up_bc1", {"op": "scroll"}, SFX_ON + [(0x4c55c0, 1, 2), (0x4c5560, 0xe, 4), (0x4c55bc, 1, 2), (0x4c5570, 5, 4)]),
    ("scroll_up_bc0", {"op": "scroll"}, SFX_ON + [(0x4c55c0, 1, 2), (0x4c5560, 0xe, 4), (0x4c55bc, 0, 2), (0x4c557c, 3, 4)]),
    ("scroll_down_bc1_lim", {"op": "scroll"}, SFX_ON + [(0x4c55c0, 1, 2), (0x4c5560, 0xf, 4), (0x4c55bc, 1, 2), (0x4c5570, 5, 4), (0x4c556c, 5, 4), (0x4c5568, 0, 4)]),
    ("scroll_down_bc1_rem", {"op": "scroll"}, SFX_ON + [(0x4c55c0, 1, 2), (0x4c5560, 0xf, 4), (0x4c55bc, 1, 2), (0x4c5570, 6, 4), (0x4c556c, 5, 4), (0x4c5568, 0x11, 4)]),
    ("scroll_down_bc0_ok", {"op": "scroll"}, SFX_ON + [(0x4c55c0, 1, 2), (0x4c5560, 0xf, 4), (0x4c55bc, 0, 2), (0x4c557c, 0x65, 4), (0x4c5574, 0x11, 4)]),
    ("hover_confirms_yes", {"op": "hover", "cx": 240, "cy": 260}, SFX_ON + [(0x4c55ac, 1, 2), (0x4c55b4, 1, 2)]),
    ("hover_confirms_no", {"op": "hover", "cx": 340, "cy": 280}, SFX_ON + [(0x4c55d4, 1, 2), (0x4c55d0, 1, 2)]),
    ("hover_story_c1", {"op": "hover", "cx": 200, "cy": 160}, SFX_ON + [(0x4c4828, 1, 4), (0x4c4830, 5, 4), (0x4c4834, 65, 4)]),
    ("hover_story_c2", {"op": "hover", "cx": 200, "cy": 185}, SFX_ON + [(0x4c4828, 1, 4), (0x4c4830, 5, 4), (0x4c4834, 65, 4)]),
    ("tick_draw_and_present", {"op": "tick", "now": 500, "cx": 240, "cy": 260}, SFX_ON + [(0x4dc798, 0, 1), (0x4c6154, 400, 4), (0x4c55ac, 1, 2)]),
    ("tick_wait_deadline", {"op": "tick", "now": 300, "cx": 240, "cy": 260}, SFX_ON + [(0x4dc798, 0, 1), (0x4c6154, 400, 4)]),
    ("ldown_hero_pick", {"op": "ldown", "x": 190, "y": 160}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c47d4, 3, 4), (0x4c4694, 0, 4), (0x4c47a0, 1, 4),
        (0x4c47b0, 0x0c, 4), (0x4c47b4, 0x0d, 4), (0x4c47b8, 0x0e, 4),
    ]),
    ("ldown_hero_slot0_quirk", {"op": "ldown", "x": 100, "y": 160}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c47d4, 1, 4), (0x4c4694, 0, 4), (0x4c47a0, 1, 4),
        (0x4c47b0, 0x0c, 4), (0x4c5588, 0, 1),
    ]),
    ("ldown_carousel_next_prev", {"op": "ldown", "x": 330, "y": 340}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c4684, 1, 4), (0x4c55a0, 2, 4), (0x4c5590, 0, 4),
        (0x8b3430, 1, 4), (0x8b3438, 1, 4),
    ]),
    ("ldown_drag_army", {"op": "ldown", "x": 310, "y": 130}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c4684, 1, 4), (0x4c55a0, 1, 4),
    ]),
    ("ldown_rename_box", {"op": "ldown", "x": 300, "y": 100}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c4684, 1, 4),
    ]),
    ("lup_drop_a_empty", {"op": "lup", "x": 40, "y": 20}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c55c4, 1, 2), (0x4c5560, 0x1e, 4),
        (0x4c5590, 0, 4), (0x4c55a0, 2, 4), (0x76c210, 4, 4), (0x8b3430, 1, 4), (0x8b3434, 1, 4),
        (ent(4, 0x14e), 2, 4),
    ]),
    ("lup_drop_a_occupied", {"op": "lup", "x": 40, "y": 20}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c55c4, 1, 2), (0x4c5560, 0x1e, 4),
        (0x4c4700, 1, 4),
    ]),
    ("lup_replace_vet_yes", {"op": "lup", "x": 260, "y": 280}, SFX_ON + [
        (0x4c55d4, 1, 2), (0x8b5430, 1, 2), (0x4c4804, 0, 4),
        (0x4c5590, 0, 4), (0x4c55a0, 2, 4), (0x76c210, 4, 4), (0x8b3430, 1, 4), (0x8b3434, 1, 4),
    ]),
    ("lup_drop_b_vet_to_deploy", {"op": "lup", "x": 40, "y": 420}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c55c8, 1, 2), (0x4c4808, 0, 4), (0x4c47fc, 0x5d, 1),
        (0x4c4700, 1, 4), (0x4c46a0, 4, 4), (0x76e210, 0x0c, 4), (0x76e210 + 0x14e, 1, 4),
    ]),
    ("lup_drop_c_deploy_to_vet_quirk", {"op": "lup", "x": 120, "y": 20}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c55cc, 1, 2), (0x4c4808, 1, 4),
        (0x4c4744, 1, 4), (0x4c46c4, 4, 4), (0x8af630 + 0x280, 0x0c, 4),
        (0x743940 + 0x780, 0x13, 4), (0x743940 + 0x280, 0x77, 4),
    ]),
    ("lup_continue_phase1_to_2", {"op": "lup", "x": 240, "y": 260}, SFX_ON + [
        (0x4c55ac, 1, 2), (0x749540, 1, 2), (0x4c4684, 1, 4),
    ]),
    ("lup_continue_phase2_launch", {"op": "lup", "x": 240, "y": 260}, SFX_ON + [
        (0x4c55ac, 1, 2), (0x749540, 1, 2), (0x4c4684, 2, 4), (0x4c5588, 0, 1), (0x4c5584, 0x0c, 1),
        (0x4c4700, 1, 4), (0x4c4698, 0, 1),
    ]),
    ("lup_story_choice2_l20", {"op": "lup", "x": 200, "y": 185}, SFX_ON + [
        (0x4c4828, 1, 4), (0x4c482c, 2, 1), (0x4c4824, 20, 1),
        (P1 + 0x2a, 2, 4), (0x4b3034, 7, 4), (0x4c4700, 1, 4),
    ]),
    ("lup_quit_yes", {"op": "lup", "x": 240, "y": 260}, SFX_ON + [(0x4c55b4, 1, 2), (0x749542, 1, 2)]),
    ("lup_mainmenu_yes", {"op": "lup", "x": 260, "y": 280}, SFX_ON + [(0x4c55d0, 1, 2), (0x76c200, 1, 2), (0x4c4698, 1, 1)]),
    ("rdown_inspect_vet_and_cancel", {"op": "rdown", "x": 40, "y": 20}, SFX_ON + [
        (0x4b3034, 1, 4), (0x4c4698, 0, 1), (0x4c4700, 1, 4), (0x4c55ac, 1, 2), (0x749540, 1, 2),
    ]),
    ("rup_clear", {"op": "rup"}, SFX_ON + [(0x4c4800, 1, 4), (0x4c4810, 2, 4), (0x4c4818, 3, 4)]),
    ("key_rename_type_and_back", {"op": "key", "vk": 0x41, "shift": 1}, SFX_ON + [
        (0x4c5564, 1, 1), (0x4c5590, 0, 4), (0x76c210, 4, 4), (ent(4, 0x152), 0x42, 1), (ent(4, 0x153), 0, 1),
    ]),
    ("key_rename_backspace", {"op": "key", "vk": 0x08, "shift": 0}, SFX_ON + [
        (0x4c5564, 1, 1), (0x4c5590, 0, 4), (0x76c210, 4, 4), (ent(4, 0x152), 0x42, 1), (ent(4, 0x153), 0x41, 1), (ent(4, 0x154), 0, 1),
    ]),
    ("key_f9_screenshot", {"op": "key", "vk": 0x78, "shift": 0}, SFX_ON),
    ("teardown_kind0", {"op": "teardown"}, SFX_ON + [(0x575444, 0, 4), (0x76e210, 0x12345678, 4), (0x768600, 0x22334455, 4)]),
    ("teardown_kind3", {"op": "teardown"}, SFX_ON + [(0x575444, 3, 4), (0x76e210, 0x12345678, 4), (0x7671e0, 0x99, 4)]),
]

def emit(tag, a, n):
    return f"mov ${tag},%al\nmov ${a},%esi\nmov ${n},%ecx\nmov ${DUMP},%edx\ncall *%edx\n"

def poke_asm(a, v, size):
    return {4: f"movl ${v & 0xffffffff},{a}\n", 2: f"movw ${v & 0xffff},{a}\n", 1: f"movb ${v & 0xff},{a}\n"}[size]

def main():
    levels_blob = build_levels_blob()
    need = FILEBASE + len(levels_blob) - q.base
    if need > len(q.memory):
        q.memory.extend(bytes(need - len(q.memory)))
    q.put(FILEBASE, levels_blob)
    struct.pack_into("<II", q.memory, 20, q.base + len(q.memory), q.base + len(q.memory))

    patch = (
        jmp(0x45c460, stubs["render"])
        + jmp(0x44cef0, stubs["present"])
        + jmp(0x44c380, stubs["hideCursor"])
        + jmp(0x44c3d0, stubs["showCursor"])
        + jmp(0x44a280, stubs["palette"])
        + jmp(0x44d100, stubs["fillRect"])
        + jmp(0x45c2d0, stubs["updateCursor"])
        + jmp(0x4940d0, stubs["resetHUD"])
        + jmp(0x4497e0, stubs["sound"])
        + jmp(0x44c950, stubs["transition"])
        + jmp(0x494110, stubs["screenshot"])
        + jmp(0x44c240, stubs["cursor"])
        + jmp(0x449050, stubs["clock"])
        + jmp(0x44c6a0, stubs["charW"])
        + jmp(0x44c5f0, stubs["strW"])
        + jmp(0x4476d0, stubs["keyChar"])
        + jmp(0x4839a0, stubs["fopen"])
        + jmp(0x4a7d30, stubs["fread"])
        + jmp(0x4a7e80, stubs["fseek"])
        + jmp(0x448680, stubs["err"])
        + f"movl ${stubs['closeApp']},0x8f55b8\n"
        + f"movl ${stubs['keystate']},0x8f55cc\n"
        + "movb $0xc3,0x4a7f20\nmovb $0xc3,0x4a7cc0\n"
    )

    original = bytes(q.memory)
    blob = bytearray(b"HIN1" + struct.pack("<I", len(CASES)))
    def deflate(b):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return c.compress(b) + c.flush()

    for name, act, pokes in CASES:
        q.memory[:] = original
        body = patch + "".join(poke_asm(*p) for p in pokes)
        op = act["op"]
        if "cx" in act:
            body += f"movw ${act['cx'] & 0xffff},{CURSOR}\nmovw ${act['cy'] & 0xffff},{CURSOR + 2}\n"
        if "now" in act:
            body += f"movl ${act['now'] & 0xffffffff},{NOW}\n"
        if "shift" in act:
            body += f"movl ${act['shift']},{0x4c619c}\n"
        body += "".join(emit(k, a, n) for k, (a, n) in enumerate(REGIONS))
        if op == "scroll":
            body += "mov $0x45ea50,%eax\ncall *%eax\n"
        elif op == "hover":
            body += "mov $0x45eb10,%eax\ncall *%eax\n"
        elif op == "tick":
            body += "mov $0x45edc0,%eax\ncall *%eax\n"
        elif op == "ldown":
            body += f"movl $1,0x4c67c0\npush ${lp(act['x'], act['y'])}\nmov $0x45f770,%eax\ncall *%eax\nadd $4,%esp\n"
        elif op == "lup":
            body += f"movl $0,0x4c67c0\npush ${lp(act['x'], act['y'])}\npush $0\nmov $0x45ee10,%eax\ncall *%eax\nadd $8,%esp\n"
        elif op == "rdown":
            body += f"movl $1,0x4c67c4\npush ${lp(act['x'], act['y'])}\nmov $0x45fb90,%eax\ncall *%eax\nadd $4,%esp\n"
        elif op == "rup":
            body += "movl $0,0x4c67c4\npush $0\npush $0\nmov $0x45fb70,%eax\ncall *%eax\nadd $8,%esp\n"
        elif op == "key":
            body += f"push ${act['vk']}\nmov $0x45fdf0,%eax\ncall *%eax\nadd $4,%esp\n"
        elif op == "teardown":
            body += "push $0\npush $0\npush $0\npush $0x1403\nmov $0x45fec0,%eax\ncall *%eax\nadd $16,%esp\n"
        body += "".join(emit(0x80 + k, a, n) for k, (a, n) in enumerate(REGIONS))

        data = q.run(body, setup=True, timeout=300)
        dumps, events, errors, pos = {}, [], [], 0
        while pos < len(data):
            tag, n = data[pos], struct.unpack_from("<I", data, pos + 1)[0]
            payload = data[pos + 5:pos + 5 + n]
            pos += 5 + n
            if tag == 0x70:
                errors.append(payload.hex())
            elif 0x50 <= tag <= 0x5b:
                args = list(struct.unpack(f"<{n // 4}i", payload)) if n else []
                events.append([tag, args])
            else:
                dumps[tag] = payload
        assert not errors, (name, errors)
        assert sorted(dumps) == list(range(len(REGIONS))) + [0x80 + k for k in range(len(REGIONS))], (name, sorted(dumps))
        changed = sum(1 for k in range(len(REGIONS)) for x, y in zip(dumps[k], dumps[0x80 + k]) if x != y)
        print(f"{name}: {changed} bytes changed, {len(events)} events")
        h = json.dumps(dict(name=name, act=act, events=events)).encode()
        blob += struct.pack("<II", len(h), len(REGIONS)) + h
        for (a, n), x, y in zip(REGIONS, [dumps[k] for k in range(len(REGIONS))], [dumps[0x80 + k] for k in range(len(REGIONS))]):
            cx, cy = deflate(x), deflate(y)
            blob += struct.pack("<IIII", a, n, len(cx), len(cy)) + cx + cy
    out = Path(__file__).resolve().parent / "movement/hall-input.bin"
    out.write_bytes(blob)
    print(f"hall-input: {len(CASES)} cases, {len(blob)} bytes written to {out}")

if __name__ == "__main__":
    main()
