#!/usr/bin/env python3
"""Level 10 worker defense, research purchase and vehicle shortcut."""
from pathlib import Path
import runpy
import struct
import argparse

here = Path(__file__).resolve().parent
cam = runpy.run_path(str(here / "check-campaign-timers.py"))
o, loaded, call, emit, poke, tick = (cam[k] for k in ("o","loaded","call","emit","poke","tick"))
mouse = loaded["click_message"]
response = [
    (2, "left", 420, 108),
    (3, "key", 66, 0),
    (4, "key", 71, 0),
    (5, "key", 67, 0),
    (6, "hover", 444, 348),
    (8, "left", 444, 348),
    (125, "drag", 250, 22, 385, 123),
    (126, "key", 87, 0),
    (127, "left", 468, 300),
    (3200, "left", 444, 348),
    (3201, "key", 66, 0),
    (3202, "key", 73, 0),
    (3203, "hover", 230, 272),
    (3204, "left", 230, 272),
    (4920, "key", 66, 0),
    (4921, "key", 73, 0),
    (4931, "right", 551, 146),
    (4932, "hover", 228, 228),
    (4933, "left", 228, 228),
    (7780, "key", 66, 0),
    (7781, "key", 84, 0),
    (7782, "right", 552, 140),
    (7783, "hover", 300, 228),
    (7784, "left", 300, 228),
    (9891, "key", 72, 0),
    (9892, "left", 180, 156),
    (9893, "left", 547, 148),
    (9894, "right", 544, 147),
    (10140, "drag", 55, 26, 460, 348),
    (10141, "left", 577, 140),
    (10142, "right", 581, 140),
    (10950, "left", 204, 204),
    (11090, "key", 65, 0),
    (11091, "left", 300, 180),
]
research = [
    (2, "left", 420, 108),
    (3, "key", 66, 0),
    (4, "key", 71, 0),
    (5, "key", 67, 0),
    (6, "hover", 444, 348),
    (8, "left", 444, 348),
    (125, "drag", 250, 22, 385, 123),
    (126, "key", 87, 0),
    (127, "left", 468, 300),
    (3200, "left", 444, 348),
    (3201, "key", 66, 0),
    (3202, "key", 73, 0),
    (3203, "right", 551, 146),
    (3204, "hover", 228, 228),
    (3205, "left", 228, 228),
    (5780, "key", 66, 0),
    (5781, "key", 84, 0),
    (5782, "right", 552, 140),
    (5783, "hover", 300, 228),
    (5784, "left", 300, 228),
    (7990, "left", 180, 156),
    (7991, "right", 551, 146),
    (7992, "key", 65, 0),
    (7993, "left", 228, 228),
    (10000, "left", 228, 156),
    (10001, "key", 66, 0),
    (10002, "key", 72, 0),
    (10003, "hover", 132, 300),
    (10004, "left", 132, 300),
    (11550, "key", 66, 0),
    (11551, "key", 72, 0),
    (11552, "hover", 228, 324),
    (11553, "left", 228, 324),
    (11700, "left", 252, 156),
    (11701, "key", 65, 0),
    (11702, "left", 132, 300),
    (12900, "drag", 190, 295, 249, 360),
    (12901, "left", 324, 372),
    (13050, "left", 180, 252),
    (13051, "key", 65, 0),
    (13052, "left", 228, 324),
    (14150, "right", 553, 141),
    (14151, "drag", 230, 200, 277, 256),
    (14157, "key", 72, 0),
    (14630, "key", 66, 0),
    (14631, "key", 71, 0),
]


