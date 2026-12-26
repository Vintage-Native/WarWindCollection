"""Record single calls of the order/event dispatcher 0x43c030(1, e, msg, a, b) from WARWIND2.EXE, archive entry 12.

Each case runs the mission setup (0x465cb0), 0x465530(speed + 1) as the game start does, writes its fields, player
dwords and globals, adds its status rows (0x40a590), clears the notice capture (0x448df0 / 0x46acc0 are replaced
so 0x46acc0 stores its message and duration at 0x207004 / 0x207008), then dumps the watched records, the status
rows, players 0–8, the HUD refresh flags 0x4c5e7c, the notice and the live-list head 0x4c60fc, calls 0x43c030 once
with q = 1 (immediate) and dumps the same state again. rand (0x4a7970) returns 99; the sprite and sound hooks
return at once.

Usage: check-post.py [CASE ...]   records movement/original-post.json (all cases when none is named)
"""
import json
import os
from pathlib import Path
import struct
import sys

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

BASE, PLAYERS = 0x5c8d60, 0x8ee0de
REAL_RAND = q.get(0x4a7970, 6)
# `fmtHook` cases jump 0x4a7bb0 (sprintf) here: it keeps the format and first argument at 0x207010 / 0x207014.
q.put(0x200500, q.assemble("mov 8(%esp),%eax\nmov %eax,0x207010\nmov 12(%esp),%eax\nmov %eax,0x207014\n"
                           "mov 4(%esp),%eax\nmovb $0,(%eax)\nret"))
FMT_HOOK = b"\xe9" + struct.pack("<i", 0x200500 - 0x4a7bb5)
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x47dc70, bytes.fromhex("c3"))
q.put(0x448680, bytes.fromhex("c3"))
q.put(0x448870, bytes.fromhex("c3"))  # C1: the severity-0 information box of 0x8e
q.put(0x443be0, q.assemble("mov 4(%esp),%eax\nmov %eax,0x207018\nincl 0x20701c\nret"))
q.put(0x443250, bytes.fromhex("c3"))
q.put(0x448df0, bytes.fromhex("8b442404 c3"))
q.put(0x46acc0, bytes.fromhex("8b442404 a304702000 8b442408 a308702000 c3"))
# The CRT malloc / free the probe heap serves (as check-unit-death.py does).
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))


def dump(address, n):
    return f"movl ${address},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"


SQUAD = 0x207800  # scratch for the `squads` node lists
CASES = []
def case(name, e, msg, a=0, b=0, fields=(), player=(), statuses=(), watch=(), local=2, **extra):
    CASES.append(dict(name=name, e=e, msg=msg, a=a, b=b, fields=list(fields), player=list(player),
                      statuses=list(statuses), watch=sorted({e, *watch}), local=local, **extra))

# Harness check: the move message (0) to (14, 9) for unit 4 (Core's `post` already handles it).
case("move", 4, 0, 0, 9 * 128 + 14)

# Retaliation 0x451700(t, a, flag) called directly (fn=0x451700; msg is unused): unit 4 (side 1) hit by unit 5 made
# side 2. Side 1 is a computer side (+0x32e bit 0) so the group alarm 0x450ed0 runs; side 1's leader is unit 4 in the
# AI-reaction cases. Unit 10 (side 1) stands at (11, 11) inside unit 4's alarm box.
case("ret_alarm", 4, 0, 5, 0, fields=[(5, 0x4a, 2)], player=[(1, 0x32e, 1)], watch=[5, 10], fn=0x451700)
case("ret_alarm_flag", 4, 0, 5, 1, fields=[(5, 0x4a, 2), (4, 0x14e, 0)], player=[(1, 0x32e, 1)], watch=[5, 10], fn=0x451700)
# Unit 10 without +0x14e bit 0x10 answers the recursion 0x451700(10, a, 1) → 0x450ed0(10, a, 2) and engages too.
case("ret_alarm_neighbor", 4, 0, 5, 0, fields=[(5, 0x4a, 2), (10, 0x14e, 0)], player=[(1, 0x32e, 1)], watch=[5, 10], fn=0x451700)
case("ret_flag_neighbor", 4, 0, 5, 1, fields=[(5, 0x4a, 2), (4, 0x14e, 0), (10, 0x14e, 0)], player=[(1, 0x32e, 1)], watch=[5, 10], fn=0x451700)
# A type-0x0c unit below half HP flees (standing order 0x10 to 0x446530's cell) in the AI reaction.
case("ret_ai_flee", 4, 0, 5, 0, fields=[(5, 0x4a, 2), (4, 0, 0x0c), (4, 0xca, 1)], player=[(1, 0x37e, 4)], watch=[5, 10], fn=0x451700)
case("ret_ai", 4, 0, 5, 0, fields=[(5, 0x4a, 2)], player=[(1, 0x37e, 4)], watch=[5, 10], fn=0x451700)
case("ret_building", 4, 0, 14, 0, fields=[(4, 0, 1)], player=[(1, 0x32e, 1)], watch=[14, 10], fn=0x451700)
case("ret_same_side", 4, 0, 10, 0, player=[(1, 0x32e, 1)], watch=[10], fn=0x451700)

