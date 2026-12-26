#!/usr/bin/env python3
"""Emit build_limit_refs.inc for all 11 action masks from 0x4508dc."""
from pathlib import Path
import runpy
import struct

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
p, emit = 0x5440f8, o["emit"]
prices = [0x4b62a6, 0x4b62b0, 0x4b62ba, 0x4b62ce, 0x4b62c4, 0x4b480c,
          0x4b4828, 0x4b4844, 0x4b629c, 0x4b62e2, 0x4b62d8]

def original(body):
    return o["loaded"]["original"](0, scenario=o["scenario"], ground_click=False, after_click=body)

costs = struct.unpack_from("<44H", original("".join(emit(addr, 8) for addr in prices)))
cases = []
for race in range(4):
    builder = 14 + 10 * race
    for sub in (builder, builder - 1, 57):
        for funds, tech, flags, count, limit in (
                (0, 0, 0, 0, 0), (10000, 0xffffffff, 0x10101, 1, 5),
                (10000, 0, 0x10101, 2, 5), (10000, 0xffffffff, 0, 1, 3)):
            cases.append((race, sub, funds, tech, flags, count, limit))
    for bit in (2, 3, 4, 5, 6, 15, 17):
        cases.append((race, builder, 10000, 1 << bit, 0x10101, 0, 2))
    for flag in (1, 256, 65536):
        cases.append((race, builder, 10000, 0xffffffff, flag, 0, 2))
    for funds in sorted({n for cost in costs[race::4] for n in (cost - 1, cost) if n >= 0}):
        cases.append((race, builder, funds, 0xffffffff, 0x10101, 0, 2))
body = "call 1f\n" + "".join(".long " + ",".join(map(str, case)) + "\n" for case in cases)
body += f"""
1: pop %esi
   mov ${len(cases)},%edi
2: mov (%esi),%eax
   mov %al,{p+42}
   mov 8(%esi),%eax
   mov %eax,{p+44}
   mov 12(%esi),%eax
   mov %eax,{p+144}
   mov 16(%esi),%eax
   mov %eax,{p+63}
   mov 20(%esi),%eax
   mov %al,{p+67}
   mov 24(%esi),%eax
   mov %al,{p+106}
   mov $6,%ecx
3: mov $1,%eax
   mov %ecx,%edx
   mov 4(%esi),%ebx
   mov $0x4508dc,%ebp
   call *%ebp
   mov %eax,0x388600
   push %ecx
   push %esi
   {emit(0x388600, 4)}
   pop %esi
   pop %ecx
   inc %ecx
   cmp $17,%ecx
   jne 3b
   add $28,%esi
   dec %edi
   jnz 2b
"""
raw = original("push %ebp\n" + body + "pop %ebp\n")
for case, masks in zip(cases, struct.iter_unpack("<11I", raw[:44 * len(cases)]), strict=True):
    print("    {" + ", ".join(map(str, case)) + ", {" + ", ".join(map(hex, masks)) + "}},")
