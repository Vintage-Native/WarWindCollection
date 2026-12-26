#!/usr/bin/env python3
"""Campaign entry, first tips timer and upper HUD panel in WW.EXE."""
import argparse
import os
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--ai", action="store_true", help="trace first-timer AI calls before the route consumer")
mode.add_argument("--tick", action="store_true", help="follow the first timer through the first gameplay Flip")
mode.add_argument("--tips-frames", action="store_true", help="follow 32 level 1 Flips with tips open")
mode.add_argument("--world", action="store_true", help="close tips and run the first world frame")
mode.add_argument("--panel", action="store_true", help="check the original upper panel at 0x417280")
mode.add_argument("--live-loop", action="store_true", help="follow the world loop through the first AI order")
live_checks = parser.add_mutually_exclusive_group()
live_checks.add_argument("--contact", action="store_true", help="check unit 682 contact expiry")
live_checks.add_argument("--retry", action="store_true", help="check waypoint replacement and contact events in --live-loop")
live_checks.add_argument("--search", action="store_true", help="check blocked goals and waiting units in --live-loop")
live_checks.add_argument("--drop", action="store_true", help="check deaths and the frame 285 item drop in --live-loop")
live_checks.add_argument("--poll", action="store_true", help="check the first objective poll in --live-loop")
live_checks.add_argument("--detour", action="store_true", help="check the frame 153 route in --live-loop")
variants = parser.add_mutually_exclusive_group()
variants.add_argument("--queued-turn", action="store_true",
                      help="force a new queued route for a moving unit before frame 41")
variants.add_argument("--pursuit-radius", type=int, choices=(11, 12),
                      help="set unit 7's pursuit flag and type radius before frame 40")
variants.add_argument("--blocked", nargs="?", const="fast", choices=("fast","slow","direct","detour","successive","perimeter","exit","health","selected","enclosed","sealed","limit","moving","fixed","removed","surviving"),
                    help="trigger action 2 on frame 2 (health/selected) or block frame 7 (fast/slow), 40 (enclosed/sealed/limit/moving/fixed/removed/surviving), 41 (successive/perimeter/exit) or 154 (direct/detour)")
args = parser.parse_args()
live_probe = next((name for name in ("poll", "detour", "drop", "search", "retry", "contact") if getattr(args, name)), None)
if live_probe and (not args.live_loop or args.blocked or args.queued_turn or args.pursuit_radius or args.generate):
    parser.error("--poll, --drop, --search, --retry, --contact and --detour each require --live-loop without a variant or --generate")
if (args.blocked or args.queued_turn or args.pursuit_radius) and not args.live_loop:
    parser.error("--blocked, --queued-turn and --pursuit-radius require --live-loop")
if args.live_loop:
    args.world = True
if args.ai and args.generate:
    parser.error("--ai checks the ordered calls directly")
if args.panel or args.ai or args.tips_frames or args.world:
    args.tick = True
menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
startup = menu["loaded"]["startup"]
p, poke, emit, call = (menu[k] for k in ("probe", "poke", "emit", "call"))
level = p.app / "Data/SCENARIO/LEVELS.DAT"
archive = p.app / "Data/RES.001"
originals = {a: p.get(a, 5) for a in (0x4138b0, 0x414a54, 0x419880)}
if args.tick:
    originals[0x41468c] = p.get(0x41468c, 5)
query = args.tick and not args.panel and not args.ai
if query:
    cursor_code = {a: p.get(a, 5) for a in (0x413ab4, 0x413c40, 0x413e30)}
body, stubs = startup["prepare_original"](level, False, [], 1, 0)
modules = [level, archive]
if args.tick and not args.panel:
    modules.extend([p.app / "Data/RES.000", p.app / "Data/RES.004"])
os.environ["QEMU_MEMORY"] = str(64 + (sum(path.stat().st_size for path in modules) >> 20))
body += menu["bind_archive_module"](1, 1)
terrain = runpy.run_path(str(Path(__file__).with_name("check-terrain-reveal.py")))
screen = 0x380000
device = terrain["install_tile_decoder"](screen, variable_pitch=query)
if args.tick:
    terrain["install_mirror_blt"](screen)
    terrain["install_color_fill_blt"](screen)
p.put(terrain["SCREEN_PIXELS"], bytes(640 * 480))
stubs["GetKeyState"] = "xorl %eax,%eax\nret $4"
for a, v, n in [(0x4b6e84, 4, 4), (0x4b66e8, 0, 4), (0x4b342c, 1, 1), (0x4c29ec, 1116, 4),
              (0x4b25a4, 0x41fd58, 4), (0x4b2638, 1, 4), (0x4c2dad, 2, 1)]:
    body += poke(a, v, n)

# Compare the RNG state, aligned lookup and the following regions at 0x42000f.
regions = [(0x5424a4, 20), (0x5425a0, 20), (0x4b48c0, 4), (0x545190, 0x480),
           (0x545610, 0xb400), (0x556410, 0x480), (0x4d5b78, 0x4800), (0x4f1f28, 0x12000),
           (0x57a990, 0x4800), (startup["MINIMAP"], 0x3000),
           (0x4c2120, 16), (terrain["SCREEN_PIXELS"], 640 * 480)]