# The hit roll 0x4518d0(e, T, r, a4) called directly (fn=0x4518d0; msg = a4): unit 5 made side 2 attacks unit 4.
case("hit_unit", 5, 1, 4, 0, fields=[(5, 0x4a, 2)], watch=[4, 10], fn=0x4518d0)
case("hit_kill", 5, 1, 4, 0, fields=[(5, 0x4a, 2), (4, 0xca, 1)], watch=[4, 10], fn=0x4518d0)
case("hit_r2", 5, 0, 4, 2, fields=[(5, 0x4a, 2)], watch=[4, 10], fn=0x4518d0)
case("hit_type1", 5, 1, 4, 0, fields=[(5, 0x4a, 2), (4, 0, 1)], watch=[4, 10], fn=0x4518d0)
# rand() returns 99 in these probes, so hits need a chance above 99: +0x14e bit 2 (+30) and side 2's +0x32e bit
# 0x20000000 (+10) on top of 65.
SURE = [(5, 0x4a, 2), (5, 0x14e, 2)]
case("hit_sure", 5, 1, 4, 0, fields=SURE, player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x4518d0)
case("hit_sure_kill", 5, 1, 4, 0, fields=SURE + [(4, 0xca, 1)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x4518d0)
case("hit_sure_type1", 5, 1, 4, 0, fields=SURE + [(4, 0, 1)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x4518d0)
case("hit_sure_r2", 5, 0, 4, 2, fields=SURE, player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x4518d0)
case("hit_sure_armour", 5, 1, 4, 0, fields=SURE + [(4, 0xf2, 2)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x4518d0)

# Direct resolution 0x42dd30(e, T, r) called directly (fn=0x42dd30): class-0 unit 5 (side 2) hits unit 4 through
# the hit roll; in mode 5 with +0x102 = 5 (30 · 5 − 30 ≥ 99 % 100 + 1) it converts a neutral unit 4.
case("direct_hit", 5, 0, 4, 1, fields=SURE, player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x42dd30)
case("direct_convert", 5, 0, 4, 1, fields=SURE + [(5, 0x13a, 5), (5, 0x102, 5), (4, 0x4a, 0)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x42dd30)
case("direct_convert_fail", 5, 0, 4, 1, fields=SURE + [(5, 0x13a, 5), (5, 0x102, 4), (4, 0x4a, 0)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x42dd30)
case("direct_convert_owned", 5, 0, 4, 1, fields=SURE + [(5, 0x13a, 5), (5, 0x102, 5)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10], fn=0x42dd30)

# The chase 0x42d770(e, T) called directly (fn=0x42d770): unit 4 in mode 1 after unit 10; a +0x56 bit 0x10 leash
# against building 14 (≈ 23 cells, beyond range 5 + 7); +0x14e bit 0x10 outside modes 1–5 gives up; no target uses
# +0x146 / +0x142.
case("chase_route", 4, 0, 10, 0, fields=[(4, 0x13a, 1), (4, 0xb6, 10), (4, 0x14e, 0)], watch=[10], fn=0x42d770)
case("chase_leash", 4, 0, 14, 0, fields=[(4, 0x13a, 1), (4, 0xb6, 14), (4, 0x56, 0x80000090 - (1 << 32))], watch=[14], fn=0x42d770)
case("chase_mode0", 4, 0, 10, 0, fields=[(4, 0x14e, 0x90), (4, 8, 2)], watch=[10], fn=0x42d770)
case("chase_cell", 4, 0, 0, 0, fields=[(4, 0x13a, 1), (4, 0x14e, 0), (4, 0x146, 16), (4, 0x142, 12)], fn=0x42d770)
# C2: with the HUD order 0x4c94b4 = 0xad / 0xae, 0x4350b0(4, cell, 0x10) gates the chase (unit 4 at (11, 9)).
def order_chase(name, x, y, hud=0xad, extra=()):
    case(name, 4, 0, 0, 0, fields=[(4, 0x13a, 1), (4, 0x14e, 0), (4, 0x146, x), (4, 0x142, y)] + list(extra),
         globals=[(0x4c94b4, hud)], dumps=[0x4c94b4], fn=0x42d770)
order_chase("chase_order_5", 16, 12)
order_chase("chase_order_16", 27, 9)
order_chase("chase_order_17", 28, 9, hud=0xae)
order_chase("chase_order_17_facing3", 28, 9, extra=[(4, 0xea, 3)])
order_chase("chase_order_17_facing6", 28, 9, extra=[(4, 0xea, 6)])
order_chase("chase_order_own", 11, 9)
# Type 25 has descriptor +0xac == 2: facing 0 adds 1 to the range (17 still chases), facing 3 does not.
order_chase("chase_order_17_bonus", 28, 9, extra=[(4, 0, 25), (4, 0xea, 0)])
order_chase("chase_order_17_bonus_facing3", 28, 9, extra=[(4, 0, 25), (4, 0xea, 3)])
order_chase("chase_order_18_bonus", 29, 9, extra=[(4, 0, 25), (4, 0xea, 7)])
order_chase("chase_order_far", 30, 20)
order_chase("chase_order_other_hud", 30, 20, hud=0xac)
# C2: a vehicle chase releases its own cell first (0x42dbc6 → 0x40b290(11, 9)). The dwords holding cells
# 9·128 + 11 and the cells above / left are cleared in all eight bitmaps, then dumped.
BITMAPS = [0x8cdd00, 0x8ce510, 0x8ced20, 0x8cf520, 0x8cfd20, 0x8d0520, 0x8d0d20, 0x8d1520]
CELLS = [b + o for b in BITMAPS for o in (128, 144)]
case("chase_vehicle_release", 4, 0, 0, 0, fields=[(4, 0, 43), (4, 4, 2), (4, 0x13a, 1), (4, 0x14e, 0), (4, 0x146, 16), (4, 0x142, 12)],
     globals=[(a, 0) for a in CELLS], dumps=CELLS, fn=0x42d770)

# Shots: 0x42d590(e, T) creates them (fn=0x42d590), 0x47aa60() moves and resolves them (fn=0x47aa60, after a pre
# call of 0x42d590). Unit 5 (side 2, class 0) aims at unit 4 (its +0x146 / +0x142 = unit 4's cell (11, 9)).
AIM = SURE + [(5, 0x146, 11), (5, 0x142, 9)]
case("shot_spawn", 5, 0, 4, 0, fields=AIM, player=[(2, 0x32e, 0x20000000)], watch=[4], fn=0x42d590)
case("shot_far", 5, 0, 4, 0, fields=SURE + [(5, 0x146, 14), (5, 0x142, 10)], player=[(2, 0x32e, 0x20000000)], watch=[4], fn=0x42d590)
case("shot_fly", 5, 0, 0, 0, fields=AIM, player=[(2, 0x32e, 0x20000000)], watch=[4], fn=0x47aa60, pre=[(0x42d590, 5, 4)])
case("shot_impact", 5, 0, 0, 0, fields=AIM + [(5, 0x4e, 10 | 9 << 16)], player=[(2, 0x32e, 0x20000000)], watch=[4, 10],
     fn=0x47aa60, pre=[(0x42d590, 5, 4)])

# Line of fire 0x453790(e, T) called directly (fn=0x453790): unit 4 relinked to (28, 23), west of building 14
# (30…32, 22…24); unit 10 relinked to (34, 23) behind it (blocked) or (28, 19) north of unit 4 (open ground).
LOF = [(4, 0x4e, 28 | 23 << 16), (4, 0x14e, 0)]
case("lof_blocked", 4, 0, 10, 0, fields=LOF + [(10, 0x4e, 34 | 23 << 16), (10, 0x4a, 2)], watch=[10, 14],
     unlink=[(4, 11, 9), (10, 11, 11)], link=[(4, 28, 23), (10, 34, 23)], fn=0x453790)
case("lof_open", 4, 0, 10, 0, fields=LOF + [(10, 0x4e, 28 | 19 << 16), (10, 0x4a, 2)], watch=[10],
     unlink=[(4, 11, 9), (10, 11, 11)], link=[(4, 28, 23), (10, 28, 19)], fn=0x453790)
case("lof_diag", 4, 0, 10, 0, fields=LOF + [(10, 0x4e, 33 | 19 << 16), (10, 0x4a, 2)], watch=[10],
     unlink=[(4, 11, 9), (10, 11, 11)], link=[(4, 28, 23), (10, 33, 19)], fn=0x453790)
case("lof_blocked_goal", 4, 0, 10, 0, fields=LOF + [(4, 0xe2, 20), (4, 0xe4, 20), (10, 0x4e, 34 | 23 << 16), (10, 0x4a, 2)],
     watch=[10, 14], unlink=[(4, 11, 9), (10, 11, 11)], link=[(4, 28, 23), (10, 34, 23)], fn=0x453790)

# Class-8 line weapon 0x452ba0(e, y, x) and dual line 0x453270(e): unit 10 (type 0x25, side 1, at (11, 11)) facing
# north (0) hits unit 4 (side 2) at (11, 9) in loop 1, and unit 5 (side 2) relinked to (10, 9) in loop 2 splash.
case("line_hit", 10, 0, 11, 11, fields=[(10, 0xea, 0), (10, 0x56, 0x40), (4, 0x4a, 2)], watch=[4], fn=0x452ba0)
case("line_splash", 10, 0, 11, 11, fields=[(10, 0xea, 0), (10, 0x48, 2), (5, 0x4a, 2), (5, 0xf2, 3), (5, 0x4e, 10 | 9 << 16)],
     watch=[5], unlink=[(5, 9, 10)], link=[(5, 10, 9)], fn=0x452ba0)
case("line_sticky_kill", 10, 0, 11, 11,
     fields=[(10, 0xea, 0), (10, 0x13a, 1), (10, 0xb6, 4), (10, 0x14e, 0x80), (4, 0x4a, 2), (4, 0xca, 1),
             (5, 0x4a, 2), (5, 0x4e, 10 | 9 << 16)],
     watch=[4, 5], unlink=[(5, 9, 10)], link=[(5, 10, 9)], fn=0x452ba0)
case("line_type1", 10, 0, 11, 11, fields=[(10, 0xea, 0), (4, 0x4a, 2), (4, 0, 1)], watch=[4], fn=0x452ba0)
case("line_dual", 10, 0, 0, 0, fields=[(10, 0, 0x3a), (10, 0xea, 0), (4, 0x4a, 2)], watch=[4], fn=0x453270)

# Class 3 (0x451fb0), scatter 4/5/7/12 (0x451d00), melee/beam 6/10/11 (0x4520f0), and side shots (0x47a5d0).
case("class3_r1", 5, 0, 1, 0, fields=[(5, 0, 6), (5, 0x4a, 2), (5, 0xea, 2), (4, 0x4e, 10 | 10 << 16)],
     watch=[4, 80], unlink=[(4, 11, 9)], link=[(4, 10, 10)], fn=0x451fb0)
case("class3_diag", 5, 0, 2, 0, fields=[(5, 0, 6), (5, 0x4a, 2), (5, 0xea, 1)], watch=[4, 80], fn=0x451fb0)
case("scatter_hit", 5, 0, 4, 1, fields=SURE + [(5, 0, 51)], player=[(2, 0x32e, 0x20000000)], watch=[4, 80], fn=0x451d00)
case("scatter_miss", 5, 0, 4, 0, fields=[(5, 0, 51), (5, 0x4a, 2)], watch=[4, 80], fn=0x451d00)
case("scatter_shot", 5, 0, 4, 0, fields=[(5, 0, 51), (5, 0x4a, 2), (5, 0xea, 1)], watch=[4], fn=0x42d590)
case("melee_hit", 5, 0, 4, 1, fields=[(5, 0, 41), (5, 0x4a, 2), (5, 0xe6, 10)], watch=[4], fn=0x4520f0)
case("melee_stun", 5, 0, 4, 1, fields=[(5, 0, 23), (5, 0x4a, 2), (5, 0xe6, 10)], watch=[4], select=[4], local=1, fn=0x4520f0)
case("melee_airborne", 5, 0, 4, 1, fields=[(5, 0, 41), (5, 0x4a, 2), (5, 0xe6, 10), (4, 0x56, 0x200000)], watch=[4], fn=0x4520f0)
case("shot_side_ortho", 5, 0, 4, 0, fields=[(5, 0, 32), (5, 0x4a, 2), (5, 0xea, 2), (5, 0x4e, 9 | 9 << 16), (5, 0x146, 11), (5, 0x142, 9)],
     watch=[4], fn=0x42d590)
case("shot_side_diag", 5, 0, 4, 0, fields=[(5, 0, 32), (5, 0x4a, 2), (5, 0xea, 1), (5, 0x146, 11), (5, 0x142, 9)],
     watch=[4], fn=0x42d590)

# Armed items: drop/arm 0x458c80(u, cell), use 0x458ad0(u, cell), and detonate 0x458be0(item, cell) for types 2/4/5/6/7.
CELL_10_9 = 10 | (9 << 16)
case("item_drop_arm", 5, 0, CELL_10_9, 0, fields=[(5, 0xba, 22), (22, 0, 4), (22, 0x56, 0x20000020)],
     watch=[22], fn=0x458c80)
case("item_det_2", 22, 0, CELL_10_9, 0,
     fields=[(22, 0, 2), (22, 0x4a, 2), (22, 0x4e, CELL_10_9), (22, 0x56, 0x40000000), (22, 0x132, 5), (5, 0x4a, 2)],
     watch=[4, 5, 80], link=[(22, 10, 9)], fn=0x458be0)
case("item_det_4", 22, 0, CELL_10_9, 0,
     fields=[(22, 0, 4), (22, 0x4a, 2), (22, 0x4e, CELL_10_9), (22, 0x56, 0x42000000), (22, 0x132, 5), (5, 0x4a, 2)],
     watch=[4, 5, 80], link=[(22, 10, 9)], fn=0x458be0)
case("item_det_5", 22, 0, CELL_10_9, 0,
     fields=[(22, 0, 5), (22, 0x4a, 2), (22, 0x4e, CELL_10_9), (22, 0x56, 0x40000000), (22, 0x132, 5), (5, 0x4a, 2)],
     watch=[4, 5, 80], link=[(22, 10, 9)], fn=0x458be0)
case("item_det_6", 22, 0, CELL_10_9, 0,
     fields=[(22, 0, 6), (22, 0x4a, 2), (22, 0x4e, CELL_10_9), (22, 0x56, 0x40000000), (22, 0x132, 5), (5, 0x4a, 2)],
     watch=[4, 5, 80], select=[4], local=1, link=[(22, 10, 9)], fn=0x458be0)
case("item_det_7", 22, 0, CELL_10_9, 0,
     fields=[(22, 0, 7), (22, 0x4a, 2), (22, 0x4e, CELL_10_9), (22, 0x56, 0x40000000), (22, 0x132, 5), (5, 0x4a, 2)],
     watch=[4, 5, 80], link=[(22, 10, 9)], fn=0x458be0)
case("item_use_mode3", 5, 0, CELL_10_9, 0,
     fields=[(5, 0x4a, 2), (5, 0xba, 22), (22, 0, 5), (22, 0x56, 0x20000020)],
     watch=[4, 22, 80], fn=0x458ad0)

# Spell hit reaction 0x446930(e, a) and jump landing 0x435e70(e).
case("spell_react_33", 4, 0, 5, 0, fields=[(4, 0, 0x15), (4, 0x11e, 1), (4, 0xe6, 50), (5, 0x4a, 2)],
     watch=[5], globals=[(0x4c2754, 1)], fn=0x446930)
case("spell_react_34", 4, 0, 5, 0, fields=[(4, 0, 0x15), (4, 0x11e, 2), (4, 0xe6, 50), (5, 0x4a, 2)],
     watch=[5], globals=[(0x4c2754, 1)], fn=0x446930)
case("spell_react_36", 4, 0, 5, 0, fields=[(4, 0, 0x15), (4, 0x11e, 4), (4, 0xe6, 50), (5, 0x4a, 2), (10, 0xca, 10)],
     watch=[5, 10], globals=[(0x4c2754, 1)], fn=0x446930)
case("spell_react_25", 4, 0, 5, 0, fields=[(4, 0, 0x25), (4, 0x11e, 3), (4, 0xe6, 50), (5, 0x4a, 2)],
     watch=[5], globals=[(0x4c2754, 1)], fn=0x446930)
case("spell_react_26", 4, 0, 5, 0,
     fields=[(4, 0, 0x25), (4, 0x11e, 4), (4, 0xe6, 70), (5, 0x4a, 2), (5, 0x4e, 20 | 20 << 16)],
     watch=[5], unlink=[(5, 9, 10)], link=[(5, 20, 20)], globals=[(0x4c2754, 1)], fn=0x446930)
case("jump_land_empty", 4, 0, 0, 0, fields=[(4, 0xe2, 12), (4, 0xe4, 9)], fn=0x435e70)
case("jump_land_veh", 4, 0, 0, 0, fields=[(4, 0x4a, 2), (4, 0xe2, 6), (4, 0xe4, 10), (3, 0x4a, 1), (3, 0xba, 1)],
     watch=[3, 1], fn=0x435e70)
# A4: real dispatcher -> teleport item -> landing/vehicle transfer -> deletion.
item7cell = struct.unpack('<hh', q.get(BASE + 7*640 + 0x4e, 4))
passenger1cell = struct.unpack('<hh', q.get(BASE + 640 + 0x4e, 4))
passenger1flags = struct.unpack('<I', q.get(BASE + 640 + 0x56, 4))[0]
for label, x, y, special in [('empty',12,9,False),('vehicle',6,10,False),
                             ('special_vehicle',6,10,True),('far',25,10,False),
                             ('special_empty',12,9,True)]:
    case('inventory_teleport_'+label,4,0xde,0,y*128+x,
         fields=[(4,0xba,7),(4,0xca,65),(7,0,12),(7,4,7),
                 (7,0x56,0x20000020 | (0x2000000 if special else 0)),
                 (3,0x4a,1),(3,0xba,1),(3,0x11a,1),(1,0x56,passenger1flags|0x20)],
         unlink=[(7,*item7cell),(1,*passenger1cell)],watch=list(range(1,16)))

# Mode 0x72 recruit 0x42f830(target, side, cost): neutral unit 5 (owner 9, type 0x57) recruited by side 2.
case("recruit_72", 5, 0, 2, 100,
     fields=[(5, 0, 0x57), (5, 0x4a, 9)],
     player=[(2, 0x2f2, 5000), (2, 0x302, 20), (2, 0x2fe, 5), (2, 0x326, 4000)],
     globals=[(0x4c2754, 1)], fn=0x42f830)
case("recruit_72_poor", 5, 0, 2, 100,
     fields=[(5, 0, 0x57), (5, 0x4a, 9)],
     player=[(2, 0x2f2, 0), (2, 0x302, 20), (2, 0x2fe, 5)],
     globals=[(0x4c2754, 1)], local=2, fn=0x42f830)
# Special attacks 0x48c880(e, mode, x, y, 0): instant, targeted, buff, jump, damage, conjure, empower, dispel, harvest.
case("sp_2d_buff", 4, 0x2d, 9, 10,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 8), (5, 0x4a, 1)],
     watch=[5], fn=0x48c880)
case("sp_2e_self", 4, 0x2e, 11, 9,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100)],
     fn=0x48c880)
case("sp_30_stealth", 4, 0x30, 11, 9,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100)],
     local=1, fn=0x48c880)
case("sp_33_heal", 4, 0x33, 9, 10,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 8), (5, 0xca, 10)],
     watch=[5], fn=0x48c880)
case("sp_37_jump", 4, 0x37, 12, 9,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 8), (4, 0xca, 50)],
     fn=0x48c880)
case("sp_24_dispel", 4, 0x24, 9, 10,
     fields=[(4, 0, 0x25), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 8), (5, 0xe6, 40)],
     watch=[5, 80], fn=0x48c880)
case("sp_25_bolt", 4, 0x25, 9, 10,
     fields=[(4, 0, 0x25), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 8), (4, 0xca, 50), (5, 0x4a, 2)],
     watch=[5], fn=0x48c880)
case("sp_26_shock", 4, 0x26, 9, 10,
     fields=[(4, 0, 0x25), (4, 0x56, 0x10000000), (4, 0xe6, 100), (5, 0x4a, 2)],
     watch=[5], fn=0x48c880)
case("sp_29_conjure", 4, 0x29, 11, 9,
     fields=[(4, 0, 0x25), (4, 0x56, 0x10000000), (4, 0xe6, 100)],
     watch=[80], fn=0x48c880)
case("sp_2c_empower", 4, 0x2c, 11, 9,
     fields=[(4, 0, 0x25), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xba, 22), (22, 0, 0xe)],
     watch=[22], fn=0x48c880)
case("sp_far_route", 4, 0x2d, 20, 20,
     fields=[(4, 0, 0x15), (4, 0x56, 0x10000000), (4, 0xe6, 100), (4, 0xf6, 4)],
     fn=0x48c880)
# Attack orders 0x01–0x04 in 0x43c030 (0x43ce94 / 0x43ea6b).
case("m1_inrange", 4, 1, 5, 10 * 128 + 9, fields=[(4, 0, 0x15), (4, 0x8, 5), (5, 0x4a, 2)], watch=[5])
case("m1_chase", 4, 1, 5, 10 * 128 + 9, fields=[(4, 0, 0x0e), (5, 0x4a, 2)], watch=[5])
case("m2_same", 4, 2, 5, 10 * 128 + 9, fields=[(4, 0x13a, 2), (4, 0xb6, 5), (5, 0x4a, 2)], watch=[5])
case("m3_item", 4, 3, 5, 10 * 128 + 9,
     fields=[(4, 0x106, 0), (4, 0xba, 22), (22, 0, 5), (22, 0x56, 0x20000020), (5, 0x4a, 2)],
     watch=[5, 22, 80], local=1)
