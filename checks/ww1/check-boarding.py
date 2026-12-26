#!/usr/bin/env python3
"""Differential check of boarding and ownership (TASKS 2.1f) against source/ww1/core/boarding.cpp:
0x43c008 (seat a unit in a car), 0x43a678 (take a unit off the map), 0x43b89c (move a thing between
players' lists).

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), then pokes and one
sequence: the local player [0x4b342c], [0x61254c] and players' byte +0x72 bit 3 set in turn; every
live thing given to a player by 0x43b89c from -1 (which builds both lists); things moved between
players (heads, tails, the old tail's predecessor and middles; from == to; to 12 and -1); units chained through +0x47/+0x49 and
given states 0, 2, 3, 5 and 0x6b; cars (one with T.+0x10 bit 1) boarded until their seats run out.
The state is dumped before the sequence; every 0x43c008 answer (EAX) and the final state (things,
cars, units, thing map, pass maps, events, players) after.

Port: the same sequence over a ww1::Memory of the dumped state.

    python3 -I checks/ww1/check-boarding.py            # compare
    python3 -I checks/ww1/check-boarding.py --mutate   # the port writes the first list's tail: must fail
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
CARS, PLAYERS, LOCAL, NETWORK = 0x4e9800, 0x544122, 0x4b342c, 0x61254c
# players -1..11 (0x43b89c reads player to-1's +0x72), from the end of the event queue
REGIONS = [(cp.THINGS, 0x3e000), (CARS, cp.MAP + 0x12000 - CARS), (0x57a990, 0x4800), (cp.EVENTS, 0x1a5e),
           (cp.COUNT, 4), (0x544016, PLAYERS + 12 * 0x101 - 0x544016), (LOCAL, 4), (NETWORK, 4)]
ROUTINE = {"board": 0x43c008, "stow": 0x43a678, "owner": 0x43b89c}
CODE = {name: k for k, name in enumerate(list(ROUTINE) + ["poke"])}
ANSWERS = ("board",)


def plan(things, thing_map):
    """The operation sequence (op, a, b, c) for a loaded level."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = []
    for i in range(1, 0x800):
        r = record(i)
        if r[1]:
            live.append((i, r[1], *struct.unpack_from("<hh", r, 4)))
    ops = [("poke", LOCAL, 2, 0), ("poke", NETWORK, 1, 0)]
    for p in (3, 5, 8):
        ops.append(("poke", PLAYERS + p * 0x101 + 0x72, 8, 0))
    for n, (i, *_) in enumerate(live):
        ops.append(("owner", i, 0xffff, n % 5))
    by = {p: [i for n, (i, *_) in enumerate(live) if n % 5 == p] for p in range(5)}
    moves = []
    for p, members in by.items():
        if len(members) >= 4:  # head, tail, the tail's predecessor (then the second list's tail only), a middle one
            moves += [(members[0], p), (members[-1], p), (members[-2], p), (members[len(members) // 2], p)]
    again = []
    for n, (i, p) in enumerate(moves):
        to = (p + 1 + n % 4) % 6  # never p for a tail or its predecessor (positions 1, 2 of each four)
        if n % 4 in (0, 3):
            to = (to, p, 12, 0xffff, 9)[n // 4 % 5]
        ops.append(("owner", i, p, to))
        if 0 <= to <= 11 and to != p:
            again.append((i, to))
    # once a tail has left a player, its first list's tail is stale (0x43b9f8 writes +0x7d): moving
    # the newcomers out again takes the second list's tail fix (0x43b917) that the quirk otherwise hides
    for n, (i, p) in enumerate(again):
        ops.append(("owner", i, p, (p + 2) % 5))
    ops.append(("poke", NETWORK, 0, 0))
    for n, (i, *_) in enumerate(live[-12:]):
        ops.append(("owner", i, 0xffff, (1, 3, 4, 8)[n % 4]))
    cars = [i for i, t, *_ in live if t == 3 and struct.unpack_from("<H", record(i), 2)[0] < 100][:5]
    units = [i for i, t, x, y in live if t == 2 and struct.unpack_from("<H", record(i), 2)[0] < 0xff
             and 0 <= x < 191 and 0 <= y < 191][:24]
    # chains through +0x47 (back) / +0x49 (forward) of three units each
    for a, b, c in zip(units[0::3], units[1::3], units[2::3]):
        for i, back, forward in ((a, 0, b), (b, a, c), (c, b, 0)):
            ops += [("poke", cp.THINGS + i * 0x7c + 0x47, back & 0xff, 0), ("poke", cp.THINGS + i * 0x7c + 0x48, back >> 8, 0),
                    ("poke", cp.THINGS + i * 0x7c + 0x49, forward & 0xff, 0),
                    ("poke", cp.THINGS + i * 0x7c + 0x4a, forward >> 8, 0)]
    for n, i in enumerate(units):
        unit = struct.unpack_from("<H", record(i), 2)[0]
        ops.append(("poke", cp.THINGS + i * 0x7c + 8, 5, 0))  # kept by states 2 and 3
        ops.append(("poke", cp.UNITS + unit * 0x78 + 0x15, (0, 2, 3, 5, 0x6b, 0x6b)[n % 6], 0))
    if cars:
        ops.append(("poke", cp.THINGS + cars[0] * 0x7c + 0x10, 2, 0))
    if len(cars) > 1:
        ops.append(("poke", cp.THINGS + cars[1] * 0x7c, 4, 0))
    for n, i in enumerate(units):
        if cars and n % 4 != 3:
            ops.append(("board", cars[n % len(cars)], i, 0))
        else:
            ops.append(("stow", i, 0, 0))
    return ops


def guest(ops):
    body = ""
    for op, a, b, c in ops:
        if op == "poke":
            body += f"movb ${b},{a}\n"
            continue
        body += f"movl ${a},%eax\nmovl ${b},%edx\nmovl ${c},%ebx\nmovl ${ROUTINE[op]},%ecx\ncall *%ecx\n"
        if op in ANSWERS:
            body += "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    return body


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.MAP, 0x12000))
    ops = plan(loaded[:0x3e000], loaded[0x3e000:])
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, dumps + guest(ops) + dumps)
    size = sum(s for _, s in REGIONS)
    answers = 4 * sum(op in ANSWERS for op, *_ in ops)
    return ops, data[:size], data[size:size + answers], data[size + answers:]


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/boarding.cpp").read_text()
    if mutate:
        a = "if (t == tail_a) memory.w16(P + 0x7d,"
        assert a in source
        source = source.replace(a, "if (t == tail_a) memory.w16(P + 0x79,")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/boarding.hpp"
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
        const auto a = static_cast<std::uint32_t>(std::strtoul(argv[k + 1], nullptr, 10));
        const auto b = static_cast<std::uint32_t>(std::strtoul(argv[k + 2], nullptr, 10));
        const auto c = static_cast<std::uint32_t>(std::strtoul(argv[k + 3], nullptr, 10));
        ww1::Passage p;
        switch (op) {{
        case {CODE['board']}: p = ww1::board(memory, maps, static_cast<std::uint16_t>(a), static_cast<std::uint16_t>(b)); break;
        case {CODE['stow']}: p = ww1::stow_unit(memory, maps, static_cast<std::uint16_t>(a)); break;
        case {CODE['owner']}: p = ww1::change_owner(memory, static_cast<std::uint16_t>(a), static_cast<std::int16_t>(b), static_cast<std::int16_t>(c)); break;
        default: memory.w8(a, static_cast<std::uint8_t>(b), 0); break;
        }}
        if (p.unported) {{ std::fprintf(stderr, "operation %d unported at %#x\\n", (k - 3) / 4, p.unported); return 3; }}
        if (op == {CODE['board']})
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }}
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "boarding")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            if name != "boarding":
                (work / "core" / f"{name}.cpp").write_text((root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "core/boarding.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        args = [str(v) for op, a, b, c in ops for v in (CODE[op], a, b, c)]
        try:
            result = subprocess.run([work / "driver", work / "state.bin", qemu_probe.app / "WW.EXE", *args],
                                    capture_output=True, timeout=120)
        except subprocess.TimeoutExpired:
            return None, "the port did not finish the sequence"
        if result.returncode:
            return None, result.stderr.decode().strip()
    answers = 4 * sum(op in ANSWERS for op, *_ in ops)
    return (result.stdout[:answers], result.stdout[answers:]), ""


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    picks = campaign if "--all" in sys.argv else campaign[::len(campaign) // 4][:4]
    peopled = [m for m in maps if not m.name.startswith("BLANK")]
    levels = [(levels_dat, n, False) for n in picks] + [(peopled[0], 0, True), (peopled[len(peopled) // 2], 0, True)]
    failures = 0
    for path, level, network in levels:
        ops, state, want_answers, want_final = original(path, level, network)
        got, error = port(state, ops, mutate)
        label = f"{path.name} {level}"
        kinds = {k: n for k in ROUTINE if (n := sum(op == k for op, *_ in ops))}
        if got is None:
            failures += 1
            print(f"FAIL {label}: {error}")
            continue
        got_answers, got_final = got
        if got_answers != want_answers:
            failures += 1
            k = next(n for n in range(0, len(want_answers), 4) if want_answers[n:n + 4] != got_answers[n:n + 4]) // 4
            print(f"FAIL {label}: answer {k} differs (original {want_answers[4 * k:4 * k + 4].hex()}, "
                  f"port {got_answers[4 * k:4 * k + 4].hex()})")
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
            print(f"PASS {label}: {kinds}, seated {sum(want_answers[k] for k in range(0, len(want_answers), 4))}")
    print(f"{len(levels) - failures}/{len(levels)} levels match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
