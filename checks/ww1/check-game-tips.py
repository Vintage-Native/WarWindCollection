#!/usr/bin/env python3
"""Check the tips registry read after mission initialization and the next timer destination."""
from pathlib import Path
import runpy
import struct

helpers = runpy.run_path(str(Path(__file__).with_name("check-visibility-reference.py")))
probe, call, emit = (helpers[k] for k in ("probe", "call", "emit"))
# Isolate the handler tail. check-game-entry.py exercises both initialization calls.
for routine in (0x41f380, 0x41f64c):
    probe.put(routine, b"\xc3")
probe.put(0x41bb84, probe.assemble("incl 0x390014\nret"))
stubs = {
    "GetKeyState": "xorl %eax,%eax\nret $4",
    "RegOpenKeyExA": """
        incl 0x390008
        movl 20(%esp),%eax
        movl $1,(%eax)
        movl 0x390000,%eax
        ret $20
    """,
    "RegQueryValueExA": """
        incl 0x39000c
        movl 8(%esp),%eax
        movl %eax,0x390018
        movl 20(%esp),%eax
        movl 0x39001c,%edx
        movl %edx,(%eax)
        movl 0x390004,%eax
        ret $24
    """,
    "RegCloseKey": "incl 0x390010\nxorl %eax,%eax\nret $4",
}
cases = [
    # open error, query error, value, old flag, network, expected setting, expected flag
    (2, 0, 0, 0, 0, 1, 1),
    (0, 2, 0, 0, 0, 1, 1),
    (0, 0, 0, 0, 0, 0, 0),
    (0, 0, 0, 7, 0, 0, 7),
    (0, 0, 9, 7, 0, 9, 1),
    (0, 0, 9, 0, 1, 42, 0),
]
for opening, query, value, old, network, setting, flag in cases:
    body = f"""
        movl $4,0x4b6e84
        movl ${opening},0x390000
        movl ${query},0x390004
        movl ${value},0x39001c
        movl ${network},0x4b66ec
        movl $42,0x4ba514
        movl ${old},0x4b2648
    """
    body += call(0x41fd58, 0x1402) + "movl %eax,0x390020\n"
    body += call(0x41fd58, 0x1401) + "movl %eax,0x390024\n"
    body += emit(0x390008, 20) + emit(0x390020, 8) + emit(0x4ba514, 4) + emit(0x4b2648, 4)
    actual = struct.unpack("<9I", probe.run(body, stubs=stubs))
    opened = int(not network and not opening)
    expected = (1 - network, opened, opened, 1, 0x4b1fe8 if opened else 0, 1, 1, setting, flag)
    assert actual == expected, (actual, expected)
print("PASS tips defaults, stored values, network bypass and next timer call")
