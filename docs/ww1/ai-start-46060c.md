# Scenario script setup `0x46060c` (AI profiles, unit flags, unit groups, triggers)

Static outline (2026-12-11), written by an analysis pass over `checks/ww1/WW.disasm.txt`. Nothing here
is checked against the running original yet; each sub-task's differential check is what verifies it.

Source: `checks/ww1/WW.disasm.txt` lines 102674–111640 (`sub_46060c: ; 1 callers`, `0x46060c`–`0x4682dc`):
8,966 instructions plus two padding decodes at `0x4682dd`/`0x4682df` (8,968 lines).
V = verified (instructions read), I = inferred (purpose or meaning only).
Conventions as in `docs/ww1/mission-startup.md`: `T[i]` = `0x5044a0 + i*0x7c`, `U[u]` = `0x4ea7a0 + u*0x78`,
`P[k]` = `0x544122 + (k-1)*0x101`. `B[k]` = AI block `0x580a80 + k*0x7628` (stride V, `0x457936`).
"Unit of T" = `U[T.+2 w]`. `LP` = byte `[0x4b342c]` (local player, I).

**What it is (I, from the instructions):** not a generic AI builder. It is a per-scenario script:
a 75-way switch on a scenario id with 40 hand-written cases. Each case (a) re-initialises AI
blocks with `0x457920(k, profile, flags, c)` for k = 0, 2..6 (and 9, 10 in one case), (b) sets or
clears bits of `U.+0x23` (and once `U.+0x10`) for units found by rectangle scans, (c) gives units
found in a rectangle a shared "group" list (`T.+0x31`, via `0x42b314`) and (d) creates scripted
triggers in the 50-slot table `0x5e0ae0` (`"Too many triggers created!"`, `0x4603c3`), run each
step by `0x4601c8`. The AI-block part is only `0x457920` calls; this routine writes no block
field itself. **No rand:** no call to `0x49a7cc` here or in the static call closure of any
callee (V by call graph; the closures' indirect calls are in the CRT allocator and the fatal-error
dialog `0x41051c`, I).

## 1. Arguments, frame, locals

No register or stack arguments are read (EAX..ECX are overwritten before use; V `0x460615`–`0x46063a`).
Saves EBX ECX EDX ESI EDI EBP, frame `sub esp, 0x6c` (`0x460612`), plain `ret` (8 copies: every case
has its own epilogue; the last case falls into `0x4682d3`).

Locals (V): `[esp]` current thing list (scan result) or list cursor; `[esp+4]` head of the trigger
argument chain being built. Both are zeroed once in the prologue (`0x460617`, `0x46061b`); seven
cases (first chains at `0x4611d2`, `0x461d2c`, `0x462c04`, `0x462f1c`, `0x463299`, `0x463cc5`,
`0x464c09`) rely on that zero instead of re-zeroing. `[esp+8]`..`[esp+0x68]`: one-off destinations
of inline list copies, each used by one case (`+8 +0xc +0x10` case 1, `+0x14` case 2, `+0x18 +0x1c`
case 8, `+0x20` case 11, `+0x24` case 13, `+0x28 +0x2c` case 15, `+0x30`..`+0x44 +0x58 +0x5c +0x60
+0x64 +0x68` case 28, `+0x48`..`+0x54` case 52).

## 2. Control flow (execution order)

**Ph0 `0x46060c`–`0x46061e` (V).** Prologue; `0x460174()`: for each of the 50 slots
`[0x5e0ae0 + 4*i]` that is non-null: free its argument list (`0x45ebd0(tr.+8)`), `tr.+8 = 0`, free
the nodes of its thing list `tr.+0xc`, `tr.+0xc = 0`, free the trigger, slot = 0. Does not touch the
per-thing trigger lists `T.+0x51` (I: the loader clears things).

**Ph1 `0x460623`–`0x460686` (V), all modes.** `L = 0x45ec2c(2, owner 0, subtype 5, x 0..0xbf,
y 0..0xbf)`; for each node: `0x424204(&U.+0x23, 0x100, set)`, free node (`0x4105a8`).

**Ph2 `0x460688`–`0x4606d2` (V). Gate and dispatch.** `[esp] = 0`. If `[0x4b66ec]` is neither 0
nor 2 → return (`0x460699`). `id = dword [0x4b2774 + 0x2c*P[1].+0 + 4*[0x4b66e8]]` (11 dwords per
side byte, indexed by mission); `id-1 > 0x4a` (unsigned) → return; else `jmp [0x4604e0 + 4*(id-1)]`.
No bounds check on the side byte or the mission index (`0x4606a1`–`0x4606c1`).
Table `0x4b2774` from WW.EXE (V, file offset `0x93774`), rows = side 0..3, columns = mission 0..10:

