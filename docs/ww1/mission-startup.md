# Mission startup `0x447058`

Static outline (2026-12-10), written by an analysis pass over `checks/ww1/WW.disasm.txt` and spot-checked.
It drives the split of TASKS 2.1. Nothing here is checked against the running original yet; each
sub-task's differential check is what verifies it.

Source: `checks/ww1/WW.disasm.txt` lines 70794–72463 (1,669 instructions, `0x447058`–`0x44898f`).
V = verified (instructions read), I = inferred (purpose or meaning only).
Conventions: `T[i]` = thing `0x5044a0 + i*0x7c`; `U[u]` = unit `0x4ea7a0 + u*0x78`;
`H[h]` = house `0x503f28 + h*7`; `C[c]` = car `0x4e9800 + c*0x28`;
`P[k]` = player block `0x544122 + (k-1)*0x101`, k = 1..12 (stride 0x101 is V; "player" is I);
`UT[s]` = unit-type table `0x4b3c38 + s*0x20`; `HT[s]` = house-type table `0x4b5e4c + s*0x18`;
`CT[s]` = car-type table `0x4b4804 + s*0x1c`. Thing fields: `+0` subtype, `+1` type,
`+2` w record index, `+4` w x, `+6` w y, `+0xe` w cell-chain next, `+0x10` d flags
(bit 0x20 = off the map, I), `+0x18` owner (all V as accesses; names I).

Locals (V): `[esp+0xa28+4*owner]` side[owner] (dwords, **never initialised**);
`[esp+0xa60+4*side]` side-taken flags (16 zero bytes copied from `0x4445a0`);
byte arrays at `esp+0` (0x800), `+0x800` (0xff), `+0x900` (0xc8), `+0x9c8` (0x64) are zeroed and
written as "seen" flags but **never read** (dead stores, V by grep); `[esp+0xa8c]` word is
**read uninitialised** when `0x42b3c0` returns > 3 (phase 3, class 0xa).

## 1. Control flow (execution order)

**Ph0 `0x447058`–`0x447110` (V).** Clear locals. For k = 1..12: byte `[0x544022 + k*0x101]` = k
(= `P[k]+1`, the player number).

**Ph1 `0x447112`–`0x447179` (V). Units 1..254:** if `T[U[u].+0 w].+2 w != u`, zero `U[u]` (0x78).
No calls.

**Ph2 `0x44717b`–`0x447563` (V). Things 1..2047, first pass.** `0x4157a4` each iteration.
- network (`[0x4b66ec]==1`) and subtype 3, type 2: zero `U[+2]` if 0<+2<0xff, `0x4253ec(i,x,y)`
  (bytes `+4`,`+6`), zero T[i]; next.
- owner remap: if `+0x18 < 13`: `+0x18 = byte [0x4b48c8 + 2*owner]`.
- `0x423cd0(i, x, y)` (is T[i] in its cell chain). If 0: type 2 → memset U[+2] (0<+2<0xff) and
  T[i] via `0x49a6a0`; type 3 → C[+2] (<0x64) and T[i]; type 1 → H[+2] (<0xc8) and T[i]; next.
- type 2 and subtype 6: `+1=3`, `+0=5`; `0x446dcc(i, 0x43c664())` (becomes a car; **rand**
  in 0x446dcc at `0x446f9e`, rand%7 → `C.+0x17`). Next.
- other type 2: `U[+2].+0x53 = 0`. If `UT[sub].+0 == 1` (class 1) and owner 1..8:
  `P[o].+0x70 w = i`; side[o] = `0x42b3c0(i)`; network: `b = [0x61a159 + (o-1)*0xe]`, if b≠4
  side[o]=b; `P[o].+0 = side[o]`; if taken[side[o]] `P[o].+0x72 |= 0x20`; taken[side[o]]=1.
  If o == byte `[0x4b342c]` (local player, I): if !network and `[0x4b66e8]`≠0 →
  `0x469474(-1, i, 1)`; **write byte `[0x4b342e]` = side[o]** (`0x4474ab`); camera:
  `[0x5440e5]=clamp(x-11,0,0xaa)`, `[0x5440e4]=clamp(y-10,0,0xac)` (x,y = signed words),
  `[0x5440e3]=e5/2`, `[0x5440e2]=e4/2`.

