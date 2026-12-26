"""Record a lethal object contact and the dying unit's following frames from WARWIND2.EXE, archive entry 12.

Unit 4 (type 33, category 1) stands at (11,9). A category-6 type-0x1e object (owner 1) is placed on the same
cell at the head of the occupant chain, as in check-unit-effects.py, but in the free slot 80 (the level's
records end at 86, and Core's table is sized by them). The unit gets armor 0 and HP 4, so the first contact
(frame 4, rand 0x4a7970 fixed at 99: damage 99 % 6 + 2 = 5) is lethal: 0x44fb30 → 0x44f000, mode 6 for 200
frames, mode 7, and the removal 0x427040 when +8 reaches 3. Then FRAMES mission frames run as in
check-gather-loop.py. Each VARIANT adds its own setup (see VARIANTS), including global dwords. The guest writes, once before the first
frame and after every frame, 0xee, the 640-byte records of the watched entities, the cell's occupant head, the heads of the variant's extra cells, the four wall-map bytes of its wall cells, the scenery dwords of its scenery cells,
the status rows and players 0–8's 1762-byte records; all 2048 entity records before and after.

Variants with object=False place no object: they record arrivals of orders through 0x42fc60 instead (the unit
update finds an empty path, stops and dispatches its mode). The unload variants use vehicle 3 as "crew" does.

Usage: check-unit-death.py [VARIANT ...] [--frames N]; no variant records them all.
Output movement/original-unit-death-<variant>.bin and unit-death-<variant>.json.
"""
import json
import os
from pathlib import Path
import struct
import sys

os.environ["QEMU_LEVEL"] = "12"
os.environ.setdefault("QEMU_MEMORY", "512")
import qemu_probe as q

BASE, UNIT, OBJ = 0x5c8d60, 4, 80
# The wall connection maps by object type (0x47ef30 loads them from the level).
WALL_MAPS = {0x1d: 0x8c5440, 0x1e: 0x8bd440, 0x1f: 0x8b9440, 0x20: 0x8c9440}
SELECTION_HEAD, SELECTION_COUNT, PORTRAIT, LOCAL = 0x4c5e58, 0x4c616c, 0x4c6178, 0x4b7a70
# Each variant: fields (entity, offset, value), player (side, offset, value), statuses (entity, time, kind)
# added through 0x40a590 after the fields, the local player, the selection (head, count, portrait) and the
# extra entities to watch.
VARIANTS = {
    # Owner 2 against object owner 1: kill and score counters on both sides.
    "base": dict(owner=2),
    # Owner 5 asks for an escape path before the damage; the removal drops its request.
    "escape": dict(owner=5),
    # A neutral victim: no victim accounting.
    "neutral": dict(owner=0),
    # Unit 5 (mode 0x0b with its kind-3 row) and vehicle 3 (HP 90) target unit 4, which has its own kind-0
    # row. (With the retreat flag 0x80 in +0x14e, unit 5 would take standing order 5 and its next update
    # reaches the order dispatch 0x4063d0, task 2.3; the retreat route itself is in the cargo-removal checks.)
    "targeted": dict(owner=2, fields=[(5, 0xb6, UNIT), (5, 0x13a, 0x0b), (3, 0xb6, UNIT),
                                      (UNIT, 0x5a, 1)],
                     statuses=[(5, 300, 3), (UNIT, 300, 0)], watch=[5, 3]),
    # The local player's (2) selected leader.
    "leader": dict(owner=2, local=2, fields=[(UNIT, 0x56, 0x80000081)], player=[(2, 0x37e, UNIT)],
                   selection=(UNIT, 1, UNIT)),
    # Timed effects with rows 0x11 / 0x14 / 0x13 and their +0x48 bits, and stance bit 0x200 in +0x14e.
    "effects": dict(owner=2, fields=[(UNIT, 0x5a, 0x1a0000), (UNIT, 0x48, 0x40c), (UNIT, 0x14e, 0x210)],
                    statuses=[(UNIT, 400, 0x11), (UNIT, 400, 0x14), (UNIT, 400, 0x13)]),
    # Items 22 and 23 carried in +0xba / +0xbe (hidden); cell (11,9) is ground, so they are put down there.
    "cargo": dict(owner=2, fields=[(UNIT, 0xba, 22), (UNIT, 0xbe, 23), (22, 0x56, 0x20), (23, 0x56, 0x20)],
                  watch=[22, 23]),
    # Unit 5, selected and on side 3, fights (+0x56 bit 0x800, a kind-0x10 row for 5 + 0x800 ending after 3
    # frames): the tick sets +0x5a bit 0x10000, and its next update runs 0x407720 (flag cleared, deselected).
    "fighting": dict(owner=2, fields=[(5, 0x4a, 3), (5, 0x56, 0x80000881 - (1 << 32))],
                     statuses=[(5 + 0x800, 3, 0x10)], selection=(5, 1, 5), watch=[5]),
    # Vehicle 3 (type 43, category 2, one slot) at (6,10): 0x44fb30 → 0x44f720.
    "vehicle": dict(victim=3, owner=0),
    # Owned by side 1 (both owner lists hold only it) and carrying unit 1, boarded as 0x43428d leaves a
    # passenger: unlinked from its cell (3,7), +0x56 bits 0x100020 added, in slot +0xba. The object belongs to
    # side 2. Only the death frame: the unloaded passenger then attacks the object in mode 1 (combat, task 2.5);
    # its ID is below the vehicle's, so its own update of that frame ran while it was still aboard.
    "crew": dict(victim=3, owner=1, object_owner=2, unlink=[1], frames=1,
                 fields=[(3, 0xba, 1), (1, 0x56, 0x801000a0 - (1 << 32))],
                 player=[(1, 0x382, 3), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 3)], watch=[1]),
    # As crew, with vehicle 2 also owned by side 1 and in both lists: list A (+0x382, links +0x6a/+0x6e) is
    # 2 → 3 and list B (+0x38a, links +0x72/+0x76) is 3 → 2, so the unlink in 0x49c510 meets a tail in A and a
    # head with a successor in B (the slips at 0x49c94f and 0x49c9bb).
    "lists": dict(victim=3, owner=1, object_owner=2, unlink=[1], frames=1,
                  fields=[(3, 0xba, 1), (1, 0x56, 0x801000a0 - (1 << 32)), (2, 0x4a, 1),
                          (2, 0x6e, 3), (3, 0x6a, 2), (3, 0x76, 2), (2, 0x72, 3)],
                  player=[(1, 0x382, 2), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 2)], watch=[1, 2]),
    # Arrivals without an object. Vehicle 3 (side 1, the only member of both lists, carrying unit 1) is in an
    # unload order with an empty path and still stepping (+0x56 bits 2 | 4 | 0x80000000, +8 = 3, +0xc = 0, saved
    # mode +0x13e = 0x66, target +0xb6 = 77): 0x42ff1b / 0x42ff9e unload around (6,10) and set it neutral.
    "unload_f": dict(victim=3, owner=1, object=False, unlink=[1], frames=60,
                     fields=[(3, 0xba, 1), (1, 0x56, 0x801000a0 - (1 << 32)), (3, 0x56, 0x80000006 - (1 << 32)),
                             (3, 8, 3), (3, 0xc, 0), (3, 0x13a, 0x0f), (3, 0x13e, 0x66), (3, 0xb6, 77)],
                     player=[(1, 0x382, 3), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 3)], watch=[1]),
    "unload_10": dict(victim=3, owner=1, object=False, unlink=[1], frames=60,
                      fields=[(3, 0xba, 1), (1, 0x56, 0x801000a0 - (1 << 32)), (3, 0x56, 0x80000006 - (1 << 32)),
                              (3, 8, 3), (3, 0xc, 0), (3, 0x13a, 0x10), (3, 0x13e, 0x66), (3, 0xb6, 77)],
                      player=[(1, 0x382, 3), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 3)], watch=[1]),
    # Two passengers, unit 1 flagged 0x20000000 in slot 0 and unit 5 in slot 1: only unit 1 leaves (0x49c536),
    # the vehicle stays loaded, so mode 0x0f returns to +0x13e (0x66, whose arrival then sets mode 0) and mode
    # 0x10 ends the order with the passenger aboard.
    "unload_f_kept": dict(victim=3, owner=1, object=False, unlink=[1, 5], frames=60,
                          fields=[(3, 0xba, 1), (3, 0xbe, 5), (1, 0x56, 0xa01000a0 - (1 << 32)), (5, 0x56, 0x100020),
                                  (3, 0x56, 0x80000006 - (1 << 32)), (3, 8, 3), (3, 0xc, 0), (3, 0x13a, 0x0f),
                                  (3, 0x13e, 0x66), (3, 0xb6, 77)],
                          player=[(1, 0x382, 3), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 3)], watch=[1, 5]),
    "unload_10_kept": dict(victim=3, owner=1, object=False, unlink=[1, 5], frames=60,
                           fields=[(3, 0xba, 1), (3, 0xbe, 5), (1, 0x56, 0xa01000a0 - (1 << 32)), (5, 0x56, 0x100020),
                                   (3, 0x56, 0x80000006 - (1 << 32)), (3, 8, 3), (3, 0xc, 0), (3, 0x13a, 0x10),
                                   (3, 0x13e, 0x66), (3, 0xb6, 77)],
                           player=[(1, 0x382, 3), (1, 0x386, 3), (1, 0x38a, 3), (1, 0x38e, 3)], watch=[1, 5]),
    # Unit 4 (side 2) in mode 0x0e carrying items 22 and 23: 0x42ff07 → 0x4293a0 puts them down around it.
    "drop_e": dict(owner=2, object=False, frames=60,
                   fields=[(UNIT, 0xba, 22), (UNIT, 0xbe, 23), (22, 0x56, 0x20), (23, 0x56, 0x20),
                           (UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0x0e)], watch=[22, 23]),
    # The arrival leaves mode 0x0e set (frames 1-4); the next idle visit (frame 5) runs 0x42a30d: 0x4293a0 again,
    # mode 0, +0x14e bit 0x80 cleared. The variant sets that bit so the clear shows.
    "drop_e_idle": dict(owner=2, object=False, frames=20,
                        fields=[(UNIT, 0xba, 22), (UNIT, 0xbe, 23), (22, 0x56, 0x20), (23, 0x56, 0x20),
                                (UNIT, 0x14e, 0x90), (UNIT, 0x13a, 0x0e)], watch=[22, 23]),
    # Mode 0x66 arrives through 0x43027d: mode 0.
    "mode_66": dict(owner=2, object=False, frames=20,
                    fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0x66)]),
}
# Casts by unit 4 (side 2, at (11,9)): the arrival starts the cast (0x42f300, paid from +0x2f2 / +0x31e) with the
# fast byte 0x4c5fa8 set, so the kind-0xc row lasts one frame; the next idle visit runs 0x42c740. Modes 0x50 / 0x51
# take the block at (12,8) from +0x62; 0x52–0x55 the cell the caster faces (+0xea). +0x14e bit 0x80 shows its clear.
# The spawned record is the free slot 80. The "direct" variants skip the start: mode set, +0x5a bit 0x1000 already set, a target that fails the end check.
WALL_AREA = [(12, 8), (13, 8), (12, 7), (11, 8), (12, 9)]
LINE_ROW = [(x, y) for x in range(10, 19) for y in range(6, 11)]
LINE_COL = [(x, y) for x in range(10, 15) for y in range(2, 11)]
def summon(mode, frames, target=8 * 128 + 12, player=()):
    return dict(owner=2, object=False, frames=frames, globals=[(0x4c5fa8, 1)], speed=3,
                player=CAST_PLAYER + list(player), watch=[80], cells=[(12, 8), (13, 8), (12, 9), (13, 9)],
                fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, mode), (UNIT, 0x62, target),
                        (UNIT, 0xea, 2), (UNIT, 0x14e, 0x80)])
