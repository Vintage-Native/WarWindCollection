#!/usr/bin/env python3
"""Generate heal_command.inc for level 7 selection, class 4 house and T."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit = overlay["loaded"], overlay["emit"]
setup, archive, level, front = overlay["camera_setup"](7, (156, 132), 0)
tick, mouse = loaded["timer_tick"](), loaded["click_message"]
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n" + tick


def capture(second, extra=(), *, live_front=False):
    ranges = [(0x4b2640, 2), (0x4b60ec, 16), (0x4b6156, 2), (0x4b6168, 12), (0x4b264c, 1)]
    for actor, slot in [(9, 20), second]:
        t, u = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
        ranges.extend([(t, 49), (t+67, 8), (u, 4), (u+12, 108)])
    ranges += [(0x4b274c, 2), (0x4b271c, 12), (0x544016, 90), (0x544124, 4),
               (0x4b3ae4, 4), (0x5425c1, 9*16)]
    ranges.extend(extra)
    sample = "".join(emit(a, n) for a, n in ranges)
    for slot in (20, second[1]):
        for offset in (4, 8):
            sample += f"cmpl $0,{0x4ea7a0+120*slot+offset}; setne %al; mov $0xe9,%dx; out %al,%dx\n"
    sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    crc, output = loaded["install_crc"]()
    for addr, size in [(0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)]:
        # A pointer message can change the visible page between flips.
        source = str(front) if live_front and addr == loaded["PRESENTED_PIXELS"] else f"${addr}"
        sample += f"mov $-1,%eax;mov {source},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    row = struct.Struct(f"<{sum(n for _, n in ranges)+4}sIII")
    return sample, row


def click(x, y):
    point = x | (y << 16)
    return mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point)


def move(actor, x, y):
    t = 0x5044a0 + actor*124
    return f"""
        mov ${actor},%eax
        movzbl {t+4},%edx
        movzbl {t+6},%ebx
        mov $0x4253ec,%esi
        call *%esi
        mov ${actor},%eax
        mov ${x},%edx
        mov ${y},%ebx
        movw %dx,{t+4}
        movw %bx,{t+6}
        mov $0x425210,%esi
        call *%esi
    """


if __name__ == "__main__":
    sample, row = capture((10, 21))
    for case in range(5):
        group = case in (1, 2)
        body = setup
        for timer in range(2, 54):
            if timer == 4 and group:
                start, end = 255 | (110 << 16), 340 | (143 << 16)
                body += mouse(0x200, 0, start) + mouse(0x201, 1, start)
                body += mouse(0x200, 1, end) + mouse(0x202, 0, end)
            elif timer == 4:
                body += click(276, 132)
            if timer == 5:
                # Move selected units into the existing house using 0x4253ec and 0x425210.
                if case != 3:
                    body += move(9, 169, 77)
                if case != 4:
                    body += overlay["poke"](0x4ea7a0+120*20+16, 47, 2)
                if group:
                    body += move(10, 170, 77)
                    if case == 1:
                        body += overlay["poke"](0x4ea7a0+120*21+16, 49, 2)
                body += mouse(0x100, ord("T"), 1) + sample
            body += tick + sample
        data = overlay["present"](body, archive, level=level)
        assert len(data) == row.size * 53
        for index, (state, rng, maps, pixels) in enumerate(row.iter_unpack(data)):
            if index == 3:
                accepted = case in (0, 1)
                assert struct.unpack_from("<H", state)[0] == (0 if accepted else 9)
                assert state[103] == (95 if accepted else 0)
                assert state[272] == (95 if case == 1 else 0)
                count = struct.unpack_from("<I", state, 479)[0]
                events = [struct.unpack_from("<HxHxxB", state, 483 + 9*i) for i in range(count)]
                patients = [9, 10] if case == 1 else [9] if accepted else []
                assert [(who, delay) for who, delay, kind in events if kind == 19] == [(who, 16) for who in patients]
            if index >= 3:
                payments = (index-3)//16 if case in (0, 1) else 0
                assert state[98] == (50 if case == 4 else 47 + payments)
                assert struct.unpack_from("<I", state, 475)[0] == 13000 - 2*(payments + int(case == 1 and payments > 0))
            print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{maps:08x}, 0x{pixels:08x}}},")
