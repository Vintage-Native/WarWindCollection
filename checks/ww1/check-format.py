#!/usr/bin/env python3
"""Differential check of the Watcom CRT sprintf 0x49a559 against ww1::format.

Original, under the QEMU probe: for each case the format and any string arguments are placed in
memory, the arguments pushed as 32-bit slots, and sprintf(buffer, format, ...) (cdecl) called; the check
records the returned length and the buffer. Cases: every format WW.EXE passes as a literal, the
conversions RES.000's strings use (%s, %d, and "% t" in help pages), and the edges around them.

Port: ww1::format with the same slots; the length is the result's size.

    python3 -I checks/ww1/check-format.py            # compare
    python3 -I checks/ww1/check-format.py --mutate   # the port ignores the 0 flag: must fail
"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe  # noqa: E402

root = Path(__file__).resolve().parents[2]
BUFFER, DATA = 0x2e0000, 0x300000  # 0x300000-0x3fffff is free (docs/ww1/qemu-probe.md)
NULL = None  # a null pointer for %s

CASES = [
    # formats WW.EXE passes as literals
    ("RES.%03d", [4]), ("LEVEL%02d.LVL", [7]), ("LEVEL%02d.LVL", [123]), ("FPS: %d", [-3]),
    ("X: %d, Y: %d, I: %d, T: %d/%d, O: %d/%d", [1, -2, 3, 4, 5, 6, 7]),
    ("%s %s (Ctrl-F%d)", ["Save", "Game", 5]), ("%s%02d.txt", ["help", 3]),
    ("VIDS\\SH\\SH%01dCH.AVI", [2]), ("VIDS\\SH\\SH%01dCH.AVI", [12]), ("c:\\WW%02d.lbm", [0]),
    ("The instruction at %08lx referenced memory at %08lx\nThe memory could not be %s", [0x401000, 0, "read"]),
    ("Hire %s (%dR)", ["Grunt", 250]), ("%s", [""]), ("open %s%s%s alias SONG", ["a", "b", "c"]),
    # %d / %i / %u
    ("%d", [0]), ("%d", [-1]), ("%d", [0x7fffffff]), ("%d", [-0x80000000]), ("%i", [17]), ("%u", [-1]),
    ("%5d|%-5d|%05d|%+d|% d|%+05d|%-05d", [42, 42, 42, 42, 42, 42, 42]),
    ("%5d|%-5d|%05d|%+d|% d|%+05d", [-42, -42, -42, -42, -42, -42]),
    ("%.3d|%.0d|%.0d|%5.3d|%05.3d|%-5.3d", [7, 0, 1, 7, 7, 7]),
    ("%*d|%-*d|%*d", [6, 1, 6, 2, -6, 3]), ("%.*d|%.*d", [4, 5, -1, 5]),
    ("%ld|%hd|%lu|%Ld", [-5, 70000, 9, 3]),
    # %x / %X / %o
    ("%x|%X|%08x|%#x|%#X|%#x|%#o|%o|%#08x", [255, 255, 255, 255, 255, 0, 8, 8, 255]),
    ("%.0x|%#.0x|%#o", [0, 0, 0]),
    # %c / %s
    ("%c|%3c|%-3c|%03c", [65, 66, 67, 68]), ("%c", [0x141]),
    ("%s|%5s|%-5s|%.2s|%5.2s|%-5.2s|%05s", ["abc"] * 7), ("%s", [NULL]), ("%.0s|", ["abc"]),
    ("%10s|%-10s|", [NULL, NULL]),
    # literal, unknown and odd specs
    ("%%|100%%", []), ("% t|%s", ["x"]), ("%q%d", [5]), ("%z|%s", ["after"]), ("%y%d", [9]),
    ("plain text", []), ("", []), ("%", []), ("ends with %5", []), ("%-+ #0d", [3]),
    ("%+u|% u|%+x", [3, 3, 3]), ("%5%|%-5%", []),
    ("%hu|%hx|%hd|%hd", [-1, 0x12345, 0x8000, 0x7fff]), ("%#.0o|%#5o|%#05o", [0, 8, 8]),
    ("%-05s|%05c|%-05d|%05.1s", ["ab", 65, 7, "xyz"]), ("%05s|%5s", [None, None]), ("[%s]% t%s", [None, "x"]), ("%05s|%03c", ["abc", 68]),
]


def slots(args):
    """The 32-bit stack slots and the strings to place, for the probe."""
    words, strings, at = [], [], DATA + 0x800
    for arg in args:
        if arg is NULL:
            words.append(0)
        elif isinstance(arg, str):
            strings.append((at, arg.encode() + b"\0"))
            words.append(at)
            at += (len(arg) + 16) & ~15
        else:
            words.append(arg & 0xffffffff)
    return words, strings


def original():
    body = []
    for k, (pattern, args) in enumerate(CASES):
        base = DATA + 0x1000 * k
        qemu_probe.put(base, pattern.encode() + b"\0")
        words, strings = slots(args)
        for address, data in strings:
            qemu_probe.put(address + 0x1000 * k, data)
        words = [w + 0x1000 * k if isinstance(a, str) else w for w, a in zip(words, args)]
        pushes = "".join(f"pushl ${w}\n" for w in reversed(words))
        body.append(f"""movl ${BUFFER},%edi
