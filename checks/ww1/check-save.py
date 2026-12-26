#!/usr/bin/env python3
"""Fingerprint WW.EXE's pause saves. Use --campaign --side 0..3 for F1..F4."""
from pathlib import Path
import hashlib
import runpy
import struct
import sys
import zlib
import tempfile

briefing = "--load-briefing" in sys.argv
if briefing:
    if not {"--resume","--campaign"} <= set(sys.argv) or "--requests" in sys.argv:
        raise SystemExit("use --load-briefing with --campaign --resume")
    import contextlib
    import io
    argv = sys.argv
    sys.argv = argv[:1]
    with contextlib.redirect_stdout(io.StringIO()):
        briefing_stream = runpy.run_path(str(Path(__file__).with_name("check-briefing-files.py")))["stream"]
    sys.argv = argv
    del sys.modules["qemu_probe"]

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p = c["p"]
probe, loaded, menu = (p[k] for k in ("probe", "loaded", "menu"))
write = loaded["startup"]["poke_bytes"]

# Select a file without opening a dialog. Intercept fopen, fwrite and fclose.
# 0x49ad84 takes EAX bytes, EDX size, EBX count, ECX FILE*, plain RET.
moving = "--moving" in sys.argv
setup = c["setup"]
side = int(sys.argv[sys.argv.index("--side")+1]) if "--side" in sys.argv else 0
if "--side" in sys.argv and (side not in range(4) or "--campaign" not in sys.argv):
    raise SystemExit("use --side 0..3 with --campaign")
if side:
    if any(
            flag in sys.argv for flag in ("--moving","--cache","--nested","--requests","--load-briefing","--warnings")):
        raise SystemExit("use --side 1..3 with --campaign. --resume and --compare are supported.")
    opening, _, p["level"], front = p["o"]["camera_setup"](1+7*side, (300,240), side=side)
    assert front == p["front"]
    setup = p["palette"] + opening
    setup += p["poke"](0x4b7704,4,4) + p["poke"](0x4b25a4,0x41fd58,4)
    # Use the first player's leader in both selection words as in the F1 fixture.
    setup += """
        movzwl 0x544192,%eax
        mov %ax,0x4b2640
        mov %ax,0x4b274c
        imul $124,%eax,%eax
        orb $1,0x5044b0(%eax)
    """
    setup += p["tick"] + p["key"](0x100,ord("Q"),1) + p["tick"] + p["menu_tick"]*2
if moving:
    if "--campaign" not in sys.argv or any(key in sys.argv for key in ("--requests", "--load-briefing", "--warnings")):
        raise SystemExit("use --moving with --campaign only, --compare and --resume are supported")
    setup = p["palette"] + p["o"]["camera_setup"](1, (260,252), side=0)[0]
    setup += p["poke"](0x4b7704, 4, 4) + p["poke"](0x4b25a4, 0x41fd58, 4)
    mouse = loaded["click_message"]
    setup += p["tick"] * 2
    for x, y, u, v in [(191, 234, 376, 374), (365, 195, 365, 195)]:
        down, up = x | (y << 16), u | (v << 16)
        setup += mouse(0x200, 0, down) + mouse(0x201, 1, down)
        setup += mouse(0x200, 1, up) + mouse(0x202, 0, up) + p["tick"]
    setup += p["tick"] * 4
    # Pause command 102 is available with a single selection.
    marker = 365 | (195 << 16)
    setup += mouse(0x204, 2, marker) + mouse(0x205, 0, marker)
    leader = 276 | (264 << 16)
    setup += mouse(0x200, 0, leader) + mouse(0x201, 1, leader) + mouse(0x202, 0, leader)
    setup += p["tick"] + p["key"](0x100, ord("Q"), 1)
    setup += p["tick"] + p["menu_tick"] * 2
body = setup + """
    mov $0x100000,%eax
    mov $0x49a397,%edx
    call *%edx
    mov %eax,0x388b04
    mov %eax,0x388b08
    mov %eax,0x388b0c
    add $0x100000,%eax
    mov %eax,0x388b10
"""
# The direct mission fixture skips faction selection and the briefing. Restore the values
# carried into the save by 0x4687c6, 0x4688b2 and the last briefing page.
campaign = "--campaign" in sys.argv
if campaign:
    name = menu["resource_string"](p["archive"].read_bytes(), 0x439 + side)
    body += write(0x54410d, name + b"\0")
    body += p["poke"](0x4b6e98, side, 4) + p["poke"](0x4b6f1c, 3, 1)