**Ph2b `0x447569` (V):** if !network → `0x469884()` (fill carry-over placeholders).

**Ph3 `0x447577`–`0x448621` (V). Things 1..2047, second pass.** `[0x4b4800]=0`, `[0x4b26d0]=0`,
prev=0. `0x4157a4` each iteration.
- owner 0x5a..0x64 (unfilled placeholder, I): `0x4253ec`, zero U[+2] (<0xff, so also unit 0 when
  +2 is 0, whatever the type), zero T; next.
- zero link words `+0x37 +0x39 +0x3b +0x3d +0x3f +0x41 +0x4b +0x4d`.
- switch type−1 via jump table `0x446ff0`:
  - **2 unit `0x447681`:** +2≥0xff → `0x4253ec`, zero T, next. !network and subtype 0x34..0x42
    and `0x4562b0(i)` → `0x4253ec`, zero U, zero T, next. `+9=0`, `+8=UT.+0x11`,
    `+0xa d=UT.+0x13`. If `U.+0x53==0`: `+0x10=0`, `0x424204(&T.+0x10,0x80,set)`, `+0x14=0`,
    `+0x19 w=0`. Flag ops on `U.+0x23` by subtype: 0 (clr 0x200, set 0x100); 3 (set 0x40000,
    0x100); 4 (T.+0x10 set 0x20; U clr 0x200, clr 0x100); 8/9: `+1=8`(!), `+8=0`,
    `+0x19 = x*0xc0+y`, U set 0x40000, **rand `0x44790d`**: `0x426ef8(i, (r%10+1)*0xa0, 8)`.
    Subtype 5: `+0x35=[0x4b4800]`, `[0x4b4800]=i`. Network, owner 1..8: slot
    `[0x61a150+(o-1)*0xe]==2` → `0x4253ec`, zero U and T, next; else re-race subtype
    (class 0xd: side+0x43; 0xb/0xc unchanged; else side*10+0xc+class−1) and reload +8/+0xa.
    Owner 1..8: `P.+0x1f+sub`++, `P.+0x6c w`++, `P.+0x6e w`++; `P.+0x72&0x20` and class∉{b,c,d}
    → `+0xa += 0x2a`. Subtype 2: `U.+0x14=0`; 0xa and 7: U set 0x10000, `U.+0x14=3`.
    init flag (ECX) = 1, cleared when !network and (`U.+0x53`≠0, or (`[0x4b66e8]`≠0 and class 1
    and owner==local)). Network: subtype 0x42→0x34. If init: U header (+0=i, +2..+0xe=0,
    `+0x10 w` = 6 if 0x42 else `UT.+1`, +0x12, +0x13, **rand `0x447c41`: `U.+0x14 = r%8`**,
    +0x15..+0x1a=0, +0x1b..+0x1d from UT). Always `U.+0xc=U.+0xe=0xc0`. If init: subtypes
    0x43..0x46 bonuses; class 0xc and `UT.+0x12`>0 → `U.+0x27=0xff`; `+0x1e`; class ∈ {3,6,8,0xa}: 3×
    **rand `0x447d03`**: bit 1<<(r%5) into `U.+0x23`, stat bonus if new; class 0xd: fixed
    bonuses. Class 0xa: 2× `0x42b3c0(i)` then **rand `0x447e24` (r%5, race 0/3), `0x447e08`
    (r%4, race 1), `0x447e16` (r%6, race 2)** → `U.+0x27 |= 1<<k` (jump table `0x447010`).
  - **3 car `0x447e5d`:** `0x446dcc(i, +2)` (rand %7 unless subtype 3).
  - **1 house `0x447e85`:** network owner 1..8, slot==2 → `0x44a778(i)`, zero H, zero T, next;
    else subtype = side*6 + `HT.+0`. `+9,+0x10,+0x14,+0x19=0`, `+0xa=HT.+0xa`; `H.+0=i`,
    `H.+2 w=HT.+1`. Owner 1..8: `P.+0x12+HT.+0`++, `P.+0xbf w`++, `P.+0xc1 w`++;
    HT.+0≠6 and `P.+0x72&0x20` → `+0xa += 0x1c`.
  - **4 `0x447ffc`:** sprite `0x800100af`, owner 0, `+0x19=0x32`.
  - **5 `0x44812d`:** sprite by subtype 0..5 (table `0x447020`): b5, b7(+0x19=0x3c), b6(0x3c),
    108, 109, b1 (`0x80010xxx`).
  - **6 `0x448024`:** sprite `0x800100e2`, owner 0, subtype=+8+3; +8==0: **rand `0x44805c`**
    `+0x19=r%200+100`; +8==2: **rand `0x448072`** `+0x19=r%2+1`. Subtype 8: skip if
    `[0x4b2774 + P[1].+0*0x2c + 4*[0x4b66e8]]` is 0xb at (0x17,0xb3) or 0x38 at (1,0x49), or
    network and `[0x612765]==2`; else **rand `0x44810c`**: subtype = 0xc + (r%100 > 50).
  - **8 `0x4481b1`:** `+2 = 0x42d9d4()`, `+0x10=0x80`; subtype 0/1 sprite `0x8001006a/b` and
    `U.+0x10=0x50`; U header (+0=i, +0x1c=8, +0x1d=0xb).
  - 7: nothing.
