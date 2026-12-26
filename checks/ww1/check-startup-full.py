#!/usr/bin/env python3
"""Differential check of the whole mission start 0x41f64c (the TASKS 2.1 gate) against
ww1::start_mission (source/ww1/core/mission_begin).

Original, under the QEMU probe: 0x41f64c run from its entry with AL = the level number, the level
loader 0x446a20 and everything it calls included. The calls that need DirectDraw, the Windows
cursor, the sound card and the message box are replaced by stubs that log what they were called
with; the DirectDraw objects at [0x4c2b28] / [0x4c2b30] / [0x4c2c04] are fake objects whose vtable
slots point at those stubs; archive 1 is an image of the RES.001 entries the path reads. The state
is dumped before the call and after it. A network game stops where the original calls the
DirectPlay handshake 0x48977c (TASKS 6.5), with everything before it done.

Port: ww1::start_mission over a ww1::Memory of the first dump, with the level tables filled from it
and the same level file; its MissionScreen logs the same tags.

Compared: every region of game state (the player blocks, the AI blocks, the things, units, houses,
cars, the maps, the event queue, the notice state), the minimap surface, the heap lists walked by
value (the trigger slots, their argument and thing lists, T.+0x51), the screen-call log, and two
rand() draws.

    python3 -I checks/ww1/check-startup-full.py            # compare
    python3 -I checks/ww1/check-startup-full.py --races    # every campaign level
    python3 -I checks/ww1/check-startup-full.py --mutate   # omit the scenario script call: must fail
    python3 -I checks/ww1/check-startup-full.py --grid     # original references for --verify-diff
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
from core_driver import build_driver

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
D = chr(36)  # the AT&T immediate prefix, kept out of the source text

# The tables the port's loader fills itself (source/ww1/core/level.hpp); everything else comes from the
# first dump.  The regions may overlap the tables' extents where the original's memory does.
TABLE = [(0x4da4e0, 8), (0x4da4f0, 8), (0x4d5b78, 0x4800), (0x4f1f28, 0x12000), (0x5044a0, 0x3e000),
         (0x4ea7a0, 0x7788), (0x503f28, 0x578), (0x4e9800, 0xfa0), (0x5440f4, 4), (0x5425b8, 0x1a5e)]
STATE = [(0x4b1900, 0x4b2600 - 0x4b1900), (0x4b2600, 0x4ba000 - 0x4b2600), (0x4ba400, 0x100),
         (0x4c2100, 0x40), (0x4c29e0, 0x4c2db0 - 0x4c29e0), (0x4da378, 0x4da4e0 - 0x4da378),
         (0x4da4e8, 8), (0x544016, 0x5440f4 - 0x544016), (0x5440f8, 0x546000 - 0x5440f8),
         (0x556410, 0x480), (0x556984, 8),
         (0x57a990, 0x4800), (0x57f1b0, 0x2c), (0x57f1ec, 0x400), (0x580a80, 0x5e1dd0 - 0x580a80),
         (0x5e1dd0, 0x612490 - 0x5e1dd0), (0x61254c, 0x612710 - 0x61254c), (0x612760, 0x20),
         (0x6127c4, 0x160),
         (0x61a150, 0x100)]
REGIONS = STATE + TABLE
SIZE = sum(s for _, s in REGIONS)

SLOTS = 0x5e0ae0
THINGS = 0x5044a0
MINIMAP_BYTES = 0x3000
HEAP_DUMP = 0x100000

ARCHIVE = 0x3c0000
LOG, LOGN = 0x3e0000, 0x3e4000
LOG_SIZE = 0x4010
LOGGER = 0x3f8000
STUBS = 0x3f8100
SURFACE, MINIMAP, PITCH = 0x3f0000, 0x3f1000, 0x80
OBJ_A, OBJ_B, OBJ_C = 0x3f5000, 0x3f5100, 0x3f5200
VT_A, VT_B, VT_C = 0x3f5300, 0x3f5400, 0x3f5500
HEAP_START, HEAP_USED, WRAP = 0x3f7000, 0x3f7004, 0x3f7200
SLOT1 = 0x4c29f4 + 0x14  # +0x0c view, +0x10 table
INDEXES = [0xb9, 0xba, 0xbb, 0xbc, 0xbf, 0xe9, 0xed, 0xf1, 0xf5]


def archive_image():
    """RES.001's first dword and table up to the last index asked for, with the whole of each entry
    the path reads placed after it and the table rewritten to point at them."""
    res = (cp.data_dir / "RES.001").read_bytes()
    image = bytearray(4 + 4 * (max(INDEXES) + 1))
    image[0:4] = res[0:4]
    for index in INDEXES:
        offset = struct.unpack_from("<I", res, 4 + 4 * index)[0]
        end = struct.unpack_from("<I", res, 4 + 4 * (index + 1))[0] if 8 + 4 * (index + 1) <= len(res) else len(res)
        here_at = len(image)
        image += res[offset:end]
        struct.pack_into("<I", image, 4 + 4 * index, here_at)
    return bytes(image)


def poke(address, value, size):
    mask = (1 << (8 * size)) - 1
    return {1: f"movb {D}{value & mask},{address}\n", 2: f"movw {D}{value & mask},{address}\n",
            4: f"movl {D}{value & mask},{address}\n"}[size]


def poke_bytes(address, data):
    out, at = "", 0
    while at < len(data):
        chunk = data[at:at + 4]
        if len(chunk) == 4:
            out += f"movl {D}{struct.unpack('<I', chunk)[0]:#x},{address + at}\n"
            at += 4
        else:
            for k, byte in enumerate(chunk):
                out += f"movb {D}{byte},{address + at + k}\n"
            at += len(chunk)
    return out


def dumps():
    return "".join(cp.dump(a, s) for a, s in REGIONS)


# ---------------------------------------------------------------- guest stubs

def logger_source():
    return f"""pushal
