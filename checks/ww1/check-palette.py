#!/usr/bin/env python3
"""Differential check of palette loading (0x41191c, 0x411748) against ww1::PaletteTable.

Original, under the QEMU probe, per archive (opened through 0x4107b8): the palette object [0x4c2c00]
is a stand-in whose SetEntries (vtable +0x18) returns DD_OK. For windowed = 0 then 1 ([0x4c2bf4]),
0x41191c(id) runs for every D3GR entry with a palette (flags bit 0x2000) and one without; after each
call the check records the result and the 1024-byte PALETTEENTRY table at 0x4c2140. Then, with
windowed = 0 and 1, direct calls 0x411748(rgb, first, count) at the range edges, with a synthetic
RGB pattern whose components go above 63 (the 8-bit shift drops the top bits).

Port: one PaletteTable per archive, applied in the same order.

    python3 -I checks/ww1/check-palette.py            # compare
    python3 -I checks/ww1/check-palette.py --mutate   # the port scales by 255/63 instead: must fail
"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

root = Path(__file__).resolve().parents[2]
data_dir = qemu_probe.app / "Data"
PALETTE, PALETTE_VTABLE, SET_ENTRIES = 0x2e0800, 0x2e0840, 0x2e0a00
PATTERN = 0x2e1000
PATTERN_BYTES = bytes((i * 7 + 3) & 0xff for i in range(3 * 256))
# (first, count) for the direct calls: in range, full range, edges, rejected, empty.
DIRECT = [(250, 6), (0, 256), (10, 3), (250, 7), (-1, 2), (256, 0), (255, 1), (40, 0)]


def palette_entries(path):
    d = path.read_bytes()
    count = struct.unpack_from("<I", d, 0)[0]
    found, plain = [], None
    for i in range(count):
        at = struct.unpack_from("<I", d, 4 + 4 * i)[0]
        if d[at:at + 4] != b"D3GR":
            continue
        if d[at + 5] & 0x20:
            found.append(i)
        elif plain is None:
            plain = i
    return found + ([plain] if plain is not None else [])


def original(archive, entries):
    path = data_dir / f"RES.{archive:03d}"
    stubs = qemu_probe.archive_stubs(path)
    qemu_probe.put(SET_ENTRIES, qemu_probe.assemble("xorl %eax,%eax\nret $20"))
    qemu_probe.put(PATTERN, PATTERN_BYTES)
    dump = """movl $0x4c2140,%esi
movl $1024,%ecx
2: lodsb
outb %al,$0xe9
loop 2b
"""
    out4 = "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    body = [f"""movl ${archive},%eax
movl $0x4107b8,%ecx
call *%ecx
movl ${PALETTE_VTABLE},{PALETTE}
movl ${SET_ENTRIES},{PALETTE_VTABLE + 0x18}
movl ${PALETTE},0x4c2c00
"""]
    for windowed in (0, 1):
        body.append(f"movl ${windowed},0x4c2bf4\n")
        for entry in entries:
            body.append(f"movl ${archive << 16 | entry},%eax\nmovl $0x41191c,%ecx\ncall *%ecx\n{out4}{dump}")
        for first, count in DIRECT:
            body.append(f"movl ${PATTERN},%eax\nmovl ${first},%edx\nmovl ${count},%ebx\n"
                        f"movl $0x411748,%ecx\ncall *%ecx\n{dump}")
    return qemu_probe.run("".join(body), stubs=stubs, modules=[path], timeout=600)


def port(archive, entries, mutate=False):
    source = (root / "source/ww1/core/graphics.cpp").read_text()
    if mutate:
        source = source.replace("static_cast<std::uint8_t>(v << 2)", "static_cast<std::uint8_t>(v * 255 / 63)")
    direct = ", ".join(f"{{{f}, {c}}}" for f, c in DIRECT)
    pattern = ", ".join(str(b) for b in PATTERN_BYTES)
    driver = f"""#include "core/graphics.hpp"
#include "core/resources.hpp"
#include <cstdio>
#include <cstdlib>
static void dump(const ww1::PaletteTable& t) {{ std::fwrite(t.entries().data(), 1, 1024, stdout); }}
static void put(unsigned v) {{ unsigned char b[4] = {{(unsigned char)v, (unsigned char)(v >> 8),
    (unsigned char)(v >> 16), (unsigned char)(v >> 24)}}; std::fwrite(b, 1, 4, stdout); }}
int main(int argc, char** argv) {{
    ww1::Resources r = ww1::Resources::open(argv[1]);
    const unsigned archive = std::atoi(argv[2]);
    const std::uint8_t pattern[] = {{{pattern}}};
    const int direct[][2] = {{{direct}}};
    ww1::PaletteTable table;
    for (int windowed = 0; windowed < 2; ++windowed) {{
        for (int i = 3; i < argc; ++i) {{
            bool applied = table.apply(r.entry(ww1::resource_id(archive, std::atoi(argv[i]))), windowed != 0);
            put(applied ? 0 : 1);  // 0x41191c returns 0 after applying, 1 without a palette
            dump(table);
        }}
        for (const auto& d : direct) {{ table.apply(pattern, d[0], d[1], windowed != 0); dump(table); }}
    }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("graphics.hpp", "resources.hpp", "resources.cpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/graphics.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/graphics.cpp",
                        work / "core/resources.cpp"], check=True)
        return subprocess.run([work / "driver", data_dir, str(archive), *map(str, entries)],
                              check=True, capture_output=True).stdout


def main():
    mutate = "--mutate" in sys.argv
    failures = 0
    for archive in (1, 4):
        entries = palette_entries(data_dir / f"RES.{archive:03d}")
        expected = original(archive, entries)
        actual = port(archive, entries, mutate)
        steps = []
        for w in (0, 1):
            steps += [f"windowed {w} 0x41191c(RES.{archive:03d}[{e}])" for e in entries]
            steps += [f"windowed {w} 0x411748(first {f}, count {c})" for f, c in DIRECT]
        if expected == actual:
            print(f"PASS RES.{archive:03d}: {len(entries) - 1} palettes, 1 entry without, "
                  f"{len(DIRECT)} direct calls, windowed and full screen ({len(steps)} steps)")
            continue
        failures += 1
        at = 0
        for step in steps:
            size = 1028 if "0x41191c" in step else 1024
            if expected[at:at + size] != actual[at:at + size]:
                print(f"FAIL RES.{archive:03d}: first difference in {step}")
                break
            at += size
        else:
            print(f"FAIL RES.{archive:03d}: lengths differ (original {len(expected)}, port {len(actual)})")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