- type≠0: append to global list (head `[0x4b26d0]`, `+0x4b` prev, `+0x4d` next); flags
  `0x424204(&+0x10, 0x80000000, set)`: always single-player; network only if owner==local, or
  `[0x61254c]`≠0 and (owner∉1..8 or slot `[0x61a150+(o-1)*0xe]==1`).
- owner 1..12: append to `P.+0x77/+0x79` (links `+0x37/+0x39`); type 2: `P.+0x83/+0x85`
  (`+0x3b/+0x3d`) and `P.+0x87+4c/+0x89+4c` (`+0x3f/+0x41`, c = class); type 1: `P.+0x7f/+0x81`;
  type 3: `P.+0x7b/+0x7d` (both via `+0x3b/+0x3d`).

Ported (TASKS 2.1h, 2026-12-10): `ww1::MissionStartup::phases_0_to_3`, compared with the original
stopped at `0x448627` by `checks/ww1/check-startup.py`. Callees keep ECX, ESI and EDI (pushes read in
`0x4253ec`, `0x4562b0`, `0x426ef8`, `0x446dcc`, `0x44a778`, `0x42d9d4`; `0x424204` touches only
EDX), so the init flag and the unit and type pointers survive the calls. The type-8 path stores
the seen-units flag at `esp+0x800+U`, which for unit 256 lands on seen-houses[0]. The loop locals
`[esp+0xa78]`, `+0xa80`, `+0xa88` hold thing 0x800's values afterwards.
In network games `[0x4b66e8]` is −1, so the type-6 test reads dword `0x4b2770`. `0x446dcc` zeroes
the owner, so the type-3 player list (`0x44857d`) is never reached from here.

**Ph4 `0x448627`–`0x4487ec` (V). Things 1..2047, units only:** class≠0xb and
`r = 0x423e58(3, x, y)` (car on the cell) and `0x43c008(r, i)` (seat it): `0x4253ec(i,x,y)`;
T[i].+0x10 set 0x20; `0x43b89c(r, T[r].owner−1, T[i].owner−1)`; `T[r].owner = T[i].owner`;
`P[owner].+0x19 + T[r].sub`++; `0x42b344(i, 0)`; U.+0x23 clr 0x1000; `T[r].+8 = 1`.
Then `U.+0x16`/`U.+0x18` (carried things) nonzero → their +0x10 set 0x20.

**Ph5 `0x4487f2`–`0x448829` (V):** every thing-map word (192×192) `&= 0xf800`.

**Ph6 `0x44882b`–`0x448866` (V):** walk global list, `+0xe = 0`.

**Ph7 `0x448866`–`0x448983` (V):** walk global list; skip +0x10&0x20; table `0x447038`:
type 1 `0x44b99c(i,x,y)` (words); 2 sub 2 / 3 / 4 / 5 sub 5 → `0x43b77c`; other 2, 5, 6, 7, 8
→ `0x425210(i, x, y)` (bytes). Return.

