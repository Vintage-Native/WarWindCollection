"""Record single calls of the arrival dispatcher 0x42fc60(record, e, 0) from WARWIND2.EXE, archive entry 12, for
the casting modes 0x50–0x58, whose bodies call 0x42f300(e, kind, sub, table).

Each case starts the mission setup (0x465cb0), writes its fields and player dwords, clears the notice capture,
dumps the caster's record, the status rows, players 0–8, the HUD refresh flags 0x4c5e7c and the captured notice
(0x448df0 / 0x46acc0 are replaced so 0x46acc0 stores its message and duration at 0x207004 / 0x207008), calls
0x42fc60 once and dumps the same state again. Before the case, 0x465530(speed + 1) rescales the timer table as the game start does
(the executable's speed 0x4bbd64 unless the case sets one). The caster is unit 4 (type 33); the range test reads only its
record's +0x4e / +0x50, so cases move it by rewriting them without touching the cell chains.

check-cast.py writes cases to checks/ww2/movement/original-cast.json.
With --scan it writes checks/ww2/movement/cast-scan.bin, one byte per cell
combining the block test (0x4122a0) and terrain class (0x47c6e0).
"""
import json
import os
from pathlib import Path
import struct
import sys

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

OUTPUT = Path(__file__).resolve().parent / "movement"
OUTPUT.mkdir(exist_ok=True)

BASE, UNIT, PLAYERS = 0x5c8d60, 4, 0x8ee0de
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x448df0, bytes.fromhex("8b442404 c3"))
q.put(0x46acc0, bytes.fromhex("8b442404 a304702000 8b442408 a308702000 c3"))


def dump(address, n):
    return f"movl ${address},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"


if "--scan" in sys.argv:
    # For every cell: the 0x4122a0 result and the 0x47c6e0 class, one byte each (class | block << 4).
    body = ("movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
            "xorl %edi,%edi\n70: movl %edi,%eax\nandl $127,%eax\nmovl %edi,%ebx\nshrl $7,%ebx\n"
            "pushl %ebx\npushl %eax\nmovl $0x47c6e0,%eax\ncall *%eax\naddl $8,%esp\nmovl %eax,%esi\n"
            "movl %edi,%eax\nandl $127,%eax\nmovl %edi,%ebx\nshrl $7,%ebx\n"
            "pushl %ebx\npushl %eax\nmovl $0x4122a0,%eax\ncall *%eax\naddl $8,%esp\nshll $4,%eax\norl %esi,%eax\n"
            "outb %al,$0xe9\nincl %edi\ncmpl $16384,%edi\njl 70b\n")
    data = q.run(body, timeout=600)
    (OUTPUT / "cast-scan.bin").write_bytes(data)
    print("scan bytes", len(data))
    sys.exit()

def cell(x, y): return y * 128 + x


def at(x, y): return [(0x4e, x | y << 16)]


# Side 2 owns the caster and is local; its balances are +0x2f2 = 5000 and +0x31e = 10 unless a case changes them.
# The cost tables are (a, c, d, …, cast-time index): 0x478ed0 gets (a, 0, c, d); c is 0 in all nine tables.
CASES = []
def case(name, mode, target, fields=(), player=(), **extra):
    CASES.append(dict(name=name, mode=mode, fields=[(0x4a, 2), (0x13a, mode), (0x62, target)] + list(fields),
                      player=[(2, 0x2f2, 5000), (2, 0x31e, 10), (2, 0x326, 0), (2, 0x30a, 0)] + list(player),
                      local=extra.pop("local", 2), **extra))