| side | m0 | m1 | m2 | m3 | m4 | m5 | m6 | m7 | m8 | m9 | m10 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 55 | 61 | 66 | −1 |
| 1 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 59 | 64 | 75 | −1 |
| 2 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 56 | 70 | 72 | −1 |
| 3 | 22 | 23 | 24 | 25 | 26 | 27 | 28 | 52 | 63 | 73 | −1 |

The jump table has a case for exactly these 40 ids; the other 35 entries point to `0x4682d3` (V).

**Ph3 cases (V).** Building blocks used by every case:
- **Scan** `S(type, owner, sub, x0, y0, x1, y1)` = `0x45ec2c(EAX type, EDX owner, EBX sub, ECX x0;
  stack y0, x1, y1)`; −1 = any owner/subtype. Inclusive rectangle, y outer, x inner; a new list
  node per distinct thing, pushed at the front (so reverse scan order). Types seen: 1 house,
  2 unit, 5, 6 (I).
- **Flag loop**: walk a scan list, `0x424204(&U.+0x23, mask, op)` (op 1 set, 2 clear), free
  each node (some loops keep the list; see the appendix).
- **Group** `0x42b314(L)`: for each node, `T.+0x31 = 0x45eb10(L)` (a fresh reversed copy of the
  whole list; the old `T.+0x31` is overwritten, not freed), then frees L (`0x415dec`).
- **Arg chain**: `0x45e500(value, kind)` makes a 12-byte node `{+0 value, +4 kind, +8 next}`;
  each new node links to the previous head, so the final list is in reverse creation order. Kinds
  (from the copy table `0x45e51c` and free table `0x45ebb8`, V): 0 and 2 plain value, 1 thing
  list, 3 pointer to 8 bytes, 4 pointer to a word pair (x, y; allocated 4 bytes with
  `0x41056c`), 5 nested chain.
- **Trigger** `0x4603dc(EAX cond, EDX action, EBX args, ECX things; stack c0, c1)`: allocates
  0x12 bytes `{+0 cond, +4 action, +8 args, +0xc things, +0x10 c0, +0x11 c1}`, takes a slot with
  `0x460384` (first null of 50 at `0x5e0ae0`, error dialog and index 0x32 when full), and for every
  thing node: push the slot index on `T.+0x51` (`0x45ea50`), `T.+0x29 = action`, `T.+0x2d = 0`,
  clear `T.+0x10` bit 0x800. The args and thing lists are owned by the trigger. **With ECX = 0 it
  frees the record and returns without taking a slot; the args leak** (`0x4603f1`–`0x4603fa`).
  `0x4601c8` calls `[0x4b6dc4 + 4*cond](args, things, BL=c1)`; actions use
  `[0x4b6e44 + 4*action]`. The level 1 timer check verifies condition 4,
  deferred action 2 and their cleanup. See “Verified health-trigger dispatch
  and consumption” in the [memory map](memory-map.md).
- **Per-thing trigger** `0x460484(EAX cond, EDX action, EBX args, ECX things; stack c)`: for each
  thing node, `0x4603dc(cond, action, 0x45e534(args) /*deep copy*/, [thing], c, 1)` and free the
  node. The caller frees its own args with `0x45ebd0` afterwards.

Per case (address range, instruction count, AI calls as (k, profile, flags, c), scans, groups,
unit-flag work, triggers; T = `0x4603dc`, M = `0x460484`):

