#!/usr/bin/env python3
"""Check Level 1 in-game F1, link history, paging, focus and return to play."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
p = runpy.run_path(str(here / "check-pause-menu.py"))
o, menu, key, probe, poke, emit = (p[k] for k in ("o", "menu", "key", "probe", "poke", "emit"))
tick = p["tick"]
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
setup = p["palette"] + setup + menu["bind_archive_module"](3, 4) + poke(0x4b7704, 4, 4) + poke(0x4b25a4, 0x41fd58, 4)
# check-application.py, F1 entry at 0x41fd58. The briefing left
# previous mode 3 at 0x468ce3. Direct mission setup skips that call.
setup += poke(0x4b6e88, 3, 4)
setup += p["loaded"]["call"](0x412ea8, 0x80010002, 0, 0, 0)
setup += "mov $0x300000,%edi;xor %eax,%eax;mov $76800,%ecx;rep stosl\n"
setup += poke(0x4b33c0, 1, 1) + tick * 2

loaded = p["loaded"]
write = loaded["startup"]["poke_bytes"]
stubs = {"DeleteObject": "mov $1,%eax;ret $4", "IntersectClipRect": "mov $1,%eax;ret $20"}
setup += poke(loaded["FRAME_SCREEN"] + 0x144, 0x388a00, 4) + poke(loaded["FRAME_SCREEN"] + 0x168, 0x388a40, 4)
setup += write(0x388a00, probe.assemble("mov 8(%esp),%eax;movl $17,(%eax);xor %eax,%eax;ret $8"))
setup += write(0x388a40, probe.assemble("xor %eax,%eax;ret $8"))
# The GetDC object follows the guest's current back page. Handle the
# horizontal, in-clip LineTo calls only. An unexpected pen or segment
# sets a flag checked with every sample.
stubs["CreatePen"] = """
    mov 12(%esp),%eax
    xor 0x4c2164,%eax
    and $0xffffff,%eax
    jz 1f
    mov 12(%esp),%eax
    xor 0x4c217c,%eax
    and $0xffffff,%eax
    jz 2f
    movb $1,0x388b00
2:  mov $15,%eax
    ret $12
1:  mov $9,%eax
    ret $12
"""
stubs["SelectObject"] = "mov 8(%esp),%eax;mov %al,0x388b01;mov $1,%eax;ret $8"
stubs["MoveToEx"] = "mov 8(%esp),%eax;mov %eax,0x388b04;mov 12(%esp),%eax;mov %eax,0x388b08;mov $1,%eax;ret $16"
stubs["LineTo"] = "push $0x388a60;ret"
setup += write(0x388a60, probe.assemble("""
    push %edi
    mov 0x388b08,%eax
    cmp 16(%esp),%eax
    jne 1f
    cmp 0x4c2128,%eax
    jl 1f
    cmp 0x4c212c,%eax
    jge 1f
    mov 0x4c2b30,%edi
    imul 8(%edi),%eax
    add 4(%edi),%eax
    mov 0x388b04,%edi
    cmp 0x4c2120,%edi
    jl 1f
    mov 12(%esp),%ecx
    cmp 0x4c2124,%ecx
    jg 1f
    sub %edi,%ecx
    jl 1f
    add %eax,%edi
    mov 0x388b01,%al
    rep stosb
    jmp 2f
1:  movb $1,0x388b00
2:  mov $1,%eax
    pop %edi
    ret $12
