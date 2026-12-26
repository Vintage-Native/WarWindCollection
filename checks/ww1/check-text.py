#!/usr/bin/env python3
"""Differential check of the bitmap text routines 0x43fcfc-0x4400fc against source/ww1/core/text.

Original, under the QEMU probe with RES.000 (strings) and RES.001 (fonts) opened through 0x4107b8 (the
MapViewOfFile and GetFileSize stand-ins step through the multiboot modules), the DirectDraw stand-ins
of check-sprites (every GetColorKey/SetColorKey/BltFast/Blt logged as a 64-byte record) and the back
buffer [0x4c2b30] = the screen stand-in. OPS run in order in one guest; after each the check records the
routine's result (for those that return one), the text state (font 0x556984, cursor words 0x556980
and 0x556982, spacing 0x556988) and the calls logged.

Port: the same OPS through ww1::set_font, move_to, glyph_advance, printable, text_width, draw_char,
draw_text and draw_centred with a recording Blitter.

    python3 -I checks/ww1/check-text.py            # compare
    python3 -I checks/ww1/check-text.py --mutate   # the port ignores the spacing: must fail
"""
import importlib.util
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

spec = importlib.util.spec_from_file_location("sprites", Path(__file__).resolve().parent / "check-sprites.py")
sprites = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sprites)

root = Path(__file__).resolve().parents[2]
data_dir = qemu_probe.app / "Data"
COUNTER = 0x2e3ff8  # the module MapViewOfFile hands out next
STRINGS = 0x2e4000  # the probe's copies of the text arguments


def font(index):
    return 1 << 16 | index


TEXT = [b"Hello, World!", b"", b"\x80\x9f\xe9\xff mixed", b"War Wind", b"\x01\x7f ~"]
# (op, arguments): see the module docstring for the routine of each op.
OPS = [
    ("font", font(0xe9)), ("font", font(0xf1)), ("font", 0), ("font", font(0xe7)),
    ("adv", ord("A")), ("adv", 0), ("adv", 0xff),
    ("printable", 0x1f), ("printable", 0x20), ("printable", ord("A")), ("printable", 0x7f), ("printable", 0x80),
    ("width", 0), ("width", 1), ("width", 2), ("width_id", 0), ("width_id", 5),
    ("width_n", 0, 3), ("width_n", 0, 0), ("width_n", 3, 100),
    ("move", 10, 20), ("char", ord("W")), ("char", ord(" ")),
    ("text", 0), ("move", -5, 470), ("text", 3),
    ("move", 32760, 100), ("text", 3),
    ("font", font(0xf9)), ("move", 100, 200), ("text_id", 0),
    ("text_n", 0, 4), ("text_n", 0, 0),
    ("centre", 0, 300, 640, 3), ("centre", 10, 40, 5, 0), ("centre_id", 0, 50, 640, 0),
    ("centre_n", 0, 60, 640, 0, 5), ("font", font(0xf1)), ("text", 4), ("text", 2),
]
RETURNS = {"font", "adv", "printable", "width", "width_id", "width_n"}


def module_stubs(paths):
    size_routine = f"""mov {qemu_probe.MBI},%eax
mov 24(%eax),%eax
mov {COUNTER},%ecx
shl $4,%ecx
add %ecx,%eax
mov 4(%eax),%ecx
sub (%eax),%ecx
mov %ecx,%eax
ret $8
"""
    view_routine = f"""mov {qemu_probe.MBI},%eax
mov 24(%eax),%eax
mov {COUNTER},%ecx
shl $4,%ecx
add %ecx,%eax
mov (%eax),%eax
incl {COUNTER}
ret $20
"""
    total = sum(Path(p).stat().st_size for p in paths)
    import os
    os.environ["QEMU_MEMORY"] = str(max(32, (total >> 20) + 64))
    return {
        "GetFileAttributesA": "movl $0x20,%eax\nret $4",
        "CreateFileA": "movl $0x100,%eax\nret $28",
        "GetFileSize": size_routine,
        "CreateFileMappingA": "movl $0x200,%eax\nret $24",
        "MapViewOfFile": view_routine,
    }


def string_address(k):
    return STRINGS + 0x40 * k


