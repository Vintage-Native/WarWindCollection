#!/usr/bin/env python3
"""Differential check of the thing helpers (TASKS 2.1d) against source/ww1/core/things.cpp:
0x43b77c (2x2 link), 0x44b99c (house link), 0x44a778 (house unlink), 0x42b3c0 (race of a subtype),
0x4562b0 (script-table test), 0x42b344 (unit state), 0x424204 (flag operation), 0x426ef8 (event append).

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), the state dumped, then one
sequence: cars and type-4 things unlinked from their four cells (0x4253ec) and linked again by 0x43b77c;
houses unlinked by 0x44a778 and linked again by 0x44b99c; the race of every live thing and of a free
record given each subtype 0-255; script-table entries written and tested (also a thing number above
0xffff); unit states set (0x72, others, 0x172); flag operations 0-3 on +0x10; events appended, then the
count set to 0x2ec and three more appended, the last of which overflows. The overflow calls the
resource lookup 0x41094c and the reporter 0x41051c; the guest replaces both (0x41094c returns its
argument, 0x41051c stores its message and level at 0x300000) and the port's MessageSink does the same.
The race and script answers (EAX) and the final state are dumped.

Port: the same sequence over a ww1::Memory of the dumped state.

    python3 -I checks/ww1/check-things.py            # compare
    python3 -I checks/ww1/check-things.py --mutate   # the port's race table maps 0x42 to 1: must fail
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
from core_driver import build_driver

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
SCRIPTS = 0x4b6594
REPORT = 0x300000
# the event queue with entry 0x2ee (1-based, 9 bytes each)
REGIONS = [(a, 0x1a67 if a == cp.EVENTS else s) for a, s in cp.REGIONS] + [(0x57a990, 0x4800), (SCRIPTS, 0x8c),
                                                                          (REPORT, 8)]
ROUTINE = {"unlink": 0x4253ec, "link2x2": 0x43b77c, "unlink_house": 0x44a778, "link_house": 0x44b99c,
           "race": 0x42b3c0, "scripted": 0x4562b0, "state": 0x42b344, "flag": 0x424204, "event": 0x426ef8}
CODE = {name: k for k, name in enumerate(list(ROUTINE) + ["poke"])}
ANSWERS = ("race", "scripted")


def plan(things, thing_map):
    """The operation sequence (op, a, b, c) for a loaded level."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = []
    for i in range(1, 0x800):
        r = record(i)
        if r[1]:
            live.append((i, r[1], *struct.unpack_from("<hh", r, 4)))
    free = [i for i in range(0x7ff, 0, -1) if not record(i)[1]]
    chosen = []

    def far(e, gap):
        return all(max(abs(e[2] - c[2]), abs(e[3] - c[3])) >= gap for c in chosen)
    ops = []
    # houses first, 8 cells apart (the widest footprint is below that)
    houses = [e for e in live if e[1] == 1 and 0 <= e[2] < 184 and 0 <= e[3] < 184]
    for e in houses:
        if len([c for c in chosen if c[1] == 1]) < 6 and far(e, 8):
            chosen.append(e)
    squares = [e for e in live if e[1] in (3, 4) and 0 <= e[2] < 190 and 0 <= e[3] < 190]
    for e in squares:
        if len([c for c in chosen if c[1] != 1]) < 10 and far(e, 8):
            chosen.append(e)
    for i, t, x, y in chosen:
        if t == 1:
            ops += [("unlink_house", i, 0, 0), ("link_house", i, x, y)]
        else:
            ops += [("unlink", i, x + dx, y + dy) for dx in (0, 1) for dy in (0, 1)] + [("link2x2", i, x, y)]
    ops += [("race", i, 0, 0) for i, *_ in live[:150]]
    if free:
        spare = free[0]
        for s in range(256):
            ops += [("poke", cp.THINGS + spare * 0x7c, s, 0), ("race", spare, 0, 0)]
    # script table: entries 0-4 and 13 name live things with bytes +6/+7 in each combination
    named = [i for i, *_ in live[:6]]
    for n, (entry, (b6, b7)) in enumerate(zip((0, 1, 2, 3, 4, 13), ((0, 0), (1, 0), (0, 1), (2, 3), (0, 0), (0, 9)))):
        if n < len(named):
            at = SCRIPTS + 10 * entry
            ops += [("poke", at, named[n] & 0xff, 0), ("poke", at + 1, named[n] >> 8, 0),
                    ("poke", at + 6, b6, 0), ("poke", at + 7, b7, 0)]
    ops += [("scripted", i, 0, 0) for i, *_ in live[:12]]
    if named:
        ops.append(("scripted", named[1 % len(named)] | 0x10000, 0, 0))
    # unit states: things whose record is a unit slot
    users = [i for i, t, *_ in live if t in (2, 3) and struct.unpack_from("<H", record(i), 2)[0] < 0xff][:12]
    for n, i in enumerate(users):
        ops.append(("state", i, (0x72, 3, 0x172, 0)[n % 4], 0))
    for n, (i, *_) in enumerate(live[:8] * 2):  # twice: a second xor clears what the first set
        ops.append(("flag", cp.THINGS + i * 0x7c + 0x10, (0x80000001, 0x10, 0x2, 0xffff0000)[n % 4], n % 4))
    for n, (i, *_) in enumerate(live[:6]):
        ops.append(("event", i, 10 * n + 1, n % 3))
    ops += [("poke", cp.COUNT + k, v, 0) for k, v in enumerate((0xec, 2, 0, 0))]
    for n, (i, *_) in enumerate(live[:3]):
        ops.append(("event", i, 0x100 + n, 1))
    return ops


