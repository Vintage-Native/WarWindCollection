#!/usr/bin/env python3
"""Check intro file order, AVI frame dispatch, skip input and the main-menu return."""
import argparse
from configparser import ConfigParser
import os
from pathlib import Path
import runpy
import struct
import zlib


menu = runpy.run_path(str(Path(__file__).with_name("check-menu.py")))
probe, poke, emit = (menu[name] for name in ("probe", "poke", "emit"))
loaded = menu["loaded"]
BASE = 0x38a000
OPENS, FILE_POS, FILE_END, EVENT_INDEX = (BASE + 4 * i for i in range(4))
FILE_CLOSES, CODEC_CLOSES = BASE + 0x10, BASE + 0x14
PATHS, CODECS, DECODES, EVENTS, VIDEO_PIXELS = (BASE + i for i in (0x20, 0x60, 0x80, 0xa0, 0xe0))
SKIP_FLAG = 0x4c2950
FOURCC = struct.Struct("<3I")
EVENT = struct.Struct("<4I")
STATE = struct.Struct("<4I2BI")
FRAME_WIDTH = 640
CAPTION_PIXELS = 0x3c0000
CAPTION_BYTES = FRAME_WIDTH * 80


def install_video_stubs(*, patterned=False):
    routines = {}

    def install(name, slot, assembly):
        address = BASE + slot
        probe.put(address, probe.assemble(assembly))
        routines[name] = f"push ${address}\nret"

    # Three archive modules precede the two installed AVI files. Record
    # the original pathname before binding the corresponding read window.
    install("CreateFileA", 0x200, f"""
        pushal
        movl {OPENS},%ecx
        cmpl $2,%ecx
        jae 2f
        movl {probe.MBI},%eax
        movl 24(%eax),%eax
        shll $4,%ecx
        movl 48(%eax,%ecx),%edx
        movl %edx,{FILE_POS}
        movl 52(%eax,%ecx),%edx
        movl %edx,{FILE_END}
        shll $1,%ecx
        leal {PATHS}(%ecx),%edi
        movl 36(%esp),%esi
        movl $32,%ecx
    1:  lodsb
        stosb
        testb %al,%al
        loopne 1b
        incl {OPENS}
        movl $0,{EVENT_INDEX}
        popal
        movl $0x100,%eax
        ret $28
    2:  movl $5,%eax
        outl %eax,$0xf4
        hlt
    """)
    install("ReadFile", 0x300, f"""
        pushal
        movl {FILE_POS},%esi
        movl {FILE_END},%eax
        subl %esi,%eax
        movl 44(%esp),%ecx
        cmpl %ecx,%eax
        cmovb %eax,%ecx
        movl 48(%esp),%edx
        movl %ecx,(%edx)
        movl 40(%esp),%edi
        addl %ecx,{FILE_POS}
        rep movsb
        popal
        movl $1,%eax
        ret $20
    """)
    install("GetMessageA", 0x400, f"""
        movl 4(%esp),%eax
        movl $0,(%eax)
        movl $0,12(%eax)
        movl $0x202,%edx
        cmpl $1,{OPENS}
        je 1f
        movl $0x101,%edx
    1:  movl $0,8(%eax)
        cmpl $1,{EVENT_INDEX}
        jne 2f
        decl %edx
        movl $1,8(%eax)
        cmpl $0x100,%edx
        jne 2f
        movl $27,8(%eax)
    2:  movl %edx,4(%eax)
        incl {EVENT_INDEX}
        movl $1,%eax
        ret $16
    """)
    # Record both the release and the press around the real window procedure.
    # The pixel samples are from the previously presented synthetic frame.
    edge_points = ((159, 120), (160, 120), (479, 359), (480, 359))
    samples = "\n".join(f"movb {y * FRAME_WIDTH + x}(%esi),%al\nmovb %al,{VIDEO_PIXELS + i}(%ecx)"
                        for i, (x, y) in enumerate(edge_points))
    install("DispatchMessageA", 0x500, f"""
        pushal
        movl 36(%esp),%esi
        movl {OPENS},%ecx
        decl %ecx
        movl {EVENT_INDEX},%edx
        decl %edx
        leal (%edx,%ecx,2),%ecx
        shll $4,%ecx
        leal {EVENTS}(%ecx),%edi
        movl 4(%esi),%eax
        movl %eax,(%edi)
        movl 0x4b25a4,%edx
        movl %edx,4(%edi)
        movl {SKIP_FLAG},%edx
        movl %edx,8(%edi)
        pushl 12(%esi)
        pushl 8(%esi)
        pushl %eax
        pushl (%esi)
        movl $0x414eec,%eax
        call *%eax
        movl {SKIP_FLAG},%eax
        movl %eax,12(%edi)
        movl {OPENS},%ecx
        decl %ecx
        shll $3,%ecx
        movl ${loaded['PRESENTED_PIXELS']},%esi
        {samples}
        cmpl $2,{OPENS}
        jne 1f
        addl ${400 * FRAME_WIDTH},%esi
        movl ${CAPTION_PIXELS},%edi
        movl ${CAPTION_BYTES},%ecx
        rep movsb
    1:
        popal
        xorl %eax,%eax
        ret $4
    """)
    # ICM_DECOMPRESSEX supplies the original source and output bitmaps.
    # Distinct scanlines expose orientation and reuse in the composition probe.
    fill = """
        movl (%ebx),%eax
        movl $240,%edx
    2:  movl $320,%ecx
        rep stosb
        incl %eax
        decl %edx
        jne 2b
    """ if patterned else "movb $36,%al\nrep stosb"
    install("ICSendMessage", 0x600, f"""
        pushal
        cmpl $0x403e,40(%esp)
        jne 1f
        movl {OPENS},%edx
        decl %edx
        shll $4,%edx
        leal {DECODES}(%edx),%ebx
        incl (%ebx)
        movl 44(%esp),%esi
        movl 28(%esi),%eax
        movl %eax,4(%ebx)
        movl 32(%esi),%eax
        movl %eax,8(%ebx)
        movl 12(%esi),%eax
        movzwl 14(%eax),%ecx
        movl %ecx,12(%ebx)
        movl 16(%esi),%edi
        movl 20(%eax),%ecx
        {fill}
    1:  popal
        xorl %eax,%eax
        ret $16
    """)
    install("ICOpen", 0x700, f"""
        movl {OPENS},%edx
        decl %edx
        shll $4,%edx
        movl 4(%esp),%eax
        movl %eax,{CODECS}(%edx)
        movl 8(%esp),%eax
        movl %eax,{CODECS + 4}(%edx)
        movl 12(%esp),%eax
        movl %eax,{CODECS + 8}(%edx)
        movl $0x100,%eax
        ret $12
    """)
    return {
        **menu["STUBS"], **routines,
        "GetFileAttributesA": "movl $0x20,%eax\nret $4",
        "CloseHandle": f"incl {FILE_CLOSES}\nmovl $1,%eax\nret $4",
        "ICClose": f"incl {CODEC_CLOSES}\nxorl %eax,%eax\nret $4",
        "TranslateMessage": "movl $1,%eax\nret $4",
        "Sleep": "addl $32,0x4c29ec\nret $4",
        "PeekMessageA": f"""
            xorl %eax,%eax
            cmpl $2,{EVENT_INDEX}
            jae 1f
            movl {OPENS},%edx
            decl %edx
            shll $4,%edx
            cmpl $0,{DECODES}(%edx)
            setne %al
        1:  ret $20
        """,
    }


