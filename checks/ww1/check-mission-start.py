#!/usr/bin/env python3
"""Differential check of the mission start 0x41f64c's game-state steps around the loader (TASKS 2.1k1,
2.1k2) against ww1::clear_player_tallies, reset_after_load, rebuild_pass_maps, clear_556410 and
pick_level_resource.

Original, under the QEMU probe: a level loaded by 0x446a20 (as check-level; 0x447058 and the rest of
the loader's tail are skipped there), [0x4b342e] (the local side) written, every byte the steps
clear (player fields, 0x544016, the coarse bitmap, 0x4b26xx words, 0x4da378, 0x556410) filled with a pattern ([0x4b264c] = 0x74), 32 thing-map
cells given every ground code and high index bits, archive 1's slot (0x4c2a00 + 0x14: view, table) pointed at a
small image holding RES.001's table and the first 16 bytes of each entry 0x43fcfc can ask for, the
state dumped; then 0x41f64c's own instructions 0x41f6a2-0x41f7b4 (the per-player clears) and
0x41f83b-0x41fa43 (the resets after the loader: 0x440160, 0x43fcfc, 0x42a324, the ground pass; the
pass maps 0x415f1c with the region maps 0x481778; 0x42a1bc; the [0x4b2768] choice),
each end patched to jump back into the guest; the state dumped again.

Port: the same over a ww1::Memory of the first dump, with RES.001 from the installation.

    python3 -I checks/ww1/check-mission-start.py            # compare
    python3 -I checks/ww1/check-mission-start.py --mutate   # the ground pass lowers codes by 2: must fail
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

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
REGIONS = [(0x4b2640, 0x4b3380 - 0x4b2640), (0x4b3420, 0x100), (0x4b3ae4, 4), (0x4b3b08, 0x4b7700 - 0x4b3b08), (0x4da378, 0x178),
           (0x4ba48c, 4), (0x4e9800, 0x545190 - 0x4e9800), (0x556410, 0x480), (0x556984, 8), (0x57a990, 0x4800),
           (0x5e1dd0, 0x612490 - 0x5e1dd0), (0x4d5b78, 0x4800), (0x3f1000, 0x3000), (0x57f1ec, 0x400)]
# a stand-in DirectDraw surface for 0x4216fc's Lock (+0x64) and Unlock (+0x80) on [0x54252c]: Lock
# fills the DDSURFACEDESC it is given (0x542534) with lpSurface (+0x24) MINIMAP and lPitch (+0x10) PITCH
SURFACE, MINIMAP, PITCH = 0x3f0000, 0x3f1000, 0x80
qemu_probe.put(SURFACE, struct.pack("<I", SURFACE + 0x10))
qemu_probe.put(SURFACE + 0x10 + 0x64, struct.pack("<I", SURFACE + 0x100))
qemu_probe.put(SURFACE + 0x10 + 0x80, struct.pack("<I", SURFACE + 0x180))
qemu_probe.put(SURFACE + 0x100, qemu_probe.assemble(
    f"movl 12(%esp),%eax\nmovl ${MINIMAP},0x24(%eax)\nmovl ${PITCH},0x10(%eax)\nxorl %eax,%eax\nret $20\n"))
qemu_probe.put(SURFACE + 0x180, qemu_probe.assemble("xorl %eax,%eax\nret $8\n"))
EXPLORED = bytes((0x29 + 0x6b * k) & 0xff for k in range(0x480))  # the explored bits for the second 0x4216fc
ARCHIVE = 0x3c0000  # the archive-1 image in the guest
SLOT1 = 0x4c29f4 + 0x14  # +0x0c view, +0x10 table


def archive_image():
    """RES.001's first dword and table up to the last index asked for, each entry's first 16 bytes
    placed after the table, and the table rewritten to point at them."""
    res = (cp.data_dir / "RES.001").read_bytes()
    last = 0xe9 + 4 * 0xff  # 0x43fcfc(0x800100e9 + 4 * side), side a byte
    image = bytearray(4 + 4 * (last + 1))
    image[0:4] = res[0:4]
    for index in range(last + 1):
        offset = struct.unpack_from("<I", res, 4 + 4 * index)[0] if 8 + 4 * index <= len(res) else 0
        here_at = len(image)
        image += res[offset:offset + 16].ljust(16, b"\0")
        struct.pack_into("<I", image, 4 + 4 * index, here_at)
    return bytes(image)


def scenarios():
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    picks = campaign if "--all" in sys.argv else campaign[::len(campaign) // 4][:4]
    runs = [(f"LEVELS.DAT {level} side {n % 4}", levels_dat, level, False, n % 4, n) for n, level in enumerate(picks)]
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    peopled = [m for m in maps if not m.name.startswith("BLANK")]
    runs += [(f"{path.name} side {s}", path, 0, True, s, 4 + k)
             for k, (path, s) in enumerate(((peopled[0], 1), (peopled[len(peopled) // 2], 3)))]
    runs.append((f"LEVELS.DAT {picks[0]} side 2, mission 0", levels_dat, picks[0], False, 2, 6))
    return runs


# per variant: (player 1's side byte, mission index) for the [0x4b2768] choice (levels 3, 4, 0x1a, 0xe),
# and whether the byte read for mover -3 (T[-3].+0, house 146's byte 6) is made 1
CHOICES = {0: (0, 2), 1: (0, 3), 2: (3, 4), 3: (1, 6), 6: (2, 0)}
NETWORK_MODE_2 = {5}   # [0x4b66ec] = 2 after the loader
QUICK_RELEASE = {1, 4, 6}  # [0x4b2661] = 1: 0x455f38's event delay 0x1e
HOUSE_MINUS3 = {1, 3, 5}
SATURATE = {0, 4}


def synthetic(path, level, network, variant):
    """Pokes from the loaded level: a unit in unit state 2 and a house thing, each alone in the middle
    of a 3x3 block of bare 0xf000 cells, so 0x43cae4's chain scan for mover -2 meets them; type-5
    subtype-5 things for 0x47f9ac; a block of 400 one-cell regions (SATURATE)."""
    data = cp.run_loader(path, level, network, cp.dump(0x4f1f28, 0x12000) + cp.dump(0x5044a0, 0x800 * 0x7c))
    cells, things = data[:0x12000], data[0x12000:]
    word = lambda x, y: struct.unpack_from("<H", cells, 2 * x + 0x180 * y)[0]  # noqa: E731
    free = [i for i in range(0x7ff, 0, -1) if things[i * 0x7c + 1] == 0]
    used_units = {struct.unpack_from("<H", things, i * 0x7c + 2)[0] for i in range(1, 0x800) if things[i * 0x7c + 1] == 2}
    unit = next(u for u in range(0xfe, 0, -1) if u not in used_units)
    blocks = []
    for y in range(1, 190, 3):
        for x in range(1, 190, 3):
            if all(word(x + dx, y + dy) == 0xf000 for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                blocks.append((x, y))
    pokes = []
    if variant in HOUSE_MINUS3:
        pokes.append((0x5044a0 - 3 * 0x7c, 1, 1))
    for (x, y), (t, sub) in zip(blocks[len(blocks) // 3::max(1, len(blocks) // 3)], ((2, 1), (1, 0))):
        i = free.pop(0)
        T = 0x5044a0 + i * 0x7c
        pokes += [(T, sub, 1), (T + 1, t, 1), (T + 0xe, 0, 2), (0x4f1f28 + 2 * x + 0x180 * y, 0xf000 | i, 2)]
        pokes += [(T + 2, unit, 2), (0x4ea7a0 + unit * 0x78 + 0x15, 2, 1)] if t == 2 else [(T + 2, 0, 2)]
    # type-5 subtype-5 things for 0x47f9ac: one on bare water (skipped), one on bare land, one on land
    # with +0x10 bit 0x20 (skipped by 0x424024); each alone in its cell's chain
    def open_land(x, y):
        g = word(x, y) & 0xf800
        return g not in (0xe000, 0xf000, 0x3000, 0x3800) and not 0x6000 <= g <= 0xd800
    land = [(x, y) for y in range(2, 188, 7) for x in range(2, 188, 7)
            if open_land(x, y) and all(word(x + dx, y + dy) & 0x7ff == 0 for dx in (0, 1) for dy in (0, 1))]
    # footprints point into another region (water <-> land), so a copy that should not happen shows
    other_water = blocks[0] if blocks else land[len(land) // 5]
    placed = ([(blocks[-1], land[len(land) // 4], 0)] if blocks else []) + [
        (land[len(land) // 2], land[len(land) // 2], 0), (land[len(land) // 3], other_water, 0x20)]
    for (x, y), (fx, fy), flags in placed:
        i = free.pop(0)
        T = 0x5044a0 + i * 0x7c
        pokes += [(T, 5, 1), (T + 1, 5, 1), (T + 4, fx, 2), (T + 6, fy, 2), (T + 0xe, 0, 2), (T + 0x10, flags, 1),
                  (0x4f1f28 + 2 * x + 0x180 * y, (word(x, y) & 0xf800) | i, 2)]
    # bridge pieces (type 4) for 0x47fb80, each in the chain of its top-left cell only: a vertical one
    # (+8 = 0) on water with land above, a horizontal one (+8 = 3) with land right of its lower right
    # corner, and two vertical ones in 4 x 6 water, the second one row below the first
    water = lambda x, y: 0 <= x < 192 and 0 <= y < 192 and word(x, y) == 0xf000  # noqa: E731
    shore_n = [(x, y) for y in range(2, 189) for x in range(1, 189) if open_land(x, y - 1) and
               all(water(x + dx, y + dy) for dx in (0, 1) for dy in (0, 1))]
    shore_e = [(x, y) for y in range(1, 189) for x in range(1, 188) if open_land(x + 2, y + 1) and
               all(water(x + dx, y + dy) for dx in (0, 1) for dy in (0, 1))]
    seas = [(x, y) for y in range(1, 184, 5) for x in range(1, 186, 5)
            if all(water(x + dx, y + dy) for dx in range(-1, 3) for dy in range(-1, 5))]
    pieces = ([(*shore_n[len(shore_n) // 2], 0)] if shore_n else []) + \
             ([(*shore_e[len(shore_e) // 2], 3)] if shore_e else []) + \
             ([(*seas[0], 1), (seas[0][0], seas[0][1] + 1, 2)] if seas else [])
    # a 2 x 2 pond (ground 0xf000, index bits kept) inside land, with a vertical piece on it: the four
    # cells beyond its corners are land of one region, so the re-read flags make 0x47fb80 skip it
    ponds = [(x, y) for y in range(3, 186, 9) for x in range(3, 186, 9)
             if all(open_land(x + dx, y + dy) for dx in range(-1, 3) for dy in range(-1, 3)) and
             all(word(x + dx, y + dy) & 0x7ff == 0 for dx in (0, 1) for dy in (0, 1))]
    if ponds:
        px, py = ponds[len(ponds) // 2]
        for dx in (0, 1):
            for dy in (0, 1):
                pokes.append((0x4f1f28 + 2 * (px + dx) + 0x180 * (py + dy) + 1, 0xf0, 1))
        pieces.append((px, py, 0))
    if "--verbose" in sys.argv:
        print(f"  blocks {len(blocks)}, land {len(land)}, shores {len(shore_n)}/{len(shore_e)}, seas {len(seas)}, ponds {len(ponds)}")
    for x, y, h in pieces:
        i = free.pop(0)
        T = 0x5044a0 + i * 0x7c
        pokes += [(T, 0, 1), (T + 1, 4, 1), (T + 4, x, 2), (T + 6, y, 2), (T + 8, h, 1), (T + 0xe, 0, 2),
                  (T + 0x10, 0, 1), (0x4f1f28 + 2 * x + 0x180 * y, 0xf000 | i, 2)]
    # more than 255 regions for the label saturation of 0x480fc4: a 40 x 40 block of ground 0xe000 with
    # a bare-ground cell (code 0) at every even x and y; the thing-index bits are kept
    if variant in SATURATE:
        x0, y0 = 100, 120
        for y in range(y0, y0 + 40):
            for x in range(x0, x0 + 40):
                high = (0x00 if x % 2 == 0 and y % 2 == 0 else 0xe0) | (word(x, y) >> 8 & 7)
                pokes.append((0x4f1f28 + 2 * x + 0x180 * y + 1, high, 1))
    if variant in CHOICES:
        side, mission = CHOICES[variant]
        pokes += [(0x544122, side, 1), (0x4b66e8, mission, 4)]
    if variant in NETWORK_MODE_2:
        pokes.append((0x4b66ec, 2, 4))
    pokes.append((0x4b2661, 1 if variant in QUICK_RELEASE else 0, 1))
    # between the clears and the resets: the local player's P.+0x70 names a house thing, for 0x455f38
    house = next((i for i in range(1, 0x800) if things[i * 0x7c + 1] == 1),  # else any live thing
                 next(i for i in range(1, 0x800) if things[i * 0x7c + 1]))
    # its T.+0x14 with bit 0x8000 set (0x455f38 clears it), and a pattern over the dwords 0x57f1ec
    pokes.append((0x5044a0 + house * 0x7c + 0x14, 0x5a5e9a5d, 4))
    pokes += [(0x57f1ec + k, 0x11111111 * (1 + k // 4 % 15), 4) for k in range(0, 0x400, 4)]
    return pokes, house


def original(path, level, network, side, variant):
    qemu_probe.put(ARCHIVE, archive_image())
    pokes, house = synthetic(path, level, network, variant)
    qemu_probe.put(ARCHIVE, archive_image())
    body = f"movb ${side},0x4b342e\n"
    suffix = {1: "b", 2: "w", 4: "l"}
    body += "".join(f"mov{suffix[n]} ${v},{a}\n" for a, v, n in pokes)
    body += "movl $0x57a990,%edi\nmovl $0x4800,%ecx\nmovl $0xa7,%eax\n7: stosb\naddb $0x3b,%al\nloop 7b\n"
    body += f"movl ${ARCHIVE},{SLOT1 + 0xc}\nmovl ${ARCHIVE + 4},{SLOT1 + 0x10}\n"
    # a pattern over exactly the bytes the steps clear, so the clears show and nothing else changes
    player = ((0xe, 0x6a), (0x6c, 0x73), (0x77, 0xc5))
    spans = [(0x544122 + k * 0x101 + a, 0x544122 + k * 0x101 + b) for k in range(12) for a, b in player]
    spans += [(0x544016, 0x544070), (0x544d10, 0x545190), (0x4b2640, 0x4b2642), (0x4b271c, 0x4b2728),
              (0x4b274e, 0x4b2754), (0x4b2768, 0x4b276c), (0x4da378, 0x4da4e0), (0x4da4e8, 0x4da4f0), (0x556410, 0x556890),
              (0x5e1dd0, 0x612490)]
    for start, end in spans:
        body += f"movl ${start},%edi\nmovl ${end - start},%ecx\nmovl $0x5b,%eax\n7: stosb\naddb $0x3d,%al\nloop 7b\n"
    body += "movb $0x74,0x4b264c\n"  # bit 3 clear: 0x440160 sets it
    # the stand-in's own writes (lPitch, lpSurface, the Lock/Unlock results at 0x5425b4) are preset so
    # that only 0x4216fc's own effects remain to compare
    body += f"movl ${SURFACE},0x54252c\nmovl $0,0x5425b4\nmovl ${PITCH},0x542544\nmovl ${MINIMAP},0x542558\n"
    body += "movw $0x5a5a,0x4b274c\n"
    body += f"movl ${MINIMAP},%edi\nmovl $0x3000,%ecx\nmovl $0xc3,%eax\nrep stosb\n"
    # cells of every ground code with thing-index bits 0x400 and 0x7ff: the recode keeps 11 bits
    for code in range(32):
        body += f"movw ${code << 11 | (0x400 + 0x55 * code) & 0x7ff},{0x4f1f28 + 2 * (5 + code) + 0x180 * 7}\n"
    # terrain words with every base-set index 0..15 (bits 2..5), so 0x4216fc reads past the 8-byte set
    for k in range(16):
        body += f"movw ${k << 2 | 0x1c3},{0x4d5b78 + 2 * (10 + 5 * k) + 0xc0 * 40}\n"
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    body += dumps
    for at, label in ((0x41f7b4, "first_done"), (0x41fa60, "second_done"), (0x41fb65, "third_done"),
                      (0x41fbf1, "third_done")):
        body += f"call 8f\n8: popl %eax\naddl $({label} - 8b),%eax\n"
        body += f"movb $0xb8,{at}\nmovl %eax,{at + 1}\nmovw $0xe0ff,{at + 5}\n"
    local_p70 = "movzbl 0x4b342c,%eax\ndecl %eax\nimull $0x101,%eax\n" + f"movw ${house},0x544192(%eax)\n"
    body += "movl $0x41f6a2,%ecx\njmp *%ecx\nfirst_done:\n" + local_p70 + "movl $0x41f83b,%ecx\njmp *%ecx\n"
    # past the view redraw 0x41913c (TASKS 6.1) to the starting values
    body += "second_done:\nmovl $0x41fa6a,%ecx\njmp *%ecx\nthird_done:\n" + dumps
    # 0x4216fc again over patterned explored bits
    body += "".join(f"movl ${struct.unpack_from('<I', EXPLORED, k)[0]},{0x556410 + k}\n" for k in range(0, 0x480, 4))
    body += "movl $0x4216fc,%ecx\ncall *%ecx\n" + cp.dump(MINIMAP, 0x3000)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size + 0x3000:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size + 0x3000}")
    return (data[:size], data[size:]), house


def port(state, mutate=False, house=0):
    source = (root / "source/ww1/core/mission_start.cpp").read_text()
    if mutate:
        a = "recode(-3, 0x41f912)"
        assert a in source
        source = source.replace(a, "recode(-2, 0x41f912)")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    maps_at = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    mm_at = offsets[[a for a, _ in REGIONS].index(MINIMAP)]
    driver = f"""#include "core/mission_start.hpp"
