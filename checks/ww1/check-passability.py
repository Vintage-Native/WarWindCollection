#!/usr/bin/env python3
"""Differential check of the cell passability routine 0x425568 (with 0x423e58, 0x427864, 0x43bfa0,
0x44aea8) against ww1::passable.

Original, under the QEMU probe: the level loader 0x446a20 (as check-level, its tail calls NOPed) loads
a level; a first run dumps the things so movers can be picked from what the level holds. A second run
loads it again, applies the same edits (T.+0x10 bit 1 on some units and cars, unit states 0/2/3,
queued events naming things as t and t+0x800, kinds 0 and 1), dumps the memory the routine reads
(things, units, thing map, event queue and its count), then calls 0x425568(mover, &{x, y}, flag) for
every cell 0..191 x 0..191 and for coordinates just outside, per mover and flag, and dumps EAX.

Port: ww1::passable over a ww1::Memory mapping those dumps plus the unit and house type tables read
from WW.EXE (ww1::ExeImage). A result the port reports as unported (a read outside the dumped tables)
is counted, not compared.

    python3 -I checks/ww1/check-passability.py            # compare
    python3 -I checks/ww1/check-passability.py --all      # every campaign level
    python3 -I checks/ww1/check-passability.py --mutate   # the port lets units through houses: must fail
"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

root = Path(__file__).resolve().parents[2]
data_dir = qemu_probe.app / "Data"

REGIONS = [(0x5044a0, 0x3e000), (0x4ea7a0, 0x7788), (0x4f1f28, 0x12000), (0x5425b8, 0x1a5e), (0x4b3ae4, 4)]
THINGS, UNITS, MAP, EVENTS, COUNT = (a for a, _ in REGIONS)
NAME, POS, OUT = 0x1f0000, 0x1f0100, 0x300000
EDGES = [(-1, 0), (0, -1), (192, 5), (5, 192), (-32768, 3), (191, 191), (0, 0)]
NEGATIVE = [-1, -2, -3, -4, -5, -6]


def dgroup(address, size):
    return qemu_probe.exe[address - 0x4b0000 + 0x91000:][:size]


def unit_class(subtype):
    return dgroup(0x4b3c38 + subtype * 0x20, 1)[0]


def run_loader(path, level, network, after):
    stubs = qemu_probe.file_stubs(path)
    stubs["PeekMessageA"] = "xorl %eax,%eax\nret $20"
    stubs["GetFileAttributesA"] = "movl $0x20,%eax\nret $4"
    for call in (0x446c04, 0x446c09, 0x446c23):
        qemu_probe.put(call, b"\x90" * 5)
    qemu_probe.put(NAME, path.name.encode() + b"\0")
    body = f"movl ${1 if network else 0},0x4b66ec\n"
    body += f"movl ${level},%eax\nmovl ${NAME},%edx\nmovl $0x446a20,%ecx\ncall *%ecx\n" + after
    return qemu_probe.run(body, stubs=stubs, modules=[path], timeout=600)


def dump(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\nmovw $0xe9,%dx\nrep outsb\n"


def pick(things, thing_map):
    """Movers (thing indexes) and the edits, from the loaded things."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = [(i, record(i)[1], record(i)[0], struct.unpack_from("<H", record(i), 2)[0]) for i in range(1, 0x800)
            if record(i)[1]]
    # real movers: the first unit and the first car of the level
    movers = [next(i for i, t, s, r in live if t == want) for want in (2, 3) if any(t == want for _, t, _, _ in live)]
    # synthetic movers in unused records (in no cell chain): units of the classes 0x425d99 tests
    # (0xd, 4, 0xb) and an ordinary one, a subtype-4 unit (mode 1), cars of subtypes 0-4, a type 8
    classes = {unit_class(s): s for s in range(0xff, 0, -1)}
    shapes = [(2, classes[c]) for c in (0xd, 4, 0xb, 1) if c in classes] + [(2, 4)] + [(3, s) for s in range(5)] + [(8, 0)]
    free = [i for i in range(0x7ff, 0, -1) if not record(i)[1]][:len(shapes) + 3]
    # type-8 things of subtypes 0, 1 and 2 (record 0: unit state 0) alone on empty 0xf800 cells
    empty = [k for k in range(192 * 192) if struct.unpack_from("<H", thing_map, 2 * k)[0] == 0xf800][::1499][:3]
    hung = []
    for i, sub, cell in zip(free[len(shapes):], (0, 1, 2), empty):
        word = 0xf800 | i
        hung += [(THINGS + i * 0x7c, sub), (THINGS + i * 0x7c + 1, 8), (MAP + 2 * cell, word & 0xff),
                 (MAP + 2 * cell + 1, word >> 8)]
    synthetic = []
    for i, (t, sub) in zip(free, shapes):
        synthetic += [(THINGS + i * 0x7c, sub), (THINGS + i * 0x7c + 1, t)]
        movers.append(i)
    edits, events = [], []
    flagged = []
    for n, (i, t, s, r) in enumerate(x for x in live if x[1] in (2, 3)):
        if n % 3 == 0:
            edits.append((THINGS + i * 0x7c + 0x10, record(i)[0x10] | 2))
            flagged.append(i)
        if t == 2 and r < 0xff and n % 2 == 0:
            edits.append((UNITS + r * 0x78 + 0x15, (0, 2, 3, 1)[n // 2 % 4]))
    # events on flagged things: named as t and as t + 0x800, kind 0 (and every fourth kind 1)
    for k, i in enumerate(flagged[1::2][:24]):
        events.append((i + (0x800 if k % 2 else 0), 1 if k % 4 == 3 else 0))
    for k, (who, kind) in enumerate(events, 1):
        edits += [(EVENTS + 9 * k, who & 0xff), (EVENTS + 9 * k + 1, who >> 8), (EVENTS + 9 * k + 7, kind)]
    edits += [(COUNT, len(events))] + synthetic + hung
    # ground 0xf000 with an empty chain: hang type-5 things (every other one made subtype 5) and a
    # type-4 thing there, for 0x425cbb's second lookup
    open_water = [k for k in range(192 * 192) if struct.unpack_from("<H", thing_map, 2 * k)[0] == 0xf000][::997][:8]
    fives = [i for i, t, s, r in live if t == 5][:len(open_water) - 1]
    fours = [i for i, t, s, r in live if t == 4][:1]
    for n, (cell, i) in enumerate(zip(open_water, fives + fours)):
        word = 0xf000 | i
        edits += [(MAP + 2 * cell, word & 0xff), (MAP + 2 * cell + 1, word >> 8)]
        if n % 2 == 0 and record(i)[1] == 5:
            edits.append((THINGS + i * 0x7c, 5))
    return movers, edits


def calls(movers):
    cases = [(m, f) for m in NEGATIVE + movers for f in (0, 1)]
    body = ""
    for mover, flag in cases:
        body += f"""movl ${OUT},%ebp
xorl %esi,%esi
1: xorl %edi,%edi
2: movw %di,{POS}
movw %si,{POS + 2}
movl ${mover & 0xffffffff},%eax
movl ${POS},%edx
movb ${flag},%bl
movl $0x425568,%ecx
call *%ecx
movb %al,(%ebp)
incl %ebp
incl %edi
cmpl $192,%edi
jne 2b
incl %esi
cmpl $192,%esi
jne 1b
"""
        for x, y in EDGES:
            body += f"""movw ${x & 0xffff},{POS}
movw ${y & 0xffff},{POS + 2}
movl ${mover & 0xffffffff},%eax
movl ${POS},%edx
movb ${flag},%bl
movl $0x425568,%ecx
call *%ecx
movb %al,(%ebp)
incl %ebp
"""
        body += dump(OUT, 192 * 192 + len(EDGES))
    return cases, body


def original(path, level, network):
    loaded = run_loader(path, level, network, dump(THINGS, 0x3e000) + dump(MAP, 0x12000))
    movers, edits = pick(loaded[:0x3e000], loaded[0x3e000:])
    cases, body = calls(movers)
    after = "".join(f"movb ${value},{address}\n" for address, value in edits)
    after += "".join(dump(a, s) for a, s in REGIONS) + body
    data = run_loader(path, level, network, after)
    state_size = sum(s for _, s in REGIONS)
    state, results = data[:state_size], data[state_size:]
    per = 192 * 192 + len(EDGES)
    return cases, state, [results[k * per:(k + 1) * per] for k in range(len(cases))]


def port(state, cases, mutate=False):
    source = (root / "source/ww1/core/passability.cpp").read_text()
    if mutate:
        source = source.replace("case 1: return !house_lets_through_(w, t, ux, uy);", "case 1: return false;")
    edges = ", ".join(f"{{{x}, {y}}}" for x, y in EDGES)
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]))
    driver = f"""#include "core/exe.hpp"
#include "core/passability.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
int main(int argc, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    const auto exe = ww1::ExeImage::load(argv[2]);
    if (!exe) return 2;
    ww1::Memory memory;
{mapping}    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    const int edges[][2] = {{{edges}}};
    for (int k = 3; k + 1 < argc; k += 2) {{
        const auto mover = static_cast<std::int16_t>(std::atoi(argv[k]));
        const auto flag = static_cast<std::uint8_t>(std::atoi(argv[k + 1]));
        const auto emit = [&](std::int16_t x, std::int16_t y) {{
            const ww1::Passage p = ww1::passable(memory, mover, x, y, flag);
            std::fputc(p.unported ? 0xee : static_cast<int>(p.value & 0xff), stdout);
        }};
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 192; ++x) emit(static_cast<std::int16_t>(x), static_cast<std::int16_t>(y));
        for (const auto& e : edges) emit(static_cast<std::int16_t>(e[0]), static_cast<std::int16_t>(e[1]));
    }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("exe.hpp", "exe.cpp", "passability.hpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/passability.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/exe.cpp", work / "core/passability.cpp"],
                       check=True)
        args = [str(v) for m, f in cases for v in (m, f)]
        data = subprocess.run([work / "driver", work / "state.bin", qemu_probe.app / "WW.EXE", *args], check=True,
                              capture_output=True).stdout
    per = 192 * 192 + len(EDGES)
    return [data[k * per:(k + 1) * per] for k in range(len(cases))]


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted((data_dir / "NETWORK").glob("*.LVL"))
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    picks = campaign if "--all" in sys.argv else campaign[::len(campaign) // 4][:4]
    levels = [(levels_dat, n, False) for n in picks] + [(maps[0], 0, True), (maps[len(maps) // 2], 0, True)]
    failures = total = unported = 0
    for path, level, network in levels:
        cases, state, expected = original(path, level, network)
        actual = port(state, cases, mutate)
        for (mover, flag), want, got in zip(cases, expected, actual):
            total += 1
            diffs = [i for i in range(len(want)) if got[i] != 0xee and want[i] != got[i]]
            skipped = sum(1 for b in got if b == 0xee)
            unported += skipped
            label = f"{path.name} {level} mover {mover} flag {flag}"
            if diffs:
                failures += 1
                i = diffs[0]
                where = f"cell ({i % 192},{i // 192})" if i < 192 * 192 else f"edge {EDGES[i - 192 * 192]}"
                print(f"FAIL {label}: {len(diffs)} cells differ; first {where}: original {want[i]}, port {got[i]}")
            else:
                print(f"PASS {label}: {sum(want[:192 * 192])} of {192 * 192} cells open"
                      + (f", {skipped} unported" if skipped else ""))
    print(f"{total - failures}/{total} mover cases match ({unported} cell results unported)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