def install_video_surfaces():
    startup = loaded["startup"]
    screen = loaded["FRAME_SCREEN"]
    not_lost, blt_fast = BASE + 0x780, BASE + 0x800
    probe.put(not_lost, probe.assemble("xorl %eax,%eax\nret $4"))
    probe.put(startup["VT_C"] + 0x60, struct.pack("<I", not_lost))
    probe.put(startup["OBJ_C"] + 4, struct.pack("<2I", loaded["PRESENTED_PIXELS"], FRAME_WIDTH))
    probe.put(screen + 0x100 + 0x1c, struct.pack("<I", blt_fast))
    # A null source rectangle in the AVI loop copies the whole front
    # surface for an empty video chunk. Other BltFast calls use the menu shim.
    probe.put(blt_fast, probe.assemble(f"""
        cmpl $0,20(%esp)
        je 1f
        pushl ${screen + 0x200}
        ret
    1:  pushal
        movl 36(%esp),%edi
        movl 48(%esp),%esi
        movl 4(%edi),%edi
        movl 4(%esi),%esi
        movl ${loaded['TERRAIN_SIZE']},%ecx
        rep movsb
        popal
        xorl %eax,%eax
        ret $24
    """))


CAPTURE = BASE + 0xa00
CAPTION = BASE + 0xb00
PROFILE = BASE + 0xd00
LAST_FRAME = BASE + 0xe00
CUE_LOG = BASE + 0x1000
OPENING_FRAMES = 1905
# The final token is exhausted on frame 1891. The original still
# dispatches caption 5 that frame after replacing the end bound.
CUES = ((20, 450), (540, 750), (880, 1090), (1150, 1320), (1350, 1480), (1510, 1891))


