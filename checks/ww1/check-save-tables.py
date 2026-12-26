#!/usr/bin/env python3
"""Interrupt a briefing or Level 1 Load after the map, continuing once at the abort prompt."""
import argparse
from pathlib import Path
import runpy
import struct
import sys
import tempfile

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--moving", dest="save", action="store_const", const="moving",
                  help="read Level 1 routes and script lists")
mode.add_argument("--requests", dest="save", action="store_const", const="requests",
                  help="read two pending Level 1 route requests")
mode.add_argument("--cache", dest="save", action="store_const", const="cache",
                  help="read three remembered sprites in one bucket")
mode.add_argument("--nested", dest="save", action="store_const", const="nested",
                  help="read lists, a pair and a point nested in a Level 1 parameter")
mode.add_argument("--later", action="store_true", help="read through the timer restart and later tables")
args = parser.parse_args()

# Separate guests for the native Save and Load. Keep the original fread.
sys.argv = sys.argv[:1]
if args.save:
    sys.argv.extend(("--campaign", "--" + args.save))
    saved = runpy.run_path(str(here / "check-save.py"))["stream"]
    sys.argv = sys.argv[:1]
else:
    saved = runpy.run_path(str(here / "check-briefing-files.py"))["stream"]
del sys.modules["qemu_probe"]
reader = runpy.run_path(str(here / "check-short-header.py"))

# Offset, label, size, count, (prior words at 0x444bda, EDX destination).
# 0x4ba592 is a static Watcom FILE slot. The time destination is a local
# in 0x445d70. Its address differs with the number of caller frames.
tables = (
    (92218, b"thing", 124, 2048, (0x4ba592, 0x11ffe, 0x5044a0)),
    (346178, b"unit", 120, 255, (124, 2048, 0x4ea7a0)),
    (376786, b"house", 7, 200, (120, 255, 0x503f28)),
    (378194, b"car", 40, 100, (7, 200, 0x4e9800)),
    (382202, b"end marker", 4, 1, (0x4ba592, 0x4ea7a0, 0x5440f4)),
    (382214, b"endtimer", 4, 1, (0x4ba592, 0, 0x4b3ae4)),
    (382226, b"timer", 9, 750, (4, 1, 0x5425b8)),
    (388984, b"frames", 4, 1, (750, 0x5425b8, 0x542530)),
    (388996, b"time", 4, 1, (4, 1, None)),
    (389008, b"player", 257, 12, (4, 1, 0x5440f8)),
    (392100, b"rightclicked", 2, 1, (257, 12, 0x4b274c)),
    (392210, b"heroes", 10, 14, (4, 1, 0x4b6594)),
    (397298, b"unit groups", 2, 180, (2, 1, 0x4b99e0)),
    (397666, b"initial random seed", 4, 1, (2, 180, 0x4b2650)),
)
clears = [(dest, dest + unit * count - 1) for _, _, unit, count, (_, _, dest) in tables[:4]]
# 0x410bf4 restarts the timer before 0x4451ac. The first two words
# come from SetThreadPriority(handle, 15). The local destination of
# the unit id moves with the caller's frame. The saved EBP immediately
# after it holds the packed release point. See 0x445518 and 0x4458e8.
def later_tables(route):
    local = 0x1feef0 if route == 0 else 0x1feef4
    release = (0xf00064, 0x1630244, 0x5501f5)[route]
    return (
        (397678, b"unitid", 4, 1, (1, 15, local)),
        (397690, b"max path requests", 4, 1, (1, local, local)),
        (397702, b"trigger_unit", 4, 1, (local, release, local + 8)),
        (397714, b"trigger_unit", 4, 1, (4, 1, local + 8)),
        (397726, b"group_unit", 4, 1, (4, 1, local + 8)),
        (397738, b"trigger index", 4, 1, (0, 0x444c9d, local)),
        (397750, b"difficulty", 1, 1, (1, local, 0x4b66e4)),
        (397759, b"opponent struct", 0x7628, 1, (1, 1, 0x580a80)),
        (428015, b"opponent struct", 0x7628, 1, (0x7628, 1, 0x5880a8)),
        (760831, b"opponent struct", 0x7628, 1, (0x7628, 1, 0x5d9460)),
        (791087, b"netplayer", 14, 8, (0x5e0a88, 0x4ba592, 0x61a150)),
        (791207, b"mini_map_array", 0x480, 1, (0x444c9d, 14, 0x556410)),
        (792367, b"mini_map", 0x2400, 1, (0x480, 1, 0x2e09a9c)),
        (801591, b"selectedIDs", 2, 1, (1, 0x2e09a9c, 0x4b2640)),
        (801601, b"1st hash entry", 4, 1, (2, 0x4ba592, 0x4b9c1c)),
        (801613, b"1st hash entry", 4, 1, (4, 1, 0x4b9c20)),
        (807589, b"1st hash entry", 4, 1, (4, 1, 0x4ba3e8)),
        (807601, b"spell creatures", 4, 11, (499, 0x4ba592, 0x57f1b0)),
        (807653, b"spell creature count", 4, 1, (4, 11, 0x4b48c4)),
        (807665, b"fog_array", 0x480, 1, (4, 1, 0x545190)),
        (808825, b"tree_array", 0x480, 1, (0x480, 1, 0x544d10)),
        (809985, b"spell_array", 0x480, 60, (0x480, 1, 0x545610)),
        (879113, b"inn packages", 4, 12, (60, 0x545610, 0x4b6564)),
    )