stop = "movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,0x388a00\n" + emit(0x388a00, 4)
stop += "movl 0x4c2b24,%esi\nmovl $65536,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
stop += "".join(emit(a, n) for a, n in regions) + "movl $1,%eax\noutl %eax,$0xf4\nhlt"

# Switch from startup logging to real clip and sprite routines at draw_view.
hook = 0x382000
code = "pushal\n" + poke(0x4c2b28, device, 4) + poke(0x542528, screen, 4)
code += poke(0x4c2124, 639, 4) + poke(0x4c212c, 479, 4)
for address, original in originals.items():
    code += startup["poke_bytes"](address, original)
prefix = p.assemble(code + "popal\n") + p.get(0x41913c, 5)
p.put(hook, prefix)
p.jump(hook + len(prefix), 0x419141)
p.jump(0x41913c, hook)
message = call(0x41fd58, 0x1402)
if args.tick:
    # Take the original missing-key path and let 0x4601c8 evaluate the loaded triggers.
    stubs["RegOpenKeyExA"] = "movl $2,%eax\nret $20"
    message += poke(0x4b2638, 0, 4)
    # Start with a clear back page and the same surface vtable as the terrain.
    back = screen + 0xc00
    pixels = menu["loaded"]["BACKBUFFER_PIXELS"]
    p.put(back, struct.pack("<3I", screen + 0x100, pixels, 640))
    p.put(pixels, bytes(640 * 480))
    message += poke(0x4c2b30, back, 4)
    if not args.panel:
        message += menu["bind_archive_module"](2, 0) + menu["bind_archive_module"](3, 4)
    message += poke(startup["SURFACE"] + 4, startup["MINIMAP"], 4)
    message += poke(startup["SURFACE"] + 8, startup["PITCH"], 4)
    # Canonicalize trigger pointers by condition ID and group heads by presence.
    stop = """
        movw $0xe9,%dx
        movl $0x5e0ae0,%ebx
    1:
        movl (%ebx),%edi
        movb $255,%al
        testl %edi,%edi
        jz 2f
        movb (%edi),%al
    2:
        outb %al,%dx
        addl $4,%ebx
        cmpl $0x5e0ba8,%ebx
        jne 1b
        movl $0x5044a0,%ebx
    3:
        movl 16(%ebx),%eax
        outl %eax,%dx
        movl 41(%ebx),%eax
        outl %eax,%dx
        cmpl $0,81(%ebx)
        setne %al
        outb %al,%dx
        addl $124,%ebx
        cmpl $0x5424a0,%ebx
        jne 3b
    """
    # Level 8 assigns x, y, 1 to each of these five things through 0x45e784.
    # Thing 102 in level 1 receives the final action after slots 0 and 25 fire.
    for thing in (73, 75, 7, 6, 72, 102):
        stop += f"movl {0x5044a0 + 124 * thing + 45},%ebx\n"
        for _ in range(3):
            stop += """
                testl %ebx,%ebx
                jz 4f
                movl (%ebx),%eax
                outl %eax,%dx
                movl 4(%ebx),%eax
                outl %eax,%dx
                movl 8(%ebx),%ebx
                jmp 5f
            4:
                movl $-1,%eax
                outl %eax,%dx
                outl %eax,%dx
            5:
            """
    # QEMU debugcon consumes a byte per port write.
    stop = stop.replace("outl %eax,%dx", "pushl %eax\nmovl %esp,%esi\nmovl $4,%ecx\nrep outsb\npopl %eax")
    regions = [(0, 50), (0, 2048 * 9), (0, 144)]
    for address, length in [(0x4b33ac, 12), (0x4c2de8, 0x1400), (0x4ba488, 1),
                            (0x556890, 2), (0x4b2648, 5), (0x542530, 4)]:
        regions.append((address, length))
        stop += emit(address, length)
    for i in range(8):
        stop += emit(0x580a80 + 0xbe31 + 0x7628 * i, 0x2400)
    regions.append((0, 8 * 0x2400))
    if args.tick:
        for address, length in [(0x4b33f4, 8), (0x4b264c, 1), (0x556980, 9), (0x4c2120, 16)]:
            regions.append((address, length))
            stop += emit(address, length)
    left, width, height = (518, 122, 131) if args.panel else (0, 640, 480)
    stop += emit(0x4b33d0, 1) + f"""
        movl ${pixels + left},%esi
        movl ${height},%ebx
        movw $0xe9,%dx
    6:
        movl ${width},%ecx
        rep outsb
        addl ${640 - width},%esi
        decl %ebx
        jnz 6b
    """
    regions.extend([(0x4b33d0, 1), (pixels, width * height)])
    stop += "movl $1,%eax\noutl %eax,$0xf4\nhlt"
