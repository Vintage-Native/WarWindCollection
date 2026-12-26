#!/usr/bin/env python3
"""Check selection and placement after real window messages in the original game."""
import argparse
from pathlib import Path
import runpy
import struct


loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
probe, emit, poke, mouse = (loaded[key] for key in ("probe", "emit", "poke", "click_message"))
SHIFT_STATE = 0x388600
CONTROL_STATE = 0x388604
GROUPS = 0x4b99e0
GROUP_WORDS = 18
LEVEL_ONE_CAMERA = 0x0c300618
THINGS = (1, 2, 3, 4, 5, 6, 681, 682)
STATE = struct.Struct("<3HI2h" + "BH" * len(THINGS))
LEADER, SECOND, EMPTY = (300, 240), (250, 250), (80, 80)
DRAG_START, DRAG_END = (215, 210), (400, 350)
FRAME_WIDTH = 640
FRAME_HEIGHT = 480
FRAME_BYTES = loaded["LAYOUT"].size + 4 + loaded["TERRAIN_SIZE"]
BOX_FRAME = struct.Struct(f"<I4iB{loaded['TERRAIN_SIZE']}s")
PLACEMENT_STATE = struct.Struct("<5HIH2H")
PLACEMENT_FRAME = struct.Struct(f"<I3HI2H4i{loaded['TERRAIN_SIZE']}s")
GROUP_SNAPSHOT = struct.Struct("<I" + "H" * (4 * GROUP_WORDS))
# MAPVK_VK_TO_CHAR for the tested US letter, digit and Backspace keys.
MAP_VIRTUAL_KEY = "xorl %eax,%eax\ncmpl $2,8(%esp)\njne 1f\nmovl 4(%esp),%eax\n1: ret $8"


def window_event(message, buttons, position):
    x, y = position
    return mouse(message, buttons, (y << 16) | x)


def selection_snapshot():
    result = emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b60ee, 2)
    result += emit(0x4b33c4, 4) + emit(0x4b33cc, 4)
    for thing in THINGS:
        record = 0x5044a0 + thing * 0x7c
        result += emit(record + 0x10, 1) + emit(record + 0x45, 2)
    return result


def expected_state(selection, focus, mode, start=None):
    links = dict(zip(selection, (*selection[1:], 0)))
    return (
        selection[0] if selection else 0, focus, mode, int(start is not None),
        *(start if start is not None else (-1, -1)),
        *((int(thing in links), links.get(thing, 0)) for thing in THINGS),
    )


def read_selection(raw):
    return (*raw[:6], *((flags & 1, link) for flags, link in zip(raw[6::2], raw[7::2])))


