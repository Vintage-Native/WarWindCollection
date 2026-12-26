#!/usr/bin/env python3
"""Package the launcher's original vector artwork. Requires rsvg-convert."""
from pathlib import Path
from struct import pack
from subprocess import check_output


def chunk(kind, payload):
    return pack(">4sI", kind, 8 + len(payload)) + payload


if __name__ == "__main__":
    folder = Path(__file__).resolve().parents[1] / "assets/launcher"
    sizes = {b'icp4': 16, b'icp5': 32, b'icp6': 64, b'ic07': 128, b'ic08': 256,
             b'ic09': 512, b'ic10': 1024, b'ic11': 32, b'ic12': 64, b'ic13': 256, b'ic14': 512}
    png = {s: check_output(["rsvg-convert", "-w", str(s), folder / "WarWind.svg"])
           for s in set(sizes.values())}
    entries = b"".join(chunk(kind, png[size]) for kind, size in sizes.items())
    (folder / "WarWind.icns").write_bytes(chunk(b'icns', entries))
