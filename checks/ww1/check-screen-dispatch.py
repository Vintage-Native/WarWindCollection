#!/usr/bin/env python3
"""Probe WW.EXE 1.2 screen switching and the main menu hit test."""
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe as probe


ACTIVE = 0x4b25a4
SWITCHING = 0x4b2638
OLD, NEW = 0x3f0000, 0x3f0100
SNAPSHOT = 0x3f0200


def emit(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\nmovw $0xe9,%dx\nrep outsb\n"


def test_handler(address, result):
    probe.put(address, probe.assemble(f"""
        pushal
        movl %eax,{SNAPSHOT}
        movl %edx,{SNAPSHOT + 4}
        movl %ebx,{SNAPSHOT + 8}
        movl {ACTIVE},%eax
        movl %eax,{SNAPSHOT + 12}
        movl {SWITCHING},%eax
        movl %eax,{SNAPSHOT + 16}
        {emit(SNAPSHOT, 20)}
        popal
        movl ${result},%eax
        ret
    """))


def check_switch():
    if probe.get(ACTIVE, 4) != struct.pack("<I", 0x4682e0):
        raise SystemExit("FAIL initial screen handler")
    test_handler(OLD, 0x11)
    test_handler(NEW, 0x22)
    body = f"movl ${OLD},{ACTIVE}\n"
    expected = []
    # The second switch selects the already installed handler.
    for leaving in (OLD, NEW):
        body += f"""
            movl $0x3456,%edx
            movl $0x789a,%ebx
            movl $0xbcde,%ecx
            movl ${NEW},%eax
            movl $0x414048,%esi
            call *%esi
            movl %eax,{SNAPSHOT}
            movl %edx,{SNAPSHOT + 4}
            movl %ebx,{SNAPSHOT + 8}
            movl %ecx,{SNAPSHOT + 12}
            movl {ACTIVE},%eax
            movl %eax,{SNAPSHOT + 16}
            movl {SWITCHING},%eax
            movl %eax,{SNAPSHOT + 20}
            {emit(SNAPSHOT, 24)}
        """
        expected.extend((0x1403, 0, 0, leaving, 1,
                         0x1402, 0, 0, NEW, 1,
                         0x22, 0x3456, 0x789a, 0xbcde, NEW, 0))
    observed = tuple(word for word, in struct.iter_unpack("<I", probe.run(body)))
    if observed != tuple(expected):
        raise SystemExit(f"FAIL screen switch\nexpected {expected}\nobserved {observed}")
    print("PASS screen switch to a new handler and to the current handler")


def check_menu_hit():
    # One interior point per entry, both corners of entry 0, and points just outside.
    cases = ((320, 220, 0), (100, 90, 1), (510, 90, 2), (100, 380, 3), (510, 400, 4),
             (320, 80, 5), (510, 270, 6), (100, 260, 7), (320, 410, 8),
             (257, 122, 0), (389, 343, 0), (256, 122, -1), (390, 343, -1),
             (257, 121, -1), (389, 344, -1), (-1, 122, -1), (257, -1, -1),
             (0x10000 + 257, 122, 0), (257, 0x10000 + 122, 0))
    body = "".join(f"""
        movl ${x},%eax
        movl ${y},%edx
        movl $0x4685f0,%esi
        call *%esi
        movl %eax,{SNAPSHOT}
        {emit(SNAPSHOT, 4)}
    """ for x, y, _ in cases)
    observed = tuple(word for word, in struct.iter_unpack("<i", probe.run(body)))
    expected = tuple(result for _, _, result in cases)
    if observed != expected:
        raise SystemExit(f"FAIL main menu hit test\nexpected {expected}\nobserved {observed}")
    print(f"PASS main menu hit test ({len(cases)} points)")


if __name__ == "__main__":
    check_switch()
    check_menu_hit()