def check_selection():
    group = (1, 2, 3, 4, 5, 6, 681)
    # Each row records the state after releasing the button. The press must
    # retain the previous selection while latching the new starting pixel.
    cases = [
        ("leader click", LEADER, LEADER, False, (1,), 1, 0),
        ("Shift add", SECOND, SECOND, True, (1, 2), 0x801, 0),
        ("Shift remove head", LEADER, LEADER, True, (2,), 2, 0),
        ("Shift click empty space", EMPTY, EMPTY, True, (2,), 2, 0),
        ("click empty space", EMPTY, EMPTY, False, (2,), 2, 0),
        ("forward drag", DRAG_START, DRAG_END, False, group, 0x801, 1),
        ("click thing 681", (275, 350), (275, 350), False, (681,), 681, 1),
        ("reverse drag", DRAG_END, DRAG_START, False, group, 0x801, 1),
        ("one-pixel motion", (250, 300), (251, 301), False, (5,), 5, 1),
    ]
    for axis, direction, start, within, beyond in (
        ("x", "forward", DRAG_START, (231, 210), (232, 210)),
        ("x", "reverse", DRAG_START, (231, 210), (232, 210)),
        ("y", "forward", DRAG_START, (215, 226), (215, 227)),
        ("y", "reverse", DRAG_START, (215, 226), (215, 227)),
    ):
        for distance, endpoint, selection, focus in ((16, within, (1,), 1), (17, beyond, (), 0)):
            down, up = (start, endpoint) if direction == "forward" else (endpoint, start)
            cases.append(("restore leader selection", LEADER, LEADER, False, (1,), 1, 1))
            cases.append((f"{axis} {direction} {distance} pixels", down, up, False, selection, focus, 1))

    initial = ((), 0, 0)
    body = selection_snapshot()
    expectations = [("initial state", expected_state(*initial))]
    previous = initial
    for label, start, end, shift, selection, focus, mode in cases:
        body += poke(SHIFT_STATE, 0x8000 if shift else 0, 4)
        body += window_event(0x200, 0, start) + window_event(0x201, 1, start) + selection_snapshot()
        body += window_event(0x200, 1, end) + window_event(0x202, 0, end) + selection_snapshot()
        expectations.append((f"{label} press", expected_state(*previous, start)))
        previous = (selection, focus, mode)
        expectations.append((f"{label} release", expected_state(*previous)))

    stubs = {
        "DefWindowProcA": "xorl %eax,%eax\nret $16",
        "GetKeyState": f"""
            xorl %eax,%eax
            cmpl $0x10,4(%esp)
            jne 1f
            movl {SHIFT_STATE},%eax
        1:  ret $4
        """,
    }
    data = loaded["original"](
        2, render="sequence", ground_click=False, extra_stubs=stubs,
        after_click=poke(0x5440e2, LEVEL_ONE_CAMERA, 4), after_presentation=body,
    )
    selection_data = data[2 * FRAME_BYTES:]
    if len(selection_data) != len(expectations) * STATE.size:
        raise SystemExit(f"FAIL selection capture length {len(selection_data)}")
    for (label, expected), raw in zip(expectations, STATE.iter_unpack(selection_data)):
        actual = read_selection(raw)
        if actual != expected:
            raise SystemExit(f"FAIL {label}: observed {actual!r}, expected {expected!r}")
    print(f"PASS original level 1 selection for {len(cases)} gestures, including Shift and the drag boundary")


def check_outline_pixels(label, captured, control, border, right_clip=FRAME_WIDTH - 1):
    pixels = bytearray(control)
    if border is not None:
        (left, top, right, bottom), color = border
        first_x, last_x = max(left, 0), min(right, right_clip)
        line = bytes([color]) * (last_x - first_x + 1)
        if first_x <= last_x:
            for y in (top, bottom):
                if 0 <= y < FRAME_HEIGHT:
                    pixels[y * FRAME_WIDTH + first_x:y * FRAME_WIDTH + last_x + 1] = line
        for x in (left, right):
            if 0 <= x <= right_clip:
                for y in range(max(top + 1, 0), min(bottom, FRAME_HEIGHT)):
                    pixels[y * FRAME_WIDTH + x] = color
    if captured != pixels:
        offset = next(i for i, (actual, want) in enumerate(zip(captured, pixels)) if actual != want)
        y, x = divmod(offset, FRAME_WIDTH)
        raise SystemExit(f"FAIL {label} at ({x}, {y}): "
                         f"observed palette index {captured[offset]}, expected {pixels[offset]}")