Ported (TASKS 2.1i, 2026-12-10): phases 4–7 in `ww1::MissionStartup::phases_0_to_7`, compared at
`0x448983` (where the frame is released) by `checks/ww1/check-startup.py` on every campaign level and
two network maps. Phase 7's table `0x447038`, types 1–8: house `0x44b99c` (words); unit `0x43b77c`
for subtype 2 else `0x425210`; 3 and 4 `0x43b77c`; 5 `0x43b77c` for subtype 5 else `0x425210`;
6, 7 and 8 `0x425210` (bytes). `0x43b77c` gets the words' low bytes in DL and BL.

**After the routine, `0x448fe0` (V, ported as `ww1::list_kinds`, TASKS 2.1j):** `[0x4b48c4] = 0`;
things 0..0x7ff while the count is below 11: a unit (type 2) of class 0xb for which `0x451918`
returns 0 (subtype not 2, 4, 6, 8 or 9, and `T.+0x10` bit 7 set) adds its subtype to the dword list
at `0x57f1b0` unless it is already there.

Rand order per thing (phase 3): 0x44790d → 0x447c41 → 0x447d03×3 → (0x447e08|16|24)×≤2;
cars 0x446f9e; type 6 0x44805c|0x448072 then 0x44810c. Phase 2 draws only via 0x446dcc.
9 direct call sites in 447058 (V by grep).

## 2. Direct callees (instruction count; V = read, I = purpose guess)

| Callee | Insns | Purpose | Rand | Calls |
|---|---|---|---|---|
| 4157a4 | 26 | PeekMessage/Translate/Dispatch (V) | no | Win32 |
| 4253ec | 110 | unlink thing from cell (EAX thing, DL x, BL y) chain via +0xe, then refresh bitmaps (V) | no | 416098 416150 4165bc 416a28 |
| 423cd0 | 134 | 1 if thing EAX is in cell (DL,BL) chain and covers it, by type (V) | no | – |
| 49a6a0 | 12 | memset(EAX, DL, EBX) (V) | no | 49ca00 (CRT) |
| 43c664 | 23 | first car slot with `C.+0==0`, 1..; **ignores EAX; can index C[100], C[101]** (V) | no | – |
| 446dcc | 188 | make car (EAX thing, DX car): ≥100 → zero T, 0; unlink+relink 2×2 cells, sprite `CT.+4`, owner 0, sub 3 → 43c590, C header, rand%7 → `C.+0x17` unless sub 3, `T.+8` (V) | **yes 0x446f9e** | 4253ec×4 425210×4 43c590 49a7cc |
| 42b3c0 | 79 | race of a subtype (0..3, −1); EDX ignored (V) | no | – |
| 469474 | 291 | copy a carried-over unit (EAX slot/−1, EDX thing, EBX mode) from `0x5e14e0/0x5e18a0` or `0x5e1468/0x5e1c80`, rebuild carried things; returns next slot (V/I) | no | 49a800 426cfc 424204 |
| 469884 | 109 | fill owner 0x5a..0x64 placeholders from slots `0x4b6f40/0x4b6f20`, remove the rest (V) | no | 469474 4253ec |
| 4562b0 | 19 | 1 if thing in table `0x4b6594` (14×0xa) with +6 or +7 set (V; script ref, I) | no | – |
| 424204 | 12 | `[EAX]` op EDX: BL 1 or, 2 and-not, else xor (V) | no | – |
| 49a7cc | 12 | rand (V, memory-map) | – | 49a7c2 |
| 426ef8 | 30 | append event (EAX thing, DX delay, BL kind) to `0x5425b8` (9-byte), count `[0x4b3ae4]` ≤ 0x2ee, error otherwise (V) | no | 41094c 41051c |
| 44a778 | 54 | 4253ec over house footprint h×w (`HT.+7`,`+8`) (V) | no | 4253ec |
| 42d9d4 | 44 | first free unit (`U.+0 w==0`), zeroed; **checks U[255], U[256]** (V) | no | – |
| 423e58 | 142 | thing of type AL at cell (DL,BL) <0xc0, skipping +0x10&0x20 (V) | no | – |
| 43c008 | 57 | seat unit EDX in car EAX (2 seats sub 4, else 4; `C.+0xc+2k`), 43a678, `T.+8=1` (V) | no | 43a678 |
| 43b89c | 227 | move thing EAX from player DX to BX lists (0-based, `P.+0x77`, `+0x7b`) (V) | no | 424204 |
| 42b344 | 45 | set state DL: T.+0x11 bit7 = (DL==0x72), `U.+0x15=U.+0x28=DL` (V) | no | – |
| 44b99c | 53 | 425210 over house footprint (V) | no | 425210 |
| 425210 | 140 | link thing into cell chain (types 1/3/4, 5 sub 5 at tail), refresh bitmaps (V) | no | 424fa8 416098 416150 4165bc 416a28 |
| 43b77c | 40 | 425210 over 2×2 cells (V) | no | 425210 |

