#!/usr/bin/env python3
"""Compare the 0x4563b8 campaign selection gates and a real level 4 house release."""
from pathlib import Path
import re
import runpy
import struct

loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
call, emit, poke = (loaded[name] for name in ("call", "emit", "poke"))
scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == 4)
cases = Path(__file__).resolve().parents[2] / "source/ww1/core/recruit_refs.inc"
player = 257 * 2
house_owner = 0x5044a0 + 124 * 163 + 24
result = 0x388fe0


def choose():
    # AX house slot, EDX race, EBX player index, plain RET. Read the
    # Watcom thread's RNG state after the call as well as the return.
    return call(0x49a7f0, 4) + call(0x4563b8, 16, 1, 2) + f"""
        movl %eax,{result}
        movl 0x61de10,%esi
        movl 12(%esi),%eax
        movl %eax,{result+4}
    """ + emit(result, 8)


def setup():
    return (poke(0x4b6596, 0xffffffff, 4) + poke(0x4b659a, 0, 2) +
            "".join(poke(0x4b659a + i * 10, 1, 1) for i in range(1, 14)))


def run(body):
    return loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                              after_click=setup() + body)


def thresholds():
    # Leave the list empty and change the house owner so the selected
    # subtype cannot be created and affect the next independent case.
    body = poke(0x4b26d0, 0, 2) + poke(house_owner, 0, 1)
    for i in range(8):
        body += poke(0x54418e + i * 257, 0, 4)
    rows = [list(map(int, re.findall(r"-?\d+", row))) for row in cases.read_text().splitlines()
            if row.lstrip().startswith("{")]
    for sub, funds, second, count, score, other, flag, amount, side, mission, rival, expected in rows:
        body += (poke(0x4b6594, sub, 2) + poke(0x544124 + player, funds, 4) +
                 poke(0x544128 + player, second, 4) + poke(0x544130 + player, count, 2) +
                 poke(0x544190 + player, score, 2) + poke(0x54418e + player, other, 2) +
                 poke(0x544139 + player, flag, 1) + poke(0x54415b + player, amount, 1) +
                 poke(0x4b342e, side, 1) + poke(0x4b66e8, mission, 4) + poke(0x54418e, rival, 2) + choose())
    data = run(body)
    for i, row in enumerate(rows):
        actual = struct.unpack_from("<II", data, 8 * i)
        if actual != (row[-1], 0x4a17ab46):
            raise SystemExit(f"FAIL original recruit case {i} {row} got {actual}")
    print(f"PASS original {len(rows)} campaign recruitment cases")


def release():
    thing = 0x5044a0 + 124 * 437
    unit = 0x4ea7a0 + 120 * 67
    data = run(poke(0x544190 + player, 9, 2) + poke(0x4b6594, 59, 2) + choose() +
               emit(thing, 28) + emit(unit, 42) + choose())
    if (struct.unpack_from("<II", data) != (1, 0x4a17ab46) or
            data[8:36] != bytes.fromhex("3b0243002e004e00000047000180a300000000000000000003000000") or
            data[36:78] != bytes.fromhex("b50100000000000000000000c000c0003700001902000000000000010808000000000000000000ff0000") or
            struct.unpack_from("<II", data, 78) != (0, 0x4a17ab46)):
        raise SystemExit(f"FAIL original recruit and duplicate {data[:86].hex()}")
    print("PASS original house 163 releases subtype 59 once and rejects the duplicate")


if __name__ == "__main__":
    thresholds()
    release()
