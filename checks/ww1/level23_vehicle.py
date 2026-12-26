"""Level 23 vehicle route for check-level22-campaign.py --vehicle."""
import struct
import zlib

# Unmodified Level 23 after restoring the one-worker save.
orders23 = [
    (3,"left",156,132),
    (4,"key",66,0),
    (5,"key",67,0),
    (6,"right",612,147),
    (7,"hover",252,252),
    (8,"left",252,252),
    (9,"right",535,141),
    (10,"drag",132,158,180,204),
    (11,"key",87,0),
    (12,"right",612,147),
    (13,"left",372,228),
    (1800,"drag",218,220,280,280),
    (1801,"key",66,0),
    (1802,"key",67,0),
    (1803,"hover",252,252),
    (1804,"left",252,252),
    (1807,"drag",350,199,389,250),
    (1808,"key",87,0),
    (1809,"left",324,348),
    (3900,"left",612,147),
    (4020,"key",87,0),
    (4021,"left",276,156),
    (4022,"drag",222,216,275,274),
    (4023,"key",87,0),
    (4024,"left",84,252),
    (7950,"drag",232,231,280,280),
    (7951,"key",87,0),
    (7952,"left",276,156),
    (7953,"drag",83,227,135,276),
    (7954,"key",87,0),
    (7955,"left",228,228),
    (8685,"key",87,0),
    (8685,"hover",326,213),
    (8686,"left",324,204),
    (8936,"key",66,0),
    (8937,"key",73,0),
    (8937,"hover",156,180),
    (8938,"left",156,180),
    (10600,"key",66,0),
    (10601,"key",73,0),
    (10614,"hover",132,180),
    (10615,"left",132,180),
    (12700,"key",66,0),
    (12701,"key",72,0),
    (12714,"hover",155,325),
    (12715,"left",155,325),
    (14200,"left",108,156),
    (14201,"key",72,0),
    (14203,"key",87,0),
    (14204,"left",84,252),
    (14804,"key",87,0),
    (14805,"left",276,156),
    (14815,"left",108,180),
    (14816,"key",72,0),
    (14817,"key",87,0),
    (14818,"left",324,348),
    (16800,"drag",132,292,184,334),
    (16801,"key",66,0),
    (16802,"key",65,0),
    (16815,"hover",315,322),
    (16816,"left",315,322),
    (18500,"key",66,0),
    (18501,"key",65,0),
    (18502,"hover",320,108),
    (18503,"left",320,108),
    (20400,"key",66,0),
    (20401,"key",65,0),
    (20417,"hover",221,111),
    (20418,"left",221,111),
    (22500,"left",108,156),
    (22501,"key",72,0),
    (22502,"left",132,156),
    (22503,"key",72,0),
    (22504,"key",66,0),
    (22505,"key",84,0),
    (22516,"hover",350,111),
    (22517,"left",350,111),
    (24300,"key",85,0),
    (24301,"key",65,0),
    (24681,"drag",207,86,257,130),
    (24682,"key",85,0),
    (24683,"key",77,0),
    (24684,"right",535,141),
    (24685,"drag",70,85,140,146),
    (24686,"key",79,0),
    (24688,"key",79,0),
    (25300,"right",612,147),
    (25301,"drag",324,134,367,179),
    (25302,"left",614,144),
    (25352,"key",72,0),
    (25355,"drag",108,199,147,240),
    (25356,"key",66,0),
    (25357,"key",87,0),
    (25358,"hover",390,331),
    (25359,"left",390,331),
    (26800,"right",619,150),
    (26801,"key",87,0),
    (26802,"left",132,108),
    (26803,"right",535,141),
    (26804,"drag",70,85,140,146),
    (26805,"key",79,0),
    (26806,"key",79,0),
    (26807,"key",79,0),
    (26808,"right",612,147),
    (26809,"drag",320,77,368,122),
    (26810,"key",72,0),
    (27950,"key",66,0),
    (27951,"key",71,0),
    (27953,"right",308,276),
    (28804,"key",66,0),
    (28805,"key",71,0),
    (28807,"drag",325,76,374,123),
    (28808,"key",66,0),
    (28809,"key",71,0),
    (28829,"right",609,178),
    (28844,"hover",228,228),
    (28845,"left",228,228),
    (30200,"left",228,228),
    (30250,"left",228,228),
    (30251,"left",228,420),
]
fields23 = [(0x4b274c,8),(0x4b2640,2),(0x4b264c,1),(0x4b60ec,6),(0x4b60f6,4),
            (0x4b6104,4),(0x544070,4),(0x5440e4,2),(0x544124,108),(0x54418e,10),
            (0x5441a1,8),(0x5441e1,6),(0x4e9878,4),(0x4e9884,28)]