def build(kind, at, frames, player=()):
    ax, ay = at or (11, 9)
    area = [(x, y) for x in range(ax - 2, ax + 3) for y in range(ay - 2, ay + 3)]
    return dict(owner=2, object=False, frames=frames, globals=[(0x4c5fa8, 1)], speed=3, move=at,
                player=CAST_PLAYER + list(player), watch=[80], cells=area, scenery=area,
                fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xb0 + kind), (UNIT, 0x14e, 0x80)])
CAST_PLAYER = [(2, 0x2f2, 5000), (2, 0x31e, 10), (2, 0x326, 0), (2, 0x30a, 0)]
def cast(mode, target, facing=0, extra=(), watch=(80,), cells=(), wallcells=(), walls=()):
    return dict(owner=2, object=False, frames=20, globals=[(0x4c5fa8, 1)], player=CAST_PLAYER, watch=list(watch),
                cells=list(cells), wallcells=list(wallcells), walls=list(walls),
                fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, mode), (UNIT, 0x62, target),
                        (UNIT, 0xea, facing), (UNIT, 0x14e, 0x80)] + list(extra))
def direct(mode, target, extra=()):
    return dict(owner=2, object=False, frames=20,
                fields=[(UNIT, 0x13a, mode), (UNIT, 0x62, target), (UNIT, 0x5a, 0x1000), (UNIT, 0x14e, 0x80)] + list(extra))
