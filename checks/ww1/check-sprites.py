#!/usr/bin/env python3
"""Differential check of the frame draw 0x4138b0 (clip 0x411a34, colour key 0x412e60, blit 0x412fe0)
against ww1::draw_frame.

Original, under the QEMU probe with RES.004 opened through 0x4107b8 and the DirectDraw stand-ins of
check-d3gr-frames (every frame surface is the one object 0x2e0400): the surface vtable also gets
GetColorKey (+0x40), SetColorKey (+0x74), BltFast (+0x1c) and Blt (+0x14), which log their
arguments (rectangles by value) as 64-byte records; a surface's colour key lives at +0x10 (set) and
+0x14 (value), so "already that key" is exercised. The screen is the object 0x2e0800, the save
surface 0x2e0900; the save object is at 0x2e0c00. Before each case: the clip 0x4c2120 is 0..639 x
0..479, [0x4c2c1c] = 0x12345 (so a draw that stores no result returns 0), and the case's mirror axis
(word 0x4b25a8) and skip flags ([0x4b2672], [0x542530]). Recorded: the result, the log, and the save
object's rectangles (+0x70, +0x80).

Port: ww1::draw_frame with a recording Blitter that writes the same records, and one shared frame
surface whose first use per (id, frame) stores result 0, as 0x4135e4's surface fill does.

    python3 -I checks/ww1/check-sprites.py            # compare
    python3 -I checks/ww1/check-sprites.py --mutate   # the port's clip drops the inclusive + 1: must fail
"""
import importlib.util
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

spec = importlib.util.spec_from_file_location("frames", Path(__file__).resolve().parent / "check-d3gr-frames.py")
frames = importlib.util.module_from_spec(spec)
spec.loader.exec_module(frames)

root = Path(__file__).resolve().parents[2]
data_dir = qemu_probe.app / "Data"
ARCHIVE = 4
FRAME_SURFACE, SCREEN, SAVE_SURFACE, SAVE = 0x2e0400, 0x2e0800, 0x2e0900, 0x2e0c00
GET_KEY, SET_KEY, BLT_FAST, BLT = 0x2e1000, 0x2e1080, 0x2e1100, 0x2e1200
LOG, LOG_END = 0x2e2000, 0x2e1ffc

# entry, frame, x, y, flags, dst ('screen' or None), save (None, 'surface', 'null'), key, axis, skip
CASES = [
    (0, 0, 100, 100, 0, "screen", None, 0, -1, (0, 0)),       # keyed BltFast
    (0, 0, 100, 100, 0, "screen", None, 0, -1, (0, 0)),       # the key is already set
    (0, 1, 100, 100, 0, "screen", None, -1, -1, (0, 0)),      # no key: the stale result stays
    (0, 41, -20, 50, 0, "screen", None, 0, -1, (0, 0)),       # clipped left
    (4, 0, 180, 130, 0, "screen", None, 5, -1, (0, 0)),       # clipped right and bottom, key 5
    (4, 0, 620, 470, 0, "screen", None, 5, -1, (0, 0)),       # offsets put it off screen
    (4, 1, 30, -10, 2, "screen", None, 0, -1, (0, 0)),        # mirror flag, no axis: Blt
    (4, 2, -10, 10, 2, "screen", None, 0, 300, (0, 0)),       # mirrored about 300, clipped
    (4, 2, 600, 10, 2, "screen", None, 0, 20, (0, 0)),        # mirrored about 20
    (4, 11, 700, 10, 0, "screen", None, 0, -1, (0, 0)),       # outside: nothing
    (0, 999, 10, 10, 0, "screen", None, 0, -1, (0, 0)),       # frame out of range
    (0, 0, 50, 60, 0, "screen", "surface", 0, -1, (0, 0)),    # save under
    (0, 0, 639, 479, 0, "screen", "surface", 0, -1, (0, 0)),  # save under, one pixel visible
    (4, 0, 10, 10, 4, "screen", "surface", -1, -1, (0, 0)),   # flags 4 (up-down), save
    (0, 0, 50, 60, 0, "screen", "null", 0, -1, (0, 0)),       # save object without a surface
    (0, 0, 50, 60, 0, None, None, 0, -1, (0, 0)),             # no screen, flags 0
    (0, 0, 50, 60, 0, "screen", None, 0, -1, (1, 1)),         # drawing skipped
    (0, 0, 50, 60, 0, "screen", None, 0, -1, (1, 0)),         # skip flag without its bit
]


def copy_args(pairs):
    """mov stack argument (offset after two pushes) or rect fields into the log record at EDI."""
    code = ""
    for kind, source, slot in pairs:
        if kind == "arg":
            code += f"mov {source}(%esp),%eax\nmov %eax,{slot}(%edi)\n"
        else:  # rect: 4 dwords from the pointer argument
            code += f"mov {source}(%esp),%esi\n"
            for k in range(4):
                code += f"mov {4 * k}(%esi),%eax\nmov %eax,{slot + 4 * k}(%edi)\n"
    return code


