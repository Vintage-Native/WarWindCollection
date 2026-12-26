#!/usr/bin/env python3
"""Differential check of the scenario script's prologue (TASKS 2.1k6, part 6): 0x46060c up to its case
dispatch (ww1::run_scenario_script; the 40 cases are part 7 and report their address).

Original, under the QEMU probe: the state of checks/ww1/check-triggers.py after a short trigger program
(so Ph0, 0x460174, has triggers to free), then [0x4b66ec] in 0..3, the side byte P[1].+0 in 0..9 and
the mission [0x4b66e8] in 0..15 (past the table's 4 x 11 too), and one call of 0x46060c. All 75 entries
of the case table 0x4604e0 point to guest stubs that record the id and resume, and the epilogue 0x4682d3
is patched to resume too (recording 0xffff). Then the same call for each side 0..3 and mission 0..10 in
mode 0 (the dispatch table read for all 44), recording each outcome.
Port: the same program and call. Compared: memory as check-triggers.py compares it (slots, T.+0x51
walked, the rest byte for byte), and the outcome: the epilogue, or the case (the port reports the case
address).

    python3 -I checks/ww1/check-script-start.py            # compare
    python3 -I checks/ww1/check-script-start.py --mutate   # Ph1 subtype 4: must fail
    python3 -I checks/ww1/check-script-start.py --grid     # the --verify-diff case (LEVELS.DAT 11, mode 0, side 1, mission 3)
"""
import importlib.util
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401

spec = importlib.util.spec_from_file_location("check_triggers", here / "check-triggers.py")
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)
ev, cp = ct.ev, ct.cp

root = here.parents[1]
TABLE = 0x4604e0
REGIONS = ct.REGIONS + [(TABLE, 75 * 4)]
ct.REGIONS = REGIONS  # ct.describe walks the regions in this layout
RES, SAVED, SWEEP = 0x3c00f0, 0x3c00f4, 0x3c0800
SWEEP_SETTINGS = [(sd, ms) for sd in range(4) for ms in range(11)]


def settings(seed):
    rng = random.Random(seed ^ 0x6060)
    mode = rng.choice([0, 0, 2, 2, 1, 3])
    side = rng.choice([0, 1, 2, 3, 0, 1, 2, 3, 4, 9])
    mission = rng.choice(list(range(11)) + [11, 15])
    return mode, side, mission


def guest_call(tag=""):
    c = ""
    for i in range(75):
        c += f"call 8f\n8: popl %eax\naddl $(case{tag}_{i} - 8b),%eax\nmovl %eax,{TABLE + 4 * i}\n"
    c += ct.patch(0x4682d3, f"script_end{tag}")
    c += f"movl $0xfffe,{RES}\nmovl %esp,{SAVED}\nmovl $0x46060c,%eax\ncall *%eax\njmp script_resume{tag}\n"
    c += f"script_end{tag}:\n" + f"movl $0xffff,{RES}\njmp script_resume{tag}\n"
    for i in range(75):
        c += f"case{tag}_{i}:\nmovl ${i},{RES}\njmp script_resume{tag}\n"
    c += f"script_resume{tag}:\nmovl {SAVED},%esp\n"
    return c


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, _ = ev.grid(state) if seed is None else ev.plan(state, seed)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    after = cp.run_loader(path, level, network, body + "".join(cp.dump(a, s) for a, s in REGIONS))
    ops = [] if seed is None else ct.program(after, seed)[:40]
    mode, side, mission = (0, 1, 3) if seed is None else settings(seed)
    body += ct.stub() + ct.patch(0x41051c, "log_stub") + ct.guest(ops)
    body += f"movl ${mode},0x4b66ec\nmovb ${side},0x544122\nmovl ${mission},0x4b66e8\n"
    body += "".join(cp.dump(a, s) for a, s in REGIONS)  # the state before the call
    body += guest_call()
    body += f"movl {RES},%eax\nmovl %eax,{SWEEP}\n"
    for k, (sd, ms) in enumerate(SWEEP_SETTINGS):  # the dispatch for every side and mission, mode 0
        body += f"movl $0,0x4b66ec\nmovb ${sd},0x544122\nmovl ${ms},0x4b66e8\n" + guest_call(f"_{k}")
        body += f"movl {RES},%eax\nmovl %eax,{SWEEP + 4 + 4 * k}\n"
    body += f"movl ${mode},0x4b66ec\nmovb ${side},0x544122\nmovl ${mission},0x4b66e8\n"
    body += "".join(cp.dump(a, s) for a, s in REGIONS) + cp.dump(ct.LOGN, 4) + cp.dump(ct.LOG, 8 * 64) + cp.dump(SWEEP, 4 + 4 * len(SWEEP_SETTINGS))
    body += (f"movl 0x2f0ff8,%ecx\nsubl {ct.START},%ecx\nmovl %ecx,{ct.START + 4}\n" + cp.dump(ct.START, 8) +
             f"movl {ct.START},%esi\nmovl {ct.START + 4},%ecx\nmovw $0xe9,%dx\nrep outsb\n")
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    at = 2 * size
    n = struct.unpack_from("<I", data, at)[0]
    log = [struct.unpack_from("<II", data, at + 4 + 8 * i) for i in range(min(n, 64))]
    nres = 1 + len(SWEEP_SETTINGS)
    res = list(struct.unpack_from(f"<{nres}I", data, at + 4 + 8 * 64))
    at += 4 + 8 * 64 + 4 * nres
    start, hsize = struct.unpack_from("<II", data, at)
    heap = data[at + 8:][:hsize]
    return after, ops, (mode, side, mission), (data[size:2 * size], start, heap, log), res


