#!/usr/bin/env python3
"""Compare 0x457f40 hit maps and the level 1 status strip at Flip."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
campaign = runpy.run_path(str(here / "check-campaign-openings.py"))
menu = runpy.run_path(str(here / "check-menu.py"))
loaded, probe, emit = (campaign[k] for k in ("loaded", "probe", "emit"))
poke = campaign["dispatch"]["poke"]
scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == 1)


def mode_two():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    body += poke(0x4b60ee, 2, 2) + menu["pointer"](0x200, (80, 80))
    observe = (emit(0x542530, 4) + emit(0x4b2640, 2) + emit(0x4b60ee, 2) +
               emit(0x4c2c2d, 4) + emit(0x4c2d65, 1) + emit(0x5440d9, 1) +
               emit(loaded["PRESENTED_PIXELS"], 640*480))
    body += (loaded["timer_tick"]() + observe) * 2
    raw = loaded["original"](0, render="sequence", variable_pitch=True, scenario=scenario,
                             ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
                             after_presentation=body, extra_modules=(archive,), timeout=60,
                             extra_stubs={"DefWindowProcA": "xor %eax,%eax\nret $16"})
    frames = list(struct.iter_unpack("<IHHIBB307200s", raw))
    assert len(frames) == 2
    for tick, (*fields, frame) in enumerate(frames, 1):
        assert fields == [tick, 0, 2, 0x800100b9, 0, tick] and zlib.crc32(frame) == 0x72b3bd7a

    # 0x44c9b4, no arguments, AX result and unchanged list head.
    head, first, second = 0x4b2640, 0x5044a0 + 124, 0x5044a0 + 248
    setup = poke(first + 69, 2, 2) + poke(second + 69, 0, 2)
    cases = ((0, 1, 0, 0), (1, 1, 0, 0), (1, 4, 0, 0), (1, 4, 0, 4), (1, 4, 4, 4))
    for start, owner, f1, f2 in cases:
        setup += poke(head, start, 2) + poke(first + 24, owner, 1)
        setup += poke(first + 16, f1, 1) + poke(second + 16, f2, 1)
        setup += loaded["call"](0x44c9b4) + "movw %ax,0x388600\n" + emit(0x388600, 2) + emit(head, 2)
    result = loaded["original"](0, scenario=scenario, ground_click=False, after_click=setup)
    assert list(struct.iter_unpack("<HH", result[:20])) == [(0, 0), (1, 1), (0, 1), (2, 1), (1, 1)]
    print("PASS WW.EXE mode 2 cursor frames and command member lookup")


def hover():
    archive = probe.app / "Data" / "RES.000"
    body = campaign["opening_layers"](0, archive.read_bytes(), menu) + menu["bind_archive_module"](2, 0)
    points = [(320, 240), (531, 5), (531, 5), (627, 21), (628, 21), (320, 240),
              (531, 27), (589, 26), (530, 103), (547, 113), (531, 136), (530, 235),
              (586, 236), (531, 281), (531, 302), (594, 302), (594, 340), (531, 378),
              (531, 388), (594, 430), (320, 240)]
    record = struct.Struct("<IHHIBBI90s17280s")
    status = (emit(0x4b271c, 12) + emit(0x4b264c, 1) + emit(0x4b33fb, 1) +
              emit(0x556980, 4) + emit(0x544016, 90) + emit(loaded["PRESENTED_PIXELS"] + 453*640, 27*640))
    for pt in points:
        body += menu["pointer"](0x200, pt) + loaded["timer_tick"]() + status
    # A finite inline message suppresses hover until the second draw clears it.
    body += loaded["startup"]["poke_bytes"](0x544016, b"Ready\0")
    body += poke(0x4b2720, 2, 2) + poke(0x4b2724, 0, 4) + poke(0x4b264c, 0xf8, 1)
    for _ in range(3):
        points.append((531, 5))
        body += menu["pointer"](0x200, points[-1]) + loaded["timer_tick"]() + status
    raw = loaded["original"](0, render="sequence", variable_pitch=True, scenario=scenario,
                             ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
                             after_presentation=body, extra_modules=(archive,), timeout=60,
                             extra_stubs={"DefWindowProcA": "xor %eax,%eax\nret $16"})
    rows = []
    for i, (x, y) in enumerate(points):
        hint, duration, _, enabled, dirty, pending, pen, text, pixels = record.unpack_from(raw, i*record.size)
        values = (x, y, hint, duration, enabled, dirty, pending, pen, zlib.crc32(text), zlib.crc32(pixels))
        rows.append("    {" + ", ".join(map(hex, values)) + "},")
    return rows


def hit_grid():
    t, u = 0x5044a0 + 124, 0x4ea7a0 + 120
    setup = poke(t + 1, 2, 1) + poke(t + 2, 1, 2) + poke(t + 124, 5, 1) + poke(t + 248, 12, 1)
    for index in range(6):
        setup += poke(0x4b274c, int(index != 0), 2) + poke(t, 12 + 10*((index-1) % 4), 1)
        setup += poke(u + 22, 0x30002 if index == 5 else 0, 4)
        setup += f"""
            xor %ebx,%ebx
            mov $0x390000,%edi
        row{index}:
            mov $517,%ecx
        col{index}:
            mov %cx,0x4c2c25
            mov %bx,0x4c2c27
            movl $0,0x4b271c
            mov $0x457f40,%eax
            call *%eax
            mov 0x4b271c,%eax
            stosl
            inc %ecx
            cmp $640,%ecx
            jb col{index}
            inc %ebx
            cmp $480,%ebx
            jb row{index}
            {emit(0x390000,123*480*4)}
        """
    raw = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                             after_click=setup, timeout=60)
    size = 123 * 480 * 4
    return [zlib.crc32(raw[i*size:(i+1)*size]) for i in range(6)]


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("--generate", type=Path)
    options = args.parse_args()
    mode_two()
    rows = hover()
    maps = hit_grid()
    data = ("// Generated by checks/ww1/check-panel-hints.py\nconstexpr unsigned hover[][10] = {\n" +
            "\n".join(rows) + "\n};\nconstexpr unsigned grid[] = {" + ", ".join(map(hex, maps)) + "};\n")
    if options.generate:
        options.generate.write_text(data)
    else:
        assert data == (here.parents[1] / "source/ww1/core/panel_hint_refs.inc").read_text()
    print("PASS WW.EXE panel hints, 24 timer presentations and six hit maps")
