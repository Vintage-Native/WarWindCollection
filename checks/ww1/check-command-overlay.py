#!/usr/bin/env python3
"""Level 1 mode 2 overlay, prepared row descriptors and original timer/Flip."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
panel = runpy.run_path(str(here / "check-panel-hints.py"))
campaign, menu, loaded, probe, poke, emit, scenario = (panel[k] for k in
    ("campaign", "menu", "loaded", "probe", "poke", "emit", "scenario"))


def prices():
    # First use the loaded type table, then force class 12 across the
    # dispatch table and its two adjacent out-of-range subtypes.
    body = """
        mov $0x388600,%edi
        xor %esi,%esi
    price_side:
        mov %esi,%eax
        mov %al,0x4b342e
        xor %ecx,%ecx
    price_sub:
        mov %cl,0x50451c
        mov $1,%eax
        mov $0x4577e8,%edx
        call *%edx
        stosl
        inc %ecx
        cmp $67,%ecx
        jb price_sub
        inc %esi
        cmp $4,%esi
        jb price_side
        mov $51,%ecx
    price_special:
        mov %cl,0x50451c
        mov %ecx,%eax
        shl $5,%eax
        movb $12,0x4b3c38(%eax)
        mov $1,%eax
        mov $0x4577e8,%edx
        call *%edx
        stosl
        inc %ecx
        cmp $68,%ecx
        jb price_special
    """
    size = (4*67 + 17)*4
    raw = loaded["original"](0, scenario=scenario, ground_click=False,
                             after_click=body + emit(0x388600, size))
    return zlib.crc32(raw[:size])


def present(body, archive, *, control=False, level=scenario, timeout=180, memory_mb=0, space=False):
    keys = {"GetKeyState": """
        xor %eax,%eax
        cmpl $0x10,4(%esp)
        jne 2f
        mov 0x388604,%eax
        ret $4
    2:  cmpl $0x11,4(%esp)
        jne 1f
        mov 0x388600,%eax
    1:  ret $4
    """} if control else {}
    if space:
        keys["GetKeyState"] = """
            cmpl $0x20,4(%esp)
            jne 3f
            mov 0x388608,%eax
            ret $4
        3:
        """ + keys.get("GetKeyState", "xor %eax,%eax; ret $4")
        body = poke(0x388608, 0, 4) + body
    if control:
        body = poke(0x388600, 0, 4) + poke(0x388604, 0, 4) + body
    return loaded["original"](0, render="sequence", variable_pitch=True, scenario=level,
                             ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
                             after_presentation=body, extra_modules=(archive,), timeout=timeout, memory_mb=memory_mb,
                             extra_stubs={**keys, "DefWindowProcA": "xor %eax,%eax\nret $16",
                                          "MapVirtualKeyA": runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"]})


def variant_rows():
    # Unit 1, then 68 subtypes in each of five prepared states. Reset
    # the saved state before every build so that rejected paths are visible.
    t, u = 0x5044a0 + 124, 0x4ea7a0 + 120
    body = poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
    body += poke(t + 124, 5, 1) + poke(t + 248, 14, 1)
    for index, (state, items, owner, flags) in enumerate((
            (0, 0, 1, 128), (7, 0x30002, 1, 130), (3, 0, 1, 128),
            (0, 0, 11, 128), (0x55, 0, 1, 128))):
        body += poke(u + 21, state, 1) + poke(u + 22, items, 4)
        body += poke(t + 24, owner, 1) + poke(t + 16, flags, 1)
        body += f"""
            xor %esi,%esi
            mov $0x388600,%edi
        variant{index}:
            mov %esi,%eax
            mov %al,{t}
            movb $0xaa,{u + 40}
            mov $0x44e7cc,%eax
            call *%eax
            stosb
            mov 0x4b60f6,%eax
            stosl
            mov 0x4b60fc,%ax
            stosw
            mov 0x4b6168,%ax
            stosw
            mov {u + 40},%al
            stosb
            inc %esi
            cmp $68,%esi
            jb variant{index}
        """ + emit(0x388600, 680)
    data = loaded["original"](0, scenario=scenario, ground_click=False, after_click=body)
    actual = [zlib.crc32(data[i:i+680]) for i in range(0, 3400, 680)]
    assert actual == [0x75ba903e, 0x8dec025f, 0xc98ae7b3, 0x77c1ea6b, 0x7e84ae69], actual
    print("PASS WW.EXE command rows across five states and 68 subtypes")


def command_keys():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + menu["pointer"](0x200, (300, 240))
    for key in "ZMAMZ":
        body += loaded["click_message"](0x100, ord(key), 1)
        body += (emit(0x4b60ec, 6) + emit(0x4b60f6, 8) + emit(0x4b6156, 2) +
                 emit(0x4b6168, 12) + emit(0x4b264c, 1))
        body += loaded["timer_tick"]() + emit(0x4c2c2d, 4) + emit(loaded["PRESENTED_PIXELS"], 640*480)
    raw = present(body, archive)
    crcs = (0xe694c255, 0x9a652ad4, 0x9a652ad4, 0x7bbb227d, 0xe694c255)
    records = struct.iter_unpack("<3HI9HBI307200s", raw)
    for i, (key, crc, (*fields, pixels)) in enumerate(zip("ZMAMZ", crcs, records, strict=True)):
        active = key != "Z"
        expected = [int(key == "A"), 5 if active else 1, 0 if not i else 1 if key == "A" else 2,
                    0x200143, int(key == "A"), 5, 0, 0, 0 if not i else 316 if key == "A" else 292,
                    240 if i else 0, 0, 0, 0, 255, 0x80010114 if active else 0x800100be]
        assert fields == expected and zlib.crc32(pixels) == crc, (i, fields)
    print("PASS WW.EXE command letters Z M A M Z through Flip")


def selection_rows():
    cases = ((1,), (2,), (3,), (1, 2), (2, 1), (1, 2, 3), (2, 3), (1, 8), (8,), ())
    body = ""
    for ids in cases:
        body += poke(0x4b2640, ids[0] if ids else 0, 2)
        for i, thing in enumerate(ids):
            t = 0x5044a0 + thing*124
            body += poke(t+69, ids[i+1] if i+1 < len(ids) else 0, 2)
        body += loaded["call"](0x44e7cc) + "movl %eax,0x388600\n" + emit(0x388600, 4)
        body += emit(0x4b60f4, 14) + emit(0x4b6156, 2) + emit(0x4b6168, 2)
    record = struct.Struct("<IHI6H")
    data = loaded["original"](0, scenario=scenario, ground_click=False, after_click=body)
    # Consecutive requests matter. A rejected member leaves the previous
    # count in the descriptor but clears the number of displayed rows.
    expected = ((1, 0x200143, 5), (1, 3, 2), (1, 3, 2), (1, 0x43, 3), (1, 0x43, 3),
                (1, 0x43, 3), (1, 3, 2), (0, 0x200143, 5), (0, 0, 5), (0, 0, 5))
    rows = record.iter_unpack(data[:record.size * len(cases)])
    for ids, actual, (ok, mask, count) in zip(cases, rows, expected, strict=True):
        assert actual == (ok, 0, mask, 0, count, 0, 0, 0, ok), (ids, actual)
    print("PASS WW.EXE ten command selections including mixed owners and empty lists")


def clicked_command():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    # Undo the movement fixture’s mode reset and restore post-timer pointer handling.
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    observe = (emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b60ee, 2) + emit(0x4b33c4, 4) +
               emit(0x4b33cc, 4) + emit(0x50451c + 16, 4) + emit(0x4b2704, 4) + emit(0x4b264c, 1) +
               emit(0x4b271c, 6) + emit(0x4c2db0, 16) + emit(loaded["PRESENTED_PIXELS"], 640*480))
    body += mouse(0x201, 1, 260 | (252 << 16)) + observe
    body += mouse(0x200, 1, 276 | (264 << 16)) + (loaded["timer_tick"]() + observe)*2
    body += mouse(0x202, 0, 276 | (264 << 16)) + observe + loaded["timer_tick"]() + observe
    for key in "MAZ":
        body += mouse(0x100, ord(key), 1) + loaded["timer_tick"]() + observe
    raw = present(body, archive)
    frames = (0x56a595c4, 0xaabc36fc, 0x62641783, 0x62641783,
              0x80e15d92, 0xfa3d6c17, 0xeb0af9a0, 0x59755f21)
    records = struct.iter_unpack("<3HI2hIIBIH4I307200s", raw)
    for stage, (crc, (*fields, pixels)) in enumerate(zip(frames, records, strict=True)):
        selected = stage >= 3
        expected = [selected, selected, 5 if stage in (5, 6) else 1, 1 - selected,
                    *([-1, -1] if selected else [260, 252]), 0x80000080 + selected, 0,
                    252 if stage == 3 else 240, 0x800003dd if stage in (3, 4) else 0,
                    {3: 160, 4: 159}.get(stage, 0), *([260, 252, 276, 264] if stage else [0]*4)]
        assert fields == expected and zlib.crc32(pixels) == crc, (stage, fields, hex(zlib.crc32(pixels)))


def box_selection():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    # Undo the movement fixture’s mode reset and restore post-timer pointer handling.
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    ids = [1, 2, 3, 4, 5, 6, 681]
    observe = (emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b60ee, 2) +
               emit(0x4b33cc, 4) + emit(0x4b2704, 4) + emit(0x4b264c, 1) + emit(0x4b271c, 6))
    for i in ids:
        observe += emit(0x5044b0 + 124*i, 1) + emit(0x5044e3 + 124*i, 4)
    cases = [(191, 234, 376, 374, 0x87eaae98), (376, 374, 191, 234, 0x8241474a),
             (100, 100, 117, 100, 0x12311c31), (191, 234, 376, 374, 0xfe61f512)]
    for x, y, u, v, _ in cases:
        down, up = x | (y << 16), u | (v << 16)
        body += mouse(0x200, 0, down) + mouse(0x201, 1, down)
        body += mouse(0x200, 1, up) + mouse(0x202, 0, up) + observe
        body += loaded["timer_tick"]() + emit(loaded["PRESENTED_PIXELS"], 640*480)
    record = struct.Struct("<3H2IBIH" + len(ids)*"BHH" + "307200s")
    records = record.iter_unpack(present(body, archive))
    for stage, (case, (*fields, pixels)) in enumerate(zip(cases, records, strict=True)):
        group = stage != 2
        expected = [group, 2049 if group else 0, 1, 0xffffffff, 0, 252 if group else 244, 0, 0]
        for prev, following in zip([0] + ids[:-1], ids[1:] + [0], strict=True):
            fields[len(expected)] &= 1
            expected.extend([1, prev, following] if group else [0, 0, 0])
        assert fields == expected and zlib.crc32(pixels) == case[-1], (stage, fields, hex(zlib.crc32(pixels)))
    print("PASS WW.EXE group selection, reverse drag, clear and redraw")


def pending_order(thing, unit, order):
    return f"orb $16,{thing+18}; orb $128,{unit+37}\n" + poke(unit+97, order, 4)


def ground_clicks(cancel=False):
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    # Undo the movement fixture’s mode reset and restore post-timer pointer handling.
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    observe = (emit(0x4b2659, 1) + emit(0x4b33b8, 4) + emit(0x5424b8, 4) +
               emit(0x50451c + 25, 2) + emit(0x4ea818 + 84, 4) + emit(0x50451c + 4, 4) +
               emit(0x4ea818 + 21, 1))
    if cancel:
        observe += emit(0x50451c + 18, 1) + emit(0x4ea818 + 37, 1) + emit(0x4ea818 + 97, 4)
    step = observe + loaded["timer_tick"]() + emit(loaded["PRESENTED_PIXELS"], 640*480)
    for x, y in [(276, 264), (365, 195), (180, 180)]:
        point = x | (y << 16)
        if cancel and x != 276:
            body += pending_order(0x50451c, 0x4ea818, 11 if x == 365 else 0x100)
        body += mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point) + step
    frames = (0x08f02300, 0x0f8b5c20, 0x74f58792, 0x188b2540, 0x27d19ec9, 0xb08bafc9,
              0xb023cd63, 0x3c6a9543, 0x2939ed1c, 0x7aa9cfbb, 0x7e3821b4)
    records = struct.iter_unpack("<BIIHIIB" + ("BBI" if cancel else "") + "307200s", present(body + step*8, archive))
    for stage, (crc, (*fields, pixels)) in enumerate(zip(frames, records, strict=True)):
        dest = (0, 0x37001c, 0x360014)[min(stage, 2)]
        cell = (0, 0x295c, 0x2894)[min(stage, 2)]
        count = (0, 1, 1, 2, 3, 4, 5, 6, 7, 8, 0)[stage]
        expected = [stage == 1, count, dest, cell, dest, 0x390018 if stage < 5 else 0x380019, 0]
        if cancel:
            expected.extend((0, 0, 0))
        assert fields == expected and zlib.crc32(pixels) == crc, (stage, fields, hex(zlib.crc32(pixels)))
    print("PASS WW.EXE consecutive ground orders and eight marker frames")


def group_retry_calls():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    # Undo the movement fixture’s mode reset and restore post-timer pointer handling.
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    # Trace EAX at both calls to 0x416098, preserving flags and stack depth.
    body += poke(0x388fe0, 0, 4)
    for site in (0x42dda6, 0x42de0d):
        body += poke(site + 1, 0x386800 - site - 5, 4)
    code = probe.assemble("""
    endpoint_retry:
        pushfl
        push %edx
        mov 0x388fe0,%edx
        cmp $10,%edx
        jae endpoint_done
        mov %eax,0x389000(,%edx,4)
        incl 0x388fe0
    endpoint_done:
        pop %edx
        popfl
        push $0x416098
        ret
    """)
    body += loaded["startup"]["poke_bytes"](0x386800, code)
    for x, y, u, v in [(191, 234, 376, 374), (365, 195, 365, 195)]:
        down, up = x | (y << 16), u | (v << 16)
        body += mouse(0x200, 0, down) + mouse(0x201, 1, down)
        body += mouse(0x200, 1, up) + mouse(0x202, 0, up) + loaded["timer_tick"]()
    body += (loaded["timer_tick"]() + emit(0x388fe0, 4))*119 + emit(0x389000, 36)
    raw = present(body, archive)
    counts = struct.unpack_from("<119I", raw)
    calls = struct.unpack_from("<9I", raw, 119*4)
    assert counts == tuple(0 if i < 23 else 4 if i < 25 else 8 if i < 42 else 9 for i in range(2, 121))
    assert calls == (0x37001b, 0x38001b, 0x37001c, 0x36001b,
                     0x37001c, 0x37001b, 0x36001b, 0x36001b, 0x36001b)
    print("PASS WW.EXE group retry refresh order at steps 23, 25 and 42")


def group_orders(control=False, keyboard=0, formation_case=None):
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    # Undo the movement fixture’s mode reset and restore post-timer pointer handling.
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    observe = emit(0x4b2640, 2) + emit(0x4b274c, 2) if control else ""
    observe += emit(0x4b33b8, 4) + emit(0x5424b8, 4)
    for thing, unit in [(1, 1), (2, 23), (3, 24), (4, 25), (5, 26), (6, 28), (681, 80)]:
        t = 0x5044a0 + 124*thing
        if control:
            observe += emit(t + 69, 2) + emit(0x4ea7a0 + 120*unit + 21, 1)
        observe += (emit(t + 4, 4) + emit(t + 25, 2) + emit(t + 16, 4) +
                    emit(t + 71, 4) + emit(0x4ea7a0 + 120*unit + 84, 4))
    if keyboard:
        observe += emit(0x4b60ec, 6)
    observe += emit(0x57a990, 0x4800)
    step = observe + loaded["timer_tick"]() + emit(loaded["PRESENTED_PIXELS"], 640*480)
    for x, y, u, v in [(191, 234, 376, 374), (365, 195, 365, 195)]:
        down, up = x | (y << 16), u | (v << 16)
        if keyboard and x == 365:
            body += mouse(0x100, ord("G"), 1) + step
            if keyboard >= 2:
                for member in (1, 6, 681):
                    op = "orb $8" if keyboard == 3 and member != 1 else "andb $0xf7"
                    body += f"{op},{0x5044b0 + 124*member}\n"
        prepared = formation_case and x == 365
        if prepared:
            category, col, row = formation_case
            left, top = min(170, max(0, col - 15)), min(172, max(0, row - 8))
            down = up = (24 * (col - left) + 5) | ((24 * (row - top) + 3) << 16)
            body += poke(0x4b3c38 + 32 * 12, category, 1)
            body += poke(0x5440e5, left, 1) + poke(0x5440e4, top, 1)
        if control:
            body += poke(0x388600, 0x8000 if x == 365 and not keyboard else 0, 4)
        body += mouse(0x200, 0, down) + mouse(0x201, 1, down)
        body += mouse(0x200, 1, up) + mouse(0x202, 0, up)
        if control:
            body += poke(0x388600, 0, 4)
        if prepared:
            body += poke(0x4b3c38 + 32 * 12, 1, 1)
            body += poke(0x5440e5, 13, 1) + poke(0x5440e4, 47, 1)
        body += step
    stages = [0, 1] if formation_case else [*range(10), *range(20, 31), 40, 60, 80, 100, 120]
    for stage in range(3 if keyboard else 2, stages[-1] + 1):
        body += step if stage in stages else loaded["timer_tick"]()
    records = struct.iter_unpack(f"<{165 if keyboard else 159 if control else 134}s18432s307200s",
                                 present(body, archive, control=control))
    rows = []
    for stage, record in zip(stages, records, strict=True):
        state, maps, frame = map(zlib.crc32, record)
        rows.append(f"    {{{stage}, {state:#010x}, {maps:#010x}, {frame:#010x}}},")
    return "\n".join(rows) + "\n"


def message_keys():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    tick = loaded["timer_tick"]()
    body += tick*2
    observe = emit(0x4da378, 360) + emit(0x4da4e8, 8) + emit(0x556980, 4)
    observe += "".join(emit(0x544194 + 257*i, 1) for i in range(8))
    # During the prepared roster replay actor 676 (unit 76) targets house 99.
    observe += emit(0x5044a0 + 124*676, 28) + emit(0x4ea7a0 + 120*76, 4) + emit(0x4ea7a0 + 120*76 + 20, 22)
    # V, Ctrl+F1 on the unmodified roster, then a prepared full roster.
    # F2 names the local slot. F12 falls through without a change.
    keys = [ord("V"), 0x70, 0x71, 0x70, 0x72, 0x73, 0x78, 0x79, 0x7a, 0x7b, 0x72, 0x72, ord("V")]
    for step, key in enumerate(keys):
        if step == 2:
            for i in range(8):
                body += loaded["startup"]["poke_bytes"](0x5440f8 + 257*i, bytes([80, 49+i, 0]))
                body += poke(0x544194 + 257*i, 4, 1)
        body += poke(0x388600, 0x8000 if key >= 0x70 else 0, 4)
        body += loaded["click_message"](0x100, key, 1) + poke(0x388600, 0, 4)
        body += tick + observe + emit(loaded["PRESENTED_PIXELS"], 640*480)
    raw = present(body, archive, control=True)
    rows = []
    for key, (state, pixels) in zip(keys, struct.iter_unpack("<434s307200s", raw), strict=True):
        rows.append(f"    {{{key}, 0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
    return "\n".join(rows) + "\n"


def control_groups():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
    body += loaded["timer_tick"]() * 2
    mouse = loaded["click_message"]
    observe = (emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x5440e2, 4) +
               emit(0x4b2704, 4) + emit(0x4b99e0, 360))
    for i in [1, 2, 3, 4, 5, 6, 681, 682]:
        observe += emit(0x5044b0 + 124*i, 4) + emit(0x5044e3 + 124*i, 4)
    actions = ["drag", "S1", "second", "S0", "C1", "1", "0", "2", "B", "1", "off",
               "0", "S9", "S1", "1", "2", "9", "gauge", "minimum"]
    for action in actions:
        if action in ("gauge", "minimum"):
            # Append an event for the selected second unit. The second
            # redraw uses a duration large enough to round down to zero.
            if action == "gauge":
                body += "incl 0x4b3ae4\n"
            body += "imul $9,0x4b3ae4,%eax\n"
            body += "movw $2,0x5425b8(%eax)\nmovb $28,0x5425bf(%eax)\n"
            body += "movw $37,0x5425bb(%eax)\n"
            duration = 101 if action == "gauge" else 10000
            body += f"movw ${duration},0x5425bd(%eax)\norb $4,0x4b264c\n"
        elif action in ("drag", "second"):
            down = 191 | (234 << 16) if action == "drag" else 226 | (274 << 16)
            up = 376 | (374 << 16) if action == "drag" else down
            body += mouse(0x200, 0, down) + mouse(0x201, 1, down)
            body += mouse(0x200, 1, up) + mouse(0x202, 0, up)
        else:
            if action == "off":
                body += "orb $0x20,0x504624\n"
                action = "1"
            body += poke(0x388600, 0x8000 if action.startswith("C") else 0, 4)
            body += poke(0x388604, 0x8000 if action.startswith("S") else 0, 4)
            body += mouse(0x100, 8 if action == "B" else ord(action[-1]), 1)
            body += poke(0x388600, 0, 4) + poke(0x388604, 0, 4)
        body += observe + loaded["timer_tick"]() + emit(loaded["PRESENTED_PIXELS"], 640*480)
    records = struct.iter_unpack("<436s307200s", present(body, archive, control=True))
    rows = []
    for action, (state, pixels) in zip(actions, records, strict=True):
        assert len(state) == 436, action
        rows.append(f"    {{0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
    return "\n".join(rows) + "\n"


# Kind, subtype and tile for objects inserted one frame before arrival.
# The last item of case 6 is immediately outside the footprint.
trap_stack = [(5, 0, 86, 142), (5, 3, 86, 142)]
foundation_objects = {
    6: [(5, 2, 86, 142), (6, 1, 86, 142), (6, 2, 90, 145), (5, 3, 90, 145), (6, 1, 91, 145)],
    7: [(5, 1, 87, 143), (6, 1, 87, 143)],
    8: [(5, 2, 87, 143), (5, 3, 87, 143), (6, 1, 87, 143), (6, 2, 87, 143)],
    9: trap_stack, 10: trap_stack, 11: trap_stack,
    12: [(5, 0, 88, 144)], 13: [(5, 0, 88, 144)],
    **{i: [(5, 0, 89, 143)] for i in range(17, 23)},
    **{i: [(5, 0, 88, 141)] for i in range(23, 71) if i != 24},
    24: [(5, 0, 90, 142)],
    14: [(5, 0, 88, 143)], 15: [(5, 0, 88, 143)], 16: [(5, 0, 88, 143)],
}


# Phase before tick 222, relocation tick (0 for none) and destination.
idle_cases = {
    61: (0, 222, (14,137)), 62: (2, 226, (28,76)),
    63: (251, 0, None), 64: (252, 222, (14,137)),
    65: (0, 222, (128,91)), 66: (0, 222, (156,174)), 67: (0, 222, (14,137)),
}


def idle_vehicle(case, end, data, request, order_state=None):
    # At 0x43075a the byte decrements every fourth tick. Zero or >250 relocates.
    _, moved, source = idle_cases[case]
    after = moved and end > moved
    sound = struct.unpack_from("<III", data, len(data)-171)
    assert sound == ((0x506f40, 0, 0x8002008a) if end == moved else (0,0,0))
    if end == moved:
        assert struct.unpack_from("<HH", data, 137) == source
        assert data[-159:-156] == b"\xf4\x01\x51"
    elif case == 63 and end >= 222:
        assert data[141] == (251 if order_state is not None else 250 - (end-222)//4)
    assert bool(data[149] & 2) == (end >= 219 and end != moved)
    if end == 219:
        expected = (88,88,142,88,145,0,10,0)
    elif end >= 220 and (not moved or end < moved):
        expected = (88,88,142,88,149,2,10,0)
    elif after and end == moved+1:
        expected = (88,*source,88,149,2,10,0)
    else:
        expected = (0,)*8
    assert request == expected, (case, end, request)
    result = int(end != 219) if expected[0] else 0xffffffff
    assert struct.unpack_from("<II", data, len(data)-136) == (result, 0xffffffff)
    if case == 67 and end >= 221:
        kinds = [data[10 + 124*i] for i in range(2,5)]
        assert kinds == ([6, 6, 6] if end == 221 else [0, 0, 0]), (case, end, kinds)
    if not after:
        return []
    route = {
        (14,137): [(59,148), (61,147), (84,149), (86,150), (88,149)],
        (28,76): [(51,90), (78,130), (79,132), (89,135), (90,140), (88,142)],
        (128,91): [(126,118), (89,133), (90,140), (88,142)],
        (156,174): [(137,156), (90,148), (88,149)],
    }[source]
    return [x | y << 16 for x, y in route]


# Extra records for the occupied house and unit cases. Include both
# neighbors of the list entries and the entire house footprint.
occupant_ranges = [(0x5044a0 + 124*4, 248), (0x4ea7a0 + 120*3, 240),
                   (0x503f28 + 7*3, 14), (0x544134, 122), (0x544134+257, 122)]
occupant_ranges += [(0x5044a0 + 124*i + 55, 24) for i in (3, 6, 9, 84)]
occupant_ranges += [(0x4f1f28 + 2*(192*y+14), 28) for y in range(137, 144)]


def place_occupants(case):
    if case in (9, 10):
        # Move the existing workers with the same unlink/link routines.
        body = ""
        for actor, x, y in [(4, 14, 137), (5, 15, 138)][:case-8]:
            t = 0x5044a0 + 124*actor
            body += f"""
                mov ${actor},%eax
                movzbl {t+4},%edx
                movzbl {t+6},%ebx
                mov $0x4253ec,%esi
                call *%esi
                mov ${actor},%eax
                mov ${x},%edx
                mov ${y},%ebx
                movw %dx,{t+4}
                movw %bx,{t+6}
                mov $0x425210,%esi
                call *%esi
            """
        return body
    body = ""
    for x in ((14, 22) if case == 11 else (14,)):
        body += f"""
            push ${2 if case == 12 else 1}
            mov $19,%eax
            mov ${x},%edx
            mov $137,%ebx
            xor %ecx,%ecx
            mov $0x44ba34,%esi
            call *%esi
        """
    if case == 8:
        body += "movzwl 0x506fbe,%eax; imul $7,%eax; movw $100,0x503f2a(%eax)\n"
    return body


def foundation_case(body, archive, level, front, tick, thing, unit, case, order_state=None, removal=0, building=0, trace=None, spell_walk=0):
    # The dying-target checks reuse the original friendly route, case 466.
    reference_walk = spell_walk
    dying_target = spell_walk - 10 if order_state == 66 and spell_walk in (12, 13) else 0
    if dying_target:
        spell_walk = 4
    body += "mov $17,%eax\nitem_walk:\npush %eax\n" + tick + "pop %eax\ndec %eax\njnz item_walk\n"
    assert order_state is None or case in (60, 63)
    assert not removal or case == 67
    assert not building or (case == 43 and 1 <= building <= 10)
    # Case 1 collides with the relocating vehicle. Other cases keep
    # vehicle 88 in place and exercise the two direct removal calls.
    location = {4: (0, 0), 5: (190, 80), 6: (80, 190)}.get(removal, (14, 137))
    owned = removal in (2, 4, 5, 6)
    objects = foundation_objects[case]
    queued_route = 40 <= case <= 67
    command_vehicle = 68 <= case <= 70
    for index, (kind, sub, x, y) in enumerate(objects):
        obj = 0x5044a0 + 124*(87+index)
        if kind == 6:
            body += f"""
                mov ${sub},%eax
                mov ${x},%edx
                mov ${y},%ebx
                xor %ecx,%ecx
                mov $0x426cfc,%esi
                call *%esi
            """
        else:
            body += f"""
                mov ${sub},%eax
                mov $5,%edx
                mov ${60 if sub in (1, 2) else 0},%ebx
                mov $0x426b34,%esi
                call *%esi
            """
            body += poke(obj+4, x | y << 16, 4) + poke(obj+10, [0x800100b5, 0x800100b7, 0x800100b6, 0x80010108][sub], 4)
            if sub == 0:
                body += poke(obj+24, 1 if case == 10 else 0, 1) + poke(obj+8, int(case == 11), 1)
                body += poke(unit+27, 7, 1)
                if case == 12 or case >= 14:
                    body += poke(unit+16, 20 if case == 15 else 100, 2)
                if case >= 17:
                    # Final step toward the vehicle site. Cases 18 and 21 reject terrain and price.
                    action = 72 if case >= 23 else {18: 71, 19: 72, 21: 72}.get(case, 70)
                    body += poke(unit+21, action, 1) + poke(unit+20, 0, 1) + poke(thing+8, 0, 1)
                    body += poke(thing+25, 88+142*192, 2) + poke(0x4b2660, int(case != 22), 1)
                    body += poke(obj+24, {20: 0, 22: 1}.get(case, 2), 1)
                    if case == 25:
                        body += poke(obj+24, 0, 1)
                    if case == 27:
                        body += poke(obj+8, 1, 1)
                    if case == 19 or case >= 23:
                        body += poke(0x544124, 5000, 4)
                elif case >= 14:
                    # Face north on the last step. Fast construction schedules event 29 one tick later.
                    body += poke(unit+21, 76 if case == 16 else 74, 1) + poke(unit+20, 0, 1)
                    body += poke(thing+8, 0, 1) + poke(0x4b2660, 1, 1)
        body += f"""
            mov ${87+index},%eax
            mov ${x},%edx
            mov ${y},%ebx
            mov $0x425210,%esi
            call *%esi
        """
    state = (emit(0x544124, 4) + emit(unit+2, 2) + emit(unit+21, 1) + emit(0x4b26d0, 2) +
             emit(0x5044a0+124*87, 124*6) + emit(thing+4, 24) + emit(0x503f28+7*3, 7) +
             emit(0x4f1f28+2*192*141, 2*192*6) + emit(0x57a990, 0x4800) +
             emit(0x4c4238, 72000) + emit(0x4e77e8, 8192))
    page = f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
    if case >= 9:
        state += emit(unit+16, 12) + emit(0x5e0ad0, 4) + emit(0x4b6d84, 1)
        state += emit(0x4da4e8, 8) + emit(0x4da378, 360)
    if case >= 14:
        state += emit(unit+35, 4) + emit(unit+97, 8)
    if case >= 17:
        state += emit(0x4e9828, 40) + emit(0x54413b, 3) + emit(0x4b3ae4, 4) + emit(0x5425c1, 9*12)
    if case >= 23:
        # 0x43d234 releases an empty neutral vehicle using player index -1.
        state += emit(0x4b264c, 1) + emit(0x54413b-257, 3) + emit(0x544199-257, 8)
    if case >= 28:
        state += emit(0x57f1ac, 3)
    if queued_route:
        # 0x47e004 consumes the request before the presentation. Preserve its input.
        for site in (0x41bcca, 0x41bd08):
            body += poke(site + 1, 0x386800 - site - 5, 4)
        # Case 59 resets temporary motion before the queued solver sets it again.
        capture_flags = "mov 0x506f50,%al; mov %al,0x388fb0" if case == 59 else ""
        code = probe.assemble(f"""
            pushfl
            pushal
            {capture_flags}
            mov $0x388fe0,%edi
            mov 0x5e1dc0,%esi
            mov $26,%ecx
            test %esi,%esi
            jz no_request
            rep movsb
            jmp resume
        no_request:
            xor %eax,%eax
            rep stosb
        resume:
            popal
            popfl
            push $0x47e004
            ret
        """)
        body += loaded["startup"]["poke_bytes"](0x386800, code)
        if order_state is not None:
            if order_state in range(50, 70):
                state += emit(0x4ea818+12, 108) + emit(0x5440f8+44, 257-44)
                state += emit(0x4ea7a0+84*120, 4) + emit(0x4ea7a0+84*120+12, 108)
                state += emit(0x4f1f28, 8) + emit(0x4b48c4, 4)
                state += emit(0x545610 + 4*0x480, 0x480) + emit(0x4b3c2c, 1)
            if 34 <= spell_walk <= 40:
                if order_state == 25:
                    # Category 9 and the default row share a delay. Capture the load.
                    body += poke(0x432a22, 0xe9, 1) + poke(0x432a23, 0x386c00-0x432a27, 4)
                    body += loaded["startup"]["poke_bytes"](0x386c00, probe.assemble("""
                        mov 0x4b6202(,%ecx,2),%eax
                        mov %ecx,0x388810
                        mov %eax,0x388814
                        push $0x432a29
                        ret
                    """))
                else:
                    # Observe the owner-only sound at 0x47c96a without changing the return address.
                    body += poke(0x47c96b, 0x386c00-0x47c96f, 4)
                    body += loaded["startup"]["poke_bytes"](0x386c00, probe.assemble("""
                        mov %eax,0x388810
                        mov %edx,0x388814
                        mov %ebx,0x388818
                        push $0x4111f8
                        ret
                    """))
                state += emit(0x388810, 12) + emit(0x4ea818+12, 108)
            if spell_walk in (25, 26):
                for top, left in ((124, 77), (138, 92)):
                    for line in range(top, top+5):
                        state += emit(0x4f1f28 + 2*(192*line+left), 10)
                state += emit(0x544d10, 0x480)
                state += emit(0x4b272a, 4) + emit(0x5440e2, 4) + emit(0x4b2672, 1)
            if spell_walk >= 41:
                state += emit(0x5425a8, 4)
            if spell_walk >= 22:
                state += emit(0x5425c1 + 12*9, 42*9)
                state += emit(0x5044a0 + 124, 86*124) + emit(0x5440f8 + 257, 257)
                for slot in (2, 3, 4, 81):
                    base = 0x4ea7a0 + slot*120
                    state += emit(base, 4) + emit(base+12, 108)
            if spell_walk == 14:
                # Capture all 54 event slots used by the area effect.
                state += emit(0x5425c1 + 12*9, 42*9)
            elif 4 <= spell_walk <= 20:
                state += emit(0x5044a0 + 84*124, 124)
                state += emit(0x4ea7a0 + 81*120, 4) + emit(0x4ea7a0 + 81*120 + 12, 108)
            if spell_walk in (3, 21) and order_state == 52:
                for member, slot in ((3, 2), (4, 3), (5, 4), (84, 81)):
                    unit_base = 0x4ea7a0 + slot*120
                    state += emit(0x5044a0 + member*124, 124)
                    state += emit(unit_base, 4) + emit(unit_base+12, 108)
            if spell_walk in (3, 14) or spell_walk >= 21:
                state += emit(0x5044a0 + 93*124, (305-93)*124)
                state += emit(0x4ea7a0, 4) + emit(0x4ea7a0+12, 108)
            if spell_walk:
                # Include the target at slot zero, the second summon and the caster route.
                state += emit(0x5044a0, 124) + emit(0x4ea7a0+85*120, 4) + emit(0x4ea7a0+85*120+12, 108)
                state += emit(0x4f1f28 + 2*(192*140+92), 20)
                state += """
                    xor %eax,%eax
                    mov 0x4ea81c,%esi
                    test %esi,%esi
                    jz 1f
                    mov (%esi),%eax
                1:
                    mov $0xe9,%dx
                    push %eax
                    mov %esp,%esi
                    mov $4,%ecx
                    rep outsb
                    pop %eax
                    mov 0x4ea81c,%esi
                    xor %eax,%eax
                    cmp 0x4ea820,%esi
                    setne %al
                    outb %al,%dx
                """
            state += emit(0x4ea818, 4) + emit(0x5044a0 + 124 * 2, 40)
            state += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
        if case == 59:
            state += emit(0x388fb0, 1)
        if case >= 61:
            if removal:
                # 0x45a956 calls 0x47c264 before 0x43bbe4 clears the car.
                body += poke(0x45a957, 0x386a40-0x45a95b, 4)
                code = probe.assemble("""
                    mov %eax,0x388f60
                    mov %edx,0x388f64
                    mov %ebx,0x388f68
                    push $0x47c264
                    ret
                """)
                body += loaded["startup"]["poke_bytes"](0x386a40, code)
                if removal >= 7:
                    state += "".join(emit(address, size) for address, size in occupant_ranges)
                state += emit(0x545190, 0x480) + emit(0x556410, 0x480)
                for row in range(location[1], location[1]+2):
                    state += emit(0x4f1f28 + 2*(192*row + location[0]), 4)
                state += emit(0x4e9850, 40) + emit(0x388f60, 12)
                state += emit(0x54419d, 4) + emit(0x4b274c, 2)
            # 0x42bf7b calls 0x47c264 with EAX thing, EDX loop and EBX resource.
            body += poke(0x42bf7c, 0x386a00-0x42bf80, 4)
            code = probe.assemble("""
                mov %eax,0x388f80
                mov %edx,0x388f84
                mov %ebx,0x388f88
                push $0x47c264
                ret
            """)
            body += loaded["startup"]["poke_bytes"](0x386a00, code)
            if case >= 65:
                for col, row in ((128,91), (156,174)):
                    for y in (row, row+1):
                        state += emit(0x4f1f28 + 2*(192*y+col), 4)
            state += emit(0x388f80, 12) + emit(0x4ea818+16, 2) + emit(0x4ea818+40, 1)
            state += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
            for col, row in ((14,137), (28,76)):
                for y in (row, row+1):
                    state += emit(0x4f1f28 + 2*(192*y+col), 4)
        if case >= 49:
            # Observe EAX on return from the solver and the vehicle fallback.
            for site, target, stub, addr in ((0x47e131, 0x4433ac, 0x386900, 0x388fc0),
                                              (0x47e28f, 0x47dd50, 0x386940, 0x388fc8)):
                body += poke(site + 1, stub-site-5, 4) + poke(addr, target, 4)
                # Record the packed coordinates before retrying, preserving the returned pointer.
                save = f"mov %eax,{addr+4}"
                if target == 0x47dd50:
                    save += f"; pushfl; test %eax,%eax; jz 1f; push %eax; mov (%eax),%eax; mov %eax,{addr+4}; pop %eax; 1: popfl"
                code = probe.assemble(f"call *{addr}; {save}; ret")
                body += loaded["startup"]["poke_bytes"](stub, code)
                state += emit(addr+4, 4)
            if case >= 57:
                state += emit(0x4ea818+20, 2) + emit(0x4ea818+35, 4) + emit(0x4ea818+84, 4) + emit(0x4ea818+97, 23)
            state += emit(0x612490, 17)
        elif case >= 43:
            state += emit(0x4e9850, 40) + emit(0x57f1a4, 4)
        state += emit(0x388fe0, 26) + emit(0x5e1dc0, 4)
    if 37 <= case <= 39 or command_vehicle:
        state += emit(0x4e9850, 40)
    elif case >= 33:
        # Output each point and its successor, or two zero dwords for a missing point.
        state += f"""
            mov 0x4e982c,%esi
            mov ${6 if case >= 61 else 5 if building else 3 if case >= 40 else 2},%edi
            movw $0xe9,%dx
        1:
            xor %eax,%eax
            test %esi,%esi
            jz 2f
            mov (%esi),%eax
            mov 8(%esi),%esi
        2:
            push %esi
            push %eax
            mov %esp,%esi
            mov $8,%ecx
            rep outsb
            pop %eax
            pop %esi
            dec %edi
            jnz 1b
        """
    times = list(range(19, 35 if case == 16 else 24))
    if case in (17, 19):
        finish = 317 if case == 17 else 217
        times += [24, 25, 26, finish-1, finish, finish+1]
    if case == 22:
        # Event 16 expires at tick 620. The worker consumes it on tick 621.
        times += [619, 620, 621, 624, 625, 916, 917, 918]
    if case >= 23:
        times = list(range(218, 228))
    if queued_route:
        times = list(range(218, 252 if building else 233))
    scatter = order_state == 52 and spell_walk in (3, 21)
    expiry = {57: 944, 60: 5024, 62: 2144, 68: 3104}.get(order_state) if spell_walk == 4 else None
    if order_state == 59 and not spell_walk:
        expiry = 5024
    if expiry:
        times += [expiry-2, expiry-1, expiry, expiry+1, expiry+2, expiry+8, expiry+15, expiry+16, expiry+17]
    if spell_walk == 22 and order_state == 63:
        times += [239, 240, 241, 255, 256, 257, 271, 272, 273, 287, 288, 289, 303, 304, 305, 319, 320, 321]
    if scatter:
        times += [256, 320, 512, 800, *range(1182, 1193)]
    if 14 <= spell_walk <= 20:
        times = [218, 219, 223, 224, 225, 232, 238, 239, 240, 241, 242, 248, 255, 256,
                 271, 272, 287, 288, 300, 302, 303, 304, 305, 306, 310, 319, 320]
    if case == 32:
        times += [238, 239, 240]
    if trace:
        setup, fields, extra_size = trace()
        body += setup
        state += fields
    last = 18
    for end in times:
        if case >= 23 and end == 219:
            if case == 26:
                body += poke(0x4e983d, 40, 1)
            if case >= 28:
                # The worker at (88,144) blocks the south or southwest step.
                x, y = (87 if case == 29 else 88), (144 if case == 31 else 143)
                if case == 30:
                    body += poke(unit+37, 32, 1)
                elif case == 32:
                    body += "mov $3,%eax; mov $0x43a850,%esi; call *%esi;\n"
            routes = [(88, [(x, y)])]
            if command_vehicle:
                # 0x48a684 local command 101. DX subtype, CX zero, stack cell, RET 4.
                body += f"""
                    push ${142*192+90}
                    mov $1,%eax
                    mov ${case-68},%edx
                    mov $101,%ebx
                    xor %ecx,%ecx
                    mov $0x48a684,%esi
                    call *%esi
                """
                routes = []
            elif case >= 57:
                routes = [(88, [(88,143), (88,146)] if case in (58,60) else [(88,145)])]
            elif case >= 54:
                routes = [(88, [(88, 143), (94, 142)])]
            elif case >= 49:
                routes = [(88, [(88, 143), (88, 146)] if case in (50, 52) else
                           [(87, 146)] if case == 53 else [(88, 145)])]
            elif 40 <= case <= 42:
                routes = [(88, {40: [(88, 145)], 41: [(88, 143), (88, 146)], 42: [(87, 146)]}[case])]
            elif building:
                subtype = (19, 20, 21, 18, 6)[(building - 1) // 2]
                body += f"""
                    push $1
                    mov ${subtype},%eax
                    mov $88,%edx
                    mov $146,%ebx
                    xor %ecx,%ecx
                    mov $0x44ba34,%esi
                    call *%esi
                """
                routes = [(88, [(88,146)] if building % 2 else [(88,143), (89,147)])]
            elif case >= 37:
                # A stationary second vehicle can also obstruct the distant goal.
                bx, by = (90, 142) if case < 43 else (87, 145) if case == 44 else (88, 146)
                body += f"""
                    push $0
                    mov $2,%eax
                    mov ${bx},%edx
                    mov ${by},%ebx
                    xor %ecx,%ecx
                    mov $0x43c0ac,%esi
                    call *%esi
                    mov 0x4b4840,%eax
                    mov %eax,{0x5044a0+124*89+10}
                    mov $89,%eax
                    mov $100,%edx
                    mov $0x43f964,%esi
                    call *%esi
                """
                if case >= 43:
                    goal = {43: (88, 146), 44: (87, 145), 45: (87, 145),
                            46: (89, 147), 47: (88, 145), 48: (88, 145)}[case]
                    routes = [(88, [(88, 143), goal] if case == 46 else [goal])]
                else:
                    routes = [(88, [(89, 142)])]
                    if case != 38:
                        routes.append((89, [(89 if case == 37 else 91, 142)]))
            elif case >= 33:
                first = (89, 142) if case == 35 else (88, 143)
                destination = {33: (89, 142), 34: (87, 143), 35: (90, 142), 36: (90, 142)}[case]
                routes = [(88, [first, destination])]
            for car, route in routes:
                for px, py in route:
                    body += f"""
                        mov $12,%eax
                        mov $0x41056c,%esi
                        call *%esi
                        movl ${px | py << 16},(%eax)
                        mov %eax,%edx
                        mov ${car},%eax
                        mov $0x43c838,%esi
                        call *%esi
                    """
                body += f"""
                    mov ${car},%eax
                    mov $0x43fb08,%esi
                    call *%esi
                """
            if 57 <= case <= 67:
                # Order 11 uses the unit record with the same slot index as the vehicle.
                slot = 0x4ea818
                value = 2 if order_state is None else order_state
                body += poke(0x4e9848, 11, 4) + poke(slot+21, value, 1) + poke(slot+105, value, 1)
                body += f"orb $32,{slot+37}\n"
                if case >= 61:
                    body += poke(slot+116, 192*149+88, 4)
                    for row in (145, 146):
                        body += poke(0x605dd0 + 192*row + 86, 0, 4)
                elif case in (59, 60):
                    body += poke(slot+116, 192*(146 if case == 59 else 145)+88, 4)
                    body += poke(0x605dd0 + 192*(145 if case == 59 else 146) + 86, 0, 4)
            elif 54 <= case <= 56:
                # Disconnect the goal and obstruct the class 3 scan at x=90, 91 or 92.
                body += poke(0x605dd0 + 192*142 + 94, 0, 1)
                blocked = 90 + case - 54
                body += f"andb ${255 ^ (0x80 >> (blocked % 8))},{0x57bb90 + 24*142 + blocked//8}\n"
            if case in (47, 48):
                # Class 3, columns 80..95. Case 47 leaves (91,145) open for an exact tie.
                for row in range(142 if case == 47 else 143, 149):
                    body += poke(0x57bb90 + 24*row + 10, 0x1000 if row == 145 and case == 47 else 0, 2)
            if case in (49, 50, 53, 57, 58):
                cx, cy = (87, 146) if case == 53 else (88, 142)
                for row in range(cy-1, cy+3):
                    for col in range(cx-1, cx+3):
                        if cx <= col <= cx+1 and cy <= row <= cy+1:
                            continue
                        cell = 0x4f1f28 + 2*(192*row+col)
                        body += f"andw $2047,{cell}; orw $0xe000,{cell}\n"
                        body += loaded["call"](0x416a28, col | row << 16)
            elif case in (51, 52):
                for row in (145, 146):
                    body += poke(0x605dd0 + 192*row + 86, 0, 4)
        if case in idle_cases:
            for address in (0x388f80, 0x388f84, 0x388f88):
                body += poke(address, 0, 4)
            if removal:
                for address in (0x388f60, 0x388f64, 0x388f68):
                    body += poke(address, 0, 4)
                if end == 221 and removal >= 7:
                    body += place_occupants(removal)
                elif end == 221:
                    body += f"""
                        push $0
                        mov $2,%eax
                        mov ${location[0]},%edx
                        mov ${location[1]},%ebx
                        xor %ecx,%ecx
                        mov $0x43c0ac,%esi
                        call *%esi
                        mov 0x4b4840,%eax
                        mov %eax,0x506fc6
                        mov $89,%eax
                        mov $100,%edx
                        mov $0x43f964,%esi
                        call *%esi
                    """
                if end == 222:
                    if owned:
                        body += poke(0x4e9850+20, 2, 1)
                        body += poke(0x506fbc+24, 1, 1)
                        body += "mov $89,%eax; mov $-1,%edx; xor %ebx,%ebx; mov $0x43b89c,%esi; call *%esi\n"
                    if removal == 3:
                        body += poke(0x506fbc, 5, 1) + poke(0x4e9850+21, 0, 1)
            elif end == 221 and case == 67:
                for col, row in ((14,137), (14,137), (15,138)):
                    body += f"""
                        mov $1,%eax
                        mov ${col},%edx
                        mov ${row},%ebx
                        xor %ecx,%ecx
                        mov $0x426cfc,%esi
                        call *%esi
                        mov ${col},%edx
                        mov ${row},%ebx
                        mov $0x425210,%esi
                        call *%esi
                    """
            if end == 222:
                body += poke(0x506f48, 251 if 2 <= removal <= 6 else idle_cases[case][0], 1)
                if case == 65:
                    body += poke(0x4f1f28 + 2*(137*192+14), 0xe000, 2)
                elif case == 66:
                    body += poke(0x4f1f28 + 2*(137*192+14), 0xf000, 2)
                    body += poke(0x4f1f28 + 2*(91*192+128), 0xe800, 2)
        if end == 224 and spell_walk == 15:
            body += poke(0x4ea7a0 + 81*120 + 16, 47, 2)
        if end == 224 and 17 <= spell_walk <= 20:
            # State 95 uses the low ID. Start the first payment on this tick.
            target_unit = 0x4ea7a0 + 81*120
            body += poke(target_unit+16, (47, 49, 50, 47)[spell_walk-17], 2)
            body += poke(target_unit+21, 95, 1)
            if spell_walk == 20:
                body += poke(0x544124, 4, 4)
            body += "mov $84,%eax; mov $1,%edx; mov $19,%ebx; mov $0x426ef8,%esi; call *%esi\n"
        if end == 224 and 4 <= spell_walk <= 16 and spell_walk != 14:
            body += poke(0x4ea818+2, 84, 2) + poke(0x4ea818+42, 94, 1) + poke(0x4ea818+41, 141, 1)
            if dying_target:
                body += poke(0x4ea7a0 + 81*120 + 21, dying_target, 1)
                body += poke(0x4ea818 + 52, 2*dying_target - 1, 1)
            if spell_walk in (12, 13):
                body += poke(0x5044b8 + 84*124, spell_walk - 10, 1)
            old = spell_walk - 4 if spell_walk < 11 else 0
            if old:
                target = 0x5044a0 + 84*124
                body += poke(target+27, old, 1) + poke(target+38, 7, 1)
                body += f"""
                    mov $2132,%eax
                    mov $80,%edx
                    movzbl {0x4b6550+2*old},%ebx
                    mov $0x426ef8,%esi
                    call *%esi
                """
                if old == 5:
                    body += f"orl $0x80000,{target+20}\n"
                    body += "mov $84,%eax; mov $80,%edx; mov $19,%ebx; mov $0x426ef8,%esi; call *%esi\n"
        if end == 225 and spell_walk == 11:
            # Shorten only the new spell's event. Leave secondary events intact.
            body += f"""
                mov 0x4b3ae4,%ecx
                1: imul $9,%ecx,%eax
                cmpw $2132,0x5425b8(%eax)
                jne 2f
                cmpb ${ {57:23, 60:25, 62:26, 68:27}[order_state] },0x5425bf(%eax)
                jne 2f
                movw $1,0x5425bb(%eax)
                2: loop 1b
            """
        if end == 223 and spell_walk == 25:
            # Keep the existing cell links and vary only the terrain bits.
            for line in range(138, 143):
                for col in range(92, 97):
                    addr = 0x4f1f28 + 2*(192*line+col)
                    body += f"andw $2047,{addr}; orw ${(col-91)*2048},{addr}\n"
        if 34 <= spell_walk <= 40:
            for addr in (0x388810, 0x388814, 0x388818):
                body += poke(addr, 0, 4)
            if end == 219 and order_state == 25:
                body += poke(0x5044a0 + 124*2, (43, 46, 48, 50)[spell_walk-37], 1)
            if end == 223 and order_state != 25:
                body += poke(0x4ea818+39, 2, 1)
                body += "orl $4096,0x4ea83b\n"
                if spell_walk == 35:
                    body += poke(0x4b76b0, 0, 1)
                if spell_walk == 36:
                    body += poke(0x5044b8+124*2, 2, 1)
                for delay in (2, 20):
                    body += f"mov $2,%eax; mov ${delay},%edx; mov $14,%ebx; mov $0x426ef8,%esi; call *%esi\n"
        elif end == 224 and 41 <= spell_walk <= 49:
            target = {45: 7, 47: 88}.get(spell_walk, 84)
            victim = 0x5044a0 + 124*target
            body += poke(0x4ea818+2, target, 2) + poke(0x4ea818+42, 94, 1)
            body += poke(0x4ea818+41, 135 if target == 7 else 141, 1)
            if spell_walk == 49:
                # State 59 replaces the caster's own effect.
                who = 2 if order_state == 59 else target
                body += poke(0x5044a0 + 124*who + 27, 6, 1) + poke(0x5044a0 + 124*who + 38, 3, 1)
                body += f"mov ${who+2048},%eax;mov $60,%edx;mov $27,%ebx;mov $0x426ef8,%esi;call *%esi\n"
            if spell_walk == 42:
                body += poke(victim+24, 2, 1)
            if spell_walk == 47:
                body += poke(0x4b6425, 191, 1)
            if spell_walk == 48:
                body += poke(0x4ea7a0 + 81*120 + 21, 2, 1)
            if spell_walk == 46:
                body += poke(0x4ea818+18, 0, 1)
            if spell_walk in (41, 42, 43, 44):
                effect = (2, 6, 5, 1)[spell_walk-41]
                event = (23, 27, 26, 22)[spell_walk-41]
                body += poke(victim+27, effect, 1) + poke(victim+38, 3, 1)
                body += f"mov $2132,%eax;mov $60,%edx;mov ${event},%ebx;mov $0x426ef8,%esi;call *%esi\n"
                if effect == 5:
                    body += "mov $84,%eax;mov $20,%edx;mov $19,%ebx;mov $0x426ef8,%esi;call *%esi\n"
        elif end == 224 and spell_walk >= 27:
            actor = 0x4ea7a0 + 81*120
            body += poke(0x4ea818+2, 84, 2) + poke(0x4ea818+42, 94, 1) + poke(0x4ea818+41, 141, 1)
            body += poke(0x5044b8 + 84*124, 2, 1)
            if spell_walk >= 50:
                race, research, flags, mana = (
                    (0, 128, 0, 10), (0, 256, 0, 10), (0, 1024, 0, 60),
                    (0, 1408, 0, 9), (0, 0, 22, 100),
                    (1, 32, 0, 15), (1, 64, 0, 35), (1, 64, 0, 14),
                    (2, 64, 0, 25), (2, 0, 16, 60), (2, 0, 32, 40),
                    (2, 0, 16, 59), (2, 256, 0, 60), (2, 0, 8, 25),
                    (2, 0, 32, 40), (2, 0, 32, 100),
                    (3, 0, 0, 10), (3, 128, 0, 25), (3, 128, 0, 9),
                )[spell_walk-50]
                player = 0x5440f8 + 257
                body += poke(0x5044a0 + 84*124, 21+10*race, 1)
                body += poke(player+42, race, 1) + poke(player+65, 1, 1)
                body += poke(player+144, research, 4)
                body += poke(actor+39, flags, 1) + poke(actor+18, mana, 1)
                if spell_walk in (64, 65):
                    candidate = 0x5044a0 + 4*124
                    body += f"""
                        mov $4,%eax
                        movzwl {candidate+4},%edx
                        movzwl {candidate+6},%ebx
                        mov $0x4253ec,%esi
                        call *%esi
                        movb $1,{candidate}
                        orb $128,{candidate+16}
                        mov $4,%eax
                        mov $94,%edx
                        mov $141,%ebx
                        movw %dx,{candidate+4}
                        movw %bx,{candidate+6}
                        mov $0x425210,%esi
                        call *%esi
                    """
                if spell_walk == 62:
                    body += poke(actor+16, 200, 2)
                if spell_walk == 63:
                    body += poke(0x5044b8 + 4*124, 2, 1) + poke(0x4ea7a0 + 3*120 + 16, 1, 2)
            else:
                body += poke(actor+39, (2, 8, 2, 8, 10, 2, 2)[spell_walk-27], 1)
                body += poke(actor+18, 9 if spell_walk == 32 else 100, 1)
            if spell_walk in (29, 30, 33):
                body += poke(0x5044b8 + 4*124, 2, 1)
                if spell_walk == 30:
                    body += poke(0x5044a0 + 4*124, 42, 1)
                else:
                    body += poke(0x4ea7a0 + 3*120 + 16, 10 if spell_walk == 29 else 28, 2)
        elif end == 224 and spell_walk == 26:
            # Distinguish a complete 0x41913c call from drawing the tiles alone.
            body += poke(0x4b272a, 0x00060008, 4)
            caster = 0x5044a0 + 124*2
            body += f"""
                mov $2,%eax
                mov $93,%edx
                mov $140,%ebx
                mov $0x4253ec,%esi
                call *%esi
                mov $2,%eax
                mov $82,%edx
                mov $129,%ebx
                movw %dx,{caster+4}
                movw %bx,{caster+6}
                mov $0x425210,%esi
                call *%esi
            """
            body += poke(0x4ea818+42, 79, 1) + poke(0x4ea818+41, 126, 1)
        elif end == 224 and spell_walk == 25:
            body += poke(0x4ea818+42, 94, 1) + poke(0x4ea818+41, 140, 1)
        elif end == 224 and spell_walk >= 22:
            body += poke(0x4ea818+18, 100, 1)
            body += poke(0x4ea818+42, 94, 1) + poke(0x4ea818+41, 140 if spell_walk == 22 else 141, 1)
            if spell_walk >= 23:
                body += poke(0x4ea818+2, 84, 2)
            if spell_walk == 24:
                body += poke(0x5044a0 + 2*124 + 24, 2, 1)
        elif end == 224 and spell_walk == 21:
            body += poke(0x4ea818+42, 92, 1) + poke(0x4ea818+41, 141, 1)
        elif end == 224 and (spell_walk in (1, 3, 14) or 17 <= spell_walk <= 20):
            body += poke(0x4ea818+42, 100 if spell_walk == 1 else 94, 1) + poke(0x4ea818+41, 140, 1)
        if end == 225 and spell_walk == 47:
            # Keep the original duration word and shorten only the countdown.
            body += poke(0x5425c1 + 5*9 + 3, 2, 2)
        if end == 224 and spell_walk == 2:
            caster = 0x5044a0 + 124*2
            body += f"orb $2,{caster+16}\n" + poke(caster+9, 0, 1)
        # Longer spell replays may make several requests between samples. Match consume_route
        # by resetting both results on each tick of the extended replay.
        reset_solver = ""
        if 49 <= case <= 67:
            reset_solver = poke(0x388fc4, 0xffffffff, 4) + poke(0x388fcc, 0xffffffff, 4)
            if not scatter and not expiry:
                body += reset_solver
                reset_solver = ""
        body += (f"mov ${end-last},%eax\nvehicle{end}:\npush %eax\n" + reset_solver + tick +
                 f"pop %eax\ndec %eax\njnz vehicle{end}\n" + state + page)
        last = end
    raw = present(body, archive, level=level)
    size = 101712 + (385 if case >= 9 else 0) + (12 if case >= 14 else 0)
    if case >= 17:
        size += 155
    if case >= 23:
        size += 12
    if case >= 28:
        size += 3
    if queued_route:
        if case >= 61:
            size += 35 + 3*8 + (16 if case >= 65 else 0)
        if removal:
            if removal >= 7:
                size += sum(n for _, n in occupant_ranges)
            size += 2*0x480 + 8 + 58
        size += 16 if building else 0
        if order_state in range(50, 70):
            size += 108 + (257-44) + 112 + 12 + 0x481
        if 34 <= spell_walk <= 40:
            size += 120
        if spell_walk in (25, 26):
            terrain_offset = size
            size += 100 + 0x480 + 9
        if spell_walk >= 41:
            size += 4
        if spell_walk >= 22:
            spell_things = size + 42*9
            size += 42*9 + 86*124 + 257 + 4*112
        if spell_walk == 14:
            size += 42*9
        elif 4 <= spell_walk <= 20:
            size += 124 + 112
        if spell_walk in (3, 21) and order_state == 52:
            size += 4*(124 + 112)
        if spell_walk in (3, 14) or spell_walk >= 21:
            size += (305-93)*124 + 112
        if spell_walk:
            size += 124 + 112 + 20 + 5
        size += int(case == 59) + 48 * (order_state is not None)
        size += 54 + (58 if case >= 57 else 25 if case >= 49 else 44 if case >= 43 else 0)
    elif case >= 37:
        size += 40
    elif case >= 33:
        size += 16
    if trace:
        record = struct.Struct(f"<{size}s{extra_size}s307200s")
        return list(zip(times, record.iter_unpack(raw[-len(times)*record.size:]), strict=True))
    record = struct.Struct(f"<{size}s307200s")
    rows = []
    for end, (data, pixels) in zip(times, record.iter_unpack(raw[-len(times)*record.size:]), strict=True):
        kinds = [data[10 + 124*i] for i in range(6)]
        if 9 <= case <= 13:
            hp = 44 if case == 12 else 0 if case == 13 else 17 if case == 9 and end >= 20 else 40
            assert struct.unpack_from("<H", data, 101712)[0] == hp
        if queued_route:
            expected = (2000, 88, 0, 89 if 43 <= case <= 48 and end >= 219 else 88)
            if order_state in (50, 58, 65, 69) and end >= 224:
                expected = (2000, 88, 0, 89)
            # The last event 19 survives removal of regeneration by 16 ticks.
            if spell_walk == 4 and order_state == 62 and end >= 2160:
                expected = (1995, 88, 0, 88)
            if spell_walk in (25, 26) and end in (223, 224):
                start = terrain_offset + (50 if spell_walk == 25 else 0)
                terrain = struct.unpack_from("<25H", data, start)
                if end == 223:
                    before_cast = terrain
                else:
                    changes = [(a, b) for a, b in zip(before_cast, terrain) if a != b]
                    assert len(changes) == (17 if spell_walk == 25 else 7)
                    assert all((a & 2047) == (b & 2047) and (b >> 11) < 2 for a, b in changes)
                    x, y, row, col = struct.unpack_from("<HH2xBB", data, terrain_offset + 100 + 0x480)
                    assert (x, y) == (col, row) and (x, y) != (8, 6)
            if ((spell_walk == 22 and order_state == 63) or spell_walk in (59, 62)) and 224 <= end < 320:
                expected = (2000, 88, 0, 276)
            if spell_walk == 21 and end >= 224:
                expected = (2000, 2, 4, 88) if end < 1186 else (2000, 0, 0, 88)
            if spell_walk == 2 and order_state in (58, 69) and end == 232:
                expected = (2000, 88, 0, 90)
            if ((spell_walk == 3 and order_state == 55) or spell_walk in (55, 56)) and 224 <= end <= 230:
                expected = (2000, 88, 0, 89)
            if spell_walk in (3, 14) and order_state == 56 and 224 <= end < 304:
                expected = (2000, 88, 0, 304)
            if 14 <= spell_walk <= 20 and end >= 224:
                count = struct.unpack_from("<I", data, 102152)[0]
                if spell_walk == 14:
                    assert count == (54 if end < 304 else 5), (end, count)
                else:
                    # Unit 81, with its two pointer fields omitted.
                    hp = struct.unpack_from("<H", data, len(data)-533+8)[0]
                    status = data[-533+13]
                    assert count <= 12
                    events = [struct.unpack_from("<HxHxxB", data, 102156+9*i) for i in range(count)]
                    pending = [(who, left) for who, left, kind in events if kind == 19]
                    delay = 16 - (end - 224) % 16
                    if spell_walk in (15, 16):
                        start = 47 if spell_walk == 15 else 50
                        assert hp == min(50, start + (end - 224)//16)
                        assert pending == [(2132, delay)], (end, pending)
                    else:
                        healing = spell_walk == 17 and end < 256
                        assert pending == ([(84, delay)] if healing else []), (end, pending)
                        assert status == (95 if healing else 0), (end, status)
                        assert hp == (47 if spell_walk == 20 else 48 + (end - 224)//16 if healing else 50)
            if 17 <= spell_walk <= 20 and end >= 224:
                payments = min(3, 1 + (end - 224)//16) if spell_walk == 17 else 1
                balance = 4 if spell_walk == 20 else 2000 - 5*payments
                expected = (balance, 88, 0, 88)
            slots = 6 if case >= 61 else 5 if building else 3
            request = struct.unpack_from("<H7I", data, len(data)-8*slots-30)
            if building:
                mode = (building - 1) % 2
                short = subtype == 20
                goal = (88, 88, 142, 89, 149 if short else 150, mode, 10, 0)
                assert request == (goal if end == 219 else (0,)*8)
                distance = 100 if subtype in (18, 19) and end >= 219 else 0
                assert struct.unpack_from("<I", data, len(data)-8*slots-34)[0] == distance
                stop = 250 if short else 249
                assert bool(data[149] & 2) == (219 <= end < stop)
                chain = [(87,142,222), (84,149,237)]
                chain.extend([(86,150,242), (89,149,249)] if short else [(89,150,248)])
                if mode:
                    chain.append((89,147,stop))
                points = [px | py << 16 for px, py, pop in chain if 219 <= end < pop]
            elif case >= 61:
                idle = 63 if 2 <= removal <= 6 else 61 if removal else case
                if removal >= 7:
                    workers = removal in (9, 10)
                    assert data[258] == int(not workers and end == 221)
                    # Extra records begin after the three pass-map flags.
                    records = data[102279:]
                    assert records[1] == (0 if workers and end >= 222 else 2)
                    assert records[125] == (0 if removal == 10 and end >= 222 else 2)
                    owner = 248 + 240 + 14
                    assert records[owner+1] == (255 if removal == 8 and end >= 222 else 0)
                    if workers:
                        lost = removal - 8 if end >= 222 else 0
                        assert struct.unpack_from("<H", records, owner + 0x5c)[0] == 5 - lost
                    if removal == 11 and end >= 221:
                        assert struct.unpack_from("<H", data, 381+59)[0] == (89 if end == 221 else 9)
                    if removal == 12:
                        endpoints = struct.unpack_from("<HH", records, owner+122+0x6d)
                        assert endpoints == ((89,89) if end == 221 else (0,0)), (end, endpoints)
                elif removal:
                    alive = 221 <= end < (224 if owned else 222)
                    assert data[258] == (3 if alive else 0), (removal, end, data[258])
                    assert struct.unpack_from("<H", data, len(data)-245)[0] == (89 if alive else 0)
                    sound = struct.unpack_from("<III", data, len(data)-205)
                    assert sound == ((0x506fbc, 0, 0x800200b6) if removal == 1 and end == 222 else (0,0,0)), sound
                points = idle_vehicle(idle, end, data, request, order_state)
                # 0x459f48 clears builder 3's target when vehicle 88 relocates.
                moved = idle_cases[idle][1]
                detached = moved and end >= moved
                head = 91 if case == 67 and end == 221 else 88
                if removal >= 7:
                    head = 88
                    if removal == 11 and end >= 221:
                        head = 90
                    elif not workers and end == 221:
                        head = 89
                elif removal:
                    head = 89 if alive else 88
                expected = (2000, 0 if detached else 88, 0, head)
            else:
                queued = {40: (88, 145), 41: (88, 146), 42: (87, 146), 44: (88, 147), 45: (86, 146)}
                queued.update({49: (88,145), 50: (88,146), 51: (88,145), 52: (88,146), 53: (87,146)})
                if case >= 57:
                    queued[case] = (88, 146 if case in (58,60) or (case == 59 and end == 220) else 145)
                elif case >= 54:
                    queued[case] = (94, 142)
                requested = (end == 219 or (case in (50, 52, 58, 59) and end == 220) or
                             (54 <= case <= 56 and end == 227))
                mode = int(case in (41, 50, 52, 54, 55, 56, 58, 60) and end == 219)
                if case == 59:
                    assert bool(data[-113] & 2) == (end >= 221), (case, end, data[-113])
                    if end == 220:
                        mode = 2
                source_x = 91 if 54 <= case <= 56 and end == 227 else 88
                if spell_walk == 21 and end == 800:
                    assert request == (3, 88, 139, 88, 136, 0, 7, 0)
                    requested = True
                else:
                    assert request == ((88, source_x, 142, *queued[case], mode, 10, 0)
                                       if requested and case in queued else (0,)*8), (case, end, request)
                if case >= 49:
                    outcome = struct.unpack_from("<II", data, len(data)-(112 if case >= 57 else 79))
                    if case >= 57:
                        pending = end >= 219 and case != 59
                        if order_state is not None:
                            pending = order_state == 3 and 219 <= end < 224
                            if order_state in (0, 3, 4, 107):
                                assert data[-103] == (3 if pending else 4 if order_state == 4 and end >= 219 else 0)
                        assert bool(data[-100] & 32) == pending, (case,end,data[-104:-98])
                        result = (int(case != 59 or end != 219), 0xffffffff)
                        flag_tick = None
                    elif case >= 54:
                        point = (89 + case - 54) | (142 << 16) if end == 219 else 0
                        result = (0, point)
                        flag_tick = 227
                    else:
                        result = (0, 0) if case in (51, 52) else (1, 0xffffffff)
                        flag_tick = 220 if case == 50 else 219
                    assert outcome == (result if requested else (0xffffffff, 0xffffffff)), (case, end, outcome)
                    assert bool(data[151] & 8) == (flag_tick is not None and end >= flag_tick)
                elif 43 <= case <= 48:
                    distance = struct.unpack_from("<I", data, len(data)-58)[0]
                    assert distance == (0 if end == 218 else (223, 223, 141, 141, 300, 424)[case-43])
                # Each tuple records the original waypoint and the tick when it is removed.
                chains = {
                    40: [(89,144,224), (88,145,227)],
                    41: [(89,144,224), (88,146,229), (88,146,230)],
                    42: [(89,144,224), (87,146,229)],
                    43: [(90,145,225)],
                    44: [(89,146,228), (88,147,231)],
                    45: [(87,142,222), (86,146,231)],
                    46: [(90,146,227), (89,147,228)],
                    47: [], 48: [], 49: [], 50: [(88,146,220)], 51: [], 52: [(88,146,220)], 53: [],
                    57: [], 58: [(88,146,220)], 59: [(89,144,225), (88,146,230)],
                    60: [(89,144,224), (88,146,229), (88,146,230)],
                }
                if order_state is not None:
                    first_pop = {3: 224, 67: 229}.get(order_state, 233)
                    chains[60] = [(89,144,first_pop), (88,146,233), (88,146,233)]
                if scatter or expiry or spell_walk >= 22 or 14 <= spell_walk <= 20:
                    chains[60] = [(89,144,5042), (88,146,5042), (88,146,5042)]
                if spell_walk in (12, 13, 28, 32, 53, 57, 60, 61, 68) and end >= 230:
                    chains[60] = [(93,142,233)]
                if 54 <= case <= 56:
                    chains[case] = [(89 + case - 54, 142, 222 + 2*(case-54)), (94,142,227)]
                points = [px | py << 16 for px, py, pop in chains[case] if 219 + (case == 59) <= end < pop]
            data = bytearray(data)
            if spell_walk >= 22:
                # The extra Thing range begins after the 42 additional event slots.
                for member in range(86):
                    for link in (49, 81):
                        offset = spell_things + member*124 + link
                        struct.pack_into("<I", data, offset, bool(struct.unpack_from("<I", data, offset)[0]))
            head, tail = struct.unpack_from("<II", data, 102109+4)
            struct.pack_into("<II", data, 102109+4, bool(head), bool(tail))
            node = head
            for n in range(slots):
                offset = len(data)-8*slots+8*n
                point, link = struct.unpack_from("<II", data, offset)
                assert bool(node) == (n < len(points)) and point == (points[n] if node else 0), (case, end, n, point, points)
                if node and not link:
                    assert node == tail
                struct.pack_into("<I", data, offset+4, bool(link))
                node = link
            assert not node and bool(tail) == bool(points)
            if order_state is not None:
                assert bool(data[149] & 2) == (219 <= end < (230 if spell_walk in (12, 13, 28, 32, 53, 57, 60, 61, 68) else 5042))
            elif case < 61 and not building:
                assert bool(data[149] & 2) == (219 <= end < (228, 231, 230, 226, 232, 232, 228, 219, 219, 220, 221, 220, 221, 220, 228, 228, 228, 220, 221, 233, 231)[case-40])
        elif case >= 37:
            expected = (2000, 88, 0, 88 if end == 218 else 89)
            if command_vehicle and end >= 219:
                subtype = case - 68
                assert struct.unpack_from("<BBHHH", data, 257) == (subtype, 3, 2, 90, 142)
                assert data[265] == data[281] == 0 and data[-19] == 1
                assert struct.unpack_from("<I", data, 267)[0] == (0x800100a8, 0x800100a9, 0x800100ab)[subtype]
            assert bool(data[277] & 1) == (case == 37 and 219 <= end < 225)
            assert bool(data[273] & 2) == ((case == 37 and end == 225) or (case == 39 and 219 <= end < 222))
            advance = int(case == 39 and end >= 219)
            assert struct.unpack_from("<H", data, 137)[0] == 88 + advance
            assert struct.unpack_from("<H", data, 261)[0] == (90 + advance if end >= 219 else 0)
            data = bytearray(data)
            for offset in (102109, len(data)-40):
                head, tail = struct.unpack_from("<II", data, offset+4)
                delayed = case == 37 and offset != 102109 and 219 <= end < 226
                assert head == tail and bool(head) == (delayed or (case == 39 and 219 <= end < 221))
                struct.pack_into("<II", data, offset+4, bool(head), bool(tail))
        elif case >= 33:
            expected = (2000, 88, 0, 88)
            head, tail = struct.unpack_from("<II", data, 102109+4)
            first, link, second, last = struct.unpack_from("<IIII", data, len(data)-16)
            pop, empty = {33: (221, 222), 34: (219, 220), 35: (221, 224), 36: (223, 224)}[case]
            assert bool(head) == (219 <= end < empty) and tail == (link or head)
            assert bool(link) == (219 <= end < pop) and not last
            destination = {33: 89 | 142 << 16, 34: 87 | 143 << 16}.get(case, 90 | 142 << 16)
            assert second == (destination if link else 0)
            assert first == ((89 | 142 << 16) if case == 35 and link else destination if head else 0)
            assert bool(data[149] & 2) == (219 <= end <= empty - (case == 34))
            data = bytearray(data)
            struct.pack_into("<II", data, 102109+4, bool(head), bool(tail))
            struct.pack_into("<I", data, len(data)-12, bool(link))
        elif case >= 28:
            expected = (2000, 88, 0, 88)
            assert struct.unpack_from("<HHBB", data, 137) == (88, 142, 0, 0)
            assert bool(data[149] & 2) == (case == 30 and end == 219)
            assert struct.unpack_from("<II", data, 102109+4) == (0, 0)
            if case == 32:
                assert bool(data[753+16] & 1) == (219 <= end < 239)
                assert data[753+4] == (0 if end == 218 else 2)
            assert data[102109+23] == (0 if end == 218 else 5 if case == 29 else 4)
            goal = (88, 144) if case == 31 and end >= 219 else (0, 0)
            assert struct.unpack_from("<HH", data, 102109+28) == goal
        elif case >= 23:
            expected = (2000, 0 if case == 26 and end >= 221 else 88, 0, 88)
            hit = 223 if case == 24 else 221
            active = case not in (25, 27) and end >= hit
            health = 40 if case == 26 and end >= 219 else 100
            assert data[102109+21] == health - 40*active
            assert data[17] == (min(5, 3+end-hit) if active and end-hit < 3 else int(active or case == 27))
            assert bool(data[149] & 2) == (219 <= end < hit + int(case != 26))
            assert struct.unpack_from("<H", data, 101712)[0] == (77 if case == 24 and active else 100)
            # Compare link presence independently of allocator addresses.
            head, tail = struct.unpack_from("<II", data, 102109+4)
            assert head == tail and bool(head) == (219 <= end < hit)
            data = bytearray(data)
            struct.pack_into("<II", data, 102109+4, bool(head), bool(tail))
        elif case >= 17:
            balance = 5000 if case == 19 else 1500
            if end == 19:
                expected = (balance, 0, action, 87)
            elif case in (18, 21):
                expected = (balance, 0, 0, 87)
                assert data[17] == 0
            else:
                limit = 100 if case == 19 else 150
                expected = (balance - (3000 if case == 19 else 1500), 88,
                            action if end < (917 if case == 22 else 17+2*limit) else 0, 88)
                assert kinds[:2] == [5, 3]
                elapsed = max(0, end - (617 if case == 22 else 17))
                assert data[102109+21] == min(limit, 2*(elapsed//4))
                assert data[17] == (0 if case == 20 else end-18 if end < 24 else 1)
                assert struct.unpack_from("<H", data, 101712)[0] == (100 if case == 20 else 77)
        elif case >= 14:
            action = 76 if case == 16 else 74
            balance = 1500 if end == 19 else 1400 if case == 16 else 800
            if end >= 29:
                balance = 1300
            worker_state = action if end < 21 or case == 16 else 2 if case == 15 else 0
            expected = (balance, 0, worker_state, 87 + int(end >= 21) + int(end >= 33))
            hp = (20 if case == 15 else 100) if end < 21 else (0 if case == 15 else 77)
            assert struct.unpack_from("<H", data, 101712)[0] == hp
            if end >= 21:
                assert kinds[:2] == [5, 5] and data[17] == (end - 19 if end < 25 else 1)
                assert struct.unpack_from("<H", data, 158)[0] == (20 if case == 16 else 3)
            if end >= 33:
                assert kinds[2] == 5 and struct.unpack_from("<HH", data, 261) == (88, 142)
        elif case == 13:
            expected = (1500, 0, 2, 87)
            assert data[17] == (2, 3, 4, 5, 1)[end-19]
        elif end == 19:
            expected = (1500, 0, 12, 86 + len(objects))
            assert kinds[:len(objects)] == [obj[0] for obj in objects]
        elif case == 7:
            expected = (1500, 0, 0, 88)
            assert kinds == [5, 6, 0, 0, 0, 0]
        else:
            house = 87 + len(objects)
            expected = (0, house, 12, house)
            if case == 12:
                assert kinds == [0, 1, 0, 0, 0, 0]
            elif case >= 9:
                assert kinds == [5, 0, 1, 0, 0, 0]
                assert data[17] == (end - 18 if case == 9 else int(case == 11))
            else:
                assert kinds == ([0, 0, 0, 0, 6, 1] if case == 6 else [5, 0, 6, 0, 1, 0])
        assert struct.unpack_from("<IHBH", data) == expected, (case, end, data[:9], expected)
        key = building or removal or (case if order_state is None else order_state + 100*reference_walk)
        rows.append(f"    {{{key}, {end}, 0x{zlib.crc32(data):08x}, 0x{zlib.crc32(pixels):08x}}},")
    return "\n".join(rows) + "\n"


def camera_setup(mission, pointer, side=3):
    level = next(row for row in loaded["startup"]["scenarios"](True) if row[2] == mission)
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](side, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, pointer)
    # The usual Flip stub captures the submitted surface but leaves
    # the front page stale. Swap the page pointers too so cursor erase
    # between keydown and the next timer operates on the visible pixels.
    screen = loaded["FRAME_SCREEN"]
    front, back = screen + 0xe04, screen + 0xc04
    flip = probe.assemble(f"""
        pushal
        incl {loaded["FLIP_COUNT"]}
        mov {back},%esi
        mov {front},%eax
        mov %esi,{front}
        mov %eax,{back}
        mov ${loaded["PRESENTED_PIXELS"]},%edi
        mov $307200,%ecx
        rep movsb
        popal
        xor %eax,%eax
        ret $12
    """)
    body += loaded["startup"]["poke_bytes"](screen + 0xd00, flip)
    return body, archive, level, front


def neutral_frames():
    body, archive, level, _ = camera_setup(23, (156, 132))
    # The loaded-move fixture enters below 0x41f3fa. Install the same
    # palette lookup as a normal game entry before enabling visibility.
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += loaded["timer_tick"]() * 2 + poke(0x5440e5, 36, 1) + poke(0x5440e4, 66, 1)
    thing = 0x5044a0 + 124 * 239
    frame = loaded["timer_tick"]() + emit(thing + 4, 6) + emit(0x5425a8, 4)
    frame += emit(thing + 21, 1) + emit(0x4ea7a0 + 120 * 71 + 37, 1)
    frame += emit(0x4b3ae4, 4) + emit(0x5425b8, 0x1a5e)
    frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
    frame += emit(loaded["PRESENTED_PIXELS"], 307200)
    body += frame + poke(0x4b266d, 1, 1) + poke(0x545190 + 12 * 38, 0, 4)
    body += "mov $6,%eax\nneutral_loop: push %eax\n" + frame + "pop %eax; dec %eax; jnz neutral_loop\n"
    # Turn the stationary entity east for the forward blend loop.
    body += poke(0x4ea7a0 + 120 * 71 + 20, 2, 1) + frame * 2
    # Expire event 8 twice, shortening only the remaining delay on the repeat.
    body += "mov $239,%eax; mov $1,%edx; mov $8,%ebx; mov $0x426ef8,%esi; call *%esi\n"
    body += frame * 2 + poke(0x5425b8 + 9 * 9 + 3, 1, 2) + frame * 2
    raw = present(body, archive, level=level)
    record = struct.Struct("<IHIBBI6750sI307200s")
    assert len(raw) == 13 * record.size
    for pos, anim, count, pending, flags, n, events, rng, pixels in record.iter_unpack(raw):
        print(f"    {{0x{pos:08x}, 0x{anim:04x}, {count}, {pending}, {flags}, {n}, "
              f"0x{zlib.crc32(events[:9*(n+1)]):08x}, 0x{rng:08x}, 0x{zlib.crc32(pixels):08x}}},")


def tile_completion(body, archive, level, detail, key, case):
    # Advance to the last timer before event 29 completes the paid tile.
    tick = loaded["timer_tick"]()
    first = 132 if key in "SR" else 292
    sample = detail + emit(0x544124, 4) + emit(0x4b26d0, 2) + emit(0x4da378, 368)
    sample += emit(0x4b271c, 12) + emit(0x5044a0 + 124*87, 28) + emit(0x4f1f28 + 2*(192*133+91), 2)
    crc, output = loaded["install_crc"]()
    sample += f"mov $-1,%eax;mov ${loaded['PRESENTED_PIXELS']},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
    body += f"mov ${first-2},%eax;7:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 7b\n" + sample
    seated = 22 <= case <= 25
    if seated:
        # Set the seated bit and both flags cleared before local dispatch.
        worker, unit = 0x5044a0 + 124*3, 0x4ea7a0 + 120*2
        body += f"orb $0x30,{worker+18};orb $0x80,{unit+37};\n"
    else:
        # 0x424299 reads slot 2049 after the loop exhausts slots 1..2048.
        # Leave every existing thing and the active list untouched.
        body += """
            mov $0x50451d,%edi
            mov $2049,%ecx
        1:  cmpb $0,(%edi)
            jne 2f
            movb $5,(%edi)
        2:  add $124,%edi
            loop 1b
        """
        if case == 13:
            body += poke(0x4ea7a0 + 120*2 + 21, 74, 1)
    body += (tick + sample)*11
    record = struct.Struct("<480sI")
    data = present(body, archive, level=level)[-record.size*12:]
    rows = []
    for at, (state, pixels) in enumerate(record.iter_unpack(data), first-1):
        if at == first and seated:
            assert state[14] & 0x30 == 0x20 and not state[41] & 0x80
            assert state[25] == 0
            assert struct.unpack_from("<BB2xHH", state, 450) == (" SORP".index(key), 5, 91, 133)
        elif at == first:
            assert state[70:98] == b"Could not create more units."
            assert state[25] == (77 if key == "P" else 0), (case, state[25])
        rows.append(f"    {{{case}, {at}, 0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    return "\n".join(rows) + "\n"


def mixed_tiles(body, archive, level, detail, key, case):
    # The worker has paid for (91,133) at tick 50.
    tick = loaded["timer_tick"]()
    body += "mov $49,%eax; 7:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
    sprites = (0, 0x800100b7, 0x800100b6, 0x80010108, 0x80010109)
    sites = [(92,133), (91,134), (91,132)]
    occupied = case >= 14
    if occupied:
        neighbors = [(2,1,3), (1,2,4), (4,3,3), (3,4,4),
                     (2,1,4), (1,2,3), (4,3,4), (3,4,3)][case - 14]
    else:
        neighbors = [(2,1,2), (1,2,1), (4,3,1), (3,4,2), (4,4), (3,3), (4,3,2), (3,4,1)][case - 1]
    for i, sub in enumerate(neighbors):
        x,y = sites[i]
        t = 0x5044a0 + 124 * (87+i)
        body += f"mov ${sub},%eax; mov $5,%edx; mov ${60 if sub <= 2 else 0},%ebx; mov $0x426b34,%esi; call *%esi;\n"
        body += poke(t+4, x | y << 16, 4) + poke(t+10, sprites[sub], 4) + poke(t+24, 1, 1)
        body += f"mov ${87+i},%eax; mov ${x},%edx; mov ${y},%ebx; mov $0x425210,%esi; call *%esi;\n"
    crc, output = loaded["install_crc"]()
    sample = detail + emit(0x544124,4)
    for i in range(5):
        sample += emit(0x5044a0 + 124*(87+i),28)
    for x,y in sites + [(91,133),(91,131)]:
        sample += emit(0x4f1f28 + 2*(192*y+x),2)
    sample += f"mov $-1,%eax;mov ${loaded['PRESENTED_PIXELS']},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
    if occupied:
        end = {"S": 240, "O": 560, "R": 160, "P": 310}[key]
    else:
        end = (160, 310, 160, 560, 240, 560, 240, 310)[case - 1]
    body += f"mov ${end-50},%eax; 7:push %eax;\n" + tick + sample + "pop %eax;dec %eax;jnz 7b\n"
    record = struct.Struct("<218sI")
    data = present(body, archive, level=level)[-record.size*(end-50):]
    rows = []
    first = 132 if key in "SR" else 292
    second = {4: 536, 5: 216, 6: 536, 7: 220}.get(case)
    for at, (state, pixels) in enumerate(record.iter_unpack(data), 51):
        if occupied:
            if at == first:
                assert state[25] == {"S":75, "O":76, "R":78, "P":77}[key]
            if at == end:
                if key in "SO":
                    assert struct.unpack_from("<HH", state, 184) == (91, 132)
                    assert struct.unpack_from("<H", state, 194)[0] == 89
                else:
                    assert state[25] == 0 and state[181] == 0
        elif at >= first:
            assert (state[76], state[104]) == ((0, 6) if key in "SO" else (4, 2))
            center = 68 + 28 * len(neighbors)
            assert state[center + 8] == (7 if key in "SO" else 0)
            assert (state[25] == 0) == (second is None)
        if second and at >= second:
            north = center + 28
            assert struct.unpack_from("<HHB", state, north + 4) == (91, 132, 5)
            assert struct.unpack_from("<H", state, north + 14)[0] == (89 if case in (4, 7) else 0)
        rows.append(f"    {{{case}, {at}, 0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    return "\n".join(rows) + "\n"


def construction_preview(site=None, progress=None, arrival=None, extra=None, tiles=False, mixed=0, shore=0, order_state=None, removal=0, building=0, cancel=False, trace=None, spell_walk=0):
    mission = 23 if shore == 4 else 22
    worker_id, pointer = (2, (156, 132)) if mission == 23 else (3, (228, 300))
    body, archive, level, front = camera_setup(mission, pointer)
    tick = loaded["timer_tick"]()
    mouse = loaded["click_message"]
    observe = (emit(0x4b60ec, 36) + emit(0x4b6156, 2) + emit(0x4b6168, 12) +
               emit(0x4b2748, 4) + emit(0x544070, 4) + emit(0x4b6174, 24) +
               emit(0x4c2db0, 16) + emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x4b33c8, 4))
    # Level 23 has four neutral type 8 entities outside both camera views.
    if mission == 23:
        observe += emit(0x542530, 4)
        observe += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
        for entity, slot in ((38, 37), (238, 70), (239, 71), (240, 72)):
            t, u = 0x5044a0 + 124 * entity, 0x4ea7a0 + 120 * slot
            observe += emit(t + 4, 6) + emit(t + 16, 1) + emit(u + 20, 2) + emit(u + 37, 1) + emit(u + 84, 4)
    frame = observe + emit(loaded["PRESENTED_PIXELS"], 640*480)
    builder = pointer[0] | (pointer[1] << 16)
    body += tick*2 + mouse(0x201, 1, builder) + mouse(0x202, 0, builder) + frame
    if extra in ("K", "G", "U", "P"):
        body += poke(0x5044a0 + 124 * worker_id, 44, 1)
        if extra in ("G", "U"):
            body += poke(0x5440f8 + 44, 10000, 4) + poke(0x5440f8 + 63, 1, 1)
            body += poke(0x5440f8 + 144, 48, 1)
    for key in "BC":
        # C is enabled with the prepared balance. Use an unbound key for that delay.
        key = "Z" if key == "C" and extra in ("G", "U") else key
        body += mouse(0x100, ord(key), 1) + tick + frame
    if extra:
        body += mouse(0x100, ord(extra), 1) + observe
        body += f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
        if shore:
            # The default viewport has no valid mode 8 footprint.
            cx, cy, col, row = [(82, 148, 94, 164), (64, 154, 81, 170), (64, 154, 69, 162),
                                (74, 36, 85, 45)][shore - 1]
            body += poke(0x5440e4, cy, 1) + poke(0x5440e5, cx, 1)
            points = ((24 * (col - cx) + 12, 24 * (row - cy) + 12),) * 3
        else:
            points = ((228, 300), (156, 348), (228, 84))
        for x, y in points:
            body += mouse(0x200, 0, x | (y << 16)) + tick + frame
        # Compare press, release and the first simulation tick independently.
        worker, unit = 0x5044a0 + 124 * worker_id, 0x4ea7a0 + 120 * 2
        detail = (emit(worker + 4, 24) + emit(unit + 20, 22) + emit(unit + 84, 4) +
                  emit(unit + 97, 4) + emit(0x5424b8, 4) + emit(0x4b33b8, 4) +
                  emit(0x4b2659, 1) + emit(0x4c2d57, 1))
        point = x | (y << 16)
        for event in (mouse(0x201, 1, point), mouse(0x202, 0, point), tick):
            body += event + observe + detail
            body += f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
        if 9 <= mixed <= 13 or 22 <= mixed <= 25:
            return tile_completion(body, archive, level, detail, extra, mixed)
        if mixed:
            return mixed_tiles(body, archive, level, detail, extra, mixed)
        if tiles:
            # Sample arrival, payment, event 29, creation and the next paid order.
            end = 292 if extra == "P" else 132
            times = [4, 40, 46, 48, 49, 50, 51, 80, end - 2, end - 1, *range(end, end + 11)]
            if shore:
                times = [4, 40, 77, 113, 119, 125, *range(128, 136), 140, 150, 160, 180, 200]
            else:
                placed = {"S": (132, 224, 316, 408, 500, 592),
                          "R": (132, 220, 308, 396, 484, 572), "P": (292, 540)}[extra]
                paid = {"S": (50, 141, 233, 325, 417, 509, 601),
                        "R": (50, 140, 226, 314, 402, 490, 578), "P": (50, 298, 544)}[extra]
                for at, payment in zip(placed[1:], paid[2:]):
                    times.extend((at - 1, at, at + 1, payment - 1, payment, payment + 1))
            cell = 192 * 164 + 94 if shore else 192 * 133 + 91
            count = 1 if shore else len(placed)
            sample = detail + emit(0x544124, 4)
            for index in range(count):
                sample += emit(0x5044a0 + 124 * (87 + index), 28) + emit(0x4f1f28 + 2 * (cell - 192 * index), 2)
            sample += emit(loaded["PRESENTED_PIXELS"], 307200)
            previous = 1
            for at in times:
                body += (f"mov ${at - previous},%eax\ntile{at}:\npush %eax\n" + tick +
                         f"pop %eax\ndec %eax\njnz tile{at}\n" + sample)
                previous = at
            record = struct.Struct(f"<{68 + 30 * count}s307200s")
            raw = present(body, archive, level=level)[-record.size * len(times):]
            rows = []
            for at, (data, pixels) in zip(times, record.iter_unpack(raw)):
                if shore:
                    assert struct.unpack_from("<I", data, 64)[0] == (10000 if at < 130 else 8250)
                    if at >= 130:
                        assert data[68:70] == bytes((1, 3))
                else:
                    cost = 75 if extra == "P" else 50
                    assert struct.unpack_from("<I", data, 64)[0] == 1500 - cost * sum(at >= t for t in paid)
                    for index, created in enumerate(placed):
                        if at >= created:
                            off = 68 + 30 * index
                            assert data[off:off + 2] == bytes(({"S": 1, "R": 3, "P": 4}[extra], 5))
                            assert struct.unpack_from("<HH", data, off + 4) == (91, 133 - index)
                rows.append(f"    {{'{extra}', {at}, 0x{zlib.crc32(data):08x}, 0x{zlib.crc32(pixels):08x}}},")
            return "\n".join(rows) + "\n"
        raw = present(body, archive, level=level)
        size = 170 if mission == 23 else 106
        split = 7 * (size + 307200)
        records = list(struct.iter_unpack(f"<{size}s307200s", raw[:split]))
        records.extend(struct.iter_unpack(f"<{size + 64}s307200s", raw[split:]))
        assert len(records) == 10
        rows = []
        expected = {"S": (75, 10), "O": (76, 10), "R": (78, 11),
                    "K": (70, 7), "G": (71, 8), "U": (72, 7), "P": (77, 11)}
        if mission == 23:
            released = records[8][0][64:]
            assert struct.unpack_from("<H", released, 127)[0] == 192 * 45 + 85
            assert released[131] == 71 and struct.unpack_from("<HH", released, 152) == (85, 47)
        for stage, (state, pixels) in enumerate(records):
            if stage == 0 and mission == 22:
                continue  # shared preview_refs selection
            if 3 <= stage < 6:
                assert struct.unpack_from("<HH", state) == expected[extra]
            rows.append(f"    {{0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
        return "\n".join(rows) + "\n"
    # I hides the cursor immediately, before the next Flip.
    body += mouse(0x100, ord("I"), 1) + observe
    body += f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
    if site is not None:
        x, y, color, target = site
        pos = x | (y << 16)
        # Thing 3 points to unit 2. Inspect the release separately from
        # the next simulation tick, which already changes unit +20.
        thing, unit = 0x5044a0 + 124*3, 0x4ea7a0 + 120*2
        sample = (emit(0x4b60ec, 4) + emit(0x4b2748, 4) + emit(0x544072, 2) +
                  emit(thing + 2, 2) + emit(unit + 21, 1) + emit(unit + 40, 1) +
                  emit(unit + 84, 4))
        sample += (observe + emit(0x4b2659, 1) + emit(0x4c2d57, 1) +
                   emit(0x5424b8, 4) + emit(0x4b33b8, 4) + emit(thing + 4, 24) +
                   emit(unit + 20, 22) + emit(unit + 97, 4) + emit(unit + 2, 2) +
                   emit(0x544124, 8) + emit(0x5044a0 + 124*87, 25))
        sample += f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
        body += mouse(0x200, 0, pos) + tick*2 + sample
        body += mouse(0x201, 1, pos) + sample
        if cancel:
            body += pending_order(thing, unit, 11)
        body += mouse(0x202, 0, pos) + sample + tick + sample
        if arrival in foundation_objects:
            return foundation_case(body, archive, level, front, tick, thing, unit, arrival, order_state, removal, building, trace, spell_walk)
        if arrival is not None:
            # Change the world after the builder has reached the center
            # but before the arrival handler runs on tick 20.
            body += "mov $18,%eax\nwalk_in:\npush %eax\n" + tick + "pop %eax\ndec %eax\njnz walk_in\n"
            if arrival in (0, 5):
                body += poke(0x544124, 1499, 4)
                if arrival == 5:
                    for slot in range(4):
                        body += loaded["startup"]["poke_bytes"](0x4da378 + slot*90, bytes([65+slot, 0]))
                        body += poke(0x4da4e8 + 2*slot, slot+1, 2)
            elif arrival == 3:
                body += poke(0x4f1f28 + 2*(192*141+86), 0xe800, 2)
            else:
                body += f"""
                    push ${2 if arrival == 2 else 1}
                    mov ${20 if arrival == 4 else 19},%eax
                    mov $86,%edx
                    mov $142,%ebx
                    xor %ecx,%ecx
                    mov $0x44ba34,%esi
                    call *%esi
                """
            observed = (emit(0x544124, 4) + emit(unit+2, 2) + emit(unit+21, 1) +
                        emit(0x4da4e8, 8) + emit(0x4da378, 360) + emit(thing+4, 24) +
                        emit(unit+20, 22) + emit(0x5044a0 + 124*87, 25) +
                        emit(0x503f28 + 7*3, 7) + emit(0x556980, 4))
            ends = [20, 21, 22, 23, 24, 25, 26, 27]
            if arrival in (0, 5):
                ends += [178, 179, 180, 181]
            last = 19
            for end in ends:
                body += (f"mov ${end-last},%eax\narrival{end}:\npush %eax\n" + tick +
                         f"pop %eax\ndec %eax\njnz arrival{end}\n" + observed +
                         f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n")
                last = end
            raw = present(body, archive, level=level)
            record = struct.Struct("<457s307200s")
            rows = []
            for end, (state, pixels) in zip(ends, record.iter_unpack(raw[-len(ends)*record.size:]), strict=True):
                expected = (1499, 0, 0) if arrival in (0, 5) else (1500, 87, 12) if arrival == 1 else (1500, 0, 0)
                assert struct.unpack_from("<IHB", state) == expected, (arrival, end, state[:15])
                if arrival == 0:
                    assert struct.unpack_from("<H", state, 7)[0] == max(0, 179-end)
                rows.append(f"    {{{arrival}, {end}, 0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
            return "\n".join(rows) + "\n"
        extra = 56 if color == 15 else 20 if color == 77 else 0
        if extra:
            body += (f"mov ${extra},%eax\nroute_tick:\npush %eax\n" + tick + sample +
                     "pop %eax\ndec %eax\njnz route_tick\n")
        # For the visible site follow event 5 through completion. Record
        # each simulation tick and the displayed page at the boundaries.
        checkpoints = (860, 861, 862, 865, 1146, 1147, 1148, 1600, 2353, 2356, 2357, 2358, 2360)
        if progress is not None:
            state = (emit(0x503f28 + 7*3, 7) + emit(0x5568a0, 4) + emit(thing + 4, 24) +
                     emit(unit + 2, 2) + emit(unit + 20, 22) + emit(unit + 97, 4) +
                     emit(0x5044a0 + 124*87, 25) + emit(0x544124, 8) + emit(0x544134, 6) +
                     emit(0x5441e1, 4) + emit(0x4b264c, 1))
            last = extra + 1
            for end in checkpoints:
                body += (f"mov ${end-last},%eax\nwork{end}:\npush %eax\n" + tick + state +
                         f"pop %eax\ndec %eax\njnz work{end}\n")
                body += f"mov {front},%esi\nmov $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
                last = end
        raw = present(body, archive, level=level)
        if progress is not None:
            last = extra + 1
            size = (checkpoints[-1] - last)*107 + len(checkpoints)*307200
            raw, work = raw[:-size], raw[-size:]
            for end in checkpoints:
                n = (end-last)*107
                block, pixels, work = work[:n], work[n:n+307200], work[n+307200:]
                for index in range(end-last):
                    timer = last + index + 1
                    hp = struct.unpack_from("<H", block, 107*index + 2)[0]
                    assert hp == min(750, max(0, (timer-857)//4)*2), (timer, hp)
                    assert block[107*index + 38] == (12 if timer < 2357 else 0)
                progress.append(f"    {{{end}, 0x{zlib.crc32(block):08x}, 0x{zlib.crc32(pixels):08x}}},")
                last = end
        record = struct.Struct("<HHIHHBBHH")
        stride = record.size + 201 + 307200
        samples = [raw[i:i + stride] for i in range(len(raw) - (4 + extra)*stride, len(raw), stride)]
        before, down, up, after = map(record.unpack_from, samples[:4])
        assert before[:5] == (12, 6, 1, color, 2) and down == before, (site, before, down)
        order = (12, 12, *target) if target else before[5:]
        expected = (0 if target else 12, 1, 0, color, 2, *order)
        assert up == after == expected, (site, up, after, expected)
        if extra:
            assert [struct.unpack_from("<H", row, 184)[0] for row in samples] == [0]*(extra+2) + [87, 87]
        return "".join(f"    {{0x{zlib.crc32(row[:-307200]):08x}, 0x{zlib.crc32(row[-307200:]):08x}}},\n"
                       for row in samples)

    for x, y in [(228, 84), (239, 95), (228, 300), (156, 348), (156, 348),
                 (468, 108), (468, 108), (228, 36), (228, 36)]:
        body += mouse(0x200, 0, x | (y << 16)) + tick + frame
    body += mouse(0x204, 2, 228 | (36 << 16)) + tick + frame
    body += mouse(0x205, 0, 228 | (36 << 16)) + tick + frame
    raw = present(body, archive, level=level)
    rows = []
    for state, pixels in struct.iter_unpack("<106s307200s", raw):
        rows.append(f"    {{0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
    assert len(rows) == 15
    return "\n".join(rows) + "\n"


def generated_row():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + loaded["call"](0x44e7cc)
    body += "movl %eax,0x388600\n" + emit(0x388600, 4) + emit(0x4b60f4, 14) + emit(0x4b6168, 2)
    body += poke(0x4b60ee, 2, 2)
    for x in (300, 324, 348, 372, 396):
        body += menu["pointer"](0x200, (x, 240)) + loaded["timer_tick"]()
        body += emit(0x4b60fa, 2) + emit(0x4b271c, 4) + emit(loaded["PRESENTED_PIXELS"], 640*480)
    raw = present(body, archive)
    assert struct.unpack_from("<IHI5H", raw) == (1, 0, 0x200143, 0, 5, 0, 0, 1)
    observed = [(slot, hint, zlib.crc32(pixels)) for slot, hint, pixels in
                struct.iter_unpack("<HI307200s", raw[20:])]
    assert observed == [(0, 0x80000002, 0xe4b3d1f9), (1, 0x80000003, 0x19b95091),
                        (2, 0x80000008, 0xee805ef9), (3, 0x8000000a, 0x849d48df),
                        (4, 0x80000017, 0x68545772)]
    print("PASS WW.EXE level 1 first unit, generated command mask and five buttons")


def overlay():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b60ee, 2, 2) + poke(0x4b2640, 1, 2)
    for i, (group, mask) in enumerate(((0, 0x40005), (1, 0x15))):
        base = 0x4b60f4 + 14*i
        body += poke(base, group, 2) + poke(base+2, mask, 4) + poke(base+6, 0, 2) + poke(base+8, 3, 2)
    # Camera column, active row, row count, pointer x. The first button
    # starts at x=288 for column 13 and x=264 for column 12.
    cases = [(13, 0, 1, x) for x in (290, 320, 312, 345, 410, 270)]
    cases += [(13, 1, 2, x) for x in (260, 290, 315, 390)]
    cases += [(12, 0, 1, x) for x in (280, 250, 240, 230, 160, 300)]
    cases += [(12, 1, 2, x) for x in (300, 280, 260, 230)]
    observe = (emit(0x4b60fa, 2) + emit(0x4b6108, 2) + emit(0x4b616a, 10) +
               emit(0x4b271c, 12) + emit(0x4b264c, 1) + emit(0x544016, 90) +
               emit(loaded["PRESENTED_PIXELS"], 640*480))
    for tick, (col, active, count, x) in enumerate(cases, 1):
        if tick == 14:
            body += loaded["startup"]["poke_bytes"](0x4ea7cb + 120, b"Arin\0")
        body += poke(0x5440e5, col, 1) + poke(0x4b6156, active, 2) + poke(0x4b6168, count, 2)
        body += menu["pointer"](0x200, (x, 240)) + loaded["timer_tick"]() + observe
    raw = present(body, archive)
    record = struct.Struct("<7HIHHIB90s307200s")
    rows = []
    for case, (*fields, text, pixels) in zip(cases, record.iter_unpack(raw), strict=True):
        values = (*case, *fields, zlib.crc32(text), zlib.crc32(pixels))
        rows.append("    {" + ", ".join(map(hex, values)) + "},")
    return "\n".join(rows) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--generate", type=Path)
    parser.add_argument("--neutral", action="store_true")
    args = parser.parse_args()
    if args.neutral:
        neutral_frames()
        raise SystemExit
    selection_rows()
    variant_rows()
    command_keys()
    clicked_command()
    box_selection()
    ground_clicks()
    ground_clicks(cancel=True)
    group_retry_calls()
    group = group_orders()
    generated_row()
    data = (f"// Generated by checks/ww1/check-command-overlay.py\nconstexpr unsigned price_crc = {prices():#x};\n"
            "constexpr unsigned rows[][18] = {\n" + overlay() + "};\n")
    data += "constexpr unsigned group_refs[][4] = {\n" + group + "};\n"
    data += "constexpr unsigned formation_refs[][4] = {\n" + group_orders(control=True) + "};\n"
    data += "constexpr unsigned slot_refs[][2] = {\n" + control_groups() + "};\n"
    data += "constexpr unsigned extra_refs[][2] = {\n"
    for key in "SORKGUP":
        data += construction_preview(extra=key)
    for shore in (1, 2, 3):
        data += construction_preview(extra="G", shore=shore)
    data += "};\n"
    data += "constexpr unsigned shore23_refs[][2] = {\n" + construction_preview(extra="G", shore=4) + "};\n"
    data += "constexpr unsigned tile_refs[][4] = {\n"
    for key in "SRP":
        data += construction_preview(extra=key, tiles=True)
    data += construction_preview(extra="G", tiles=True, shore=1)
    data += "};\n"
    data += "constexpr unsigned preview_refs[][2] = {\n" + construction_preview() + "};\n"
    data += "constexpr unsigned placement_refs[][2] = {\n"
    progress = []
    for site in [(228, 300, 10, None), (228, 84, 15, (91, 133)), (156, 348, 77, (88, 144))]:
        placement = construction_preview(site, progress if site[2] == 77 else None)
        if site[2] == 77:
            assert construction_preview(site, cancel=True) == placement
        data += placement
    data += "};\nconstexpr unsigned construction_refs[][3] = {\n" + "\n".join(progress) + "\n};\n"
    data += "constexpr unsigned arrival_refs[][4] = {\n"
    for case in range(71):
        data += construction_preview((156, 348, 77, (88, 144)), arrival=case)
    data += "};\n"
    data += "constexpr unsigned message_key_refs[][3] = {\n" + message_keys() + "};\n"
    print("PASS WW.EXE level 22 blocked, fogged and valid construction clicks")
    if args.generate:
        args.generate.write_text(data)
    else:
        assert data == (here.parents[1] / "source/ww1/core/command_overlay_refs.inc").read_text()
    print("PASS WW.EXE level 1 command overlay, 20 presentations and 285 prices")
