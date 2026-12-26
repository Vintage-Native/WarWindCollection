#!/usr/bin/env python3
"""WinMain through Built In Scenarios, 164 world frames and the Level 55 result screens."""
import argparse
from pathlib import Path
import runpy
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
app = runpy.run_path(str(here / "check-application.py"))
probe, emit, poke, menu = (app["probe"], app["emit"], app["poke"], app["f"]["menu"])
imports = app["install"](True)
imports["timeGetTime"] = "mov 0x4c29ec,%eax;ret"
code = app["code"]
front, back = app["front"], app["back"]
crc, output = app["f"]["loaded"]["install_crc"]()
opening = menu["tick"](menu["GAMEPLAY"], 266)
opening += "".join(menu["pointer"](msg, (345, 240)) for msg in (0x200, 0x201, 0x202))

# At 0x41a73d and 0x41a769 AX is the seat. Preserve the original
# stack depth and return address at 0x459d48 (EAX result, plain RET).
pc, log, walk = 0x38c300, 0x38c400, 0x38c420
probe.put(pc, probe.assemble(f"""
    pushfl
    push %edx
    mov {log},%edx
    cmp $9,%edx
    jae 1f
    mov %al,{log+4}(%edx)
    incl {log}
1:  pop %edx
    popfl
    push $0x459d48
    ret
"""))
for call in (0x41a73d, 0x41a769):
    probe.put(call + 1, struct.pack("<i", pc - call - 5))

# Level 52. Record the state of 1135 on entry to the walk routine,
# including the hit on timer 106. Replay the original five pushes.
t, u = 0x5044a0 + 124 * 1135, 0x4ea7a0 + 120 * 222
probe.put(0x38c700, probe.assemble(f"""
    cmpw $1135,%dx
    jne 1f
    push %ecx
    mov {u+21},%cl
    mov %cl,{walk}
    pop %ecx
1:  push %ebx
    push %ecx
    push %esi
    push %edi
    push %ebp
    push $0x437b81
    ret
"""))
probe.jump(0x437b7c, 0x38c700)
fields = ((0x542530, 4), (0x4b2744, 4), (0x4b2648, 5), (0x4b66e8, 8),
          (0x4b274e, 6), (0x4b26ca, 2), (0x4b2667, 1), (0x4b266f, 1), (0x5440dd, 1),
          (0x5440e2, 4), (0x4b3ae4, 4), (0x4b33ac, 12), (0x5425a8, 4),
          (0x4c2de8, 0x1400), (0x4f1f28, 0x12000), (0x545190, 0x480),
          (0x556410, 0x480), (0x545610, 0xb400), (0x57a990, 0x4800),
          (0x4b25a4, 4), (0x4b6e84, 8), (0x4b2638, 4), (0x4c2c2d, 4), (0x4c2d57, 1))
unit_fields = ((t, 10), (t + 14, 26), (u, 4), (u + 12, 28), (u + 89, 2))


def capture(level52):
    body = emit(log, 13) + emit(walk, 1)
    body += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    body += "mov $-1,%eax\n"
    for addr, n in fields + (unit_fields if level52 else ()):
        body += f"mov ${addr},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n"
    body += output
    for ptr, n in ((front + 4, 307200), (back + 4, 307200), ("$0x4c2140", 1024)):
        body += f"mov {ptr},%esi;mov ${n},%ecx;mov $-1,%eax;mov ${crc},%ebx;call *%ebx\n{output}"
    probe.put(code + 0x4000, probe.assemble("pushal\n" + body + "popal;ret"))


# Reuse the installed campaign fixture's Level 55 removal list as inputs.
# The callbacks, objective evaluation and all output samples come from mode 2.
fixture = (here.parents[1] / "source/ww1/core/campaign_result_refs.inc").read_text().splitlines()
actors = next(line for line in fixture if line.startswith("    {55,{"))
ids = list(map(int, actors.split("{55,{")[1].split("}")[0].split(",")))
assert len(ids) == 53
normal = len(app["scenarios"])
clear = f"movl $0,{log};movb $255,{walk}\n"
sample = f"mov ${code + 0x4000},%esi;call *%esi\n"
advance = clear + "addl $80,0x4c29ec\n" + menu["call"](0x41fd58, 0x1401) + sample
record = struct.Struct("<I9sB5I")


def run(case):
    capture(case == 3)
    body = opening
    trial = case - normal
    if trial < 0:
        count = 165
        body += clear + sample + "mov $164,%eax\nagain: push %eax\n" + advance
        body += "pop %eax;dec %eax;jnz again\n"
    else:
        count = 3 if trial < 2 else 5
        if trial == 3:
            # Local loss command, original RET 4.
            body += advance
            body += ("push $0;mov 0x4ba4b4,%eax;mov $1,%edx;mov $127,%ebx;"
                     "xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n")
            body += advance * 2
        else:
            # One survivor, suppressed poll, then completed objective.
            for actor in ids[:-1] if trial == 0 else ids:
                body += menu["call"](0x42bfb4, actor, 0)
            body += poke(0x542530, 158, 4) + poke(0x4b2667, int(trial == 1), 1) + advance * 3
        if trial >= 2:
            body += clear + menu["pointer"](0x202, (280, 240)) + sample
            body += clear + menu["tick"](menu["OPTIONS"], 568) + sample
    probe.put(code + 0x2000, probe.assemble(body + "mov $1,%eax;out %eax,$0xf4;hlt\n"))
    route = app["scenarios"][case if trial < 0 else 0]
    raw = app["launch"](imports, 3, *route, timeout=180)
    # WinMain has already emitted five menu samples and the archive name.
    stride = app["size"] + 16 + sum(n for _, n in app["scenario_fields"])
    prefix = b"SCENARIO\\LEVELS.DAT\0"
    assert raw.startswith(prefix, 5 * stride)
    data = raw[5 * stride + len(prefix):]
    assert len(data) == count * record.size
    for n, seats, state, rng, world, front_crc, back_crc, pal in record.iter_unpack(data):
        assert n <= 9 and all(1 <= seat <= 8 for seat in seats[:n])
        order = "".join(map(str, seats[:n])) or "0"
        yield (f"    {{0x{order}, {state if case == 3 else 255}, 0x{rng:08x}, 0x{world:08x}, "
               f"0x{front_crc:08x}, 0x{back_crc:08x}, 0x{pal:08x}}},")


rows = ["// Generated by checks/ww1/check-scenario-world.py",
        "constexpr unsigned scenario_removals[]{" + ", ".join(map(str, ids)) + "};",
        "constexpr ScenarioFrame scenario_frames[]{"]
for i in range(normal + 4):
    samples = list(run(i))
    rows.append(f"    // Case {i}")
    rows.extend(samples)
    print(f"Case {i} captured {len(samples)} samples", flush=True)
refs = "\n".join(rows) + "\n};\n"
if args.generate:
    args.generate.write_text(refs)
else:
    assert (here.parents[1] / "source/ww1/sdl3/scenario_world_refs.inc").read_text() == refs
