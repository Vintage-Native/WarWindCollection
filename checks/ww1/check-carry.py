#!/usr/bin/env python3
"""Differential check of the carry-over routines (TASKS 2.1g) against source/ww1/core/carry_over.cpp:
0x44b910 (free house), 0x424264 (new thing), 0x426cfc (carried item), 0x469474 (restore a carried
unit), 0x469884 (fill the carry-over placeholders).

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), then synthetic campaign
state written (0x5e0bb0..0x5e1cfc from real unit and thing records of the level, with carried items of
marked and unmarked subtypes; slot dwords 0x4b6f20 and 0x4b6f40), the state dumped, then one
sequence: new things of types 0-9 and a carried item; placeholder marks T.+0x18 (0x59..0x65) on units;
0x469884 (restores into the slots); 0x469474 directly in mode 1 and mode 0; the slot units cleared,
more marks and 0x469884 again (unlinks and erases); finally the house and thing tables filled and the
free house and new thing queries run into their overrun ends (house 200 = thing 0's first word,
things 0x800 and 0x801 past the table). Every answer (EAX) and the final state are dumped.

Port: the same sequence over a ww1::Memory of the dumped state.

    python3 -I checks/ww1/check-carry.py            # compare
    python3 -I checks/ww1/check-carry.py --mutate   # the port keeps T.+0x18 on restore: must fail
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
HOUSES, CARS, LIST = 0x503f28, 0x4e9800, 0x4b26d0
CAMPAIGN, SLOTS = 0x5e0bb0, 0x4b6f20
SLOT_USED, SLOT_UNITS, CARRIED = 0x4b6f20, 0x4b6f40, 0x4b6f64
BLOB = 0x300000
# houses and things (with things 0x800, 0x801) run up to the event queue
REGIONS = [(HOUSES, cp.EVENTS - HOUSES), (CARS, cp.MAP + 0x12000 - CARS), (0x57a990, 0x4800), (cp.EVENTS, 0x1a5e),
           (cp.COUNT, 4), (LIST, 2), (CAMPAIGN, 0x1150), (SLOTS, 0x144), (0x4b3b08, 0x2130)]
ROUTINE = {"free_house": 0x44b910, "new_thing": 0x424264, "new_item": 0x426cfc, "restore": 0x469474,
           "place": 0x469884}
CODE = {name: k for k, name in enumerate(list(ROUTINE) + ["poke"])}
ANSWERS = ("free_house", "new_thing", "new_item", "restore")


def campaign(things, units):
    """The campaign blob (0x5e0bb0, 0x1150 bytes) and the slot dwords, from the level's records."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    people = [i for i in range(1, 0x800) if record(i)[1] == 2 and struct.unpack_from("<H", record(i), 2)[0] < 0xff]
    others = [i for i in range(1, 0x800) if record(i)[1] not in (0, 2)]
    blob = bytearray(0x1150)

    def unit_of(i):
        u = struct.unpack_from("<H", record(i), 2)[0]
        return bytearray(units[u * 0x78:(u + 1) * 0x78])
    marked, unmarked = (1, 2, 9, 0xc), (0, 7, 8)
    for k in range(9):  # slots 0-7 and (k = 8) the mode-1 records
        if not people:
            break
        i = people[(5 * k) % len(people)]
        u, t = unit_of(i), bytearray(record(i))
        struct.pack_into("<H", u, 0x16, (0, 0x123, 0x77, 0)[k % 4] if k % 3 else 0x55)
        struct.pack_into("<H", u, 0x18, (0x66, 0, 0x99)[k % 3])
        t[0x18] = (0x5a, 0x30, 0x64, 0)[k % 4]
        u[0x24] = 0xff  # 0x469696 keeps only bits 0-2 and 6-7
        if k < 8:
            at = 0x5e14e0 - CAMPAIGN + 0x78 * k
            blob[at:at + 0x78] = u
            at = 0x5e18a0 - CAMPAIGN + 0x7c * k
            blob[at:at + 0x7c] = t
        else:
            blob[0x5e1468 - CAMPAIGN:0x5e1468 - CAMPAIGN + 0x78] = u
            blob[0x5e1c80 - CAMPAIGN:0x5e1c80 - CAMPAIGN + 0x7c] = t
    for n in range(18):  # carried items: 2k, 2k+1 for slots 0-7, then the mode-1 two
        base = 0x5e0ca8 + 0x7c * n if n < 16 else (0x5e0bb0, 0x5e0c2c)[n - 16]
        item = bytearray(record(others[n % len(others)])) if others else bytearray(0x7c)
        item[0] = (marked + unmarked)[n % 7]
        struct.pack_into("<H", item, 0x19, 0x100 + n)
        blob[base - CAMPAIGN:base - CAMPAIGN + 0x7c] = item
    used = [1, 1, 0, 1, 0, 1, 1, 0]
    slot_units = [0, 0, 1, 0, 1, 1, 0, 1]
    assert len(blob) == 0x1150
    return bytes(blob), used, slot_units


