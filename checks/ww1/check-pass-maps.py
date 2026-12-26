#!/usr/bin/env python3
"""Differential check of the passability bitmap routines 0x416098, 0x416150, 0x4165bc, 0x416a28
against ww1::refresh_cell / ww1::refresh_footprints.

Original, under the QEMU probe: the level and edits of check-passability (loader 0x446a20, then flag
bits, unit states, events, 0xf000 cells, type-8 things, synthetic movers), the memory 0x425568 reads
dumped, then every cell passed (EAX = x | y << 16) to the four routines in turn, first in row order
and then in reverse row order; the four bitmaps (0x57a990, 0x4800 bytes) are dumped after each sweep.
Between the sweeps cells 40..59 x 40..59 become ground 0xe000, and two other areas become open
ground with empty chains (0xf000 and 0x1000; see blocking_edits), and the second sweep refreshes only the
cells with x and y even (their neighbours at x-1 and y-1 are never refreshed), so bits left stale by a footprint that is no longer open, and the order of
the refreshes, show.

Port: the same sweeps over a ww1::Memory of the dumped state, WW.EXE's tables and the mask table.

    python3 -I checks/ww1/check-pass-maps.py            # compare
    python3 -I checks/ww1/check-pass-maps.py --mutate   # a blocked cell keeps its (x-1, y-1) bit: must fail
"""
import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
MAPS, MAPS_SIZE = 0x57a990, 0x4800
ROUTINES = [0x416098, 0x416150, 0x4165bc, 0x416a28]


def sweep(reverse):
    """Every cell through the four routines; esi = y, edi = x (all four preserve them). The reverse
    sweep refreshes only the cells with x and y even."""
    start, end, step = (191, -1, "decl") if reverse else (0, 192, "incl")
    body = f"movl ${start},%esi\n1: movl ${start},%edi\n2: "
    if reverse:
        body += "movl %esi,%eax\norl %edi,%eax\ntestl $1,%eax\njnz 3f\n"
    body += "movl %esi,%eax\nshll $16,%eax\nmovw %di,%ax\n"
    for routine in ROUTINES:
        body += f"pushl %eax\nmovl ${routine},%ecx\ncall *%ecx\npopl %eax\n"
    body += f"3: {step} %edi\ncmpl ${end & 0xffffffff},%edi\njne 2b\n{step} %esi\ncmpl ${end & 0xffffffff},%esi\njne 1b\n"
    return body + cp.dump(MAPS, MAPS_SIZE)


def blocking_edits(state):
    """Between the sweeps: cells 40..59 x 40..59 get ground 0xe000 (blocked in every mode), keeping
    their chain index; cells 100..119 x 100..119 become 0xf000 with an empty chain (open for movers
    -2 and -3) and cells 130..149 x 30..49 become 0x1000 with an empty chain (open for -1 and -6)."""
    base = sum(s for a, s in cp.REGIONS[:2])  # the thing map follows things and units in the dump
    word = lambda x, y: cp.MAP + 2 * (y * 192 + x)  # noqa: E731
    edits = [(word(x, y) + 1, state[base + 2 * (y * 192 + x) + 1] & 7 | 0xe0)
             for y in range(40, 60) for x in range(40, 60)]
    for value, xs, ys in ((0xf000, range(100, 120), range(100, 120)), (0x1000, range(130, 150), range(30, 50))):
        edits += [e for y in ys for x in xs for e in ((word(x, y), value & 0xff), (word(x, y) + 1, value >> 8))]
    return edits


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.MAP, 0x12000))
    _, edits = cp.pick(loaded[:0x3e000], loaded[0x3e000:])
    after = "".join(f"movb ${value},{address}\n" for address, value in edits)
    after += "".join(cp.dump(a, s) for a, s in cp.REGIONS) + sweep(False)
    first = cp.run_loader(path, level, network, after)
    state_size = sum(s for _, s in cp.REGIONS)
    state = first[:state_size]
    second = blocking_edits(state)
    after += "".join(f"movb ${value},{address}\n" for address, value in second) + sweep(True)
    data = cp.run_loader(path, level, network, after)
    if data[:state_size + MAPS_SIZE] != first:
        raise RuntimeError("the original's first sweep is not repeatable")
    return state, second, [data[state_size:state_size + MAPS_SIZE], data[state_size + MAPS_SIZE:]]


