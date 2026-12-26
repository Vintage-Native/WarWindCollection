#!/usr/bin/env python3
"""Differential check of the level loader 0x446a20 (to 0x447058) against ww1::read_*_level.

Original, under the QEMU probe with the level file as a multiboot module served through the CRT
(qemu_probe.file_stubs; PeekMessageA: no message; GetFileAttributesA: exists): the calls after the
load proper are replaced by NOPs (0x446c04 call 0x447058, 0x446c09 call 0x448fe0, 0x446c23 call
0x489ab4; TASKS 2.1 and 6.5). Before each load every table is filled with its own byte (0x11, 0x22,
...) so a wrong zeroing shows; [0x4b66ec] selects campaign (0) or network (1). Then 0x446a20(level
in AL, name in EDX) and a dump of every table in REGIONS order.

Port: the same fill, ww1::read_campaign_level / read_network_level, which must return
continues_unported at 0x447058 without reporting an error, and the same dump.

Cases: every campaign level of SCENARIO/LEVELS.DAT that is not EMPTY, and network maps (a sample
of 8; --all for every NETWORK/*.LVL).

    python3 -I checks/ww1/check-level.py            # compare
    python3 -I checks/ww1/check-level.py --mutate   # the port skips 0x446d08: must fail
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

# (address, bytes, LevelTables member)
REGIONS = [
    (0x4da4e0, 8, "base_set"),
    (0x4da4f0, 8, "border_set"),
    (0x4d5b78, 0x4800, "terrain_map"),
    (0x4f1f28, 0x12000, "thing_map"),
    (0x5044a0, 0x3e000, "things"),
    (0x4ea7a0, 0x7788, "units"),
    (0x503f28, 0x578, "houses"),
    (0x4e9800, 0xfa0, "cars"),
    (0x5440f4, 4, "end_marker"),
    (0x5425b8, 0x1a5e, "block_5425b8"),
    (0x4b3ae4, 1, "byte_4b3ae4"),
    (0x4b2768, 4, "dword_4b2768"),
]
DUMP = sum(size for _, size, _ in REGIONS)
NETWORK_FLAG = 0x4b66ec
NAME = 0x1f0000  # the name argument (network games)


def fill_byte(k):
    return 0x11 * (k + 1) & 0xff


def campaign_levels():
    archive = (data_dir / "SCENARIO/LEVELS.DAT").read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    return [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]


def original(path, levels, network):
    stubs = qemu_probe.file_stubs(path)
    stubs["PeekMessageA"] = "xorl %eax,%eax\nret $20"
    stubs["GetFileAttributesA"] = "movl $0x20,%eax\nret $4"
    for call in (0x446c04, 0x446c09, 0x446c23):
        qemu_probe.put(call, b"\x90" * 5)
    qemu_probe.put(NAME, str(path.name).encode() + b"\0")
    body = f"movl ${1 if network else 0},{NETWORK_FLAG}\n"
    for level in levels:
        for k, (address, size, _) in enumerate(REGIONS):
            body += f"movl ${address},%edi\nmovl ${size},%ecx\nmovb ${fill_byte(k)},%al\ncld\nrep stosb\n"
        body += f"movl ${level},%eax\nmovl ${NAME},%edx\nmovl $0x446a20,%ecx\ncall *%ecx\n"
        for address, size, _ in REGIONS:
            body += f"movl ${address},%esi\nmovl ${size},%ecx\nmovw $0xe9,%dx\nrep outsb\n"
    data = qemu_probe.run(body, stubs=stubs, modules=[path], timeout=300)
    return [data[i * DUMP:(i + 1) * DUMP] for i in range(len(levels))]


def port(cases, mutate=False):
    source = (root / "source/ww1/core/level.cpp").read_text()
    if mutate:
        source = source.replace("    mark_border_things(t);\n", "")
    fills = "\n".join(f"    std::memset(&t.{m}, {fill_byte(k)}, sizeof t.{m});" for k, (_, _, m) in enumerate(REGIONS))
    dumps = "\n".join(f"    std::fwrite(&t.{m}, 1, sizeof t.{m}, stdout);" for _, _, m in REGIONS)
    driver = f"""#include "core/level.hpp"
#include <bit>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
static_assert(std::endian::native == std::endian::little, "the dump writes dword_4b2768 in host order");
int main(int argc, char** argv) {{
    auto tables = std::make_unique<ww1::LevelTables>();
    ww1::LevelTables& t = *tables;
    for (int i = 1; i + 2 < argc; i += 3) {{
        std::ifstream in(argv[i], std::ios::binary);
        std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(in)), {{}});
        const bool network = argv[i + 1][0] == 'n';
        const auto level = static_cast<std::uint8_t>(std::stoi(argv[i + 2]));
{fills}
        const ww1::ErrorSink sink = [](int severity, const std::string& message) {{
            std::fprintf(stderr, "report %d: %s\\n", severity, message.c_str());
            return true;
        }};
        const ww1::LevelResult r = network ? ww1::read_network_level(file, level, t, sink)
                                           : ww1::read_campaign_level(file, level, t, sink);
        if (r.status != ww1::LevelStatus::continues_unported || r.next_address != 0x447058) {{
            std::fprintf(stderr, "%s %d: status %d next %#x\\n", argv[i], level, int(r.status), r.next_address);
            return 1;
        }}
{dumps}
    }}
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/level.hpp").write_text((root / "source/ww1/core/level.hpp").read_text())
        (work / "core/level.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/level.cpp"], check=True)
        args = [str(a) for path, network, level in cases for a in (path, "n" if network else "c", level)]
        data = subprocess.run([work / "driver", *args], check=True, capture_output=True).stdout
    return [data[i * DUMP:(i + 1) * DUMP] for i in range(len(cases))]


def describe(expected, actual):
    first = next((i for i in range(min(len(expected), len(actual))) if expected[i] != actual[i]), None)
    if first is None:
        return f"lengths differ (original {len(expected)}, port {len(actual)})"
    at = first
    for address, size, member in REGIONS:
        if at < size:
            return f"first difference in {member} ({address:#x}) at +{at:#x} " \
                   f"(original {expected[first:first + 4].hex()}, port {actual[first:first + 4].hex()})"
        at -= size
    return f"lengths differ (original {len(expected)}, port {len(actual)})"


def main():
    mutate = "--mutate" in sys.argv
    levels_dat = data_dir / "SCENARIO/LEVELS.DAT"
    levels = campaign_levels()
    maps = sorted((data_dir / "NETWORK").glob("*.LVL"))
    if "--all" not in sys.argv:
        maps = maps[::max(1, len(maps) // 8)][:8]
    cases = [(levels_dat, False, n) for n in levels] + [(p, True, 1) for p in maps]
    ported = port(cases, mutate)
    # One guest per level: a second load in the same guest stalls the probe (CRT stream state).
    expected = [original(levels_dat, [n], False)[0] for n in levels]
    for path in maps:
        expected += original(path, [1], True)
    failures = 0
    for (path, network, level), want, got in zip(cases, expected, ported):
        name = f"NETWORK/{path.name}" if network else f"LEVELS.DAT {level}"
        if want == got:
            print(f"PASS {name}")
        else:
            failures += 1
            print(f"FAIL {name}: {describe(want, got)}")
    print(f"{len(cases) - failures}/{len(cases)} levels match ({DUMP} bytes each)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