if args.tick and not args.panel:
    # The panel and tips window both reseed the CRT. Capture the state at the stop point.
    stop = ("movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,0x388a00\n" +
            emit(0x388a00, 4) + emit(0x4b271c, 6) + emit(0x544016, 90) + stop)
    regions = [(0x388a00, 4), (0x4b271c, 6), (0x544016, 90)] + regions
boundary = 0x417280 if args.panel else 0x42000f
if args.ai:
    ai = runpy.run_path(str(Path(__file__).with_name("check-ai-ticks.py")))
    ai["install_trace"]()
    message += poke(ai["TRACE_COUNT"], 0, 4)
    boundary = 0x47e004
    stop = emit(ai["TRACE_COUNT"], 4) + emit(ai["TRACE"], 64 * ai["RECORD"].size)
    stop += "movl $1,%eax\noutl %eax,$0xf4\nhlt"
if query:
    # The briefing at 1116 leaves a 1178 deadline and an active cursor
    # on the front page. Keep the terrain object separate from both pages.
    for address, code in cursor_code.items():
        message += startup["poke_bytes"](address, code)
    front = screen + 0xe00
    flip_count = menu["loaded"]["FLIP_COUNT"]
    p.put(front, struct.pack("<3I", screen + 0x100, menu["loaded"]["PRESENTED_PIXELS"], 640))
    p.put(device + 0x68, struct.pack("<I", screen + 0xc80))
    p.put(screen + 0xc80, p.assemble("xorl %eax,%eax\nret $12"))
    p.put(screen + 0x12c, struct.pack("<I", screen + 0xd00))
    p.put(screen + 0xd00, p.assemble(f"""
        incl {flip_count}
        movl {back+4},%eax
        xchgl %eax,{front+4}
        movl %eax,{back+4}
        xorl %eax,%eax
        ret $12
    """))
    message += poke(0x4c2c04, front, 4) + poke(flip_count, 0, 4) + poke(0x4b2744, 1178, 4)
    for a, v in [(0x4c2130,0), (0x4c2134,639), (0x4c2138,0), (0x4c213c,479),
                 (0x4c2c25, (420 << 16) | 530), (0x4c2c31,0), (0x4c2d5c,0), (0x4c2d60,0)]:
        message += poke(a, v, 4)
    message += poke(0x4c2c24, 1, 1) + poke(0x4c2dae, 0, 1) + poke(0x4c2d55, 0, 2)
    # Redirect only the timer's call sites. The wrappers tail-call the original
    # functions, preserving their arguments, flags and return addresses.
    for site, wrapper in [(0x472862, 0x384000), (0x47426a, 0x384100), (0x4746c2, 0x384100)]:
        message += startup["poke_bytes"](site, b"\xe8" + struct.pack("<i", wrapper - site - 5))
    message += poke(0x388a40, 0, 4) + poke(0x388a44, 0, 4)
    p.put(0x384000, p.assemble("""
        pushfl
        pushl %ecx
        movl 0x388a40,%ecx
        incl 0x388a40
        cmpl $10000,%ecx
        jae 1f
        movw %ax,0x390000(,%ecx,4)
        movb %dl,0x390002(,%ecx,4)
        movb %bl,0x390003(,%ecx,4)
    1:  popl %ecx
        popfl
        pushl $0x471f48
        ret
    """))
    p.put(0x384100, p.assemble("""
        pushfl
        pushl %edi
        movl 0x388a44,%edi
        incl 0x388a44
        cmpl $64,%edi
        jae 1f
        shll $6,%edi
        movl %eax,0x39a000(%edi)
        movl %edx,0x39a004(%edi)
        movl %ebx,0x39a008(%edi)
        movl %ecx,0x39a00c(%edi)
    1:  popl %edi
        popfl
        pushl $0x443b78
        ret
    """))
    # Normalize waypoint addresses to node contents, head == tail and
    # successor presence after all 13 slots have returned.
    stop = """
        movl $0x39a000,%edi
        movl 0x388a44,%ecx
        cmpl $64,%ecx
        ja 3f
        testl %ecx,%ecx
        jz 3f
    1:  imull $124,(%edi),%eax
        movl 0x5044b0(%eax),%edx
        movl %edx,16(%edi)
        movl 0x5044b4(%eax),%edx
        movl %edx,20(%edi)
        movb 0x5044a9(%eax),%dl
        movb %dl,24(%edi)
        movb 0x5044c5(%eax),%dl
        movb %dl,25(%edi)
        movzwl 0x5044a2(%eax),%eax
        imull $120,%eax
        movw 0x4ea7b4(%eax),%dx
        movw %dx,26(%edi)
        movl 0x4ea7c3(%eax),%edx
        movl %edx,28(%edi)
        movl 0x4ea7f4(%eax),%edx
        movl %edx,32(%edi)
        movl 0x4ea7a4(%eax),%edx
        cmpl 0x4ea7a8(%eax),%edx
        sete 36(%edi)
        testl %edx,%edx
        setne 37(%edi)
        jz 2f
        movl (%edx),%eax
        movl %eax,38(%edi)
        movl 4(%edx),%eax
        movl %eax,42(%edi)
        cmpl $0,8(%edx)
        setne 46(%edi)
    2:  addl $64,%edi
        decl %ecx
        jnz 1b
    3:
    """ + emit(0x388a40, 8) + emit(0x390000, 40000) + emit(0x39a000, 4096) + emit(0x57a990, 0x4800) + stop
    stop = emit(flip_count, 4) + emit(0x4b2744, 4) + emit(0x5440dd, 1) + emit(0x4c2dae, 1) + emit(0x4c2d55, 2) + stop
