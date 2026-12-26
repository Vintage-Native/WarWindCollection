#!/usr/bin/env python3
"""Level 1 active unit and inn panels from both minimap buttons and their keys."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
o = runpy.run_path(str(here / "check-command-overlay.py"))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
setup += loaded["call"](0x412ea8, 0x80010002, 0, 0, 0)
# Match the port's zeroed terrain margins and game entry redraw at 0x41f39b.
setup += "mov $0x300000,%edi;xor %eax,%eax;mov $76800,%ecx;rep stosl\n"
setup += poke(0x4b33c0, 1, 1)

message, tick = loaded["click_message"], loaded["timer_tick"]()

fields = ((0x4b2644, 4), (0x4b66a0, 4), (0x4b6560, 4), (0x4b264c, 1),
          (0x4b33c4, 12), (0x5568a0, 4), (0x5440f0, 4), (0x556980, 4),
          (0x4b3ae4, 4), (0x4b26d0, 2), (0x57f1f0, 48), (0x4b33f8, 4),
          (0x4b271c, 12), (0x4b2640, 2), (0x4b274c, 2), (0x4b60ee, 2),
          (0x4b6168, 2), (0x57f220, 204 * 30), (0x580a08, 4 * 30))
crc, output = loaded["install_crc"]()
snap = "".join(emit(a, n) for a, n in fields)
snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
for page in (front, loaded["FRAME_SCREEN"] + 0xc04):
    snap += f"mov $-1,%eax;mov {page},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for a, n in fields)}s3I")

# Use the same US layout as the port. Other letters retain the identity
# mapping supplied by check-input.py for these runs.
mapping = """
    xor %eax,%eax
    cmpl $2,8(%esp)
    jne 1f
    movl 4(%esp),%eax
    cmp $0xdb,%eax
    je 2f
    cmp $0xdd,%eax
    jne 1f
2:  and $0x7f,%eax
1:  ret $8
"""


def completed_inn():
    return ("push $1;mov $1,%eax;mov $28,%edx;mov $55,%ebx;xor %ecx,%ecx;"
            "mov $0x44ba34,%esi;call *%esi\n") + poke(0x503f28 + 7 * 5 + 2, 1000, 2)


def prepare(case):
    if case == 1:
        # Original event 15 populates the completed inn, as in check-inn-selection.py.
        return setup + completed_inn() + "mov $785,%eax;8:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 8b\n"
    return setup + tick * 2


def event_rows(count):
    # Preserve the three opening events. The extra actors stay outside
    # the active thing chain. The real timer updates their event counters.
    body = poke(0x4b3ae4, count + 3, 4)
    for k in range(count):
        n, slot = 1600 + k, 180 + k
        t, u = 0x5044a0 + 124 * n, 0x4ea7a0 + 120 * slot
        entry = 0x5425b8 + 9 * (4 + k)
        kind = 15 if k == 0 else 5 if k in (2, 3) else 11 + k % 4
        body += poke(t, 0x20c + (slot << 16), 4) + poke(t + 24, 4 if k == 1 else 1, 1)
        body += poke(t + 4, 28 | (55 << 16), 4)
        body += poke(u + 21, 11 if kind == 5 else 21 + k % 8, 1)
        body += poke(u + 43, 0x616441 if k % 2 else 0, 4)
        body += poke(entry, n + (2048 if k % 2 else 0), 2)
        body += poke(entry + 3, 480 - 13 * max(0, k - 2), 2)
        body += poke(entry + 5, 480, 2) + poke(entry + 7, kind, 1)
    return body


def inn_rows():
    # Replace the list walked by 0x456eb4 just for the press.
    body = poke(0x4b26d0, 1501, 2)
    for k in range(35):
        t = 0x5044a0 + 124 * (1501 + k)
        body += poke(t, 0x200 + 12 + (k % 10), 2)
        body += poke(t + 4, (26 if k == 0 else 28) | (55 << 16), 4)
        body += poke(t + 24, 4 if k == 1 else 1, 1) + poke(t + 16, 128 if k == 2 else 0, 1)
        body += poke(t + 77, 1502 + k if k < 34 else 0, 2)
    return body


def capture(case):
    body = prepare(case) + snap
    if case in (3, 4, 5, 6):
        body += event_rows(34 if case == 4 else 10)
    if case in (5, 6):
        body += completed_inn()
    points = {7: ((531, 237), (626, 275)), 8: ((569, 275), (588, 237))}
    for i, (x, y) in enumerate(points.get(case, ((550, 256), (605, 256)))):
        key = 0xdb if not i else 0xdd
        keyboard = case in (2, 4, 6)
        press = message(0x100, key, 1) if keyboard else message(0x201, 1, x | y << 16)
        release = message(0x101, key, 0xc0000001) if keyboard else message(0x202, 0, x | 451 << 16)
        if case == 5 and i:
            body += "pushl 0x4b26d0\n" + inn_rows()
        body += o["menu"]["pointer"](0x200, (x, y)) + press + snap
        if case == 5 and i:
            body += "popl 0x4b26d0\n"
        body += (tick + snap) * 2
        for pos in ((x, 29), (x, 451)):
            body += o["menu"]["pointer"](0x200, pos) + tick + snap
        body += release + snap + (tick + snap) * 2
    data = loaded["original"](0, render="sequence", variable_pitch=True, scenario=level,
                              ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
                              after_presentation=body, extra_modules=(archive,), timeout=1200,
                              extra_stubs={"DefWindowProcA": "xor %eax,%eax\nret $16",
                                           "MapVirtualKeyA": mapping})
    rows = list(row.iter_unpack(data))
    assert len(rows) == 17
    for i, (state, *_) in enumerate(rows):
        active, mode, count = struct.unpack_from("<III", state)
        if i == 0:
            assert (active, mode, count) == (0, 0xffffffff, 0)
        else:
            assert active == (1 <= i <= 5 or 9 <= i <= 13)
            assert mode == int(i <= 8)
            if i <= 8:
                assert count == (0, 0, 0, 8, 29, 6, 6, 0, 0)[case]
            else:
                assert count == (30 if case == 5 and i == 9 else int(case == 1))
    print(f"Run {case} passed the panel selection and row count checks", flush=True)
    return rows


lines = ["// Generated by checks/ww1/check-activity-panels.py --generate"]
for case in range(9):
    lines.append(f"    // Run {case}")
    for state, rng, front_page, back in capture(case):
        lines.append(f"    {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{front_page:08x}, 0x{back:08x}}},")
result = "\n".join(lines) + "\n"
if args.generate:
    args.generate.write_text(result)
else:
    assert result == (here.parents[1] / "source/ww1/core/activity_panel_refs.inc").read_text()
