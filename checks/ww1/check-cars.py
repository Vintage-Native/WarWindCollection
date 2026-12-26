#!/usr/bin/env python3
"""Differential check of the record allocators and cars (TASKS 2.1e) against source/ww1/core/cars.cpp:
0x43c664 (free car), 0x42d9d4 (free unit), 0x446dcc (make a car), 0x43c590 (park a car),
0x43fb08 (mark placed), 0x42421c (position).

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), srand(seed) (0x49a7f0),
the state dumped, then one sequence: positions of some things; cars (type 3, with subtypes 3 and 4
written into some) and a unit made cars again by 0x446dcc in their own slots or the free slot,
interleaved with free-car queries; parks and placements; then every car slot 1-99 taken and the
free-car query run with cars 100 and 101 (past the table: units 0 and 1's first bytes) taken or free; every unit slot 1-254
taken and the free-unit query run with units 255 and 256 (the thing map's first words) taken or
free, the last zeroing 0x78 bytes of the thing map as the original does; finally a car number >= 100
given to a thing (zeroes it). Then two more rand() draws. Every answer (EAX) and the final state
(things, units, cars, thing map, pass maps, car types, event queue) are dumped.

Port: the same sequence over a ww1::Memory of the dumped state with a WatcomRand seeded the same.

    python3 -I checks/ww1/check-cars.py            # compare
    python3 -I checks/ww1/check-cars.py --mutate   # the port draws rand for subtype 3 too: must fail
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
CARS, CAR_TYPES = 0x4e9800, 0x4b4804
SEED = 0x1234567
# cars, units and the thing map are contiguous: 0x4e9800 .. 0x4f1f28 + 0x12000
REGIONS = [(cp.THINGS, 0x3e000), (CARS, cp.MAP + 0x12000 - CARS), (0x57a990, 0x4800), (CAR_TYPES, 0x1c00),
           (cp.EVENTS, 0x1a5e), (cp.COUNT, 4)]
ROUTINE = {"free_car": 0x43c664, "free_unit": 0x42d9d4, "make_car": 0x446dcc, "park": 0x43c590,
           "settle": 0x43fb08, "position": 0x42421c}
CODE = {name: k for k, name in enumerate(list(ROUTINE) + ["poke", "rand"])}
ANSWERS = ("free_car", "free_unit", "make_car", "position", "rand")


def plan(things, thing_map):
    """The operation sequence (op, a, b) for a loaded level."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = []
    for i in range(1, 0x800):
        r = record(i)
        if r[1]:
            live.append((i, r[1], *struct.unpack_from("<hh", r, 4)))
    chosen = []

    def far(e):
        return all(max(abs(e[2] - c[2]), abs(e[3] - c[3])) >= 3 for c in chosen)
    inside = [e for e in live if 0 <= e[2] < 190 and 0 <= e[3] < 190]
    for e in inside:
        if e[1] == 3 and len(chosen) < 12 and far(e):
            chosen.append(e)
    for e in inside:  # units made cars, as the startup does for subtype 6
        if e[1] == 2 and len(chosen) < 18 and far(e):
            chosen.append(e)
    ops = [("position", i, 0) for i, *_ in live[:10]]
    ops.append(("free_car", 0, 0))
    for n, (i, t, x, y) in enumerate(chosen):
        if n % 4 == 1:
            ops.append(("poke", cp.THINGS + i * 0x7c, 3))
        if n % 4 == 2:
            ops.append(("poke", cp.THINGS + i * 0x7c, 4))
        car = struct.unpack_from("<H", record(i), 2)[0]
        if t != 3 or car >= 100:
            ops += [("free_car", 0, 0), ("make_car", i, "free")]
        else:
            ops.append(("make_car", i, car))
        ops.append(("free_car", 0, 0))
    for i, t, *_ in chosen[:4]:
        ops += [("park", i, 0), ("settle", i, 0)]
    for k in range(1, 100):
        ops.append(("poke", CARS + k * 0x28, 1))
    for c100, c101 in ((0, 0), (1, 0), (1, 1), (0, 1)):
        ops += [("poke", CARS + 100 * 0x28, c100), ("poke", CARS + 101 * 0x28, c101), ("free_car", 0, 0)]
    ops.append(("free_unit", 0, 0))
    for k in range(1, 255):
        ops.append(("poke", cp.UNITS + k * 0x78, 1))
    ops.append(("free_unit", 0, 0))
    ops += [("poke", cp.MAP, 0), ("poke", cp.MAP + 1, 0), ("free_unit", 0, 0)]
    ops += [("poke", cp.MAP, 1), ("poke", cp.MAP + 0x78, 0), ("poke", cp.MAP + 0x79, 0), ("free_unit", 0, 0)]
    spare = [e[0] for e in live if e not in chosen][-2:]
    for i, car in zip(spare, (100, 0x150)):
        ops.append(("make_car", i, car))
    ops += [("rand", 0, 0), ("rand", 0, 0)]
    return ops


