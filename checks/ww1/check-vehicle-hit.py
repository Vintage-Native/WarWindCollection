#!/usr/bin/env python3
"""Run `python3 -I checks/ww1/check-vehicle-hit.py > source/ww1/core/vehicle_hit_refs.inc`."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
probe, poke, loaded, menu, emit = (overlay[k] for k in ("probe", "poke", "loaded", "menu", "emit"))
archive = probe.app / "Data" / "RES.000"
opening = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu)
opening += menu["bind_archive_module"](2, 0)
opening += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + menu["pointer"](0x200, (260, 252))
tick = loaded["timer_tick"]()


def click(x, y):
    mouse = loaded["click_message"]
    point = x | (y << 16)
    return mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point)


# Match the selection and passenger state in vehicle_clicks.
fields = [
    (0x4b2640, 2), (0x4b274c, 2), (0x4b2659, 5), (0x4b33b8, 4), (0x5424b8, 4),
    (0x50451c, 124), (0x4ea818, 4), (0x4ea824, 108), (0x4e9828, 40),
    (0x5044a0 + 124 * 671, 124), (0x544199, 8), (0x5440e2, 4), (0x544124, 4),
]
fields += [(0x4b26d0, 2), (0x542530, 4), (0x544190, 2), (0x4b264c, 1)]
fields += [(0x4f1f28 + 2 * (192 * line + 25), 18) for line in range(52, 60)]
size = sum(n for _, n in fields)
sample = "".join(emit(a, n) for a, n in fields)
# Record the sound requested specifically by 0x45a956.
probe.put(0x38d500, probe.assemble("""
    pushfl
    cmpl $0x45a95b,4(%esp)
    jne 1f
    mov %ebx,0x38d480
1:  popfl
""") + probe.get(0x47c264, 5) + probe.assemble("push $0x47c269;ret"))
probe.jump(0x47c264, 0x38d500)
sample += emit(0x38d480, 4)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for a, n in ((0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)):
    sample += f"mov $-1,%eax;mov ${a},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
row = struct.Struct(f"<{size}s4I")
car_at = sum(n for _, n in fields[:8])
thing_at = car_at + 40

for case, subtype in enumerate((0, 3, 4, 5, 3, 1, 2)):
    rider = case == 4
    body = opening + (poke(0x544124, 100, 4) if rider else "") + tick * 2
    body += (f"push $10588; mov $1,%eax; mov ${subtype},%edx;"
             "mov $101,%ebx; xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
    if rider:
        body += click(276, 264)
    body += tick * 2 + click(396, 192)
    if rider:
        body += tick * 24 + click(396, 192)
    body += tick + poke(0x38d480, 0, 4) + sample
    # 0x45aa4c takes AX attacker, DX target, BX signed damage, CL zero, plain RET.
    body += loaded["call"](0x45aa4c, 4 if rider else 1, 671, 0xfc18, 0)
    body += sample + "mov $20,%eax\n7: push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 7b\n"
    data = overlay["present"](body, archive)
    assert len(data) == row.size * 22
    for index, (state, sound, rng, maps, pixels) in enumerate(row.iter_unpack(data)):
        t, c = state[thing_at:thing_at + 40], state[car_at:car_at + 40]
        assert struct.unpack_from("<HH", state) == ((671, 671) if index == 0 else (0, 0))
        assert sound == (0 if index == 0 else 0x800200b4 + (3 if subtype == 5 else subtype))
        assert c[21] == (index == 0)
        if index == 0:
            assert t[0] == subtype and t[1] == 3
            assert t[24] == c[12] == int(rider)
        elif subtype != 5:
            assert t[8] == (9 if subtype == 3 else 20)
            assert t[24] == c[12] == 0
        elif index in (1, 6, 7, 16):
            assert (t[1], t[8], c[20]) == {
                1: (3, 0, 2), 6: (3, 1, 2), 7: (3, 1, 3), 16: (0, 0, 0)
            }[index]
        print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{sound:08x}, "
              f"0x{rng:08x}, 0x{maps:08x}, 0x{pixels:08x}}},")