else:
    p.jump(boundary, 0x383000)
p.put(0x383000, p.assemble(stop))

def replay_tips(run):
    # A pending frame reaches its first deadline without another world update.
    # Later timers are spaced by four clock quanta, with one Flip per timer.
    events = {1: (0x201, 160, 240), 2: (0x202, 160, 240),
              3: (0x201, 160, 200), 4: (0x202, 160, 200),
              5: (0x201, 160, 200), 6: (0x202, 160, 200)}
    fields = [(flip_count, 4), (0x388a00, 4), (0x4b2744, 4), (0x542530, 4),
              (0x4ba514, 16), (0x4b33ac, 12), (0x57a990, 0x4800)]
    capture = "movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,0x388a00\n"
    capture += "".join(emit(a, n) for a, n in fields)
    capture += f"movl {front+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\nret"
    p.put(0x384400, p.assemble(capture))
    for i in range(32):
        if i in events:
            msg, x, y = events[i]
            run += call(0x41fd58, msg, int(msg == 0x201), x | y << 16)
        run += poke(0x4c29ec, 1178 if i == 0 else 1160 + 80*i, 4)
        run += call(0x41fd58, 0x1401) + call(0x384400)
    data = p.run(run, stubs=stubs, modules=modules, timeout=180)
    stride = sum(n for _, n in fields) + 307200
    assert len(data) == stride * 32, len(data)
    rows = ["// Generated by checks/ww1/check-game-entry.py --tips-frames --generate"]
    for i in range(32):
        frame = data[i*stride:(i+1)*stride]
        flips, rng, deadline, world = struct.unpack_from("<4I", frame)
        assert flips == i+1 and world == 0, (i, flips, world)
        msg, x, y = events.get(i, (0, 0, 0))
        values = [msg, x | y << 16, rng, deadline, zlib.crc32(frame[16:44]),
                  zlib.crc32(frame[44:-307200]), zlib.crc32(frame[-307200:])]
        rows.append("    {" + ", ".join(map(hex, values)) + "},")
    output = "\n".join(rows) + "\n"
    if args.generate:
        args.generate.write_text(output)
    else:
        assert output == Path(__file__).resolve().parents[2].joinpath("source/ww1/core/tip_frame_refs.inc").read_text()
    print("PASS 32 level 1 tips frames")