def guest(ops):
    # 0x41094c: return the ID; 0x41051c: message to REPORT, level to REPORT+4
    body = "".join(f"movb ${b},{0x41094c + k}\n" for k, b in enumerate(b"\xc3"))
    stub = b"\x8b\x44\x24\x08\xa3" + struct.pack("<I", REPORT) + b"\x8b\x44\x24\x04\xa3" + struct.pack("<I", REPORT + 4) + b"\xc3"
    body += "".join(f"movb ${b},{0x41051c + k}\n" for k, b in enumerate(stub))
    body += f"movl $0,{REPORT}\nmovl $0,{REPORT + 4}\n"
    return body


def sequence(ops):
    body = ""
    for op, a, b, c in ops:
        if op == "poke":
            body += f"movb ${b},{a}\n"
            continue
        if op in ("unlink", "link2x2"):
            body += f"movl ${a},%eax\nmovb ${b},%dl\nmovb ${c},%bl\n"
        else:
            body += f"movl ${a},%eax\nmovl ${b},%edx\nmovl ${c},%ebx\n"
        body += f"movl ${ROUTINE[op]},%ecx\ncall *%ecx\n"
        if op in ANSWERS:
            body += "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    return body


def original(path, level, network):
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.MAP, 0x12000))
    ops = plan(loaded[:0x3e000], loaded[0x3e000:])
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, guest(ops) + dumps + sequence(ops) + dumps)
    size = sum(s for _, s in REGIONS)
    answers = 4 * sum(op in ANSWERS for op, *_ in ops)
    return ops, data[:size], data[size:size + answers], data[size + answers:]


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/things.cpp").read_text()
    if mutate:
        a = "if (s == 0x42) return 0;"
        assert a in source
        source = source.replace(a, "if (s == 0x42) return 1;")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/things.hpp"
#include "core/cell_chains.hpp"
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
    const ww1::MessageSink report = [&](int level, std::uint32_t message) {{
        memory.w32({REPORT:#x}, message, 0);
        memory.w32({REPORT + 4:#x}, static_cast<std::uint32_t>(level), 0);
        return false;
    }};
    std::vector<std::uint8_t> out;
    for (int k = 3; k + 3 < argc; k += 4) {{
        const int op = std::atoi(argv[k]);
        const auto a = static_cast<std::uint32_t>(std::strtoul(argv[k + 1], nullptr, 10));
        const auto b = static_cast<std::uint32_t>(std::strtoul(argv[k + 2], nullptr, 10));
        const auto c = static_cast<std::uint32_t>(std::strtoul(argv[k + 3], nullptr, 10));
        const auto a16 = static_cast<std::uint16_t>(a);
        ww1::Passage p;
        switch (op) {{
        case {CODE['unlink']}: p = ww1::unlink(memory, maps, a16, static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(c)); break;
        case {CODE['link2x2']}: p = ww1::link_2x2(memory, maps, a16, static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(c)); break;
        case {CODE['unlink_house']}: p = ww1::unlink_house(memory, maps, a16); break;
        case {CODE['link_house']}: p = ww1::link_house(memory, maps, a16, static_cast<std::uint16_t>(b), static_cast<std::uint16_t>(c)); break;
        case {CODE['race']}: p = ww1::race_of(memory, a16); break;
        case {CODE['scripted']}: p = ww1::scripted(memory, a); break;
        case {CODE['state']}: p = ww1::set_unit_state(memory, a16, static_cast<std::uint16_t>(b)); break;
        case {CODE['flag']}: p = ww1::flag_op(memory, a, b, static_cast<std::uint8_t>(c)); break;
        case {CODE['event']}: p = ww1::add_event(memory, a16, static_cast<std::uint16_t>(b), static_cast<std::uint8_t>(c), report); break;
        default: memory.w8(a, static_cast<std::uint8_t>(b), 0); break;
        }}
        if (p.unported) {{ std::fprintf(stderr, "operation %d unported at %#x\\n", (k - 3) / 4, p.unported); return 3; }}
        if (op == {CODE['race']} || op == {CODE['scripted']})
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }}
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        build_driver(work, driver, things=source)
        (work / "state.bin").write_bytes(state)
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
            print(f"FAIL {label}: answer {k} differs")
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
