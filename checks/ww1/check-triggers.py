#!/usr/bin/env python3
"""Differential check of the trigger routines (TASKS 2.1k6, part 4): 0x460384, 0x4603dc, 0x460484 and
0x460174 (source/ww1/core/script), over the list helpers and the scan.

Original, under the QEMU probe: the state of checks/ww1/check-scan.py (that of check-ai-evaluate.py) with
T.+0x51 and the 50 slots 0x5e0ae0 cleared, T.+0x29 = 0x800 - t, T.+0x2d = 0x5a5a5a5a and bit 0x800 of
T.+0x10 set (so the trigger's writes show); then a random program: argument chains of kinds 0, 1 (a
scan list), 2, 4 (a word pair) and 5 (a nested chain) built with 0x45e500 / 0x41056c; 0x4603dc(cond,
action, chain, scan list or 0, c0, c1); 0x460484(cond, action, chain, scan list or 0, c) followed by
0x45ebd0 of the chain (as the script does); one 0x460174 part-way. Half the runs make more than 50
triggers, so 0x460384 warns ("Too many triggers created!" through 0x41051c, stubbed to log (level,
message) and return) and returns 0x32. The guest heap (from the saved 0x2f0ff8) is dumped with memory.
Port: the same program on a ww1::Heap. Compared: the warnings; each slot's record (condition, action,
c0, c1, the argument chain walked by kind, the thing list); per thing T.+0x51 (walked), T.+0x29, T.+0x2d,
T.+0x10; and all other memory of the regions byte for byte (T.+0x51 and the slots masked).
The check also compares the number of non-null CRT frees during the cleanup operation with the
drop in live port heap blocks across the same operation.

    python3 -I checks/ww1/check-triggers.py            # compare
    python3 -I checks/ww1/check-triggers.py --mutate   # 0x4603dc leaves T.+0x2d: must fail
    python3 -I checks/ww1/check-triggers.py --grid     # reference for the headless trigger fixture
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

spec = importlib.util.spec_from_file_location("check_scan", here / "check-scan.py")
sc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sc)
ev, cp = sc.ev, sc.cp

root = here.parents[1]
REGIONS = sc.REGIONS
CHAIN, SUB, LOGN, LOG, START = 0x3c0000, 0x3c0004, 0x3c00fc, 0x3c0100, 0x3c0400
CLEANUP_ACTIVE, CLEANUP_FREES = START + 8, START + 12
SLOTS = 0x5e0ae0
HEAP_BASE, HEAP_DUMP = 0x10000000, 0x100000


def program(state, seed):
    rng = random.Random(seed ^ 0x3131)
    rec = ev.things_of(ev.views(state))
    live = [i for i in range(1, 0x800) if rec(i)[1] and rec(i)[0x18] <= 12]

    def scan(big=False):
        t = rec(rng.choice(live))
        x, y = struct.unpack_from("<hh", t, 4)
        r = rng.choice([0, 0, 1, 2] + ([4, 6] if big else []))
        return (t[1], rng.choice([t[0x18], -1]), rng.choice([t[0], -1]), x - r, y - r, x + r, y + r)

    ops = []
    many = seed % 2 == 0
    count = rng.randrange(60, 90) if many else rng.randrange(15, 30)
    freed = False
    for k in range(count):
        for _ in range(rng.randrange(0, 5)):  # the argument chain, built front to back like the script
            kind = rng.choice([0, 2, 2, 4, 1, 5])
            if kind == 4:
                ops.append(("arg4", rng.randrange(0xc0), rng.randrange(0xc0)))
            elif kind == 1:
                ops.append(("arg1", scan(True)))
            elif kind == 5:
                ops.append(("arg5", rng.getrandbits(16)))
            else:
                ops.append(("arg", kind, rng.choice([0, 1, 2, 5, 0x64, 0xff, rng.getrandbits(32)])))
        cond, action = rng.choice([1, 3, 5, 6, 7, 8, 0xb]), rng.choice([2, 4, 8, 9])
        things = None if rng.random() < 0.1 else scan(not many)
        if rng.random() < 0.3:
            ops.append(("M", cond, action, things, rng.choice([0, 1])))
        else:
            ops.append(("T", cond, action, things, rng.choice([0, 1]), rng.choice([0, 1])))
        if not freed and k > count * 0.6 and rng.random() < 0.3:
            ops.append(("F",))
            freed = True
    return ops


def scan_asm(t):
    typ, owner, sub, x0, y0, x1, y1 = t
    return (f"pushl ${y1 & 0xffffffff}\npushl ${x1 & 0xffffffff}\npushl ${y0 & 0xffffffff}\n"
            f"movl ${typ},%eax\nmovl ${owner & 0xffffffff},%edx\nmovl ${sub & 0xffffffff},%ebx\n"
            f"movl ${x0 & 0xffffffff},%ecx\nmovl $0x45ec2c,%esi\ncall *%esi\n")


def guest(ops, trace_cleanup=False):
    c = (f"movl $0,{CHAIN}\nmovl $0,{LOGN}\nmovl ${SLOTS},%edi\nmovl $50,%ecx\nxorl %eax,%eax\nrep stosl\n"
         "movl $0x5044a0,%edi\nmovl $0x800,%ecx\n7: movl $0,0x51(%edi)\nmovl %ecx,0x29(%edi)\n"
         "movl $0x5a5a5a5a,0x2d(%edi)\norl $0x800,0x10(%edi)\naddl $0x7c,%edi\nloop 7b\n"
         f"movl 0x2f0ff8,%eax\nmovl %eax,{START}\n")
    link = f"movl {CHAIN},%edx\nmovl %edx,8(%eax)\nmovl %eax,{CHAIN}\n"
    for op in ops:
        c += "pushal\n"
        if op[0] == "arg":
            c += f"movl ${op[2]},%eax\nmovl ${op[1]},%edx\nmovl $0x45e500,%esi\ncall *%esi\n" + link
        elif op[0] == "arg4":
            c += (f"movl $4,%eax\nmovl $0x41056c,%esi\ncall *%esi\nmovw ${op[1]},(%eax)\nmovw ${op[2]},2(%eax)\n"
                  "movl $4,%edx\nmovl $0x45e500,%esi\ncall *%esi\n" + link)
        elif op[0] == "arg1":
            c += scan_asm(op[1]) + "movl $1,%edx\nmovl $0x45e500,%esi\ncall *%esi\n" + link
        elif op[0] == "arg5":
            c += (f"movl ${op[1]},%eax\nmovl $2,%edx\nmovl $0x45e500,%esi\ncall *%esi\n"
                  "movl $5,%edx\nmovl $0x45e500,%esi\ncall *%esi\n" + link)
        elif op[0] in ("T", "M"):
            c += scan_asm(op[3]) if op[3] else "xorl %eax,%eax\n"
            c += "movl %eax,%ecx\n"
            if op[0] == "T":
                c += f"pushl ${op[5]}\npushl ${op[4]}\n"
            else:
                c += f"pushl ${op[4]}\n"
            c += f"movl ${op[1]},%eax\nmovl ${op[2]},%edx\nmovl {CHAIN},%ebx\n"
            c += f"movl ${0x4603dc if op[0] == 'T' else 0x460484},%esi\ncall *%esi\n"
            if op[0] == "M":
                c += f"movl {CHAIN},%eax\nmovl $0x45ebd0,%esi\ncall *%esi\n"
            c += f"movl $0,{CHAIN}\n"
        elif op[0] == "F":
            if trace_cleanup:
                c += f"movl $1,{CLEANUP_ACTIVE}\n"
            c += "movl $0x460174,%esi\ncall *%esi\n"
            if trace_cleanup:
                c += f"movl $0,{CLEANUP_ACTIVE}\n"
        c += "popal\n"
    return c


def stub():
    return (f"jmp 9f\nlog_stub:\npushl %ecx\nmovl {LOGN},%ecx\nmovl 8(%esp),%eax\nmovl %eax,{LOG}(,%ecx,8)\n"
            f"movl 12(%esp),%eax\nmovl %eax,{LOG + 4}(,%ecx,8)\nincl %ecx\nmovl %ecx,{LOGN}\npopl %ecx\nret\n9:\n")


def patch(at, label):
    return (f"call 8f\n8: popl %eax\naddl $({label} - 8b),%eax\n"
            f"movb $0xb8,{at}\nmovl %eax,{at + 1}\nmovw $0xe0ff,{at + 5}\n")


def trace_cleanup_frees():
    # CRT free takes the pointer in EAX. Forward to the existing probe stub with
    # the register and flags intact so the allocator behavior stays the same.
    return (f"jmp 9f\ntrace_free:\npushfl\ntestl %eax,%eax\njz 1f\n"
            f"cmpl $0,{CLEANUP_ACTIVE}\nje 1f\nincl {CLEANUP_FREES}\n"
            "1: popfl\npushl $0x2f0080\nret\n9:\n"
            f"movl $0,{CLEANUP_ACTIVE}\nmovl $0,{CLEANUP_FREES}\n"
            + patch(0x49a486, "trace_free"))


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, _ = ev.grid(state) if seed is None else ev.plan(state, seed)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    after = cp.run_loader(path, level, network, body + "".join(cp.dump(a, s) for a, s in REGIONS))
    if seed is None:
        scan = (2, 1, 22, 187, 3, 187, 3)
        ops = [("arg5", 27), ("T", 3, 4, scan, 0, 1), ("arg4", 12, 34), ("M", 7, 8, scan, 1), ("F",)]
    else:
        ops = program(after, seed)
    body += stub() + patch(0x41051c, "log_stub") + trace_cleanup_frees() + guest(ops, trace_cleanup=True)
    body += cp.dump(CLEANUP_FREES, 4) + "".join(cp.dump(a, s) for a, s in REGIONS)
    body += cp.dump(LOGN, 4) + cp.dump(LOG, 8 * 64)
    body += (f"movl 0x2f0ff8,%ecx\nsubl {START},%ecx\nmovl %ecx,{START + 4}\n" + cp.dump(START, 8) +
             f"movl {START},%esi\nmovl {START + 4},%ecx\nmovw $0xe9,%dx\nrep outsb\n")
    data = cp.run_loader(path, level, network, body)
    cleanup_frees, = struct.unpack_from("<I", data)
    data = data[4:]
    size = sum(s for _, s in REGIONS)
    mem = data[:size]
    n = struct.unpack_from("<I", data, size)[0]
    log = [struct.unpack_from("<II", data, size + 4 + 8 * i) for i in range(min(n, 64))]
    start, hsize = struct.unpack_from("<II", data, size + 4 + 8 * 64)
    heap = data[size + 4 + 8 * 64 + 8:][:hsize]
    return after, ops, (mem, start, heap, log, cleanup_frees)


def port_code(ops, trace_cleanup=False):
    out = []
    link = "m.w32(n + 8, chain, 0); chain = n;"
    for op in ops:
        if op[0] == "arg":
            out.append(f"{{ const std::uint32_t n = V(ww1::new_arg(m, heap, {op[2]:#x}u, {op[1]})); {link} }}")
        elif op[0] == "arg4":
            out.append(f"{{ const std::uint32_t p = V(ww1::calloc_41056c(m, heap, 4)); m.w16(p, {op[1]}, 0);"
                       f" m.w16(p + 2, {op[2]}, 0); const std::uint32_t n = V(ww1::new_arg(m, heap, p, 4)); {link} }}")
        elif op[0] == "arg1":
            out.append(f"{{ const std::uint32_t l = V(ww1::scan_rect(m, heap, {', '.join(str(v) for v in op[1])}));"
                       f" const std::uint32_t n = V(ww1::new_arg(m, heap, l, 1)); {link} }}")
        elif op[0] == "arg5":
            out.append(f"{{ const std::uint32_t s = V(ww1::new_arg(m, heap, {op[1]}, 2));"
                       f" const std::uint32_t n = V(ww1::new_arg(m, heap, s, 5)); {link} }}")
        elif op[0] in ("T", "M"):
            things = f"V(ww1::scan_rect(m, heap, {', '.join(str(v) for v in op[3])}))" if op[3] else "0"
            if op[0] == "T":
                out.append(f"V(ww1::create_trigger(m, heap, {op[1]}, {op[2]}, chain, {things}, {op[4]}, {op[5]}, report));"
                           " chain = 0;")
            else:
                out.append(f"V(ww1::create_thing_triggers(m, heap, {op[1]}, {op[2]}, chain, {things}, {op[4]}, report));"
                           " V(ww1::free_args(m, heap, chain)); chain = 0;")
        elif op[0] == "F":
            if trace_cleanup:
                out.append("{ const auto live_before = heap.live_blocks(); V(ww1::free_triggers(m, heap));"
                           " cleanup_frees += live_before - heap.live_blocks(); }")
            else:
                out.append("V(ww1::free_triggers(m, heap));")
    return "\n    ".join(out)


MUTANT = ("        m.w32(t + 0x2d, 0, 0x460452);", "        (void)0;")


def port(state, ops, mutate=False):
    source = (root / "source/ww1/core/script.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    m.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    driver = f"""#include "core/script.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
