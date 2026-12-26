#!/usr/bin/env python3
"""Differential check of three small mission-start routines (TASKS 2.1k5, 2.1k7) against the port:
0x4578bc (ww1::reset_ai_block), 0x4270d0 (ww1::remove_release_events) and 0x47ad88 (ww1::clear_4b99e0).

Original, under the QEMU probe after 0x446a20 loaded a level (as check-level): the AI blocks 0, 3, 8, 9
and the player bytes +0x72 filled with a pattern; queue entries appended after the level's own (thing T,
T + 0x800, T + 0x1000 and other things; kinds 0xf and others; two matches in a row; matches as the last two
entries), then 0x4578bc(0), (3), (8), (9), 0x4270d0(T) and 0x47ad88(), and the state dumped.
Port: the same calls over a ww1::Memory of the state before them.

    python3 -I checks/ww1/check-ai-reset.py            # compare
    python3 -I checks/ww1/check-ai-reset.py --mutate   # 0x4270d0 ignores the kind: must fail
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
BLOCKS = (0, 3, 8, 9)
REGIONS = [(0x4b3ae4, 4), (0x4b99e0, 0x170), (0x5425b8, 0x1a5e), (0x544122, 12 * 0x101)] + \
          [(0x580a80 + 0x7628 * k, 0x7628) for k in BLOCKS] + \
          [(0x4b2660, 4), (0x5044a0, 0x7c * 0x800), (0x57f1ec, 0x400)]
# per run: [0x4b2663], [0x4b2661]; players whose P.+0x70 names a thing (with T.+0x14 patterned)
SWITCHES = {11: (1, 0), 21: (1, 1), 0: (0, 1)}
NAMED = (1, 2, 5, 9, 12)
THING = 0x123


def entries(level_count):
    """(index, thing word, delay, kind) for the appended entries."""
    t = THING
    spec_ = [(t, 0xf), (t + 0x800, 0xf), (t, 3), (t + 1, 0xf), (t + 0x1000, 0xf), (0x7ff, 0xf), (t, 0xf), (t, 0xf)]
    return [(level_count + 1 + k, word, 0x40 + k, kind) for k, (word, kind) in enumerate(spec_)]


def qemu_probe_patch(at, label):
    """Guest code: overwrite the instruction at `at` with mov eax, label; jmp eax."""
    return (f"call 8f\n8: popl %eax\naddl $({label} - 8b),%eax\n"
            f"movb $0xb8,{at}\nmovl %eax,{at + 1}\nmovw $0xe0ff,{at + 5}\n")


def live_things(path, level, network):
    things = cp.run_loader(path, level, network, cp.dump(0x5044a0, 0x7c * 0x800))
    return [i for i in range(1, 0x800) if things[0x7c * i + 1]]


def original(path, level, network):
    head = cp.run_loader(path, level, network, cp.dump(0x4b3ae4, 4))
    count = struct.unpack("<I", head)[0] & 0xff  # the loader sets only the low byte
    live = live_things(path, level, network)
    named = {k: live[(7 * n) % len(live)] for n, k in enumerate(NAMED)}
    added = entries(count)
    body = f"movl ${count + len(added)},0x4b3ae4\n"
    for i, word, delay, kind in added:
        e = 0x5425b8 + 9 * i
        body += f"movw ${word},{e}\nmovw ${delay},{e + 3}\nmovw ${delay},{e + 5}\nmovb ${kind},{e + 7}\nmovb $0x99,{e + 8}\n"
    for k in BLOCKS:
        body += f"movl ${0x580a80 + 0x7628 * k},%edi\nmovl $0x7628,%ecx\nmovl ${0x31 + k},%eax\n7: stosb\naddb $0x2b,%al\nloop 7b\n"
    body += "movl $0x4b99e0,%edi\nmovl $0x170,%ecx\nmovl $0x17,%eax\n7: stosb\naddb $0x2b,%al\nloop 7b\n"
    for k in range(12):  # bits 4 and 8 in a mix; +0x70 names a thing for NAMED
        body += f"movb ${(0x5b, 0xf7, 0x08, 0xff)[k % 4]},{0x544122 + 0x101 * k + 0x72}\n"
        body += f"movw ${named.get(k + 1, 0)},{0x544122 + 0x101 * k + 0x70}\n"
    for t in named.values():
        body += f"movl $0x5a5e9a5d,{0x5044a0 + 0x7c * t + 0x14}\n"
    body += "".join(f"movl ${0x11111111 * (1 + k // 4 % 15)},{0x57f1ec + k}\n" for k in range(0, 0x400, 4))
    on, quick = SWITCHES[level]
    body += f"movb ${quick},0x4b2661\nmovb ${on},0x4b2663\n"
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    body += dumps
    for k in BLOCKS:
        body += f"movl ${k},%eax\nmovl $0x4578bc,%ecx\ncall *%ecx\n"
    body += f"movl ${THING},%eax\nmovl $0x4270d0,%ecx\ncall *%ecx\nmovl $0x47ad88,%ecx\ncall *%ecx\n"
    # 0x41fba3-0x41fc88, with 0x41fc88 patched back
    body += "pushal\nmovl $0x41fba3,%ecx\njmp *%ecx\ntail_done:\npopal\n" + dumps
    data = cp.run_loader(path, level, network, qemu_probe_patch(0x41fc88, "tail_done") + body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size}")
    return data[:size], data[size:]


def port(state, mutate=False):
    things_cpp = (root / "source/ww1/core/things.cpp").read_text()
    if mutate:
        a = "if (memory.u8(e + 7, 0x42710b) != 0xf) continue;"
        assert a in things_cpp
        things_cpp = things_cpp.replace(a, "(void)0;")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    calls = "".join(f"    check(ww1::reset_ai_block(memory, {k}));\n" for k in BLOCKS)
    driver = f"""#include "core/mission_start.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
static void check(const ww1::Passage& p) {{
    if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); std::exit(3); }}
}}
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}{calls}    check(ww1::remove_release_events(memory, {THING}));
    check(ww1::clear_4b99e0(memory));
    check(ww1::release_flagged_players(memory, [](int, std::uint32_t) {{ return false; }}));
    std::fwrite(state.data(), 1, state.size(), stdout);
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                things_cpp if name == "things" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        result = subprocess.run([work / "driver", work / "state.bin"], capture_output=True)
        if result.returncode:
            return None, result.stderr.decode().strip()
    return result.stdout, ""


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    runs = [("LEVELS.DAT 11", levels_dat, 11, False), ("LEVELS.DAT 21", levels_dat, 21, False),
            (maps[0].name, maps[0], 0, True)]
    failures = 0
    for label, path, level, network in runs:
        before, want = original(path, level, network)
        got, error = port(before, mutate)
        if got is None or got != want:
            failures += 1
            if got is None:
                print(f"FAIL {label}: {error}")
            else:
                i = next(n for n in range(len(want)) if want[n] != got[n])
                at = i
                for a, s in REGIONS:
                    if at < s:
                        break
                    at -= s
                print(f"FAIL {label}: differs first at {a + at:#x} (original {want[i]:#04x}, port {got[i]:#04x})")
        else:
            print(f"PASS {label}: {sum(1 for x, y in zip(before, want) if x != y)} bytes changed")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
