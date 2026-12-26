#!/usr/bin/env python3
"""Differential check of the scenario script's list helpers (TASKS 2.1k6, part 1): 0x41056c, 0x45e500,
0x45ea50, 0x45ea84, 0x45eb10, 0x45eb40, 0x415dec, 0x45e534, 0x45ebd0 (source/ww1/core/lists, core/heap).

Both sides run the same random program over 64 pointer slots at 0x3c0000: build thing lists and
argument chains of every kind (1 thing list, 3 an 8-byte block, 4 a word pair, 5 a nested chain, 0, 2
and 6 plain), copy, append, find, free. The original runs under the QEMU probe after a level load
(its CRT heap is the probe's malloc stand-in); the port runs on a ww1::Heap. Each side then dumps its
heap and the slots, and one walker here turns every slot into values (lists walked, blocks read,
nested chains followed; a value outside the heap printed raw), so heap addresses never compare.
The registers the original leaves stale (0x45eb10's ESI, 0x45e534's EDI/EBP) get marker values.

    python3 -I checks/ww1/check-lists.py            # compare 8 programs
    python3 -I checks/ww1/check-lists.py --mutate   # 0x45eb10 keeps the order: must fail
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

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
SLOTS, NSLOT, RESULT = 0x3c0000, 64, 0x3c0100  # slots 0..63; 0x3c0100: results of finds and copies
NRES = 64
START = 0x3c0400  # the guest's heap cursor before the program
HEAP_BASE = 0x10000000  # ww1::Heap::kBase


def program(seed, length=160):
    """A list of operations. Slot types and emptiness are tracked exactly, so every op is well formed:
    a copy of an empty list (it returns the marker ESI) goes to the results, and an argument copy
    whose source holds an empty thing list (its node takes the marker EDI or EBP) is only described."""
    rng = random.Random(seed)
    kind_of = {}  # slot -> 'things' | 'args' | 'marked' (an args copy holding markers); absent/None = empty
    filled = set()  # thing slots with at least one node
    marks = {}  # args slot -> holds an empty kind-1 list (directly or nested)
    ops, res = [], 0
    # Prelude: slot 0 = [5: [1: list, 1: list], 1: empty], copied into slot 3. The nested copy sets
    # its own EBP and EDI; the outer empty list must still take the caller's EDI (0x45e534 saves both).
    ops += [("push", 1, 7), ("push", 1, 8), ("push", 2, 9), ("arg_things", 4, 1, True), ("arg_things", 4, 2, False),
            ("arg_things", 0, None, True), ("arg_nested", 0, 4, False), ("copy_args", 3, 0, 0x2468ffff, 0x3579ffff)]
    kind_of.update({0: "args", 3: "marked"})
    marks.update({0: True, 3: True})

    def free_slot():
        empties = [s for s in range(NSLOT) if kind_of.get(s) is None]
        return rng.choice(empties) if empties else None

    for _ in range(length):
        r = rng.random()
        things = [s for s, k in kind_of.items() if k == "things"]
        full = [s for s in things if s in filled]
        args = [s for s, k in kind_of.items() if k == "args"]
        if r < 0.25 or not things:
            s = rng.choice(things) if things and rng.random() < 0.7 else free_slot()
            if s is None:
                continue
            kind_of[s] = "things"
            filled.add(s)
            ops.append(("push", s, rng.choice([1, 2, 3, 0x7ff, rng.randrange(0x800)])))
        elif r < 0.33:
            if full and rng.random() < 0.8:
                d = free_slot()
                if d is None:
                    continue
                kind_of[d] = "things"
                filled.add(d)
                ops.append(("copy", d, rng.choice(full), 0))
            elif res < NRES:
                ops.append(("copy_empty", res, 0x13570000 + res))
                res += 1
        elif r < 0.38 and len(full) >= 2:
            a, b = rng.sample(full, 2)
            ops.append(("append", a, b))
            kind_of[b] = None
            filled.discard(b)
        elif r < 0.45 and res < NRES:
            ops.append(("find", res, rng.choice(things), rng.choice([1, 2, 3, 0x7ff, 5])))
            res += 1
        elif r < 0.5:
            s = rng.choice(things)
            ops.append(("free", s))
            kind_of[s] = None
            filled.discard(s)
        elif r < 0.75:
            s = rng.choice(args) if args and rng.random() < 0.7 else free_slot()
            if s is None:
                continue
            empty_chain = kind_of.get(s) != "args"
            if empty_chain:
                marks[s] = False
            kind = rng.choice([0, 1, 1, 2, 3, 4, 5, 5] + ([6] if empty_chain else []))
            if kind == 1:
                src = rng.choice(things + [None])
                if src == s:
                    continue
                ops.append(("arg_things", s, src, empty_chain))
                marks[s] = marks[s] or src not in filled
                if src is not None:
                    kind_of[src] = None
                    filled.discard(src)
            elif kind == 5:
                src = rng.choice([a for a in args if a != s] + [None])
                ops.append(("arg_nested", s, src, empty_chain))
                if src is not None:
                    marks[s] = marks[s] or marks[src]
                    kind_of[src] = None
            elif kind in (3, 4):
                ops.append(("arg_block", s, kind, rng.getrandbits(32), rng.getrandbits(32), empty_chain))
            else:
                ops.append(("arg_value", s, kind, rng.getrandbits(32), empty_chain))
            kind_of[s] = "args"
        elif r < 0.88 and args:
            d = free_slot()
            if d is None:
                continue
            src = rng.choice(args)
            ops.append(("copy_args", d, src, 0x24680000 + len(ops), 0x35790000 + len(ops)))
            kind_of[d] = "marked" if marks[src] else "args"
            marks[d] = marks[src]
        elif args:
            s = rng.choice(args)
            ops.append(("free_args", s))
            kind_of[s] = None
    return ops, {s: ("args" if k == "marked" else k) for s, k in kind_of.items()}


def slot(s):
    return SLOTS + 4 * s


def guest(ops):
    """AT&T code for the program; each op inside pushal/popal."""
    out = [f"movl 0x2f0ff8,%eax\nmovl %eax,{START}\n", f"movl ${slot(0)},%edi\nmovl ${NSLOT + NRES},%ecx\nxorl %eax,%eax\nrep stosl\n"]
    call = lambda f: f"movl ${f},%ebx\ncall *%ebx\n"  # noqa: E731
    for op in ops:
        c = "pushal\n"
        name = op[0]
        if name == "push":
            _, s, v = op
            c += f"movl ${slot(s)},%eax\nmovl ${v},%edx\n" + call(0x45ea50)
        elif name == "copy":
            _, d, s, esi = op
            c += f"movl {slot(s)},%eax\nmovl ${esi},%esi\n"
            c += f"movl $0x45eb10,%ebx\ncall *%ebx\nmovl %eax,{slot(d)}\n"
        elif name == "copy_empty":
            _, r, esi = op
            c += f"xorl %eax,%eax\nmovl ${esi},%esi\nmovl $0x45eb10,%ebx\ncall *%ebx\nmovl %eax,{RESULT + 4 * r}\n"
        elif name == "append":
            _, a, b = op
            c += f"movl {slot(a)},%eax\nmovl {slot(b)},%edx\n" + call(0x45eb40) + f"movl %eax,{slot(a)}\nmovl $0,{slot(b)}\n"
        elif name == "find":
            _, r, s, v = op
            c += f"movl ${v},%eax\nmovl {slot(s)},%edx\n" + call(0x45ea84)
            c += f"xorl %ecx,%ecx\n7: testl %eax,%eax\njz 8f\nincl %ecx\nmovl 4(%eax),%eax\njmp 7b\n8: movl %ecx,{RESULT + 4 * r}\n"
        elif name == "free":
            _, s = op
            c += f"movl {slot(s)},%eax\n" + call(0x415dec) + f"movl $0,{slot(s)}\n"
        elif name.startswith("arg_"):
            if name == "arg_things":
                _, s, src, _ = op
                c += (f"movl {slot(src)},%eax\nmovl $0,{slot(src)}\n" if src is not None else "xorl %eax,%eax\n")
                kind = 1
            elif name == "arg_nested":
                _, s, src, _ = op
                c += (f"movl {slot(src)},%eax\nmovl $0,{slot(src)}\n" if src is not None else "xorl %eax,%eax\n")
                kind = 5
            elif name == "arg_block":
                _, s, kind, a, b, _ = op
                size = 8 if kind == 3 else 4
                c += f"movl ${size},%eax\n" + call(0x41056c)
                c += f"movl ${a},(%eax)\n" if kind == 3 else f"movw ${a & 0xffff},(%eax)\n"
                c += f"movl ${b},4(%eax)\n" if kind == 3 else f"movw ${b & 0xffff},2(%eax)\n"
            else:
                _, s, kind, v, _ = op
                c += f"movl ${v},%eax\n"
            c += f"movl ${kind},%edx\n" + call(0x45e500)
            c += ("" if op[-1] else f"movl {slot(s)},%edx\nmovl %edx,8(%eax)\n") + f"movl %eax,{slot(s)}\n"
        elif name == "copy_args":
            _, d, s, edi, ebp = op
            c += f"movl {slot(s)},%eax\nmovl ${edi},%edi\nmovl ${ebp},%ebp\n" + call(0x45e534) + f"movl %eax,{slot(d)}\n"
        elif name == "free_args":
            _, s = op
            c += f"movl {slot(s)},%eax\n" + call(0x45ebd0) + f"movl $0,{slot(s)}\n"
        out.append(c + "popal\n")
    return "".join(out)


def port_code(ops):
    out = []
    for op in ops:
        name = op[0]
        if name == "push":
            _, s, v = op
            out.append(f"V(ww1::push_value(m, heap, {slot(s):#x}, {v:#x}));")
        elif name == "copy":
            _, d, s, esi = op
            out.append(f"m.w32({slot(d):#x}, V(ww1::copy_list(m, heap, m.u32({slot(s):#x}, 0), {esi:#x})), 0);")
        elif name == "copy_empty":
            _, r, esi = op
            out.append(f"m.w32({RESULT + 4 * r:#x}, V(ww1::copy_list(m, heap, 0, {esi:#x})), 0);")
        elif name == "append":
            _, a, b = op
            out.append(f"m.w32({slot(a):#x}, V(ww1::append_list(m, m.u32({slot(a):#x}, 0), m.u32({slot(b):#x}, 0))), 0);"
                       f" m.w32({slot(b):#x}, 0, 0);")
        elif name == "find":
            _, r, s, v = op
            out.append(f"{{ std::uint32_t n = 0; for (std::uint32_t p = V(ww1::find_value(m, {v:#x}, m.u32({slot(s):#x}, 0)));"
                       f" p; p = m.u32(p + 4, 0)) ++n; m.w32({RESULT + 4 * r:#x}, n, 0); }}")
        elif name == "free":
            _, s = op
            out.append(f"V(ww1::free_list(m, heap, m.u32({slot(s):#x}, 0))); m.w32({slot(s):#x}, 0, 0);")
        elif name.startswith("arg_"):
            if name in ("arg_things", "arg_nested"):
                _, s, src, _ = op
                kind = 1 if name == "arg_things" else 5
                val = f"take({slot(src):#x})" if src is not None else "0"
            elif name == "arg_block":
                _, s, kind, a, b, _ = op
                if kind == 3:
                    val = f"block8({a:#x}, {b:#x})"
                else:
                    val = f"block4({a & 0xffff:#x}, {b & 0xffff:#x})"
            else:
                _, s, kind, v, _ = op
                val = f"{v:#x}u"
            link = "" if op[-1] else f" m.w32(n + 8, m.u32({slot(s):#x}, 0), 0);"
            out.append(f"{{ const std::uint32_t v = {val}; const std::uint32_t n = V(ww1::new_arg(m, heap, v, {kind}));"
                       f"{link} m.w32({slot(s):#x}, n, 0); }}")
        elif name == "copy_args":
            _, d, s, edi, ebp = op
            out.append(f"m.w32({slot(d):#x}, V(ww1::copy_args(m, heap, m.u32({slot(s):#x}, 0), {edi:#x}, {ebp:#x})), 0);")
        elif name == "free_args":
            _, s = op
            out.append(f"V(ww1::free_args(m, heap, m.u32({slot(s):#x}, 0))); m.w32({slot(s):#x}, 0, 0);")
    return "\n    ".join(out)


MUTANT = ("        m.w32(n + 4, previous, 0x45eb2a);", "        m.w32(n + 4, 0, 0x45eb2a); if (copy) m.w32(copy + 4, n, 0);")


def port(ops, mutate=False):
    source = (root / "source/ww1/core/lists.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    driver = f"""#include "core/lists.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
