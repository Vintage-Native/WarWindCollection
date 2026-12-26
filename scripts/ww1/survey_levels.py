#!/usr/bin/env python3
"""Parse every level of the installation with the block layout WW.EXE's loader reads
(docs/ww1/data-formats.md, "Levels"), and report each block's stored record size and count.

Levels: SCENARIO/LEVELS.DAT entries (1-based; EMPTY placeholders are listed) and NETWORK/*.LVL.
A level parses when the blocks end exactly at the end of its data.

Usage: python3 -I scripts/ww1/survey_levels.py [gamedata]
"""
import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from game_paths import installation

# Section readers called by 0x446a20, in order: (table address, record stride, maximum count).
BLOCKS = [
    (0x4da4e0, 1, 8),        # 0x444dbc, first block
    (0x4da4f0, 1, 8),        # 0x444dbc, second block
    (0x4d5b78, 2, 0x2400),   # 0x444e3c
    (0x4f1f28, 2, 0x9000),   # 0x444efc
    (0x5044a0, 0x7c, 0x800), # 0x444f3c: entities
    (0x4ea7a0, 0x78, 0xff),  # 0x444fa0
    (0x503f28, 7, 0xc8),     # 0x445004
    (0x4e9800, 0x28, 0x64),  # 0x445068
    (0x5440f4, 4, 1),        # 0x44516c
]


def parse(data):
    """[(table, stored size, stored count)] and the end offset; raises ValueError when malformed."""
    if data[:6] != b"WARMAP":
        raise ValueError(f"tag {data[:6]!r}")
    if struct.unpack_from("<I", data, 6)[0] != 1:
        raise ValueError("version is not 1")
    at, blocks = 10, []
    for table, stride, limit in BLOCKS:
        size, count = struct.unpack_from("<II", data, at)
        if size > stride or count > limit:  # 0x444c10, 0x444c57: "size too large"
            raise ValueError(f"block {table:#x}: size {size}, count {count}")
        at += 8 + size * count
        blocks.append((table, size, count))
    return blocks, at


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else installation("ww1"))
    archive = (root / "Data/SCENARIO/LEVELS.DAT").read_bytes()
    count = struct.unpack_from("<I", archive, 0)[0]
    offsets = struct.unpack_from(f"<{count + 1}I", archive, 4)
    levels = [(f"LEVELS.DAT {i + 1}", archive[offsets[i]:offsets[i + 1]]) for i in range(count)]
    levels += [(f"NETWORK/{p.name}", p.read_bytes()) for p in sorted((root / "Data/NETWORK").glob("*.LVL"))]
    shapes = collections.Counter()
    empty, failed = [], 0
    for name, data in levels:
        if data.startswith(b"EMPTY"):
            empty.append(name)
            continue
        try:
            blocks, end = parse(data)
        except ValueError as error:
            print(f"FAIL {name}: {error}")
            failed += 1
            continue
        if end != len(data):
            print(f"FAIL {name}: blocks end at {end} of {len(data)} bytes")
            failed += 1
            continue
        shapes[tuple((size, n) for _, size, n in blocks)] += 1
    print(f"{len(levels) - len(empty) - failed} levels parsed, {failed} failed, {len(empty)} EMPTY "
          f"({', '.join(e.split()[-1] for e in empty if e.startswith('LEVELS'))})")
    for shape, n in shapes.most_common():
        print(f"{n:4} x " + "  ".join(f"{t:#x}:{s}x{c}" for (t, _, _), (s, c) in zip(BLOCKS, shape)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