def port(state, second, mutate=False):
    source = (root / "source/ww1/core/pass_maps.cpp").read_text()
    if mutate:
        source = source.replace("if (y != 0) m.clear(map, cell(cx - 1, cy - 1), 0x41620a);", "")
    offsets = [sum(s for _, s in cp.REGIONS[:k]) for k in range(len(cp.REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(cp.REGIONS, offsets))
    map_offset = offsets[2]
    driver = f"""#include "core/exe.hpp"
#include "core/pass_maps.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main(int argc, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    const auto exe = ww1::ExeImage::load(argv[2]);
    if (!exe) return 2;
    ww1::Memory memory;
{mapping}    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    std::vector<std::uint8_t> maps(ww1::kPassMapsSize);
    const auto cell = [&](int x, int y) {{
        const auto px = static_cast<std::int16_t>(x), py = static_cast<std::int16_t>(y);
        const ww1::Passage r[] = {{
            ww1::refresh_cell(memory, maps, px, py),
            ww1::refresh_footprints(memory, maps, ww1::FootprintMap::mover_minus6, px, py),
            ww1::refresh_footprints(memory, maps, ww1::FootprintMap::mover_minus2, px, py),
            ww1::refresh_footprints(memory, maps, ww1::FootprintMap::mover_minus3, px, py)}};
        for (const auto& p : r)
            if (p.unported) {{ std::fprintf(stderr, "unported at %#x (cell %d,%d)\\n", p.unported, x, y); std::exit(3); }}
    }};
    for (int y = 0; y < 192; ++y) for (int x = 0; x < 192; ++x) cell(x, y);
    std::fwrite(maps.data(), 1, maps.size(), stdout);
    for (int k = 3; k + 1 < argc; k += 2)  // the blocking edits: address, byte
        state[static_cast<std::size_t>(std::atoi(argv[k]) - 0x4f1f28 + {map_offset})] =
            static_cast<std::uint8_t>(std::atoi(argv[k + 1]));
    for (int y = 191; y >= 0; --y)
        for (int x = 191; x >= 0; --x)
            if (x % 2 == 0 && y % 2 == 0) cell(x, y);
    std::fwrite(maps.data(), 1, maps.size(), stdout);
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("exe.hpp", "exe.cpp", "passability.hpp", "passability.cpp", "pass_maps.hpp", "region_map.hpp",
                     "region_map.cpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/pass_maps.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver.replace("#include <cstdio>", "#include <cstdio>\n#include <cstdlib>"))
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/exe.cpp", work / "core/passability.cpp",
                        work / "core/pass_maps.cpp", work / "core/region_map.cpp"], check=True)
        edits = [str(v) for e in second for v in e]
        data = subprocess.run([work / "driver", work / "state.bin", qemu_probe.app / "WW.EXE", *edits], check=True,
                              capture_output=True).stdout
    return [data[:MAPS_SIZE], data[MAPS_SIZE:]]


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    import struct
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    levels = [(levels_dat, n, False) for n in campaign[::len(campaign) // 4][:4]] + [(maps[0], 0, True)]
    failures = 0
    names = ["-6 (0x57a990)", "-3 (0x57bb90)", "-1 (0x57cd90)", "-2 (0x57df90)"]
    for path, level, network in levels:
        state, second, expected = original(path, level, network)
        actual = port(state, second, mutate)
        for sweep_name, want, got in zip(("row order", "areas blocked and opened, reverse, x and y even"), expected, actual):
            label = f"{path.name} {level}, {sweep_name}"
            if want == got:
                print(f"PASS {label}: {sum(bin(b).count('1') for b in want)} bits set")
            else:
                failures += 1
                i = next(k for k in range(MAPS_SIZE) if want[k] != got[k])
                bit = (i % 0x1200) * 8
                print(f"FAIL {label}: map {names[i // 0x1200]} first differs near cell ({bit % 192},{bit // 192}): "
                      f"original {want[i]:#04x}, port {got[i]:#04x}")
    total = 2 * len(levels)
    print(f"{total - failures}/{total} sweeps match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
