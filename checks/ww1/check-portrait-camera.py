#!/usr/bin/env python3
"""Compare Level 1 keyboard and mouse portrait actions, camera positions and redraws with WW.EXE."""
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

fields = ((0x4b3404, 2), (0x544192, 2), (0x5440e2, 4), (0x4b2640, 2), (0x4b274c, 2),
          (0x4b60ee, 2), (0x4b342c, 1), (0x4b33c4, 12), (0x4b272a, 4), (0x4b264c, 1),
          (0x4b2748, 4), (0x4b2658, 1), (0x4c2db0, 16), (0x4b33f8, 4), (0x556980, 4), (0x4b2672, 1))
units = (1, 23, 24, 25, 26, 28)
fields += tuple((0x4ea7a0 + 120 * u + 21, 1) for u in units)
crc, output = loaded["install_crc"]()
snap = "".join(emit(a, n) for a, n in fields)
snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
for page in ("$0x300000", front, loaded["FRAME_SCREEN"] + 0xc04):
    snap += f"mov $-1,%eax;mov {page},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for a, n in fields)}s4I")
# (x, y, right). The third and fourth runs prepare the moving candidate list.
pan = (574, 180, 1)
select = (226, 274, 0)
leader = (276, 264, 0)
vehicle = (396, 192, 0)
details = (550, 330, 1)
vehicles = (leader, vehicle, vehicle, details, (550, 330, 0), (585, 372, 1))
home, end = 0x24, 0x23
cases = (
    ((550, 65, 0), (550, 340, 0), pan, (550, 65, 1), (600, 98, 1), (610, 300, 0)),
    (select, pan, (550, 330, 1), (585, 372, 0), (531, 27, 1), (531, 302, 0)),
    ((531, 27, 0), (585, 97, 0), (550, 65, 0), (585, 97, 1), (560, 60, 0), (560, 60, 0)),
    ((530, 27, 0), (586, 97, 0), (531, 26, 0), (585, 98, 0), (531, 27, 0), (585, 97, 0)),
    (select, (530, 302, 0), (586, 372, 0), (531, 301, 0), (585, 373, 0), (531, 302, 0)),
    (select, (365, 195, 0), pan, (550, 50, 0), (550, 340, 0), (550, 50, 1)),
    (select, pan, (550, 340, 0), pan, (550, 50, 1), pan),
    (select, (530, 302, 1), (531, 302, 1), (586, 372, 1), (585, 372, 1), (531, 301, 1)),
    (leader, (531, 373, 1), details, (550, 330, 0), (550, 50, 1), details),
    vehicles, vehicles, vehicles,
    (select, pan, end, home, end, home),
    (end, end, home, end, home, end),
)


def moving(active):
    # Only the release handler sees these flags and actions.
    body = poke(0x5044a0 + 124 + 16, 0x82 if active else 0x80, 1)
    body += poke(0x5044a0 + 248 + 24, 4 if active else 1, 1)
    for u, action in zip(units, (1, 1, 0, 114, 1, 0)):
        body += poke(0x4ea7a0 + 120 * u + 21, action if active else 0, 1)
    return body


def held(index, i):
    if index == 6:
        return i in (3, 5)
    if 7 <= index <= 11:
        return bool(cases[index][i][2])
    return False


def capture(index, clicks):
    body = setup + tick * 2 + snap
    if index in (2, 3, 13):
        body += poke(0x4b3404, 2047, 2)
    if 9 <= index <= 11:
        body += (f"push $10588;mov $1,%eax;mov ${index - 9},%edx;mov $101,%ebx;"
                 "xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n")
    for i, action in enumerate(clicks):
        if isinstance(action, int):
            body += snap
            if index == 13:
                body += moving(True)
            body += message(0x100, action, 1) + snap
            if index == 13:
                body += moving(False)
            body += (tick + snap) * 2
            continue
        x, y, right = action
        if 9 <= index <= 11 and i == 2:
            body += tick * 22
        # Return to the same minimap point after each portrait. Allow
        # two held timers before the release forces a new terrain draw.
        hold = held(index, i)
        p = x | (y << 16)
        body += o["menu"]["pointer"](0x200, (x, y))
        body += message(0x201 + 3 * right, 1 + right, p) + snap
        if hold:
            body += (tick + snap) * 2
        if index in (2, 3, 13):
            body += moving(True)
        body += message(0x202 + 3 * right, 0, p) + snap
        if index in (2, 3, 13):
            body += moving(False)
        if not hold:
            body += (tick + snap) * 2
    rows = list(row.iter_unpack(o["present"](body, archive, level=level)))
    assert len(rows) == 25
    indices = [4 * i + (4 if held(index, i) else 2) for i in range(6)]
    releases = [rows[i][0] for i in indices]
    starts = [struct.unpack_from("<H", state)[0] for state in releases]
    cameras = [tuple(state[7:5:-1]) for state in releases]
    expected = {2: [5, 6, 5, 5, 6, 5], 3: [2047, 2047, 2047, 2047, 5, 6], 13: [5, 6, 6, 5, 5, 6]}
    assert starts == expected.get(index, [0] * 6)
    if index in (1, 4, 5, 6, 12):
        assert all(struct.unpack_from("<HH", state, 8) == (2, 2) for state in releases)
    for i in range(6):
        if held(index, i):
            assert rows[i*4 + 3][0][36] == rows[i*4 + 1][0][36]
            assert rows[i*4 + 4][0][36] == 0
    print(index, [struct.unpack_from("<H", state, 10)[0] for state in releases],
          [rows[i*4 + 1][0][36] for i in range(6)], cameras, flush=True)
    return rows


lines = ["// Generated by checks/ww1/check-portrait-camera.py --generate"]
for index, clicks in enumerate(cases):
    lines.append(f"    {{  // Run {index}")
    for i, action in enumerate(clicks):
        if isinstance(action, int):
            event = f"0, 0, 0, 0, {action}"
        else:
            x, y, r = action
            event = f"{x}, {y}, {r}, {int(held(index, i))}"
        lines.append("        " + ("{" if i == 0 else " ") +
                     f"{{{event}}}," + ("}, {" if i == 5 else ""))
    for state, rng, terrain, visible, back in capture(index, clicks):
        lines.append(f"        {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{terrain:08x}, "
                     f"0x{visible:08x}, 0x{back:08x}}},")
    lines.append("    }},")
result = "\n".join(lines) + "\n"
if args.generate:
    args.generate.write_text(result)
else:
    assert result == (here.parents[1] / "source/ww1/core/portrait_camera_refs.inc").read_text()
