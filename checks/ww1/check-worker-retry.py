#!/usr/bin/env python3
"""Level 64, category 1 construction with a free, busy or absent cached worker."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (o[key] for key in ("loaded", "emit", "poke", "probe"))
patch = loaded["startup"]["poke_bytes"]
tick = loaded["timer_tick"]()
offset = 2 * 0x7628
cache = 0x587cf8 + offset + 81
assigned = 0x587b5f + offset
heads = (0x5441b5 + 257, 0x5441b1 + 257)
crc, output = loaded["install_crc"]()


def monitor():
    # Keep the original stack depth at the three plain-RET calls.
    code = ""
    for index, (pc, target) in enumerate(((0x4758cc, 0x47951c), (0x47590b, 0x47a0bc), (0x475920, 0x47951c))):
        stub, record = 0x388a00 + 128*index, 0x388f00 + 16*index
        code += patch(stub, probe.assemble(f"""
            mov %eax,{record}
            mov %edx,{record+4}
            pushl {cache}
            popl {record+8}
            movl ${stub+64},(%esp)
            push ${target}
            ret
        """))
        code += patch(stub+64, probe.assemble(f"""
            mov %eax,{record+12}
            push ${pc+5}
            ret
        """))
        code += poke(pc+1, (stub-pc-5) & 0xffffffff, 4)
    # 0x48a684 receives a cell on the stack in addition to the four registers.
    code += patch(0x388c00, probe.assemble("""
        mov %eax,0x388f30
        mov %edx,0x388f34
        mov %ebx,0x388f38
        mov %ecx,0x388f3c
        pushl 4(%esp)
        popl 0x388f40
        push $0x48a684
        ret
    """))
    return code + poke(0x475a0a, (0x388c00-0x475a0e) & 0xffffffff, 4)


ranges = [(assigned, 2), (cache, 81), (0x544124+257, 4), (0x544135+257, 1)]
links = []
for actor, slot in ((29, 7), (31, 9)):
    thing, unit = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
    ranges += [(thing, 28), (thing+71, 4), (unit, 4), (unit+12, 28), (unit+84, 5), (unit+97, 8)]
    links += [unit+4, unit+8]
sample = "".join(emit(at, n) for at, n in ranges)
for link in links:
    sample += f"cmpl $0,{link}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
for at, n in ((0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)):
    sample += f"mov $-1,%eax; mov ${at},%esi; mov ${n},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for _,n in ranges)+len(links)}sIII")
records = []
for case, (previous, busy, empty) in enumerate(((31, False, False), (31, True, False),
                                                (0, False, False), (31, True, True))):
    body, archive, level, _ = o["camera_setup"](64, (156, 132), 1)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += poke(0x58806e+offset, 2, 1) + poke(0x544124+257, 10000, 4) + poke(0x544135+257, 0, 1)
    body += monitor() + poke(cache, previous, 2)
    if busy:
        body += f"orb $2,{0x4ea7a0+120*9+38}\n"
    if empty:
        for head in heads:
            body += f"pushl {head}\n" + poke(head, 0, 2)
    body += "mov $2,%eax; mov $1,%edx; mov $0x474cb4,%esi; call *%esi\n"
    if empty:
        for head in reversed(heads):
            body += f"popl {head}\n"
    body += emit(0x388f00, 68) + sample + (tick+sample)*8
    raw = o["present"](body, archive, level=level)
    check, retry, second = struct.iter_unpack("<4I", raw[:48])
    command = struct.unpack_from("<5I", raw, 48)
    chosen = 0 if empty else 31 if not case else 29
    assert (check[0], check[2] & 65535, check[3]) == (previous, previous, int(not case))
    if case:
        assert (retry[0], retry[1], retry[2] & 65535, retry[3] & 65535) == (2, 1, 0, chosen)
    else:
        assert not any(retry)
    if chosen:
        assert (second[0], second[2] & 65535, second[3]) == (chosen, chosen, 1)
        assert command[:4] == (1, chosen, 12, 0)
    else:
        assert not any(second) and not any(command)
    assert len(raw) == 68 + row.size*9
    for timer, (state, rng, maps, frame) in enumerate(row.iter_unpack(raw[68:])):
        if timer == 0:
            assert struct.unpack_from("<HH", state) == (chosen, chosen)
        records.append(f"    {{{case}, {timer}, {chosen}, {command[4]}, 0x{zlib.crc32(state):08x}u, "
                       f"0x{rng:08x}u, 0x{maps:08x}u, 0x{frame if timer else 0:08x}u}},\n")
    print(f"case {case} cached {previous}, selected {chosen}, cell {command[4]}", flush=True)
text = "".join(records)
if args.generate:
    args.generate.write_text(text)
elif text != (here.parents[1] / "source/ww1/core/worker_retry_refs.inc").read_text():
    raise SystemExit("FAIL worker selection or follow-up frames differ")
print(f"PASS {len(records)} worker selection and movement samples")