for at, asm in runpy.run_path(str(Path(__file__).with_name("save-stream.py")))["STUBS"].items():
    body += write(at, probe.assemble(asm))
# Record the call site, diagnostic name, address, element size, count and
# file position at each record boundary. Replay the six displaced bytes.
for at, hook, cursor, local in [(0x444b28,0x388c00,0x388b08,8),(0x444bd4,0x388d00,0x388b0c,12)]:
    body += write(hook, probe.assemble(f"""
        pushal
        mov $0xe9,%dx
        lea 32(%esp),%esi
        mov $8,%ecx
        rep outsb
        mov {cursor},%eax
        sub 0x388b04,%eax
        push %eax
        push 28(%esp)
        push 24(%esp)
        push 32(%esp)
        mov %esp,%esi
        mov $16,%ecx
        rep outsb
        add $16,%esp
        popal
        push %esi
        push %edi
        push %ebp
        sub ${local},%esp
        push ${at+6}
        ret
    """))
    body += write(at, b"\xe9" + struct.pack("<i",hook-at-5))
sample = c["emit"](0x542530,4) + c["emit"](0x5440e2,4) + c["emit"](0x50451c,2)
requests = "--requests" in sys.argv
if requests:
    if not campaign:
        raise SystemExit("--requests requires --campaign")
    # 0x444327..0x444341 pushes mode then goal y. 0x47dc00 takes
    # AX actor, EDX/EBX origin and ECX goal x, RET 8.
    for actor,x,y,gx,gy,mode in [(1,24,57,36,59,0),(2,22,58,39,62,1)]:
        body += f"push ${mode};push ${gy}\n" + loaded["call"](0x47dc00,actor,x,y,gx)
    # 0x445518 consumes both records. Check whether a head survives
    # cleanup and reload in addition to checking the record cursor.
    body += "mov 0x5e1dc0,%eax;mov %eax,0x388b18\n"
cached = "--cache" in sys.argv
if cached:
    if not campaign or requests or moving or briefing or "--warnings" in sys.argv:
        raise SystemExit("use --cache with --campaign. --resume and --compare are supported.")
    # Gather three known Level 1 sprites at in-map cells sharing bucket 252.
    # Only change the coordinates while 0x47ba54 (AX thing, plain RET)
    # remembers the image. Restore the live thing before saving.
    for actor, x, y in ((656, 15, 61), (657, 17, 49), (658, 27, 53)):
        pos = 0x5044a0 + 124 * actor + 4
        assert (29 * (x * 192 + y) + 431) % 2048 % 500 == 252
        body += f"pushl {pos}\n" + p["poke"](pos, x | (y << 16), 4)
        body += loaded["call"](0x47ba54, actor) + f"popl {pos}\n"
nested = "--nested" in sys.argv
if nested:
    if not campaign or requests or moving or cached or briefing or "--warnings" in sys.argv:
        raise SystemExit("use --nested with --campaign. --resume and --compare are supported.")
    # Append two parameters to the first health trigger without changing
    # its condition. Build the child lists from the tail. 0x45e500 takes
    # EAX value and EDX kind, returns EAX and uses a plain RET.
    def prepend(head, kind, value=None):
        source = f"mov {value},%eax\n" if value is not None else ""
        return source + f"""
            mov ${kind},%edx
            mov $0x45e500,%ecx
            call *%ecx
            mov {head},%edx
            mov %edx,8(%eax)
            mov %eax,{head}
        """

    parent, child, inner, numbers = (0x388b20, 0x388b24, 0x388b28, 0x388b2c)
    for head in (parent, child, inner, numbers):
        body += p["poke"](head, 0, 4)
    body += prepend(inner, 2, "$27")
    body += prepend(child, 0, "$19")
    body += prepend(child, 5, inner)
    body += loaded["call"](0x41056c, 4) + "movl $0x3d000f,(%eax)\n"
    body += prepend(child, 4)
    body += loaded["call"](0x41056c, 8)
    body += "movl $0x10203040,(%eax)\nmovl $0x50607080,4(%eax)\n"
    body += prepend(child, 3)
    for value in (102, 101):
        body += loaded["call"](0x45ea50, numbers, value)
    body += prepend(child, 1, numbers)
    body += prepend(parent, 2, "$21")
    body += prepend(parent, 5, child)
    body += f"""
        mov 0x5e0ae0,%eax
        mov 8(%eax),%eax
        mov 8(%eax),%eax
        mov 8(%eax),%eax
        mov {parent},%edx
        mov %edx,8(%eax)
    """
