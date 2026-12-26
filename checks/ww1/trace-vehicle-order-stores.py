#!/usr/bin/env python3
"""Watch writes near all vehicle orders in WW.EXE, including between timers."""
from collections import Counter
from pathlib import Path
import runpy
import struct

opening = runpy.run_path(str(Path(__file__).with_name("level15-opening.py")))
overlay = opening["overlay"]
probe = overlay["probe"]

watch = runpy.run_path(str(Path(__file__).with_name("vehicle_order_watch.py")))["install"](probe)

# A timer-end read would miss both writes. Keep them out of the missions.
control = probe.run(watch + "movl $11,0x4e9848; movl $0,0x4e9848\n", timeout=10)
assert [(t, a, v) for t, _, a, v in struct.iter_unpack("<4I", control)] == [
    (0, 0x4e9848, 11), (0, 0x4e9848, 0)]


def repeat(count):
    if not count:
        return ""
    return f"mov ${count},%eax;8:push %eax\n" + opening["tick"] + "pop %eax;dec %eax;jnz 8b\n"


def trace(setup, archive, level, events, end, expected_frame):
    body = setup + watch
    at = 0
    for timer, event in sorted(events.items()):
        body += repeat(timer - at - 1) + event + opening["tick"]
        at = timer
    body += repeat(end - at)
    crc, output = overlay["loaded"]["install_crc"]()
    front = overlay["loaded"]["PRESENTED_PIXELS"]
    body += f"mov $-1,%eax;mov ${front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    data = overlay["present"](body, archive, level=level, timeout=1800, memory_mb=768)
    assert int.from_bytes(data[-4:], "little") == expected_frame
    writes = list(struct.iter_unpack("<4I", data[:-4]))
    for (pc, dest, value), count in Counter(row[1:] for row in writes).items():
        print(f"{count} stores at {pc:#x} to {dest:#x}, order {value}", flush=True)
    return writes


# Match the delayed placement in check-level15-sailing.py.
click, mouse = opening["click"], opening["mouse"]
pan, site = 569 | (173 << 16), 276 | (252 << 16)
events = dict(opening["events"])
events.update({
    5312: mouse(0x200, 0, pan) + mouse(0x204, 2, pan) + mouse(0x205, 0, pan),
    5313: mouse(0x200, 0, site),
    5316: mouse(0x201, 1, site) + mouse(0x202, 0, site),
    6313: click(288, 264), 6314: click(288, 264), 6315: click(324, 156),
})
sailing = trace(opening["body"], opening["archive"], opening["level"], events, 6350, 0x82971f4e)
# The word at +30 is the destination row. It ends just before the order.
assert sailing == [(6314, 0x48d7a0, 0x4e9846, 0)], sailing
print("PASS Level 15 delayed sailing through timer 6350", flush=True)

setup, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
orders = trace(setup, archive, level, {}, 50000, 0x8c9e8f23)
assert orders[0] == (21591, 0x493504, 0x4e9910, 5), orders[:1]
# All three remaining instructions are word stores to the same slot's
# destination row. A second write to +32, even of 5, must fail.
rows = Counter(row[1:] for row in orders[1:])
assert rows == {(0x4932a4, 0x4e990e, 5): 1177, (0x43c827, 0x4e990e, 5): 351,
                (0x43ed97, 0x4e990e, 5): 10}, rows
print("PASS Level 64 vehicle orders through timer 50000")