"""))
setup += poke(0x388b00,0,1)
# Surface IsLost and SetColorKey, as in check-game-focus.py.
probe.put(0x41571c, b"\xc3")
setup += poke(0x4c2c20, 0x1234, 4)
for offset, size in ((8, 4), (0x60, 4), (0x7c, 8)):
    target = 0x38a000 + offset * 16
    setup += poke(loaded["FRAME_SCREEN"] + 0x100 + offset, target, 4)
    probe.put(target, probe.assemble(f"xor %eax,%eax;ret ${size}"))
setup += poke(0x4b2728, 1, 1) + "movl 0x3f0000,%eax;movl $0x38a600,0x60(%eax)\n"
stubs["InvalidateRect"] = "mov $1,%eax;ret $12"
stubs["GetForegroundWindow"] = "mov 0x4c2c20,%eax;ret"

fields = ((0x4b25a4, 4), (0x4b2638, 4), (0x4b6e84, 8), (0x4b265e, 2), (0x4b264c, 1),
          (0x4ba434, 1), (0x4ba44c, 20), (0x4b2744, 4), (0x4c29ec, 4), (0x542530, 4),
          (0x4c2c14, 4), (0x556980, 9), (0x4c2c25, 4), (0x4b60ec, 6), (0x4b6168, 2))
sample = "".join(emit(a, n) for a, n in fields)
sample += emit(0x388b00, 1) + p["tail"] + p["frame"]
sample += p["frame"].replace(f"mov {front},%esi", f"mov {loaded['FRAME_SCREEN']+0xc04},%esi")
# The addresses of links, history records and the text buffer vary.
# Keep the current page, the previous resource, and all nonpointer
# fields of each link. Skip the freed list after 0x1403.
sample += """
    mov $0xe9,%dx
    cmpl $0,0x4ba45c
    je 8f
    mov 0x4ba440,%edi
    mov %edi,%esi
    mov $12,%ecx
    rep outsb
    mov 24(%edi),%esi
    test %esi,%esi
    jnz 1f
    mov $0x388b40,%esi
1:  mov $4,%ecx
    rep outsb
    mov 12(%edi),%esi
    test %esi,%esi
    jz 8f
2:  mov $1,%al
    out %al,%dx
    mov $93,%ecx
    rep outsb
    mov (%esi),%esi
    test %esi,%esi
    jnz 2b
8:  xor %eax,%eax
    out %al,%dx