case("m3_attack", 4, 3, 5, 10 * 128 + 9, fields=[(4, 0x106, 1), (5, 0x4a, 2)], watch=[5])
# Task 2.3 messages: 0x0b, 0x0c, 0x0e, 0x0f, 0x92, 0xac, 0xae, 0xf1.
case("m0b_far", 4, 0x0b, 0, 9 * 128 + 14, fields=[(4, 0, 2)])
case("m0b_notworker", 4, 0x0b, 0, 9 * 128 + 14)
case("m0c_empty", 4, 0x0c, 0, 9 * 128 + 14)
case("m0e_far", 4, 0x0e, 0, 9 * 128 + 14)
case("m0f_unload", 3, 0x0f, 0, 0, fields=[(3, 0x4a, 1), (3, 0x56, 0x80000004 - (1 << 32)), (3, 0xba, 1)], watch=[1])
case("m92_expire", 4, 0x92, 0, 0, fields=[(4, 0x5a, 0x10000000)], player=[(1, 0x32e, 0x10000002), (1, 0x326, 300)])
case("mac_land", 4, 0xac, 0, 0, fields=[(4, 0x56, 0x80200004 - (1 << 32))])
case("mae_fly", 4, 0xae, 0, 9 * 128 + 14)
# Selection 0x470830 (building head deselect) and 0x470370 (16+ unit priority displacement).
case("sel_830_local", 14, 0, 2, 0, select=[14], local=2, fn=0x470830)
case("sel_17_displace", 31, 0, 0, 0,
     select=[1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 20, 21, 27, 28],
     fields=[(1, 0, 0x0e), (31, 0, 0x15), (31, 0x56, 1)],
     watch=[1, 2, 28, 31], local=1, fn=0x470370)
# Unit animation frame 0x428670(rec) (return value captured in notice[0]).
case("anim_idle", 4, 0, 0, 0, fields=[(4, 0xea, 2), (4, 8, 1)], fn=0x428670)
case("anim_step", 4, 0, 0, 0, fields=[(4, 0x56, 2), (4, 0xea, 6), (4, 8, 3)], fn=0x428670)
case("anim_die", 4, 0, 0, 0, fields=[(4, 0x13a, 6), (4, 8, 2)], fn=0x428670)
case("anim_rally", 4, 0, 0, 0, fields=[(4, 0x14e, 0x400), (4, 8, 4)], fn=0x428670)
case("anim_1d", 4, 0, 0, 0, fields=[(4, 0, 0x1d), (4, 8, 2)], fn=0x428670)
case("anim_attack", 4, 0, 0, 0, fields=[(4, 0x13a, 1), (4, 0xb6, 5), (4, 0x56, 0x10), (4, 0xea, 3), (4, 8, 2)], fn=0x428670)
case("anim_fly", 4, 0, 0, 0, fields=[(4, 0x56, 0x200000), (4, 0xea, 7), (4, 8, 1)], fn=0x428670)
case("anim_worker", 4, 0, 0, 0, fields=[(4, 0, 2), (4, 0x13a, 0xb), (4, 0xea, 2), (4, 8, 5)], fn=0x428670)
case("anim_type9", 4, 0, 0, 0, fields=[(4, 0, 9), (4, 0x13a, 1), (4, 0xea, 5), (4, 8, 5)], fn=0x428670)
# Campaign objective evaluator 0x4012c0(sideIndex, objectivePtr) (return value captured in notice[0]).
# Objective 0x4b3048 requires 1000 resources (+0x2f2) and 1× building type 22 (+0x36 + 4*22); 0x4b3eb0 is Overlord M1.
case("obj_m1_fail", 0, 0, 0x4b3048, 0, player=[(1, 0x2a, 1), (1, 0x37e, 1), (1, 0x2f2, 500), (1, 0x36 + 4 * 22, 1)], fn=0x4012c0)
case("obj_m1_win", 0, 0, 0x4b3048, 0, player=[(1, 0x2a, 1), (1, 0x37e, 1), (1, 0x2f2, 1000), (1, 0x36 + 4 * 22, 1)], fn=0x4012c0)
# Script 9 (Overlord mission 9: faction 1, mission 8 -> 0x4c617c[21] == 9) gates on byte 0x4c5ea0.
case("obj_s9_blocked", 0, 0, 0x4b3048, 0, player=[(1, 0x2a, 1), (1, 0x37e, 1), (1, 0x2f2, 1000), (1, 0x36 + 4 * 22, 1)],
     globals=[(0x4b3034, 8), (0x4c5ea0, 0)], fn=0x4012c0)
case("obj_s9_ready", 0, 0, 0x4b3048, 0, player=[(1, 0x2a, 1), (1, 0x37e, 1), (1, 0x2f2, 1000), (1, 0x36 + 4 * 22, 1)],
     globals=[(0x4b3034, 8), (0x4c5ea0, 1)], fn=0x4012c0)
case("obj_camp12_fail", 0, 0, 0x4b3eb0, 0, player=[(1, 0x2a, 1), (1, 0x37e, 1)], fn=0x4012c0)

# Unit pre-switch (0x43ee78 → 0x43ee40).
case("p22_set", 4, 0x22, 5, 0, fields=[(5, 0x56, 0x200000)], watch=[5])
case("p22_clear", 4, 0x22, 5, 0, watch=[5])
case("p60", 4, 0x60, 0, 0, player=[(1, 0x2f2, 5000), (1, 0x31e, 3)])
case("p60_poor_local", 4, 0x60, 0, 0, player=[(1, 0x2f2, 0)], local=1)
case("p60_poor", 4, 0x60, 0, 0, player=[(1, 0x2f2, 0)], globals=[(0x4c5fcc, 0)])
case("p60_poor_enforced", 4, 0x60, 0, 0, player=[(1, 0x2f2, 0)], globals=[(0x4c5fcc, 1)])
case("p68_other", 4, 0x68, 3, 0, fields=[(4, 0x56, 4)])
case("p68_local_selected", 4, 0x68, 2, 0, select=[4], local=2)
case("p68_other_selected", 4, 0x68, 3, 0, select=[4], local=2)
case("p8a", 4, 0x8a, 0, 0)
case("p8f", 4, 0x8f, 0x1234, 0x5678)
case("paa", 4, 0xaa, 0, 0, fields=[(4, 0x17e, 0x13)])
case("pf2", 4, 0xf2, 7, 0x99, fields=[(4, 0x56, 0x10000000)])
case("pf3", 4, 0xf3, 0, 0, fields=[(4, 0xb6, 9)])
case("mode22_fix", 4, 0x43, 0, 0, fields=[(4, 0x13a, 0x22), (4, 0xb6, 5), (5, 0x14e, 0x100000), (4, 0x14e, 0x8000)], watch=[5])
# Blocked unit (0x43ec44).
case("blocked_f4", 4, 0xf4, 1, 0, fields=[(4, 0x56, 0x100000)])
case("blocked_43", 4, 0x43, 0, 0, fields=[(4, 0x56, 0x100000)])
case("blocked_mode6", 4, 0x43, 0, 0, fields=[(4, 0x13a, 6)])
# Main switch (msg − 1, 0x43f088 → 0x43ef4c).
for m in (0x12, 0x13, 0x14, 0x1e, 0x20, 0x9a, 0x9b, 0x9c, 0x9d, 0xa9):
    case(f"route_{m:x}", 4, m, 0, 9 * 128 + 14)
case("route_1f", 4, 0x1f, 7, 9 * 128 + 14)
case("route_21", 4, 0x21, 7, 9 * 128 + 14)
case("m8", 4, 8, 0, 40)
case("m43", 4, 0x43, 0, 0, fields=[(4, 0x56, 2), (4, 0x17e, 5)])
case("m44", 4, 0x44, 0, 0)
case("m4d", 4, 0x4d, 0, 9 * 128 + 14)
case("m4e", 4, 0x4e, 0, 9 * 128 + 14)
case("m4f", 4, 0x4f, 0, 9 * 128 + 14)
case("m50", 4, 0x50, 0, 9 * 128 + 14)
case("m51_a", 4, 0x51, 9 * 128 + 15, 0)
case("m64", 4, 0x64, 0, 0)
case("m66", 4, 0x66, 0, 9 * 128 + 14, fields=[(4, 8, 5)])
case("m6e", 4, 0x6e, 0, 0, player=[(1, 0x2f2, 3000), (1, 0x326, 4500)])
case("m6e_poor", 4, 0x6e, 0, 0, player=[(1, 0x2f2, 1000), (1, 0x326, 100)])
case("m6e_exact", 4, 0x6e, 0, 0, player=[(1, 0x2f2, 2000), (1, 0x326, 100)])
case("m6e_local", 4, 0x6e, 0, 0, player=[(1, 0x2f2, 3000), (1, 0x326, 4800)], local=1)
case("m73", 4, 0x73, 0, 0)
# Speed 11: s = 6, so 0x4c60c4[1] = (16 + 3) / 6 = 3, where dropping the rounding term gives 2.
case("m73_speed11", 4, 0x73, 0, 0, speed=11)
case("m76_1e", 4, 0x76, 0x1e, 0)
case("m76_21", 4, 0x76, 0x21, 0)
case("m76_20_busy", 4, 0x76, 0x20, 0, statuses=[(4, 50, 10)])
case("m9e", 4, 0x9e, 0, 9 * 128 + 14)
case("ma0", 4, 0xa0, 0, 9 * 128 + 14)
case("ma1", 4, 0xa1, 0x13, 9 * 128 + 14)
case("ma2", 4, 0xa2, 7, 9 * 128 + 14)
case("ma5", 4, 0xa5, 0x1234, 0x5678)
case("ma6", 4, 0xa6, 0x0102, 0x0304)
case("mab", 4, 0xab, 0, 9 * 128 + 14)
case("maf", 4, 0xaf, 0, 0)
case("me2", 4, 0xe2, 7, 9 * 128 + 14)
case("mf4_toggle", 4, 0xf4, 3, 0, fields=[(4, 0x14e, 8)])
case("mf4_clear", 4, 0xf4, 2, 0, fields=[(4, 0x14e, 0x18)])
case("m91", 4, 0x91, 0, 0)
case("m74", 4, 0x74, 0, 0)
case("m75", 4, 0x75, 0x0c, 0, fields=[(4, 0x56, 4)])
case("m75_busy", 4, 0x75, 0x0c, 0, statuses=[(4, 50, 0xb)])
case("m72_match", 4, 0x72, 5, 9 * 128 + 14, fields=[(5, 0, 0x57)], player=[(1, 0x2a, 1)], watch=[5])
case("m72_drop", 4, 0x72, 5, 9 * 128 + 14, fields=[(5, 0, 0x57)], player=[(1, 0x2a, 2)], watch=[5])
case("m72_other", 4, 0x72, 5, 9 * 128 + 14, watch=[5])
case("ma_board", 4, 0xa, 5, 0, watch=[5])
case("m42", 4, 0x42, 0, 0, fields=[(4, 0xba, 5), (5, 0x56, 0x20000000)], watch=[5])
case("m45", 4, 0x45, 0, 0, fields=[(4, 0xba, 5)], watch=[5])
case("m6f", 4, 0x6f, 0, 0)
case("m70", 4, 0x70, 0, 0)
# Default 0x43cf3d and the tail 0x43eb31.
case("d23", 4, 0x23, 0, 9 * 128 + 14)
case("d41", 4, 0x41, 0, 0x7ff)
case("d_tail_7", 4, 0x7, 3, 9 * 128 + 14, fields=[(4, 0x56, 0x30010)])
case("d_tail_far", 4, 0x11, 0, 127 * 128 + 127)
case("d_build", 4, 0xb0, 0, 9 * 128 + 14, player=[(1, 0x32e, 2)])
# Category 3 (building 14).
case("b68_local", 14, 0x68, 2, 0)
case("b68_other", 14, 0x68, 3, 0, fields=[(14, 0x56, 4)])
case("b68_other_selected", 14, 0x68, 3, 0, select=[14], local=2)
case("bf0", 14, 0xf0, 0, 0, player=[(2, 0x2f2, 5000)])
case("bf0_poor", 14, 0xf0, 0, 0, player=[(2, 0x2f2, 0)], globals=[(0x4c5fcc, 0)])
case("b43", 14, 0x43, 0, 0, fields=[(14, 0x56, 0x80000)])
# Task 2.8: building research 0x77, building upgrade 0x78 (+ 0x493dc0 / 0x493f90), and campaign build/train gates 0x490fc0 / 0x426bb0.
case("b77_research", 14, 0x77, 0x6a, 0, player=[(2, 0x2f2, 10000), (2, 0x326, 6000)], local=1)
case("b77_poor", 14, 0x77, 0x6a, 0, player=[(2, 0x2f2, 1000), (2, 0x326, 6000)], local=1)
case("b78_upgrade", 14, 0x78, 12, 0, fields=[(14, 0, 11), (14, 0xca, 500), (14, 0x4e, 30 | (22 << 16))],
     player=[(2, 0x2f2, 10000), (2, 0x36 + 4 * 11, 1)], local=1)
