#!/usr/bin/env python3
"""Differential check of the rectangle scan 0x45ec2c (TASKS 2.1k6, part 2; ww1::scan_rect over the
ported 0x423e58).

Original, under the QEMU probe: the state of checks/ww1/check-ai-evaluate.py (level loaded, 0x415f1c,
lists linked, most units on the map, its pokes), then a series of scans. After each scan the guest
copies the list's values (count first) into a buffer, so lists compare by value and order.
Scans: types 1, 2, 5, 6 (and 0, 3); owner -1, 0..12 or 0x100; subtype -1 or a subtype present on the
level; rectangles of every size up to the whole map, reversed ones (empty), negative starts and ends
beyond 0xff (the cell lookup takes the low bytes); 60% aimed at a live thing (its type, its owner or
-1, its subtype or -1, a rectangle around its cell T.+4/+6).

    python3 -I checks/ww1/check-scan.py            # compare
    python3 -I checks/ww1/check-scan.py --mutate   # owner test ignores -1: must fail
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

spec = importlib.util.spec_from_file_location("check_ai_evaluate", here / "check-ai-evaluate.py")
ev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ev)
cp = ev.cp

root = here.parents[1]
REGIONS = ev.REGIONS
OUT = 0x3c0000  # the guest's output buffer (count, values ...) per scan
OUT_SIZE = 0x20000


def scans(state, seed, n=60):
    rng = random.Random(seed)
    v = ev.views(state)
    rec = ev.things_of(v)
    subs = sorted({rec(i)[0] for i in range(1, 0x800) if rec(i)[1]}) or [0]
    out = []
    live = [i for i in range(1, 0x800) if rec(i)[1] and rec(i)[0x18] <= 12]
    for k in range(n):
        if live and rng.random() < 0.6:  # aimed at a real thing: its type, owner/subtype or -1, its cell
            t = rec(rng.choice(live))
            x, y = struct.unpack_from("<hh", t, 4)
            r = rng.choice([0, 1, 3, 8, 0x20])
            out.append((t[1], rng.choice([t[0x18], t[0x18], -1]), rng.choice([t[0], -1]),
                        x - r, y - rng.choice([0, r]), x + r, y + r))
            continue
        typ = rng.choice([1, 2, 2, 2, 5, 6, 0, 3])
        owner = rng.choice([-1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 0x100])
        sub = rng.choice([-1, -1, -1] + subs[:20])
        shape = rng.random()
        if shape < 0.3:
            x0, y0 = rng.randrange(0xc0), rng.randrange(0xc0)
            x1, y1 = x0, y0
        elif shape < 0.75:
            x0, y0 = rng.randrange(0xc0), rng.randrange(0xc0)
            x1, y1 = x0 + rng.randrange(0x30), y0 + rng.randrange(0x30)
        elif shape < 0.85:
            x0, y0, x1, y1 = 0, 0, 0xbf, 0xbf
        elif shape < 0.92:
            x0, y0 = rng.randrange(-8, 4), rng.randrange(-8, 4)
            x1, y1 = x0 + rng.randrange(12), y0 + rng.randrange(12)
        elif shape < 0.96:
            x0, y0 = rng.randrange(0xf8, 0x100), rng.randrange(0xb0, 0xc0)
            x1, y1 = x0 + rng.randrange(16), y0 + rng.randrange(8)
        else:
            x0, y0 = rng.randrange(0xc0), rng.randrange(0xc0)
            x1, y1 = x0 - rng.randrange(1, 5), y0 + rng.randrange(3)
        out.append((typ, owner, sub, x0, y0, x1, y1))
    return out


def guest(calls):
    code = f"movl ${OUT},%edi\n"
    for typ, owner, sub, x0, y0, x1, y1 in calls:
        code += (f"pushl %edi\npushl ${y1 & 0xffffffff}\npushl ${x1 & 0xffffffff}\npushl ${y0 & 0xffffffff}\n"
                 f"movl ${typ},%eax\nmovl ${owner & 0xffffffff},%edx\nmovl ${sub & 0xffffffff},%ebx\n"
                 f"movl ${x0 & 0xffffffff},%ecx\nmovl $0x45ec2c,%esi\ncall *%esi\npopl %edi\n"
                 "movl %edi,%esi\naddl $4,%edi\nxorl %ecx,%ecx\n"
                 "7: testl %eax,%eax\njz 8f\nmovl (%eax),%edx\nmovl %edx,(%edi)\naddl $4,%edi\nincl %ecx\n"
                 "movl 4(%eax),%eax\njmp 7b\n8: movl %ecx,(%esi)\n")
    return code


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, _ = ev.plan(state, seed)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    after = cp.run_loader(path, level, network, body)
    calls = scans(after, seed)
    body += (f"movl 0x2f0ff8,%eax\nmovl %eax,{ev.SAVE if hasattr(ev, 'SAVE') else 0x3dffc0}\n" + guest(calls) +
             cp.dump(OUT, OUT_SIZE))
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    return data[:size], calls, lists_of(data[size:], len(calls))


def lists_of(buf, n):
    out, at = [], 0
    for _ in range(n):
        c = struct.unpack_from("<I", buf, at)[0]
        out.append(list(struct.unpack_from(f"<{c}I", buf, at + 4)))
        at += 4 + 4 * c
    return out


MUTANT = ("if (owner != -1 && static_cast<std::uint32_t>(owner) != memory.u8(at + 0x18, 0x45ec8d)) continue;",
          "if (static_cast<std::uint32_t>(owner) != memory.u8(at + 0x18, 0x45ec8d)) continue;")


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
    for (const auto& c : calls) {{
        const ww1::Passage p = ww1::scan_rect(memory, heap, static_cast<std::uint8_t>(c[0]), c[1], c[2], c[3], c[4], c[5], c[6]);
        if (p.unported) {{ std::printf("U %x\\n", p.unported); continue; }}
        for (std::uint32_t n = p.value; n; n = memory.u32(n + 4, 0)) std::printf("%u ", memory.u32(n, 0));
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
    return [[int(x) for x in line.split()] if not line.startswith("U") else line
            for line in result.stdout.split("\n")[:-1]], result.returncode


def main():
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in ev.runs():
        total += 1
        state, calls, want = original(path, level, network, seed)
        got, code = port(state, calls, mutate)
        bad = [n for n in range(len(calls)) if n >= len(got) or got[n] != want[n]]
        found = sum(len(x) for x in want)
        if bad or code:
            failures += 1
            n = bad[0] if bad else 0
            print(f"FAIL {label}: scan {calls[n]}: {want[n][:12]} vs {got[n][:12] if n < len(got) else None}"
                  f" ({len(bad)} differ, exit {code})")
        else:
            print(f"PASS {label}: {len(calls)} scans, {found} things listed")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