prefix = body + sample
body = "mov $0x448990,%eax;call *%eax;mov %eax,0x388b14\n"
body += """
    movl $0x12345678,0x542530
    movl $0x12345678,0x5440e2
    movw $0x1010,0x50451c
    mov $0x448c30,%eax
    call *%eax
    mov %eax,0x388b00
    mov 0x388b04,%esi
    mov 0x388b08,%ecx
    sub %esi,%ecx
    mov $0xe9,%dx
    rep outsb
""" + c["emit"](0x388b14,4) + c["emit"](0x388b00,16) + sample
# Return a successful thread handle without running a worker during the snapshot.
stubs = dict(menu["STUBS"])
stubs.update({
    "SetThreadPriority": "mov $1,%eax;ret $8",
    "CreateThread": "mov $1,%eax;ret $24",
    "MapVirtualKeyA": runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"],
})
queue_state = c["emit"](0x388b18,4) + c["emit"](0x5e1dc0,4) if requests else ""
if cached:
    # Report the reallocated chain independently of the record log.
    queue_state += c["emit"](0x4ba00c, 4) + """
        mov 0x4ba00c,%esi
        mov $0xe9,%dx
    1:  mov $20,%ecx
        rep outsb
        mov -4(%esi),%esi
        test %esi,%esi
        jnz 1b
    """
if nested:
    # Follow the loaded links in the game, separately from the fread log.
    queue_state += """
        mov $0xe9,%dx
        mov 0x5e0ae0,%esi
        mov 8(%esi),%esi
        mov 8(%esi),%esi
        mov 8(%esi),%esi
        mov 8(%esi),%ebx
        add $8,%esi
        mov $4,%ecx
        rep outsb
    """
    # Start at the parent and emit the rebuilt allocation for each path.
    for path, length in (((),12), ((8,),12), ((0,),12), ((0,0),8), ((0,0,4),8),
                         ((0,8),12), ((0,8,0),8), ((0,8,8),12), ((0,8,8,0),4),
                         ((0,8,8,8),12), ((0,8,8,8,0),12), ((0,8,8,8,8),12)):
        queue_state += "mov %ebx,%esi\n"
        queue_state += "".join(f"mov {offset}(%esi),%esi\n" for offset in path)
        queue_state += f"mov ${length},%ecx;rep outsb\n"
records = 1263 if moving else 1234 + 2 * requests + 3 * cached + 15 * nested

if side:
    records = (667, 722, 608)[side-1]


def capture(relocation=""):
    data = loaded["original"](
        0, render="sequence", variable_pitch=True, scenario=p["level"],
        ground_click=False, reset_visibility=True, after_click=p["poke"](0x4b6e84, 5, 4),
        after_presentation=prefix + relocation + body + queue_state, memory_mb=288 if relocation else 0, extra_modules=(p["archive"], probe.app/"Data"/"RES.004"),
        extra_stubs=stubs, timeout=90)
    if requests:
        head, restored_head = struct.unpack("<II",data[-8:])
        assert head and restored_head == 0
        data = data[:-8]
    if nested:
        restored_lists = data[-128:]
        data = data[:-128]
    if cached:
        chain = data[-64:]
        data = data[:-64]
    saved, restored, start, end, cursor = struct.unpack("<5I",data[-30:-10])
    stream = data[-30-(end-start):-30]
    calls = list(struct.iter_unpack("<6I", data[10:-30-(end-start)]))
    assert len(calls) == 2 * records
    writes, reads = calls[:records], calls[records:]
    assert saved == restored == 1
    assert cursor == end == start + len(stream)
    assert data[:10] == data[-10:], (data[:10].hex(),data[-10:].hex())
    if cached:
        nodes = [row for row in reads if row[0] - 5 in (0x47b97a, 0x47b9ab)]
        assert len(nodes) == 3
        assert struct.unpack_from("<I", chain)[0] == nodes[0][2]
        for i, node in enumerate(nodes):
            start = 4 + 20 * i
            assert chain[start:start + 16] == stream[node[5]+8:node[5]+24]
            expected_link = nodes[i+1][2] if i < 2 else 0
            assert struct.unpack_from("<I", chain, start+16)[0] == expected_link
    if nested:
        # A correct read cursor alone would miss stale pointers. Compare the
        # links to the new read destinations, and every value to the inputs.
        dest = {pos: ptr for _, _, ptr, _, _, pos in reads}
        assert struct.unpack("<32I", restored_lists) == (
            dest[402108], dest[402140], 5, dest[402344], 21, 2, 0,
            dest[402172], 1, dest[402204], 101, dest[402188], 102, 0,
            dest[402224], 3, dest[402240], 0x10203040, 0x50607080,
            dest[402260], 4, dest[402272], 0x3d000f,
            dest[402304], 5, dest[402324], 27, 2, 0, 19, 0, 0,
        )
    return stream, writes, reads