def plan(things, thing_map):
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = [i for i in range(1, 0x800) if record(i)[1]]
    people = [i for i in live if record(i)[1] == 2 and struct.unpack_from("<H", record(i), 2)[0] < 0xff
              and 0 <= struct.unpack_from("<h", record(i), 4)[0] < 192 and 0 <= struct.unpack_from("<h", record(i), 6)[0] < 192]
    ops = [("free_house", 0, 0, 0, 0)] + [("new_thing", t, 0, 0, 0) for t in range(10)]
    ops += [("new_item", 9, 10, 20, 0x1234), ("new_item", 0, 200, 255, 0xffff)]
    marks = (0x5a, 0x64, 0x59, 0x65, 0x60, 0x5f, 0x63, 0x5a)
    for n, i in enumerate(people[:16]):
        ops.append(("poke", cp.THINGS + i * 0x7c + 0x18, marks[n % len(marks)], 0, 0))
    ops.append(("place", 0, 0, 0, 0))
    if len(people) > 18:
        ops += [("restore", 2, people[17], 1, 0), ("restore", 3, people[18], 0, 0), ("restore", 7, people[16], 0, 0)]
    ops += [("poke", SLOT_UNITS + 4 * k, 0, 0, 0) for k in range(8)]
    for n, i in enumerate(people[19:27]):
        ops.append(("poke", cp.THINGS + i * 0x7c + 0x18, marks[n % len(marks)], 0, 0))
    ops.append(("place", 0, 0, 0, 0))
    # overrun ends
    ops += [("poke", HOUSES + 7 * h, 1, 0, 0) for h in range(1, 200)]
    ops += [("free_house", 0, 0, 0, 0), ("poke", cp.THINGS, 1, 0, 0), ("free_house", 0, 0, 0, 0), ("poke", cp.THINGS, 0, 0, 0)]
    # every record taken (erased ones too): the type byte of each set
    ops += [("poke", cp.THINGS + i * 0x7c + 1, 5, 0, 0) for i in range(1, 0x800)]
    ops += [("new_thing", 5, 0, 0, 0)] * 3
    return ops


def guest(ops):
    body = ""
    for op, a, b, c, d in ops:
        if op == "poke":
            body += f"movb ${b},{a}\n"
            continue
        body += f"movl ${a},%eax\nmovl ${b},%edx\nmovl ${c},%ebx\nmovl ${d},%ecx\nmovl ${ROUTINE[op]},%esi\ncall *%esi\n"
        if op in ANSWERS:
            body += "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    return body


def setup(things, units):
    blob, used, slot_units = campaign(things, units)
    qemu_probe.put(BLOB, blob)
    body = f"movl ${BLOB},%esi\nmovl ${CAMPAIGN},%edi\nmovl ${len(blob)},%ecx\ncld\nrep movsb\n"
    body += "".join(f"movl ${v},{SLOT_USED + 4 * k}\n" for k, v in enumerate(used))
    body += "".join(f"movl ${v},{SLOT_UNITS + 4 * k}\n" for k, v in enumerate(slot_units))
    return body


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.UNITS, 0x7788) + cp.dump(cp.MAP, 0x12000))
    things, units, thing_map = loaded[:0x3e000], loaded[0x3e000:0x3e000 + 0x7788], loaded[0x3e000 + 0x7788:]
    ops = plan(things, thing_map)
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, setup(things, units) + dumps + guest(ops) + dumps)
    size = sum(s for _, s in REGIONS)
    answers = 4 * sum(op in ANSWERS for op, *_ in ops)
    return ops, data[:size], data[size:size + answers], data[size + answers:]


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/carry_over.cpp").read_text()
    if mutate:
        a = "fill(memory, T + 0x19, 0x7c - 0x19, 0x46963f);"
        assert a in source
        source = source.replace(a, "fill(memory, T + 0x18, 0x7c - 0x18, 0x46963f);")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/carry_over.hpp"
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
{mapping}    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_offset}, 0x4800);
    std::vector<std::uint8_t> out;
    for (int k = 3; k + 4 < argc; k += 5) {{
        const int op = std::atoi(argv[k]);
        std::uint32_t v[4];
        for (int i = 0; i < 4; ++i) v[i] = static_cast<std::uint32_t>(std::strtoul(argv[k + 1 + i], nullptr, 10));
        ww1::Passage p;
        switch (op) {{
        case {CODE['free_house']}: p = ww1::free_house(memory); break;
        case {CODE['new_thing']}: p = ww1::new_thing(memory, static_cast<std::uint8_t>(v[0])); break;
        case {CODE['new_item']}: p = ww1::new_item(memory, static_cast<std::uint8_t>(v[0]), static_cast<std::uint8_t>(v[1]), static_cast<std::uint8_t>(v[2]), static_cast<std::uint16_t>(v[3])); break;
        case {CODE['restore']}: p = ww1::restore_unit(memory, v[0], static_cast<std::uint16_t>(v[1]), v[2]); break;
        case {CODE['place']}: p = ww1::place_carried(memory, maps); break;
        default: memory.w8(v[0], static_cast<std::uint8_t>(v[1]), 0); break;
        }}
        if (p.unported) {{ std::fprintf(stderr, "operation %d unported at %#x\\n", (k - 3) / 5, p.unported); return 3; }}
        if ({' || '.join(f'op == {CODE[n]}' for n in ANSWERS)})
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }}
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "cars", "carry_over")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/crt.hpp").write_text((root / "source/ww1/core/crt.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            if name != "carry_over":
                (work / "core" / f"{name}.cpp").write_text((root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "core/carry_over.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        args = [str(v) for op, *rest in ops for v in (CODE[op], *rest)]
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
            print(f"PASS {label}: {kinds}, answers {[struct.unpack_from('<I', want_answers, k)[0] for k in range(0, len(want_answers), 4)][:24]}")
    print(f"{len(levels) - failures}/{len(levels)} levels match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