| id | side,m | range | n | `0x457920` calls | S / grp | unit flags (owner, rect, op) | trig |
|---|---|---|---|---|---|---|---|
| 1 | 0,0 | 4606da–460a72 | 271 | (0,1,1,0)(2,0,1,0)(3,0,1,0)(4,2,1,0)(5,0,1,0) | 2/1 | o4 (0,0)-(3a,a1) +400 +2000 | 3 M |
| 2 | 0,1 | 460a73–460d8e | 223 | (0,1,1,0)(2,2,1,0)(3,0,1,0)(4,2,1,0)**(5,2,11,0)×2** | 3/2 | o5 sub1 all +400, singleton group if `T.+0x31`=0 | 2 T |
| 3 | 0,2 | 460d8f–46113c | 265 | (0,1..)(2,0)(3,0)(4,0)(5,3,10,1)(6,2,10,0) | 8/4 | o5 (62,76)-(94,a0) +100 | 3 T |
| 4 | 0,3 | 46113d–4614b5 | 243 | (0,1)(2,0)(3,3)(4,0)(5,0) | 13/11 | – | 2 T |
| 5 | 0,4 | 4614b6–46183c | 233 | (0,1)(2,0)(3,2)(4,0)(5,0) | 11/6 | o3 two rects +200; o0 all sub≠0xa +200 | 1 T |
| 6 | 0,5 | 46183d–461a33 | 143 | (0,1)(2,0)(3,0)(4,2)(5,0) | 4/3 | – | 1 T |
| 7 | 0,6 | 461a34–461bd3 | 117 | (0,1)(2,0)(3,0)(4,2)(5,2) | 2/0 | – | 1 T |
| 8 | 1,0 | 461bd4–461f8d | 271 | (0,1)(2,0)(3,0)(4,2)(5,2) | 6/2 | o5 all +400 (+singleton groups); o4 4 rects +400 | 1 T |
| 9 | 1,1 | 461f8e–4628ef | 688 | (0,1)(2,0)(3,0)(4,2)(5,0) | 11/0 | o4 all: **`U.+0x10 w = 2`** (`0x462746`), −100; o4 (25,0)-(9d,a) +100 | 8 T, 1 M |
| 10 | 1,2 | 4628f0–462b1e | 158 | (0,1)(2,0)(3,2)(4,0)(5,3,1,1) | 7/3 | o0 sub 0xb all +100 | 1 T |
| 11 | 1,3 | 462b1f–462e3f | 231 | (0,1)(2,2,**0**,0)(3,0)(4,0)(5,2) | 5/0 | o2 all +100 | 3 T |
| 12 | 1,4 | 462e40–46301a | 139 | (0,1)(2,0)(3,0)(4,2)(5,0) | 3/0 | o2 (0,0)-(3a,32) +100; o0 sub 0xb all +200 | 1 T |
| 13 | 1,5 | 46301b–4632d5 | 184 | (0,1)(2,0)(3,0)(4,2)(5,0)**(9,3,1,1)(a,0,1,0)** | 11/11 | – | 1 T |
| 14 | 1,6 | 4632d6–4636c6 | 286 | (0,1)(2,2)(3,0)(4,0)(5,0) | 22/21 | – | 1 T |
| 15 | 2,0 | 4636c7–463b3d | 335 | (0,1)(2,2)(3,2)(4,0)(5,0) | 6/2 | o3 all +100 | 4 T |
| 16 | 2,1 | 463b3e–463bd0 | 43 | (0,1)(2,0)(3,3,1,1)(4,0)(5,0) | 1/1 | – | – |
| 17 | 2,2 | 463bd1–463e43 | 177 | (0,1)(2,0)(3,0)(4,0)(5,2) | 3/1 | o5 (6e,0)-(9c,23) +100 | 2 T |
| 18 | 2,3 | 463e44–46403e | 133 | (0,1)(2,0)(3,2)(4,0)(5,0) | 10/10 | – | – |
| 19 | 2,4 | 46403f–464119 | 63 | (0,1)(2,2)(3,0)(4,0)(5,0) | 1/0 | o0 all sub≠0xa +200 | – |
| 20 | 2,5 | 46411a–464506 | 256 | (0,1)(2,2)(3,3)(4,0)(5,0) | 17/15 | o2 all +400 | 1 T |
| 21 | 2,6 | 464507–46471c | 153 | (0,1)(2,2)(3,0)(4,0)(5,0) | 12/12 | – | – |
| 22 | 3,0 | 46471d–4649b2 | 192 | (0,1)(2,2)(3,0)(4,0)(5,0) | 4/1 | o2 all +400 | 2 T |
| 23 | 3,1 | 4649b3–464acf | 73 | (0,1)(2,0)(3,2)(4,0)(5,0) | 4/4 | – | – |
| 24 | 3,2 | 464ad0–464c7a | 121 | (0,1)(2,2)(3,0)(4,2)(5,0) | 4/3 | o3 all +100 | 1 T |
| 25 | 3,3 | 464c7b–464da6 | 73 | (0,1)(2,2)(3,2)(4,2)(5,0) | 4/4 | – | – |
| 26 | 3,4 | 464da7–4651c6 | 291 | (0,1)(2,2)(3,0)(4,0)(5,0) | 16/14 | – | 2 T |
| 27 | 3,5 | 4651c7–4654b4 | 203 | (0,1)(2,2)(3,0)(4,0)(5,0) | 15/14 | o0 sub 0xb all +200 (sub≠0xa test is dead) | – |
| 28 | 3,6 | 4654b5–465ad5 | 460 | (0,1)(2,2)(3,2)(4,2)(5,0) | 23/16 | – (merged o2+o3, o3+o4 groups) | 1 T |
| 55 | 0,7 | 465ad6–465b41 | 33 | (0,1)(2,4,1,1)(3,4,1,1)(4,4,1,1)(5,0) | – | – | – |
| 61 | 0,8 | 465b42–465bad | 33 | (0,1)(2,2)(3,2)(4,2)(5,0) | – | – | – |
| 66 | 0,9 | 465bae–465c16 | 33 | (0,1)(2,2)(3,2)(4,0)(5,0) | – | – | – |
| 59 | 1,7 | 465c17–465cce | 53 | (0,1)(2,2)(3,2) only | 1/0 | o0 all sub≠0xa +200 | – |
| 64 | 1,8 | 465ccf–465f31 | 178 | (0,1)(2,4,1,1)(3,0)(4,0)(5,0) | 5/0 | – | 2 T |
| 75 | 1,9 | 465f32–466811 | 630 | (0,1)(2,2)(3,0)(4,0)(5,0) | 15/0 | o0 all +200; o2 all +200 | 8 T |
| 56 | 2,7 | 466812–466aa4 | 191 | (0,1)(2,4,1,1)(3,4,1,1)(4,0)(5,0) | 7/0 | o2 3 rects +400 | 1 T |
| 70 | 2,8 | 466aa5–46741b | 680 | (0,1)(2,2)(3,0)(4,2)(5,0) | 29/12 | o2 sub 0x10..0x13 in 4 rects, any sub in (0,98)-(2a,bf): +200 | – |
| 72 | 2,9 | 46741c–4675f0 | 125 | (0,1)(2,3,1,1)(3,4,10,1)(4,0)(5,0) | 5/3 | o3 all +100; o0 sub 4 all +200 | – |
| 52 | 3,7 | 4675f1–467ef7 | 641 | (0,**0**,1,0)(2,2)(3,2,11,0)(4,0)(5,0) | 29/28 | o3 all −100 +400 | 4 T |
| 63 | 3,8 | 467ef8–46816e | 181 | (0,1)(2,4,1,1)(3,0)(4,0)(5,0) | 3/0 | o2 (9b,7)-(9c,9) +200 | 2 T |
| 73 | 3,9 | 46816f–4682dc | 105 | (0,1)(2,6,1,1)(3,5,1,1)(4,4,1,1)(5,0) | 2/0 | o2 (e,46)-(1f,6a) +400; o2 (13,af)-(21,be) +2000 +400 | – |

