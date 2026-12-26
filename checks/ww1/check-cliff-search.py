"""Compare the controlled level 4 cliff search against WW.EXE."""
from pathlib import Path
import runpy
import struct
import zlib

loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
emit, poke, call = loaded["emit"], loaded["poke"], loaded["call"]
scenario = next(row for row in loaded["startup"]["scenarios"](all_campaign=True) if row[2] == 4)
t, u = 0x5044a0 + 124 * 436, 0x4eba60
cell = 193 * 68
component = 0x5e1dd0 + 4 * cell
item = 0x5044a0 + 124 * 438
snapshot = (emit(t + 4, 20) + emit(u + 4, 22) + emit(u + 84, 8) +
            emit(0x4b3ae4, 4) + emit(0x5425b8, 9 * 30) +
            emit(0x4f1f28 + 2 * cell, 2) + emit(component, 4) +
            emit(0x544d10 + 4 * 103, 4) + emit(0x57cd90 + cell // 8, 1) +
            emit(item, 29) + emit(0x5044a0 + 124 * 468, 29) +
            emit(0x4f1f28 + 2 * (cell + 192), 2) + emit(0x544124 + 2 * 257, 8) +
            emit(0x587b0a + 3 * 0x7628 + 0x1c0, 2) +
            emit(0x4ebd30 + 2, 2) + emit(0x4ebd30 + 84, 4) + emit(0x4ebd30 + 97, 8) +
            emit(0x5044a0 + 124 * 442 + 4, 20) + emit(0x4ebd30 + 20, 2) +
            emit(0x544124 + 514 + 8, 4) + emit(0x544188 + 514, 4) +
            "movl 0x61de10,%esi\naddl $12,%esi\nmovl $4,%ecx\nmovw $0xe9,%dx\nrep outsb\n")
setup = (poke(0x4b6e84, 4, 4) + poke(0x4f1f28 + 2 * 193 * 68, 0x31b4, 2) +
         poke(component, 0x10000, 4) + call(0x426344, 67, 68, 436, 2))
# Independent test of the 0x4816a4 neighbor order after removing the center.
offsets = (-192, 1, 192, -1, 2, 194, 0)
split = poke(0x612488, 400, 4) + "".join(poke(component + 4 * n, 400, 4) for n in offsets)
split += call(0x4816a4, 68, 68, 0, 0) + emit(0x612488, 4)
split += "".join(emit(component + 4 * n, 4) for n in offsets)

tick = loaded["timer_tick"]() + snapshot
second = poke(0x4b2660, 1, 1) + poke(0x4f1f28 + 2 * (cell + 192), 0x3000, 2)
refs = Path(__file__).resolve().parents[2] / "source/ww1/core/cliff_search_refs.inc"
expected = [int(line.split(",")[0], 16) for line in refs.read_text().splitlines()]
assert len(expected) == 421 + 1041
for delivery in (False, True):
    route = (tick * 169 + second + f"again:\n{tick}\n cmpl $1210,0x542530\n jb again\n"
             if delivery else tick * 420)
    data = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                              after_click=setup + snapshot + route + split)
    frames = 1211 if delivery else 421
    for frame in range(frames):
        row = bytearray(data[453 * frame:453 * (frame + 1)])
        head, tail = struct.unpack_from("<II", row, 20)
        struct.pack_into("<II", row, 20, bool(head), head == tail)
        count, = struct.unpack_from("<I", row, 50)
        assert count < 30
        checksum = zlib.crc32(row[:54 + 9 * (count + 1)] + row[324:])
        index = 421 + frame - 170 if delivery and frame >= 170 else frame
        if checksum != expected[index]:
            raise SystemExit(f"FAIL cliff delivery={delivery} timer {frame} checksum {checksum:#x}")
    labels = struct.unpack_from("<8I", data, frames * 453)
    if labels != (403, 400, 401, 402, 403, 401, 401, 0):
        raise SystemExit(f"FAIL cliff component split {labels}")
print("PASS original cliff search through 420, two-item delivery and event 11 through 1210 and component split")

# Tick 172 changes terrain after copying it into the viewport. Check the
# terrain surface immediately and the presented map on both 172 and 173.
size = loaded["TERRAIN_SIZE"]
# Walk the priority buckets at 172. A sprite can be covered by a later draw.
sprites = """
    movl 0x5425a0,%edi
    movl 0x5425ac,%ebp
7:  decl %edi
    js 9f
    movl (%ebp,%edi,8),%ebx
6:  testl %ebx,%ebx
    jz 7b
    cmpw $1,4(%ebx)
    jne 8f
    cmpw $459,26(%ebx)
    je 5f
    cmpw $436,26(%ebx)
    jne 8f
5:  leal 6(%ebx),%esi
    movl $22,%ecx
    movw $0xe9,%dx
    rep outsb
8:  movl (%ebx),%ebx
    jmp 6b
9:
"""
raw = loaded["original"](171, scenario=scenario, ground_click=False, reset_visibility=True,
                         after_click=setup, render="harvest", after_presentation=sprites)
raw = raw[-(5 * size + 6 + 44):]
queue = 3 * size + 4
nodes = tuple(struct.iter_unpack("<hhIHHHIHH", raw[queue:queue + 44]))
if nodes != ((21, 104, 0x8001002f, 29, 2, 2, 0x3284, 3, 436),
             (237, 104, 0x80010029, 1, 2, 2, 0x3944, 3, 459)):
    raise SystemExit(f"FAIL visible harvest sprites {nodes}")
raw = raw[:queue] + raw[queue + 44:]
surfaces = []
for index, (ground, checksum) in enumerate(((0x3000, 0xcd48fba1), (0x4000, 0xba142f99), (0x4000, 0x1ae257e6))):
    start = index * (2 * size + 2)
    pixels = raw[start:start + size]
    surfaces.append(pixels)
    if struct.unpack_from("<H", raw, start + size)[0] != ground or zlib.crc32(pixels) != checksum:
        raise SystemExit(f"FAIL harvest terrain surface {index} {zlib.crc32(pixels):#x}")
    if index < 2:
        start += size + 2
        viewport = b"".join(raw[start + 640 * y:start + 640 * y + 518] for y in range(453))
        if zlib.crc32(viewport) != (0x3cb96535, 0xcd3d4e54)[index]:
            raise SystemExit(f"FAIL harvest viewport {172 + index} {zlib.crc32(viewport):#x}")
changes = [sum(a != b for a, b in zip(left, right)) for left, right in zip(surfaces, surfaces[1:])]
if changes != [726, 2304]:
    raise SystemExit(f"FAIL harvest changed pixels {changes}")
print("PASS original visible cliff harvest, clipped and full redraws and presented map at 172 and 173")