placement = [
    (14691, "hover", 324, 204),
    (14703, "left", 324, 204),
    (14706, "key", 66, 0),
    (14707, "key", 71, 0),
    (14708, "hover", 300, 204),
    (14718, "left", 300, 204),
    (15100, "key", 66, 0),
    (15101, "key", 71, 0),
    (15102, "hover", 300, 228),
    (15115, "left", 300, 228),
    (17000, "left", 324, 252),
    (17074, "left", 324, 252),
    (17075, "left", 372, 180),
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


def replay(case):
    defending = case in ("response", "retreat")
    orders = response if defending else research
    if case == "research":
        orders = orders + placement
    if case == "early":
        orders = [(14152 if t == 14157 else t, *action) for t,*action in orders]

    body,archive,level,_ = o["camera_setup"](10,(156,132),1)
    body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
    body += cam["install_sample"]()
    events = {}
    for after,*action in orders:
        events[after] = events.get(after,"") + command(*action)
    steps = set(range(1,11)) | set(range(500,11001,500))
    steps.update(t+delta for t in events for delta in (0,1))
    if case == "retreat":
        # A prepared control just before the first response from worker 12.
        events[11129] = f"orb $1,{0x4ea7a0+120*13+36}\n"
        steps = set(range(11129,11146)) | {11160,11190}
    elif defending:
        for t in (11130,11219,11233):
            steps.update(range(t-2,t+5))
        steps.update((11250,11300,11350,11450,11500,12000))
    else:
        steps.update(range(11500,14501,500))
        steps.update(range(14511,14520))
        steps.update((14600,14633,14640))
        for t in (9811,12577,13931):
            steps.update((t-1,t,t+1))
    if case == "research":
        for t in (15210,15729,17001):
            steps.update((t-1,t,t+1))
        steps.update((14740,14800,14840,15000,15165,15200,15300,15400,15600,15800,16000,16200,16500,
                      17005,17080,17100,17145,17200))
    # Inspect the command, resources, technology and worker order in the
    # original as well as comparing full table digests with the port.
    worker = 0x4ea7a0+120*13
    observe = emit(0x544124,12)+emit(0x544188,4)+emit(0x4b60ec,4)
    observe += emit(worker+97,8)+emit(worker+21,1)+emit(worker+36,1)
    observe += emit(0x5044a0+124*12+4,4) + emit(0x544134,6)
    observe += emit(0x4b6104,4)+emit(0x544072,2)+emit(0x4e9878,2)+emit(0x4e9884,2)+emit(0x4e988d,1)
    observe += emit(0x5044a0+124*270+4,4)+emit(0x5044a0+124*270+24,1)
    observe += emit(0x4ea7a0+120*92+21,1)
    last = 0
    for step in sorted(steps | set(events)):
        body += events.get(last,"")
        body += f"mov ${step-last},%eax;7:push %eax\n" + tick + observe + "pop %eax;dec %eax;jnz 7b\n"
        if step in steps:
            body += "mov $0x38ad00,%esi;call *%esi\n"
        last = step
    data = memoryview(o["present"](body,archive,level=level,timeout=1200,memory_mb=768))
    print(f"constexpr TimerFrame level10_{case}_frames[]{{")
    for step in range(1,last+1):
        (cash, _, balance, tech, action, mode, order, goal, state, flags, x, y,
         *counts) = struct.unpack_from("<4I2H2I2B2H6B", data)
        mask,preview,vehicle,passenger,hp,vx,vy,owner,builder = struct.unpack_from("<I3HB2H2B",data,40)
        data = data[57:]
        if defending:
            if step == 11129:
                assert (x,y,flags,state,order,goal) == (115,11,0,7,40,34)
            if case == "response" and step in (11130,11219,11233):
                assert (flags,state,order,goal) == (0,1,40,34)
            if case == "retreat" and step == 11130:
                assert (flags,state,order,goal) == (1,0,16,192*8+118)
        else:
            # The player owns both the attacker and each building.
            purchase = 14153 if case == "early" else 14158
            complete = 14513 if case == "early" else 14517
            expected = 0 if step < 9811 else 1250 if step < 12577 else 2050 if step < 13931 else 2850
            assert balance == (350 if step >= purchase else expected), (case,step,balance)
            assert tech == (0 if step < complete else 0x1000 if case == "early" else 8)
            if step == purchase:
                assert (cash,builder,counts) == (14150,19,[1,0,0,0,1,0])
            if step == 14632:
                assert (mask,action,mode) == ((0x4f87,0,2) if case == "early" else (0x5f87,71,8))
            if step == 14704:
                assert (preview,action,mode) == (10,71,1)
            if step == 14719:
                assert (preview,action,mode,builder) == (77,0,1,0)
            if step == 15210:
                assert (cash,vehicle,vx,vy,owner,builder) == (13450,270,48,9,0,71)
            if step == 15729:
                assert (hp,builder) == (200,0)
            if step in (17001,17200):
                assert (owner,passenger,hp,vx,vy) == (1,197,200,48,9)
        if step in steps:
            row = struct.unpack_from("<20I",data)
            data = data[80:]
            assert row[0] == step, (case,step,row)
            print("    {" + str(step) + "," + ",".join(map(hex,row[1:])) + "},")
    assert not data
    print("};", flush=True)
    if case != "retreat":
        print(f"constexpr CampaignInput level10_{case}_orders[]{{")
        for after,kind,*coords in orders:
            print(f"    {{{after}, CampaignButton::{kind}, " + ", ".join(map(str,coords)) + "},")
        print("};", flush=True)


cases = ("response", "retreat", "early", "research")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--case", choices=cases)
args = parser.parse_args()
for name in ([args.case] if args.case else cases):
    replay(name)