def original():
    paths = [data_dir / "RES.000", data_dir / "RES.001"]
    stubs = module_stubs(paths)
    for k, text in enumerate(TEXT):
        qemu_probe.put(string_address(k), text + b"\0")
    out4 = "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    body = [f"movl $0,{COUNTER}\n"]
    for archive in (0, 1):
        body.append(f"movl ${archive},%eax\nmovl $0x4107b8,%ecx\ncall *%ecx\n")
    body += [sprites.frames.direct_draw(), sprites.surface_methods()]
    for k in (0x10, 0x14):
        body.append(f"movl $0,{sprites.FRAME_SURFACE + k:#x}\nmovl $0,{sprites.SCREEN + k:#x}\n")
    body.append(f"""movl ${sprites.SCREEN},0x4c2b30
movl $0,0x4c2120
movl $639,0x4c2124
movl $0,0x4c2128
movl $479,0x4c212c
movw $0xffff,0x4b25a8
movb $0,0x4b2672
movl $0,0x556984
movl $0,0x556980
movb $0,0x556988
""")
    for op, *args in OPS:
        body.append(f"movl ${sprites.LOG},{sprites.LOG_END}\nmovl ${sprites.LOG},%edi\nmovl $256,%ecx\n"
                    "xorl %eax,%eax\nrep stosl\n")
        if op == "font":
            call = f"movl ${args[0]},%eax\nmovl $0x43fcfc,%esi\n"
        elif op == "move":
            call = f"movl ${args[0] & 0xffff},%eax\nmovl ${args[1] & 0xffff},%edx\nmovl $0x43fd2c,%esi\n"
        elif op in ("adv", "printable", "char"):
            routine = {"adv": 0x440008, "printable": 0x43fd54, "char": 0x43fd80}[op]
            call = f"movl ${args[0]},%eax\nmovl ${routine:#x},%esi\n"
        elif op in ("width", "text"):
            call = f"movl ${string_address(args[0])},%eax\nmovl ${0x43ff7c if op == 'width' else 0x43fe50:#x},%esi\n"
        elif op in ("width_id", "text_id"):
            call = f"movl ${args[0]},%eax\nmovl ${0x43ff30 if op == 'width_id' else 0x43fddc:#x},%esi\n"
        elif op in ("width_n", "text_n"):
            call = (f"movl ${string_address(args[0])},%eax\nmovl ${args[1]},%edx\n"
                    f"movl ${0x43ffbc if op == 'width_n' else 0x43feb8:#x},%esi\n")
        elif op in ("centre", "centre_id"):
            left, y, box, which = args
            pointer = string_address(which) if op == "centre" else which
            call = (f"movl ${left},%eax\nmovl ${y},%edx\nmovl ${box},%ebx\nmovl ${pointer},%ecx\n"
                    f"movl ${0x440074 if op == 'centre' else 0x440034:#x},%esi\n")
        else:  # centre_n: the text pointer on the stack, the routine pops it (ret 4)
            left, y, box, which, n = args
            call = (f"pushl ${string_address(which)}\nmovl ${left},%eax\nmovl ${y},%edx\nmovl ${box},%ebx\n"
                    f"movl ${n},%ecx\nmovl $0x4400ac,%esi\n")
        body.append(call + "call *%esi\n" + (out4 if op in RETURNS else "movl $0,%eax\n" + out4))
        body.append(f"""movl 0x556984,%eax
{out4}movl 0x556980,%eax
{out4}movzbl 0x556988,%eax
{out4}movl {sprites.LOG_END},%eax
subl ${sprites.LOG},%eax
{out4}movl {sprites.LOG_END},%ecx
subl ${sprites.LOG},%ecx
movl ${sprites.LOG},%esi
movw $0xe9,%dx
rep outsb
""")
    return qemu_probe.run("".join(body), stubs=stubs, modules=paths, timeout=600)