def surface_methods():
    start = f"push %esi\npush %edi\nmov {LOG_END},%edi\n"
    end = f"addl $64,{LOG_END}\n"
    routines = {
        # GetColorKey(this, flags, key): this 12, flags 16, key 20 after the two pushes.
        GET_KEY: start + "movl $1,(%edi)\n" + copy_args([("arg", 12, 4), ("arg", 16, 8)]) + end + """mov 12(%esp),%eax
cmpl $0,0x10(%eax)
je 1f
mov 0x14(%eax),%ecx
mov 20(%esp),%esi
mov %ecx,(%esi)
mov %ecx,4(%esi)
xor %eax,%eax
jmp 2f
1: mov $0x887600d7,%eax
2: pop %edi
pop %esi
ret $12
""",
        SET_KEY: start + "movl $2,(%edi)\n" + copy_args([("arg", 12, 4), ("arg", 16, 8)]) + """mov 20(%esp),%esi
mov (%esi),%ecx
mov %ecx,12(%edi)
mov 4(%esi),%edx
mov %edx,16(%edi)
mov 12(%esp),%eax
movl $1,0x10(%eax)
mov %ecx,0x14(%eax)
""" + end + "xor %eax,%eax\npop %edi\npop %esi\nret $12\n",
        # BltFast(this, x, y, src, src rect, trans): 12, 16, 20, 24, 28, 32.
        BLT_FAST: start + "movl $3,(%edi)\n" + copy_args(
            [("arg", 12, 4), ("arg", 16, 8), ("arg", 20, 12), ("arg", 24, 16), ("arg", 32, 20),
             ("rect", 28, 24)]) + end + "xor %eax,%eax\npop %edi\npop %esi\nret $24\n",
        # Blt(this, dst rect, src, src rect, flags, fx): 12, 16, 20, 24, 28, 32.
        BLT: start + "movl $4,(%edi)\n" + copy_args(
            [("arg", 12, 4), ("arg", 20, 8), ("arg", 28, 12), ("rect", 16, 24), ("rect", 24, 40)]) + """mov 32(%esp),%esi
mov (%esi),%eax
mov %eax,16(%edi)
mov 4(%esi),%eax
mov %eax,20(%edi)
""" + end + "xor %eax,%eax\npop %edi\npop %esi\nret $24\n",
    }
    limits = {GET_KEY: SET_KEY, SET_KEY: BLT_FAST, BLT_FAST: BLT, BLT: LOG_END}
    for address, source in routines.items():
        code = qemu_probe.assemble(source)
        if address + len(code) > limits[address]:
            raise RuntimeError(f"stand-in at {address:#x} overlaps the next")
        qemu_probe.put(address, code)
    vtable = frames.SURFACE_VTABLE
    words = [(vtable + 0x40, GET_KEY), (vtable + 0x74, SET_KEY), (vtable + 0x1c, BLT_FAST), (vtable + 0x14, BLT),
             (SCREEN, vtable), (SAVE_SURFACE, vtable)]
    return "".join(f"movl ${v:#x},{a:#x}\n" for a, v in words)


def original():
    path = data_dir / f"RES.{ARCHIVE:03d}"
    stubs = qemu_probe.archive_stubs(path)
    out4 = "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    body = [f"movl ${ARCHIVE},%eax\nmovl $0x4107b8,%ecx\ncall *%ecx\n", frames.direct_draw(), surface_methods()]
    for k in (0x10, 0x14):  # no colour keys yet
        body.append(f"movl $0,{FRAME_SURFACE + k:#x}\nmovl $0,{SCREEN + k:#x}\nmovl $0,{SAVE_SURFACE + k:#x}\n")
    for entry, frame, x, y, flags, dst, save, key, axis, (skip, bit) in CASES:
        save_pointer = SAVE if save else 0
        body.append(f"""movl $0,0x4c2120
movl $639,0x4c2124
movl $0,0x4c2128
movl $479,0x4c212c
movl $0x12345,0x4c2c1c
movw ${axis & 0xffff},0x4b25a8
movb ${skip},0x4b2672
movb ${bit},0x542530
movl ${LOG},{LOG_END}
movl ${LOG},%edi
movl $64,%ecx
xorl %eax,%eax
rep stosl
movl ${SAVE},%edi
movl $0x24,%ecx
xorl %eax,%eax
rep stosl
movl ${SAVE_SURFACE if save == 'surface' else 0},{SAVE}
pushl ${key & 0xffffffff}
pushl ${save_pointer}
pushl ${SCREEN if dst else 0}
pushl ${flags}
movl ${ARCHIVE << 16 | entry},%eax
movl ${frame},%edx
movl ${x & 0xffffffff},%ebx
movl ${y & 0xffffffff},%ecx
movl $0x4138b0,%esi
call *%esi
{out4}movl {LOG_END},%eax
subl ${LOG},%eax
{out4}movl {LOG_END},%ecx
subl ${LOG},%ecx
movl ${LOG},%esi
movw $0xe9,%dx
rep outsb
movl ${SAVE + 0x70},%esi
movl $32,%ecx
rep outsb
""")
    return qemu_probe.run("".join(body), stubs=stubs, modules=[path], timeout=600)