case("b78_poor", 14, 0x78, 12, 0, fields=[(14, 0, 11), (14, 0xca, 500)], player=[(2, 0x2f2, 1000)], local=1)
case("b78_shift", 14, 0x78, 16, 0, fields=[(14, 0, 15), (14, 0xca, 300), (14, 0x4e, 30 | (22 << 16))],
     player=[(2, 0x2f2, 10000), (2, 0x36 + 4 * 15, 1)], local=1)
case("b78_blocked", 14, 0x78, 16, 0, fields=[(14, 0, 15), (14, 0xca, 300), (14, 0x4e, 1 | (22 << 16)), (14, 0x5a, 0x800)],
     player=[(2, 0x2f2, 10000), (2, 0x36 + 4 * 15, 1)], local=2)
case("prod_b_camp", 1, 0, 0x0a, 4, watch=[4], globals=[(0x8ee550 + 0x0c, 1)], fn=0x490fc0)
case("prod_b_ok", 1, 0, 0x15, 4, fields=[(4, 0, 0x34), (4, 0x10a, 1)], player=[(1, 0x2f2, 5000)], watch=[4], fn=0x490fc0)
case("prod_b_cost", 1, 0, 0x15, 4, fields=[(4, 0, 0x34), (4, 0x10a, 1)], player=[(1, 0x2f2, 100)], watch=[4], fn=0x490fc0)
case("prod_b_skill", 1, 0, 0x15, 4, fields=[(4, 0, 0x34), (4, 0x10a, 0)], player=[(1, 0x2f2, 5000)], watch=[4], fn=0x490fc0)
case("prod_u_camp", 1, 0, 0x21, 0, globals=[(0x8ee550, 1)], fn=0x426bb0)
case("prod_u_ok", 1, 0, 0x34, 0, player=[(1, 0x2f2, 5000), (1, 0x31e, 100)], fn=0x426bb0)
case("prod_u_cost", 1, 0, 0x34, 0, player=[(1, 0x2f2, 0), (1, 0x31e, 100)], fn=0x426bb0)
# Task 4.1: computer player AI (0x43c030 0xe5/0x71, 0x47bbc0, 0x47bb40 modes 0/1/2/3/8, 0x490360, economy ticks).
AI6 = 0x579460 + 6 * 0x6400
AI6_NO_TARGETS = [(AI6 + 0x3220 + 4 * s, -1) for s in range(12)] + [(AI6 + 0x58c8 + 4 * s, -1) for s in range(12)]
case("pe5_attack", 4, 0xe5, 2, 3, fields=[(4, 0x17e, 0xf), (4, 0x182, 9)])
case("pe5_patrol", 4, 0xe5, 1, 5, fields=[(4, 0x17e, 0), (4, 0x182, 0)])
case("m71_recruit", 4, 0x71, 6, 0x5dc, fields=[(4, 0x4a, 0), (4, 0, 0x58)],
     player=[(6, 0x2a, 1), (6, 0x2f2, 2000), (6, 0x302, 10)])
case("ai_init", 6, 1, 3, 0x10, fields=[(4, 0x4a, 6), (4, 0x76, 0)],
     player=[(6, 0x2a, 1), (6, 0x37e, 4), (6, 0x39a, 4)], globals=[(0x4b3038, 1)], fn=0x47bbc0, watch=[4])
case("ai_mode8", 6, 0, 0, 0, fields=[(4, 0x4a, 6), (4, 0x56, 0x80000000 - (1 << 32)), (4, 0x13a, 0), (4, 0x14e, 0)],
     globals=[(AI6, 8)], watch=[4], fn=0x47bb40)
case("ai_mode1_t0", 6, 0, 0, 0, fields=[(4, 0x4a, 6), (4, 0, 0), (4, 0x56, 0), (4, 0x13a, 0), (4, 0x14e, 0)],
     globals=[(AI6, 1)], watch=[4], fn=0x47bb40)
case("ai_mode1_t3", 6, 0, 0, 0,
     fields=[(4, 0x4a, 6), (4, 0, 3), (4, 0x56, 0), (4, 0x5a, 0x100), (4, 0x13a, 0), (14, 0x4a, 2), (14, 0x4e, 12 | (9 << 16))],
     player=[(2, 0x32e, 1), (2, 0x326, 100)], link=[(14, 12, 9)], globals=[(AI6, 1)], watch=[4, 14], fn=0x47bb40)
case("ai_mode1_t6", 6, 0, 0, 0,
     fields=[(4, 0x4a, 6), (4, 0, 6), (4, 0x56, 0), (4, 0x13a, 0), (4, 0x14e, 0x200), (5, 0x4a, 2), (5, 0x4e, 12 | (9 << 16))],
     player=[(2, 0x32e, 1)], link=[(5, 12, 9)], globals=[(AI6, 1)], watch=[4, 5], fn=0x47bb40)
case("ai_mode2_tact", 6, 0, 0, 0, fields=[(4, 0x4a, 6), (4, 0x56, 0), (4, 0x13a, 0), (4, 0x76, 0)],
     player=[(6, 0x39a, 4)], globals=[(AI6, 2)], watch=[4], fn=0x47bb40)
case("ai_mode0_assist", 6, 0, 0, 0,
     fields=[(4, 0x4a, 6), (4, 0, 0x14), (4, 0x56, 0x80000000 - (1 << 32)), (4, 0x13a, 0), (4, 0x17e, 0), (4, 0x76, 0)],
     player=[(6, 0x32e, 2), (6, 0x37e, 4), (6, 0x39a, 4), (2, 0x32e, 1)],
     globals=AI6_NO_TARGETS + [(AI6, 0), (AI6 + 0x58c0, 1), (AI6 + 0x320c, 1), (AI6 + 0x3220 + 4 * 2, 9 * 128 + 14)],
     watch=[4], fn=0x47bb40)
case("ai_mode3_build", 6, 0, 0, 0,
     fields=[(4, 0x4a, 6), (4, 0, 0x0e), (4, 0x56, 0x80000000 - (1 << 32)), (4, 0x13a, 0), (4, 0x10a, 1), (4, 0x17e, 0), (4, 0x76, 0)],
     player=[(6, 0x2a, 1), (6, 0x32e, 2), (6, 0x2f2, 5000), (6, 0x302, 10), (6, 0x32a, -1), (6, 0x39a, 4)],
     globals=AI6_NO_TARGETS + [(AI6, 3), (AI6 + 0x3210, 2), (AI6 + 0x58c0, 0)], watch=[4], fn=0x47bb40)
case("ai_mode3_tech", 6, 0, 0, 0,
     player=[(6, 0x2a, 1), (6, 0x32e, 2), (6, 0x302, 10), (6, 0x32a, 0), (6, 0x39a, 0)],
     globals=AI6_NO_TARGETS + [(AI6, 3), (AI6 + 0x58c0, 0)], watch=[4], fn=0x47bb40)
case("econ_upkeep", 4, 0, 0, 0,
     player=[(1, 0x302, 10), (1, 0x2fe, 25), (1, 0x306, 100), (1, 0x30a, 5), (1, 0x326, 500),
             (2, 0x302, 20), (2, 0x2fe, 5), (2, 0x306, 50), (2, 0x30a, 45)],
     globals=[(0x4bbd7c, 1)], fn=0x46caf0)
case("econ_res", 4, 0, 0, 0,
     player=[(1, 0x316, 5), (1, 0x312, 20), (1, 0x31a, 100), (1, 0x31e, 5), (1, 0x326, 3000),
             (2, 0x316, 20), (2, 0x312, 5), (2, 0x31a, 50), (2, 0x31e, 45)],
     fn=0x46cb80)
case("econ_inf", 4, 0, 0, 0, player=[(1, 0x326, 100), (2, 0x326, 5000)], fn=0x46cc10)
case("ai_prereq_miss", 6, 0, 0x05, 0, player=[(6, 0x2a, 1)], watch=[4], fn=0x490360)
case("ai_prereq_ok", 6, 0, 0x05, 0,
     fields=[(4, 0x4a, 6), (4, 0x10a, 1), (4, 0x76, 0), (14, 0, 1), (14, 0x4a, 6), (14, 0xca, 500), (14, 0x76, 0)],
     player=[(6, 0x2a, 1), (6, 0x39a, 4), (6, 0x392, 14)], watch=[4, 14], fn=0x490360)

