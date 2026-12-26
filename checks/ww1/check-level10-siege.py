#!/usr/bin/env python3
"""Compare the Level 10 group attack on house 31 and its aftermath."""
from pathlib import Path
import runpy
import struct

here = Path(__file__).resolve().parent
cam = runpy.run_path(str(here / "check-campaign-timers.py"))
o, loaded, call, emit, poke, tick = (cam[k] for k in ("o","loaded","call","emit","poke","tick"))
mouse = loaded["click_message"]
orders = [
    (2, "drag", 248, 28, 436, 170),
    (3, "left", 577, 140), (5, "right", 581, 140),
    (630, "left", 204, 204),
    (730, "key", 65, 0), (731, "left", 300, 180),
    (1220, "left", 552, 140), (1221, "right", 552, 140),
]

def command(kind, x, y, x2=0, y2=0):
    if kind == "key":
        return mouse(0x100,x,1)
    at = x | (y << 16)
    right = kind == "right"
    s = mouse(0x200,0,at)
    if kind == "hover":
        return s
    s += mouse(0x204 if right else 0x201,2 if right else 1,at)
    if kind == "drag":
        at = x2 | (y2 << 16)
        s += mouse(0x200,1,at)
    return s + mouse(0x205 if right else 0x202,0,at)

body,archive,level,_ = o["camera_setup"](10,(320,240),1)
body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
body += cam["install_sample"]()
events = {}
for after,*action in orders:
    events[after] = events.get(after,"") + command(*action)
steps = set(range(1,9)) | set(range(100,1901,100)) | {1910,630,631,730,731,732,1220,1221,1222}
# Bracket each hit, the change of ownership and the four unit losses.
changes = (1,810,824,838,841,853,856,865,868,871,883,888,892,895,900,907,913,915,921,926,933,934,938,941,950,952,954,956,964,969,970,979,983,985,1702,1704,1718,1774)
steps.update(t + delta for t in changes[1:] for delta in (-1,0,1))
observe = emit(0x503f28+7*8+2,2) + emit(0x54412c,8) + emit(0x5044a0+124*31+24,1) + emit(0x5e0ae0,4)
last = 0
for step in sorted(steps):
    body += events.get(last,"")
    body += f"mov ${step-last},%eax;7:push %eax\n" + tick + observe + "pop %eax;dec %eax;jnz 7b\n"
    body += "mov $0x38ad00,%esi;call *%esi\n"
    last = step
data = o["present"](body,archive,level=level,timeout=600,memory_mb=512)
print("constexpr TimerFrame siege10_frames[]{")
prev = None
seen = []
for step in range(1,last+1):
    hp,credit,kills,buildings,owner,trigger = struct.unpack_from("<HIHHBI",data)
    data=data[15:]
    fields = hp,credit,kills,buildings,owner,bool(trigger)
    if fields != prev:
        seen.append(step)
        prev = fields
    expected = 0 if step < 985 else 2800 - 250 * sum(step >= t for t in (1702,1704,1718,1774))
    assert (credit,kills,buildings,owner,bool(trigger)) == (expected,0,step >= 985,5 if step < 985 else 0,True)
    if step in (809,810,984,985):
        assert hp == {809:400,810:395,984:13,985:0}[step]
    if step in steps:
        row = struct.unpack_from("<20I",data)
        data=data[80:]
        assert row[0]==step
        print("    {" + str(step) + "," + ",".join(map(hex,row[1:])) + "},")
assert not data and tuple(seen) == changes
print("};")
print("constexpr CampaignInput siege10_orders[]{")
for after,kind,*coords in orders:
    print(f"    {{{after}, CampaignButton::{kind}, " + ", ".join(map(str,coords)) + "},")
print("};")