def guest(ops):
    body = ""
    for op, a, b in ops:
        if op == "poke":
            body += f"movb ${b},{a}\n"
            continue
        if op == "rand":
            body += "movl $0x49a7cc,%ecx\ncall *%ecx\n"
        elif op == "position":
            body += f"movl ${a},%eax\nmovl $0x300000,%edx\nmovl $0x42421c,%ecx\ncall *%ecx\nmovl 0x300000,%eax\n"
        elif op == "make_car" and b == "free":
            # the slot 0x43c664 gives, as the startup passes it (0x447058 case 2 subtype 6)
            body += f"movl $0x43c664,%ecx\ncall *%ecx\nmovl %eax,%edx\nmovl ${a},%eax\nmovl $0x446dcc,%ecx\ncall *%ecx\n"
        else:
            body += f"movl ${a},%eax\nmovl ${b},%edx\nmovl ${ROUTINE[op]},%ecx\ncall *%ecx\n"
        if op in ANSWERS:
            body += "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    return body


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.MAP, 0x12000))
    ops = plan(loaded[:0x3e000], loaded[0x3e000:])
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    seed = f"movl ${SEED},%eax\nmovl $0x49a7f0,%ecx\ncall *%ecx\n"
    data = cp.run_loader(path, level, network, seed + dumps + guest(ops) + dumps)
    size = sum(s for _, s in REGIONS)
    answers = 4 * sum(op in ANSWERS for op, *_ in ops)
    return ops, data[:size], data[size:size + answers], data[size + answers:]


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/cars.cpp").read_text()
    if mutate:
        a = "if (memory.u8(thing(t), 0x446f94) != 3)"
        assert a in source
        source = source.replace(a, "if (memory.u8(thing(t), 0x446f94) != 0x99)")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/cars.hpp"
#include "core/exe.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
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
    ww1::WatcomRand rand;
    rand.seed({SEED});
    std::vector<std::uint8_t> out;
    for (int k = 3; k + 2 < argc; k += 3) {{
        const int op = std::atoi(argv[k]);
        const auto a = static_cast<std::uint32_t>(std::strtoul(argv[k + 1], nullptr, 10));
        const std::string bs = argv[k + 2];
        const auto t = static_cast<std::uint16_t>(a);
        ww1::Passage p;
        switch (op) {{
        case {CODE['free_car']}: p = ww1::free_car(memory); break;
        case {CODE['free_unit']}: p = ww1::free_unit(memory); break;
        case {CODE['make_car']}: {{
            std::uint16_t car;
            if (bs == "free") {{
                const ww1::Passage f = ww1::free_car(memory);
                if (f.unported) {{ p = f; break; }}
                car = static_cast<std::uint16_t>(f.value);
            }} else {{
                car = static_cast<std::uint16_t>(std::stoul(bs));
            }}
            p = ww1::make_car(memory, maps, rand, a, car);
            break;
        }}
        case {CODE['park']}: p = ww1::park_car(memory, maps, t); break;
        case {CODE['settle']}: p = ww1::settle(memory, maps, t); break;
        case {CODE['position']}: p = ww1::thing_position(memory, t); break;
        case {CODE['rand']}: p = {{static_cast<std::uint32_t>(rand.next()), 0}}; break;
        default: memory.w8(a, static_cast<std::uint8_t>(std::stoul(bs)), 0); break;
        }}
        if (p.unported) {{ std::fprintf(stderr, "operation %d unported at %#x\\n", (k - 3) / 3, p.unported); return 3; }}
        if ({' || '.join(f'op == {CODE[n]}' for n in ANSWERS)})
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }}
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "cars")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/crt.hpp").write_text((root / "source/ww1/core/crt.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            if name != "cars":
                (work / "core" / f"{name}.cpp").write_text((root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "core/cars.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        args = [str(v) for op, a, b in ops for v in (CODE[op], a, b)]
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
            print(f"PASS {label}: {kinds}, rand {want_answers[-8:].hex()}")
    print(f"{len(levels) - failures}/{len(levels)} levels match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