"""
setup += poke(0x388b40, 0, 4)
row = struct.Struct(f"<{sum(n for a,n in fields)}sB3I")


def original(body):
    return loaded["original"](0, render="sequence", variable_pitch=True, scenario=level,
                              ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
                              after_presentation=body, extra_modules=(archive, probe.app/"Data"/"RES.004"),
                              timeout=320, extra_stubs={**menu["STUBS"], **stubs,
                                                       "MapVirtualKeyA": "xor %eax,%eax;ret $8"})


def move(x, y):
    return (0x200, x | (y << 16))


def click(x, y):
    point = x | (y << 16)
    return [(0x200, point), (0x201, point), (0x202, point)]


def perform(msg, arg):
    if not msg:
        return ""
    if msg == 0x1401:
        return f"addl ${arg},0x4c29ec;mov 0x4b25a4,%edi;mov $0x1401,%eax;call *%edi\n"
    if msg == 0x1c:
        return key(msg, arg, 0x6543)
    if msg == 0x100:
        return key(msg, arg, 1)
    return key(msg, int(msg == 0x201), arg)


start = [(0, 0), (0x100, 0x70), (0x1401, 80)]
end = click(220, 369) + [(0x1401, 80), (0x1401, 80)]
# The tick after the pointer moves determines which link will be pressed.
# The upper arrow gets the shared row at y=398.
actions = start + [
    (0x100, 27), (0x100, 0x70), move(40, 75), (0x1401, 61), (0x1401, 1),
    move(112, 91), (0x1401, 80), move(113, 91), (0x1401, 80), move(52, 80), (0x1401, 80),
    (0x201, 52 | (80 << 16)), move(51, 110), (0x1401, 80), (0x202, 51 | (110 << 16)),
    move(52, 80), (0x1401, 80),
] + click(52, 80) + [move(40, 59), (0x1401, 80)] + click(40, 59)
actions += [(0x1c, 0), (0x1c, 1)] + click(335, 399) + click(335, 398)
actions += click(414, 408) + click(452, 423) + click(398, 369)
actions += click(313, 374) + click(357, 422) + click(416, 397)
actions += [move(274, 423), (0x201, 274 | (423 << 16)), move(275, 423), (0x202, 275 | (423 << 16))]
actions += end + [(0x100, 0x70), (0x1401, 80)] + end


def replay(walk):
    body = setup + tick
    steps = start if walk else actions
    for msg, arg in steps:
        body += perform(msg, arg) + sample
    if walk:
        steps = start + [(0xffff, 330 | (405 << 16))] * 237
        body += poke(0x388b20, 237, 4) + "walk:\n"
        body += "".join(perform(*action) for action in click(330, 405)) + sample
        body += "decl 0x388b20;jnz walk\n"
    data = original(body)
    lines, topics = [], []
    offset = 0
    for i, (msg, arg) in enumerate(steps):
        state, bad_line, rng, visible, other = row.unpack_from(data, offset)
        assert not bad_line, (i, "unsupported GDI call")
        offset += row.size
        topic = 0
        if struct.unpack_from("<I", state)[0] == 0x47f240:
            topic, = struct.unpack_from("<I", data, offset)
            state += data[offset:offset + 16]
            offset += 16
            while data[offset]:
                state += data[offset + 1:offset + 94]
                offset += 94
        assert not data[offset]
        offset += 1
        topics.append(topic)
        lines.append(f"    {{0x{msg:x}, 0x{arg:x}, 0x{topic:x}, 0x{zlib.crc32(state):08x}, "
                     f"0x{rng:08x}, 0x{visible:08x}, 0x{other:08x}}},")
    assert len(data) == offset, (len(data), offset)
    if walk:
        assert topics[2:] == list(range(0x8000057d, 0x8000066a)) + [0x80000669]
    else:
        assert topics[-1] == 0 and len(set(topics)) >= 5
        print("Topic changes", [hex(t) for i, t in enumerate(topics) if not i or t != topics[i-1]])
    print("PASS", "page walk" if walk else "navigation", len(steps), "samples", flush=True)
    return lines


def volume():
    # SetVolume on an occupied buffer reports its arguments and the
    # previous HRESULT, then returns the negative slot number.
    method = probe.assemble("""
        push %esi
        lea 8(%esp),%esi
        mov $8,%ecx
        mov $0xe9,%dx
        rep outsb
        mov $0x4c2c1c,%esi
        mov $4,%ecx
        rep outsb
        mov 8(%esp),%eax
        mov 4(%eax),%eax
        pop %esi
        ret $8
    """)
    device = write(0x388c80, method) + poke(0x388d3c, 0x388c80, 4)
    device += poke(0x4b76b0, 1, 1) + poke(0x4b76b2, 31, 1)
    for slot in range(11):
        addr = 0x388c00 + slot * 8
        device += poke(addr, 0x388d00, 4) + poke(addr + 4, (-slot) & 0xffffffff, 4)
        device += poke(0x4c2964 + slot * 12, addr if slot in (0, 1, 5, 10) else 0, 4)
    state = emit(0x4b25a4, 4) + emit(0x4c2c1c, 4) + emit(0x4b6168, 2) + emit(0x4b60ee, 2) + p["frame"]
    point = 226 | (274 << 16)
    body = setup + tick + perform(0x200, point) + key(0x204, 2, point) + key(0x205, 0, point) + state
    body += key(0x100, 0x70, 1) + device + tick + state
    body += "".join(perform(*action) for action in click(231, 400)) + state
    data = original(body)
    assert struct.unpack_from("<IiHHI", data) == (0x41fd58, 0, 1, 2, 0x341ba737)
    assert list(struct.iter_unpack("<Iii", data[16:52])) == [
        (0x388c08, -10000, 0), (0x388c28, -10000, -1), (0x388c50, -10000, -5)]
    assert list(struct.iter_unpack("<IiHHI", data[52:])) == [
        (0x47f240, -10, 1, 2, 0xa257741f), (0x41fd58, 0, 1, 2, 0x64080aca)]
    print("PASS open command row and effects volume", flush=True)


volume()
lines = ["// Generated by checks/ww1/check-ingame-help.py --generate"]
for walk in (False, True):
    lines.extend(replay(walk))
result = "\n".join(lines) + "\n"
if args.generate:
    args.generate.write_text(result)
else:
    assert result == (here.parents[1] / "source/ww1/core/help_refs.inc").read_text()