stream, writes, reads = capture()
offset = 10
for writer, reader in zip(writes, reads):
    ret, name, address, size, count, pos = writer
    assert writer[3:] == reader[3:], (writer, reader)
    assert pos == offset
    assert struct.unpack_from("<II", stream, pos) == (size, count)
    offset += 8 + size * count
    if "--records" in sys.argv:
        # No payload bytes. The source can be a stack temporary or a heap node.
        checksum = zlib.crc32(stream[pos+8:offset])
        print(f"{pos:6} {ret-5:06x} {reader[0]-5:06x} {name:06x} {address:08x} {size:5} {count:5} {checksum:08x}")
assert offset == len(stream)
assert stream[:10] == b"WARSAV" + struct.pack("<I",1)
digest = hashlib.sha256(stream).hexdigest()
length = 890079 if moving else 889643 + 76 * requests + 84 * cached + 256 * nested
expected = ("c5422e47a4034508daa6626330a657424161a7993728fc16f626252f09aa2f58" if campaign else
            "aa3ebbe180c6a05c0df29d9f33fe6d21b50aa8ce1d940936fd0dbaf2d76d190a")
if side:
    length, expected = {
        1: (880325, "6c5ae4d69b2842d66395d05706314103574a6982504484f3e956670bf769f889"),
        2: (881217, "cd9c8b25800268d4f6e056803d93ff97974a973ed1142e035829c3eadd305f90"),
        3: (879475, "1b782ea079b62ccf276d9d0539a9b38273e70f7b1159daf3f369dcaa79d79724"),
    }[side]
assert len(stream) == length, len(stream)
if moving:
    expected = "ebe311049403137121afeec76f5791d7b5dfbc7b631603533c4e3a06176cffd5"
    ids = [struct.unpack_from("<I", stream, pos + 8)[0]
           for ret, _, _, _, _, pos in writes if ret - 5 == 0x4453dd]
    assert len(ids) == 16 and ids[:6] == list(range(1, 7)) and ids[-1] == 681
    assert sum(ret - 5 == 0x44542c for ret, *_ in writes) == 18
if requests:
    expected = "80a1d84517d76ce1025ce794d8b7b6a051284d97b238b7346cba1ed7f13b8040"
    first, second = [row for row in writes if row[0] - 5 == 0x445600]
    assert struct.unpack_from("<H7I",stream,first[5]+8) == (1,24,57,36,59,0,8,second[2])
    assert struct.unpack_from("<H7I",stream,second[5]+8) == (2,22,58,39,62,1,8,0)
    assert first[5] == 398010 and second[5] == first[5]+38
if cached:
    expected = "58d55f2bca733f712ad52a28ab25a1e45d1597c9fc2a77b341afb829ae951469"
    nodes = [row for row in writes if row[0] - 5 == 0x47b8ed]
    assert len(nodes) == 3
    for i, (x, y, frame) in enumerate(((15, 61, 5), (17, 49, 1), (27, 53, 1))):
        assert nodes[i][5] == 0xc7007 + i * 28
        assert struct.unpack_from("<I4HII", stream, nodes[i][5]+8) == (
            192 * x + y, 5, 3, 0, frame, 0x80010108, nodes[i+1][2] if i < 2 else 0)
if nested:
    expected = "f1c2567b1191c171536150996d41da9ac5142abd876a1e25c0743163b318af8c"
assert digest == expected, digest
if "--resume" not in sys.argv:
    print(f"PASS WW.EXE Level {1+7*side} save/load", len(stream), digest)

