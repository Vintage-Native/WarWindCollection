#!/usr/bin/env python3
"""Differential check of the Watcom CRT rand/srand (0x49a7cc / 0x49a7f0) against ww1::WatcomRand.

The original: under the QEMU probe, the startup's CRT block (state 1 from 0x49e137), then 16 draws;
then for each seed srand(seed) and 16 draws. Each draw writes the 16-bit result and the 32-bit state
read from the block (+0x0c). The port: a small driver compiled against source/ww1/core/crt.hpp writes the
same bytes. The check passes when both byte strings are equal.

    python3 -I checks/ww1/check-rand.py            # compare
    python3 -I checks/ww1/check-rand.py --mutate   # break the port's increment; the check must fail
"""
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

root = Path(__file__).resolve().parents[2]
SEEDS = [0, 1, 2, 12345, 0x7fff, 0x8000, 0x7fffffff, 0x80000000, 0xffffffff, 0xdeadbeef]
DRAWS = 16


def original():
    draw = "\n".join(["""movl $0x49a7cc,%ecx
call *%ecx
outb %al,$0xe9
movb %ah,%al
outb %al,$0xe9
movl 0x61de10,%esi
movl 12(%esi),%eax
movl $4,%ecx
1: outb %al,$0xe9
shrl $8,%eax
loop 1b"""] * DRAWS)
    body = [draw]
    for seed in SEEDS:
        body.append(f"movl ${seed:#x},%eax\nmovl $0x49a7f0,%ecx\ncall *%ecx\n{draw}")
    return qemu_probe.run("\n".join(body) + "\n")


def port(mutate=False):
    header = (root / "source/ww1/core/crt.hpp").read_text()
    if mutate:
        header = header.replace("0x3039U", "0x3038U")
    driver = f"""#include "core/crt.hpp"
#include <cstdio>
#include <cstdint>
static void draw(ww1::WatcomRand& r) {{
    for (int i = 0; i < {DRAWS}; ++i) {{
        int v = r.next();
        std::uint32_t s = r.state();
        unsigned char b[6] = {{(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)s,
                              (unsigned char)(s >> 8), (unsigned char)(s >> 16), (unsigned char)(s >> 24)}};
        std::fwrite(b, 1, 6, stdout);
    }}
}}
int main() {{
    ww1::WatcomRand r;
    draw(r);
    const std::uint32_t seeds[] = {{{", ".join(f"{s:#x}u" for s in SEEDS)}}};
    for (std::uint32_t s : seeds) {{ r.seed(s); draw(r); }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/crt.hpp").write_text(header)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o", work / "driver",
                        work / "driver.cpp"], check=True)
        return subprocess.run([work / "driver"], check=True, capture_output=True).stdout


def main():
    mutate = "--mutate" in sys.argv
    expected = original()
    actual = port(mutate)
    size = 6 * DRAWS * (1 + len(SEEDS))
    if len(expected) != size:
        print(f"FAIL: original wrote {len(expected)} bytes, expected {size}")
        return 1
    if expected != actual:
        first = next(i for i in range(min(len(expected), len(actual))) if expected[i] != actual[i])
        print(f"FAIL: first difference at byte {first} (draw {first // 6}): "
              f"original {expected[first // 6 * 6:first // 6 * 6 + 6].hex()} "
              f"port {actual[first // 6 * 6:first // 6 * 6 + 6].hex()}")
        return 1
    print(f"PASS: {DRAWS * (1 + len(SEEDS))} draws (initial state and {len(SEEDS)} seeds) match")
    return 0


if __name__ == "__main__":
    sys.exit(main())