MUTANT = ("value(scan_rect(memory, heap, 2, 0, 5, 0, 0, 0xbf, 0xbf))",
          "value(scan_rect(memory, heap, 2, 0, 4, 0, 0, 0xbf, 0xbf))")


def port(state, ops, setting, mutate=False):
    source = (root / "source/ww1/core/script.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    mode, side, mission = setting
    call = ("\n    { const ww1::Passage p = ww1::script_dispatch(m, heap);"
            " std::fprintf(stderr, \"R %x\\n\", p.unported ? 0xdead0000 | p.unported : p.value); }")
    set_ = lambda md, sd, ms: f"\n    m.w32(0x4b66ec, {md}, 0); m.w8(0x544122, {sd}, 0); m.w32(0x4b66e8, {ms}, 0);"  # noqa: E731
    code = ct.port_code(ops) + set_(mode, side, mission) + call
    for sd, ms in SWEEP_SETTINGS:
        code += set_(0, sd, ms) + call
    code += set_(mode, side, mission)
    return run_port(state, code, source)


def run_port(state, code, source):
    # check-triggers.py's port(), with this script.cpp and stderr parsed for the outcome
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    m.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    driver = f"""#include "core/script.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
static std::uint32_t V(const ww1::Passage& p) {{
    if (p.unported) {{ std::fprintf(stderr, "U %x\\n", p.unported); std::exit(3); }}
    return p.value;
}}
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory m;
{mapping}    ww1::Heap heap(m);
    std::vector<std::uint32_t> log;
    const ww1::MessageSink report = [&](int level, std::uint32_t message) {{
        log.push_back(static_cast<std::uint32_t>(level)); log.push_back(message); return false; }};
    for (std::uint32_t i = 0; i < 50; ++i) m.w32({ct.SLOTS:#x} + 4 * i, 0, 0);
    for (std::uint32_t t = 0; t < 0x800; ++t) {{
        const std::uint32_t T = 0x5044a0 + 0x7c * t;
        m.w32(T + 0x51, 0, 0); m.w32(T + 0x29, 0x800 - t, 0); m.w32(T + 0x2d, 0x5a5a5a5a, 0);
        m.w32(T + 0x10, m.u32(T + 0x10, 0) | 0x800, 0);
    }}
    std::uint32_t chain = 0;
    {code}
    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
    std::vector<std::uint8_t> arena({ct.HEAP_DUMP:#x});
    for (std::uint32_t i = 0; i < arena.size(); ++i) arena[i] = m.u8({ct.HEAP_BASE:#x} + i, 0);
    out.write(reinterpret_cast<const char*>(arena.data()), static_cast<std::streamsize>(arena.size()));
    for (std::uint32_t v : log) std::printf("%u\\n", v);
}}
"""
    files = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block", "heap", "lists", "script", "script_frame", "script_cases")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in files:
            if (root / f"source/ww1/core/{name}.hpp").exists():
                (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "script" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", work / "after.bin"], capture_output=True,
                                text=True, timeout=300)
        if result.returncode:
            return None, result.stderr.strip(), None
        raw = (work / "after.bin").read_bytes()
    size = sum(s for _, s in REGIONS)
    nums = [int(x) for x in result.stdout.split()]
    log = [(nums[i], nums[i + 1]) for i in range(0, len(nums), 2)]
    outcomes = [int(x.split()[0], 16) for x in result.stderr.split("R ")[1:]]
    return (raw[:size], ct.HEAP_BASE, raw[size:], log), "", outcomes


def main():
    if "--grid" in sys.argv:
        import zlib
        before, _, _, dump, res = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        at = sum(s for _, s in REGIONS[:-1])
        table = struct.unpack_from("<75I", before, at)
        outs = [0 if r == 0xffff else table[r] for r in res]
        v = ev.views(dump[0][:at])
        print("outcomes:", ", ".join(f"{o:#x}" for o in outs))
        print(f"CRC-32 of the units after {zlib.crc32(v[0x4ea7a0]):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in ev.runs():
        total += 1
        before, ops, setting, dump, res = original(path, level, network, seed)
        got, err, outcome = port(before, ops, setting, mutate)
        if got is None:
            failures += 1
            print(f"FAIL {label}: port stopped: {err}")
            continue
        at = sum(s for _, s in REGIONS[:-1])
        table = struct.unpack_from("<75I", before, at)  # the guest's table after the call holds its stubs
        dump = (dump[0][:at] + before[at:at + 75 * 4],) + dump[1:]
        def expect(r):
            if r == 0xffff:
                return 0
            return (0 if table[r] == 0x4682d3 else table[r]) if r < 75 else None
        want_outcome = [expect(r) for r in res]
        what = "epilogue" if res[0] == 0xffff else f"id {res[0] + 1} -> {table[res[0]]:#x}"
        cases = len({o for o in want_outcome[1:] if o})
        want, have = ct.describe(dump), ct.describe(got)
        names = ("warnings", "slots", "things", "memory")
        diff = next((n for n, a, b in zip(names, want, have) if a != b), None)
        if diff or outcome != want_outcome:
            failures += 1
            bad = next((k for k, (a, b) in enumerate(zip(want_outcome, outcome)) if a != b), None)
            print(f"FAIL {label} {setting}: {diff or 'outcome'} ({what}; call {bad}: "
                  f"{want_outcome[bad] if bad is not None else ''} vs {outcome[bad] if bad is not None else ''})")
        else:
            print(f"PASS {label} mode/side/mission {setting}: {what}; sweep reached {cases} distinct cases")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