def paired_layout(other):
    """Move the original's live lists to an equivalent arena before saving.

    Only pointer fields determine the addresses. All node bytes come from
    the guest itself. Require consistent aliases and disjoint allocations.
    """
    if len(other) != len(stream):
        raise ValueError(f"unexpected Level {1+7*side} stream length")
    nodes = {address: size for ret, _, address, size, _, _ in writes
             if ret-5 in (0x44542c, 0x4457fa, 0x4458ca, 0x44583d, 0x44585b, 0x47b8ed)}
    links = []
    layout = {}
    # The nested test attaches a 192-byte temporary span after the arena.
    arena_end = 0x10400000 + (192 if nested else 0)
    for ret, _, address, size, count, pos in writes:
        call = ret - 5
        fields = {0x444f97: (45,49,81), 0x444ffb: (4,8), 0x44542c: (8,),
                  0x4457fa: (4,), 0x4458ca: (8,), 0x445c69: (8,12),
                  0x47b8ca: (0,), 0x47b8ed: (16,)}.get(call, ())
        if call == 0x4458ca and struct.unpack_from("<I",stream,pos+12)[0] in (1,3,4,5):
            fields += (0,)
        for i in range(count if fields else 0):
            for field in fields:
                index = pos + 8 + i*size + field
                original, = struct.unpack_from("<I",stream,index)
                target, = struct.unpack_from("<I",other,index)
                if not original:
                    assert not target
                    continue
                if original not in nodes or not 0x10000000 <= target <= arena_end - nodes[original]:
                    raise ValueError("node outside the port arena")
                if layout.setdefault(original,target) != target:
                    raise ValueError("inconsistent node address")
                links.append((address, i*size+field, target))
    if layout.keys() != nodes.keys():
        raise ValueError("incomplete allocation layout")
    end = 0x10000000
    code = ""
    for source, dest in sorted(layout.items(),key=lambda item:item[1]):
        if dest < end:
            raise ValueError("overlapping allocations")
        end = dest + nodes[source]
        code += f"mov ${source},%esi;mov ${dest},%edi;mov ${nodes[source]},%ecx;rep movsb\n"
    for address, offset, target in links:
        code += f"movl ${target},{layout.get(address,address)+offset}\n"
    return code


if "--compare" in sys.argv:
    assert campaign
    path = sys.argv[sys.argv.index("--compare")+1]
    port = sys.stdin.buffer.read() if path == "-" else Path(path).read_bytes()
    paired, _, _ = capture(paired_layout(port))
    assert len(paired) == len(stream)
    if port != paired:
        at = next(i for i,(a,b) in enumerate(zip(port,paired)) if a != b)
        raise AssertionError(f"first differing save byte at {at:#x}")
    print("PASS paired WW.EXE save", len(paired), hashlib.sha256(paired).hexdigest(),
          f"CRC32 {zlib.crc32(paired):08x}")