def port(mutate=False):
    source = (root / "source/ww1/core/text.cpp").read_text()
    if mutate:
        source = source.replace(" - text.spacing;", ";")
    texts = ", ".join("{" + ", ".join(str(b) for b in t + b"\0") + "}" for t in TEXT)
    names = {"font": 0, "move": 1, "adv": 2, "printable": 3, "width": 4, "width_id": 5, "width_n": 6, "char": 7,
             "text": 8, "text_id": 9, "text_n": 10, "centre": 11, "centre_id": 12, "centre_n": 13}
    ops = ",\n".join("{" + ", ".join(str(v) for v in [names[op], *args] + [0] * (5 - len(args))) + "}"
                     for op, *args in OPS)
    driver = f"""#include "core/text.hpp"
#include <cstdio>
#include <set>
#include <utility>
#include <vector>
using namespace ww1;
static std::vector<std::uint32_t> calls;
static Surface8 frame_surface, screen;
static std::uint32_t name(const Surface8* s) {{
    return s == &frame_surface ? {sprites.FRAME_SURFACE:#x}u : s == &screen ? {sprites.SCREEN:#x}u : 0u;
}}
static void record(std::vector<std::uint32_t> r) {{ r.resize(16); calls.insert(calls.end(), r.begin(), r.end()); }}
struct Recorder final : Blitter {{
    std::int32_t get_colour_key(Surface8& s, std::uint32_t& key) override {{
        record({{1, name(&s), 8}});
        if (!s.has_source_key) return kNoColourKey;
        key = s.source_key;
        return 0;
    }}
    std::int32_t set_colour_key(Surface8& s, std::uint32_t key) override {{
        record({{2, name(&s), 8, key, key}});
        s.has_source_key = true;
        s.source_key = key;
        return 0;
    }}
    std::int32_t blt_fast(Surface8& d, std::int32_t x, std::int32_t y, Surface8& s, const Rect& r, std::uint32_t t) override {{
        record({{3, name(&d), std::uint32_t(x), std::uint32_t(y), name(&s), t, std::uint32_t(r.left), std::uint32_t(r.top),
                 std::uint32_t(r.right), std::uint32_t(r.bottom)}});
        return 0;
    }}
    std::int32_t blt(Surface8& d, const Rect& dr, Surface8& s, const Rect& sr, std::uint32_t f, std::uint32_t fx) override {{
        record({{4, name(&d), name(&s), f, 0x64, fx, std::uint32_t(dr.left), std::uint32_t(dr.top), std::uint32_t(dr.right),
                 std::uint32_t(dr.bottom), std::uint32_t(sr.left), std::uint32_t(sr.top), std::uint32_t(sr.right),
                 std::uint32_t(sr.bottom)}});
        return 0;
    }}
}};
static const std::vector<std::vector<std::uint8_t>> texts = {{{texts}}};
static const std::int32_t ops[][6] = {{
{ops}
}};
static void put(std::uint32_t v) {{ std::fwrite(&v, 4, 1, stdout); }}
int main(int, char** argv) {{
    Resources r = Resources::open(argv[1]);
    Recorder blitter;
    DrawState draw;
    draw.clip = {{0, 639, 0, 479}};
    std::set<std::pair<std::uint32_t, std::int32_t>> made;
    const FrameSurface surfaces = [&made](std::uint32_t id, std::int32_t frame, DrawState& state) {{
        if (made.insert({{id, frame}}).second) state.last_result = 0;
        return &frame_surface;
    }};
    const TextTarget target{{blitter, draw, surfaces, &screen}};
    TextState text;
    for (const auto& op : ops) {{
        calls.clear();
        std::uint32_t result = 0;
        const auto string = [&](int k) {{ return std::span<const std::uint8_t>(texts[k]); }};
        switch (op[0]) {{
        case 0: result = set_font(r, text, std::uint32_t(op[1])); break;
        case 1: move_to(text, std::int16_t(op[1]), std::int16_t(op[2])); break;
        case 2: result = std::uint32_t(glyph_advance(r, text, std::uint8_t(op[1]))); break;
        case 3: result = printable(r, text, std::uint8_t(op[1])); break;
        case 4: result = std::uint32_t(text_width(r, text, string(op[1]))); break;
        case 5: result = std::uint32_t(text_width(r, text, r.entry(std::uint32_t(op[1])))); break;
        case 6: result = std::uint32_t(text_width(r, text, string(op[1]), std::uint32_t(op[2]))); break;
        case 7: draw_char(r, text, target, std::uint8_t(op[1])); break;
        case 8: draw_text(r, text, target, string(op[1])); break;
        case 9: draw_text(r, text, target, r.entry(std::uint32_t(op[1]))); break;
        case 10: draw_text(r, text, target, string(op[1]), std::uint32_t(op[2])); break;
        case 11: draw_centred(r, text, target, op[1], std::int16_t(op[2]), op[3], string(op[4])); break;
        case 12: draw_centred(r, text, target, op[1], std::int16_t(op[2]), op[3], r.entry(std::uint32_t(op[4]))); break;
        case 13: draw_centred(r, text, target, op[1], std::int16_t(op[2]), op[3], string(op[4]), std::uint32_t(op[5])); break;
        }}
        put(result);
        put(text.font);
        put(std::uint16_t(text.x) | std::uint32_t(std::uint16_t(text.y)) << 16);
        put(text.spacing);
        put(std::uint32_t(calls.size() * 4));
        for (std::uint32_t v : calls) put(v);
    }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("draw.hpp", "draw.cpp", "graphics.hpp", "graphics.cpp", "resources.hpp", "resources.cpp",
                     "text.hpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/text.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/text.cpp", work / "core/draw.cpp",
                        work / "core/graphics.cpp", work / "core/resources.cpp"], check=True)
        return subprocess.run([work / "driver", data_dir], check=True, capture_output=True).stdout


def split(data):
    results, at = [], 0
    for _ in OPS:
        result, font_id, cursor, spacing, size = struct.unpack_from("<5I", data, at)
        at += 20
        records = [struct.unpack_from("<16I", data, at + i) for i in range(0, size, 64)]
        at += size
        results.append((result, font_id, cursor, spacing, records))
    return results


def main():
    expected = split(original())
    actual = split(port("--mutate" in sys.argv))
    failures = 0
    for (op, *args), want, got in zip(OPS, expected, actual):
        x, y = struct.unpack("<hh", struct.pack("<I", want[2]))
        summary = f"result {want[0]:#x}, font {want[1]:#x}, cursor ({x}, {y}), spacing {want[3]}, {len(want[4])} calls"
        if want == got:
            print(f"PASS {op}{tuple(args)}: {summary}")
        else:
            failures += 1
            gx, gy = struct.unpack("<hh", struct.pack("<I", got[2]))
            print(f"FAIL {op}{tuple(args)}: original {summary}\n  port result {got[0]:#x}, font {got[1]:#x}, "
                  f"cursor ({gx}, {gy}), spacing {got[3]}, {len(got[4])} calls")
            for a, b in zip(want[4], got[4]):
                if a != b:
                    print(f"  first call difference: original {[hex(v) for v in a[:10]]}, port {[hex(v) for v in b[:10]]}")
                    break
    print(f"{len(OPS) - failures}/{len(OPS)} text operations match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