movl {D}{LOG},%edi
movl {LOGN},%ebp
lea (%ebp,%ebp,4),%ebp
shll {D}2,%ebp
addl %ebp,%edi
movl %eax,(%edi)
movl %edx,4(%edi)
movl %ecx,8(%edi)
movl %ebx,12(%edi)
movl %esi,16(%edi)
incl {LOGN}
popal
ret
"""


def stub(tag, a="", b="", c="", d="", ret="ret", extra=""):
    """A stub that logs (tag, a, b, c, d) with the registers it was called with and returns."""
    return f"""pushal
{a}
{b}
{c}
{d}
movl {D}{tag},%eax
movl {D}{LOGGER},%ebp
call *%ebp
popal
{extra}
{ret}
"""


def build_stubs():
    """Puts the logging stubs and the fake DirectDraw objects into the probe's image."""
    qemu_probe.put(LOGGER, qemu_probe.assemble(logger_source()))
    at = STUBS
    where = {}

    def install(name, source, size=0x100):
        nonlocal at
        qemu_probe.put(at, qemu_probe.assemble(source))
        where[name] = at
        at += size
        return at - size

    # 0x47c854: the sound card; EAX is the sound.
    install("sound", stub(2, "movl %eax,%edx\nxorl %ecx,%ecx\nxorl %ebx,%ebx\nxorl %esi,%esi\n"))
    # 0x41191c: the palette; the registers it must leave alone (ECX = -1, EBX = 3) survive.
    install("palette", stub(7, "movl %eax,%edx\nxorl %ecx,%ecx\nxorl %ebx,%ebx\nxorl %esi,%esi\n"))
    # 0x413c40 / 0x413ab4 / 0x413e30: the notice's layers; EAX surface, EDX layer.
    install("erase", stub(9, "movl %edx,%ecx\nmovl %eax,%edx\nxorl %ebx,%ebx\nxorl %esi,%esi\n"))
    install("surfaces", stub(10, "xorl %edx,%edx\nxorl %ecx,%ecx\nxorl %ebx,%ebx\nxorl %esi,%esi\n"))
    install("draw", stub(11, "movl %edx,%ecx\nmovl %eax,%edx\nxorl %ebx,%ebx\nxorl %esi,%esi\n"))
    # 0x41051c: the reporter; the level is its first stack argument, EAX 0 means "do not quit".
    install("report", stub(20, "movl 36(%esp),%edx\nxorl %ecx,%ecx\nxorl %ebx,%ebx\nxorl %esi,%esi\n",
                           extra="xorl %eax,%eax\n"))
    # 0x4138b0 (four stack arguments), 0x419880, 0x414a54 (one): the terrain view's drawing.
    install("frame", f"ret {D}16\n")
    install("things", "ret\n")
    install("clip", f"ret {D}4\n")
    # The DirectDraw methods, with the arguments the original passes them.
    install("blit_fast", f"""pushal
movl 40(%esp),%eax
movl (%eax),%edx
movl 4(%eax),%ecx
movl 8(%eax),%ebx
movl 12(%eax),%esi
movl {D}3,%eax
movl {D}{LOGGER},%ebp
call *%ebp
popal
xorl %eax,%eax
ret {D}0x18
""")
    install("blt_view", f"""pushal
movl 40(%esp),%edx
movl 52(%esp),%ecx
xorl %ebx,%ebx
xorl %esi,%esi
movl {D}4,%eax
movl {D}{LOGGER},%ebp
call *%ebp
popal
xorl %eax,%eax
ret {D}0x18
""")
    install("flip_back", f"""pushal
movl 40(%esp),%edx
movl 44(%esp),%ecx
xorl %ebx,%ebx
xorl %esi,%esi
movl {D}5,%eax
movl {D}{LOGGER},%ebp
call *%ebp
popal
xorl %eax,%eax
ret {D}0xc
""")
    install("flip_front", f"""pushal
movl 40(%esp),%edx
movl 44(%esp),%ecx
xorl %ebx,%ebx
xorl %esi,%esi
movl {D}6,%eax
movl {D}{LOGGER},%ebp
call *%ebp
popal
xorl %eax,%eax
ret {D}0xc
""")
    # 0x4216fc's Lock / Unlock on the minimap surface [0x54252c].
    qemu_probe.put(SURFACE, struct.pack("<I", SURFACE + 0x10))
    qemu_probe.put(SURFACE + 0x10 + 0x64, struct.pack("<I", SURFACE + 0x100))
    qemu_probe.put(SURFACE + 0x10 + 0x80, struct.pack("<I", SURFACE + 0x180))
    qemu_probe.put(SURFACE + 0x100, qemu_probe.assemble(
        f"movl 12(%esp),%eax\nmovl {D}{MINIMAP},0x24(%eax)\nmovl {D}{PITCH},0x10(%eax)\n"
        f"xorl %eax,%eax\nret {D}20\n"))
    qemu_probe.put(SURFACE + 0x180, qemu_probe.assemble(f"xorl %eax,%eax\nret {D}8\n"))
    # the stand-in's own writes are made before 0x4216fc runs, so the port (which does not model
    # the Lock) and the original agree on them
    qemu_probe.put(WRAP, qemu_probe.assemble(
        f"movl {D}{SURFACE},0x54252c\nmovl {D}0,0x5425b4\nmovl {D}{PITCH},0x542544\n"
        f"movl {D}{MINIMAP},0x542558\nmovl {D}0x4216fc,%eax\njmp *%eax\n"))
    # the fake objects and their vtables
    for obj, vt in ((OBJ_A, VT_A), (OBJ_B, VT_B), (OBJ_C, VT_C)):
        qemu_probe.put(obj, struct.pack("<I", vt))
    qemu_probe.put(VT_A + 0x58, struct.pack("<I", where["flip_back"]))
    qemu_probe.put(VT_B + 0x14, struct.pack("<I", where["blit_fast"]))
    qemu_probe.put(VT_C + 0x14, struct.pack("<I", where["blt_view"]))
    qemu_probe.put(VT_C + 0x2c, struct.pack("<I", where["flip_front"]))
    # the routines themselves
    for routine, name in ((0x47c854, "sound"), (0x41191c, "palette"), (0x413c40, "erase"),
                          (0x413ab4, "surfaces"), (0x413e30, "draw"), (0x41051c, "report"),
                          (0x4138b0, "frame"), (0x419880, "things"), (0x414a54, "clip")):
        qemu_probe.jump(routine, where[name])
    # 0x41fa5b calls 0x4216fc; the stand-in's writes are made first, so the wrapper replaces the
    # call (not the routine) and returns where the original's call would
    qemu_probe.put(0x41fa5b, b"\xe8" + struct.pack("<i", WRAP - 0x41fa60))