(Unlisted flags/c in the AI column are 1 and 0. Numbers are hex except id, n and counts.)
Every scan with type ≠ 2, every group, list merge and trigger is listed in the appendix.

**Ph4 `0x4682d3` (V).** `add esp, 0x6c`, restore, `ret`.

Call sites in order: one `0x460174`; then per case the `0x457920` calls first, then scans,
flag loops, groups and triggers in the order of the appendix. No rand anywhere (§0).

## 3. Direct callees (15; calls here / `; N callers`)

| Callee | Insns | Here / callers | Purpose |
|---|---|---|---|
| 45ec2c | 67 | 325 / 325 | rect scan → deduplicated thing list (V); only caller is this routine |
| 45e500 | 16 | 266 / 303 | new arg node `{EAX, EDX, 0}` via `0x41056c(0xc)` (V) |
| 42b314 | 21 | 204 / 206 | group: `T.+0x31 = copy(L)` per member, free L (V) |
| 457920 | 263 | 202 / 207 | init AI block k (V summary below; needs its own outline) |
| 424204 | 12 | 57 / 700 | `[EAX]` op EDX: BL 1 or, 2 and-not, else xor (V; ported) |
| 4603dc | 52 | 56 / 58 | create trigger (V, §2) |
| 4105a8 | 2 | 47 / 192 | `jmp 0x49a486` = free (V/I) |
| 41056c | 29 | 36 / 177 | calloc: `0x49a397` + zero; fatal dialog on failure (V) |
| 45eb10 | 37 | 5 / 7 | copy a thing list, reversed (V) |
| 460484 | 112 | 4 / 4 | one trigger per thing with copied args (V, §2) |
| 45ebd0 | 39 | 4 / 31 | free an arg chain by kind (V) |
| 45ea50 | 23 | 4 / 20 | push value EDX on list `*EAX` (V) |
| 423e58 | 142 | 2 / 237 | thing of type AL covering cell (DL x, BL y) (V; ported, `passability.hpp`) |
| 49a486 | 50 | 1 / 63 | free (CRT, I) |
| 460174 | 33 | 1 / 2 | free all triggers (V, Ph0) |

