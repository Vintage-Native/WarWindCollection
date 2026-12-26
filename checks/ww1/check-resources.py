#!/usr/bin/env python3
"""Differential check of the RES archive open path and entry lookup against ww1::Resources.

Original, per archive RES.00n of the installation, under the QEMU probe with the file as a multiboot
module: 0x4107b8(n) opens it through stand-ins (GetFileAttributesA: exists; CreateFileA writes the
name it is given to port 0xe9; GetFileSize: the file size; CreateFileMappingA; MapViewOfFile: the
module's address). The check reads back slot n at 0x4c29f4 (+0x08 count, +0x0c view, +0x10 table)
and 0x4108b8(n) (open), then calls 0x41094c(n << 16 | i) for every index up to count + 1 (two past
the table's end, which the original does not check) and records each result relative to the view.

Port: ww1::Resources::open on the same directory; ResourceArchive::count and entry_offset.

    python3 -I checks/ww1/check-resources.py            # compare
    python3 -I checks/ww1/check-resources.py --mutate   # the port's table starts at +8: must fail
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
SLOT = 0x4c29f4


def original(n, path):
    count = struct.unpack("<I", path.read_bytes()[:4])[0]
    stubs = qemu_probe.archive_stubs(path, print_name=True)
    out4 = "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    slot = SLOT + 0x14 * n
    body = f"""movl ${n},%eax
movl $0x4107b8,%ecx
call *%ecx
movl ${n},%eax
movl $0x4108b8,%ecx
call *%ecx
{out4}movl {slot + 8},%eax
{out4}movl {slot + 12},%eax
subl {qemu_probe.MODULE0},%eax
{out4}movl {slot + 16},%eax
subl {qemu_probe.MODULE0},%eax
{out4}xorl %edi,%edi
1: movl %edi,%eax
orl ${n << 16},%eax
movl $0x41094c,%ecx
call *%ecx
subl {qemu_probe.MODULE0},%eax
{out4.replace('9:', '8:').replace('9b', '8b')}incl %edi
cmpl ${count + 2},%edi
jb 1b
"""
    return qemu_probe.run(body, stubs=stubs, modules=[path], timeout=600)


def port(mutate=False):
    source = (root / "source/ww1/core/resources.cpp").read_text()
    header = (root / "source/ww1/core/resources.hpp").read_text()
    if mutate:
        header = header.replace("return dword(4 + 4 *", "return dword(8 + 4 *")
    driver = """#include "core/resources.hpp"
#include <cstdio>
#include <cstdint>
static void put(std::uint32_t v) { unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8),
    (unsigned char)(v >> 16), (unsigned char)(v >> 24)}; std::fwrite(b, 1, 4, stdout); }
int main(int, char** argv) {
    ww1::Resources r = ww1::Resources::open(argv[1]);
    for (std::uint32_t n = 0; n < ww1::kResourceArchives; ++n) {
        const ww1::ResourceArchive* a = r.archive(n);
        if (!a) continue;
        put(n); put(r.is_open(n)); put(a->count()); put(0); put(4);
        for (std::uint32_t i = 0; i < a->count() + 2; ++i) put(a->entry_offset(i).value_or(0xffffffffU));
    }
}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/resources.hpp").write_text(header)
        (work / "core/resources.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/resources.cpp"], check=True)
        data = subprocess.run([work / "driver", data_dir], check=True, capture_output=True).stdout
    archives = {}
    at = 0
    while at < len(data):
        n, opened, count, view, table = struct.unpack_from("<5I", data, at)
        at += 20
        offsets = data[at:at + 4 * (count + 2)]
        at += 4 * (count + 2)
        archives[n] = struct.pack("<4I", opened, count, view, table) + offsets
    return archives


def main():
    mutate = "--mutate" in sys.argv
    ported = port(mutate)
    failures = 0
    names = sorted(p for p in data_dir.iterdir() if p.name.upper().startswith("RES.0"))
    if not names:
        print(f"FAIL: no RES.0nn files in {data_dir}")
        return 1
    for path in names:
        n = int(path.name[4:])
        data = original(n, path)
        name_end = data.index(b"\0")
        opened_name = data[:name_end].decode("latin1")
        expected = data[name_end + 1:]
        actual = ported.get(n, b"")
        count = struct.unpack("<I", path.read_bytes()[:4])[0]
        problems = []
        if opened_name != f"RES.{n:03d}":
            problems.append(f"original opened {opened_name!r}")
        if expected != actual:
            first = next((i for i in range(min(len(expected), len(actual))) if expected[i] != actual[i]),
                         min(len(expected), len(actual)))
            problems.append(f"first difference at byte {first} (original {len(expected)} bytes, "
                            f"port {len(actual)})")
        if problems:
            failures += 1
            print(f"FAIL {path.name}: " + "; ".join(problems))
        else:
            print(f"PASS {path.name}: opened as {opened_name}, {count} entries + 2 past the table")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