static std::uint32_t V(const ww1::Passage& p) {{
    if (p.unported) {{ std::fprintf(stderr, "U %x\\n", p.unported); std::exit(3); }}
    return p.value;
}}
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory m;
{mapping}    ww1::Heap heap(m);
    std::vector<std::uint32_t> log;
    const ww1::MessageSink report = [&](int level, std::uint32_t message) {{
        log.push_back(static_cast<std::uint32_t>(level)); log.push_back(message); return false; }};
    for (std::uint32_t i = 0; i < 50; ++i) m.w32({SLOTS:#x} + 4 * i, 0, 0);
    for (std::uint32_t t = 0; t < 0x800; ++t) {{
        const std::uint32_t T = 0x5044a0 + 0x7c * t;
        m.w32(T + 0x51, 0, 0); m.w32(T + 0x29, 0x800 - t, 0); m.w32(T + 0x2d, 0x5a5a5a5a, 0);
        m.w32(T + 0x10, m.u32(T + 0x10, 0) | 0x800, 0);
    }}
    std::uint32_t chain = 0;
    std::size_t cleanup_frees = 0;
    {port_code(ops, trace_cleanup=True)}
    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
    std::vector<std::uint8_t> arena({HEAP_DUMP:#x});
    for (std::uint32_t i = 0; i < arena.size(); ++i) arena[i] = m.u8({HEAP_BASE:#x} + i, 0);
    out.write(reinterpret_cast<const char*>(arena.data()), static_cast<std::streamsize>(arena.size()));
    std::printf("%zu\\n", cleanup_frees);
    for (std::uint32_t v : log) std::printf("%u\\n", v);
}}
"""
    files = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block", "heap", "lists", "script", "script_frame", "script_cases")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in files:
            if (root / f"source/ww1/core/{name}.hpp").exists():
                (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "script" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", work / "after.bin"], capture_output=True,
                                text=True, timeout=300)
        if result.returncode:
            return None, result.stderr.strip()
        raw = (work / "after.bin").read_bytes()
    size = sum(s for _, s in REGIONS)
    cleanup_frees, *nums = [int(x) for x in result.stdout.split()]
    log = [(nums[i], nums[i + 1]) for i in range(0, len(nums), 2)]
    return (raw[:size], HEAP_BASE, raw[size:], log, cleanup_frees), ""


def describe(dump):
    mem, hbase, heap, log = dump
    offsets = {}
    at = 0
    for a, s in REGIONS:
        offsets[a] = (at, s)
        at += s

    def u32(a):
        if hbase <= a and a + 4 <= hbase + len(heap):
            return struct.unpack_from("<I", heap, a - hbase)[0]
        for base, (off, s) in offsets.items():
            if base <= a and a + 4 <= base + s:
                return struct.unpack_from("<I", mem, off + a - base)[0]
        return None

    def u16(a):
        v = u32(a)
        return None if v is None else v & 0xffff

    def u8(a):
        v = u32(a)
        return None if v is None else v & 0xff

    def things(p, cap=3000):
        out = []
        while p and cap:
            v = u32(p)
            if v is None:
                return out + [f"raw {p:#x}"]
            out.append(v)
            p = u32(p + 4)
            cap -= 1
        return out

    def args(p, depth=0):
        out = []
        while p and depth < 10:
            v, k = u32(p), u32(p + 4)
            if v is None:
                return out + [f"raw {p:#x}"]
            out.append((k, things(v) if k == 1 else (u16(v), u16(v + 2)) if k == 4 else
                        args(v, depth + 1) if k == 5 else v))
            p = u32(p + 8)
        return out

    slots = []
    for i in range(50):
        r = u32(SLOTS + 4 * i)
        slots.append(None if r == 0 else (u32(r), u32(r + 4), u8(r + 0x10), u8(r + 0x11), args(u32(r + 8)),
                                          things(u32(r + 0xc))))
    per = []
    for t in range(1, 0x800):
        T = 0x5044a0 + 0x7c * t
        per.append((things(u32(T + 0x51)), u32(T + 0x29), u32(T + 0x2d), u32(T + 0x10)))
    masked = bytearray(mem)
    off, _ = offsets[0x5044a0]
    for t in range(0x800):
        masked[off + 0x7c * t + 0x51:off + 0x7c * t + 0x55] = b"\0" * 4
    boff, _ = offsets[0x580a80]
    masked[boff + SLOTS - 0x580a80:boff + SLOTS - 0x580a80 + 200] = b"\0" * 200
    return log, slots, per, bytes(masked)


def main():
    if "--grid" in sys.argv:
        _, _, dump = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        warnings, slots, things, _, cleanup_frees = compare_fields(dump)
        print(f"warnings={warnings}, occupied slots={sum(s is not None for s in slots)}, "
              f"things with triggers={[(i, t) for i, t in enumerate(things, 1) if t[0]]}, "
              f"cleanup frees={cleanup_frees}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in ev.runs():
        total += 1
        state, ops, dump = original(path, level, network, seed)
        got, err = port(state, ops, mutate)
        want = compare_fields(dump)
        if got is None:
            failures += 1
            print(f"FAIL {label}: port stopped: {err}")
            continue
        have = compare_fields(got)
        names = ("warnings", "slots", "things", "memory", "cleanup frees")
        diff = next((n for n, a, b in zip(names, want, have) if a != b), None)
        used = sum(1 for x in want[1] if x)
        if diff:
            failures += 1
            detail = ""
            if diff in ("slots", "things"):
                i = next(i for i, (a, b) in enumerate(zip(want[names.index(diff)], have[names.index(diff)])) if a != b)
                detail = f" #{i}: {str(want[names.index(diff)][i])[:150]} vs {str(have[names.index(diff)][i])[:150]}"
            elif diff == "memory":
                i = next(i for i, (a, b) in enumerate(zip(want[3], have[3])) if a != b)
                detail = f" at offset {i:#x}"
            else:
                i = names.index(diff)
                detail = f": {want[i]} vs {have[i]}"
            print(f"FAIL {label}: {diff} differ{detail}")
        else:
            print(f"PASS {label}: {len(ops)} ops, {used} slots in use, {len(want[0])} warnings, "
                  f"{sum(1 for p in want[2] if p[0])} things with triggers, {want[4]} cleanup frees")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


def compare_fields(dump):
    *state, cleanup_frees = dump
    return (*describe(state), cleanup_frees)


if __name__ == "__main__":
    sys.exit(main())