Second level (V unless marked): `0x45ec2c` → 423e58, 45ea84 (13, find value in list), 45ea50.
`0x4603dc` → 460384 (37, slot alloc), 45ea50, 424204. `0x460484` → 45e534 (181, deep copy by kind),
4603dc. `0x42b314` → 45eb10, 415dec (11, free list).
`0x457920(EAX k, EDX profile, BL flags, CL c)` (read, V): `B[k].+0x727a/+0x727e = 0xc0`,
`+0x7282 = 0x80`; for 6 groups (table `0x4b7ad4`, stride 0x10) × 35 word thing slots:
clear bit 0x2000000 of `U.+0x23` of the stored thing, zero the slot; `B.+4 = k`;
`B.+0 = 0x47846c(k, profile)` (copies 0x9c bytes of profile table `0x4b7d3c + 0x9c*profile` into
the block; profile ∉ {0,1} and `P[k].+0x70` ≠ 0 → `U.+0x61 = 0xf` of that unit; k 1..8 →
`0x4793c8(k)`); `B.+0x708a = B.+0x70c7 = 0`, byte `B.+0x7089 = 0`, byte `B.+8 = flags`; zero
0x4800 bytes at `B+9`, 0x2400 at `B+0x4809`, 0x480 at `B+0x6c09`; `B.+0x75f0 = 0`; 13 dwords at
`B+0x7093` and `B+0x75f4` = −1; k 1..8, 9, 11: `P[k].+0x72 |= 8, &= ~4`; k 9/11 with
`P[k].+0x70 = 0` and `P[k].+0 ≤ 3`: new thing `0x42c75c(0xc/0x16/0x20/0x2a by side, 2, …)`,
`0x4253ec`, `T.+0x10 |= 0x20`, `P[k].+0x70 =` it; network (`[0x4b66ec]` = 1, not reached from here)
unit-flag walk; `0x4938c8(k, c)`: byte `B.+0x75ef = c`. Callees 47846c (66), 4793c8 (58),
42c75c (236), 4253ec (110, ported), 4938c8 (4). Case 13 calls it with k = 9 and so may create
a thing (I: only when `P[9].+0x70` is 0).

## 4. Globals

| Address | Access | Where |
|---|---|---|
| `0x5e0ae0` (50 dwords) | R/W trigger slots | 460174, 460384 via 4603dc |
| heap | alloc/free | 41056c / 4105a8, 49a486 everywhere |
| `0x4b66ec` | R | 46068a (gate) |
| `0x544122` (P[1].+0) | R | 4606a1 |
| `0x4b66e8` | R | 4606bc |
| `0x4b2774` table | R | 4606c1 |
| `0x4604e0` jump table | R | 4606d2 |
| `0x4b342c` LP | R | 31 sites (arg nodes, e.g. 460b93) |
| `0x544192` (P[1].+0x70 w) | R | 464f14, 464f54 (case 26), 467745, 467782 (case 52) |
| `T.+0` subtype | R | 4617ee, 4640cb, 465466, 465c80 (`== 0xa` skip) |
| `T.+2` record | R | 58 sites (unit of T) |
| `T.+4`, `T.+6` (as signed words) | R | 464f25, 464f62, 467755, 467790 |
| `T.+0x31` | R | 460d4a, 461c91; W via 42b314 |
| `T.+0x29 +0x2d +0x51`, `T.+0x10` bit 0x800 | W | via 4603dc |
| `U.+0x23` | W | via 424204 (57 sites) and 457920 |
| `U.+0x10` w | W | 462746 (case 9) |
| AI blocks `0x580a80`…, `P[k].+0x70/+0x72`, `U.+0x61` | W | via 457920 |
| thing map `0x4f1f28`, `T.+1 +0xe +0x18`, `HT` `0x4b5e53/54` | R | via 45ec2c/423e58 |

## 5. Proposed split (dependency order)

All sub-tasks are rand-free. Heap pointers differ between runs, so every dump must walk lists
structurally (order and values), never compare addresses. Stop point for the whole routine:
the return to `0x41fba3` in `0x41f64c`, on each campaign level with its side/mission, plus two
network maps (gate: nothing after Ph1).