VARIANTS.update({
    "cast_50": cast(0x50, 8 * 128 + 12, cells=[(12, 8), (13, 8), (12, 9), (13, 9)]),
    "cast_51": cast(0x51, 8 * 128 + 12, cells=[(12, 8), (13, 8), (12, 9), (13, 9)]),
    "cast_52": cast(0x52, 8 * 128 + 12, facing=2, cells=[(12, 9)]),
    "cast_53": cast(0x53, 8 * 128 + 12, facing=4, cells=[(11, 10)]),
    "cast_54": cast(0x54, 8 * 128 + 12, facing=6, cells=[(10, 9)]),
    "cast_55": cast(0x55, 8 * 128 + 12, facing=0, cells=[(11, 8)]),
    # (13,8): the 2 × 2 block test fails. (14,9): not passable for −4 and not the caster's cell.
    "cast_50_blocked": direct(0x50, 8 * 128 + 13),
    "cast_56_blocked": direct(0x56, 9 * 128 + 14),
    # Mode 0x60 (idle body 0x42b511): once +0x5a bit 0x1000 is set, unit 4 becomes type 0x40 (0x4264e0) with its
    # HP share kept (37 of type 33's maximum); local owner, and the computer-player flag (block +8 bit 0).
    # Mode 0xdf (0x430893): +0x102 = 2 makes the type-7 unit 20 (target) stop; +0x102 = 1 leaves it.
    "mode_df": dict(owner=2, object=False, frames=20, watch=[20],
                    fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xdf), (UNIT, 0x102, 2),
                            (UNIT, 0xb6, 20), (20, 0x13a, 0x81)]),
    "mode_df_low": dict(owner=2, object=False, frames=20, watch=[20],
                        fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xdf), (UNIT, 0x102, 1),
                                (UNIT, 0xb6, 20), (20, 0x13a, 0x81)]),
    # Unit update blocks of 0x432a70:
    # regeneration with +0x14e bit 0x800000 (kind-0xd rows, 0x42d4f0);
    "upd_regen": dict(owner=2, object=False, frames=200, fields=[(UNIT, 0xca, 40), (UNIT, 0x14e, 0x800000)]),
    # a type-5 unit next to unit 5 (side 1) carrying item 22 takes it;
    "upd_steal": dict(owner=2, object=False, frames=10, move=(10, 10), watch=[5, 22],
                      fields=[(UNIT, 0, 5), (5, 0xba, 22), (22, 0x56, 0x20)]),
    # mode 0xab turns +0xea by the 0x433f32 rule;
    "upd_mode_ab": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x13a, 0xab), (UNIT, 0xea, 5), (UNIT, 0x56, 0x80000000 - (1 << 32))]),
    # landing (0xac, +8 = 3, flying), 0xae (→ 0xad at +8 = 5) and 0xaf (+8 = 2 down to 0).
    "upd_mode_ac": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x13a, 0xac), (UNIT, 8, 3), (UNIT, 0xea, 1),
                        (UNIT, 0x56, 0x80200000 - (1 << 32))]),
    "upd_mode_ae": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x13a, 0xae), (UNIT, 0x56, 0x80000000 - (1 << 32))]),
    "upd_mode_af": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x13a, 0xaf), (UNIT, 8, 2), (UNIT, 0x56, 0x80000000 - (1 << 32))]),
    # a rallying unit (+0x14e bit 0x400) animates every frame; +0x5a bit 0x40 ends the rally;
    "upd_rally": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x14e, 0x440), (UNIT, 0xb6, 5)]),
    "upd_rally_end": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x14e, 0x400), (UNIT, 0xb6, 5), (UNIT, 0x5a, 0x40)]),
    # a stepping unit over item 22 (category 7, +8 = 1) picks it up;
    "upd_pickup": dict(owner=2, object=False, frames=10, watch=[22],
                       fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (22, 0x4e, 11 | 9 << 16), (22, 0x56, 0),
                               (22, 8, 1)], link=[(22, 11, 9)]),
    # a local unit with +0x116 = 3 (filter 0x10c2) reveals an enemy mine (object 80, type 0x10, +8 = 0x10) within
    # radius 6 (with 2, filter 0x1082 only takes type 0x11);
    "upd_mines": dict(owner=2, object=False, frames=10, local=2, watch=[80],
                      fields=[(UNIT, 0x116, 3), (80, 0, 0x10), (80, 4, 6), (80, 8, 0x10), (80, 0x4a, 1),
                              (80, 0x4e, 13 | 9 << 16)], link=[(80, 13, 9)]),
    # with the owner's +0x32e bit 2, type 0x54 flies (0x432af6).
    # Standing orders through 0x4063d0 (unit 4, owner 2; +0x17e, the mode and +0x182 written directly).
    "so_0e_move": dict(owner=2, object=False, frames=30, fields=[(UNIT, 0x17e, 0x0e), (UNIT, 0x182, 9 * 128 + 14)]),
    "so_0e_end": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x0e), (UNIT, 0x182, 9 * 128 + 14),
                                                               (UNIT, 0x56, 0x40000), (UNIT, 0x13a, 0x45)]),
    "so_0e_wander": dict(owner=2, object=False, frames=30, fields=[(UNIT, 0x17e, 0x0e), (UNIT, 0x14e, 0x4000)],
                         move=(14, 9)) | dict(fields=[(UNIT, 0x17e, 0x0e), (UNIT, 0x182, 9 * 128 + 14), (UNIT, 0x14e, 0x4000)]),
    "so_0f_leader": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x0f), (UNIT, 0x13a, 0x45)],
                         player=[(2, 0x37e, UNIT)]),
    "so_0f_leader_kept": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x0f), (UNIT, 0x13a, 0x45),
                                                                       (UNIT, 0x14e, 0x2000)],
                              player=[(2, 0x37e, UNIT)]),
    "so_0f_other": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x0f), (UNIT, 0x13a, 0x45)]),
    "so_10_move": dict(owner=2, object=False, frames=30, fields=[(UNIT, 0x17e, 0x10), (UNIT, 0x182, 9 * 128 + 14)]),
    "so_10_200": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x10), (UNIT, 0x14e, 0x200),
                                                               (UNIT, 8, 5), (UNIT, 0x1e4, 7)]),
    "so_12_mode0": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x12)]),
    "so_12_other": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x12), (UNIT, 0x13a, 0x45)]),
    "so_13_mode0": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x13)]),
    "so_13_20": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x20)]),
    # +0x1e4 = 0x12: order 0x2d's building search (with +0x1e4 outside 0x12…0x1d the original reads an
    # uninitialised stack dword at 0x40520e).
    "so_13_21": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x21), (UNIT, 0x1e4, 0x12)]),
    "so_13_other": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x45)]),
    "so_14": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x14), (UNIT, 0x13a, 0x45)]),
    "so_15": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x15), (UNIT, 0x13a, 0x45), (UNIT, 0x56, 0)]),
    "so_2b_8": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2b), (UNIT, 0x13a, 8)]),
    "so_2b_0": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2b), (UNIT, 0x13a, 0x45)]),
    "so_2d_1e": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2d), (UNIT, 0x13a, 0x1e)]),
    "so_2d_other": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2d), (UNIT, 0x13a, 0x45)]),
    "so_2e_1e": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2e), (UNIT, 0x13a, 0x1e)]),
    "so_2e_other": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2e), (UNIT, 0x13a, 0x45)]),
    # Training (order 0x13, mode 0x1f): +0x1e4 = 0x12 → building kind 5 (0x4cbd70), building 14 (type 5, side 2).
    # The probe's level load leaves the player list heads at 0, so side 2's building list (+0x392) is building 14
    # alone (+0x76 = 0) on both sides.
    "so_13_train_walk": dict(owner=2, object=False, watch=[14, 5], frames=30, player=CAST_PLAYER + [(2, 0x392, 14)],
                             fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x13),
                                     (UNIT, 0x182, 5), (UNIT, 0x8a, 5)]),
    "so_13_train_at": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)], move=(30, 23),
                           fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x12)]),
    # +0x1e4 = 0x14 → kind 7: no such building, so 0x490b50(e, 0) matches an empty ring cell (training in place).
    "so_13_train_none": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)],
                             fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x14)]),
    # Bit 31 clear: no post, so +0x14e bit 0x8000 stays. Building type 6 (kind 5 accepts it). Two cells west of
    # the 3 × 3 building (30..32, 22..24): not adjacent. A building without health is skipped by the list search.
    "so_13_train_quiet": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)], move=(30, 25),
                              fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x12), (UNIT, 0x56, 0)]),
    "so_13_train_type6": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)],
                              fields=[(14, 0x76, 0), (14, 0, 6), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x12)]),
    "so_13_train_ring": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)], move=(28, 23),
                             fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x12)]),
    "so_13_train_dead": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)],
                             fields=[(14, 0x76, 0), (14, 0xca, 0), (UNIT, 0x17e, 0x13), (UNIT, 0x13a, 0x1f), (UNIT, 0x1e4, 0x12)]),
    "so_2d_20": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x2d), (UNIT, 0x13a, 0x20)]),
    "so_29_row": dict(owner=2, object=False, watch=[14], frames=10, player=[(2, 0x392, 14)], statuses=[(UNIT, 50, 0xa)],
                      fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x29), (UNIT, 0x13a, 0x45)]),
    "so_0f_leader_43": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x0f), (UNIT, 0x13a, 0x43)],
                            player=[(2, 0x37e, UNIT)]),
    "so_2e_20": dict(owner=2, object=False, watch=[14], frames=10, player=CAST_PLAYER + [(2, 0x392, 14)],
                     fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x2e), (UNIT, 0x13a, 0x20)]),
    "so_29": dict(owner=2, object=False, watch=[14], frames=10, player=[(2, 0x392, 14)], fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x29), (UNIT, 0x13a, 0x45)]),
    # The idle bodies 0x42adec / 0x42af52 once the row expired (+0x5a bit 0x400): promotion, or the stat raise
    # 0x425640 (with player 2's +0x34a / +0x34e limits).
    "idle_1f_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x1f), (UNIT, 0x5a, 0x400), (UNIT, 0x17e, 0x2a)],
                         player=[(0, 0x21e, 0)]),
    # Stat 0 at its race-4 cap (4); slot 7 (+0x11e) above the owner's limit while slot 6 (+0x11a) is 0.
    "idle_20_caps": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x20), (UNIT, 0x5a, 0x400), (UNIT, 0x102, 4),
                                                                  (UNIT, 0x11e, 60), (UNIT, 0x11a, 0)],
                         player=[(2, 0x34a, 50), (2, 0x34e, 50)]),
    "idle_20_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x20), (UNIT, 0x5a, 0x400)],
                         player=[(2, 0x34a, 50), (2, 0x34e, 50)]),
    # Small idle bodies: 0x21 (mode = +0x1e4, kind-0xb row), 0x4d (animate), 0x63 (ends at +8 = 7), 0x7f (ends at
    # +8 = 0 with +0x56 bit 0x20), 0xe2 (a type-0x2a unit next to a type-0x28 one pays and absorbs it).
    "idle_21": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x21), (UNIT, 0x1e4, 0x45)]),
    "idle_4d": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x4d)]),
    "idle_63": dict(owner=2, object=False, frames=40, fields=[(UNIT, 0x13a, 0x63), (UNIT, 8, 6)]),
    "idle_7f": dict(owner=2, object=False, frames=20, fields=[(UNIT, 0x13a, 0x7f), (UNIT, 8, 2)]),
    "idle_e2_merge": dict(owner=2, object=False, frames=10, watch=[5], move=(8, 10), player=CAST_PLAYER,
                          fields=[(UNIT, 0, 0x2a), (UNIT, 0x13a, 0xe2), (5, 0, 0x28)]),
    "idle_e2_poor": dict(owner=2, object=False, frames=10, watch=[5], move=(8, 10), player=[(2, 0x2f2, 0)],
                         fields=[(UNIT, 0, 0x2a), (UNIT, 0x13a, 0xe2), (5, 0, 0x28)]),
    # At (10, 10) unit 10 at (11, 11) shares the ring with partner 5, so 0x436510 returns 0.
    # Pre-table bodies: mode 0x43 counts +8 up (the landing at 0x2b is combat, not reached here), 0x44 counts down
    # and ends at 0x28, 0x23 animates (0x48c880 at +8 = 3 is combat, not reached in 2 frames).
    "idle_43": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x43), (UNIT, 8, 0x20)]),
    "idle_44": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x44), (UNIT, 8, 0x2a)]),
    "idle_23": dict(owner=2, object=False, frames=2, fields=[(UNIT, 0x13a, 0x23), (UNIT, 8, 0)]),
    # Mode 0x11 (research): the expired row grants side 2 the resources of 0x4296e0 (+0x326 capped at 5000).
    "idle_11": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x11)]),
    "idle_11_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x11), (UNIT, 0x5a, 0x200), (UNIT, 0x17e, 0x2a)],
                         player=[(2, 0x326, 4000), (2, 0x2f2, 100), (2, 0x2f6, 200)]),
    # Modes 0x12–0x14 (cyber levels) once the kind-0xb row expired (+0x5a bit 0x800): level bits, counts, stats.
    "idle_12_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x12), (UNIT, 0x5a, 0x800), (UNIT, 0x17e, 0x2a), (UNIT, 0x14e, 2)],
                         player=[(2, 0x312, 100), (2, 0x34a, 50), (2, 0x34e, 50)]),
    "idle_12_from3": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x12), (UNIT, 0x5a, 0x800), (UNIT, 0x14e, 4),
                                                                   (UNIT, 0x102, 3), (UNIT, 0x10e, 2), (UNIT, 0x11e, 3), (UNIT, 0x11a, 5)],
                          player=[(2, 0x312, 100), (2, 0x34a, 50), (2, 0x34e, 50)]),
    "idle_13_done": dict(owner=2, object=False, frames=10, speed=3, fields=[(UNIT, 0x13a, 0x13), (UNIT, 0x5a, 0x800), (UNIT, 0xfa, 5)],
                         player=[(2, 0x312, 100)]),
    "idle_14_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x14), (UNIT, 0x5a, 0x800), (UNIT, 0xc2, 7), (UNIT, 0x102, 2)],
                         player=[(2, 0x312, 100), (2, 0x34a, 50), (2, 0x34e, 50)]),
    "idle_15_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x15), (UNIT, 0x5a, 0x800)], player=[(2, 0x312, 100)]),
    "idle_1d_done": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x1d), (UNIT, 0x5a, 0x800), (UNIT, 0x17e, 0x2a)],
                         player=[(2, 0x312, 100)]),
    "idle_1a": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x13a, 0x1a)]),
    "idle_e2_crowded": dict(owner=2, object=False, frames=10, watch=[5], move=(10, 10), player=CAST_PLAYER,
                            fields=[(UNIT, 0, 0x2a), (UNIT, 0x13a, 0xe2), (5, 0, 0x28)]),
    "idle_e2_other": dict(owner=2, object=False, frames=10, watch=[5], move=(8, 10), player=CAST_PLAYER,
                          fields=[(UNIT, 0, 0x2a), (UNIT, 0x13a, 0xe2)]),
    # The world loop's building branch 0x40ce6e on building 14 (type 5 at (30, 22), side 2; the probe's level load
    # leaves the list heads empty, so side 2's +0x392 is set to 14 alone).
    "bld_research": dict(owner=2, object=False, frames=3, watch=[14], player=[(2, 0x392, 14), (2, 0x32a, 1)],
                         fields=[(14, 0x76, 0), (14, 0x72, 0), (14, 0x5a, 0x200), (14, 0x1e4, 0x6b), (14, 0x14e, 0x80000)]),
    "bld_research_34a": dict(owner=2, object=False, frames=3, watch=[14], player=[(2, 0x392, 14), (2, 0x34a, 7)],
                             fields=[(14, 0x76, 0), (14, 0x72, 0), (14, 0x5a, 0x200), (14, 0x1e4, 0x7d)]),
    "bld_remove": dict(owner=2, object=False, frames=3, watch=[14, 15], player=[(2, 0x392, 14), (2, 0x396, 14), (2, 0x36 + 4 * 5, 3)],
                       fields=[(14, 0x76, 0), (14, 0x72, 0), (14, 0x5a, 0x100)]),
    "bld_capture": dict(owner=2, object=False, frames=3, watch=[14], local=2, move=(29, 23),
                        player=[(2, 0x392, 0), (2, 0x326, 4800)], fields=[(14, 0x4a, 10), (14, 0x76, 0), (14, 0x72, 0)]),
    # A neutral unit (5, owner 10) captured by local unit 4 next to it (0x40c9f0 mode 1, message 0x83, 0x427c60).
    "unit_capture": dict(owner=2, object=False, frames=3, watch=[5], local=2, move=(10, 10), fields=[(5, 0x4a, 10)]),
    "bld_produce": dict(owner=2, object=False, frames=3, watch=[14, 80, 0], player=[(2, 0x392, 14)],
                        fields=[(14, 0x76, 0), (14, 0x72, 0), (14, 0, 0x1c), (14, 0x13a, 0xf0), (14, 0x5a, 0x1000)]),
    # The world loop's categories 7 and 8 on record 22 (an item in level 12).
    "item_discard": dict(owner=2, object=False, frames=3, watch=[22, 23], fields=[(22, 0, 0xb)]),
    "item_discard_held": dict(owner=2, object=False, frames=3, watch=[22], fields=[(22, 0, 0xb), (22, 0x56, 0x20), (UNIT, 0xbe, 22)]),
    "item_row_gone": dict(owner=2, object=False, frames=3, watch=[22], fields=[(22, 0x5a, 4)]),
    "item_row_kept": dict(owner=2, object=False, frames=3, watch=[22], fields=[(22, 0x5a, 4)], statuses=[(22, 50, 2)]),
    "eff_1b": dict(owner=2, object=False, frames=6, watch=[22, 23], fields=[(22, 4, 8), (22, 0, 0x1b), (22, 8, 1)]),
    "eff_d": dict(owner=2, object=False, frames=3, watch=[22, 23], fields=[(22, 4, 8), (22, 0, 0xd)]),
    "so_09": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x09), (UNIT, 0x13a, 0x45)]),
    "so_01": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x01), (UNIT, 0x13a, 0x45)]),
    "so_31_wander": dict(owner=2, object=False, frames=40, fields=[(UNIT, 0x17e, 0x31), (UNIT, 0x14e, 0x4000)]),
    # Combat/guard standing orders 0x04, 0x06, 0x07, 0x0b, 0x2c, 0x2f, 0x30.
    "so_04_steal": dict(owner=2, object=False, frames=6, watch=[14, 80], move=(31, 23), player=[(1, 0x2f2, 500)],
                        fields=[(UNIT, 0x17e, 0x04), (UNIT, 0x182, 14), (14, 0x4a, 1)]),
    "so_05_patrol": dict(owner=2, object=False, frames=10,
                         fields=[(UNIT, 0x17e, 0x05), (UNIT, 0x182, 2), (UNIT, 0x62, 0), (UNIT, 0x1e4, 0)]),
    "so_05_explore": dict(owner=2, object=False, frames=10, player=[(2, 0x32e, 2)],
                          fields=[(UNIT, 0x17e, 0x05), (UNIT, 0x182, 2), (UNIT, 0x56, 0x80040000 - (1 << 32))]),
    "so_06_walk": dict(owner=2, object=False, frames=6, watch=[14], move=(28, 23),
                       fields=[(UNIT, 0x17e, 0x06), (UNIT, 0x182, 14)]),
    "so_07_cast": dict(owner=2, object=False, frames=6, speed=3, player=CAST_PLAYER,
                       fields=[(UNIT, 0x17e, 0x07), (UNIT, 0x182, 9 * 128 + 12), (UNIT, 0x62, 9 * 128 + 12)]),
    "so_0b_restore": dict(owner=2, object=False, frames=6,
                          fields=[(UNIT, 0x17e, 0x0b), (UNIT, 0x182, 9 * 128 + 12), (UNIT, 0x186, 0x0e),
                                  (UNIT, 0x18a, 9 * 128 + 14), (UNIT, 0x14a, 0), (UNIT, 0xce, 0), (UNIT, 0x18e, 9 * 128 + 14)]),
    "so_2c_cast": dict(owner=2, object=False, frames=6, speed=3, player=CAST_PLAYER,
                       fields=[(UNIT, 0x17e, 0x2c), (UNIT, 0x182, 9 * 128 + 12), (UNIT, 0x62, 9 * 128 + 12)]),
    "so_2f_convoy": dict(owner=2, object=False, frames=6,
                         fields=[(UNIT, 0x17e, 0x2f), (UNIT, 0x182, 1), (UNIT, 0x62, 0), (UNIT, 0xe4, 0xff)]),
    # Standing orders 0x03 (0x402490), 0x18 (0x405a10), 0x11 (0x403d60), 0x28 (0x406060):
    "so_03_move": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x03), (UNIT, 0x182, 0),
                       (UNIT, 0x56, 0x80000000 - (1 << 32))], globals=[(0x57c680 + 0x6400 * 2, 9 * 128 + 20)]),
    "so_03_arrive": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x03), (UNIT, 0x182, 0),
                         (UNIT, 0x56, 0x80000000 - (1 << 32))], globals=[(0x57c680 + 0x6400 * 2, 9 * 128 + 11)]),
    "so_18_move": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x18), (UNIT, 0x182, 0),
                       (UNIT, 0x56, 0x80000000 - (1 << 32))], globals=[(0x57ed28 + 0x6400 * 2, 9 * 128 + 20)]),
    "so_11_build": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x11), (UNIT, 0x56, 0x80000000 - (1 << 32))],
                        globals=[(0x57c6c0 + 0x6400 * 2, UNIT), (0x57d2b8 + 0x6400 * 2 + 153 * 14, 15),
                                 (0x57d2b8 + 0x6400 * 2 + 153 * 14 + 4, 10)]),
    "so_11_bad": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0x17e, 0x11), (UNIT, 0x56, 0x80000000 - (1 << 32))],
                      globals=[(0x57c6c0 + 0x6400 * 2, UNIT), (0x57d2b8 + 0x6400 * 2 + 153 * 14, 126),
                               (0x57d2b8 + 0x6400 * 2 + 153 * 14 + 4, 126)]),
    "so_11_full": dict(owner=2, object=False, frames=10, player=[(2, 0x392, 0)], fields=[(UNIT, 0x17e, 0x11), (UNIT, 0xba, 1),
                       (UNIT, 0xbe, 1), (UNIT, 0xc2, 1), (UNIT, 0xc6, 1)]),
    "so_28_gather": dict(owner=2, object=False, frames=10, player=[(2, 0x392, 0)], fields=[(UNIT, 0x17e, 0x28)],
                         globals=[(0x579460 + 0x6400 * 2, 1)]),
    "so_28_loaded": dict(owner=2, object=False, watch=[14], frames=10, player=[(2, 0x392, 14)],
                         fields=[(14, 0x76, 0), (UNIT, 0x17e, 0x28), (UNIT, 0xba, 1)],
                         globals=[(0x579460 + 0x6400 * 2, 1)]),
    "so_30_land": dict(owner=2, object=False, frames=10,
                       fields=[(UNIT, 0x17e, 0x30), (UNIT, 0x56, 0x80200000 - (1 << 32))]),
    # Expiry of the owner powers (+0x5a bits 0x10000000…0x80000000, 0x4886e0…0x488d30): the owner's +0x32e bit
    # goes, and a computer side (+0x32e bit 2) loses +0x326.
    "upd_expire_ai": dict(owner=2, object=False, frames=4, fields=[(UNIT, 0x5a, 0x30000000)],
                          player=[(2, 0x32e, 0x30000002), (2, 0x326, 300)]),
    "upd_expire_80": dict(owner=2, object=False, frames=4, fields=[(UNIT, 0x5a, 0x80000000 - (1 << 32))],
                          player=[(2, 0x32e, 0xc0000000 - (1 << 32)), (2, 0x326, 300)]),
    # Auto-engage (0x494f40) → retaliation 0x451700 → group alarm 0x450ed0: unit 4 (side 2) next to enemy unit 5
    # (side 1) at (10, 10) / (9, 10). The original engages unit 10 on frame 1 and attacks (0x42e0f0) at once, so these
    # are not in check-core until the attack chain is ported (task 2.5).
    "engage_alarm": dict(owner=2, object=False, frames=20, watch=[5, 10], move=(10, 10), fields=[(5, 0x4a, 1)],
                         player=[(2, 0x32e, 1)]),
    # Side 1 is the computer side (so the search finds a target) and side 2's leader is unit 4: the AI reaction.
    "engage_ai": dict(owner=2, object=False, frames=20, watch=[5, 10], move=(10, 10), fields=[(5, 0x4a, 1)],
                      player=[(1, 0x32e, 1), (2, 0x37e, UNIT)]),
    # Area damage 0x44e890: a type-0x1d unit with the kill flag explodes at (10, 10) next to enemy unit 5 (9, 10);
    # an enemy mine (object 80, +8 = 0x10) under unit 4 goes off through 0x40a530.
    "area_1d": dict(owner=2, object=False, frames=2, watch=[5, 80], move=(10, 10),
                    fields=[(5, 0x4a, 1), (UNIT, 0, 0x1d), (UNIT, 0x5a, 0x20000)]),
    "area_mine": dict(owner=2, object=False, frames=2, watch=[80, 5, 87],
                      fields=[(80, 0, 0x10), (80, 4, 6), (80, 8, 0x10), (80, 0x4a, 1), (80, 0x62, 5), (80, 0x56, 0),
                              (80, 0x4e, 11 | 9 << 16)], link=[(80, 11, 9)]),
    "upd_fly54": dict(owner=2, object=False, frames=10, fields=[(UNIT, 0, 0x54)], player=[(2, 0x32e, 2)]),
    # Mode 0x80 (0x43031b → 0x498720 / 0x498420): next to unit 5 (side 1) unit 4 takes rand() % 100 + 100 of side 1's
    # +0x2f2 as a hidden type-0xe item (record 80), then heads home (+0xde / +0xe0) in mode 0x81; far from its
    # target (unit 6) it only heads home.
    "raid_hit": dict(owner=2, object=False, frames=10, move=(10, 10), watch=[5, 80], player=[(1, 0x2f2, 5000)],
                     fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0x80), (UNIT, 0xb6, 5)]),
    "raid_far": dict(owner=2, object=False, frames=10,
                     fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0x80), (UNIT, 0xb6, 6)]),
    # Mode 0xad (0x430393): a flying unit arriving on free ground stops, takes mode 0xaf with +8 = 4 and clears
    # +0x56 bit 4 (0x487860 clears it on the marked selected entity first); with unit 4 selected and marked.
    "land_ad": dict(owner=2, object=False, frames=20,
                    fields=[(UNIT, 0x56, 0x80200006 - (1 << 32)), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xad)]),
    "land_ad_selected": dict(owner=2, object=False, frames=20, local=2, selection=(UNIT, 1, UNIT),
                             fields=[(UNIT, 0x56, 0x80200006 - (1 << 32)), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xad)]),
    # Mode 0xe0 (0x430913): unit 4 takes over unit 5 made type 0 (it becomes type 0x18 under side 2); also with
    # unit 4 as the local selection head. Mode 0xe1 (0x430ca0): unit 5 (type 0x18, rider 4 hidden and unlinked,
    # old owner 1 in +0x1e4) releases its rider.
    "takeover_e0": dict(owner=2, object=False, frames=10, watch=[5],
                        fields=[(5, 0, 0), (UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xe0), (UNIT, 0xb6, 5)]),
    "takeover_same": dict(owner=2, object=False, frames=10, watch=[5],
                          fields=[(5, 0, 0), (5, 0x4a, 2), (UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xe0), (UNIT, 0xb6, 5)]),
    # Side 1 has only 150 (below the 199 drawn): the raid takes all of it.
    "raid_poor": dict(owner=2, object=False, frames=10, move=(10, 10), watch=[5, 80], player=[(1, 0x2f2, 150)],
                      fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0x80), (UNIT, 0xb6, 5)]),
    # Over building 14 (type 5, class 0) the flying unit does not land.
    "land_on_building": dict(owner=2, object=False, frames=10, move=(31, 23),
                             fields=[(UNIT, 0x56, 0x80200006 - (1 << 32)), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xad)]),
    "takeover_e0_selected": dict(owner=2, object=False, frames=10, watch=[5], local=2, selection=(UNIT, 1, UNIT),
                        fields=[(5, 0, 0), (UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0), (UNIT, 0x13a, 0xe0), (UNIT, 0xb6, 5)]),
    "release_e1": dict(owner=2, object=False, frames=10, watch=[5], unlink=[4],
                       fields=[(UNIT, 0x56, 0x22), (5, 0, 0x18), (5, 0x4a, 2), (5, 0x1e4, 1), (5, 0x1e8, UNIT),
                               (5, 0x56, 2), (5, 8, 3), (5, 0xc, 0), (5, 0x13a, 0xe1)]),
    "transform_60": direct(0x60, 0, [(UNIT, 0xca, 37)]),
    "transform_local": dict(direct(0x60, 0, [(UNIT, 0xca, 37)]), local=2),
    "transform_ai": dict(direct(0x60, 0, [(UNIT, 0xca, 37)]), globals=[(0x579468 + 0x6400 * 2, 1)]),
    # Walls (0x455a60) at (12,8): alone for 0x56, and for 0x57 next to an object-less offensive wall bit at (13,8)
    # (linked, then given an object). Barriers (0x4553f0): unit 4 (type 33, level 2) makes type 0x20. New records
    # take the free slots 80, 87, 88, … (81–86 belong to the level).
    "cast_56": cast(0x56, 8 * 128 + 12, watch=[80], cells=WALL_AREA, wallcells=WALL_AREA),
    "cast_57": cast(0x57, 8 * 128 + 12, watch=[80, 87], cells=WALL_AREA, wallcells=WALL_AREA,
                    walls=[(0x1e, 13, 8, 4)]),
    "cast_58": cast(0x58, 8 * 128 + 12, watch=[80, 87, 88, 89, 90, 91], cells=WALL_AREA, wallcells=WALL_AREA),
    # Direct: a wall at (12,8) between defensive bits 6 at (13,8) and 4 at (11,8): the center becomes 0xe and
    # (13,8) 0xe, frame 13 in both, which 0x455d70 adjusts by rand() % 2.
    # The line continuation 0x42d1a0: +0x182 is the line's origin. Row 8 toward (16, 8), column 12 toward
    # (12, 4), and the origin itself (+0x62 = −1, no new post).
    "cast_56_line_row": cast(0x56, 8 * 128 + 12, watch=[80, 87, 88, 89], extra=[(UNIT, 0x182, 8 * 128 + 16)],
                             cells=LINE_ROW, wallcells=LINE_ROW) | dict(frames=60),
    "cast_56_line_col": cast(0x56, 8 * 128 + 12, watch=[80, 87, 88, 89], extra=[(UNIT, 0x182, 4 * 128 + 12)],
                             cells=LINE_COL, wallcells=LINE_COL) | dict(frames=60),
    # A category-4 object (record 22) on the step cell (13, 8) ends the line.
    "cast_56_line_blocked": cast(0x56, 8 * 128 + 12, watch=[80, 87, 22], extra=[(UNIT, 0x182, 8 * 128 + 16),
                                 (22, 4, 4), (22, 0x4e, 13 | 8 << 16), (22, 0x56, 0)],
                                 cells=LINE_ROW, wallcells=LINE_ROW) | dict(link=[(22, 13, 8)]),
    "cast_56_line_end": cast(0x56, 8 * 128 + 12, watch=[80, 87], extra=[(UNIT, 0x182, 8 * 128 + 12)],
                             cells=WALL_AREA, wallcells=WALL_AREA),
    "cast_56_link": dict(direct(0x56, 8 * 128 + 12), watch=[80, 87, 88], cells=WALL_AREA, wallcells=WALL_AREA,
                         walls=[(0x1d, 13, 8, 6), (0x1d, 11, 8, 4)]),
    # Direct: caster type 0x31 (level 3) makes type 0x1f; barrier bits 1 at (12,7) and 2 at (13,8) become 5 and
    # 10, frames 0x172 / 0x173, each with a second object.
    # Summons (0x431340 → 0x427630, then 0x42d350 growing the unit 2 HP per step): unit 4 faces east (+0xea 2),
    # target (12,8). Speed 3 sets the arrival's row (0x4c60a0 / 2); the fast byte makes each growth step one frame.
    "summon_59": summon(0x59, frames=240),
    "summon_5b": summon(0x5b, frames=320, player=[(2, 0x2f2, 9000)]),
    "summon_5c": summon(0x5c, frames=40),
    # Type 0x1d: on screen, the draw path 0x40d890 → 0x477620 → 0x428670 advances its +8 every frame (task 2.4),
    # so the camera (0x743314 / 0x743318) is moved away from it.
    "summon_61": dict(summon(0x61, frames=200), globals=[(0x4c5fa8, 1), (0x743314, 100), (0x743318, 100)]),
    "summon_e7": summon(0xe7, frames=220),
    "summon_ee": summon(0xee, frames=40),
    # (14,9) is two columns away: out of reach for facing 2. A shortfall ends the order and the row.
    "summon_far": summon(0x59, frames=10, target=9 * 128 + 14),
    "summon_poor": summon(0x59, frames=10, player=[(2, 0x2f2, 1999)]),
    # The owner is the local side: the grown unit keeps +8 = 0 from 0x49d990 only.
    "summon_local": dict(summon(0x5b, frames=80, player=[(2, 0x2f2, 9000)]), local=2),
    # Facing 6 reaches two columns: (13,9) from (11,9).
    "summon_f6": dict(summon(0x59, frames=10, target=9 * 128 + 13), fields=[(UNIT, 0x56, 2), (UNIT, 8, 3), (UNIT, 0xc, 0),
                      (UNIT, 0x13a, 0x59), (UNIT, 0x62, 9 * 128 + 13), (UNIT, 0xea, 6), (UNIT, 0x14e, 0x80)]),
    # Construction (0x42ef70 → 0x492fe0 / 0x4926e0, then 0x42b7a1 → 0x42be10 / 0x492e00): unit 4, moved to (5,5) or (7,6), builds
    # type 0xa (class 0, 3 x 3 from (4,4), 300 HP) or type 0x24 (from (6,5)) (class 1, 2 x 2, 450 HP: the finished worker
    # leaves through 0x494970). The building is record 80.
    "build_0a": build(0xa, (5, 5), frames=640),
    "build_24": build(0x24, (7, 6), frames=960),
    "build_poor": build(0xa, (5, 5), frames=10, player=[(2, 0x2f2, 100)]),
    # At (11,9) the site test fails (notice 0x800003b9).
    "build_blocked": build(0xa, None, frames=10),
    # Speed 0 without the fast byte: type 9 (200 HP, timer 5): the new building's row is 0x4c609c[5] / 2 = 240
    # frames, each step max(1, 240 / 200) = 1.
    "build_09_slow": dict(build(0x9, (5, 5), frames=700), globals=[], speed=0),
    "cast_58_l3": dict(direct(0x58, 8 * 128 + 12, [(UNIT, 0, 0x31)]), watch=[80, 87, 88, 89, 90, 91, 92, 93], cells=WALL_AREA,
                       wallcells=WALL_AREA, walls=[(0x1f, 12, 7, 1), (0x1f, 13, 8, 2)]),
    # Mode 0x53 with a running 10-frame cast row: the idle visits before its expiry do nothing. (The +0x17e clear
    # is checked by check-cast.py: with a standing order the unit update goes to 0x4063d0, which is not ported.)
    "cast_53_wait": dict(owner=2, object=False, frames=20, watch=[80], statuses=[(UNIT, 10, 0xc)], cells=[(11, 10)],
                         fields=[(UNIT, 0x13a, 0x53), (UNIT, 0xea, 4), (UNIT, 0x14e, 0x80)]),
})