def check_drag_box():
    start, short, long, edge = (115, 125), (120, 130), (240, 215), (510, 218)
    collapsed = (*start, *start)
    short_box = (*start, *short)
    long_box = (*start, *long)
    clipped_box = (*start, 504, 218)
    reverse_box = (*long, *start)
    move = 0x200
    press = window_event(0x201, 1, start)
    reverse_press = window_event(move, 0, long) + window_event(0x201, 1, long)
    cases = (
        ("before press", window_event(move, 0, start), (0, 0, 0, 0), None),
        ("press", press, collapsed, None),
        ("short motion", window_event(move, 1, short), short_box, None),
        ("longer motion", window_event(move, 1, long), long_box, (short_box, 13)),
        ("move beyond right cutoff", window_event(move, 1, edge), clipped_box, (long_box, 14)),
        ("held beyond right cutoff", "", clipped_box, (clipped_box, 15)),
        ("descending color", "", clipped_box, (clipped_box, 14)),
        ("release", window_event(0x202, 0, edge), clipped_box, None),
        ("reverse motion", reverse_press + window_event(move, 1, start), reverse_box, None),
        ("held in reverse", "", reverse_box, (long_box, 11)),
        ("reverse release", window_event(0x202, 0, start), reverse_box, None),
    )
    tick = loaded["timer_tick"]()
    snapshot = emit(loaded["FLIP_COUNT"], 4) + emit(0x4c2db0, 16) + emit(0x5440d9, 1)
    snapshot += emit(loaded["PRESENTED_PIXELS"], loaded["TERRAIN_SIZE"])
    poke_bytes = loaded["startup"]["poke_bytes"]
    # Mission startup uses a stub here. Restore it before the interactive
    # ticks to update the rectangle through the original timer path.
    assert probe.get(0x41af08, 1) == b"\x53"
    body = poke_bytes(0x41af08, b"\x53")
    for _, events, _, _ in cases:
        body += events + tick + snapshot

    def frames(prefix):
        data = loaded["original"](
            2, render="sequence", ground_click=False, after_click=poke(0x5440e2, LEVEL_ONE_CAMERA, 4),
            after_presentation=prefix + body, extra_stubs={"DefWindowProcA": "xorl %eax,%eax\nret $16"},
        )
        snapshots = data[2 * FRAME_BYTES:]
        if len(snapshots) != len(cases) * BOX_FRAME.size:
            raise SystemExit(f"FAIL drag box capture length {len(snapshots)}")
        return BOX_FRAME.iter_unpack(snapshots)

    # The control run follows the same gestures and ticks. Skip just the
    # draw block so the scene under the expected outline is available.
    assert probe.get(0x41ab5c, 2) == b"\x83\x3d"
    unboxed = frames(poke_bytes(0x41ab5c, b"\xeb\x7a"))
    for index, (case, captured, control) in enumerate(zip(cases, frames(""), unboxed), start=3):
        label, _, geometry, border = case
        expected = (index, *geometry, index % 14)
        if captured[:-1] != expected or control[:-1] != expected:
            raise SystemExit(f"FAIL drag box {label}: observed {captured[:-1]!r}, expected {expected!r}")
        check_outline_pixels(f"drag box {label}", captured[-1], control[-1], border)
    print("PASS original drag box pixels, frame order, right-edge clamp, color cycle, and release")