movl $256,%ecx
xorl %eax,%eax
rep stosl
{pushes}pushl ${base}
pushl ${BUFFER}
movl $0x49a559,%eax
call *%eax
addl ${4 * (len(words) + 2)},%esp
movl $4,%ecx
9: outb %al,$0xe9
shrl $8,%eax
loop 9b
movl ${BUFFER},%esi
movl $1024,%ecx
movw $0xe9,%dx
rep outsb
""")
    if len(CASES) * 0x1000 > 0x100000:
        raise RuntimeError("too many cases for the data area")
    data = qemu_probe.run("".join(body), timeout=300)
    return [(struct.unpack_from("<i", data, 1028 * k)[0], data[1028 * k + 4:1028 * k + 1028].split(b"\0")[0])
            for k in range(len(CASES))]


def port(mutate=False):
    source = (root / "source/ww1/core/format.cpp").read_text()
    if mutate:
        source = source.replace("else if (c == '0') spec.zero = true;", "else if (c == '0') {}")

    def cpp_string(text):
        return '"' + "".join(f"\\x{b:02x}" for b in text.encode()) + '"'

    rows = []
    for pattern, args in CASES:
        items = ", ".join("ww1::FormatArg{0, nullptr}" if a is NULL else
                          f"ww1::FormatArg{{1, {cpp_string(a)}}}" if isinstance(a, str) else
                          f"ww1::FormatArg{{{a & 0xffffffff}u, nullptr}}" for a in args)
        rows.append(f"{{{cpp_string(pattern)}, {len(pattern.encode())}, {{{items}}}}}")
    driver = """#include "core/format.hpp"
#include <cstdio>
#include <vector>
struct Case { const char* pattern; std::size_t size; std::vector<ww1::FormatArg> args; };
static const Case cases[] = {
""" + ",\n".join(rows) + """
};
int main() {
    for (const Case& c : cases) {
        const std::string text = ww1::format(std::string_view(c.pattern, c.size), c.args);
        std::printf("%zu\\n", text.size());
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fputc(0, stdout);
    }
}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/format.hpp").write_text((root / "source/ww1/core/format.hpp").read_text())
        (work / "core/format.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp", work / "core/format.cpp"], check=True)
        data = subprocess.run([work / "driver"], check=True, capture_output=True).stdout
    results, at = [], 0
    for _ in CASES:
        end = data.index(b"\n", at)
        size = int(data[at:end])
        results.append((size, data[end + 1:end + 1 + size]))
        at = end + 2 + size
    return results


def main():
    expected = original()
    actual = port("--mutate" in sys.argv)
    failures = 0
    for (pattern, args), want, got in zip(CASES, expected, actual):
        if want == got:
            print(f"PASS {pattern!r} {args}: {want[1].decode('latin1')!r}")
        else:
            failures += 1
            print(f"FAIL {pattern!r} {args}: original {want[0]} {want[1]!r}, port {got[0]} {got[1]!r}")
    print(f"{len(CASES) - failures}/{len(CASES)} formats match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
