#!/usr/bin/env python3
"""Differential check of the cell chains 0x423cd0 (membership), 0x4253ec (unlink), 0x425210 (link)
and 0x424fa8 (rebuild) against ww1::in_cell / unlink / link / rebuild.

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), a global thing list built
over every live thing in index order (head word [0x4b26d0], next word +0x4d; mission startup builds it
in the game, TASKS 2.1h), the state dumped, then one sequence of operations chosen from the level:
membership queries (a thing, -1 for any, a neighbouring cell), unlinks at the thing's cell and at cells
it is not in (the copy into thing 0), relinks at the same and at shifted cells, links of a chain's head
again (which calls the rebuild), direct rebuilds, and membership queries again. Every query's EAX and
the final state (things, units, thing map, event queue, pass maps 0x57a990, [0x4b26d0]) are dumped.

Port: the same sequence over a ww1::Memory of the dumped state.

    python3 -I checks/ww1/check-chains.py            # compare
    python3 -I checks/ww1/check-chains.py --mutate   # the port links cars first: must fail
"""
import importlib.util
import struct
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
LIST = 0x4b26d0
REGIONS = cp.REGIONS + [(0x57a990, 0x4800), (LIST, 2)]
ROUTINE = {"in": 0x423cd0, "unlink": 0x4253ec, "link": 0x425210, "rebuild": 0x424fa8}


def plan(things, thing_map):
    """The list edits and the operation sequence (op, thing, x, y) for a loaded level."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = []
    for i in range(1, 0x800):
        r = record(i)
        x, y = struct.unpack_from("<hh", r, 4)
        if r[1]:
            live.append((i, r[1], x, y))
    edits = [(LIST, live[0][0] & 0xff), (LIST + 1, live[0][0] >> 8)] if live else []
    for (i, *_), (j, *_) in zip(live, live[1:] + [(0, 0, 0, 0)]):
        edits += [(cp.THINGS + i * 0x7c + 0x4d, j & 0xff), (cp.THINGS + i * 0x7c + 0x4e, j >> 8)]
    inside = [(i, t, x, y) for i, t, x, y in live if 0 <= x < 191 and 0 <= y < 191]
    # Movers are unlinked and linked again. Linking a thing that is already in a chain makes it its own
    # next and every later walk of that cell loops forever, in the original as in the port; and a
    # rebuild relinks every thing covering its cell. So movers stand at least 3 cells apart, only types
    # that are linked first move to a shifted cell, and the heads relinked and the cells rebuilt keep
    # 3 cells away from every mover.
    def near(e, chosen):
        return any(max(abs(e[2] - c[2]), abs(e[3] - c[3])) < 3 for c in chosen)
    movers, per_type = [], {}
    for e in inside:
        if len(movers) < 40 and per_type.get(e[1], 0) < 8 and not near(e, movers):
            movers.append(e)
            per_type[e[1]] = per_type.get(e[1], 0) + 1
    heads = []  # chain heads of types 1, 3, 4: linking them again reaches the rebuild
    for i, t, x, y in inside:
        word = struct.unpack_from("<H", thing_map, 2 * (y * 192 + x))[0]
        e = (i, t, x, y)
        if word & 0x7ff == i and t in (1, 3, 4) and len(heads) < 6 and not near(e, movers + heads):
            heads.append(e)
    others = [e for e in inside if e not in movers and e not in heads]
    def chain_length(x, y):
        p, n = struct.unpack_from("<H", thing_map, 2 * (y * 192 + x))[0] & 0x7ff, 0
        while p and record(p)[1] and n < 16:
            p, n = struct.unpack_from("<H", record(p), 0xe)[0], n + 1
        return n
    # cells holding two or more things, so the rebuild's relink order shows
    far = [e for e in others if not near(e, movers + heads)]
    rebuilt = [e for e in far if chain_length(e[2], e[3]) >= 2][:6]
    rebuilt += [e for e in far if e not in rebuilt][:6 - len(rebuilt)]
    # a car of subtype 3 skips the footprint refreshes after a link (0x4253c4): make one mover one
    cars = [e for e in movers if e[1] == 3]
    if cars and not any(record(e[0])[0] == 3 for e in cars):
        edits.append((cp.THINGS + cars[0][0] * 0x7c, 3))
    ops = []
    for i, t, x, y in others[:40]:
        ops += [("in", i, x, y), ("in", 0xffffffff, x, y), ("in", i, x + 1, y)]
    for i, t, x, y in movers:
        ops.append(("unlink", i, x, y))
    for i, t, x, y in movers[:4]:  # not in that cell: the copy lands in thing 0
        ops.append(("unlink", i, (x + 50) % 191, y))
    for n, (i, t, x, y) in enumerate(movers):
        ops.append(("link", i, x + (n % 3 == 0 and t not in (1, 3, 4, 5)), y))
    for i, t, x, y in heads:
        ops += [("link", i, x, y), ("in", i, x, y)]
    for i, t, x, y in rebuilt:
        ops.append(("rebuild", i, x, y))
    for i, t, x, y in movers + heads:
        ops += [("in", i, x, y), ("in", 0xffffffff, x + 1, y + 1)]
    return edits, ops


def guest(ops):
    body = ""
    for op, t, x, y in ops:
        if op == "rebuild":
            body += f"movl ${t},%eax\nmovl ${x},%edx\nmovl ${y},%ebx\n"
        else:
            body += f"movl ${t},%eax\nmovb ${x},%dl\nmovb ${y},%bl\n"
        body += f"movl ${ROUTINE[op]},%ecx\ncall *%ecx\n"
        if op == "in":
            body += "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    return body


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.MAP, 0x12000))
    edits, ops = plan(loaded[:0x3e000], loaded[0x3e000:])
    after = "".join(f"movb ${value},{address}\n" for address, value in edits)
    after += "".join(cp.dump(a, s) for a, s in REGIONS) + guest(ops) + "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, after)
    size = sum(s for _, s in REGIONS)
    queries = 4 * sum(op == "in" for op, *_ in ops)
    return ops, data[:size], data[size:size + queries], data[size + queries:]


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/cell_chains.cpp").read_text()
    if mutate:
        source = source.replace("if (tt == 1 || tt == 3 || tt == 4 || (tt == 5 && subtype(t, 0x42524d) == 5)) {",
                                "if (tt == 1 || tt == 4 || (tt == 5 && subtype(t, 0x42524d) == 5)) {")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    code = {"in": 0, "unlink": 1, "link": 2, "rebuild": 3}
    driver = f"""#include "core/cell_chains.hpp"