def caption_stubs(path, originals):
    profile = ConfigParser(interpolation=None)
    profile.read(path, encoding="latin1")
    value = profile["WWOPEN"]["CAPTION"].encode("ascii")
    if len(value) >= 512:
        raise SystemExit("FAIL opening caption exceeds profile buffer")
    probe.put(CAPTION, value + b"\0")
    # Log the actual section and key. Supply the installed WWOPEN value
    # and the caller's default for the missing LOGOS section.
    probe.put(PROFILE, probe.assemble(f"""
        pushal
        movl {OPENS},%eax
        decl %eax
        shll $5,%eax
        leal {CAPTURE}(%eax),%edi
        movl 36(%esp),%esi
        movl $16,%ecx
        rep movsb
        movl 40(%esp),%esi
        movl $16,%ecx
        rep movsb
        movl 44(%esp),%esi
        cmpl $2,{OPENS}
        jne 1f
        movl ${CAPTION},%esi
    1:  movl 48(%esp),%edi
        movl 52(%esp),%ecx
    2:  lodsb
        stosb
        testb %al,%al
        loopne 2b
        subl 48(%esp),%edi
        decl %edi
        movl %edi,28(%esp)
        popal
        ret $24
    """))
    # Both path arguments already contain the relative resource name.
    resolve = f"""
        incl {BASE + 0x94c}
        pushl %esi
        pushl %edi
        movl 12(%esp),%esi
        movl 20(%esp),%edi
        movl %edi,%edx
    1:  lodsb
        stosb
        cmpb $92,%al
        jne 2f
        movl %edi,%edx
    2:  testb %al,%al
        jne 1b
        movl 24(%esp),%ecx
        testl %ecx,%ecx
        je 3f
        movl %edx,(%ecx)
    3:  subl 20(%esp),%edi
        leal -1(%edi),%eax
        popl %edi
        popl %esi
        ret $16
    """
    dispatch = f"""
        cmpl ${OPENING_FRAMES},%eax
        jae 2f
        movl %edx,{CUE_LOG}(,%eax,4)
        incl {CUE_LOG}(,%eax,4)
        cmpl $0,{LAST_FRAME + 4}
        jne 1f
        movl %eax,{LAST_FRAME + 8}
    1:  incl {LAST_FRAME + 4}
        movl %edx,{LAST_FRAME + 12}
    2:
    """
    # The two original instructions load the caption message and
    # current frame respectively. Replay them after each observation.
    for source, target, size, watch in (
        (0x412bab, BASE + 0xe40, 5, dispatch),
        (0x412bb8, BASE + 0xe80, 7, f"pushl %eax\nmovl 0x3e0(%esp),%eax\nmovl %eax,{LAST_FRAME}\npopl %eax"),
    ):
        originals[source] = probe.get(source, size)
        probe.put(target, probe.assemble(watch) + originals[source] +
                  probe.assemble(f"pushl ${source + size}\nret"))
        probe.jump(source, target)
    return {"GetFullPathNameA": resolve, "GetPrivateProfileStringA": f"push ${PROFILE}\nret"}