if args.world:
    stubs.update({
        "RegCreateKeyExA": "movl 32(%esp),%eax\nmovl $1,(%eax)\nxorl %eax,%eax\nret $36",
        "RegSetValueExA": "xorl %eax,%eax\nret $24",
        "RegCloseKey": "xorl %eax,%eax\nret $4",
    })
    # 0x413ab4 releases the two old cursor backgrounds before CreateSurface.
    p.put(screen + 0x108, struct.pack("<I", screen + 0xd80))
    p.put(screen + 0xd80, p.assemble("movl 4(%esp),%eax\nmovl $0x49a486,%edx\ncall *%edx\nxorl %eax,%eax\nret $4"))
    # Sample a distinct clock on the pending-page path.
    stubs["timeGetTime"] = "movl 0x4c29ec,%eax\naddl 0x388a30,%eax\nret"
    world_regions = [(0x542530, 4), (0x4b2744, 4), (0x5440dd, 1), (0x4b2648, 5),
                     (0x5440e2, 4), (0x4c2db0, 16), (0x4b33ac, 12), (0x5425a0, 20),
                     (0x5424a4, 20), (0x4c4238, 72000), (0x4e77e8, 8192),
                     (0x4c2dc0, 40), (0x4da4f8, 54000), (0x545190, 0x480),
                     (0x556410, 0x480), (0x545610, 0xb400), (0x4f1f28, 0x12000),
                     (0x4b3c2c, 1), (0x4b9c1c, 2000)]
    world_regions += [(0x580a80 + k*0x7628 + 0x6c09, 0x480) for k in range(1,9)]
    world_regions += [(0x4c2c24, 17), (0x4c2d55, 25), (startup["MINIMAP"], 0x3000)]
    world_regions += [(0x4b3ae4, 4), (0x5425b8, 0x1a5e), (0x5440f0, 4),
                      (0x5568a0, 4), (0x5e1db0, 4), (0x388a10, 12)]
    # Compare the event flags and the per-thing animation byte without heap pointers.
    snapshot = emit(flip_count, 4) + emit(0x388a00, 4) + "".join(emit(a,n) for a,n in world_regions)
    snapshot += """
        movl $0x5044a0,%esi
        movw $0xe9,%dx
    1:
        addl $0x14,%esi
        movl $4,%ecx
        rep outsb
        movb 4(%esi),%al
        outb %al,%dx
        addl $100,%esi
        cmpl $0x5424a0,%esi
        jb 1b
    """
    world_regions.append((None, 2048 * 5))
    for surface in (front, back):
        snapshot += f"movl {surface+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
    # After the first drawing dispatch, capture on return from the unit
    # update, before the caller jumps to the sound check at 0x429891.
    p.put(0x4296fc, b"\xe8" + struct.pack("<i", 0x385000 - 0x429701))
    p.put(0x385000, p.assemble("""
        cmpl $0,0x388a34
        je 2f
        movl %eax,0x388a38
        movl %edx,0x388a3c
        movl %ebx,0x388a50
        cmpl $0,0x388a54
        jne 1f
        movl $0x384400,(%esp)
    1:
        pushl $0x4391e8
        ret
    2:
        pushfl
        cmpl $0,0x388a10
        jne 1f
        movl %eax,0x388a10
        movl %edx,0x388a14
        movl %ebx,0x388a18
    1:
        popfl
        pushl $0x4391e8
        ret
    """))
    p.put(0x4296ec, b"\xe8" + struct.pack("<i", 0x385080 - 0x4296f1))
    p.put(0x385080, p.assemble("""
        movl %eax,0x388a20
        movl %edx,0x388a24
        movl %ebx,0x388a28
        pushl $0x429248
        ret
    """))
    # Log the ordered kind, pointer and index triples at 0x429134. Replay
    # the five displaced bytes and resume before the first kind test.
    p.jump(0x429134, 0x385180)
    p.put(0x385180, p.assemble("""
        pushfl
        pushl %ecx
        movl 0x388a34,%ecx
        cmpl $2048,%ecx
        jae 1f
        imull $12,%ecx
        movl %eax,0x38b000(%ecx)
        movl %edx,0x38b004(%ecx)
        movl %ebx,0x38b008(%ecx)
    1:
        incl 0x388a34
        popl %ecx
        popfl
        pushl %esi
        pushl %edi
        pushl %ebp
        movl %eax,%ebp
        pushl $0x429139
        ret
    """))
    capture = """
        movl 0x61de10,%eax
        movl 12(%eax),%eax
        movl %eax,0x388a00
    """
    snapshot += emit(0x388a20, 12)
    for ptr in (0x388a10, 0x388a24, 0x388a38):
        snapshot += f"""
        movl {ptr},%esi
        movzwl 2(%esi),%ebx
        imull $120,%ebx
        movl $124,%ecx
        rep outsb
        leal 0x4ea7a0(%ebx),%esi
        movl $120,%ecx
        rep outsb
    """
    snapshot += emit(0x388a34, 12) + emit(0x388a50, 4) + emit(0x38b000, 2048 * 12)
    snapshot += emit(0x4c2de8, 0x1400) + """
        movl $0x5044a0,%esi
    1:
        movb 8(%esi),%al
        outb %al,%dx
        movb 0x4f(%esi),%al
        outb %al,%dx
        movb 0x50(%esi),%al
        outb %al,%dx
        addl $124,%esi
        cmpl $0x5424a0,%esi
        jb 1b
    """
    world_regions += [(front, 307200), (back, 307200), (0x388a20, 12)]
    world_regions += [(None, 124), (None, 120)] * 3
    world_regions += [(0x388a34, 16), (0x38b000, 2048 * 12), (0x4c2de8, 0x1400), (None, 2048 * 3)]
    snapshot += emit(0x57f1f0, 48) + emit(0x4b3413, 13)
    world_regions += [(0x57f1f0, 48), (0x4b3413, 13)]
    # Heap bases differ. Compare script slot, route endpoints and pointer
    # presence/aliasing separately, replacing the three addresses in the CRC.
    snapshot += """
        movl 0x388a38,%edi
        movzwl 2(%edi),%ebx
        imull $120,%ebx
        addl $0x4ea7a0,%ebx
    """
    for ptr in ("0x51(%edi)", "4(%ebx)", "8(%ebx)"):
        snapshot += f"""
            movl {ptr},%eax
            testl %eax,%eax
            jz 1f
            movl (%eax),%eax
        1:  pushl %eax
            movl %esp,%esi
            movl $4,%ecx
            movw $0xe9,%dx
            rep outsb
            popl %eax
        """
    world_regions.append((None, 12))
    # Record unit sound requests before viewport clipping. Replay the
    # register saves and xor at 0x47c264, then resume the original.
    p.jump(0x47c264, 0x385280)
    p.put(0x385280, p.assemble("""
        pushl %ecx
        pushl %esi
        pushl %edi
        movl 0x388a58,%ecx
        incl 0x388a58
        cmpl $256,%ecx
        jae 1f
        imull $12,%ecx
        movl %eax,0x392000(%ecx)
        movl %edx,0x392004(%ecx)
        movl %ebx,0x392008(%ecx)
    1:  xorl %ecx,%ecx
        pushl $0x47c269
        ret
    """))
    # Keep the earlier checkpoints and replay the displaced instructions
    # when continuing into sprite rendering and fog.
    for site, hook, stage, replay, resume in (
        (0x41a9b8, 0x385300, 1, "leal 0xb4(%esp),%eax", 0x41a9bf),
        (0x41aad3, 0x385340, 2, "cmpb $0,0x4b33d0", 0x41aada),
        (0x41aae1, 0x385380, 3, "pushl $0x41aae6", 0x419fe0),
        (0x41ac1a, 0x3853c0, 4, "cmpw $2,0x4b60ee", 0x41ac22),
    ):
        p.jump(site, hook)
        p.put(hook, p.assemble(f"""
            cmpl ${stage},0x388a54
            jne 1f
            pushl $0x384400
            ret
        1:  {replay}
            pushl ${resume}
            ret
        """))
    snapshot += emit(0x388a58,4) + emit(0x392000,3072) + emit(0x4ea7a0,255*120)
    world_regions += [(0x388a58,4), (0x392000,3072), (0x4ea7a0,255*120)]
    snapshot += emit(0x57a990, 0x4800) + """
        movl $0x5044a0,%ebx
    1:  leal 9(%ebx),%esi
        movl $1,%ecx
        rep outsb
        leal 16(%ebx),%esi
        movl $4,%ecx
        rep outsb
        leal 0x47(%ebx),%esi
        movl $4,%ecx
        rep outsb
        addl $124,%ebx
        cmpl $0x5424a0,%ebx
        jb 1b
    """
    snapshot += emit(0x4b33c0,1) + emit(0x4b272a,4)
    world_regions += [(0x57a990,0x4800), (None,2048*9), (0x4b33c0,1), (0x4b272a,4)]
    for address, size in ((0x4b265a,4), (0x4c2120,16), (0x4b25a8,2), (0x5440d9,1), (0x4b33f4,8)):
        snapshot += emit(address, size)
        world_regions.append((address, size))
    p.put(0x384400, p.assemble(capture + snapshot + "movl $1,%eax\noutl %eax,$0xf4\nhlt"))