Second level (V by call graph over 150 reachable routines; none reaches `0x49a7cc` except 446dcc;
no indirect calls outside the error dialog `0x4102c0` and DirectDraw): 416098/416150/4165bc/416a28
each call **`0x425568`** (922 insns, 96 callers; cell passability, I) and set/clear bits in the
bitmaps `0x57cd90`, `0x57a990`, `0x57df90`, `0x57bb90` (192×192 bits each); 425568 →
423e58 44aea8 427864 43bfa0. 424fa8 (171) → 45ea50 (malloc ×2) 425210 415dec (free).
43c590 (33) → 43fb08 (68) → 424204 42421c and the bitmap routines. 43a678 (140) → 424204 42b344
and bitmaps. 426cfc (48) → 424264 (112) → 44b910 42d9d4 43c664.

## 3. Mode globals

`[0x4b66ec]` (V): 0x4471a8, 0x4473db, 0x447472, 0x447569, 0x4476e4, 0x44795c, 0x447bae,
0x447bda, 0x447e9b, 0x4480f0, 0x4482be (meanings in §1). Also `[0x4b66e8]` (mission index, I)
at 0x44747b, 0x447bbf, 0x44809d, 0x4480d0; `[0x4b342c]` local player at 0x447463, 0x44749f,
0x447bcd, 0x4482cf; `[0x61a150]`/`[0x61a159]` per-slot (stride 0xe) at 0x447987, 0x447ecf,
0x44830c, 0x4473ef; `[0x61254c]` 0x4482ea, 0x448315; `[0x612765]` 0x4480f9.
`[0x4b342e]`: **written once (0x4474ab), never read** in 447058 or any routine it reaches
(V by grep). It does not touch the AI blocks near `0x587b00` (V).

Quirks to keep: side[] read uninitialised for owners with no class-1 unit (network
re-race paths 0x447a0d/0x447a24/0x447f2c) and taken[] indexed by side −1 or a slot byte;
`[esp+0xa8c]` stale; 43c664/42d9d4 overrun; 42d9d4 returning 0 makes case 8 write U[0];
thing-map index bits cleared in Ph5 but bitmaps never reset, so their final state depends on
every unlink/link in Ph2–Ph7.

## 4. Proposed split (dependency order)

Each check: run the routine in `checks/ww1/qemu_probe.py` on a loaded level (from check-level)
with chosen arguments, and compare the port. Common dump = things, units, cars, houses, thing
map `0x4f1f28` (0x12000), bitmaps `0x57a990`–`0x57f190`, RNG state (thread block +0x0c).

- **2.1a Passability core:** 425568, 427864, 43bfa0, 44aea8. Tables: things, units, terrain
  `0x4d5b78`, thing map. Dump: return value for every cell × the mover codes −1, −2, −3, −5, −6
  and a few unit things.
- **2.1b Bitmap refresh:** 416098, 416150, 4165bc, 416a28. Dump: the four bitmaps after each
  call on sampled cells.
- **2.1c Cell chains:** 423cd0, 423e58, 4253ec, 425210, 424fa8 (+ malloc/free wrappers
  `0x41056c`/`0x4105a8` if not ported). Dump: thing map, `T.+0xe` of all things, bitmaps,
  return values; include a thing already in its chain and multi-cell types.