static std::uint32_t V(const ww1::Passage& p) {{
    if (p.unported) {{ std::printf("U %x\\n", p.unported); std::exit(3); }}
    return p.value;
}}
int main() {{
    ww1::Memory m;
    std::vector<std::uint8_t> slots(0x400);
    m.map({SLOTS:#x}, std::span<std::uint8_t>(slots));
    ww1::Heap heap(m);
    const auto take = [&](std::uint32_t at) {{ const std::uint32_t v = m.u32(at, 0); m.w32(at, 0, 0); return v; }};
    const auto block8 = [&](std::uint32_t a, std::uint32_t b) {{
        const std::uint32_t p = V(ww1::calloc_41056c(m, heap, 8)); m.w32(p, a, 0); m.w32(p + 4, b, 0); return p; }};
    const auto block4 = [&](std::uint32_t a, std::uint32_t b) {{
        const std::uint32_t p = V(ww1::calloc_41056c(m, heap, 4));
        m.w16(p, static_cast<std::uint16_t>(a), 0); m.w16(p + 2, static_cast<std::uint16_t>(b), 0); return p; }};
    {port_code(ops)}
    std::fwrite(slots.data(), 1, 0x200, stdout);
    std::vector<std::uint8_t> arena(0x100000);
    for (std::uint32_t i = 0; i < arena.size(); i += 4) {{
        const std::uint32_t v = m.u32({HEAP_BASE:#x} + i, 0);
        for (int b = 0; b < 4; ++b) arena[i + b] = static_cast<std::uint8_t>(v >> (8 * b));
    }}
    std::fwrite(arena.data(), 1, arena.size(), stdout);
    std::printf("live %zu\\n", heap.live_blocks());
}}
"""
    files = ("passability", "heap", "lists")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for name in files + ("exe", "things", "resources", "crt", "draw"):
            if (root / f"source/ww1/core/{name}.hpp").exists():
                (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
        for name in files:
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "lists" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        try:
            result = subprocess.run([work / "driver"], capture_output=True, timeout=60)
        except subprocess.TimeoutExpired:
            return None, "the port did not finish in 60 s"
    data = result.stdout
    if result.returncode or len(data) < 0x200 + 0x100000:
        return None, data.decode(errors="replace")[:200]
    return (data[:0x200], HEAP_BASE, data[0x200:0x200 + 0x100000]), ""


def original(ops):
    body = guest(ops)
    body += cp.dump(SLOTS, 0x200) + cp.dump(START, 4)
    body += (f"movl {START},%esi\nmovl 0x2f0ff8,%ecx\nsubl %esi,%ecx\nmovl %ecx,{START + 4}\n" + cp.dump(START + 4, 4) +
             f"movl {START},%esi\nmovl {START + 4},%ecx\nmovw $0xe9,%dx\nrep outsb\n")
    data = cp.run_loader(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, body)
    slots, start = data[:0x200], struct.unpack_from("<I", data, 0x200)[0]
    size = struct.unpack_from("<I", data, 0x204)[0]
    return slots, start, data[0x208:0x208 + size]


def walker(dump):
    slots, base, heap = dump

    def u32(a):
        if base <= a and a + 4 <= base + len(heap):
            return struct.unpack_from("<I", heap, a - base)[0]
        return None

    def u16(a):
        if base <= a and a + 2 <= base + len(heap):
            return struct.unpack_from("<H", heap, a - base)[0]
        return None

    def things(p, cap=4000):
        if p == 0:
            return []
        if u32(p) is None:
            return f"raw {p:#x}"
        out = []
        while p and cap:
            out.append(u32(p))
            p = u32(p + 4)
            cap -= 1
        return out

    def args(p, depth=0):
        out = []
        while p and depth < 20:
            if u32(p) is None:
                return out + [f"raw {p:#x}"]
            v, k = u32(p), u32(p + 4)
            if k == 1:
                out.append((1, things(v)))
            elif k == 3:
                out.append((3, (u32(v), u32(v + 4)) if u32(v) is not None else f"raw {v:#x}"))
            elif k == 4:
                out.append((4, (u16(v), u16(v + 2)) if u16(v) is not None else f"raw {v:#x}"))
            elif k == 5:
                out.append((5, args(v, depth + 1) if v == 0 or u32(v) is not None else f"raw {v:#x}"))
            else:
                out.append((k, v))
            p = u32(p + 8)
        return out

    return slots, things, args


def describe(dump, kinds, ops):
    slots, things, args = walker(dump)
    out = []
    for s in range(NSLOT):
        p = struct.unpack_from("<I", slots, 4 * s)[0]
        k = kinds.get(s)
        out.append((s, k, things(p) if k == "things" else args(p) if k == "args" else p))
    for r in range(NRES):
        p = struct.unpack_from("<I", slots, 0x100 + 4 * r)[0]
        out.append(("result", r, p if p < 0x10000 or p >> 16 == 0x1357 else things(p)))
    return out


def main():
    mutate = "--mutate" in sys.argv
    failures = 0
    for seed in range(8):
        ops, kinds = program(seed)
        want = describe(original(ops), kinds, ops)
        got_dump, err = port(ops, mutate)
        if got_dump is None:
            failures += 1
            print(f"FAIL program {seed}: port stopped: {err}")
            continue
        got = describe(got_dump, kinds, ops)
        diff = next((f"{a} vs {b}" for a, b in zip(want, got) if a != b), None)
        if diff:
            failures += 1
            print(f"FAIL program {seed}: {diff[:300]}")
        else:
            n = sum(1 for _, k, v in want[:NSLOT] if k and v)
            print(f"PASS program {seed}: {len(ops)} ops, {n} live slots equal")
    print(f"{8 - failures}/8 programs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