def check_placement():
    scenario = next(row for row in loaded["startup"]["scenarios"]() if row[2] == 22)
    builder = (228, 300)
    state = emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b60ec, 6)
    state += emit(0x4b2748, 4) + emit(0x4b6156, 2) + emit(0x544070, 4)
    menu = (3, 3, 0, 2, 19, 0, 1, 0, 0)
    key_states = (
        ("select builder", (3, 3, 0, 0, 0, 0, 0, 0, 0)),
        ("B opens build menu", menu),
        ("disabled C", menu),
        ("I enters preview", (3, 3, 12, 6, 8, 1, 0, 1, 0)),
    )
    prefix = window_event(0x200, 0, builder) + window_event(0x201, 1, builder)
    prefix += window_event(0x202, 0, builder) + state
    for key in "BCI":
        prefix += mouse(0x100, ord(key), 1) + state

    north = (168, 24, 288, 120)
    builder_box = (168, 240, 288, 336)
    right = (408, 48, 528, 144)
    top = (168, -24, 288, 72)
    cases = (
        ("initial preview", (228, 84), north, 77, None),
        ("same tile", (239, 95), north, 77, (north, 77)),
        ("builder tile", builder, builder_box, 10, (north, 77)),
        ("move to viewport edge", (468, 108), right, 77, (builder_box, 10)),
        ("right edge visibility", (468, 108), right, 77, (right, 77)),
        ("move near top", (228, 36), top, 77, (right, 77)),
        ("top edge visibility", (228, 36), top, 77, (top, 77)),
        ("right-click cancel", None, top, 77, None),
    )
    poke_bytes = loaded["startup"]["poke_bytes"]
    assert probe.get(0x41af08, 1) == b"\x53"
    body = poke_bytes(0x41af08, b"\x53")
    snapshot = emit(loaded["FLIP_COUNT"], 4) + emit(0x4b60ec, 6) + emit(0x4b2748, 4)
    snapshot += emit(0x544070, 4) + emit(0x4c2db0, 16) + emit(loaded["PRESENTED_PIXELS"], loaded["TERRAIN_SIZE"])
    for _, position, _, _, _ in cases:
        if position is None:
            body += window_event(0x204, 2, (228, 36)) + window_event(0x205, 0, (228, 36))
        else:
            body += window_event(0x200, 0, position)
        body += loaded["timer_tick"]() + snapshot

    def capture(draw_patch):
        data = loaded["original"](
            2, render="sequence", scenario=scenario, ground_click=False,
            after_presentation=prefix + draw_patch + body,
            extra_stubs={
                "DefWindowProcA": "xorl %eax,%eax\nret $16",
                "MapVirtualKeyA": MAP_VIRTUAL_KEY,
            },
        )
        begin = 2 * FRAME_BYTES
        end = begin + len(key_states) * PLACEMENT_STATE.size
        for (label, expected), actual in zip(key_states, PLACEMENT_STATE.iter_unpack(data[begin:end])):
            if actual != expected:
                raise SystemExit(f"FAIL placement {label}: observed {actual!r}, expected {expected!r}")
        if len(data) - end != len(cases) * PLACEMENT_FRAME.size:
            raise SystemExit(f"FAIL placement capture length {len(data) - end}")
        return PLACEMENT_FRAME.iter_unpack(data[end:])

    assert probe.get(0x41ab5c, 2) == b"\x83\x3d"
    frames = capture("")
    controls = capture(poke_bytes(0x41ab5c, b"\xeb\x7a"))
    for index, (case, frame, control) in enumerate(zip(cases, frames, controls), start=3):
        label, position, geometry, color, border = case
        active = position is not None
        expected = (index, 12, 6 if active else 1, 8, int(active), 1, color, *geometry)
        if frame[:-1] != expected or control[:-1] != expected:
            raise SystemExit(f"FAIL placement {label}: observed {frame[:-1]!r}, expected {expected!r}")
        check_outline_pixels(f"placement {label}", frame[-1], control[-1], border, right_clip=517)
    print("PASS original B and I hotkeys, disabled build command, placement outline, and right-click cancel")


