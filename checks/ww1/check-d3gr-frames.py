#!/usr/bin/env python3
"""Pixel-exact check of D3GR frame decoding against ww1::d3gr_frame.

Original, under the QEMU probe: the archive is opened through 0x4107b8 (qemu_probe.archive_stubs), the
DirectDraw object [0x4c2b28] is a stand-in whose CreateSurface (vtable +0x18) records the surface
description it is given (+0x04 flags, +0x08 height, +0x0c width, +0x68 caps), and whose surface's Lock
(+0x64) hands out a buffer with a pitch wider than any frame, pre-filled with 0xcd; Unlock (+0x80) does
nothing. For each case 0x4135e4(id, frame) (the sprite surface maker: cache node 0x413538, lookup,
CreateSurface, 0x412dc8 row copy) runs once; the check records its result, the description, and the
buffer's height x width bytes row by row through the pitch.

Port: d3gr_frame(entry, frame) height, width, pixels.

Only frames inside the count are probed here: through the normal draw entry 0x4138b0 the lookup at
0x4138e3 rejects the others before 0x4135e4, which would index its surface cache out of bounds.

    python3 -I checks/ww1/check-d3gr-frames.py            # compare
    python3 -I checks/ww1/check-d3gr-frames.py --mutate   # the port swaps height and width: must fail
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

# (archive, entry, frames): screens, an animation with offsets, 48x48 sprites (flags 0x8001), a strip.
CASES = [
    (4, 5, [0]),
    (4, 0, [0, 1, 41]),
    (4, 4, [0, 1, 2, 11]),
    (4, 10, [0, 1, 13]),
    (1, 3, [0, 1, 2, 3]),
    (1, 13, [0, 31, 63]),
]

DD, DD_VTABLE, SURFACE, SURFACE_VTABLE = 0x2e0000, 0x2e0040, 0x2e0400, 0x2e0440
CREATE, LOCK, UNLOCK = 0x2e0200, 0x2e0600, 0x2e0680
RECORD = 0x2e0f00  # flags, height, width, caps
BUFFER, PITCH = 0x300000, 1024  # 0x300000-0x3fffff is free; 640 < 1024, 480 * 1024 < 1 MB


def direct_draw():
    """Assembly that installs the DirectDraw stand-ins."""
    words = [(DD, DD_VTABLE), (DD_VTABLE + 0x18, CREATE), (SURFACE, SURFACE_VTABLE),
             (SURFACE_VTABLE + 0x64, LOCK), (SURFACE_VTABLE + 0x80, UNLOCK), (0x4c2b28, DD)]
    code = "".join(f"movl ${v:#x},{a:#x}\n" for a, v in words)
    routines = {
        # CreateSurface(this, desc, surface out, outer): stdcall, 4 arguments.
        CREATE: """mov 8(%esp),%eax
mov 4(%eax),%ecx
mov %ecx,0x2e0f00
mov 8(%eax),%ecx
mov %ecx,0x2e0f04
mov 12(%eax),%ecx
mov %ecx,0x2e0f08
mov 0x68(%eax),%ecx
mov %ecx,0x2e0f0c
mov 12(%esp),%eax
movl $0x2e0400,(%eax)
xor %eax,%eax
ret $16""",
        # Lock(this, rect, desc, flags, event): stdcall, 5 arguments.
        LOCK: f"""mov 12(%esp),%eax
movl ${PITCH},0x10(%eax)
movl ${BUFFER},0x24(%eax)
xor %eax,%eax
ret $20""",
        # Unlock(this, pointer): stdcall, 2 arguments.
        UNLOCK: "xor %eax,%eax\nret $8",
    }
    for address, source in routines.items():
        qemu_probe.put(address, qemu_probe.assemble(source))
    return code


def original(archive, cases):
    path = data_dir / f"RES.{archive:03d}"
    stubs = qemu_probe.archive_stubs(path)
    out4 = "movl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
    body = [f"movl ${archive},%eax\nmovl $0x4107b8,%ecx\ncall *%ecx\n", direct_draw()]
    for entry, frames in cases:
        for frame in frames:
            body.append(f"""movl $0,0x2e0f00