# Addresses are checked at the Load in the second guest. They differ
# from the addresses in the file and never become part of the references.
moving = (
    (397690, b"unitpaths", 4, 1, (4, 1, 0x1feeec)),
    (397702, b"unitpath", 12, 1, (0, 12, 0x2ea4d90)),
    (397722, b"unitid", 4, 1, (12, 1, 0x1feef0)),
    (398402, b"unitpath", 12, 1, (0, 12, 0x2ea4ea0)),
    (398470, b"group_num_lists", 4, 1, (4, 0x1feefc, 0x1feed8)),
    (398482, b"group_num_list", 8, 1, (3, 8, 0x2ea4eb0)),
    (398498, b"group_num_list", 8, 1, (0, 8, 0x2ea4ec0)),
    (398530, b"trigger_unit", 4, 1, (0, 0xf00064, 0x1feef8)),
    (399430, b"group_num_list", 8, 1, (13, 8, 0x2ea5120)),
    (399638, b"group_unit", 4, 1, (0, 0xf00064, 0x1feef8)),
    (402446, b"trigger queue", 18, 1, (0, 18, 0x2ea5bb0)),
    (402472, b"readparamlist_datalist", 4, 1, (18, 0x2ea5bc2, 0x1feed0)),
    (402484, b"readparamlist_readparms", 12, 1, (3, 12, 0x2ea5bd0)),
    (402504, b"readparamlist_readparms", 12, 1, (0x4ba592, 12, 0x2ea5be0)),
    (402544, b"group_num_lists", 4, 1, (12, 1, 0x1feed0)),
    (402556, b"group_num_list", 8, 1, (1, 8, 0x2ea5c00)),
    (402572, b"trigger index", 4, 1, (0, 18, 0x1feef0)),
    (406332, b"readparamlist_readparms", 12, 1, (4, 12, 0x2ea6660)),
    (406372, b"point_list", 4, 1, (0x4ba592, 4, 0x2ea6680)),
    (406384, b"readparamlist_readparms", 12, 1, (0, 12, 0x2ea6690)),
)
requests = (
    (398010, b"path_request", 30, 1, (0, 30, 0x2ea4ca0)),
    (398048, b"path_request", 30, 1, (0, 30, 0x2ea4ce0)),
    (398086, b"trigger_unit", 4, 1, (0x2ea4ce0, 1, 0x1feef8)),
)

# 0x47b918. Node destinations are heap addresses. The surrounding
# bucket heads are in the fixed table. The final node leaves size 20.
cache = (
    (0xc6ffb, b"1st hash entry", 4, 1, (4, 1, 0x4ba00c)),
    (0xc7007, b"1st hash entry (b)", 20, 1, (0, 20, None)),
    (0xc7023, b"hash chain", 20, 1, (0, 20, None)),
    (0xc703f, b"hash chain", 20, 1, (0, 20, None)),
    (0xc705b, b"1st hash entry", 4, 1, (20, 1, 0x4ba010)),
)