def check_control_groups():
    def key(virtual_key, modifier=None):
        return (
            poke(SHIFT_STATE, 0x8000 if modifier == "shift" else 0, 4)
            + poke(CONTROL_STATE, 0x8000 if modifier == "control" else 0, 4)
            + mouse(0x100, virtual_key, 1) + mouse(0x101, virtual_key, 0xc0000001)
            + poke(SHIFT_STATE, 0, 4) + poke(CONTROL_STATE, 0, 4)
        )

    def gesture(start, end):
        return (
            window_event(0x200, 0, start) + window_event(0x201, 1, start)
            + window_event(0x200, 1, end) + window_event(0x202, 0, end)
        )

    drag = (1, 2, 3, 4, 5, 6, 681)
    second = (2,)
    start_camera = LEVEL_ONE_CAMERA
    leader_camera, second_camera = 0x0d2f0617, 0x0b300518
    thing_3_flags = 0x5044a0 + 3 * 0x7c + 0x10
    # Introduce one off-map entry after saving a normal selection to check
    # the original recall walk with a stale stored ID.
    mark_off_map = f"orb $0x20,{thing_3_flags}\n"
    cases = (
        ("drag", gesture(DRAG_START, DRAG_END), drag, start_camera, None),
        ("save slot 1", key(ord("1"), "shift"), drag, start_camera, (1, drag)),
        ("select unit 2", gesture(SECOND, SECOND), second, start_camera, None),
        ("save slot 0", key(ord("0"), "shift"), second, start_camera, (0, second)),
        ("Control+1", key(ord("1"), "control"), second, start_camera, None),
        ("recall slot 1", key(ord("1")), drag, leader_camera, None),
        ("recall slot 0", key(ord("0")), second, second_camera, None),
        ("recall empty slot 2", key(ord("2")), (), second_camera, None),
        ("Backspace selects viewport", key(0x08), (*drag, 682), second_camera, None),
        ("recall slot 1 after Backspace", key(ord("1")), drag, leader_camera, None),
        ("recall stops at off-map unit", mark_off_map + key(ord("1")), (1, 2), leader_camera, None),
        ("restore slot 0", key(ord("0")), second, second_camera, None),
        ("save slot 9", key(ord("9"), "shift"), second, second_camera, (9, second)),
        ("overwrite slot 1", key(ord("1"), "shift"), second, second_camera, (1, second)),
        ("recall overwritten slot 1", key(ord("1")), second, second_camera, None),
        ("clear before recall", key(ord("2")), (), second_camera, None),
        ("recall slot 9", key(ord("9")), second, second_camera, None),
    )
    slots = {number: [0] * GROUP_WORDS for number in (0, 1, 2, 9)}
    groups = "".join(emit(GROUPS + number * GROUP_WORDS * 2, GROUP_WORDS * 2) for number in slots)
    snapshot = selection_snapshot() + emit(0x5440e2, 4) + groups
    data = loaded["original"](
        2, render="sequence", ground_click=False, after_click=poke(0x5440e2, start_camera, 4),
        after_presentation="".join(events + snapshot for _, events, _, _, _ in cases),
        extra_stubs={
            "DefWindowProcA": "xorl %eax,%eax\nret $16",
            "MapVirtualKeyA": MAP_VIRTUAL_KEY,
            "GetKeyState": f"""
                xorl %eax,%eax
                cmpl $0x10,4(%esp)
                jne 1f
                movl {SHIFT_STATE},%eax
                ret $4
            1:  cmpl $0x11,4(%esp)
                jne 2f
                movl {CONTROL_STATE},%eax
            2:  ret $4
            """,
        },
    )[2 * FRAME_BYTES:]
    size = STATE.size + GROUP_SNAPSHOT.size
    if len(data) != len(cases) * size:
        raise SystemExit(f"FAIL control group capture length {len(data)}")
    for row, (label, _, selected, camera, stored) in enumerate(cases):
        offset = row * size
        focus = 0x801 if len(selected) > 1 else (selected[0] if selected else 0)
        expected = expected_state(selected, focus, 1)
        selection = read_selection(STATE.unpack_from(data, offset))
        if selection != expected:
            raise SystemExit(f"FAIL {label}: selection {selection!r}, expected {expected!r}")
        actual_camera, *actual_groups = GROUP_SNAPSHOT.unpack_from(data, offset + STATE.size)
        if actual_camera != camera:
            raise SystemExit(f"FAIL {label}: camera {actual_camera:#010x}, expected {camera:#010x}")
        if stored is not None:
            number, members = stored
            slots[number][:len(members) + 1] = (*members, 0)
        for index, (number, expected_group) in enumerate(slots.items()):
            actual = actual_groups[index * GROUP_WORDS:(index + 1) * GROUP_WORDS]
            if actual != expected_group:
                raise SystemExit(f"FAIL {label}: slot {number} is {actual!r}, expected {expected_group!r}")
    print("PASS original control groups, camera recentering, and Backspace viewport selection")


def main():
    mutations = {
        "shift": (0x41fd80, b"\x0f\x9c\xc0", b"\x30\xc0\x90"),
        "drag-x": (0x41dbf4, b"\x7c\x2d", b"\x7e\x2d"),
        "drag-y": (0x41dc21, b"\x7d\x28", b"\x7f\x28"),
        "box-clamp": (0x41b836, b"\xf8\x01", b"\xf9\x01"),
        "box-color": (0x41aba4, b"\x08", b"\x09"),
        "build-key": (0x4b9b67, b"I", b"Z"),
        "placement-color": (0x41b3ca, b"\x4d", b"\x4e"),
        "group-terminator": (0x47adf6, bytes.fromhex("66899ae0994b00"), b"\x90" * 7),
        "group-off-map": (0x47ae6a, b"\x75\x34", b"\x90\x90"),
        "group-camera": (0x47aeb1, bytes.fromhex("e8b66afaff"), b"\x90" * 5),
    }
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", choices=mutations)
    args = parser.parse_args()
    if args.mutate:
        address, original, replacement = mutations[args.mutate]
        assert probe.get(address, len(original)) == original
        probe.put(address, replacement)
    check_selection()
    check_drag_box()
    check_placement()
    check_control_groups()


if __name__ == "__main__":
    main()
