#!/usr/bin/env python3
"""Differential check of the mission startup 0x447058, all phases (TASKS 2.1h, 2.1i), and of 0x448fe0
(TASKS 2.1j), against ww1::MissionStartup::phases_0_to_7 and ww1::list_kinds.

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level), the scenario's globals
written (mission index [0x4b66e8], local player [0x4b342c], network slot table 0x61a150, the synthetic
campaign state of check-carry when asked), srand(seed), the state dumped, then 0x447058 run with
0x448983 (where it releases its frame, after phase 7) patched to jump back into the guest, which
dumps 0x447058's stack frame (0xa90 bytes at ESP), runs 0x448fe0 (as the loader does next), then
dumps the state and two more rand() draws.

Port: the same over a ww1::Memory of the dumped state; frame bytes are compared where the port's frame
knows them (the routine's own stores).

    python3 -I checks/ww1/check-startup.py            # compare
    python3 -I checks/ww1/check-startup.py --mutate   # the port clamps the camera x at 0xab: must fail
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

spec = importlib.util.spec_from_file_location("check_carry", here / "check-carry.py")
cy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cy)
cp = cy.cp

root = here.parents[1]
SEED = 0x2468ace
STOP = 0x448983
FRAME = 0xa90
REGIONS = [(0x4b26d0, 2), (0x4b2770, 0xb4), (0x4b342c, 4), (0x4b3ae4, 4), (0x4b3b08, 0x4b7700 - 0x4b3b08),
           (0x4e9800, 0x544d2e - 0x4e9800), (0x57a990, 0x4800), (0x57f1b0, 0x2c), (0x5e0bb0, 0x1150), (0x61254c, 4), (0x612765, 1),
           (0x61a150, 8 * 0xe)]


def scenarios():
    """(label, path, level, network, setup pokes, campaign) per run."""
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    picks = campaign if "--all" in sys.argv else campaign[::len(campaign) // 4][:4]
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    peopled = [m for m in maps if not m.name.startswith("BLANK")]
    runs = []
    for n, level in enumerate(picks):
        mission = (0, 3)[n % 2]
        runs.append((f"LEVELS.DAT {level} mission {mission}", levels_dat, level, False,
                     [(0x4b66e8, mission, 4), (0x4b342c, 1, 1)], mission != 0))
    for n, path in enumerate((peopled[0], peopled[len(peopled) // 2])):
        pokes = [(0x4b342c, 1 + n, 1), (0x61254c, 1 - n, 4), (0x612765, 2 - 2 * n, 1)]
        for o in range(8):  # slot type +0, race +9 (4 keeps the unit's own race)
            pokes += [(0x61a150 + 0xe * o, (1, 0, 2, 1, 0, 1, 1, 0)[(o + n) % 8], 1),
                      (0x61a150 + 0xe * o + 9, (4, 2, 0, 1, 3, 4, 2, 1)[(o + n) % 8], 1)]
        runs.append((f"{path.name} local {1 + n}", path, 0, True, pokes, False))
    return runs


def poke_source(pokes):
    body = ""
    for address, value, size in pokes:
        body += {1: f"movb ${value},{address}\n", 2: f"movw ${value},{address}\n", 4: f"movl ${value},{address}\n"}[size]
    return body


def synthetic(things):
    """Pokes for cases the levels lack.

    Phases 1-2: units whose record names another thing (cleared), things moved off their cell chains
    (cleared): two units, a car, a house. Phase 3: stale class-list links on houses; a unit with
    placeholder owner 0x60; units with record
    0xfe, subtype 0x42 (owner 1), 0x43 and 0x46 (class 0xd, owner 1), 0x38 (class 0xc with UT.+0x12),
    0x34 named in the script table 0x4b6594, subtype 0 with U.+0x23 bits 0x200/0x400; other things
    made type 6 with +8 = 5, type 5 subtype 5, type 8 subtypes 0 and 1. Phase 4: U.+0x23 bit 0x1000 or
    0x2000 on every unit; a house whose record number names an unused unit carrying a live thing."""
    record = lambda i: things[i * 0x7c:(i + 1) * 0x7c]  # noqa: E731
    live = [i for i in range(1, 0x7ff) if record(i)[1]]
    by_type = {t: [i for i in live if record(i)[1] == t] for t in range(1, 9)}
    unit = lambda i: struct.unpack_from("<H", record(i), 2)[0]  # noqa: E731
    T = lambda i: cp.THINGS + i * 0x7c  # noqa: E731
    pokes = []
    for i in by_type[2][3:6]:
        if unit(i) < 0xff:
            pokes.append((cp.UNITS + unit(i) * 0x78, i + 1, 2))
    for i in by_type[2][-2:] + by_type[3][-1:] + by_type[1][-1:]:
        x = struct.unpack_from("<h", record(i), 4)[0]
        pokes.append((T(i) + 4, (x + 50) % 180, 2))
    pokes += [(T(i) + 0x41, 0x1234, 2) for i in by_type[1][:3]]
    # phase 4: every unit's U.+0x23 bit 0x1000 or 0x2000 (boarding clears 0x1000); before the picks,
    # which may write the whole dword
    pokes += [(cp.UNITS + unit(i) * 0x78 + 0x24, (0x10, 0x20)[i % 2], 1) for i in by_type[2] if unit(i) < 0xff]
    people = [i for i in by_type[2][6:-2] if unit(i) < 0xff]
    picks = dict(zip(("fe", "owner60", 0x42, 0x43, 0x46, 0x38, 0x34, 0), people))
    if "fe" in picks:
        pokes.append((T(picks.pop("fe")) + 2, 0xfe, 2))
    if "owner60" in picks:  # a placeholder owner: 0x469884 handles it in single player, phase 3 in network
        pokes.append((T(picks.pop("owner60")) + 0x18, 0x60, 1))
    for sub, i in picks.items():
        pokes.append((T(i), sub, 1))
        if sub in (0x42, 0x43, 0x46):
            pokes.append((T(i) + 0x18, 1, 1))
        if sub == 0x34:
            pokes += [(0x4b6594, i, 2), (0x4b6594 + 6, 1, 1)]
        if sub == 0:
            pokes.append((cp.UNITS + unit(i) * 0x78 + 0x23, 0x600, 4))
    # phase 4: a house whose record number names an unused unit that carries a live thing (only
    # units are looked at)
    taken = {unit(i) for i in by_type[2]}
    spare = [i for i in by_type[1] if 0 < unit(i) < 0xff and unit(i) not in taken]
    if spare and len(live) > 1:
        h = unit(spare[0])
        pokes += [(cp.UNITS + h * 0x78, spare[0], 2), (cp.UNITS + h * 0x78 + 0x16, live[-1], 2)]
    rest = [i for t in (4, 5, 6, 7) for i in by_type[t]]
    for i in rest[:1]:
        pokes += [(T(i) + 1, 6, 1), (T(i) + 8, 5, 1)]
    for i, (kind, sub) in zip(rest[1:], ((5, 5), (8, 0), (8, 1))):
        pokes += [(T(i) + 1, kind, 1), (T(i), sub, 1)]
    return pokes


def original(label, path, level, network, pokes, with_campaign):
    body = poke_source(pokes)
    loaded = cp.run_loader(path, level, network, cp.dump(cp.THINGS, 0x3e000) + cp.dump(cp.UNITS, 0x7788))
    body += poke_source(synthetic(loaded[:0x3e000]))
    if with_campaign:
        body += cy.setup(loaded[:0x3e000], loaded[0x3e000:])
        # The mode-1 record (restored onto the local player's class-1 unit): owned by player 1, class 1.
        # Slot 5's thing record (owner 0x30): subtype 2; slot 2's (owner 0x64, a placeholder): owner
        # 0x30, subtype 0xa. Their units are placed with U.+0x53 set, so phase 3 keeps their records
        # and its subtype stores to U.+0x14 show.
        slot = lambda k: 0x5e18a0 + 0x7c * k  # noqa: E731
        body += poke_source([(0x5e1c80 + 0x18, 1, 1), (0x5e1c80, 0xc, 1), (slot(5), 2, 1),
                             (slot(2), 0xa, 1), (slot(2) + 0x18, 0x30, 1)])
    body += f"movl ${SEED},%eax\nmovl $0x49a7f0,%ecx\ncall *%ecx\n"
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    body += dumps
    # the guest is position-independent: take stop_here's address at run time
    body += "call 8f\n8: popl %eax\naddl $(stop_here - 8b),%eax\n"
    body += f"movb $0xb8,{STOP}\nmovl %eax,{STOP + 1}\nmovw $0xe0ff,{STOP + 5}\n"
    body += "movl $0x447058,%ecx\ncall *%ecx\nstop_here:\n"
    body += f"movl %esp,%esi\nmovl ${FRAME},%ecx\nmovw $0xe9,%dx\nrep outsb\n"
    body += "movl $0x448fe0,%ecx\ncall *%ecx\n" + dumps  # what the loader calls next
    body += "".join("movl $0x49a7cc,%ecx\ncall *%ecx\nmovl $4,%ecx\n9: outb %al,$0xe9\nshrl $8,%eax\nloop 9b\n"
                    for _ in range(2))
    data = cp.run_loader(path, level, network, body)  # the guest patches its own copy of 0x448983
    size = sum(s for _, s in REGIONS)
    return data[:size], data[size:size + FRAME], data[size + FRAME:size + FRAME + size], data[-8:]


def port(state, mutate=False):
    source = (root / "source/ww1/core/mission_startup.cpp").read_text()
    if mutate:
        a = "clamp(x - 0xb, 0xaa)"
        assert a in source
        source = source.replace(a, "clamp(x - 0xb, 0xab)")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets) if a != 0x57a990)
    maps_offset = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/mission_startup.hpp"
#include "core/exe.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    const auto exe = ww1::ExeImage::load(argv[2]);
    if (!exe) return 2;
    ww1::Memory memory;
{mapping}    memory.map(0x4445a0, exe->bytes(0x4445a0, 0x10));
    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_offset}, 0x4800);
    ww1::WatcomRand rand;
    rand.seed({SEED});
    ww1::MissionStartup startup(memory, maps, rand, {{}});
    const ww1::Passage p = startup.phases_0_to_7();
    if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
    const ww1::Passage k = ww1::list_kinds(memory);
    if (k.unported) {{ std::fprintf(stderr, "0x448fe0: unported at %#x\\n", k.unported); return 3; }}
    std::vector<std::uint8_t> frame(ww1::StartupFrame::kSize * 2);
    for (std::size_t k = 0; k < ww1::StartupFrame::kSize; ++k) {{
        frame[k] = startup.frame().byte(k);
        frame[ww1::StartupFrame::kSize + k] = startup.frame().known(k);
    }}
    std::uint8_t draws[8];
    for (int d = 0; d < 2; ++d) {{
        const auto r = static_cast<std::uint32_t>(rand.next());
        for (int i = 0; i < 4; ++i) draws[4 * d + i] = static_cast<std::uint8_t>(r >> 8 * i);
    }}
    std::fwrite(frame.data(), 1, frame.size(), stdout);
    std::fwrite(state.data(), 1, state.size(), stdout);
    std::fwrite(draws, 1, 8, stdout);
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "cars", "boarding", "carry_over",
             "mission_startup")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        (work / "core/crt.hpp").write_text((root / "source/ww1/core/crt.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            if name != "mission_startup":
                (work / "core" / f"{name}.cpp").write_text((root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "core/mission_startup.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        try:
            result = subprocess.run([work / "driver", work / "state.bin", qemu_probe.app / "WW.EXE"],
                                    capture_output=True, timeout=120)
        except subprocess.TimeoutExpired:
            return None, "the port did not finish"
        if result.returncode:
            return None, result.stderr.decode().strip()
    out = result.stdout
    return (out[:FRAME], out[FRAME:2 * FRAME], out[2 * FRAME:-8], out[-8:]), ""


def main():
    mutate = "--mutate" in sys.argv
    failures = 0
    runs = scenarios()
    for label, path, level, network, pokes, with_campaign in runs:
        state, want_frame, want_final, want_draws = original(label, path, level, network, pokes, with_campaign)
        got, error = port(state, mutate)
        if got is None:
            failures += 1
            print(f"FAIL {label}: {error}")
            continue
        frame, known, final, draws = got
        bad_frame = [k for k in range(FRAME) if known[k] and frame[k] != want_frame[k]]
        if final != want_final:
            failures += 1
            i = next(n for n in range(len(want_final)) if want_final[n] != final[n])
            at = i
            for a, s in REGIONS:
                if at < s:
                    break
                at -= s
            print(f"FAIL {label}: final state differs first at {a + at:#x} (original {want_final[i]:#04x}, port {final[i]:#04x})")
        elif bad_frame:
            failures += 1
            print(f"FAIL {label}: frame differs at esp+{bad_frame[0]:#x}")
        elif draws != want_draws:
            failures += 1
            print(f"FAIL {label}: rand state differs (original {want_draws.hex()}, port {draws.hex()})")
        else:
            side = [struct.unpack_from("<i", frame, 0xa28 + 4 * o)[0] if all(known[0xa28 + 4 * o:0xa2c + 4 * o]) else None
                    for o in range(1, 9)]
            print(f"PASS {label}: side {side}, {sum(known)} frame bytes, rand {want_draws.hex()}")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
