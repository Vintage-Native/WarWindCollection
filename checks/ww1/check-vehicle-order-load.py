#!/usr/bin/env python3
"""Check the vehicle order field at the 0x447058 loader boundary."""
from pathlib import Path
import runpy
import struct
import tempfile

loader = runpy.run_path(str(Path(__file__).with_name("check-level.py")))
root = loader["data_dir"]
campaign = root / "SCENARIO/LEVELS.DAT"
archive = campaign.read_bytes()
cases = [(campaign, False, n) for n in loader["campaign_levels"]()]
cases += [(p, True, 1) for p in sorted((root / "NETWORK").glob("*.LVL"))]
cars = sum(size for _, size, name in loader["REGIONS"][:7])


def car_block(data, start):
    assert data[start:start+6] == b"WARMAP"
    pos = start + 10
    for _ in range(7):
        size, count = struct.unpack_from("<II", data, pos)
        pos += 8 + size * count
    return pos


def orders(dump):
    return [struct.unpack_from("<I", dump, cars + 40*i + 32)[0] for i in range(100)]


def compare(inputs, expected):
    for (path, network, level), port in zip(inputs, loader["port"](inputs), strict=True):
        original = loader["original"](path, [level], network)[0]
        assert orders(original) == orders(port) == expected, (path.name, level)
        print("PASS", path.name, level, flush=True)


for path, network, level in cases:
    data = path.read_bytes() if network else archive
    pos = car_block(data, 0 if network else struct.unpack_from("<I", data, 4*level)[0])
    assert struct.unpack_from("<II", data, pos) == (27, 100), (path.name, level)
compare(cases, [0]*100)

# A full-width control distinguishes the short records from a loader
# that clears the order after reading it. Keep the map outside the tree.
with tempfile.TemporaryDirectory() as work:
    data = cases[-1][0].read_bytes()
    pos = car_block(data, 0)
    rows = bytearray(4000)
    for i in range(100):
        at = pos + 8 + i*27
        rows[40*i:40*i+27] = data[at:at+27]
    struct.pack_into("<I", rows, 40+32, 11)
    control = Path(work) / "CONTROL.LVL"
    control.write_bytes(data[:pos] + struct.pack("<II", 40, 100) + rows + data[pos+2708:])
    compare([(control, True, 1)], [0, 11] + [0]*98)
