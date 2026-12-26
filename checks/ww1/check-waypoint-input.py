#!/usr/bin/env python3
"""Level 1 Alt-click routes, command 140..142 and the first movements."""
import argparse
import runpy
from pathlib import Path
import struct
import zlib

here = Path(__file__).resolve().parent
f = runpy.run_path(str(here / "check-pause-menu.py"))
o = f["o"]
loaded, poke, emit = f["loaded"], f["poke"], f["emit"]
alt_key = 0x388660

def present(body):
    return loaded["original"](0,render="sequence",variable_pitch=True,scenario=f["level"],
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(f["archive"],),timeout=180,
        extra_stubs={
            "GetKeyState":f"xor %eax,%eax; cmpl $0x12,4(%esp); jne 1f; mov {alt_key},%eax; 1: ret $4",
            "DefWindowProcA":"xor %eax,%eax; ret $16"})

# The camera starts at (13,47). Selection is prepared after one timer.
# Each step is a click with an Alt state, or a number of subsequent timers.
a = (300,252,1)
b = (348,252,1)
c = (348,300,1)
d = (300,300,1)
finish = (348,252,0)
far = (616,224,1)
samples = (
    (1,1,0,[a,finish,1,2,5,8,16,32]),
    (1,1,0,[a,b,c,d,1,7,24,32]),
    (1,1,0,[a,(276,252,0),1,7,24,32]),
    (1,1,0,[far,a,far,finish,1,7]),
    (1,1,2,[a]),
    (1,5,0,[a]),
    (1,2,0,[a,finish,1,4,11,16]),
    (2,1,0,[a,b,c,1,7,24]),
    (5,1,0,[a,b,c,d,1,7,24]),
    (1,1,0,[a,(300,252,2)]),
    (1,1,0,[a,b,(616,224,0),finish,1,7]),
    (1,4,0,[a,finish,1,4,11]),
)

def sample(first, count, flags, actions, vehicle=-1):
    body = f["palette"] + f["setup"] + poke(alt_key,0,4)
    def click(x,y,modifier=0):
        point = x | (y<<16)
        event = 0x204 if modifier == 2 else 0x201
        return (poke(alt_key,0x8000 if modifier==1 else 0,4) + o["menu"]["pointer"](0x200,(x,y))
                + f["key"](event,2 if modifier==2 else 1,point) + f["key"](event+1,0,point))
    if vehicle < 0:
        body += f["tick"]
        focus = first if count == 1 else 2049
        body += poke(0x4b2640,first,2) + poke(0x4b274c,focus,2)
    else:
        # Place, board and reselect like check-vehicle-click.py.
        body += poke(0x4b2640,0,2)+poke(0x4b274c,0,2)+o["menu"]["pointer"](0x200,(260,252))
        if vehicle == 3:
            body += poke(0x544124,100,4)
        body += f["tick"]*2 + (f"push ${55*192+28}; mov $1,%eax; mov ${vehicle},%edx; "
                               "mov $101,%ebx; xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
        body += click(276,264)+f["tick"]*2+click(396,192)+f["tick"]*24+click(396,192)+f["tick"]
    ranges = [(0x4b2640,2),(0x4b274c,2),(0x4b60ee,2),(0x4b2659,1),(0x4b33c4,12),
              (0x4b33b8,4),(0x5424b8,4),(0x5440e0,2),(0x4e97e8,20),(0x4da378,360),(0x4da4e8,8)]
    if vehicle >= 0:
        t = 0x5044a0 + 124*671
        ranges.extend(((t,39),(t+85,12),(0x4e9828,4),(0x4e9834,28),(0x50451c,29),(0x4ea824,108)))
    for i in range(count):
        t = 0x5044a0 + 124*(first+i)
        u = 0x4ea7a0 + 120*(1,23,24,25,26,28)[first+i-1]
        body += f"orb ${1 | flags},{t+16}\n"
        body += poke(t+69,first+i+1 if i+1<count else 0,2)
        ranges.extend(((t,29),(t+37,1),(t+69,2),(t+85,12),(u,4),(u+20,20),(u+97,4)))
    snap = "".join(emit(at,size) for at,size in ranges)
    # Compare the ordered 8-byte payloads and the last-node identity.
    # Heap addresses themselves differ between the guest and the port.
    for i in range(count):
        u = 0x4ea7a0 + 120*(1,23,24,25,26,28)[first+i-1]
        snap += f"""
            mov {u+4},%ebx
            xor %edi,%edi
            mov $0xe9,%edx
        3:  test %ebx,%ebx
            jz 4f
            mov $1,%al
            outb %al,%dx
            mov %ebx,%edi
            mov %ebx,%esi
            mov $8,%ecx
            rep outsb
            mov 8(%ebx),%ebx
            jmp 3b
        4:  cmp {u+8},%edi
            setne %al
            add %al,%al
            outb %al,%dx
        """
    snap += f["tail"]
    for action in actions:
        if isinstance(action,int):
            body += poke(alt_key,0,4) + f"mov ${action},%ecx; 1: push %ecx\n"
            body += f["tick"] + "pop %ecx; dec %ecx; jnz 1b\n" + snap + f["frame"]
        else:
            body += click(*action) + snap
    data = present(body)
    size = sum(n for _,n in ranges)
    rows = [f"    {{{first}, {count}, {flags}, {vehicle}, {{"]
    for step in actions:
        state, data = data[:size],data[size:]
        for _ in range(count):
            while data[0] == 1:
                state, data = state + data[:9], data[9:]
            assert data[0] == 0
            state, data = state + data[:1], data[1:]
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        if isinstance(step,int):
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
            x,y,modifier,ticks = 0,0,0,step
        else:
            x,y,modifier = step
            ticks,pixels = 0,0
        rows.append(f"        {{{x}, {y}, {modifier}, {ticks}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    return rows + ["    }},"]


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--generate",type=Path)
    args = ap.parse_args()
    rows = ["// Generated by checks/ww1/check-waypoint-input.py --generate"]
    for test in samples:
        rows.extend(sample(*test))
    for sub in range(4):
        actions = [(396,252,1),(444,252,0),1,3,4,8,16,32]
        rows.extend(sample(671,0,0,actions,sub))
    refs = "\n".join(rows)+"\n"
    if args.generate:
        args.generate.write_text(refs)
    else:
        assert refs == (here.parents[1]/"source/ww1/core/waypoint_input_refs.inc").read_text()
        print(f"PASS {sum(len(test[3]) for test in samples) + 32} Level 1 waypoint samples")