- **2.1d Footprints and small helpers:** 43b77c, 44b99c, 44a778, 42b3c0, 4562b0, 42b344,
  424204, 49a6a0, 426ef8. Dump: thing map, bitmaps, `0x5425b8`+`[0x4b3ae4]`, return values for
  every subtype 0..0xff (42b3c0).
- **2.1e Record allocators and cars:** 43c664, 42d9d4, 446dcc, 43c590, 43fb08, 42421c. Dump: C,
  U, T, thing map, bitmaps, **RNG state** (446dcc draws); include a full car table.
- **2.1f Boarding and ownership:** 43c008, 43a678, 43b89c. Dump: C seats, P lists
  (`0x544122` 12×0x101), T links `+0x37..+0x41`, `+0x10`, bitmaps.
- **2.1g Carry-over:** 469474, 469884, 426cfc, 424264, 44b910. Needs campaign state at
  `0x5e0bb0`–`0x5e1d00`, `0x4b6f20`, `0x4b6f40`, `0x4b6f64`. Dump: U, T, thing map, return slot.
- **2.1h 447058 Ph0–Ph3:** stop the original at `0x448627`. Dump: all tables, P blocks,
  `[0x4b26d0]`, `[0x4b4800]`, `0x5440e2`–`e5`, `[0x4b342e]`, the event queue, RNG state.
  Cover single player (mission 0 and >0), and network with slot bytes 1/2 and `[0x61254c]`.
- **2.1i 447058 Ph4–Ph7 and the gate:** stop at `0x44898f`. Same dump plus every `T.+0xe` and
  the bitmaps; this is TASKS 2.1's `check-startup` (then `0x448fe0` next).

## Integrated core check of `0x41f64c`

Run `python3 -I checks/ww1/check-startup-full.py` with the installation in the
target manifest. The probe runs `0x41f64c` with the campaign level in AL.
It supplies matching side and mission indices and enables the AI and script
flags at `0x4b2663` and `0x4b2666`. The original and port each load the
same raw level. The four representative campaign fixtures use LEVELS.DAT
entries 1, 8, 15 and 22. Entry 15 also runs windowed and with a notice
already showing. The LEVEL50 and LEVEL79 network fixtures stop at the call
to `0x48977c` at `0x41fc83` after seat and AI setup.

The representative run matched 8/8 fixtures. The `--races` sweep matched
42/42 fixtures across all 40 campaign missions and both network maps.
The `--mutate` run inverted the scenario script condition in a temporary
build. Each of the six campaign fixtures reported a trigger-slot
mismatch, and both network fixtures still matched.

`--grid` captures the references for the LEVELS.DAT 11 fixture in
`source/ww1/core/verify.cpp`. The in-binary fixture starts from initialized
DGROUP and zeroed BSS, with side 1, mission index 3 and the AI and script
flags enabled. It fills the pitched minimap buffer with `0xa5` before
startup so a missed redraw changes the checksum. The check compares
checksums of the player, AI, thing, unit, occupancy, event and minimap
bytes, the number of populated trigger slots, the boundary call count
and both RNG draws. Heap addresses at thing offsets `+0x31` and `+0x51`
are masked. The focused checker compares the list contents.
In isolated builds, skipping the scenario script failed the player and
entity comparisons. Skipping the minimap redraw failed the minimap
comparison. The unmodified suite passed all 135 checks.

The comparison includes all player and AI records, the live entity and
occupancy tables, events, notice state, minimap surface bytes, boundary
call logs and the two draws from `0x49a7cc` after the routine. Trigger
slots and the lists at thing offsets `+0x31` and `+0x51` are compared by
value because QEMU and the port allocate at different addresses. Display
and sound calls use test doubles. The normal in-game entry point and
rendered mission frame still need coverage.

The probe uses the caller's level selection described in
`docs/ww1/memory-map.md` under “Screen dispatcher”. It includes RES.001
entries `0xe9 + 4 * side` for the resource lookup at `0x41f8c5`.
The complete capture includes the heap extent written after the routine
and before the reference is emitted. The network fixture patches the
handshake call before invoking the routine.