rows = ["// Generated by checks/ww1/check-game-entry.py " + ("--tick " if args.tick else "") + "--generate"]
cases = [(side, None, 1136) for side in range(4)]
if args.tick and not args.panel and not args.ai:
    cases += [(0, hp, 1136) for hp in (21, 20, 19)] + [(0, None, 1216)]
if args.world:
    rows = ["// Generated by checks/ww1/check-game-entry.py --world --generate"]
    cases = cases[:4] + [(0, None, variant) for variant in ("pending", "panel", "command", "unit", "hidden",
                                                           "expiry", "frozen", "short", "house", "turn", "scale", "release",
                                                           "mirror", "ground", "rotate", "entities")]
    cases.append((1, None, "walker"))
    cases += [(0, None, variant) for variant in ("sprites", "fog", "mirror_fog", "markers", "present", "tile3", "tile4")]
if args.live_loop:
    cases = [(0, None, "present")]
# The direct handler probes above stop before returning to the briefing
# caller. Also capture the first timers after its mode write at 0x46bd0a.
if args.tick and not (args.ai or args.world or args.tips_frames or args.live_loop):
    cases.extend((side, None, "campaign") for side in range(4))
for side, hp, now in cases:
    setup = poke(0x544122, side, 1) + poke(0x4b342e, side, 1)
    if args.tick:
        strings = (p.app / "Data/RES.000").read_bytes()
        for i in range(2):
            name = menu["resource_string"](strings, 0x435 + side + 4*i)
            setup += startup["poke_bytes"](0x5440f8 + i*21, name + b"\0")
    run = body + setup + message
    if now == "campaign":
        now = 1136
        run += poke(0x4b6e84, 5, 4)
    if query:
        run += poke(0x4c2c2d, 0x800100b9 + side, 4) + poke(0x4c2c29, 0x30003 if side == 0 else 0x20002, 4)
        run += call(0x413ab4) + call(0x413e30, front, 1)
    if hp is not None:
        # Poison both frame buffers and all eight AI tables before crossing a counter boundary.
        run += poke(0x4ea7a0 + 37 * 120 + 16, hp, 2) + poke(0x61a1ec, 256, 4)
        run += poke(0x4b33ac, 1, 4) + poke(0x4b33b0, 5, 4) + poke(0x4b33b4, 9, 4)
        for a in [0x4c2de8, 0x4c37e8] + [0x580a80 + 0xbe31 + i * 0x7628 for i in range(8)]:
            run += poke(a, 0x12345678, 4)
    if hp == 19:
        run += poke(0x4b33d0, 1, 1)
        run += "movl $0x545190,%edi\nmovl $288,%ecx\nmovl $0x1db51db5,%eax\nrep stosl\n"
    if args.tick:
        run += poke(0x4c29ec, 1136 if args.world else now, 4)
        if hp in (19, 20):
            run += poke(0x4c2c25, (230 << 16) | (145 if hp == 19 else 374), 4)
        run += call(0x41fd58, 0x1401)
    if args.world:
        pending = now == "pending"
        # The extra 1198 message paints a second tips frame before release.
        run += poke(0x4c29ec,1178,4) + call(0x41fd58,0x1401)
        if pending:
            run += poke(0x4c29ec,1198,4) + call(0x41fd58,0x1401)
        point = (240 << 16) | 345
        run += poke(0x4c2c25, point, 4)
        run += call(0x41fd58,0x201,1,point) + call(0x41fd58,0x202,0,point)
        if pending:
            run += poke(0x4c29ec,1240,4) + call(0x41fd58,0x1401)
        if now == "panel":
            run += poke(0x4c2c25, (240 << 16) | 517, 4)
        if now == "command":
            run += poke(0x4b60ee, 3, 2)
        if now in ("unit", "hidden"):
            # Publish a one-pixel hit rectangle in the bank read after the toggle.
            run += poke(0x4c2c25, (240 << 16) | 300, 4) + poke(0x4b33b0, 1, 4)
            run += startup["poke_bytes"](0x4c2de8, struct.pack("<5H", 1, 240, 300, 240, 300))
            if now == "hidden":
                run += "movzwl 0x50451e,%eax\nimull $120,%eax\norb $1,0x4ea7c5(%eax)\n"
        if now in ("expiry", "frozen", "short", "house"):
            run += "".join(poke(a, 0x12345678, 4) for a in (0x5440f0, 0x5568a0, 0x5e1db0))
            run += poke(0x5044a0 + 281 * 124 + 0x1c, 4, 1)
            run += poke(0x5425c4, 1, 2)
        if now == "release":
            run += poke(0x5425cd, 1, 2) + poke(0x57f210, 2, 4)
        if now == "expiry":
            run += poke(0x5425c8, 11, 1) + poke(0x5425cd, 1, 2) + poke(0x5425d6, 0, 2)
        if now == "frozen":
            run += "orb $4,0x50452c\n"
        if now == "short":
            run += poke(0x4b2661, 1, 1)
        if now == "house":
            run += poke(0x5425c8, 5, 1)
        run += poke(0x388a54, {"entities":1, "sprites":2, "fog":3, "mirror_fog":3, "markers":4, "present":5}.get(now,0), 4)
        run += poke(0x388a58, 0, 4)
        run += "movl $0x392000,%edi\nxorl %eax,%eax\nmovl $768,%ecx\nrep stosl\n"
        run += poke(0x388a34, 0, 4)
        run += "movl $0x38b000,%edi\nxorl %eax,%eax\nmovl $6144,%ecx\nrep stosl\n"
        if now == "walker":
            run += poke(0x50451c, 5, 1) + poke(0x504524, 3, 1)
        if now == "rotate":
            run += poke(0x542530, 14, 4)
        if now in ("mirror", "mirror_fog"):
            run += poke(0x4ea7a0 + 120 + 0x14, 7, 1) + poke(0x50451c + 8, 5, 1)
        if now == "ground":
            # Different ground classes put these two cells in the same list bucket.
            for x, code in ((23, 12), (25, 1)):
                addr = 0x4f1f28 + 2 * (57 * 192 + x)
                run += f"andw $0x7ff,{addr}\norw ${code << 11},{addr}\n"
        run += poke(0x388a10, 0, 4) + poke(0x388a24, 0, 4)
        run += poke(0x388a30, 13 if pending else 0, 4)
        if now in ("tile3", "tile4"):
            # Link a tile behind the first on-map unit at (24,57).
            thing = 0x5044a0 + 124
            tile = 0x5044a0 + 2047 * 124
            run += poke(tile, 0x500 + int(now[-1]), 2)
            run += poke(thing+14, 2047, 2)
        if now in ("turn", "scale"):
            # The first level 1 unit is thing 281, unit record 3.
            unit = 0x4ea7a0 + 3 * 120
            thing = 0x5044a0 + 281 * 124
            run += poke(thing + 0x25, 7, 1) + poke(unit + 0x23, 0x800, 4)
            if now == "turn":
                run += "movl 0x61de10,%eax\nmovl $0,12(%eax)\n"
            else:
                run += poke(thing + 9, 3, 1) + poke(unit + 0x59, 8, 1) + poke(thing + 0x1b, 4, 1)
        if args.live_loop:
            live = runpy.run_path(str(Path(__file__).with_name("check-live-loop.py")))
            if live_probe:
                live["replay_" + live_probe](run, p, emit, call, poke, stubs, modules)
                raise SystemExit
            live["replay_live"](run, p, flip_count, front, back, startup, emit, call, poke,
                                stubs, modules, args.generate, args.blocked, args.pursuit_radius, args.queued_turn)
            raise SystemExit
        run += poke(0x4c29ec,1260 if pending else 1240,4) + call(0x41fd58,0x1401)
        if now == "present":
            run += call(0x384400)
        data = p.run(run, stubs=stubs, modules=modules, timeout=60)
        flips, seed = struct.unpack_from("<II", data)
        assert flips == 1 + int(pending or now == "present") and struct.unpack_from("<I", data, 8)[0] == (15 if now == "rotate" else 1)
        values = [seed]
        pos = 8
        for base, size in world_regions:
            record = bytearray(data[pos:pos+size])
            if len(values) == 45:
                script, = struct.unpack_from("<I", record, 0x51)
                struct.pack_into("<I", record, 0x51, bool(script))
            if len(values) == 46:
                head, tail = struct.unpack_from("<II", record, 4)
                struct.pack_into("<II", record, 4, bool(head), 0 if not tail else 1 if tail == head else 2)
            if base == 0x4ea7a0:
                for offset in range(4, size, 120):
                    head, tail = struct.unpack_from("<II", record, offset)
                    struct.pack_into("<II", record, offset, bool(head), 0 if not tail else 1 if tail == head else 2)
            values.append(zlib.crc32(record))
            pos += size
        assert pos == len(data), (pos,len(data),len(data)-pos)
        rows.append("    {" + ", ".join(map(hex, values)) + "},")
        continue
    if args.tips_frames:
        replay_tips(run)
        raise SystemExit
    if query:
        if now < 1178:
            run += emit(0x5440dd, 1) + emit(flip_count, 4) + emit(pixels, 640 * 480)
            run += poke(0x4c29ec, 1178, 4) + call(0x41fd58, 0x1401)
        run += "pushl $0x383000\nret\n"
    data = p.run(run, stubs=stubs, modules=modules, timeout=50)
    if args.ai:
        count, = struct.unpack_from("<I", data)
        assert count <= 64
        actual = list(ai["RECORD"].iter_unpack(data[4:4 + count * ai["RECORD"].size]))
        # The tips path leaves the world frame counter at zero.
        expected = [(0, 0x41bcda, 0, 0)]
        profile_two = ((4,), (4, 5), (2, 3), (2,))[side]
        for slot in range(13):
            profile = 1 if slot == 0 else 2 if slot in profile_two else 0
            expected += [(0, 0x41bcfb, slot, 0), (0, 0x4578b2, slot, profile)]
            if profile == 2:
                expected.extend((0, site, slot, 0) for site in (0x4775c3, 0x4775ca, 0x4775d1))
        expected.append((0, 0x41bd08, 0, 0))
        assert actual == expected, (side, actual)
        continue
    if query:
        if now < 1178:
            assert struct.unpack_from("<BI", data) == (1, 0), data[:5]
            pending = zlib.crc32(data[5:5+640*480])
            data = data[5+640*480:]
        else:
            pending = 0
        assert struct.unpack_from("<I", data)[0] == 1
        presented = zlib.crc32(data[4:12])
        data = data[12:]
        count, routes = struct.unpack_from("<II", data)
        assert count <= 10000 and 0 < routes <= 64
        scans = zlib.crc32(data[8:8 + count * 4])
        data = data[40008:]
        records = [data[i*64:i*64+47] for i in range(routes)]
        records = [r if r[37] else r[:38] + bytes(9) for r in records]
        route_crc = zlib.crc32(b"".join(records))
        maps_crc = zlib.crc32(data[4096:4096 + 0x4800])
        data = data[4096 + 0x4800:]
    assert len(data) == (0 if args.tick else 65540) + sum(n for _, n in regions), len(data)
    values = [] if args.tick else [struct.unpack_from("<I", data)[0]]
    pos = 0 if args.tick else 4
    for _, n in ([] if args.tick else [(0, 65536)]) + regions:
        values.append(zlib.crc32(data[pos:pos + n]))
        pos += n
    if args.panel:
        values = values[-6:]
    if query:
        values.extend((scans, route_crc, maps_crc, pending, presented))
    rows.append("    {" + ", ".join(map(hex, values)) + "},")
if args.ai:
    print("PASS four opening AI schedules through the route consumer call")
    raise SystemExit
output = "\n".join(rows) + "\n"
if args.panel:
    output = output.replace("--tick", "--panel")
if args.generate:
    args.generate.write_text(output)
else:
    name = "world_refs.inc" if args.world else "hud_refs.inc" if args.panel else "game_tick_refs.inc" if args.tick else "game_entry_refs.inc"
    assert output == Path(__file__).resolve().parents[2].joinpath("source/ww1/core", name).read_text()
print("PASS first world frames" if args.world else "PASS four upper HUD panels" if args.panel else "PASS four opening ticks and level 1 thresholds and alternate clock" if args.tick else "PASS four gameplay entries through terrain drawing")
