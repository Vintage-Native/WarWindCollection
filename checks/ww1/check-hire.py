#!/usr/bin/env python3
"""Generate hire_refs.inc from Level 1 root H (neutral and inn orders)."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
setup += poke(0x4b2640,1,2) + poke(0x4b274c,1,2)
t4, u4 = 0x5044a0+124*4, 0x4ea7a0+120*25
ranges = [(t4,124),(u4,4),(u4+12,108),(t,124),(u,4),(u+12,108),(0x4b60ec,36),(0x4b6156,2),(0x4b6168,12),
          (0x4b2640,2),(0x4b274c,2),(0x4b264c,1),(0x4b2659,5),(0x4b33b8,4),
          (0x5424b8,4),(0x4da378,368),(0x544124,257),(0x544124+257,8),
          (0x4b271c,12),(0x544016,90),(0x4b3ae4,4),(0x5425b8,9*32),
          (0x4b26d0,2),(0x57a990,0x4800),(0x5441a5+257*10,64),(0x5441a5+257*11,64)]
sample = "".join(emit(a,n) for a,n in ranges)
sample += emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
pixels_crc = (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                         f"mov ${crc},%ebx; call *%ebx;\n") + output
frame = tick + sample + pixels_crc

def write_case(fields, data):
    size = sum(n for a,n in ranges) + 0x3000
    print("    {" + ", ".join(map(str, fields)) + ", {{")
    for step in range(4):
        block, data = data[:size],data[size:]
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        pixels = 0
        if step:
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
        print(f"        {{0x{zlib.crc32(block[:-0x3000]):08x}, 0x{zlib.crc32(block[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},",flush=True)

# Move each candidate between the original owner lists before keydown.
for owner, funds, group, state in [(11,1200,0,0),(12,1199,0,0),(11,0,0,0),
                                    (12,2400,1,0),(11,1200,1,0),(11,1200,0,2),(12,1200,0,3)]:
    body = setup + poke(0x544124,funds,4)
    if group:
        body += poke(t+69,4,2) + poke(t4+67,1,2)
    for member in ([1,4] if group else [1]):
        addr = 0x5044a0 + 124*member
        body += f"mov ${member},%eax;xor %edx,%edx;mov ${owner-1},%ebx;mov $0x42caa4,%esi;call *%esi\n"
        body += poke(addr+24,owner,1) + poke(addr+37,7,1)
        body += f"orb $5,{addr+16}\n"
    if state:
        body += poke(u+21,state,1)
    body += loaded["call"](0x44e7cc) + poke(0x4b60ee,2,2)
    body += key(0x100,ord("H"),1) + emit(t+24,1) + emit(t4+24,1) + emit(0x544124,4)
    body += sample + frame*3
    data = memoryview(o["present"](body,archive,level=level))
    result = struct.unpack_from("<BBI",data)
    paid = 0 if state else min(1+group, funds//1200)
    expected = (1 if paid else owner, 1 if not group or paid == 2 else owner, funds-1200*paid)
    assert result == expected, (result,expected)
    data = data[6:]
    write_case((owner, funds, group, state, 0, 0, 0, 0, 0), data)

# Local inn. Capture the exit search and the nearby cell heads, including
# the original cell to which a failed search must relink the unit.
extra = [(0x4b48ac,2),(0x5568b0,200)] + [(0x4f1f28+2*(192*y+23),16) for y in range(56,64)]
ranges.extend(extra)
more = "".join(emit(a,n) for a,n in extra)
sample = more + sample
frame = tick + sample + pixels_crc
for funds, cap, block in [(1200,3,0),(1200,2,0),(1199,3,0),(127,3,0),
                          (127,2,0),(1200,3,1),(1200,3,2)]:
    body = setup + poke(0x544124,funds,4)
    for y,owner in [(57,1),(61,block)]:
        if owner:
            body += (f"push ${owner};xor %eax,%eax;mov $24,%edx;mov ${y},%ebx;"
                     "xor %ecx,%ecx;mov $0x44ba34,%esi;call *%esi\n")
    body += poke(0x544136,cap,1) + poke(t+37,7,1) + f"orb $37,{t+16};andb $127,{t+16}\n"
    body += key(0x100,ord("H"),1) + emit(t+4,4) + emit(0x544124,4) + emit(0x4b48ac,2)
    data = memoryview(o["present"](body+sample+frame*3,archive,level=level))
    paid = funds >= 1200 and cap == 3
    x,y = [(26,61),(28,61),(24,57)][block] if paid else (24,57)
    assert struct.unpack_from("<HHIH",data) == (x,y,funds-1200*paid,[1,3,1][block] if paid else 0)
    write_case((1,funds,0,0,cap,block,0,0,0),data[10:])

# Category 12. Include the entire script table and check the purchase
# independently before accepting the state and frame checksums.
ranges.append((0x4b6594,140))
sample = emit(0x4b6594,140) + sample
frame = tick + sample + pixels_crc
prices = [1000,1500,2000,900,0,1200,600,0,0,0,1750,1500,0,0,1000]
cases = [(11,sub,price,0,True) for sub,price in enumerate(prices,52)]
cases += [(12,sub,price-1,0,False) for sub,price in enumerate(prices,52) if price]
# Local pairs straddle a signed count, an unsigned count, or a resource threshold.
for sub,limit,above in [(53,10,True),(55,30,True),(56,20,False),(58,3,False),
                        (59,10,False),(61,6,False),(62,5000,True)]:
    cases += [(1,sub,prices[sub-52],limit-1,not above),(1,sub,prices[sub-52],limit,above)]
for owner,sub,funds,value,success in cases:
    body = setup + poke(0x544124,funds,4) + poke(t+37,7,1)
    secondary = 1000 if owner == 1 else 4500
    body += poke(0x54412c,secondary,4)
    if owner == 1:
        body += "push $1;xor %eax,%eax;mov $24,%edx;mov $57,%ebx;xor %ecx,%ecx;mov $0x44ba34,%esi;call *%esi\n"
        body += poke(0x544136,20,1) + f"orb $37,{t+16};andb $127,{t+16}\n"
        if sub == 53:
            body += poke(0x544130,value,2)
        elif sub == 58:
            body += poke(0x544192,2,2) + poke(0x544151,value,1)
        elif sub == 62:
            body += poke(0x544128,value,4) + poke(0x544139,1,1)
        else:
            body += poke(0x544190,value,2) + poke(0x54418e,25,2)
    else:
        body += f"mov $1,%eax;xor %edx,%edx;mov ${owner-1},%ebx;mov $0x42caa4,%esi;call *%esi\n"
        body += poke(t+24,owner,1) + f"orb $5,{t+16}\n"
    body += poke(t,sub,1)
    if owner != 1:
        body += loaded["call"](0x44e7cc) + poke(0x4b60ee,2,2)
    body += key(0x100,ord("H"),1) + emit(t,1) + emit(t+24,1) + emit(0x544124,4) + emit(t+16,1)
    data = memoryview(o["present"](body+sample+frame*3,archive,level=level))
    actual = struct.unpack_from("<BBI",data)
    expected = (52 if success and sub == 66 else sub,1 if success else owner,
                funds-prices[sub-52] if success else funds)
    assert actual == expected and (owner != 1 or bool(data[6]&128) == success), (owner,sub,value,actual,expected,data[6])
    write_case((owner,funds,0,0,20 if owner == 1 else 0,0,sub,value,secondary),data[7:])