# 0x4456a0. A nested count reuses the two WM_MOUSEMOVE filters
# pushed at 0x4157ab and 0x4157b0 during the preceding parameter read.
nested = (
    (402108, b"readparamlist_readparms", 12, 1, (0x4ba592, 12, 0x2ea5aa0)),
    (402128, b"readparamlist_datalist", 4, 1, (0x200, 0x200, 0x1fee9c)),
    (402140, b"readparamlist_readparms", 12, 1, (5, 12, 0x2ea5ab0)),
    (402160, b"group_num_lists", 4, 1, (0x200, 0x200, 0x1fee68)),
    (402172, b"group_num_list", 8, 1, (2, 8, 0x2ea5ac0)),
    (402188, b"group_num_list", 8, 1, (0, 8, 0x2ea5ad0)),
    (402204, b"readparamlist_readparms", 12, 1, (0x4ba592, 12, 0x2ea5ae0)),
    (402224, b"pair_list", 8, 1, (0x4ba592, 8, 0x2ea5af0)),
    (402240, b"readparamlist_readparms", 12, 1, (0, 12, 0x2ea5b00)),
    (402260, b"point_list", 4, 1, (0x4ba592, 4, 0x2ea5b10)),
    (402272, b"readparamlist_readparms", 12, 1, (0, 12, 0x2ea5b20)),
    (402292, b"readparamlist_datalist", 4, 1, (0x200, 0x200, 0x1fee68)),
    (402304, b"readparamlist_readparms", 12, 1, (1, 12, 0x2ea5b30)),
    (402324, b"readparamlist_readparms", 12, 1, (0x4ba592, 12, 0x2ea5b40)),
    (402344, b"readparamlist_readparms", 12, 1, (0x4ba592, 12, 0x2ea5b50)),
    (402364, b"group_num_lists", 4, 1, (12, 1, 0x1feed0)),
)

if args.later or args.save:
    stubs = reader["install"](True)
    for name, n in (("CreateThread", 6), ("SetThreadPriority", 2)):
        stubs[name] = f"mov $1,%eax;ret ${4*n}"
    if args.later:
        section = "later"
        cases = [(0, t, n) for t in later_tables(0) for n in range(8)]
        cases += [(route, later_tables(route)[i], n) for route in (1, 2)
                  for i, n in ((0, 4), (1, 6), (2, 1), (2, 6), (2, 7), (5, 2), (13, 7), (22, 5))]
    else:
        section = args.save
        records = {"moving": moving, "requests": requests, "cache": cache, "nested": nested}[section]
        cases = [(0, t, n) for t in records for n in range(8)]
else:
    section = "table"
    stubs = reader["install"](True, clears)
    cases = [(0, t, n) for t in tables for n in range(8)]
    cases += [(route, tables[i], n) for route in (1, 2)
              for i, n in ((0, 2), (0, 3), (1, 4), (3, 5), (5, 4), (7, 5), (10, 1), (13, 4))]
name = f"short_{section}_refs.inc"
options = "" if section == "table" else f"--{section} "
lines = [f"// Generated by checks/ww1/check-save-tables.py {options}--generate"]
with tempfile.TemporaryDirectory() as directory:
    save = Path(directory) / "original.sav"
    save.write_bytes(saved)
    for route, table, n in cases:
        start, label, unit, count, expected = table
        assert struct.unpack_from("<2I", saved, start) == (unit, count)
        for row in reader["sample"](stubs, route, start + n, 0, save=save, table=table):
            lines.append("    {" + ", ".join(map(str, row[:6])) + ", " +
                         ", ".join(f"{v:#010x}" for v in row[6:]) + "},")
result = "\n".join(lines) + "\n"
if args.generate:
    args.generate.write_text(result)
else:
    assert result == (here.parents[1] / "source/ww1/core" / name).read_text()
