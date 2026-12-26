#!/usr/bin/env python3
"""Differential check of the group routine 0x42b314 (TASKS 2.1k6, part 3; ww1::group_things), over the
scan 0x45ec2c.

Original, under the QEMU probe: the state of checks/ww1/check-scan.py (that of check-ai-evaluate.py), with
T.+0x31 cleared for every thing; then 25 scans (aimed at live things, rectangles up to 17 cells wide,
so groups overlap and later groups overwrite T.+0x31 of earlier members), each passed to 0x42b314.
The guest then walks T.+0x31 of things 1..0x7ff into a buffer (count, values).
Port: the same scans and groups on a ww1::Heap; the same walk.

    python3 -I checks/ww1/check-groups.py            # compare
    python3 -I checks/ww1/check-groups.py --mutate   # the copy keeps the list's order: must fail
    python3 -I checks/ww1/check-groups.py --grid     # the --verify-diff case: its calls and CRC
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

spec = importlib.util.spec_from_file_location("check_scan", here / "check-scan.py")
sc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sc)
ev, cp = sc.ev, sc.cp

root = here.parents[1]
REGIONS = sc.REGIONS
OUT, OUT_SIZE = 0x3c0000, 0x40000


def groups(state, seed, n=25):
    rng = random.Random(seed ^ 0x77)
    rec = ev.things_of(ev.views(state))
    live = [i for i in range(1, 0x800) if rec(i)[1] and rec(i)[0x18] <= 12]
    out = []
    for _ in range(n):
        t = rec(rng.choice(live))
        x, y = struct.unpack_from("<hh", t, 4)
        r = rng.choice([0, 1, 2, 4, 8])
        out.append((t[1], rng.choice([t[0x18], -1]), rng.choice([t[0], -1, -1]), x - r, y - r, x + r, y + r))
    return out


def guest(calls):
    code = "movl $0x5044a0,%edi\nmovl $0x800,%ecx\n7: movl $0,0x31(%edi)\naddl $0x7c,%edi\nloop 7b\n"
    for typ, owner, sub, x0, y0, x1, y1 in calls:
        code += (f"pushl ${y1 & 0xffffffff}\npushl ${x1 & 0xffffffff}\npushl ${y0 & 0xffffffff}\n"
                 f"movl ${typ},%eax\nmovl ${owner & 0xffffffff},%edx\nmovl ${sub & 0xffffffff},%ebx\n"
                 f"movl ${x0 & 0xffffffff},%ecx\nmovl $0x45ec2c,%esi\ncall *%esi\n"
                 "movl $0x42b314,%esi\ncall *%esi\n")
    code += (f"movl ${OUT},%edi\nmovl $0x50451c,%ebx\nmovl $0x7ff,%ebp\n"
             "6: movl %edi,%esi\naddl $4,%edi\nxorl %ecx,%ecx\nmovl 0x31(%ebx),%eax\n"
             "7: testl %eax,%eax\njz 8f\nmovl (%eax),%edx\nmovl %edx,(%edi)\naddl $4,%edi\nincl %ecx\n"
             "movl 4(%eax),%eax\njmp 7b\n8: movl %ecx,(%esi)\naddl $0x7c,%ebx\ndecl %ebp\njnz 6b\n")
    return code


GRID_CALLS = None  # set by --grid: (calls) printed for source/ww1/core/verify.cpp


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, _ = ev.grid(state) if seed is None else ev.plan(state, seed)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    after = cp.run_loader(path, level, network, body + "".join(cp.dump(a, s) for a, s in REGIONS))
    calls = groups(after, 0 if seed is None else seed)
    data = cp.run_loader(path, level, network, body + "".join(cp.dump(a, s) for a, s in REGIONS) +
                         guest(calls) + cp.dump(OUT, OUT_SIZE))
    size = sum(s for _, s in REGIONS)
    return data[:size], calls, sc.lists_of(data[size:], 0x7ff)


MUTANT = ("            const std::uint32_t copy = copy_things(memory, heap, list, 0);  // 0x42b321",
          "            const std::uint32_t copy = copy_things(memory, heap, copy_things(memory, heap, list, 0), 0);")


def port(state, calls, mutate=False):
    source = (root / "source/ww1/core/lists.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    table = ",\n".join("{" + ", ".join(str(x) for x in c) + "}" for c in calls)
    driver = f"""#include "core/lists.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
static const int calls[][7] = {{
{table}}};
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    ww1::Heap heap(memory);
    for (std::uint32_t t = 0; t < 0x800; ++t) memory.w32(0x5044a0 + 0x7c * t + 0x31, 0, 0);
    for (const auto& c : calls) {{
        const ww1::Passage p = ww1::scan_rect(memory, heap, static_cast<std::uint8_t>(c[0]), c[1], c[2], c[3], c[4], c[5], c[6]);
        const ww1::Passage g = ww1::group_things(memory, heap, p.value);
        if (p.unported || g.unported) {{ std::printf("U %x %x\\n", p.unported, g.unported); return 3; }}
    }}
    for (std::uint32_t t = 1; t < 0x800; ++t) {{
        for (std::uint32_t n = memory.u32(0x5044a0 + 0x7c * t + 0x31, 0); n; n = memory.u32(n + 4, 0))
            std::printf("%u ", memory.u32(n, 0));
        std::printf("\\n");
    }}
}}
"""
    files = ("exe", "passability", "heap", "lists")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw", "things", "resources"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in files:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "lists" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin"], capture_output=True, text=True)
    return [[int(x) for x in line.split()] for line in result.stdout.split("\n")[:-1] if not line.startswith("U")], \
        result.returncode


def main():
    if "--grid" in sys.argv:
        import zlib
        _, calls, want = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        flat = b"".join(struct.pack(f"<I{len(x)}I", len(x), *x) for x in want)
        print("calls:", ", ".join("{" + ", ".join(str(v) for v in c) + "}" for c in calls))
        print(f"{sum(1 for x in want if x)} things grouped; CRC-32 of (count, values) per thing 1..0x7ff: "
              f"{zlib.crc32(flat):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in ev.runs():
        total += 1
        state, calls, want = original(path, level, network, seed)
        got, code = port(state, calls, mutate)
        bad = [t for t in range(0x7ff) if t >= len(got) or got[t] != want[t]]
        grouped = sum(1 for x in want if x)
        if bad or code:
            failures += 1
            t = bad[0] if bad else 0
            print(f"FAIL {label}: thing {t + 1}: {want[t][:10]} vs {got[t][:10] if t < len(got) else None}"
                  f" ({len(bad)} differ, exit {code})")
        else:
            print(f"PASS {label}: {len(calls)} groups, {grouped} things grouped")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