# Kind 4 (mode 0x50): the 2 × 2 block test 0x4122a0 and the range test.
case("block_ok", 0x50, cell(12, 8))
case("block_fail", 0x50, cell(13, 8))
# A failing caster still flagged as stepping (+0x56 bit 2, +8 = 3): 0x453f40(e, 2) does not stop it.
case("block_fail_stepping", 0x50, cell(13, 8), [(0x56, 2), (8, 3)])
case("block_far_x", 0x50, cell(12, 8), at(15, 9))
case("block_far_y", 0x50, cell(12, 8), at(12, 11))
case("block_edge", 0x50, cell(127, 8), at(126, 8))
case("poor", 0x50, cell(12, 8), player=[(2, 0x2f2, 199)])
case("poor_foreign", 0x50, cell(12, 8), player=[(2, 0x2f2, 199)], local=1)
case("restart", 0x50, cell(12, 8), [(0x5a, 0x1000)], statuses=[(30, 0xc), (40, 3)])
case("half_time", 0x50, cell(12, 8), player=[(2, 0x32e, 0x40000000)])
case("fast", 0x50, cell(12, 8), globals=[(0x4c5fa8, 1)])
case("speed0", 0x50, cell(12, 8), speed=0)
case("owner0", 0x50, cell(12, 8), [(0x4a, 0)])
# Kind 5 (mode 0x51, d = 2 from +0x31e): short of d, and short with the excess flag (+0x32e bit 2) capping d.
case("kind5", 0x51, cell(12, 8))
case("kind5_short", 0x51, cell(12, 8), player=[(2, 0x31e, 1)])
case("kind5_excess", 0x51, cell(12, 8), player=[(2, 0x31e, 1), (2, 0x32e, 2)])
case("kind5_rules", 0x51, cell(12, 8), globals=[(0x4bbd7c, 1)])
# Kind 7 (mode 0x52): 0x409410(-4, cell, 1).
case("kind7_ok", 0x52, cell(12, 8))
case("kind7_blocked", 0x52, cell(14, 9), at(13, 9))
case("kind7_unit", 0x52, cell(9, 10), at(10, 10))
# Kind 6: the passable test only when the caster shares neither coordinate.
case("kind6_row", 0x53, cell(14, 9), at(13, 9))
case("kind6_diagonal", 0x54, cell(13, 12), at(12, 11))
case("kind6_ok", 0x55, cell(12, 8))
case("kind6_far", 0x53, cell(14, 8), at(11, 8))
# Modes 0x56–0x58 end the order when +0x62 is −1.
case("none_56", 0x56, -1)
case("none_58", 0x58, -1)
case("mode_57", 0x57, cell(12, 8))
# Sub 0x1f (mode 0x58): no water-class neighbour.
case("shore", 0x58, cell(121, 2), at(120, 3))
case("inland", 0x58, cell(12, 8))
# The cast's end 0x42c740(e) called directly (call="effect"), with an expired cast row (+0x5a bit 0x1000) and
# standing order +0x17e = 3, which 0x52–0x55 clear (the frame loops cannot set it: 0x4063d0 is not ported).
case("effect_52", 0x52, cell(12, 8), [(0x5a, 0x1000), (0xea, 2), (0x17e, 3)], call="effect")
case("effect_53", 0x53, cell(12, 8), [(0x5a, 0x1000), (0xea, 4), (0x17e, 3)], call="effect")
case("effect_50", 0x50, cell(12, 8), [(0x5a, 0x1000), (0x17e, 3)], call="effect")


def state():
    return (dump(BASE + 640 * UNIT, 640) + dump(0x4b7df0, 4)
            + "movl $1,%ebx\n83: cmpl 0x4b7df0,%ebx\njg 93f\nimull $24,%ebx,%esi\naddl $0x716080,%esi\n"
              "movl $24,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nincl %ebx\njmp 83b\n93:\n"
            + dump(PLAYERS, 1762 * 9) + dump(0x4c5e7c, 4) + dump(0x207004, 8))


def parse(data, at):
    record = data[at:at + 640].hex(); at += 640
    n = struct.unpack_from("<i", data, at)[0]
    rows = [[struct.unpack_from("<i", data, at + 4 + 24 * k + o)[0] for o in (0, 8, 0xc, 0x10)] for k in range(n)]
    at += 4 + 24 * n
    players = data[at:at + 1762 * 9].hex(); at += 1762 * 9
    refresh, msg, duration = struct.unpack_from("<iIi", data, at); at += 12
    return dict(record=record, rows=rows, players=players, refresh=refresh, notice=[msg, duration]), at


SPEED = struct.unpack("<i", q.get(0x4bbd64, 4))[0]
results = []
for c in CASES:
    # As the game start does, 0x465530(speed + 1) rescales the timer table 0x4c609c (entries 1–10).
    c.setdefault("speed", SPEED)
    body = ("movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
            f"movl ${c['speed']},0x4bbd64\npushl ${c['speed'] + 1}\nmovl $0x465530,%eax\ncall *%eax\naddl $4,%esp\n")
    for off, v in c["fields"]: body += f"movl ${v & 0xffffffff},{BASE + 640 * UNIT + off}\n"
    for side, off, v in c.get("player", []): body += f"movl ${v & 0xffffffff},{PLAYERS + 1762 * side + off}\n"
    for time, kind in c.get("statuses", []):
        body += f"pushl ${kind}\npushl ${time}\npushl ${UNIT}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
    for address, v in c.get("globals", []): body += f"movl ${v},{address}\n"
    body += (f"movl ${c.get('local', 1)},0x4b7a70\nmovl $0,0x4c5e7c\nmovl $0,0x207004\nmovl $0,0x207008\n" + state()
             + (f"pushl $0\npushl ${UNIT}\npushl ${BASE + 640 * UNIT}\nmovl $0x42fc60,%eax\ncall *%eax\naddl $12,%esp\n"
                if c.get("call") != "effect" else f"pushl $0\npushl ${UNIT}\nmovl $0x42c740,%eax\ncall *%eax\naddl $8,%esp\n")
             + state())
    data = q.run(body, timeout=600)
    before, at = parse(data, 0)
    after, at = parse(data, at)
    assert at == len(data), (c["name"], at, len(data))
    mode = struct.unpack_from("<i", bytes.fromhex(after["record"]), 0x13a)[0]
    print(f"{c['name']}: mode {mode:#x}, rows {before['rows']} -> {after['rows']}, refresh {after['refresh']}, notice {after['notice'][0]:#x}")
    results.append(dict(c, before=before, after=after))
out = OUTPUT / "original-cast.json"
out.write_text(json.dumps(results, separators=(",", ":")) + "\n")
