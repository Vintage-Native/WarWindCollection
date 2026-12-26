#!/usr/bin/env python3
"""Differential check of the notice 0x413eb8 and the frame measurement 0x411954 (TASKS 2.1k7) against
ww1::show_notice, ww1::notice_frame_size and ww1::start_closing_notice.

Original, under the QEMU probe: archive slot 1 points at an image of the RES.001 entries the cases ask
for; the three screen routines 0x413c40, 0x413ab4 and 0x413e30 are replaced by stubs that log their tag
and registers at 0x3e0000 (count at +0x100). Per case the notice region 0x4c2b00..0x4c2db0 is patterned,
the inputs are written, the state is dumped, 0x413eb8 is called (or the mission-start sequence
0x41fc8d-0x41fca9 is run), and the state and the log are dumped again.
Port: the same calls over a ww1::Memory of each first dump, with RES.001 from the installation and a
NoticeScreen that records the same log.

    python3 -I checks/ww1/check-notice.py            # compare
    python3 -I checks/ww1/check-notice.py --mutate   # each recorded break must fail
    python3 -I checks/ww1/check-notice.py --grid     # print the reference table for source/ww1/core/verify.cpp
"""
import importlib.util
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
REGIONS = [(0x4b3420, 0x40), (0x4c29e0, 0x40), (0x4c2b00, 0x2b0)]  # 0x4c2b00..0x4c2db0: [0x4c2bf4]..[0x4c2d6a]
NOTICE = (0x4c2b00, 0x2b0)
STATE = sum(s for _, s in REGIONS)
LOG, LOG_SIZE = 0x3e0000, 0x120
ARCHIVE = 0x3c0000
SLOT1 = 0x4c29f4 + 0x14  # +0x0c view, +0x10 table
STUBS = {0x413c40: 0x3e1000, 0x413ab4: 0x3e1100, 0x413e30: 0x3e1200}
INDEXES = [0xb5, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf]