def scenarios(all_campaign=False):
    """(label, path, level, network, pokes, counter, windowed) per run."""
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    archive = levels_dat.read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    campaign = [n for n in range(1, count + 1) if not archive[offsets[n - 1]:offsets[n]].startswith(b"EMPTY")]
    # The level passed in AL must match the side and mission used by 0x46060c.
    campaign_order = [list(range(1, 8)) + [55, 61, 66], list(range(8, 15)) + [59, 64, 75],
                      list(range(15, 22)) + [56, 70, 72], list(range(22, 29)) + [52, 63, 73]]
    assert sorted(level for levels in campaign_order for level in levels) == campaign
    runs = []
    for side, levels in enumerate(campaign_order):
        missions = range(len(levels)) if all_campaign else [0]
        for mission in missions:
            level = levels[mission]
            pokes = [(0x4b342c, 1, 1), (0x4b342e, side, 1), (0x544122, side, 1),
                     (0x4b66e8, mission, 4), (0x4b2663, 1, 1), (0x4b2666, 1, 1)]
            runs.append((f"LEVELS.DAT {level} side {side}", levels_dat, level, False, pokes, 0, 0))
    if not all_campaign:
        # the windowed present and a notice that is already showing
        label, path, level, network, pokes, _, _ = runs[2]
        runs.append((f"{label}, windowed", path, level, network, pokes, 0, 1))
        runs.append((f"{label}, notice showing", path, level, network, pokes, 1, 0))
    maps = sorted((cp.data_dir / "NETWORK").glob("*.LVL"))
    peopled = [m for m in maps if not m.name.startswith("BLANK")]
    for n, path in enumerate((peopled[0], peopled[len(peopled) // 2])):
        pokes = [(0x4b342c, 1 + n, 1), (0x4b342e, 1 + n, 1), (0x4b66e8, 0, 4),
                 (0x61254c, 1 - n, 4), (0x612765, 2 - 2 * n, 1), (0x4b2663, 1, 1), (0x4b2666, 1, 1)]
        for o in range(8):  # slot type +0, race +9 (4 keeps the unit's own race)
            pokes += [(0x61a150 + 0xe * o, (1, 0, 2, 1, 0, 1, 1, 0)[(o + n) % 8], 1),
                      (0x61a150 + 0xe * o + 9, (4, 2, 0, 1, 3, 4, 2, 1)[(o + n) % 8], 1)]
        runs.append((f"{path.name} local {1 + n}", path, 0, True, pokes, 0, 0))
    return runs


def prepare_original(path, network, pokes, counter, windowed):
    qemu_probe.put(ARCHIVE, archive_image())
    build_stubs()
    body = f"movl {D}{1 if network else 0},0x4b66ec\n"
    body += "".join(poke(a, v, s) for a, v, s in pokes)
    body += f"movl {D}{ARCHIVE},{SLOT1 + 0xc}\nmovl {D}{ARCHIVE + 4},{SLOT1 + 0x10}\n"
    body += f"movl {D}{OBJ_A},0x4c2b28\nmovl {D}{OBJ_B},0x4c2b30\nmovl {D}{OBJ_C},0x4c2c04\n"
    body += f"movb {D}{counter},0x4c2c24\nmovl {D}{windowed},0x4c2bf4\n"
    stubs = qemu_probe.file_stubs(path)
    stubs["PeekMessageA"] = f"xorl %eax,%eax\nret {D}20"
    stubs["GetFileAttributesA"] = f"movl {D}0x20,%eax\nret {D}4"
    stubs["SetCursor"] = stub(1, "movl 36(%esp),%edx\nxorl %ecx,%ecx\nxorl %ebx,%ebx\nxorl %esi,%esi\n",
                              ret=f"ret {D}4")
    return body, stubs


def original(path, level, network, pokes, counter, windowed):
    body, stubs = prepare_original(path, network, pokes, counter, windowed)
    if network:
        body += poke_bytes(0x6129f4, path.name.encode() + b"\0")
        # Stop at the handshake call after the network AI state has been written.
        body += (f"call 8f\n8: popl %eax\naddl {D}(after - 8b),%eax\nsubl {D}0x41fc88,%eax\n"
                 f"movb {D}0xe9,0x41fc83\nmovl %eax,0x41fc84\n")
    body += f"movl 0x2f0ff8,%eax\nmovl %eax,{HEAP_START}\n"
    body += f"movl {D}0,{LOGN}\n" + dumps() + cp.dump(MINIMAP, MINIMAP_BYTES)
    body += f"movb {D}{level},%al\nmovl {D}0x41f64c,%ecx\ncall *%ecx\n"
    body += "after:\n" + dumps() + cp.dump(MINIMAP, MINIMAP_BYTES)
    body += f"movl 0x2f0ff8,%ecx\nsubl {HEAP_START},%ecx\nmovl %ecx,{HEAP_USED}\n"
    body += cp.dump(LOG, LOG_SIZE) + cp.dump(HEAP_USED, 4) + cp.dump(HEAP_START, 4)
    body += f"movl {HEAP_USED},%ecx\nmovl {HEAP_START},%esi\nmovw {D}0xe9,%dx\nrep outsb\n"
    body += (f"movl {D}0x49a7cc,%ecx\ncall *%ecx\nmovl {D}4,%ecx\n9: outb %al,{D}0xe9\n"
             "shrl $8,%eax\nloop 9b\n") * 2
    data = qemu_probe.run(body, stubs=stubs, modules=[path], timeout=45)
    per = SIZE + MINIMAP_BYTES
    before, want = data[:per], data[per:2 * per]
    at = 2 * per
    log = data[at:at + LOG_SIZE]
    at += LOG_SIZE
    used, hbase = struct.unpack_from("<II", data, at)
    at += 8
    if used > HEAP_DUMP or len(data) != at + used + 8:
        raise RuntimeError(f"incomplete capture: {len(data)} bytes, heap size {used:#x}")
    heap = data[at:at + used]
    draws = data[at + used:at + used + 8]
    return before, (want[:SIZE], want[SIZE:], log, heap, draws, hbase)


def grid_reference():
    """Emit the original references for the integrated LEVELS.DAT 11 check."""
    fixture = next(run for run in scenarios(all_campaign=True) if run[2] == 11)
    _, path, level, network, pokes, counter, windowed = fixture
    # Make a missed minimap redraw visible even though the explored map starts empty.
    qemu_probe.put(MINIMAP, bytes([0xa5]) * MINIMAP_BYTES)
    _, (state, minimap, log, _, draws, _) = original(path, level, network, pokes, counter, windowed)

    def region(address, size):
        offset = 0
        for base, length in REGIONS:
            if base <= address and address + size <= base + length:
                start = offset + address - base
                return state[start:start + size]
            offset += length
        raise ValueError(f"missing region {address:#x} ({size:#x} bytes)")

    things = bytearray(region(THINGS, 0x3e000))
    for offset in range(0, len(things), 0x7c):
        for field in (0x31, 0x51):
            things[offset + field:offset + field + 4] = bytes(4)
    for name, data in (
        ("players", region(0x544122, 12 * 0x101)),
        ("AI", region(0x580a80, 13 * 0x7628)),
        ("things", things),
        ("units", region(0x4ea7a0, 0x7788)),
        ("thing map", region(0x4f1f28, 0x12000)),
        ("events", region(0x5425b8, 0x1a5e)),
        ("minimap", minimap),
    ):
        print(f"{name} CRC-32: {zlib.crc32(data):#010x}")
    print("trigger slots:", sum(bool(p) for p in struct.unpack("<50I", region(SLOTS, 200))))
    print("screen calls:", struct.unpack_from("<I", log, LOGN - LOG)[0])
    print("rand draws:", *struct.unpack("<II", draws))


# ---------------------------------------------------------------- port

DRIVER = r"""
#include "core/mission_begin.hpp"
#include "core/exe.hpp"
#include "core/heap.hpp"
#include "core/level.hpp"
#include "core/resources.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
struct Region { std::uint32_t address, size; };
const Region kState[] = {STATE_TABLE};
const Region kTable[] = {TABLE_TABLE};

class Log final : public ww1::MissionScreen {
public:
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(LOG_SIZE, 0);
    std::uint32_t count = 0;
    void record(std::uint32_t tag, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
        const std::uint32_t at = 20 * count;
        if (at + 20 > bytes.size()) return;
        const std::uint32_t values[5] = {tag, a, b, c, d};
        for (int k = 0; k < 5; ++k)
            for (int i = 0; i < 4; ++i) bytes[at + 4 * k + i] = static_cast<std::uint8_t>(values[k] >> (8 * i));
        ++count;
    }
    void set_cursor(ww1::Memory&, std::uint32_t handle) override { record(1, handle, 0, 0, 0); }
    void sound(ww1::Memory&, std::uint32_t which) override { record(2, which, 0, 0, 0); }
    std::uint32_t blit_fast(ww1::Memory&, std::uint32_t left, std::uint32_t top, std::uint32_t width,
                            std::uint32_t height, std::uint32_t) override {
        record(3, left, top, left + width, top + height);
        return 0;
    }
    std::uint32_t blt_view(ww1::Memory&) override { record(4, 0x4c2110, 0x1000000, 0, 0); return 0; }
    void flip_back(ww1::Memory& m) override { record(5, 1, m.u32(0x4c2bf4, 0), 0, 0); }
    std::uint32_t flip_front(ww1::Memory& m) override { record(6, m.u32(0x4c2bf4, 0), 1, 0, 0); return 0; }
    void set_palette(ww1::Memory&, std::uint32_t id) override { record(7, id, 0, 0, 0); }
    void draw_view(ww1::Memory&, std::uint32_t) override {}
    void erase_layer(ww1::Memory&, std::uint32_t surface, std::uint32_t layer) override { record(9, surface, layer, 0, 0); }
    void build_surfaces(ww1::Memory&) override { record(10, 0, 0, 0, 0); }
    void draw(ww1::Memory&, std::uint32_t surface, std::uint32_t layer) override { record(11, surface, layer, 0, 0); }
};

std::vector<std::uint8_t> slurp(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), {});
}
}  // namespace

int main(int, char** argv) {
    std::vector<std::uint8_t> state = slurp(argv[1]);
    const std::vector<std::uint8_t> level_file = slurp(argv[2]);
    ww1::Resources resources = ww1::Resources::open(argv[3]);
    const bool network = std::strcmp(argv[4], "1") == 0;
    const std::uint8_t level = static_cast<std::uint8_t>(std::atoi(argv[5]));

    // the level tables, from the first dump
    ww1::LevelTables tables;
    std::size_t at = STATE_SIZE;
    for (const Region& r : kTable) {
        std::uint8_t* field = nullptr;
        if (r.address == 0x4da4e0) field = tables.base_set.data();
        else if (r.address == 0x4da4f0) field = tables.border_set.data();
        else if (r.address == 0x4d5b78) field = tables.terrain_map.data();
        else if (r.address == 0x4f1f28) field = tables.thing_map.data();
        else if (r.address == 0x5044a0) field = tables.things.data();
        else if (r.address == 0x4ea7a0) field = tables.units.data();
        else if (r.address == 0x503f28) field = tables.houses.data();
        else if (r.address == 0x4e9800) field = tables.cars.data();
        else if (r.address == 0x5440f4) field = tables.end_marker.data();
        else if (r.address == 0x5425b8) field = tables.block_5425b8.data();
        std::memcpy(field, state.data() + at, r.size);
        at += r.size;
    }

    ww1::Memory memory;
    std::size_t offset = 0;
    std::size_t maps_at = 0;
    for (const Region& r : kState) {
        if (r.address == 0x57a990) maps_at = offset;
        memory.map(r.address, std::span<std::uint8_t>(state).subspan(offset, r.size));
        offset += r.size;
    }
    const auto exe = ww1::ExeImage::load(argv[6]);
    if (!exe) return 2;
    memory.map(0x4445a0, exe->bytes(0x4445a0, 0x10));  // the constant 0x447058 copies into its frame
    memory.map(0x415958, exe->bytes(0x415958, 4));    // the dword 0x41f4e8 reads for a seat profile
    memory.map(0x4604e0, exe->bytes(0x4604e0, 300));    // 0x46060c's case table (75 entries)
    ww1::Heap heap(memory);
    ww1::WatcomRand rand;
    ww1::Surface8 minimap{PITCH, 0x60,
                          std::vector<std::uint8_t>(state.begin() + STATE_SIZE + TABLE_SIZE,
                                                    state.begin() + STATE_SIZE + TABLE_SIZE + MINIMAP_BYTES)};
    Log log;

    ww1::MissionStart mission{
        .memory = memory, .tables = tables, .resources = resources, .heap = heap,
        .maps = std::span<std::uint8_t>(state).subspan(maps_at, 0x4800), .rand = rand,
        .screen = &log, .minimap = &minimap, .level_file = level_file, .level = level,
        .pump = {},
        .report = [&](int l, std::uint32_t) { log.record(20, static_cast<std::uint32_t>(l), 0, 0, 0); return false; },
        .missing = [&](int l, std::uint32_t, std::uint32_t) { log.record(20, static_cast<std::uint32_t>(l), 0, 0, 0); return false; },
        .level_error = [&](int l, const std::string&) { log.record(20, static_cast<std::uint32_t>(l), 0, 0, 0); return false; },
    };
    const ww1::MissionStartResult result = ww1::start_mission(mission);
    const std::uint32_t expected = network ? 0x48977c : 0;
    if (result.quit || result.unported != expected) {
        std::fprintf(stderr, "unported at %#x (quit %d)\n", result.unported, result.quit ? 1 : 0);
        return 3;
    }

    std::vector<std::uint8_t> out;
    for (const Region& r : kState)
        for (std::uint32_t i = 0; i < r.size; ++i) out.push_back(memory.u8(r.address + i, 0));
    for (const Region& r : kTable)
        for (std::uint32_t i = 0; i < r.size; ++i) out.push_back(memory.u8(r.address + i, 0));
    for (std::uint32_t i = 0; i < MINIMAP_BYTES; ++i) out.push_back(minimap.pixels[i]);
    for (std::uint32_t k = 0; k < 4; ++k) log.bytes[LOGN_OFFSET + k] = static_cast<std::uint8_t>(log.count >> (8 * k));
    out.insert(out.end(), log.bytes.begin(), log.bytes.end());
    for (std::uint32_t i = 0; i < HEAP_DUMP; ++i) out.push_back(memory.u8(0x10000000 + i, 0));
    std::uint8_t draws[8];
    for (int d = 0; d < 2; ++d) {
        const auto r = static_cast<std::uint32_t>(rand.next());
        for (int i = 0; i < 4; ++i) draws[4 * d + i] = static_cast<std::uint8_t>(r >> (8 * i));
    }
    out.insert(out.end(), draws, draws + 8);
    std::fwrite(out.data(), 1, out.size(), stdout);
}
"""

def build_port(work, mutate):
    source = (root / "source/ww1/core/mission_begin.cpp").read_text()
    if mutate:
        old = "if (memory.u8(0x4b2666, 0x41fb95) != 0)"
        assert old in source, "the mutation's line is not in mission_begin.cpp"
        source = source.replace(old, "if (memory.u8(0x4b2666, 0x41fb95) == 0)")
    text = DRIVER.replace("STATE_TABLE", ", ".join(f"{{{a:#x}, {s:#x}}}" for a, s in STATE))
    text = text.replace("TABLE_TABLE", ", ".join(f"{{{a:#x}, {s:#x}}}" for a, s in TABLE))
    text = text.replace("STATE_SIZE", f"{sum(s for _, s in STATE):#x}")
    text = text.replace("TABLE_SIZE", f"{sum(s for _, s in TABLE):#x}")
    text = text.replace("LOG_SIZE", f"{LOG_SIZE:#x}")
    text = text.replace("LOGN_OFFSET", f"{LOGN - LOG:#x}")
    text = text.replace("MINIMAP_BYTES", f"{MINIMAP_BYTES:#x}")
    text = text.replace("HEAP_DUMP", f"{HEAP_DUMP:#x}")
    text = text.replace("PITCH", f"{PITCH:#x}")
    return build_driver(work, text, mission_begin=source)


def port(driver, work, state, path, network, level):
    (work / "state.bin").write_bytes(state)
    try:
        result = subprocess.run([str(driver), str(work / "state.bin"), str(path), str(cp.data_dir),
                                 "1" if network else "0", str(level), str(qemu_probe.app / "WW.EXE")],
                                capture_output=True, timeout=45)
    except subprocess.TimeoutExpired:
        return None, "the port did not finish"
    if result.returncode:
        return None, result.stderr.decode().strip()
    out = result.stdout
    if len(out) != SIZE + MINIMAP_BYTES + LOG_SIZE + HEAP_DUMP + 8:
        return None, f"incomplete port dump: {len(out)} bytes"
    return (out[:SIZE], out[SIZE:SIZE + MINIMAP_BYTES], out[SIZE + MINIMAP_BYTES:SIZE + MINIMAP_BYTES + LOG_SIZE],
            out[SIZE + MINIMAP_BYTES + LOG_SIZE:-8], out[-8:]), ""


# ---------------------------------------------------------------- comparison

def script_lists(u32):
    """Decode the trigger slots and thing-owned script lists by value."""
    def u16(a):
        v = u32(a)
        return None if v is None else v & 0xffff

    def u8(a):
        v = u32(a)
        return None if v is None else v & 0xff

    def chain(p):
        out = []
        seen = set()
        while p:
            if p in seen:
                raise ValueError(f"cyclic script list at {p:#x}")
            seen.add(p)
            v = u32(p)
            if v is None:
                return out + [f"raw {p:#x}"]
            out.append(v)
            p = u32(p + 4)
        return out

    def args(p, parents=frozenset()):
        out = []
        seen = set(parents)
        while p:
            if p in seen:
                raise ValueError(f"cyclic script arguments at {p:#x}")
            seen.add(p)
            v, k = u32(p), u32(p + 4)
            if v is None:
                return out + [f"raw {p:#x}"]
            out.append((k, chain(v) if k == 1 else (u16(v), u16(v + 2)) if k == 4 else
                        args(v, seen) if k == 5 else v))
            p = u32(p + 8)
        return out

    slots = []
    for i in range(50):
        r = u32(SLOTS + 4 * i)
        slots.append(None if r == 0 else (u32(r), u32(r + 4), u8(r + 0x10), u8(r + 0x11), args(u32(r + 8)),
                                          chain(u32(r + 0xc))))
    per = []
    for t in range(1, 0x800):
        T = THINGS + 0x7c * t
        per.append((chain(u32(T + 0x51)), chain(u32(T + 0x31))))
    return slots, per


def describe(mem, hbase, heap):
    """The heap lists walked by value, and the memory with the walked pointers masked."""
    offsets, at = {}, 0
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

    slots, per = script_lists(u32)
    masked = bytearray(mem)
    off = offsets[THINGS][0]
    for t in range(0x800):
        for field in (0x31, 0x51):
            at = off + 0x7c * t + field
            masked[at:at + 4] = b"\0" * 4
    boff = offsets[0x580a80][0]
    masked[boff + SLOTS - 0x580a80:boff + SLOTS - 0x580a80 + 200] = b"\0" * 200
    return slots, per, bytes(masked)


def where(index):
    at = index
    for a, s in REGIONS:
        if at < s:
            return a + at
        at -= s
    return None


def compare_runs(runs, work, driver):
    failures = 0
    for label, path, level, network, pokes, counter, windowed in runs:
        try:
            before, (want_mem, want_map, want_log, want_heap, want_draws, hbase) = original(
                path, level, network, pokes, counter, windowed)
        except (RuntimeError, subprocess.TimeoutExpired) as error:
            failures += 1
            print(f"FAIL {label}: original capture failed ({error})")
            continue
        got, error = port(driver, work, before, path, network, level)
        if got is None:
            failures += 1
            print(f"FAIL {label}: {error}")
            continue
        have_mem, have_map, have_log, have_heap, have_draws = got
        want = describe(want_mem, hbase, want_heap)
        have = describe(have_mem, 0x10000000, have_heap)
        names = ("slots", "things", "memory")
        diff = next((n for n, a, b in zip(names, want, have) if a != b), None)
        if diff == "memory":
            i = next(n for n in range(len(want[2])) if want[2][n] != have[2][n])
            detail = f" at {where(i):#x} (original {want[2][i]:#04x}, port {have[2][i]:#04x})"
        elif diff:
            i = next(i for i, (a, b) in enumerate(zip(want[names.index(diff)], have[names.index(diff)])) if a != b)
            detail = (f" #{i}: {str(want[names.index(diff)][i])[:120]} vs "
                      f"{str(have[names.index(diff)][i])[:120]}")
        else:
            detail = ""
        if diff:
            failures += 1
            print(f"FAIL {label}: {diff} differ{detail}")
        elif want_map != have_map:
            failures += 1
            i = next(n for n in range(len(want_map)) if want_map[n] != have_map[n])
            print(f"FAIL {label}: minimap differs at {i:#x} (original {want_map[i]:#04x}, port {have_map[i]:#04x})")
        elif want_log != have_log:
            failures += 1
            n = struct.unpack_from("<I", want_log, LOGN - LOG)[0]
            m = struct.unpack_from("<I", have_log, LOGN - LOG)[0]
            if n != m:
                print(f"FAIL {label}: {n} screen calls, the port made {m}")
            else:
                i = next(k for k in range(LOG_SIZE) if want_log[k] != have_log[k])
                print(f"FAIL {label}: screen call {i // 20} differs at byte {i % 20} "
                      f"(original {want_log[i]:#04x}, port {have_log[i]:#04x})")
        elif want_draws != have_draws:
            failures += 1
            print(f"FAIL {label}: rand state differs (original {want_draws.hex()}, port {have_draws.hex()})")
        else:
            calls = struct.unpack_from("<I", want_log, LOGN - LOG)[0]
            used = sum(1 for s in want[0] if s)
            print(f"PASS {label}: {used} trigger slots, {sum(1 for p in want[1] if p[0])} things with "
                  f"triggers, {calls} screen calls, rand {want_draws.hex()}")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


def main():
    if "--grid" in sys.argv:
        grid_reference()
        return 0
    runs = scenarios(all_campaign="--races" in sys.argv)
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        driver = build_port(work, "--mutate" in sys.argv)
        return compare_runs(runs, work, driver)


if __name__ == "__main__":
    sys.exit(main())