def record(name, variant, frames):
    owner, victim = variant["owner"], variant.get("victim", UNIT)
    x, y = struct.unpack("<hh", q.get(BASE + 640 * victim + 0x4e, 4))
    cell = x + 128 * y
    obj = OBJ if variant.get("object", True) else 0
    watch = [victim] + ([OBJ] if obj else []) + variant.get("watch", [])
    # The object goes in front of the cell's current head (0x1ee is copied in the guest).
    fields = [(victim, 0x4a, owner)] + ([(victim, 0xf2, 0), (victim, 0xca, 4),
              (OBJ, 0, 30), (OBJ, 4, 6), (OBJ, 0x4a, variant.get("object_owner", 1)), (OBJ, 0x56, 0),
              (OBJ, 0x4e, x | y << 16)] if obj else []) + variant.get("fields", [])
    unlink = [(u,) + struct.unpack("<hh", q.get(BASE + 640 * u + 0x4e, 4)) for u in variant.get("unlink", [])]
    setup = dict(unit=victim, object=obj, cell=cell, owner=owner, frames=frames, watch=watch, fields=fields,
                 player=variant.get("player", []), statuses=variant.get("statuses", []), unlink=unlink,
                 local=variant.get("local", 1), selection=variant.get("selection", (0, 0, 0)),
                 globals=variant.get("globals", []), cells=[x + 128 * y for x, y in variant.get("cells", [])],
                 walls=[(t, x + 128 * y, v) for t, x, y, v in variant.get("walls", [])],
                 wallcells=[x + 128 * y for x, y in variant.get("wallcells", [])], speed=variant.get("speed"),
                 scenery=[x + 128 * y for x, y in variant.get("scenery", [])], move=variant.get("move"),
                 link=variant.get("link", []))

    def dump(address, n):
        return f"movl ${address},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    state = "movb $0xee,%al\noutb %al,$0xe9\n" + "".join(dump(BASE + 640 * w, 640) for w in watch) \
        + dump(0x72b190 + 6 * cell, 2) + "".join(dump(0x72b190 + 6 * c, 2) for c in setup["cells"]) \
        + "".join(dump(WALL_MAPS[t] + c, 1) for c in setup["wallcells"] for t in (0x1d, 0x1e, 0x1f, 0x20)) \
        + "".join(dump(0x72b192 + 6 * c, 4) for c in setup["scenery"]) + dump(0x4b7df0, 4) \
        + "movl $1,%ebx\n83: cmpl 0x4b7df0,%ebx\njg 93f\nimull $24,%ebx,%esi\naddl $0x716080,%esi\n" \
          "movl $24,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nincl %ebx\njmp 83b\n93:\n" \
        + dump(0x8ee0de, 1762 * 9)
    body = "movl $0x465cb0,%eax\ncall *%eax\nmovl $0x1000000,0x207fe0\n"
    if setup["speed"] is not None:
        # As the game start does: 0x465530(speed + 1) rescales the timer table 0x4c609c.
        body += f"movl ${setup['speed']},0x4bbd64\npushl ${setup['speed'] + 1}\nmovl $0x465530,%eax\ncall *%eax\naddl $4,%esp\n"
    for u, ux, uy in unlink:
        body += f"pushl ${uy}\npushl ${ux}\npushl ${u}\nmovl $0x409090,%eax\ncall *%eax\naddl $12,%esp\n"
    if obj: body += f"movzwl {0x72b190 + 6 * cell},%eax\nmovl %eax,{BASE + 640 * OBJ + 0x1ee}\n"
    if setup["move"] is not None:
        # Relink the unit at another cell: 0x409090 at the old one, the new position, 0x408f10 at the new one.
        mx, my = setup["move"]
        body += (f"pushl ${y}\npushl ${x}\npushl ${victim}\nmovl $0x409090,%eax\ncall *%eax\naddl $12,%esp\n"
                 f"movl ${mx | my << 16},{BASE + 640 * victim + 0x4e}\n"
                 f"pushl ${my}\npushl ${mx}\npushl ${victim}\nmovl $0x408f10,%eax\ncall *%eax\naddl $12,%esp\n")
    for u, off, v in fields: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
    for u, lx, ly in setup["link"]:
        # Put a record into a cell's chain (0x408f10) after its fields are written.
        body += f"pushl ${ly}\npushl ${lx}\npushl ${u}\nmovl $0x408f10,%eax\ncall *%eax\naddl $12,%esp\n"
    for address, v in setup["globals"]: body += f"movl ${v},{address}\n"
    for t, c, v in setup["walls"]: body += f"movb ${v},{WALL_MAPS[t] + c}\n"
    for side, off, v in setup["player"]: body += f"movl ${v},{0x8ee0de + 1762 * side + off}\n"
    for u, time, kind in setup["statuses"]:
        body += f"pushl ${kind}\npushl ${time}\npushl ${u}\nmovl $0x40a590,%eax\ncall *%eax\naddl $12,%esp\n"
    head, count, portrait = setup["selection"]
    body += (f"movl ${setup['local']},{LOCAL}\nmovl ${head},{SELECTION_HEAD}\nmovl ${count},{SELECTION_COUNT}\n"
             f"movl ${portrait},{PORTRAIT}\n" + (f"movw ${OBJ},{0x72b190 + 6 * cell}\n" if obj else "") + "movl $3,0x5c44bc\n")
    frame = ("incl 0x5c44bc\npushl $0x5c44d0\npushl $1500\npushl $5\nmovl $0x47d9f0,%eax\ncall *%eax\naddl $12,%esp\n"
             "movl $0x40cca0,%eax\ncall *%eax\nmovl $0x47aa60,%eax\ncall *%eax\nmovl $0x49e650,%eax\ncall *%eax\nmovl $0x43a150,%eax\ncall *%eax\n"
             "addl 0x4c5e80,%eax\npushl %eax\nmovl $0x4a7960,%eax\ncall *%eax\naddl $4,%esp\n")
    body += dump(BASE, 640 * 2048) + state
    body += f"movl ${frames},%ebp\n77: pushl %ebp\n" + frame + state + "popl %ebp\ndecl %ebp\njnz 77b\n"
    body += dump(BASE, 640 * 2048)
    data = q.run(body, timeout=3000)
    out = Path(__file__).resolve().parent / "movement"
    (out / f"original-unit-death-{name}.bin").write_bytes(data)
    (out / f"unit-death-{name}.json").write_text(json.dumps(setup) + "\n")

    # Summary: the unit's (type, category, mode, HP) changes, the removal frame and the changed records.
    at = 640 * 2048
    start, changes, last = data[:at], [], None
    for f in range(frames + 1):
        assert data[at] == 0xee, (name, f, at); at += 1
        unit = data[at:at + 640]
        at += 640 * len(watch) + 2 + 2 * len(setup["cells"]) + 4 * len(setup["wallcells"]) + 4 * len(setup["scenery"])
        n = struct.unpack_from("<i", data, at)[0]; at += 4 + 24 * n + 1762 * 9
        key = struct.unpack_from("<ii", unit, 0) + (struct.unpack_from("<i", unit, 0x13a)[0], struct.unpack_from("<i", unit, 0xca)[0])
        if key != last: changes.append((f, key, n)); last = key
    assert at + 640 * 2048 == len(data)
    end = data[at:]
    changed = [i for i in range(2048) if start[640 * i:640 * i + 640] != end[640 * i:640 * i + 640]]
    print(f"{name}: {frames} frames; (frame, (type, cat, mode, hp), status rows):", changes)
    print(f"{name}: records changed:", changed)


args = sys.argv[1:]
frames = 300
if "--frames" in args:
    i = args.index("--frames"); frames = int(args[i + 1]); del args[i:i + 2]
q.put(0x4a7970, bytes.fromhex("b863000000c3"))
q.put(0x47dab0, bytes.fromhex("c3"))
q.put(0x47dc00, bytes.fromhex("c3"))
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 8d1408 8915e07f2000"
                               " 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, bytes.fromhex("e9") + struct.pack("<i", 0x200400 - (0x4488d0 + 5)))
q.put(0x448910, bytes.fromhex("c3"))
# The error report 0x448680 (mode 0x80's "old dinge vermin code") writes to the debug port; it is presentation.
q.put(0x448680, bytes.fromhex("c3"))
q.put(0x44d280, bytes.fromhex("c3"))  # GDI fill of the category-8 type-0xd flash (presentation)
assert q.get(BASE + 640 * OBJ, 640) == bytes(640), "object slot not free"
for name in args or VARIANTS:
    record(name, VARIANTS[name], VARIANTS[name].get("frames", frames))