#include "core/pass_maps.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
std::vector<std::uint8_t> slurp(const char* path) {{
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), {{}});
}}
int main(int, char** argv) {{
    std::vector<std::uint8_t> state = slurp(argv[1]);
    ww1::Resources resources;
    resources.set(1, ww1::ResourceArchive(slurp(argv[2])));
    ww1::Memory memory;
{mapping}    ww1::Passage p = ww1::clear_player_tallies(memory);
    if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
    memory.w16(0x544192 + 0x101 * (memory.u8(0x4b342c, 0) - 1), {house}, 0);
    p = ww1::reset_after_load(memory, resources, [](int, std::uint32_t) {{ return false; }});
    if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
    p = ww1::rebuild_pass_maps(memory, std::span(state).subspan({maps_at}, 0x4800));
    if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
    for (auto step : {{ww1::clear_556410, ww1::pick_level_resource, ww1::clear_4b274c}}) {{
        p = step(memory);
        if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
    }}
    for (int pass = 0; pass < 2; ++pass) {{
        ww1::Surface8 minimap{{{PITCH:#x}, 0x60, std::vector<std::uint8_t>(state.begin() + {mm_at}, state.begin() + {mm_at} + 0x3000)}};
        if (pass == 1) {{
            static const std::uint8_t explored[] = {{{', '.join(str(b) for b in EXPLORED)}}};
            for (std::uint32_t k = 0; k < sizeof explored; ++k) memory.w8(0x556410 + k, explored[k], 0);
        }}
        p = ww1::draw_minimap(memory, minimap);
        if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
        if (pass == 0) std::copy(minimap.pixels.begin(), minimap.pixels.end(), state.begin() + {mm_at});
        else std::fwrite(minimap.pixels.data(), 1, minimap.pixels.size(), stdout);
        if (pass == 0) {{
            p = ww1::player_start_values(memory, [](int, std::uint32_t) {{ return false; }});
            if (p.unported) {{ std::fprintf(stderr, "unported at %#x\\n", p.unported); return 3; }}
            std::fwrite(state.data(), 1, state.size(), stdout);
        }}
    }}
}}
"""
    names = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "mission_start" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", cp.data_dir / "RES.001"], capture_output=True)
        if result.returncode:
            return None, result.stderr.decode().strip()
    return result.stdout, ""


def main():
    mutate = "--mutate" in sys.argv
    failures = 0
    runs = scenarios()
    for label, path, level, network, side, variant in runs:
        (before, want), house = original(path, level, network, side, variant)
        got, error = port(before, mutate, house)
        if got is None:
            failures += 1
            print(f"FAIL {label}: {error}")
        elif got != want:
            failures += 1
            i = next(n for n in range(len(want)) if want[n] != got[n])
            at = i
            for a, s in REGIONS:
                if at < s:
                    break
                at -= s
            print(f"FAIL {label}: differs first at {a + at:#x} (original {want[i]:#04x}, port {got[i]:#04x})")
        else:
            changed = sum(1 for x, y in zip(before, want) if x != y)
            print(f"PASS {label}: {changed} bytes changed")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