for n,slot in ((1,1),(2,2),(3,3),(33,33),(36,30),(363,31),(380,36)):
    t,u = 0x5044a0+124*n,0x4ea7a0+120*slot
    fields23 += [(t,41),(t+59,16),(u,4),(u+12,33),(u+84,22)]
for n in (11,377,379,385,387):
    t=0x5044a0+124*n
    fields23 += [(t,41),(t+59,4)]


def scenario(emit, loaded, checksum, probe, write, mouse, control, tick, menu, *, trace_orders=False):
    sample23 = "".join(emit(a,n) for a,n in fields23)
    sample23 += emit(0x542530,4)+"mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    for a,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(0x5425b8,0x1a5e),
                (loaded["PRESENTED_PIXELS"],307200),(menu["PALETTE"],menu["PALETTE_BYTES"])):
        sample23 += checksum(a,n)
    sample23 += emit(0x544124,4)+emit(0x54412c,4)+emit(0x544188,4)
    sample23 += emit(0x5044a0+124*363,1)+emit(0x5044a0+124*33,8)+emit(0x5044b8+124*33,1)
    stride23 = sum(n for a,n in fields23)+50
    # Serialize each point and check the tail before dropping absolute guest pointers.
    for at in (0x4ea7a0+120*31,0x4e9878):
        sample23 += f"""
            mov {at+4},%ebx
            xor %edi,%edi
            mov $0xe9,%dx
        1:  test %ebx,%ebx
            jz 2f
            mov $1,%al
            out %al,%dx
            mov %ebx,%esi
            mov %ebx,%edi
            mov $4,%ecx
            rep outsb
            mov 8(%ebx),%ebx
            jmp 1b
        2:  xor %eax,%eax
            out %al,%dx
            cmp {at+8},%edi
            sete %al
            out %al,%dx
        """
    body = write(0x38b600,probe.assemble(sample23+"ret\n"))
    world_steps = sorted({1,2,50,200,1000,1400,1900,2000,3000,4100,5000,6000,7000,8000,9000,10000,11000,
                          12000,13000,14000,15000,16000,17000,18000,19000,20000,21000,22000,23000,24000,
                          24500,25000,25352,25700,26000,26072,26073,26350,26810,27000,27530,27531,27700,28000,
                          28845,29000,29300,29500,29600,29700,29800,29900,30000,30100,30200,30250,30311,30551}
                         | {at+dt for at in (24343,25715,27171,28705,29257,29775,30201,30252)
                            for dt in (-1,0,1)}
                         | {at+dt for at,*_ in orders23 for dt in (0,1)})
    commands23 = {}
    for at,kind,x,y,*rest in orders23:
        command = mouse(0x200,0,x | (y<<16)) if kind=="hover" else control(kind,x,y,*rest)
        commands23[at] = commands23.get(at,"") + command
    last = 0
    for step in world_steps:
        body += commands23.get(last,"")
        body += f"mov ${step-last},%eax;7:push %eax\n"+tick+"pop %eax;dec %eax;jnz 7b\n"
        if not trace_orders:
            body += "mov $0x38b600,%esi;call *%esi\n"
        last = step
    return body, world_steps, stride23


def report(data, world_steps, stride23):
    known = {
        29300: (725, 795, 0x50, 44, 1, 3, 3, 157, 83, 0),
        30201: (725, 795, 0x50, 44, 1, 3, 3, 157, 83, 1),
        30551: (725, 795, 0x50, 44, 1, 3, 3, 157, 84, 1),
    }
    print("constexpr CampaignInput vehicle23_orders[]{")
    for step,kind,*args in orders23:
        print(f"    {{{step}, CampaignButton::{kind}, " + ", ".join(map(str,args)) + "},")
    print("};")
    print("constexpr Vehicle23Frame vehicle23_frames[]{")
    for step in world_steps:
        row,data = data[:stride23],data[stride23:]
        sample = struct.unpack_from("<7I",row,len(row)-50)
        assert sample[0]==step,(sample[0],step)
        check = bytearray(row[:-50])
        values = struct.unpack_from("<3I3BHHHB",row,len(row)-22)
        # Balance, research points and learned flags, builder subtype, then
        # thing 33's subtype, kind, slot, coordinates and owner.
        if step in known:
            assert values == known[step], (step, values)
        for _ in range(2):
            while data[0]:
                assert data[0] == 1
                check.extend(data[:5])
                data = data[5:]
            assert data[:2] == b"\x00\x01", (step,data[:2])
            check.append(0)
            data = data[2:]
        print(f"    {{{step}," + ",".join(map(hex,(zlib.crc32(check),*sample[1:]))) + "},")
    assert not data
    print("};")
