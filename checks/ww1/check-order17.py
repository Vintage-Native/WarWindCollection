#!/usr/bin/env python3
"""Generate order17_refs.inc or, with --harvest, order17_harvest.inc including capacity checks."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--harvest",action="store_true")
args = parser.parse_args()
overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
setup, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
tick = loaded["timer_tick"]()
if args.harvest:
    # camera_setup has already drawn the 518 x 453 view. Only the unused
    # margins still have the probe's 0xa5 fill instead of the port's zero.
    setup += """
        mov $0x300000,%edi
        xor %eax,%eax
        mov $453,%edx
        8: add $518,%edi
        mov $122,%ecx
        rep stosb
        dec %edx
        jnz 8b
        mov $4320,%ecx
        rep stosl
    """
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi; mov $797,%eax; 7:push %eax;\n"
setup += tick + "pop %eax; dec %eax; jnz 7b;\n"
# Show the site for one frame before the order and keep the same view throughout.
setup += poke(0x5440e5,112,1) + poke(0x5440e4,100,1) + poke(0x4b266d,1,1)
for row in range(50, 61):
    for word in (1,2):
        setup += poke(0x545190 + 12*row + 4*word, 0, 4)
t, u = 0x5044a0 + 124*31, 0x4ea7a0 + 120*9
site = 0x587cfa + 2*0x7628
assignment = 0x587b54 + 2*0x7628
crc, output = loaded["install_crc"]()
cases = [(2,120,110), (2,122,113), (2,124,109), (2,123,105), (2,122,110), (2,122,110),
         (2,120,110), (0,120,114), (1,119,114), (3,120,110), (4,120,110), (5,120,110)]


def fill_inventory():
    return f"""
            mov $2,%eax
            xor %edx,%edx
            xor %ebx,%ebx
            xor %ecx,%ecx
            mov $0x426cfc,%esi
            call *%esi
            mov %ax,{u+24}
            movzwl %ax,%eax
            imul $124,%eax
            orb $32,0x5044b0(%eax)
        """


def harvest(case, current, x, y, ranges, mode=0):
    # Cases 13/14 fill the inventory, 15/16 exhaust the thing table.
    which = case if not mode else 13 + 2*(mode-1) + case-3
    # Continue the two prepared order 17 sites past the first 101 samples.
    pickup = 987 if case==3 else 1007
    slot = 2 if case==3 else 7
    ranges = ranges + [(0x544d10,0x480), (0x57a990,0x4800),
               (0x5044a0 + 124*(73 if case==3 else 76),49)]
    if mode:
        ranges += [(0x4da378,376), (0x4b264c,1)]
    sample = "".join(emit(a,n) for a,n in ranges)
    sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb;\n"
    for ptr,size in ((loaded["MINIMAP"],0x3000),(0x300000,307200),(loaded["PRESENTED_PIXELS"],307200)):
        sample += f"mov $-1,%eax;mov ${ptr},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
    record = struct.Struct(f"<{sum(n for _, n in ranges)}s4I")
    def advance(n):
        return f"mov ${n},%eax;7:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 7b;\n"
    body = setup + tick + poke(current,x,4) + poke(current+4,y,4)
    body += advance(pickup-4-798) + sample + (tick+sample)*3
    # Put different nonzero IDs beside the reservation. Keep its own ID.
    body += poke(current+9+2*(slot+1),29,2) + poke(current+9+2*(slot+2),30,2)
    if mode == 1:
        body += fill_inventory()
    elif case == 4:
        body += poke(u+22,0,2)
    if mode == 2:
        # 0x424299 tests one last slot after 1..2048. Keep the active list intact.
        body += """
            mov $0x50451d,%edi
            mov $2049,%ecx
        1:  cmpb $0,(%edi)
            jne 2f
            movb $5,(%edi)
        2:  add $124,%edi
            loop 1b
        """
    body += sample + (tick+sample)*5
    times = list(range(pickup-4,pickup)) + list(range(pickup-1,pickup+5))
    if not mode and case==3:
        body += advance(1020-pickup-4) + sample + (tick+sample)*2
        times.extend([1020,1021,1022])
    data = overlay["present"](body,archive,level=level,timeout=280)
    assert len(data)==len(times)*record.size
    for index,(timer,(state,rng,minimap,terrain,frame)) in enumerate(zip(times,record.iter_unpack(data))):
        entries = struct.unpack_from("<3H",state,9+2*slot)
        items = struct.unpack_from("<2H",state,144)
        original = (378,0) if case == 3 else (0,0)
        filled = (378,73 if case == 3 else 76)
        if index == 4:
            assert entries == (31,29,30)
            assert items == (filled if mode == 1 else original)
            previous = terrain
        if index == 5:
            assert not (state[160] & 2)
            if mode == 1:
                assert entries == (31,29,30) and items == filled
                assert state[143] == 9 and state[217] == 2
            else:
                # The word cleared is one past the one reserved at timer 799.
                assert entries == (31,0,30) and state[217] == 0
                if mode == 2:
                    assert items == original and state[143] == (7 if case == 3 else 8)
                    assert state[-377:].startswith(b"Could not create more units.\0")
                else:
                    assert items == (filled if case == 3 else (76,0))
                    assert state[143] == (9 if case == 3 else 8)
            assert (terrain == previous) == bool(mode)
        if timer==1021:
            assert items == (0,0) and entries == (31,0,30)
        if timer==1022:
            assert entries == (0,0,0) and state[219]==40
        print(f"    {{{which}, {timer}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{frame:08x}, 0x{minimap:08x}, 0x{terrain:08x}}},",flush=True)


for case, (kind, x, y) in enumerate(cases, 1):
    current, slot = site + 81*kind, assignment + 11*kind
    ranges = [(current,79), (slot,2), (t,49), (u,4), (u+12,108), (0x544124+257,12),
              (0x4b26d0,2), (0x5425b8,0x1a5e), (0x4f1f28 + 2*(192*102+116), 384*16),
              (0x587b0a + 2*0x7628,8), (assignment,66), (0x503f28,1400)]
    if args.harvest:
        if case in (3,4):
            for mode in range(3):
                harvest(case, current, x, y, ranges, mode)
        continue
    sample = "".join(emit(a,n) for a,n in ranges)
    sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb;\n"
    sample += f"mov $-1,%eax;mov ${loaded['PRESENTED_PIXELS']},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
    record = struct.Struct(f"<{sum(n for _, n in ranges)}sII")
    body = setup + tick + sample
    if kind != 2:
        body += poke(assignment+22,0,2) + poke(slot,31,2)
    body += poke(current,x,4) + poke(current+4,y,4)
    if case in (5,6):
        # Fill the vacant inventory slot with a second carried resource.
        body += fill_inventory()
        if case == 6:
            body += poke(0x5441a1+257,0,2)
    if case == 7:
        body += poke(u+37,128,1)
    count = 100
    body += f"mov ${count},%eax; 7:push %eax;\n" + tick + sample + "pop %eax; dec %eax; jnz 7b;\n"
    data = overlay["present"](body, archive, level=level)
    assert len(data) == (count + 1) * record.size
    for timer,(state,rng,pixels) in enumerate(record.iter_unpack(data),798):
        if timer == 799:
            # Result byte, state, order, route destination.
            expected = [(0,13,18,121,111), (1,13,18,123,114), (8,7,17,126,107),
                        (8,8,17,125,104), (0,9,17,118,110), (0,0,17,124,113), (0,0,18,255,255),
                        (0,11,18,122,116), (0,12,18,121,116), (0,14,18,121,112),
                        (0,15,18,121,112), (0,16,18,121,112)]
            assert (state[8], state[143], state[219], *struct.unpack_from("<HH", state, 206)) == expected[case-1]
            if case in (3, 4):
                assert struct.unpack_from("<H", state, 9 + 2*(2 if case == 3 else 7))[0] == 31
        if (case, timer) in ((5,827),(6,799)):
            assert state[144:148] == bytes(4)
        if kind != 2 and timer == (839 if kind < 2 else 816):
            assert struct.unpack_from("<I", state, 242)[0] == [2500,3500,3000,3250,2000][case-8]
        print(f"    {{{case}, {timer}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