# (label, mission start, id, first, last, repeat, mode, counter, windowed, layer, surface, clock, side)
CASES = [
    ("mission side 0", True, 0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x1234, 0),
    ("mission side 1", True, 0, 0, 0, 0, 0, 0, 0, 1, 0x4c2b28, 0x40, 1),
    ("mission side 2", True, 0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0xfffffff0, 2),
    ("mission side 3", True, 0, 0, 0, 0, 0, 0, 0, 1, 0x4c2b28, 0, 3),
    ("mission side 0, notice showing", True, 0, 0, 0, 0, 0, 1, 0, 0, 0x4c2b28, 0x99, 0),
    ("mission side 2, windowed", True, 0, 0, 0, 0, 0, 1, 1, 1, 0x4c2b28, 0x99, 2),
    ("mission side 2, counter 2", True, 0, 0, 0, 0, 0, 2, 0, 0, 0x4c2b28, 0x99, 2),
    ("mission side 5 (index 0xbe)", True, 0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x7fffffff, 5),
    ("four frames, mode 1", False, 0x800100be, 0, 3, 0xffffffff, 1, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("four frames, mode 2, first 1", False, 0x800100be, 1, 3, 5, 2, 0, 0, 1, 0x4c2b28, 0x100, 0),
    ("first == last, mode 1", False, 0x800100be, 2, 2, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("first == last, mode 2", False, 0x800100bf, 3, 3, 1, 2, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("mode 0, first != last", False, 0x800100be, 0, 3, 2, 0, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("notice showing, layer 0", False, 0x800100be, 3, 0, 1, 2, 1, 0, 0, 0x4c2b28, 0x100, 0),
    ("notice showing, layer 1", False, 0x800100be, 3, 0, 1, 2, 1, 0, 1, 0x4c2b28, 0x100, 0),
    ("notice showing, windowed 2", False, 0x800100be, 3, 0, 1, 2, 1, 2, 1, 0x4c2b28, 0x100, 0),
    ("frame past the count", False, 0x800100be, 4, 4, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("frame past the count, count 1", False, 0x800100b9, 1, 1, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("negative frame", False, 0x800100be, 0xfffffffe, 7, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("entry without flag 0x1000", False, 0x800100b5, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("id 0", False, 0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("counter 3", False, 0x800100bf, 3, 0, 0xffffffff, 1, 3, 0, 0, 0x4c2b28, 0x100, 0),
    ("counter 0x80", False, 0x800100b9, 0, 0, 0, 0, 0x80, 0, 0, 0x4c2b28, 0x100, 0),
    ("counter 0xff", False, 0x800100ba, 0, 0, 0, 0, 0xff, 0, 0, 0x4c2b28, 0x100, 0),
    ("counter 0, windowed", False, 0x800100bb, 0, 0, 0, 0, 0, 1, 0, 0x4c2b28, 0x100, 0),
    ("repeat 0", False, 0x800100bc, 0, 1, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0),
    ("surface 0", False, 0x800100bd, 0, 0, 0x7fffffff, 0, 1, 0, 0, 0, 0x100, 0),
]

# Each entry breaks one line of source/ww1/core/notice.cpp; the check must see a difference.
MUTANTS = [
    ("counter", "static_cast<std::uint8_t>(counter - 1), 0x413f21)", "counter, 0x413f21)"),
    ("delay", "memory.w32(0x4c2d6a, 0x64, 0x413f1b);", "memory.w32(0x4c2d6a, 0x65, 0x413f1b);"),
    ("clock", "memory.u32(0x4c29ec, 0x413f27) + 0x64, 0x413f34);", "memory.u32(0x4c29ec, 0x413f27) + 0x65, 0x413f34);"),
    ("single", "if (first == last) memory.w8(0x4c2d65, 0, 0x413f3f);  // 0x413f39", "(void)0;"),
    ("still", "if (memory.u8(0x4c2d65, 0x413f45) == 0) memory.w32(0x4c2d60, memory.u32(0x4c2d5c, 0x413f4e), 0x413f53);",
     "(void)0;"),
    ("erase-layer", "memory.u8(0x4c2dae, 0x413ed3) ^ counter);", "memory.u8(0x4c2dae, 0x413ed3));"),
    ("draw-layer", "memory.u8(0x4c2dae, 0x413f94) ^ back);", "memory.u8(0x4c2dae, 0x413f94));"),
    ("erase-windowed", "if (counter == 1 && memory.u32(0x4c2bf4, 0x413ec9) == 0) {  // 0x413ec4-0x413ed1",
     "if (counter == 1) {  // 0x413ec4-0x413ed1"),
    ("draw-windowed", "if (back == 1 && memory.u32(0x4c2bf4, 0x413f8b) == 0) {", "if (back == 1) {"),
    ("flag", "if ((byte(5, 0x411998) & 0x10) == 0) return 0;", ""),
    ("negative", "if (static_cast<std::int32_t>(frame) < 0) return 0;  // 0x41199e", ""),
    ("count", "if (static_cast<std::int32_t>(frame) >= static_cast<std::int32_t>(count)) return 0;  // 0x4119a8",
     "if (count == 0xffffffffu) return 0;"),
    ("height", "memory.w16(at + 2, height, 0x4119c6);", "memory.w16(at + 2, width, 0x4119c6);"),
    ("id-zero", "if (id == 0) return 0;  // 0x411968", ""),
    ("table", "const std::uint32_t first = table + 2 * frame;", "const std::uint32_t first = table + frame;"),
    ("measure-at", "                                0x4c2c29));", "                                0x4c2c2b));"),
    ("mode", "memory.w8(0x4c2d65, mode, 0x413f14);", "memory.w8(0x4c2d65, static_cast<std::uint8_t>(mode & 0), 0x413f14);"),
    ("first", "memory.w32(0x4c2d5c, first, 0x413ef1);", "memory.w32(0x4c2d5c, last, 0x413ef1);"),
    ("repeat", "memory.w32(0x4c2d58, repeat, 0x413f2e);", "memory.w32(0x4c2d58, repeat & 0, 0x413f2e);"),
    ("put-back", "memory.w8(0x4c2c24, back, 0x413f80);", "(void)0;"),
]


def archive_image():
    """RES.001's first dword and table up to the last index asked for, with the whole of each entry
    the cases use placed after it and the table rewritten to point at them."""
    res = (cp.data_dir / "RES.001").read_bytes()
    image = bytearray(4 + 4 * (max(INDEXES) + 1))
    image[0:4] = res[0:4]
    for index in INDEXES:
        offset = struct.unpack_from("<I", res, 4 + 4 * index)[0]
        end = struct.unpack_from("<I", res, 4 + 4 * (index + 1))[0] if index + 1 < 277 else len(res)
        here_at = len(image)
        image += res[offset:end]
        struct.pack_into("<I", image, 4 + 4 * index, here_at)
    return bytes(image)


def stub(tag, zero=False):
    zeroing = "xorl %eax,%eax\nxorl %edx,%edx\n" if zero else ""
    return (zeroing + f"""pushl %ebx
pushl %ecx
movl ${LOG},%ecx
movl {LOG + 0x100},%ebx
shll $4,%ebx
addl %ecx,%ebx
movl ${tag},(%ebx)
movl %eax,4(%ebx)
movl %edx,8(%ebx)
incl {LOG + 0x100}
popl %ecx
popl %ebx
ret
""")


def dumps():
    return "".join(cp.dump(a, s) for a, s in REGIONS)


def case_body(n, case):
    _, mission, id_, first, last, repeat, mode, counter, windowed, layer, surface, clock, side = case
    body = f"movl ${NOTICE[0]},%edi\nmovl ${NOTICE[1]},%ecx\nmovl ${0x5b + 7 * n},%eax\n"
    body += "7: stosb\naddb $0x3d,%al\nloop 7b\n"
    body += f"movb ${counter},0x4c2c24\nmovl ${windowed},0x4c2bf4\nmovb ${layer},0x4c2dae\n"
    body += f"movl ${surface},0x4c2c04\nmovl ${clock},0x4c29ec\nmovb ${side},0x4b342e\n"
    body += f"movl $0,{LOG + 0x100}\n" + dumps()
    if mission:  # 0x41fc8d-0x41fca9
        body += ("pushl $0\nmovl $0xffffffff,%ecx\nxorl %eax,%eax\nmovb 0x4b342e,%al\nxorl %ebx,%ebx\n"
                 "xorl %edx,%edx\nsubl $0x7ffeff47,%eax\n")
    else:
        body += f"movl ${id_},%eax\nmovl ${first},%edx\nmovl ${last},%ebx\nmovl ${repeat},%ecx\n"
        body += f"pushl ${mode}\n"
    body += "movl $0x413eb8,%edi\ncall *%edi\naddl $4,%esp\n"
    return body + dumps() + cp.dump(LOG, LOG_SIZE)


def original():
    qemu_probe.put(ARCHIVE, archive_image())
    for routine, at in STUBS.items():
        qemu_probe.put(at, qemu_probe.assemble(stub(routine, zero=routine == 0x413ab4)))
        qemu_probe.jump(routine, at)
    body = f"movl ${ARCHIVE},{SLOT1 + 0xc}\nmovl ${ARCHIVE + 4},{SLOT1 + 0x10}\n"
    body += "".join(case_body(n, case) for n, case in enumerate(CASES))
    data = qemu_probe.run(body, timeout=300)
    per = 2 * STATE + LOG_SIZE
    if len(data) != per * len(CASES):
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {per * len(CASES)}")
    before = [data[n * per:n * per + STATE] for n in range(len(CASES))]
    want = [data[n * per + STATE:(n + 1) * per] for n in range(len(CASES))]
    return before, want


def port(before, source=None):
    if source is None:
        source = (root / "source/ww1/core/notice.cpp").read_text()
    table = ", ".join("{" + ", ".join([("true" if c[1] else "false")] + [f"{v:#x}" for v in c[2:7]]) + "}"
                      for c in CASES)
    regions = ", ".join(f"{{{a:#x}, {s:#x}}}" for a, s in REGIONS)
    driver = f"""#include "core/notice.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace {{
struct Case {{ bool mission; std::uint32_t id, first, last, repeat, mode; }};
const Case kCases[] = {{{table}}};
const std::uint32_t kRegions[][2] = {{{regions}}};

class Log final : public ww1::NoticeScreen {{
public:
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>({LOG_SIZE:#x}, 0);
    std::uint32_t count = 0;
    void record(std::uint32_t tag, std::uint32_t eax, std::uint32_t edx) {{
        for (int k = 0; k < 4; ++k) {{
            bytes[16 * count + k] = static_cast<std::uint8_t>(tag >> (8 * k));
            bytes[16 * count + 4 + k] = static_cast<std::uint8_t>(eax >> (8 * k));
            bytes[16 * count + 8 + k] = static_cast<std::uint8_t>(edx >> (8 * k));
        }}
        ++count;
    }}
    void erase_layer(ww1::Memory&, std::uint32_t surface, std::uint32_t layer) override {{ record(0x413c40, surface, layer); }}
    void build_surfaces(ww1::Memory&) override {{ record(0x413ab4, 0, 0); }}
    void draw(ww1::Memory&, std::uint32_t surface, std::uint32_t layer) override {{ record(0x413e30, surface, layer); }}
}};
}}

int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> states((std::istreambuf_iterator<char>(in)), {{}});
    std::ifstream res_in(argv[2], std::ios::binary);
    std::vector<std::uint8_t> res((std::istreambuf_iterator<char>(res_in)), {{}});
    ww1::Resources resources;
    resources.set(1, ww1::ResourceArchive(res));
    std::vector<std::uint8_t> state({STATE:#x});
    ww1::Memory memory;
    std::uint32_t at = 0;
    for (const auto& r : kRegions) {{
        memory.map(r[0], std::span<std::uint8_t>(state).subspan(at, r[1]));
        at += r[1];
    }}
    Log log;
    for (std::size_t n = 0; n < sizeof kCases / sizeof kCases[0]; ++n) {{
        std::copy(states.begin() + n * {STATE:#x}, states.begin() + (n + 1) * {STATE:#x}, state.begin());
        log.count = 0;
        const Case& c = kCases[n];
        ww1::Passage p = c.mission ? ww1::start_closing_notice(memory, resources, &log)
                                   : ww1::show_notice(memory, resources, c.id, c.first, c.last, c.repeat,
                                                      static_cast<std::uint8_t>(c.mode), &log);
        if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
        for (int k = 0; k < 4; ++k) log.bytes[0x100 + k] = static_cast<std::uint8_t>(log.count >> (8 * k));
        std::fwrite(state.data(), 1, state.size(), stdout);
        std::fwrite(log.bytes.data(), 1, log.bytes.size(), stdout);
    }}
}}
"""
    names = ("passability", "resources", "notice")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "notice" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "states.bin").write_bytes(b"".join(before))
        try:
            subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                            work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names],
                           check=True, capture_output=True)
        except subprocess.CalledProcessError as failure:
            return None, "does not compile: " + failure.stderr.decode().strip().splitlines()[0]
        result = subprocess.run([work / "driver", work / "states.bin", cp.data_dir / "RES.001"], capture_output=True)
        if result.returncode:
            return None, result.stderr.decode().strip()
    per = STATE + LOG_SIZE
    return [result.stdout[n * per:(n + 1) * per] for n in range(len(CASES))], ""


def describe(want, got):
    """Where the first difference is: a region address, or the log."""
    if want[:STATE] != got[:STATE]:
        i = next(n for n in range(STATE) if want[n] != got[n])
        at = i
        for a, s in REGIONS:
            if at < s:
                break
            at -= s
        return f"{a + at:#x} (original {want[i]:#04x}, port {got[i]:#04x})"
    i = next(n for n in range(STATE, len(want)) if want[n] != got[n])
    if i >= STATE + 0x100:
        return (f"log count (original {struct.unpack_from('<I', want, STATE + 0x100)[0]}, "
                f"port {struct.unpack_from('<I', got, STATE + 0x100)[0]})")
    return f"log record {i - STATE:#x} (original {want[i]:#04x}, port {got[i]:#04x})"


def grid(want):
    """The references as a C++ table for source/ww1/core/verify.cpp: per case the inputs, the CRC-32 of the
    notice region afterwards, and the screen calls made (tag, surface, layer), in order."""
    offset = sum(s for a, s in REGIONS if a < NOTICE[0])
    for n, case in enumerate(CASES):
        label, mission, id_, first, last, repeat, mode, counter, windowed, layer, surface, clock, side = case
        log = want[n][STATE:]
        count = struct.unpack_from("<I", log, 0x100)[0]
        calls = ", ".join("{%#x, %#x, %#x}" % struct.unpack_from("<3I", log, 16 * k) for k in range(count))
        crc = zlib.crc32(want[n][offset:offset + NOTICE[1]])
        print(f'        {{"{label}", {"true" if mission else "false"}, {id_:#x}, {first}, {last}, {repeat}, {mode}, '
              f'{counter}, {windowed}, {layer}, {surface:#x}, {clock:#x}, {side}, {crc:#010x}U,')
        print(f"         {{{{{calls}}}}}}},")


def main():
    before, want = original()
    if "--grid" in sys.argv:
        grid(want)
        return 0
    got, error = port(before)
    failures = 0
    if got is None:
        print(f"FAIL: {error}")
        failures = 1
    else:
        for n, case in enumerate(CASES):
            if got[n] != want[n]:
                failures += 1
                print(f"FAIL {case[0]}: {describe(want[n], got[n])}")
        if failures == 0:
            changed = sum(1 for n in range(len(CASES)) for x, y in zip(before[n], want[n][:STATE]) if x != y)
            calls = sum(struct.unpack_from("<I", w, STATE + 0x100)[0] for w in want)
            print(f"{len(CASES)}/{len(CASES)} cases match ({changed} state bytes changed, {calls} screen calls)")
    if "--mutate" in sys.argv:
        wanted = [a for a in sys.argv[1:] if not a.startswith("--")]
        source = (root / "source/ww1/core/notice.cpp").read_text()
        survived = []
        for name, old, new in MUTANTS:
            if wanted and name not in wanted:
                continue
            if source.count(old) != 1:
                print(f"ERROR mutant {name}: its line is not in notice.cpp exactly once")
                return 2
            result, error = port(before, source.replace(old, new))
            if result is None and error.startswith("does not compile"):
                print(f"ERROR mutant {name}: {error}")
                return 2
            if result is not None and result == want:
                survived.append(name)
                print(f"SURVIVED {name}")
            else:
                print(f"detected {name}" + (f" ({error})" if result is None else ""))
        if survived:
            print(f"{len(survived)} mutant(s) survived: {', '.join(survived)}")
            return 1
        print("every mutant is detected")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