1. **List and heap primitives:** 41056c, 4105a8/49a486, 45e500, 45ea50, 45ea84, 45eb10,
   415dec, 45e534, 45ebd0. Port as an owned node model. Check: build/copy/free sequences in the
   guest; dump list contents and order (reversal by 45eb10 and the inline copies matters).
2. **Rect scan `0x45ec2c`** (on ported 423e58). Check: every distinct scan tuple of the appendix
   on its level; dump list order. Also Ph1.
3. **Groups `0x42b314`.** Check: `T.+0x31` list of every thing.
4. **Triggers:** 460384, 4603dc, 460484, 460174. Check: the 50 slots (cond, action, c0, c1, args
   by kind with pointed data, thing list), and per thing `T.+0x29 +0x2d +0x51` (list order)
   and `T.+0x10`. Include the ECX = 0 path and a full table.
5. **AI block init `0x457920`** with 47846c, 4793c8, 42c75c, 4938c8: outline first (not read:
   4793c8, 42c75c, 47a32c). Shared with `0x41f64c` step 6. Check: all 13 blocks (0x7628 each),
   `P[k].+0x70 +0x72`, `U.+0x61 +0x23`, things created for k 9/11.
6. **`0x46060c` Ph0–Ph2** (prologue, Ph1, gate, table, dispatch). Check: Ph1 flags; for each
   side/mission the chosen case (a breakpoint at the case target suffices).
7. **Cases, four tasks by side** (side 0: ids 1–7, 55, 61, 66; side 1: 8–14, 59, 64, 75;
   side 2: 15–21, 56, 70, 72; side 3: 22–28, 52, 63, 73), each a data table driving 1–5. Check:
   per level, full dump of trigger slots, `T.+0x29/+0x2d/+0x31/+0x51/+0x10`, `U.+0x10/+0x23`,
   AI blocks. Mutants: drop one flag op, swap two scan rectangles, reverse a group list.

## 6. Open questions and quirks (keep them)

- **Null dereference on empty lists (V):** inline "append list B to A" walks `A.+4` without a
  null test: `0x461ae9` (case 7, A = o4 units in (a9,72)-(b5,7b)), `0x462a72` (case 10, A = type-6
  things in (d,3)-(19,10)), `0x463791` (case 15, A = type 5 sub 1 o0, whole map). An empty A
  reads address 4 (crash in the original). Case 28 appends a copy to the inline copy of A.
- **Uninitialised reads (V):** inline copy loops write their destination local only inside the
  loop (`0x460804`→`[esp+8]`, `0x460836`→`+0xc`, `0x4608e2`→`+0x10`, `0x461cfd`→`+0x1c`,
  `0x463272`→`+0x24`, `0x4655ab`→`+0x34`, `0x46568b`→`+0x38`, `0x467721`→`+0x48`, `0x467853`→`+0x4c`,
  `0x467960`→`+0x50`, `0x467a6d`→`+0x54`, and register copies at `0x465839`, `0x4659a3`, `0x4659f0`).
  If the scan is empty, the following `0x42b314`/`0x4603dc` gets stale stack data.
- **Cell lookups without check (V):** case 2 builds its thing list from `0x423e58(2, 0xad, 7)` and
  `(2, 0xad, 9)` (`0x460aff`, `0x460b1f`) and pushes the result even when it is 0, so T[0]
  can get a trigger.
- **P[1].+0x70 = 0 (V):** cases 26 and 52 read T[0]'s x/y as trigger arguments then.
- Case 2 calls `0x457920(5, 2, 0x11, 0)` twice (`0x460ad0`, `0x460ae8`). Case 59 sets up only
  k = 0, 2, 3. Case 27's subtype-0xa skip cannot fire (scan is subtype 0xb).
- **Dead scans (leaked lists, V):** results stored to `[esp]` and overwritten: `0x465d48`,
  `0x465f00`, `0x465f20` (case 64), `0x466693`, `0x4666b3`, `0x4666d9`, `0x4666ff`, `0x46671f`
  (case 75). Case 28's merge inputs and the `0x4603dc` ECX = 0 args also leak. Only heap state
  differs; no game state.
- `0x460384` when all 50 slots are used: error dialog (`0x41051c(1, …)`) and index 0x32, which
  `0x4603dc` still pushes on `T.+0x51` without storing the trigger (I: if the dialog returns).
- The dispatch reads `0x4b2774` without bounds checks: side byte > 3 or mission ≥ 11 reads past
  the row or table (`0x4606c1`).
- Unknown: most condition and action handlers (`0x4b6dc4`, `0x4b6e44`), the full meaning of arg kinds 2 and 3,
  thing types 5 and 6, and of `U.+0x23` bits 0x100/0x200/0x400/0x2000; why Ph1 runs before the
  network gate.