movl $0,0x2e0f04
movl $0,0x2e0f08
movl $0,0x2e0f0c
movl ${BUFFER},%edi
movl ${PITCH * 480 // 4},%ecx
movl $0xcdcdcdcd,%eax
rep stosl
movl ${archive << 16 | entry},%eax
movl ${frame},%edx
movl $0x4135e4,%ecx
call *%ecx
{out4}movl 0x2e0f00,%eax
{out4}movl 0x2e0f04,%eax
{out4}movl 0x2e0f08,%eax
{out4}movl 0x2e0f0c,%eax
{out4}movl 0x2e0f04,%edx
movl ${BUFFER},%esi
testl %edx,%edx
jz 3f
cmpl $0,0x2e0f08
je 3f
1: movl 0x2e0f08,%ecx
pushl %esi
2: lodsb
outb %al,$0xe9
loop 2b
popl %esi
addl ${PITCH},%esi
decl %edx
jnz 1b
3:
""")
    return qemu_probe.run("".join(body), stubs=stubs, modules=[path], timeout=600)


def port(mutate=False):
    header = (root / "source/ww1/core/graphics.hpp").read_text()
    source = (root / "source/ww1/core/graphics.cpp").read_text()
    if mutate:
        source = source.replace("f.height = *height;", "f.height = *width;").replace(
            "f.width = *width;", "f.width = *height;")
    driver = """#include "core/graphics.hpp"
#include "core/resources.hpp"
#include <cstdio>
#include <cstdlib>
int main(int, char** argv) {
    ww1::Resources r = ww1::Resources::open(argv[1]);
    for (int i = 2; argv[i]; i += 3) {
        std::uint32_t id = ww1::resource_id(std::atoi(argv[i]), std::atoi(argv[i + 1]));
        auto f = ww1::d3gr_frame(r.entry(id), std::atoi(argv[i + 2]));
        unsigned h = f ? f->height : 0, w = f ? f->width : 0;
        std::printf("%u %u\\n", h, w);
        if (f) std::fwrite(f->pixels.data(), 1, f->pixels.size(), stdout);
    }
}
"""
    args = [str(x) for a, cases in groupby_archive() for e, frames in cases for f in frames for x in (a, e, f)]
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in ("graphics.cpp", "resources.hpp", "resources.cpp"):
            (work / "core" / name).write_text((root / "source/ww1/core" / name).read_text())
        (work / "core/graphics.hpp").write_text(header)
        (work / "core/graphics.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/graphics.cpp",
                        work / "core/resources.cpp"], check=True)
        data = subprocess.run([work / "driver", data_dir, *args], check=True, capture_output=True).stdout
    frames = []
    at = 0
    while at < len(data):
        line_end = data.index(b"\n", at)
        h, w = map(int, data[at:line_end].split())
        at = line_end + 1
        frames.append((h, w, data[at:at + h * w]))
        at += h * w
    return frames


def groupby_archive():
    archives = {}
    for a, e, frames in CASES:
        archives.setdefault(a, []).append((e, frames))
    return sorted(archives.items())


def main():
    ported = iter(port("--mutate" in sys.argv))
    failures = 0
    for archive, cases in groupby_archive():
        data = original(archive, cases)
        at = 0
        for entry, frames in cases:
            for frame in frames:
                result, flags, height, width, caps = struct.unpack_from("<5I", data, at)
                at += 20
                pixels = data[at:at + height * width]
                at += height * width
                h, w, port_pixels = next(ported)
                name = f"RES.{archive:03d}[{entry}] frame {frame}"
                problems = []
                if not result:
                    problems.append("original returned no surface")
                if (height, width) != (h, w):
                    problems.append(f"size original {width}x{height}, port {w}x{h}")
                elif pixels != port_pixels:
                    first = next(i for i in range(len(pixels)) if pixels[i] != port_pixels[i])
                    problems.append(f"first pixel difference at row {first // width}, column {first % width}")
                if problems:
                    failures += 1
                    print(f"FAIL {name}: " + "; ".join(problems))
                else:
                    print(f"PASS {name}: {width}x{height}, surface flags {flags:#x} caps {caps:#x}")
        if at != len(data):
            print(f"FAIL RES.{archive:03d}: {len(data) - at} unexpected trailing bytes")
            failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