def port(mutate=False):
    source = (root / "source/ww1/core/draw.cpp").read_text()
    if mutate:
        source = source.replace("excess = dst.right - clip.x_max - 1;", "excess = dst.right - clip.x_max;")
    cases = ",\n".join(
        f"{{{e}, {f}, {x}, {y}, {fl}u, {'true' if d else 'false'}, {0 if s is None else 1 if s == 'surface' else 2}, "
        f"{k}, {a}, {sk}, {bit}}}" for e, f, x, y, fl, d, s, k, a, (sk, bit) in CASES)
    driver = f"""#include "core/draw.hpp"
#include "core/resources.hpp"
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>
#include <vector>
using namespace ww1;
static std::vector<std::uint32_t> calls;
struct Case {{ std::uint32_t entry; std::int32_t frame, x, y; std::uint32_t flags; bool screen; int save;
               std::int32_t key, axis; int skip, bit; }};
static const Case cases[] = {{
{cases}
}};
static Surface8 frame_surface, screen, save_surface;
static std::uint32_t name(const Surface8* s) {{
    return s == &frame_surface ? {FRAME_SURFACE:#x}u : s == &screen ? {SCREEN:#x}u : s == &save_surface ? {SAVE_SURFACE:#x}u : 0u;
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
static void put(std::uint32_t v) {{ std::fwrite(&v, 4, 1, stdout); }}
int main(int, char** argv) {{
    Resources r = Resources::open(argv[1]);
    Recorder blitter;
    std::set<std::pair<std::uint32_t, std::int32_t>> made;
    const FrameSurface surfaces = [&made](std::uint32_t id, std::int32_t frame, DrawState& state) {{
        if (made.insert({{id, frame}}).second) state.last_result = 0;
        return &frame_surface;
    }};
    for (const Case& c : cases) {{
        DrawState state;
        state.clip = {{0, 639, 0, 479}};
        state.last_result = 0x12345;
        state.mirror_axis = static_cast<std::int16_t>(c.axis);
        state.skip_drawing = c.skip && c.bit;
        SaveUnder save;
        save.surface = c.save == 1 ? &save_surface : nullptr;
        calls.clear();
        const std::uint32_t id = resource_id({ARCHIVE}, c.entry);
        const DrawResult result = draw_frame(blitter, state, surfaces, r.entry(id), id, c.frame, c.x, c.y, c.flags,
                                             c.screen ? &screen : nullptr, c.save ? &save : nullptr, c.key);
        if (result.unported) {{ std::fprintf(stderr, "unported %#x\\n", result.unported); return 1; }}
        put(std::uint32_t(result.value));
        put(std::uint32_t(calls.size() * 4));
        for (std::uint32_t v : calls) put(v);
        const Rect rects[2] = {{c.save ? save.dst : Rect{{}}, c.save ? save.src : Rect{{}}}};
        for (const Rect& q : rects) {{ put(q.left); put(q.top); put(q.right); put(q.bottom); }}
    }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("draw.hpp", "graphics.hpp", "graphics.cpp", "resources.hpp", "resources.cpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/draw.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/draw.cpp", work / "core/graphics.cpp",
                        work / "core/resources.cpp"], check=True)
        return subprocess.run([work / "driver", data_dir], check=True, capture_output=True).stdout


def split(data):
    results, at = [], 0
    for _ in CASES:
        value, size = struct.unpack_from("<iI", data, at)
        at += 8
        records = [struct.unpack_from("<16I", data, at + i) for i in range(0, size, 64)]
        at += size
        rects = struct.unpack_from("<8i", data, at)
        at += 32
        results.append((value, records, rects))
    return results


NAMES = {1: "GetColorKey", 2: "SetColorKey", 3: "BltFast", 4: "Blt"}


def show(record):
    kind = record[0]
    fields = {1: 3, 2: 5, 3: 10, 4: 14}.get(kind, 16)
    return f"{NAMES.get(kind, kind)}(" + ", ".join(f"{v:#x}" if v > 9 else str(v) for v in record[1:fields]) + ")"


def main():
    expected = split(original())
    actual = split(port("--mutate" in sys.argv))
    failures = 0
    for case, want, got in zip(CASES, expected, actual):
        entry, frame, x, y, flags = case[:5]
        name = f"RES.004[{entry}] frame {frame} at ({x}, {y}) flags {flags} key {case[7]} axis {case[8]}"
        if case[6]:
            name += f" save {case[6]}"
        if want == got:
            print(f"PASS {name}: {want[0]}; " + "; ".join(show(r) for r in want[1]))
        else:
            failures += 1
            print(f"FAIL {name}\n  original {want[0]}: " + "; ".join(show(r) for r in want[1]) + f" save {want[2]}"
                  + f"\n  port     {got[0]}: " + "; ".join(show(r) for r in got[1]) + f" save {got[2]}")
    print(f"{len(CASES) - failures}/{len(CASES)} draws match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