if "--resume" in sys.argv:
    stubs["DeleteObject"] = "mov $1,%eax;ret $4"
    # Reach 0x448c30 via action 1. Sample the two pages on release and
    # after the next mission ticks, without instrumenting any redraw calls.
    emit = c["emit"]
    back = loaded["FRAME_SCREEN"] + 0xc04
    pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
    ranges = [(0x4b25a4,4),(0x4b6e84,8),(0x4b7704,4),(0x4b76f4,12),(0x4b76bb,1),
              (0x61a1e0,4),(0x4c2c24,1),(0x5e1d97,1),(0x542530,4),(0x4b33c4,4),
              (0x4b2744,16),(0x4b271c,12),(0x5440dd,1),(0x5440e2,4),(0x50451c,2),
              (0x57a990,0x4800),(0x545610,0x10e00),(0x61a150,112),(0x5425b8,0x1a5e),
              (0x5440f8,3084),(0x4d5b78,0x4800),(0x4f1f28,0x12000)]
    snapshot = "".join(emit(a,n) for a,n in ranges) + p["tail"] + pages
    if moving:
        crc, output = loaded["install_crc"]()
        ranges.extend(((0x4b2640, 2), (0x4b274c, 2), (0x4b33b8, 4), (0x5424b8, 4)))
        for thing, slot in ((1, 1), (2, 23), (3, 24), (4, 25), (5, 26), (6, 28), (681, 80)):
            t, u = 0x5044a0 + 124 * thing, 0x4ea7a0 + 120 * slot
            ranges.extend(((t, 38), (t+67, 10), (u, 4), (u+12, 108)))
        snapshot = f"mov $-1,%eax;mov ${crc},%ebx\n"
        snapshot += "".join(f"mov ${a},%esi;mov ${n},%ecx;call *%ebx\n" for a, n in ranges)
        snapshot += output + p["tail"] + pages
    entry = body.split("    movl $0x12345678")[0]
    click = lambda msg: menu["pointer"](msg,(300,150))
    entry += click(0x200) + click(0x201)
    if "--warnings" not in sys.argv:
        entry += body[body.index("    movl $0x12345678"):body.index("    mov $0x448c30")]
    tick = p["tick"]
    if briefing:
        # Bind the briefing art and retain the released Start button from 0x46b872.
        entry += menu["bind_archive_module"](3,4) + p["poke"](0x4b74b8,0xffffffff,4)
        # The last multiboot module is the briefing file. Redirect the
        # CRT cursor after saving, before the pause Load release.
        entry += f"""
            mov {probe.MBI},%eax
            mov 24(%eax),%eax
            mov 64(%eax),%edx
            mov %edx,0x388b04
            mov %edx,0x388b0c
            mov 68(%eax),%edx
            mov %edx,0x388b08
        """
        tick = "addl $62,0x4c29ec\n" + loaded["call"](0x46c06c,0x1401)
    if "--warnings" in sys.argv:
        warnings = runpy.run_path(str(Path(__file__).with_name("save-warning-display.py")))
        stubs["MessageBoxA"] = warnings["install"](probe)
        for name, n in [("CreatePalette",1),("GetDC",1),("SelectPalette",3),("RealizePalette",1),
                        ("CreateDIBitmap",6),("ReleaseDC",2)]:
            stubs[name] = f"mov $1,%eax;ret ${4*n}"
        original = runpy.run_path(str(Path(__file__).with_name("qemu_probe.py")))
        entry += write(0x41051c,original["get"](0x41051c,5))
        entry += write(0x49a35e,probe.assemble("xor %eax,%eax;ret"))
        entry += p["poke"](0x4c2c08,1,4)
        entry += p["poke"](0x4c2bf0,640,4) + p["poke"](0x4c2bec,480,4)
        entry += """
            mov 0x388b04,%eax
            movb $66,(%eax)
            movl $2,6(%eax)
        """
        for i,(device,offset,n) in enumerate(((0x4c2b28,0x28,1),(0x4c2b28,0x50,3),
                                             (0x4c2c04,0x60,1),(0x4c2c04,0x7c,2))):
            at = 0x388e80 + 16*i
            entry += write(at,probe.assemble(f"xor %eax,%eax;ret ${4*n}"))
            entry += f"mov {device},%eax;mov (%eax),%eax;movl ${at},{offset}(%eax)\n"
    entry += click(0x202) + snapshot
    if moving:
        entry += "mov $120,%eax\n7: push %eax\n" + tick + snapshot + "pop %eax;dec %eax;jnz 7b\n"
    else:
        entry += (tick + snapshot)*4
    entry += emit(0x388b04,12)
    with tempfile.TemporaryDirectory() as directory:
        modules = [p["archive"], probe.app/"Data"/"RES.004"]
        if briefing:
            save = Path(directory) / "briefing.sav"
            save.write_bytes(briefing_stream)
            modules.append(save)
        data = loaded["original"](
            0, render="sequence", variable_pitch=True, scenario=p["level"],
            ground_click=False, reset_visibility=True, after_click=p["poke"](0x4b6e84,5,4),
            after_presentation=prefix + entry, extra_modules=modules, extra_stubs=stubs, timeout=90)
    start,end,cursor = struct.unpack("<3I",data[-12:])
    assert end == cursor == start + len(briefing_stream if briefing else stream)
    data = data[10+records*24:-12]
    if "--warnings" in sys.argv:
        data = warnings["check_dialogs"](data, 0x0d11347b)
    if briefing:
        # Each call of the hooked reader emits six dwords.
        length = offset = 0
        while offset < len(briefing_stream)-10:
            size,count = struct.unpack_from("<II",briefing_stream,offset+10)
            offset += 8 + size*count
            length += 24
        assert offset+10 == len(briefing_stream)
        data = data[length:]
    else:
        data = data[records*24:]
    n = 4 if moving else sum(length for _,length in ranges)
    steps = 121 if moving else 5
    assert len(data) == (n+12)*steps
    for step in range(steps):
        rng,front,back = struct.unpack_from("<3I",data,n)
        state = struct.unpack_from("<I",data)[0] if moving else zlib.crc32(data[:n])
        print(f"    {{0x{state:08x}, 0x{rng:08x}, 0x{front:08x}, 0x{back:08x}}},")
        data = data[n+12:]