## Appendix: groups, merges and triggers per case (V unless marked)

Rect = (x0,y0)-(x1,y1), hex. `o` owner, `s` subtype. Args in list order (head first); `LIST` =
kind-1 thing list, `XY` = kind-4 word pair, `n:2` = value n of kind 2. Thing lists are `[esp]` (the
case's last unit scan) unless noted. c0/c1 = `+0x10/+0x11`.

Groups (each = `0x42b314(S(2, o, s, rect))`): 1: copy `[esp+8]` of o4 (60,30)-(88,a6). 2: o0 s0xb
(a0,a7)-(b4,b9). 3: o0 s0xb (51,5)-(60,d),
(b,7)-(15,f), (5,4a)-(9,51), (af,4e)-(be,be). 4: o3 ×9 + o0 s0xb (b2,12)-(b7,19), (9a,4)-(a2,f).
5: o3 ×6 (`0x4616c1`–`0x4617b9`). 6: o0 s0xb ×3. 10: o0 s0xb (4,0)-(1e,19); o5 (70,0)-(96,19); o3 (37,50)-(9d,ac). 13: o9 ×3,
o4 ×7 (`0x4630bd`–`0x463239`), and the trigger's source list (`0x4632c7`). 14: o2 ×21 (`0x46334f`–`0x4636b8`). 16: o3 (71,55)-(b5,ac). 17: o0 s0xb
(61,87)-(77,91). 18: o3 ×10. 20: o3 ×15. 21: o2 ×12. 22: o2 (78,8)-(80,c). 23: o3 ×4. 24: o2 ×3.
25: o4 ×4. 26: o2 ×14. 27: o2 ×14. 28: o2/o3/o4 ×16, four of them merged copies of an o2+o3 or
o3+o4 pair over the same rectangle (`0x4655cc`, `0x4656ac`, `0x465747`, `0x465848`). 70: o2 ×12.
72: o3 ×3. 52: o2 ×28 (four of them, `0x467740` `0x467875` `0x467982` `0x467a8f`, are copies of the
lists used as trigger things). 2, 8: singleton groups.

| Site | Case | cond/act | c0,c1 | Args | Things / note |
|---|---|---|---|---|---|
| 4608c4 | 1 | M 4/9 | 1 | [4:2 100 1] | copy `[esp+0xc]` of o4 (60,30)-(88,a6) |
| 460989 | 1 | M 4/2 | 1 | [2:2 8c bf 0] | the scan list itself |
| 460a55 | 1 | M 7/8 | 0 | [4 XY(0,be) XY(bf,bf) 5:2] | copy `[esp+0x10]` |
| 460bdd | 2 | 1/2 | 1,1 | [1 LP 2 ff 1:2] | cells (ad,7),(ad,9) |
| 460cb9 | 2 | 1/2 | 1,1 | [2 LP 7 ff 1:2] | o4 (2a,62)-(2b,63) |
| 460edd | 3 | 1/2 | 1,1 | [2 LP a ff 1:2] | o6 (92,24)-(99,2b) |
| 460fb6 | 3 | 1/2 | 1,1 | [2 LP f ff 1:2] | o6 (84,5)-(89,a) |
| 46109b | 3 | 3/2 | 1,1 | [LIST 1:2], LIST = houses o5 (62,76)-(94,a0) | o5 units same rect |
| 461266 | 4 | 1/2 | 1,1 | [2 LP 8 ff 1:2] | o3 (7a,a0)-(8f,ae) |
| 461459 | 4 | 5/4 | 0,0 | [0 64 3:2] | o3 (14,2c)-(4d,6f) |
| 4615b4 | 5 | 6/2 | 1,1 | [LIST 1:2], LIST = type 6 (c,73)-(12,78) | o0 s7 (6,64)-(23,84) |
| 461a25 | 6 | 7/9 | 1,1 | [LP XY(32,b3) XY(36,b6) 4:2 100 1] | o4 (18,a8)-(44,bd) |
| 461bc5 | 7 | 7/2 | 1,1 | [LP XY(90,8f) XY(97,9a) 1:2] | o4 (a9,72)-(b5,7b) + o5 (7a,a3)-(86,ab) |
| 461dc0 | 8 | 1/2 | 1,1 | [2 LP 5 ff 1:2] | copy of o4 (19,35)-(1f,3a), also grouped |
| 4620cb…4626f4 | 9 | 5/2 ×8 | 1,1 | [t 64 2:2 x bf 0], t = 0,64,c8,…,2bc step 64; x = 2d 4e 98 35 5f 9b 27 9b | o4 small rects (`0x462007`…`0x462633`) |
| 4628d2 | 9 | M 7/8 | 0 | [4 XY(0,be) XY(bf,bf) 5:2] | o4 whole map |
| 462ae3 | 10 | 6/2 | 1,1 | [LIST 1:2], LIST = type 6 + type 5 (d,3)-(19,10) | o5 (70,0)-(96,19) (I) |
| 462c82 | 11 | 3/9 | 1,1 | [LIST 4:2 100 2], LIST = houses o2 all | o2 units all (I) |
| 462d5f | 11 | 6/9 | 1,1 | same, LIST = type 6 cell (17,b3) | copy of o2 units (I) |
| 462e31 | 11 | 6/9 | 1,1 | same, LIST = type 6 (1,3)-(56,2c) | o5 units all (I) |
| 462f9a | 12 | 3/9 | 1,1 | [LIST 4:2 100 2], LIST = houses o2 (0,0)-(3a,32) | o2 units same rect (I) |
| 4632bf | 13 | 8/2 | 1,1 | [1:2] | copy of o4 (75,0)-(91,12), then grouped |
| 4633e8 | 14 | 5/4 | 0,0 | [0 64 3:2] | o2 (6,1)-(65,64) |
| 463875 | 15 | 3/9 | 1,1 | [LIST 4:2 100 2], LIST = type5 s1 o0 all + houses o3 all | o3 units all |
| 46392a | 15 | b/9 | 1,1 | [LP 4:2 100 2] | o3 units all |
| 463a2d, 463b2f | 15 | 1/2 | 1,1 | [1 LP 3 ff 1:2] | copies of o2 (2b,4)-(30,9), (15,9a)-(18,9d) |
| 463d5d, 463e35 | 17 | 1/2 | 0,0 | [1 LP 3 ff 1:2] | o5 (6e,0)-(9c,23), (58,a3)-(84,bf) |
| 464276 | 20 | 5/4 | 0,0 | [0 64 3:2] | o3 (1,4a)-(5b,be) |
| 4648d5, 4649a4 | 22 | 1/2 | 1,1 | [2 LP 5\|7 ff 1:2] | o2 cells (23,21), (b8,46) |
| 464c6c | 24 | 3/9 | 1,1 | [4:2 100 2] (no LIST) | o3 units all |
| 464fe9 | 26 | 5/2 | 1,1 | [0 64 1:2 x y] of T[P[1].+0x70] | o2 (8,18)-(b8,b8) |
| 465080 | 26 | 5/4 | 0,0 | [0 64 3:2] | o2 (56,5f)-(b4,87) |
| 465ac7 | 28 | 1/2 | **1,0** | [2 LP 9 33 1:2] | o2+o3+o4 units, whole map, merged |
| 465e18, 465ee4 | 64 | 1/2 | 1,1 | [1 LP 1\|6 ff 1:2] | o2 (37,1)-(3d,1), (72,1)-(75,1) |
| 466062 | 75 | 1/2 | 1,1 | [1 LP 3 ff 1:2] | o2 (10,b8)-(1d,bf) |
| 466134, 4662ea | 75 | 1/2 | 1,1 | [1 LP 1 15\|16 1:2] | o2 (4,ae)-(f,b5), (b4,16)-(be,20) |
| 46621b…466671 | 75 | 7/2 ×5 | 1,1 | [LP XY XY 1:2], rects (0,84)-(13,89), (a1,1f)-(a5,25), (b,63)-(f,6b), (4,28)-(6,2d), (24,a)-(27,c) | o2 rects `0x466156`…`0x4665ac` |
| 466951 | 56 | 6/2 | 1,1 | [LIST 1:2], LIST = first non-empty of type 6 s8/s0xc/s0xd at (1,7) | o3 units all |
| 467817 | 52 | 5/2 | 1,1 | [0 64 1:2 x y] of T[P[1].+0x70] | o2 (b6,97)-(bf,9c) |
| 467924, 467a31 | 52 | 1/2 | 1,1 | [1 LP 1 17\|11 1:2] | o2 (90,a8)-(99,bc) (scanned twice) |
| 467b3e | 52 | 1/2 | 1,1 | [2 LP a ff 1:2] | o2 (8a,8f)-(95,91) |
| 468021, 4680f0 | 63 | 1/2 | 1,1 | [1 LP 2\|4 ff 1:2] | o2 (92,4)-(99,4), (a8,5)-(ac,5) |