def check_intro(*, startup, captions=False, complete=False):
    originals = {}
    archives = (0, 1, 4)
    files = probe.app / "Data"
    names = (b"LOGOS.AVI", b"WWOPEN.AVI")
    modules = tuple(files / f"RES.{archive:03d}" for archive in archives)
    modules += tuple(files / "VIDS" / "OPEN" / name.decode("ascii") for name in names)
    memory_mb = (sum(module.stat().st_size for module in modules) >> 20) + 64
    os.environ["QEMU_MEMORY"] = str(max(memory_mb, int(os.environ.get("QEMU_MEMORY", "32"))))
    body = menu["prepare_display"](archives) if startup else menu["boot_menu"](archives)
    install_video_surfaces()
    # Long video runs exceed the startup fixture’s screen-call log.
    # This probe captures presentation directly at Flip.
    probe.put(loaded["startup"]["LOGGER"], b"\xc3")
    stubs = install_video_stubs()
    body += poke(0x4c2bf0, FRAME_WIDTH, 4) + poke(0x4c2bec, 480, 4) + poke(0x4c2bfc, 8, 4)
    body += poke(0x4b76ba, 0, 1) + poke(0x4b76b8, 0, 1)
    if startup:
        # Simulate a successful display request with the existing surfaces.
        # With no sound device, startup forces captions on.
        display = BASE + 0x900
        requests = BASE + 0x940
        probe.put(display, probe.assemble(f"""
            movl %eax,{requests}
            movl %edx,{requests + 4}
            movl %ebx,{requests + 8}
            movl $1,%eax
            ret
        """))
        probe.jump(0x414214, display)
        objectives = runpy.run_path(str(Path(__file__).with_name("check-objectives.py")))
        stubs.update(objectives["registry_stubs"]())
        stubs["RegQueryValueExA"] = "movl $2,%eax\nret $24"
        stubs["GetFullPathNameA"] = f"incl {requests + 12}\nxorl %eax,%eax\nret $16"
        if captions:
            stubs.update(caption_stubs(files / "VIDS.CAP", originals))
            stubs["PeekMessageA"] = f"""
                cmpl $2,{OPENS}
                jne 2f
                cmpl ${OPENING_FRAMES if complete else 20},{LAST_FRAME}
                jae 2f
                xorl %eax,%eax
                ret $20
            2:  """ + stubs["PeekMessageA"]
        body += poke(0x4c2a08, 1, 4) + poke(0x4b2728, 1, 1)
        body += menu["call"](0x4682e0, 0x1402)
        body += emit(requests, 16) + emit(0x4b76b8, 1) + emit(objectives["REGISTRY"], 20)
        if captions:
            body += emit(CAPTURE, 64) + emit(LAST_FRAME, 16)
        if complete:
            body += emit(CUE_LOG, OPENING_FRAMES * 4)
        flips = 34 if captions else 14
        if complete:
            flips = 1916
        menu_crc = 0x561c0f7e
    else:
        button = (320, 80)
        body += "".join(menu["pointer"](event, button) for event in (0x200, 0x201, 0x202))
        flips, menu_crc = 16, 0xcdd5658d
    snapshot = (emit(0x4b25a4, 4) + emit(0x4b6e84, 8) + emit(SKIP_FLAG, 4) +
                emit(0x4c2c24, 1) + emit(0x4c2d57, 1) + emit(loaded["FLIP_COUNT"], 4))
    frame = emit(loaded["PRESENTED_PIXELS"], loaded["TERRAIN_SIZE"]) + emit(menu["PALETTE"], 1024)
    trace_length = VIDEO_PIXELS - BASE + 16
    body += emit(BASE, trace_length) + snapshot + frame + menu["tick"](menu["MAIN"], 200) + snapshot + frame
    if captions and not complete:
        body += emit(CAPTION_PIXELS, CAPTION_BYTES)
    try:
        data = probe.run(body, stubs=stubs, modules=modules, timeout=40)
    finally:
        for address, code in originals.items():
            probe.put(address, code)
    if startup:
        layout = struct.Struct("<4IB5I")
        observed = layout.unpack_from(data)
        expected = (640, 480, 8, 4 if captions else 2, 1, 0, 1, 0, 0x4b1334, 1)
        if observed != expected:
            raise SystemExit(f"FAIL startup display and subtitle fallback: {observed}, expected {expected}")
        data = data[layout.size:]
    if captions:
        keys = tuple(data[i:i + 16].partition(b"\0")[0] for i in range(0, 64, 16))
        if keys != (b"LOGOS", b"CAPTION", b"WWOPEN", b"CAPTION"):
            raise SystemExit(f"FAIL caption profile requests {keys!r}")
        dispatch = EVENT.unpack_from(data, 64)
        if complete:
            log = struct.unpack_from(f"<{OPENING_FRAMES}I", data, 80)
            expected = [0] * OPENING_FRAMES
            for cue, (first, last) in enumerate(CUES, 1):
                expected[first:last + 1] = [cue] * (last - first + 1)
            for frame, (actual, wanted) in enumerate(zip(log, expected, strict=True)):
                if actual != wanted:
                    raise SystemExit(f"FAIL opening frame {frame}: caption ID plus one {actual}, expected {wanted}")
            count = sum(last - first + 1 for first, last in CUES)
            if dispatch != (OPENING_FRAMES - 1, count, 20, 5):
                raise SystemExit(f"FAIL complete opening caption dispatch {dispatch}")
            data = data[80 + OPENING_FRAMES * 4:]
        else:
            if dispatch != (22, 3, 20, 0):
                raise SystemExit(f"FAIL caption last frame, count, first frame and ID: {dispatch}")
            if zlib.crc32(data[-CAPTION_BYTES:]) != 0xe86cd4bc:
                raise SystemExit("FAIL opening caption pixels at Escape")
            data = data[80:-CAPTION_BYTES]
    trace, frames = data[:trace_length], data[trace_length:]

    def values(layout, location):
        return layout.unpack_from(trace, location - BASE)

    for label, address in (("file opens", OPENS), ("file closes", FILE_CLOSES), ("codec closes", CODEC_CLOSES)):
        if values(struct.Struct("<I"), address) != (2,):
            raise SystemExit(f"FAIL intro {label}")
    for index, name in enumerate(names):
        at = PATHS - BASE + 32 * index
        requested = trace[at:at + 32].split(b"\0", 1)[0]
        if requested != b"VIDS\\OPEN\\" + name:
            raise SystemExit(f"FAIL intro movie {index}: unexpected request {requested!r}")
        if values(FOURCC, CODECS + 16 * index) != (0x63646976, 0x64697663, 2):
            raise SystemExit(f"FAIL {name!r} codec request")
        opening_decodes = 23 if captions else 3
        if complete:
            opening_decodes = OPENING_FRAMES - 7  # Seven empty video chunks.
        wanted = ((1, opening_decodes)[index], 320, 240, 8)
        actual = values(EVENT, DECODES + 16 * index)
        if actual != wanted:
            raise SystemExit(f"FAIL {name!r} decoder frames and dimensions: {actual!r}, expected {wanted!r}")
        if complete and index == 1:
            if any(trace[EVENTS - BASE + 32:EVENTS - BASE + 64]):
                raise SystemExit("FAIL unexpected input during uninterrupted opening")
            continue
        released, pressed = ((0x202, 0x201), (0x101, 0x100))[index]
        for phase, event, skip in ((0, released, 0), (1, pressed, 1)):
            expected = (event, menu["CINEMATIC"], 0, skip)
            actual = values(EVENT, EVENTS + (2 * index + phase) * EVENT.size)
            if actual != expected:
                raise SystemExit(f"FAIL {name!r} window message {event:#x}: {actual!r}, expected {expected!r}")
        at = VIDEO_PIXELS - BASE + 8 * index
        if trace[at:at + 4] != bytes((0, 36, 36, 0)):
            raise SystemExit(f"FAIL {name!r} centered AVI frame samples")
    offset = 0
    for count, pixels in ((flips, menu["BLACK_FRAME_CRC"]), (flips + 1, menu_crc)):
        expected = (menu["MAIN"], 1, 0, int(not complete), 1, 0, count)
        actual = STATE.unpack_from(frames, offset)
        if actual != expected:
            raise SystemExit(f"FAIL intro return state {actual!r}, expected {expected!r}")
        checksums, offset = menu["frame_checksums"](frames, offset + STATE.size)
        if checksums != (pixels, menu["MENU_PALETTE_CRC"]):
            raise SystemExit(f"FAIL intro return frame and palette {checksums!r}")
    if offset != len(frames):
        raise SystemExit(f"FAIL intro capture length {len(frames)}, parsed {offset}")
    if complete:
        print("PASS original uninterrupted WWOPEN, all six caption intervals and natural menu return")
        return
    route = "startup" if startup else "menu replay"
    if captions:
        route += " with opening caption"
    print(f"PASS original {route} LOGOS and WWOPEN order, AVI presentation, mouse and keyboard skip, and menu return")


def main():
    mutations = {
        "caption-exhaustion": (0x412b39, b"\x51", b"\x7e"),
        "caption-end": (0x412ba2, b"\x7f", b"\x7d"),
        "caption-start": (0x412b99, b"\x7c", b"\x7e"),
        "startup-subtitles": (0x46853c, b"\x01", b"\x00"),
        "order": (0x478786, bytes.fromhex("1c174b00"), bytes.fromhex("30174b00")),
        "skip": (0x411c5a, b"\x01", b"\x02"),
    }
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mutate", choices=mutations)
    args = parser.parse_args()
    if args.mutate:
        address, original, replacement = mutations[args.mutate]
        assert probe.get(address, len(original)) == original
        probe.put(address, replacement)
    check_intro(startup=False)
    check_intro(startup=True)
    check_intro(startup=True, captions=True)
    check_intro(startup=True, captions=True, complete=True)


if __name__ == "__main__":
    main()