# C1 global and unit messages. `dumps` lists extra dwords dumped before and after;
# `dumpHead` dumps the record at the live head 0x4c60fc after the call too.
G = [0x4c5f98, 0x4c6d3c, 0x4c5e68, 0x4c5e6c, 0x4b303c, 0x4c617c, 0x4c6180, 0x4b3038]
VIS = 0x4df390 + 4 * (14 // 32 + 2 * 9)
SCEN = 0x72b192 + 6 * (128 * 9 + 14)
case("c1_79_mine", 999, 0x79, 4, 9 * 128 + 14, dumps=G, dumpHead=True)
case("c1_79_not999", 4, 0x79, 4, 9 * 128 + 14, dumps=G)
case("c1_7b_remote", 4, 0x7b, 1, 0, dumps=G)
case("c1_7b_local", 4, 0x7b, 2, 0, dumps=G)
case("c1_7c", 4, 0x7c, 2, 0, dumps=G)
case("c1_7d", 3, 0x7d, 1, 0, dumps=G)
case("c1_8e", 4, 0x8e, 0, 0, dumps=G)
case("c1_97_local", 4, 0x97, 0, 0, fields=[(4, 0x4a, 2)], dumps=G)
case("c1_97_other", 4, 0x97, 0, 0, fields=[(4, 0x4a, 1)], dumps=G)
case("c1_97_net", 1, 0x97, 0, 0, player=[(1, 0x2a6, 1)], globals=[(0x4b3038, 1)], dumps=G)
case("c1_97_net_bit", 3, 0x97, 0, 0, player=[(3, 0x2a6, 3)], globals=[(0x4b3038, 1)], dumps=G)
case("c1_98_local", 2, 0x98, 0, 0, dumps=G)
case("c1_98_ai", 1, 0x98, 0, 0, player=[(1, 0x32e, 2)], dumps=G)
case("c1_99_plain", 3, 0x99, 0, 0, player=[(3, 0x32e, 0)], dumps=G)
NET_DUMPS = [0x4b3038, 0x4c6180, 0x8d1da0, 0x8d1db8, 0x8d1dc0, 0x8ea6d4, 0x207018, 0x20701c,
             0x8ea66a, 0x8ea678, 0x8ea686, 0x8ea694,
             0x8ea665, 0x8ea673, 0x8ea681, 0x8ea68f,
             0x8d1dc1, 0x8d1e06, 0x8d1e4b, 0x8d1e90]
def net_case(name, e, msg, local=1, slot_count=4, pids=(10, 20, 30, 40),
             ticks=(50, 0x80000005, 0x80000002, 100), net_ids=(101, 102, 103, 104),
             pflags=(1, 1, 2, 0), host_flag=0, host_id=0, min_tick=999, **kw):
    globs = [(0x4b3038, 1), (0x8d1da0, host_flag), (0x8d1db8, host_id), (0x8ea6d4, min_tick)]
    for i in range(4):
        globs += [(0x8ea66a + 14 * i, pids[i]), (0x8ea665 + 14 * i, ticks[i]), (0x8d1dc1 + 69 * i, net_ids[i])]
    pl = [(i + 1, 0x32e, pflags[i]) for i in range(4)] + kw.pop("player", [])
    case(name, e, msg, 0, 0, local=local, player=pl, globals=globs,
         patches=[(0x8d1dc0, f"{slot_count:02x}")], dumps=NET_DUMPS, **kw)
net_case("c1_98_net_local", 1, 0x98, local=1)
net_case("c1_98_net_remote", 2, 0x98, local=1)
net_case("c1_98_net_no_bit1", 3, 0x98, local=1)
net_case("c1_98_net_slot0", 2, 0x98, local=1, slot_count=0)
net_case("c1_98_net_all_gone", 2, 0x98, local=1, pids=(0xfe, 20, 0xfd, 0xff))
net_case("c1_99_net_migrate_local", 1, 0x99, local=2,
         fields=[(4, 0x4a, 0), (5, 0x4a, 9), (10, 0x4a, 3), (14, 0x4a, 2)], watch=[5, 10, 14])
net_case("c1_99_net_migrate_other", 1, 0x99, local=3, pflags=(1, 1, 1, 0),
         fields=[(4, 0x4a, 0), (10, 0x4a, 2)], watch=[10])
net_case("c1_99_net_no_survivor", 1, 0x99, local=1, pflags=(1, 0, 2, 0))
net_case("c1_99_net_e0", 0, 0x99, local=2)
case("c1_a3", 4, 0xa3, 0, 0, dumps=G)
case("c1_dc_spent", 4, 0xdc, 0, 0, fields=[(4, 0x62, -1)], dumps=G)
case("c1_dd_toggle", 4, 0xdd, 0, 0, dumps=G)
case("c1_dd_toggle_back", 4, 0xdd, 0, 0, fields=[(4, 8, 1)], dumps=G)
case("c1_f6", 4, 0xf6, 5, 7, dumps=G)
case("c1_82", 4, 0x82, 0, 9 * 128 + 14, dumps=G)
case("c1_e3", 4, 0xe3, 0, 0, dumps=G)
case("c1_f5_hidden", 4, 0xf5, 14, 9, globals=[(VIS, -1)], dumps=G + [VIS, SCEN])
case("c1_f5_visible", 4, 0xf5, 14, 9, globals=[(VIS, 0)], dumps=G + [VIS, SCEN])
# 0x88 → 0x482380 with the real CRT rand (`realRand` restores 0x4a7970; seed DWORD 0x4d0f58 is dumped). Unit 4 is
# side 1: s = 0, row t = 0x4c8900[0], position i = 0x573850[0]. Side 1's +0x392 list 4 → 10 draws one rand per entry
# on a hit. Rows of 0x4c8a80: (45, 65, 101, −1), (25, 40, 60, 80, 101, −1), …, (15, 30, 45, 60, 85, −1).
R = [0x4d0f58, 0x4c8900, 0x4c8904, 0x573850, 0x573854]
def roll(name, t, i, seed, **kw):
    fields = [(4, 0x5a, -0x7ffffff0), (4, 0x76, 10), (10, 0x76, 0)] + kw.pop("fields", [])
    case(name, 4, 0x88, 0, 0, fields=fields, player=[(1, 0x392, 4)], watch=[10], realRand=True,
         globals=[(0x4d0f58, seed), (0x4c8900, t), (0x573850, i), (0x4c8904, 2), (0x573854, 3)], dumps=R, **kw)
roll("c1_88_hit", 0, 2, 0x1234)
roll("c1_88_minus1", 0, 3, 0x1234)
roll("c1_88_r0i1_a", 0, 1, 1)
roll("c1_88_r0i1_b", 0, 1, 0xdeadbeef)
roll("c1_88_r0i1_c", 0, 1, 77)
roll("c1_88_r3i4_a", 3, 4, 5)
roll("c1_88_r3i4_b", 3, 4, 0x40000000)
roll("c1_88_r1i0", 1, 0, 123456)
roll("c1_88_r2i3", 2, 3, 99)
roll("c1_88_blocked", 0, 2, 0x5555, fields=[(4, 0x56, 0x100000)])
roll("c1_88_blocked_miss", 0, 3, 0x5555, fields=[(4, 0x56, 0x100000)])
# 0x67 → 0x43ca7e: 0x470870(e, b == 0, 1, local == a, a, 1), then the ring gates and 0x487d00. Units 4 and 10 are
# side 1. Dumped: possession WORD 0x4c94b8, 0x4c6168, portrait 0x4c6178, head 0x4c5e58, count 0x4c616c,
# page 0x4c6160, ring mask 0x4c94c4 / count 0x4c94cc and WORD 0x4c5f70.
S = [0x4c94b8, 0x4c6168, 0x4c6178, 0x4c5e58, 0x4c616c, 0x4c6160, 0x4c94c4, 0x4c94cc, 0x4c5f70]
def sel(name, a, b, local, **kw):
    case(name, 4, 0x67, a, b, local=local, watch=[10] + kw.pop("watch", []), dumps=S, **kw)
sel("c1_67_local", 1, 0, 1)
sel("c1_67_local_add", 1, 1, 1, select=[10])
sel("c1_67_local_clear_other", 1, 0, 1, select=[10])
sel("c1_67_local_marked", 1, 0, 1, fields=[(4, 0x56, 4)])
sel("c1_67_local_mode6", 1, 0, 1, fields=[(4, 0x13a, 6)])
sel("c1_67_local_busy", 1, 0, 1, fields=[(4, 0x13a, 0x12)])
sel("c1_67_owner9", 1, 0, 1, fields=[(4, 0x4a, 9)])
sel("c1_67_foreign", 1, 0, 1, fields=[(4, 0x4a, 3)])
sel("c1_67_remote", 1, 0, 2)
sel("c1_67_remote_1e2", 1, 0, 2, fields=[(4, 0x1e2, 1)])
sel("c1_67_remote_192_keep", 1, 1, 2, fields=[(4, 0x192, 1)], select=[10])
sel("c1_67_remote_clear_marks", 1, 0, 2, fields=[(10, 0x56, 4), (4, 0x1e2, 1)], select=[])
sel("c1_67_remote_head_pair", 1, 0, 2, fields=[(4, 0x1e2, 1), (14, 0x4a, 2)], select=[10, 14], watch=[14])
sel("c1_67_player_neg", -1, 0, 2)
# 0x7a → 0x49b8e0(e, x, y, 0, 0): a neutral vehicle of type e at (14, 9); the new record is the live head.
# Type 43 has unit class 1 (one cell), 44 class 2 (2 × 2). Record 60 is a type-0x10 category-6 mine at (15, 10).
def mine(owner, armed=0):
    return dict(fields=[(60, 0, 0x10), (60, 4, 6), (60, 8, armed), (60, 0x4a, owner), (60, 0x62, 0),
                        (60, 0x4e, 15 | 10 << 16)], link=[(60, 15, 10)], watch=[60, 80])
case("c1_7a_class1", 43, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True)
case("c1_7a_class2", 44, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True)
case("c1_7a_class2_edge", 58, 0x7a, 0, 20 * 128 + 3, dumps=G, dumpHead=True)
case("c1_7a_mine_foreign", 44, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True, **mine(1))
case("c1_7a_class1_mine_foreign", 43, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True, **mine(2))
case("c1_7a_mine_neutral", 44, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True, **mine(0))
case("c1_7a_mine_armed", 44, 0x7a, 0, 9 * 128 + 14, dumps=G, dumpHead=True, **mine(1, armed=1))
# 0x8d game options: e is a side, a the speed, b = x + 128·y (x friendly fire, y difficulty). The probe hooks
# sprintf, and a shown notice reports the format pointer (0x4c2968 on / 0x4c2944 off) in place of the buffer;
# 0x207014 is the name pointer 0x8ee7c0 + 1762·e.
O = [0x4bbd64, 0x4bbd68, 0x4bbd80, 0x4bbd70, 0x579450, 0x207014, 0x4b3038]
def opts(name, e, a, x, y, ff, net=0, o70=0, f450=0, local=2):
    case(name, e, 0x8d, a, x + 128 * y, local=local, fmtHook=True, dumps=O,
         globals=[(0x4bbd80, ff), (0x4b3038, net), (0x4bbd70, o70), (0x579450, f450), (0x207010, 0), (0x207014, 0)])
opts("c1_8d_on_net", 3, 2, 1, 1, 0, net=1)
opts("c1_8d_on_net_local", 2, 4, 1, 3, 0, net=1)
opts("c1_8d_net_e_below_local", 1, 4, 1, 0, 0, net=1)
opts("c1_8d_on_single", 3, 0, 1, 2, 0)
opts("c1_8d_off", 3, 1, 0, 2, 1, net=1)
opts("c1_8d_same", 3, 3, 1, 1, 1, net=1, o70=1, f450=0x10)
opts("c1_8d_x5", 4, 9, 5, 0, 1, net=1, o70=0, f450=-1)
opts("c1_8d_opt70", 1, 2, 0, 2, 0, o70=1, f450=0x401)

# C4. `args` calls fn with exactly these arguments.
# The status tick 0x40d6b0(): a row expiring this frame (time 1) with kind >= 0x1c posts kind + 0x76 (0x40d795).
# Kind 0x2a posts 0xa0 (route to (0, 0), mode 0); kind 0x1d posts 0x93; kind 0x1b clears timed effects instead.
case("c4_tick_2a", 4, 0, statuses=[(4, 1, 0x2a)], watch=[10], fn=0x40d6b0, args=[])
case("c4_tick_28", 4, 0, statuses=[(4, 1, 0x28), (10, 3, 0x2a)], watch=[10], fn=0x40d6b0, args=[])
case("c4_tick_1d", 4, 0, statuses=[(4, 1, 0x1d)], player=[(1, 0x32e, 0x20000001)], watch=[10], fn=0x40d6b0, args=[])
case("c4_tick_1b", 4, 0, statuses=[(4, 1, 0x1b)], watch=[10], fn=0x40d6b0, args=[])
# The small stepper 0x4319d0(p, e) and the 2 x 2 stepper 0x49ca40(p, e) for a unit-flags 0x80 type (28, 29, 59):
# not flying posts 0xab to the goal cell (+0xe2 / +0xe4) or to the current cell, then returns.
P = BASE + 640 * 4  # p is the record pointer: 0x431ad1 reads [p + 0x13a], 0x49ca4a reads [p + 4]
case("c4_step_goal", 4, 0, fields=[(4, 0, 28), (4, 0xe2, 20 + (10 << 16))], fn=0x4319d0, args=[P, 4])
case("c4_step_goal59", 4, 0, fields=[(4, 0, 59), (4, 0xe2, 9 + (12 << 16))], fn=0x4319d0, args=[P, 4])
case("c4_step_flying", 4, 0, fields=[(4, 0, 28), (4, 0xe2, 20 + (10 << 16)), (4, 0x56, 0x200000)], fn=0x4319d0, args=[P, 4])
case("c4_large_cur", 4, 0, fields=[(4, 0, 29), (4, 0xe2, 20 + (10 << 16))], fn=0x49ca40, args=[P, 4])
case("c4_large_cur28", 4, 0, fields=[(4, 0, 28)], fn=0x49ca40, args=[P, 4])
# Phase 0 with an empty path for previously excluded modes. The empty-path dispatch 0x42fc60 runs after
# 0x434c20 and +8 = 0 (0x431dac); its default 0x4310db does nothing, 0x72 is 0x430291 (recruitArrival).
for m in (0x13, 0x4d, 0x73, 0xab, 0xf0):
    case(f"c4_phase0_{m:x}", 4, 0, fields=[(4, 0x13a, m), (4, 8, 3), (4, 0x56, 2)], fn=0x4319d0, args=[P, 4])
    case(f"c4_phase0_large_{m:x}", 4, 0, fields=[(4, 0x13a, m), (4, 8, 3), (4, 0x56, 2)], fn=0x49ca40, args=[P, 4])
case("c4_phase0_72", 4, 0, fields=[(4, 0x13a, 0x72), (4, 0xb6, 10), (4, 8, 3)], watch=[10], fn=0x4319d0, args=[P, 4])
# 0x432950(rec, e), mode 6: a type-0x18 rider at counter >= 4 runs 0x426400(e, 0xe1), 0x42fc60 -> 0x430ca0
# (releaseArrival) and 0x426400(e, 7). +0x1e8 is the carried unit, +0x1e4 the old owner.
def death(name, counter, rider=10, owner=2, typ=0x18):
    case(name, 4, 0, fields=[(4, 0, typ), (4, 0x13a, 6), (4, 8, counter), (4, 0x1e8, rider), (4, 0x1e4, owner)],
         watch=[rider], fn=0x432950, args=[BASE + 640 * 4, 4])
death("c4_death_rider", 4)
death("c4_death_rider_late", 9, owner=1)
death("c4_death_rider_early", 3)
death("c4_death_other", 4, typ=0x19)
# The cancel 0x40a750(e, mode) of a builder (unit 4, side 1) whose +0xb6 target is an unfinished shell: the owner
# is refunded half the cost, then 0x49b550 removes a vehicle shell (0x40a809) or 0x490dc0 a building (0x40aaa3).
# Unit 10 becomes the vehicle shell: category 2, hp 0, at (14, 9), linked in the vehicle slots (stale unit link kept).
def shell(typ=43, owner=0, hp=0, cells=((14, 9),), extra=()):
    return [(10, 0, typ), (10, 4, 2), (10, 0xca, hp), (10, 0x4a, owner), (10, 0x4e, 14 | 9 << 16), (10, 0x72, 0),
            (10, 0x76, 0), (10, 0x8a, 0), (10, 0x8e, 0), *extra], [(10, x, y) for x, y in cells]
def cellDumps(cells): return [0x72b190 + 6 * (y * 128 + x) for x, y in cells]
def vcancel(name, mode=0x4d, player=(), watch=(), **kw):
    f, l = shell(**kw)
    case(name, 4, 0, mode, fields=f + [(4, 0x13a, mode), (4, 0xb6, 10)], link=l, statuses=[(4, 5, 0xc)],
         player=list(player), watch=[10, *watch], fn=0x40a750, args=[4, mode],
         dumps=cellDumps([(14, 9), (15, 9), (14, 10), (15, 10)]))
vcancel("c4_cancel_vehicle")
vcancel("c4_cancel_vehicle_4f", mode=0x4f)
vcancel("c4_cancel_vehicle_owned", owner=2, player=[(2, 0x38a, 10), (2, 0x38e, 10)])
vcancel("c4_cancel_vehicle_2x2", typ=44, cells=((14, 9), (15, 9), (14, 10), (15, 10)))
vcancel("c4_cancel_vehicle_group", extra=[(10, 0x8a, 5), (5, 0x8e, 10)], watch=[5])
vcancel("c4_cancel_vehicle_built", hp=5)
# 0x494dc0(u) directly: unit 4 relinked on building 14's cell (31, 23) (type 5, class 0, 3 x 3 at (30, 22), exit
# offset (1, 2) + 1 row: (31, 25)) is placed outside by 0x49c070(owner, -1, u, 31, 25, 1).
LEAVE = cellDumps([(31, 23), (31, 25), (30, 25), (32, 25), (30, 26), (31, 26), (32, 26), (30, 24)])
case("c4_leave_building", 4, 0, fields=[(4, 0x4e, 31 | 23 << 16), (4, 0xea, 3)], link=[(4, 31, 23)],
     fn=0x494dc0, args=[4], dumps=LEAVE)
case("c4_leave_exit_taken", 4, 0, fields=[(4, 0x4e, 31 | 23 << 16), (4, 0xea, 3), (5, 0x4e, 31 | 25 << 16)],
     link=[(4, 31, 23), (5, 31, 25)], watch=[5], fn=0x494dc0, args=[4], dumps=LEAVE)
case("c4_leave_none", 4, 0, fields=[(4, 0x4e, 31 | 26 << 16)], link=[(4, 31, 26)], fn=0x494dc0, args=[4], dumps=LEAVE)
# 0x434030(e) directly (mode 10, +0xb6 target), for unit 4 (type 33, side 1) at (11, 9) facing 4. Type 33 carries
# 2 (0x4bc53c), so a unit target goes through the same tests as a vehicle. Unit 10 is moved next to it at (12, 9).
B = [(4, 0x13a, 10), (4, 8, 2)]
ADJ = dict(link=[(10, 12, 9)])
V10 = lambda owner, hp=5: [(10, 0, 43), (10, 4, 2), (10, 0xca, hp), (10, 0x4a, owner), (10, 0x4e, 12 | 9 << 16),
                           (10, 0x72, 0), (10, 0x76, 0), (10, 0x8a, 0), (10, 0x8e, 0), (10, 0xba, 0), (10, 0xbe, 0)]
case("c4_board_unit_far", 4, 0, fields=B + [(4, 0xb6, 10)], watch=[10], fn=0x434030, args=[4])
case("c4_board_unit_adjacent", 4, 0, fields=B + [(4, 0xb6, 10), (10, 0x4e, 12 | 9 << 16), (10, 0xba, 0), (10, 0xbe, 0)],
     watch=[10], fn=0x434030, args=[4], **ADJ)
case("c4_board_unit_full", 4, 0, fields=B + [(4, 0xb6, 10), (10, 0x4e, 12 | 9 << 16), (10, 0xba, 5), (10, 0xbe, 14)],
     watch=[10], fn=0x434030, args=[4], **ADJ)
case("c4_board_target0", 4, 0, fields=B + [(4, 0xb6, 0)], fn=0x434030, args=[4])
case("c4_board_vehicle_adjacent", 4, 0, fields=B + [(4, 0xb6, 10)] + V10(0), watch=[10], fn=0x434030, args=[4], **ADJ)
case("c4_board_vehicle_own", 4, 0, fields=B + [(4, 0xb6, 10)] + V10(1), watch=[10], fn=0x434030, args=[4], **ADJ)
case("c4_board_vehicle_foreign", 4, 0, fields=B + [(4, 0xb6, 10)] + V10(2), watch=[10], fn=0x434030, args=[4], **ADJ)
# 0x4926e0(type, x, y, hp, owner) directly: a type-5 building (3 x 3) at (14, 9) for side 1 deletes the category-6 /
# 7 objects under its footprint with 0x40a1a0, any type (record 60 at (15, 10)); category-7 types 0x13..0x1c also set
# 0x4c6180 = 1 and 0x4c5e6c = 0. The new building is the live head (record 80).
def under(name, cat, typ):
    case(name, 60, 0, fields=[(60, 0, typ), (60, 4, cat), (60, 8, 0), (60, 0x4a, 0), (60, 0x4e, 15 | 10 << 16)],
         link=[(60, 15, 10)], watch=[80], globals=[(0x4c6180, 0), (0x4c5e6c, 1)],
         dumps=[0x4c6180, 0x4c5e6c] + cellDumps([(15, 10), (14, 9)]), dumpHead=True, fn=0x4926e0, args=[5, 14, 9, 30, 1])
under("c4_build_over_special", 7, 0x14)
under("c4_build_over_item", 7, 3)
under("c4_build_over_pile", 6, 0)
# C5. 0x434da0(e) directly: a unit-flags-0x80 type that does not fly posts 0xab to its goal cell (0x434e38).
case("c5_pathset_ab", 4, 0, fields=[(4, 0, 28), (4, 0xe2, 20 + (10 << 16))], fn=0x434da0, args=[4])
case("c5_pathset_flying", 4, 0, fields=[(4, 0, 28), (4, 0xe2, 20 + (10 << 16)), (4, 0x56, 0x200000)], fn=0x434da0, args=[4])
case("c5_pathset_plain", 4, 0, fields=[(4, 0xe2, 20 + (10 << 16))], fn=0x434da0, args=[4])
# 0x498720(e) directly (the mode-0x80 raid arrival): unit 4 relinked at (29, 23) next to building 14 (side 2, 30
# credits); one rand. `fillFree` leaves 0x40a470 no record, so record 0 gets +0x56 bit 0x20 and +0xba = 0.
RAID = dict(fields=[(4, 0x13a, 0x80), (4, 0xb6, 14), (4, 0x4e, 29 | 23 << 16), (4, 0xde, 11 | 9 << 16), (4, 0xba, 0)],
            link=[(4, 29, 23)], player=[(2, 0x2f2, 30)], watch=[0, 14], fn=0x498720, args=[4])
case("c5_raid", 4, 0, **RAID)
case("c5_raid_full", 4, 0, fillFree=True, **RAID)
# C4: the ground-click dispatcher 0x40be80(y, x, player, P) directly, local
# side 1, unit 4 (type 33, side 1, (11, 9)) selected. P packs the screen point ((x - camX)*24 + 20, (y - camY)*24 + 37);
# the probe never rendered, so 0x479820 returns the raw cell head. The markers 0x4c6754 / 0x5c8d54 / 0x4c5e90 /
# 0x4c5e94, the camera, Ctrl 0x4c6190 and Space 0x4c61a4 are seeded and dumped.
GCD = [0x4c6754, 0x5c8d54, 0x4c5e90, 0x4c5e94, 0x743314, 0x743318, 0x4c6190, 0x4c61a4]
def gc(name, x, y, cam=(0, 0), scen=None, sel=(4,), ctrl=0, space=0, player_arg=1, fields=(), link=(), player=(), watch=(),
       local=1):
    P = (((y - cam[1]) * 24 + 37) & 0xffff) << 16 | (((x - cam[0]) * 24 + 20) & 0xffff)
    g = [(0x4c6754, 0), (0x5c8d54, 0), (0x4c5e90, 0), (0x4c5e94, 0), (0x743314, cam[0]), (0x743318, cam[1]),
         (0x4c6190, ctrl), (0x4c61a4, space)]
    d = list(GCD)
    if scen is not None:
        g.append((0x72b192 + 6 * (y * 128 + x), scen)); d.append(0x72b192 + 6 * (y * 128 + x))
    case(name, sel[0], 0, fields=list(fields), link=list(link), player=list(player), watch=[*sel, *watch], local=local,
         select=list(sel), globals=g, dumps=d, fn=0x40be80, args=[y, x, player_arg, P])
gc("c4_gc_ground", 14, 9)
gc("c4_gc_ground_offscreen", 14, 9, cam=(20, 0))
gc("c4_gc_player_arg", 14, 9, player_arg=2)
for v in (0, 8, 9, 0xfb, 0xfc, 0xfe, 0xff): gc(f"c4_gc_scen_{v:x}", 14, 9, scen=v)
E5 = [(5, 0x4a, 2), (5, 0x4e, 14 | 9 << 16)]
gc("c4_gc_enemy_unit", 14, 9, fields=E5, link=[(5, 14, 9)], watch=[5])
gc("c4_gc_enemy_unit_space", 14, 9, space=1, fields=E5, link=[(5, 14, 9)], watch=[5])
gc("c4_gc_enemy_unit_scen", 14, 9, scen=3, fields=E5, link=[(5, 14, 9)], watch=[5])
gc("c4_gc_enemy_unit_allied", 14, 9, fields=E5, link=[(5, 14, 9)], player=[(2, 0x2a6, 1)], watch=[5])
gc("c4_gc_enemy_unit_dying", 14, 9, fields=E5 + [(5, 0x13a, 6)], link=[(5, 14, 9)], watch=[5])
gc("c4_gc_enemy_unit_0b", 14, 9, fields=[(5, 0x4a, 0xb), (5, 0x4e, 14 | 9 << 16)], link=[(5, 14, 9)], watch=[5])
V = lambda owner, hp, extra=(): [(10, 0, 43), (10, 4, 2), (10, 0xca, hp), (10, 0x4a, owner), (10, 0x4e, 14 | 9 << 16),
                                 (10, 0x56, 0), (10, 0xc6, 0), *extra]
gc("c4_gc_neutral_vehicle", 14, 9, fields=V(0, 5), link=[(10, 14, 9)], watch=[10])
gc("c4_gc_neutral_vehicle_full", 14, 9, fields=V(0, 5, [(10, 0xc6, 60)]), link=[(10, 14, 9)], watch=[10])
gc("c4_gc_wreck", 14, 9, fields=V(0, 0), link=[(10, 14, 9)], watch=[10])
gc("c4_gc_foreign_vehicle", 14, 9, fields=V(2, 5), link=[(10, 14, 9)], watch=[10])
gc("c4_gc_own_vehicle_neg", 14, 9, fields=V(1, -1), link=[(10, 14, 9)], watch=[10])
B = lambda owner, hp: [(14, 0x4a, owner), (14, 0xca, hp)]
for hp in (1, 5, 0, 10000): gc(f"c4_gc_own_building_{hp}", 31, 23, fields=B(1, hp), watch=[14])
gc("c4_gc_own_building_entry", 31, 24, fields=B(1, 5), watch=[14])
for hp in (1, 10000): gc(f"c4_gc_enemy_building_{hp}", 31, 23, fields=B(2, hp), watch=[14])
gc("c4_gc_formation", 126, 9, ctrl=1, sel=(4, 10), fields=[(10, 0x4e, 9 | 12 << 16)], link=[(10, 9, 12)])
gc("c4_gc_formation_near", 20, 20, ctrl=1, sel=(4, 10))
# C5: the left release 0x472e60(0, P) directly, local side 1, unit 4
# (type 33, side 1, (11, 9)). The press WORDs 0x4c67c8 / 0x4c67ca = -1 make it a click, WORD 0x4c94b8 = 0, the HUD
# tests pass for sx <= 0x1e8 (the building cases move the camera to (20, 10) for that), and 0x479820 returns the raw cell head (never rendered). The selection voice 0x4497e0 is
# stubbed with `ret`; 0x4940a0 (the status message 0x4c6124 / 0x4c6128) runs.
LCD = [0x4c5e58, 0x4c616c, 0x4c6178, 0x4c6168, 0x4c94b8, 0x4c5f70, 0x4c94c4, 0x4c94cc, 0x4c6124, 0x4c6128,
       0x4c6754, 0x5c8d54, 0x4c5e90, 0x4c5e94, 0x743314, 0x743318, 0x4c6190, 0x4c61a4, 0x4c619c, 0x4c6194, 0x4c6198,
       0x4c6118]
def lc(name, x, y, cam=(0, 0), sel=(4,), shift=0, alt=0, patrol=0, stance=0, fields=(), link=(), player=(), watch=()):
    P = (((y - cam[1]) * 24 + 37) & 0xffff) << 16 | (((x - cam[0]) * 24 + 20) & 0xffff)
    g = [(0x743314, cam[0]), (0x743318, cam[1]), (0x4c67c8, -1), (0x5c6d14, 0), (0x4c5e64, 0), (0x4c5e68, 0),
         (0x4c6118, stance), (0x4c94b8, 0), (0x4c619c, shift), (0x4c6194, alt), (0x4c6198, patrol), (0x4c6190, 0),
         (0x4c61a4, 0), (0x4c6124, 0), (0x4c6128, 0), (0x4c6754, 0), (0x5c8d54, 0), (0x4c5e90, 0), (0x4c5e94, 0)]
    case(name, 4, 0, fields=list(fields), link=list(link), player=list(player), watch=[4, *sel, *watch], local=1,
         select=list(sel), globals=g, dumps=list(LCD), patches=[(0x4497e0, "c3")], fn=0x472e60, args=[0, P])
U10 = [(10, 0x4a, 1), (10, 0x4e, 14 | 9 << 16)]
lc("c5_lc_ground", 14, 9)
lc("c5_lc_own_unit_add", 14, 9, fields=U10, link=[(10, 14, 9)], watch=[10])
lc("c5_lc_own_unit_shift", 14, 9, shift=1, fields=U10, link=[(10, 14, 9)], watch=[10])
lc("c5_lc_selected_ring", 11, 9)
lc("c5_lc_selected_focus", 11, 9, fields=[(4, 0x56, 0x84)])
lc("c5_lc_selected_group", 11, 9, sel=(4, 10), fields=U10, link=[(10, 14, 9)])
lc("c5_lc_enemy_unit", 14, 9, fields=E5, link=[(5, 14, 9)], watch=[5])
lc("c5_lc_enemy_unit_nosel", 14, 9, sel=(), fields=E5, link=[(5, 14, 9)], watch=[5])
lc("c5_lc_enemy_dying", 14, 9, sel=(), fields=E5 + [(5, 0x13a, 6)], link=[(5, 14, 9)], watch=[5])
lc("c5_lc_alt", 14, 9, alt=1, fields=E5, link=[(5, 14, 9)], watch=[5])
lc("c5_lc_stance", 11, 9, stance=1)
lc("c5_lc_vehicle_nosel", 14, 9, sel=(), fields=V(0, 5), link=[(10, 14, 9)], watch=[10])
lc("c5_lc_vehicle_board", 14, 9, fields=V(0, 5), link=[(10, 14, 9)], watch=[10])
lc("c5_lc_vehicle_full", 14, 9, fields=V(0, 5, [(10, 0xba, 20), (10, 0xbe, 21), (10, 0xc2, 22), (10, 0xc6, 23)]),
   link=[(10, 14, 9)], watch=[10])
lc("c5_lc_vehicle_flying", 14, 9, fields=V(0, 5, [(10, 0x56, 0x200000)]), link=[(10, 14, 9)], watch=[10])
lc("c5_lc_vehicle_selected", 14, 9, sel=(10,), fields=V(1, 5), link=[(10, 14, 9)])
for owner, hp in ((1, 5), (2, 5), (1, 0)): lc(f"c5_lc_building_{owner}_{hp}", 31, 23, cam=(20, 10), sel=(), fields=B(owner, hp), watch=[14])
lc("c5_lc_building_reclick", 31, 23, cam=(20, 10), sel=(14,), fields=B(1, 5))
lc("c5_lc_building_with_unit", 31, 23, cam=(20, 10), fields=B(2, 5), watch=[14])
O60 = lambda cat, typ: [(60, 0, typ), (60, 4, cat), (60, 8, 0), (60, 0x4a, 1), (60, 0x4e, 15 | 10 << 16)]
lc("c5_lc_bridge", 15, 10, sel=(), fields=O60(5, 0), link=[(60, 15, 10)], watch=[60])
lc("c5_lc_cat6_11", 15, 10, sel=(), fields=O60(6, 0x11), link=[(60, 15, 10)], watch=[60])
# C6: the death setup 0x44f000(e, 0) of unit 4 with shared +0xae lists (0x44f44b prunes every OTHER member's copy
# with 0x420ff0, then frees e's nodes and zeroes e+0xae). Unit 5 is dying (mode 7); units 4, 5, 10 are side 1.
def squad(name, lists, fields=()):
    members = sorted({m for ms in lists for m in ms})
    slots = [ms for ms in lists for m in ms]
    dumps = [SQUAD + 0x40 * s + 4 * j for s, ms in enumerate(slots) for j in range(2 * len(ms))]
    case(name, 4, 0, fields=[(5, 0x4a, 1), (10, 0x4a, 1), (5, 0x13a, 7), *fields], watch=members, local=1,
         squads=lists, dumps=dumps, fn=0x44f000, args=[4, 0])
squad("c6_death_squad", [[4, 10, 5]])
squad("c6_death_squad_alive", [[4, 10]])
squad("c6_death_squad_single", [[4]])
# Building 14 (side 2) as the shell of a mode-0xb0 order.
def bcancel(name, owner=2, hp=0, mode=0xb0):
    case(name, 4, 0, mode, fields=[(4, 0x13a, mode), (4, 0xb6, 14), (14, 0xca, hp), (14, 0x1e8, 0), (14, 0x4a, owner)],
         statuses=[(4, 5, 0xc)], watch=[14], fn=0x40a750, args=[4, mode],
         dumps=cellDumps([(30, 22), (31, 22), (32, 22), (30, 23), (31, 23), (32, 23), (30, 24), (31, 24), (32, 24)]))
bcancel("c4_cancel_building")
bcancel("c4_cancel_building_neutral", owner=0, mode=0xc3)
bcancel("c4_cancel_building_built", hp=7)

# C7: the map-trigger engine. `triggers` holds the count + 1 records of 0x732 bytes (not
# the count dword, which 0x47f0c0 keeps in a local), put at 0x4f3080 for the run (0x47f0c0 is not run). `steps` run after the "before" dump: [0x424040] compiles, [0x422730]
# ticks, [0x432e7b, e] dispatches e's pending callback as the unit update does (0x432e7b–0x432efa), [0x427040, e]
# removes the entity. `teamDump` adds the team table 0x8ee310 and the probe heap (bump-allocated from 0x1000000, free is a
# ret), walked into pointer-free strings: each slot, and +0xaa / +0xb2 / +0xae of every watched entity.
TRIG = 0x4f3080
def trec(c, a=0, members=(), cat=0, owner=0, count=0, t=0, watch=(), ctr=0, rel=0, side=0, rect=(0, 0, 0, 0),
         b9=0, flag=0, x=0, y=0, b8=0, order=0):
    r = bytearray(0x732)
    r[0], r[1], r[2], r[3] = c, cat, owner, count
    struct.pack_into("<i", r, 4, t)
    for k, w in enumerate(watch): struct.pack_into("<I", r, 8 + 4 * k, w)
    struct.pack_into("<ii", r, 0x260, ctr, rel)
    r[0x4c0] = side
    struct.pack_into("<iiii", r, 0x4c1, *rect)
    r[0x4d1], r[0x4d2], r[0x4d3] = b9, a, flag
    struct.pack_into("<hh", r, 0x4d4, x, y)
    r[0x4d8], r[0x4d9] = b8, order
    for k, m in enumerate(members): struct.pack_into("<I", r, 0x4da + 4 * k, m)
    return bytes(r)
def tcase(name, records, steps, watch, local=1, **kw):
    block = b"".join(records) + bytes(0x732)
    case(name, watch[0], 0, watch=sorted(set(watch)), local=local, triggers=block.hex(), steps=steps, teamDump=True,
         patches=[(0x4497e0, "c3")], **kw)
# The shipped trigger blocks, compiled on level 13 (the compile only writes the members' records).
def shipped_blocks():
    lv = (q.app / "DATA/SCENARIO/LEVELS/LEVELS.DAT").read_bytes()
    out = []
    for n in range(1, 59):
        start, end = struct.unpack_from("<II", lv, 4 + 4 * (n - 1))
        out.append((f"L{n}", lv[start:end]))
    out.append(("HOOMISLE", (q.app / "DATA/NETWORK/HOOMISLE.LVL").read_bytes()))
    for name, b in out:
        p = 107027
        while p + 656 <= len(b) and struct.unpack_from("<I", b, p + 4)[0] == 644: p += 652
        off, hdr = p + 4 + 5, []
        while off <= len(b) - 8:
            sz, ct = struct.unpack_from("<II", b, off)
            if ct and sz > (len(b) - off - 8) // ct: break
            hdr.append((sz, ct)); off += 8 + sz * ct
            if len(hdr) >= 7 and hdr[-7] == (1, 1024) and all(h == (1, 16384) for h in hdr[-6:]):
                n = struct.unpack_from("<i", b, off)[0]
                if n > 0: yield name, b[off + 4:off + 4 + (n + 1) * 0x732]
                break
for name, block in shipped_blocks():
    members = sorted({struct.unpack_from("<I", block, k * 0x732 + 0x4da + 4 * j)[0]
                      for k in range(len(block) // 0x732) for j in range(150)} - {0})
    case(f"c7_compile_{name}", members[0], 0, watch=members, local=1, triggers=block.hex(), steps=[[0x424040]],
         teamDump=True)
# Countdowns 2 and 0 → standing orders (callback 11), ticked four times, then dispatched.
tcase("c7_tick_countdown", [trec(5, 7, [4, 5], ctr=2, order=3), trec(5, 7, [6], ctr=0, order=5)],
      [[0x424040], [0x422730], [0x422730], [0x422730], [0x422730], [0x432e7b, 4], [0x432e7b, 5], [0x432e7b, 6]],
      [4, 5, 6])
# Count of side-2 buildings: type 0 (the 2nd in live order fires; op 1 gets that building's cell), any type with
# count 9 (no fire), category 1 (never counted), flag 130 (op 2 gets the record's tail).
tcase("c7_tick_count_op1", [trec(1, 1, [4, 5], cat=3, owner=2, count=2, t=0, flag=1, x=40, y=40)],
      [[0x424040], [0x422730]], [4, 5])
tcase("c7_tick_count_none", [trec(1, 1, [4], cat=3, owner=2, count=60, t=0x2d, flag=1, x=40, y=40)],
      [[0x424040], [0x422730]], [4])
tcase("c7_tick_count_cat1", [trec(1, 1, [4], cat=1, owner=1, count=1, t=0x68, flag=130, x=40, y=40)],
      [[0x424040], [0x422730]], [4])
tcase("c7_tick_count_op2", [trec(1, 1, [4, 5], cat=6, owner=2, count=3, t=0, flag=130, x=41, y=42)],
      [[0x424040], [0x422730]], [4, 5])
# Area: side 1's unit 6 on the top edge of (6, 6)–(11, 11). The stance tail [8, 2] (b 3), or no tail (action 2:
# the fresh [unit, x, y] list, then callback 3), or no unit in the rectangle.
tcase("c7_tick_area", [trec(7, 6, [62, 63], side=1, rect=(6, 6, 11, 11), b8=3)],
      [[0x424040], [0x422730], [0x432e7b, 62], [0x432e7b, 63]], [62, 63, 6])
tcase("c7_tick_area_bare", [trec(7, 2, [62, 63], side=1, rect=(6, 6, 11, 11))],
      [[0x424040], [0x422730], [0x432e7b, 62], [0x432e7b, 63]], [62, 63, 6])
tcase("c7_tick_area_left", [trec(7, 6, [62], side=1, rect=(4, 9, 11, 14), b8=1)],
      [[0x424040], [0x422730]], [62, 4])
tcase("c7_tick_area_empty", [trec(7, 6, [62], side=2, rect=(6, 6, 11, 11), b8=1)],
      [[0x424040], [0x422730]], [62])
# Engage: a member in mode 1 with a target, or a damaged watched building and the first entity aiming at it.
tcase("c7_tick_engage", [trec(3, 6, [62, 63], b8=1)], [[0x424040], [0x422730], [0x432e7b, 63]], [62, 63, 4],
      fields=[(63, 0x13a, 1), (63, 0xb6, 4)])
tcase("c7_tick_engage_watch", [trec(3, 6, [62, 63], watch=[15, 16], b8=3)], [[0x424040], [0x422730]], [62, 63, 76, 15, 16],
      fields=[(16, 0xca, 100), (76, 0xb6, 16)])
tcase("c7_tick_engage_idle", [trec(3, 6, [62, 63], watch=[15, 16], b8=3)], [[0x424040], [0x422730]], [62, 63, 15, 16])
# Callback 2 (a scripted click by each member; units 4 and 5, unit 10 selected and restored). Flag 1 is the
# targeted order 1 (Shift off / on), 130 the formation 0x82, 0 a ground click with type-7 unit 20's record-0
# write and its old +0xae list unlinked. The camera puts the screen point left of the view (sprite hit 0).
CAM = [(0x743314, 60), (0x743318, 60)]
tcase("c7_route_attack", [trec(5, 1, [4, 5], flag=1, x=20, y=20)],
      [[0x424040], [0x422730], [0x432e7b, 4], [0x432e7b, 5]], [4, 5, 10], select=[10], dumps=[0x4c619c, 0x743314, 0x743318],
      globals=CAM)
tcase("c7_route_attack_shift", [trec(5, 1, [4, 5], flag=1, x=20, y=20)],
      [[0x424040], [0x422730], [0x432e7b, 4], [0x432e7b, 5]], [4, 5, 10], select=[10], dumps=[0x4c619c, 0x743314, 0x743318],
      globals=CAM + [(0x4c619c, 1)])
tcase("c7_route_formation", [trec(5, 1, [4, 5, 6], flag=130, x=30, y=12)],
      [[0x424040], [0x422730], [0x432e7b, 4], [0x432e7b, 5], [0x432e7b, 6]], [4, 5, 6, 10], select=[10],
      dumps=[0x4c619c, 0x743314, 0x743318], globals=CAM)
tcase("c7_route_ground", [trec(5, 1, [20], flag=0, x=40, y=14)],
      [[0x424040], [0x422730], [0x432e7b, 20]], [0, 20, 21, 10], select=[10], squads=[[20, 21]],
      dumps=[0x4c619c, 0x743314, 0x743318], globals=CAM)
# Callback 4 (wander): post 0xe5 and the one-node +0xae list.
tcase("c7_wander", [trec(5, 3, [4, 5])], [[0x424040], [0x422730], [0x432e7b, 4], [0x432e7b, 5]], [4, 5])
# Removal 0x427040 (the end of a death) calls 0x422650: it drops the member; a team is freed with its last member.
tcase("c7_death", [trec(5, 7, [4, 5], ctr=50, order=3), trec(5, 7, [4], ctr=50, order=5)],
      [[0x424040], [0x427040, 4], [0x427040, 5]], [4, 5])


HEAP = 0x1000000
def team_state():
    # The heap length goes through 0x207f80 (0x207fe0 / 0x207ff0 are the malloc / HeapAlloc bump pointers).
    return (dump(0x8ee310, 200) + dump(SQUAD, 0x800) + "movl 0x207fe0,%ecx\nsubl $0x1000000,%ecx\nmovl %ecx,0x207f80\n" + dump(0x207f80, 4)
            + "movl $0x1000000,%esi\nmovl 0x207f80,%ecx\ntestl %ecx,%ecx\njz 2f\n1: lodsb\noutb %al,$0xe9\nloop 1b\n2:\n")


def team_parse(data, at, watch, records):
    table = struct.unpack_from("<50I", data, at); at += 200
    scratch = data[at:at + 0x800]; at += 0x800
    n = struct.unpack_from("<I", data, at)[0]; at += 4
    heap = data[at:at + n]; at += n
    def rd(p, size=4, signed=False):
        for region, start in ((heap, HEAP), (scratch, SQUAD)):
            o = p - start
            if 0 <= o <= len(region) - size: return int.from_bytes(region[o:o + size], "little", signed=signed)
        return None
    def ids(p):
        out = []
        while p and len(out) < 400:
            v = rd(p)
            if v is None: return out + ["?%x" % p]
            out.append(str(v)); p = rd(p + 4)
        return out
    def values(p):
        out = []
        while p and len(out) < 400:
            v, k, nxt = rd(p, signed=True), rd(p + 4), rd(p + 8)
            if v is None: return " ".join(out + ["?%x" % p])
            if k == 0: out.append(f"i{v}")
            elif k == 1: out.append("e[" + ",".join(ids(v & 0xffffffff)) + "]")
            elif k == 2: out.append(f"o{v}")
            elif k == 4: out.append(f"c{rd(v & 0xffffffff, 2, True)},{rd((v & 0xffffffff) + 2, 2, True)}")
            elif k == 5: out.append("n{" + values(v & 0xffffffff) + "}")
            else: out.append(f"k{k}")
            p = nxt
        return " ".join(out)
    teams = []
    for t in table:
        if not t: teams.append(""); continue
        teams.append(f"{rd(t, signed=True)} {rd(t + 4, signed=True)} {rd(t + 0x10, 1)} {rd(t + 0x14, signed=True)} | "
                     f"{values(rd(t + 8))} | {' '.join(ids(rd(t + 0xc)))}")
    lists = {}
    for w in watch:
        rec = bytes.fromhex(records[str(w)])
        aa, ae, b2 = (struct.unpack_from("<I", rec, o)[0] for o in (0xaa, 0xae, 0xb2))
        lists[str(w)] = [values(aa), " ".join(ids(ae)), " ".join(ids(b2))]
    return dict(teams=teams, lists=lists), at


def state(watch, dumps=(), head=False):
    return ("".join(dump(BASE + 640 * w, 640) for w in watch) + dump(0x4b7df0, 4)
            + "movl $1,%ebx\n83: cmpl 0x4b7df0,%ebx\njg 93f\nimull $24,%ebx,%esi\naddl $0x716080,%esi\n"
              "movl $24,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nincl %ebx\njmp 83b\n93:\n"
            + dump(PLAYERS, 1762 * 9) + dump(0x4c5e7c, 4) + dump(0x207004, 8) + dump(0x4c60fc, 4)
            + dump(0x5c4520, 40 * 255)
            + "".join(dump(a, 4) for a in dumps)
            + ("movl 0x4c60fc,%eax\nimull $640,%eax\nleal 0x5c8d60(%eax),%esi\nmovl $640,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
               if head else ""))


def parse(data, at, watch, dumps=(), head=False):
    records = {}
    for w in watch:
        records[str(w)] = data[at:at + 640].hex(); at += 640
    n = struct.unpack_from("<i", data, at)[0]
    rows = [[struct.unpack_from("<i", data, at + 4 + 24 * k + o)[0] for o in (0, 8, 0xc, 0x10)] for k in range(n)]
    at += 4 + 24 * n
    players = data[at:at + 1762 * 9].hex(); at += 1762 * 9
    refresh, msg, duration, head_id = struct.unpack_from("<iIii", data, at); at += 16
    shots = data[at:at + 40 * 255].hex(); at += 40 * 255
    extra = [struct.unpack_from("<i", data, at + 4 * k)[0] for k in range(len(dumps))]; at += 4 * len(dumps)
    result = dict(records=records, rows=rows, players=players, refresh=refresh, notice=[msg, duration], head=head_id,
                  shots=shots)
    if dumps: result["extra"] = extra
    if head: result["headRecord"] = data[at:at + 640].hex(); at += 640
    return result, at


SPEED = struct.unpack("<i", q.get(0x4bbd64, 4))[0]
names = sys.argv[1:]
out = Path(__file__).resolve().parent / "movement/original-post.json"
results = json.loads(out.read_text()) if names and out.exists() else []
results = [r for r in results if r["name"] not in names and r["name"] in [c["name"] for c in CASES]]
for c in CASES:
    if names and c["name"] not in names:
        continue
    speed = c.get("speed", SPEED)
    body = ("movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
            f"movl ${speed},0x4bbd64\npushl ${speed + 1}\nmovl $0x465530,%eax\ncall *%eax\naddl $4,%esp\n")
    for u, off, v in c["fields"]: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
    for side, off, v in c["player"]: body += f"movl ${v & 0xffffffff},{PLAYERS + 1762 * side + off}\n"
    # `squads`: each member of each list gets its own copy of the +0xae node list ({dword entity, dword next}, as
    # 0x4263c0 / 0x420fb0 build it) at SQUAD + 0x40·slot; the nodes are dumped so the checker can follow them.
    for slot, (m, members) in enumerate((m, ms) for ms in c.get("squads", []) for m in ms):
        node = SQUAD + 0x40 * slot
        for k, u in enumerate(members):
            body += f"movl ${u},{node + 8 * k}\nmovl ${node + 8 * (k + 1) if k + 1 < len(members) else 0},{node + 8 * k + 4}\n"
        body += f"movl ${node},{BASE + 640 * m + 0xae}\n"
    for u, time, kind in c["statuses"]:
        body += f"pushl ${kind}\npushl ${time}\npushl ${u}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
    for address, v in c.get("globals", []): body += f"movl ${v & 0xffffffff},{address}\n"
    # 0x470870(id, clearFirst, keepOthers 0, 1, local, no sound) selects entities first.
    for idx_s, u in enumerate(c.get("select", [])):
        cf = 1 if idx_s == 0 else 0
        body += f"pushl $0\npushl ${c['local']}\npushl $1\npushl $0\npushl ${cf}\npushl ${u}\nmovl $0x470870,%eax\ncall *%eax\naddl $24,%esp\n"
    # Cell links: unlink (0x409090) then link (0x408f10), as (id, x, y), after the fields.
    for u, x, y in c.get("unlink", []):
        body += f"pushl ${y}\npushl ${x}\npushl ${u}\nmovl $0x409090,%eax\ncall *%eax\naddl $12,%esp\n"
    for u, x, y in c.get("link", []):
        body += f"pushl ${y}\npushl ${x}\npushl ${u}\nmovl $0x408f10,%eax\ncall *%eax\naddl $12,%esp\n"
    # `fillFree`: every record 1..2047 with category 0 gets category 9, so 0x408b50 finds no free slot.
    if c.get("fillFree"):
        body += ("movl $1,%ebx\n81: imull $640,%ebx,%eax\ncmpl $0,0x5c8d64(%eax)\njne 82f\nmovl $9,0x5c8d64(%eax)\n"
                 "82: incl %ebx\ncmpl $2048,%ebx\njl 81b\n")
    # Calls run before the "before" dump (e.g. 0x42d590 creating shots for a later 0x47aa60 case).
    for fn, *args in c.get("pre", []):
        body += "".join(f"pushl ${v & 0xffffffff}\n" for v in reversed(args)) + f"movl ${fn},%eax\ncall *%eax\naddl ${4 * len(args)},%esp\n"
    D, H = c.get("dumps", []), c.get("dumpHead", False)
    for a, hx in c.get("patches", []): body += "".join(f"movb ${b},{a + k}\n" for k, b in enumerate(bytes.fromhex(hx)))
    if c.get("fmtHook"): body += "".join(f"movb ${v},{0x4a7bb0 + k}\n" for k, v in enumerate(FMT_HOOK))
    if c.get("realRand"): body += "".join(f"movb ${v},{0x4a7970 + k}\n" for k, v in enumerate(REAL_RAND))
    T = team_state() if c.get("teamDump") else ""
    def step_asm(st):
        if st[0] == 0x432e7b:
            r = BASE + 640 * st[1]
            return (f"testl $0x400,{r + 0x56}\njz 49f\nmovl {r + 0xa6},%edx\ntestl %edx,%edx\njz 48f\n"
                    f"pushl {r + 0xaa}\npushl ${st[1]}\ncall *0x4bc2c0(,%edx,4)\naddl $8,%esp\n"
                    f"cmpl $6,{r + 0x13a}\nje 49f\ncmpl $7,{r + 0x13a}\nje 49f\n"
                    f"48: andl $0xfffffbff,{r + 0x56}\nmovl $0,{r + 0xa6}\nmovl $0,{r + 0xaa}\n49:\n")
        return "".join(f"pushl ${v & 0xffffffff}\n" for v in reversed(st[1:])) + f"movl ${st[0]},%eax\ncall *%eax\naddl ${4 * (len(st) - 1)},%esp\n"
    body += (f"movl ${c['local']},0x4b7a70\nmovl $0,0x4c5e7c\nmovl $0,0x207004\nmovl $0,0x207008\n"
             "movl $0,0x207018\nmovl $0,0x20701c\n" + state(c["watch"], D, H) + T
             + ("".join(step_asm(st) for st in c["steps"]) if "steps" in c else "".join(f"pushl ${v & 0xffffffff}\n" for v in reversed(c["args"]))
                + f"movl ${c['fn']},%eax\ncall *%eax\naddl ${4 * len(c['args'])},%esp\n" if "args" in c else
                f"pushl ${c['b'] & 0xffffffff}\npushl ${c['a'] & 0xffffffff}\npushl ${c['msg']}\npushl ${c['e']}\npushl $1\n"
                "movl $0x43c030,%eax\ncall *%eax\naddl $20,%esp\n" if c.get("fn", 0x43c030) == 0x43c030 else
                f"pushl $0\npushl ${c['b'] & 0xffffffff}\npushl ${c['a'] & 0xffffffff}\npushl ${c['msg']}\npushl ${c['e']}\n"
                "movl $0x48c880,%eax\ncall *%eax\naddl $20,%esp\n" if c.get("fn") == 0x48c880 else
                f"pushl ${BASE + 640 * c['e']}\nmovl $0x428670,%eax\ncall *%eax\naddl $4,%esp\nmovl %eax,0x207004\n" if c.get("fn") == 0x428670 else
                f"pushl ${c['a'] & 0xffffffff}\npushl ${c['e']}\nmovl $0x4012c0,%eax\ncall *%eax\naddl $8,%esp\nmovl %eax,0x207004\n" if c.get("fn") == 0x4012c0 else
                f"pushl ${c['b'] & 0xffffffff}\npushl ${c['a'] & 0xffffffff}\npushl ${c['e']}\nmovl $0x490fc0,%eax\ncall *%eax\naddl $12,%esp\nmovl %eax,0x207004\n" if c.get("fn") == 0x490fc0 else
                f"pushl ${c['b'] & 0xffffffff}\npushl ${c['a'] & 0xffffffff}\npushl ${c['e']}\nmovl $0x490360,%eax\ncall *%eax\naddl $12,%esp\nmovl %eax,0x207004\n" if c.get("fn") == 0x490360 else
                f"pushl ${c['a'] & 0xffffffff}\npushl ${c['e']}\nmovl $0x426bb0,%eax\ncall *%eax\naddl $8,%esp\nmovl %eax,0x207004\n" if c.get("fn") == 0x426bb0 else
                f"pushl ${c['e']}\nmovl $0x47bb40,%eax\ncall *%eax\naddl $4,%esp\n" if c.get("fn") == 0x47bb40 else
                f"movl ${c['fn']},%eax\ncall *%eax\n" if c.get("fn") in (0x46caf0, 0x46cb80, 0x46cc10) else
                # Direct calls fn(e, a, b, msg): 0x451700(t, a, flag, unused) and 0x4518d0(e, T, r, a4).
                f"pushl ${c['msg'] & 0xffffffff}\npushl ${c['b'] & 0xffffffff}\npushl ${c['a'] & 0xffffffff}\npushl ${c['e']}\n"
                f"movl ${c['fn']},%eax\ncall *%eax\naddl $16,%esp\n")
             + ("cmpl $0,0x207008\nje 71f\nmovl 0x207010,%eax\nmovl %eax,0x207004\n71:\n" if c.get("fmtHook") else "")
             + state(c["watch"], D, H) + T)
    if "triggers" in c: q.put(TRIG, bytes.fromhex(c["triggers"]))
    data = q.run(body, timeout=600)
    if "triggers" in c: q.put(TRIG, bytes(len(c["triggers"]) // 2))
    before, at = parse(data, 0, c["watch"], D, H)
    if c.get("teamDump"):
        team, at = team_parse(data, at, c["watch"], before["records"]); before.update(team)
    after, at = parse(data, at, c["watch"], D, H)
    if c.get("teamDump"):
        team, at = team_parse(data, at, c["watch"], after["records"]); after.update(team)
    assert at == len(data), (c["name"], at, len(data))
    mode = struct.unpack_from("<i", bytes.fromhex(after["records"][str(c["e"])]), 0x13a)[0]
    print(f"{c['name']}: msg {c['msg']:#x} → mode {mode:#x}, rows {len(before['rows'])} → {len(after['rows'])}, "
          f"refresh {after['refresh']}, notice {after['notice'][0]:#x}")
    results.append(dict(c, before=before, after=after))
results.sort(key=lambda r: [x["name"] for x in CASES].index(r["name"]) if r["name"] in [x["name"] for x in CASES] else 1e9)
out.write_text(json.dumps(results, separators=(",", ":")) + "\n")