#include "core/exe.hpp"
#include <cstdio>
#include <cstdlib>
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
    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_offset}, 0x4800);
    std::vector<std::uint8_t> out;
    for (int k = 3; k + 3 < argc; k += 4) {{
        const int op = std::atoi(argv[k]);
        const auto t = static_cast<std::uint32_t>(std::strtoul(argv[k + 1], nullptr, 10));
        const auto x = static_cast<std::uint32_t>(std::atoi(argv[k + 2])), y = static_cast<std::uint32_t>(std::atoi(argv[k + 3]));
        ww1::Passage p;
        if (op == 0) p = ww1::in_cell(memory, t, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y));
        else if (op == 1) p = ww1::unlink(memory, maps, static_cast<std::uint16_t>(t), static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y));
        else if (op == 2) p = ww1::link(memory, maps, static_cast<std::uint16_t>(t), static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y));
        else p = ww1::rebuild(memory, maps, static_cast<std::uint16_t>(t), static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(y));
        if (p.unported) {{ std::fprintf(stderr, "operation %d unported at %#x\\n", (k - 3) / 4, p.unported); return 3; }}
        if (op == 0) for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }}
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("exe.hpp", "exe.cpp", "passability.hpp", "passability.cpp", "pass_maps.hpp", "pass_maps.cpp",
                     "cell_chains.hpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/cell_chains.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / n for n in
                       ("exe.cpp", "passability.cpp", "pass_maps.cpp", "cell_chains.cpp")], check=True)
        args = [str(v) for op, t, x, y in ops for v in (code[op], t, x, y)]
        try:
            result = subprocess.run([work / "driver", work / "state.bin", qemu_probe.app / "WW.EXE", *args],
                                    capture_output=True, timeout=120)
        except subprocess.TimeoutExpired:
            return None, "the port did not finish the sequence"
        if result.returncode:
            return None, result.stderr.decode().strip()
    queries = 4 * sum(op == "in" for op, *_ in ops)
    return (result.stdout[:queries], result.stdout[queries:]), ""


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    picks = campaign if "--all" in sys.argv else campaign[::len(campaign) // 4][:4]
    # network maps with things (the BLANK maps have none)
    peopled = [m for m in maps if not m.name.startswith("BLANK")]
    levels = [(levels_dat, n, False) for n in picks] + [(peopled[0], 0, True), (peopled[len(peopled) // 2], 0, True)]
    failures = 0
    for path, level, network in levels:
        ops, state, want_queries, want_final = original(path, level, network)
        got, error = port(state, ops, mutate)
        label = f"{path.name} {level}"
        kinds = {k: sum(op == k for op, *_ in ops) for k in ROUTINE}
        if got is None:
            failures += 1
            print(f"FAIL {label}: {error}")
            continue
        got_queries, got_final = got
        if got_queries != want_queries:
            failures += 1
            k = next(n for n in range(0, len(want_queries), 4) if want_queries[n:n + 4] != got_queries[n:n + 4]) // 4
            print(f"FAIL {label}: query {k} differs")
        elif got_final != want_final:
            failures += 1
            i = next(n for n in range(len(want_final)) if want_final[n] != got_final[n])
            at = i
            for a, s in REGIONS:
                if at < s:
                    break
                at -= s
            print(f"FAIL {label}: final state differs first at {a + at:#x} (original {want_final[i]:#04x}, port {got_final[i]:#04x})")
        else:
            print(f"PASS {label}: {kinds}")
    print(f"{len(levels) - failures}/{len(levels)} levels match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
