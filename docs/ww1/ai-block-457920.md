# AI block init `0x457920` (and what it reaches at mission start)

Static outline (2026-12-11), written by an analysis pass over `checks/ww1/WW.disasm.txt` and the
initialised data of `gamedata/WW.EXE` (DGROUP VA `0x4b0000` = file offset `0x91000`). Nothing here
is checked against the running original yet; each sub-task's differential check is what verifies it.

V = verified (instructions or file bytes read), I = inferred (purpose or meaning only).
Conventions as in `docs/ww1/mission-startup.md`: `T[i]` = `0x5044a0 + i*0x7c`, `U[u]` = `0x4ea7a0 + u*0x78`,
`P[k]` = `0x544122 + (k-1)*0x101` (k = 1..12), `UT[t]` = `0x4b3c38 + t*0x20`, `HT[t]` = `0x4b5e4c + t*0x18`.
"Unit of T" = `U[T.+2 w]`. `Q[k]` = `P[k] - 0x2a` = `0x5440f8 + (k-1)*0x101` (the base register
several callees use; `Q.+x` = `P.+(x-0x2a)`). `B[k]` = `0x580a80 + k*0x7628` (k = 0..12).
`side` = byte `P[k].+0`. `base` = `side*10 + 0xc` (first unit type of the side, I).
`ROW[j]` = 16-byte row `0x4b7acc + j*0x10` = `{a, b, c, d}` (dwords), j = 0..38 (§7).
"op 1/2" = `0x424204` set / clear (ported).

## 0. Summary

`0x457920(EAX k, EDX profile, BL flags, CL c)` resets AI block `B[k]`, records the profile,
computes for players 1..8 an "action j available" byte for each of 39 actions (through the
evaluator `0x47a32c`, which is the large part), marks the player as AI in `P[k].+0x72`, creates
an off-map thing for players 9 and 11 if they have none, and in network games retags the
player's units.

**Mission start (single player, `[0x4b2663]` ≠ 0, `[0x4b66ec]` ≠ 1, V `0x41fa6a`/`0x41fb65`):**
14 calls `(k, 0, 1, 0)` for k = 0..12, then `(0, 1, 1, 0)`. The caller reloads EBX/ECX/EDX
before every call (`0x41fb72`–`0x41fb78`), so the clobbering in §1 is harmless there.
**Network (`[0x4b66ec]` = 1):** `0x4578bc(k)` for k = 0..12 (blocks zeroed, `B.+4` = 0xff,
`P[k].+0x72 &= ~8` for 1..8), `0x4270d0(P[k].+0x70)` for k = 1..12, then one call `(0, 1, 1, 0)`.

**Rand:** none. No call to `0x49a7cc` exists in the static closure of `0x457920`, the
`0x48198c`/`0x4820a8` subtrees included (V by call graph, which treats the ported black boxes as
rand-free). The listing's apparent closure of about 92 routines is too large: the `sub_4911b8:`
block holds two extra unreferenced functions (§5.1). Without them `0x443b78` and its subtree drop
out.

**Heap:** `0x457920` itself allocates nothing. On the mission-start path there are:
- the 4-byte block returned by `0x479a0c` inside `0x47a32c` (j 0..5), freed at once with
  `0x49a486`;
- temporary buffers inside `0x48198c` (via `0x44b4ec`, j 32..36), each allocated and freed in
  matching pairs (I, §5.2).

No list built here outlives the call. The persistent effects are the block and player fields and,
for k 9/11, the new thing's list links.

## 1. `0x457920` — calling convention and frame (V)

- Args: EAX k (dword, used signed), EDX profile (dword), BL flags (byte), CL c (byte).
- Saves **only ESI, EDI, EBP** (`0x457920`–`0x457922`). EBX, ECX and EDX are clobbered
  (EBX = 0x50 or a later scratch value, etc.). Watcom callers must not rely on them; the
  `0x41f64c` loop does not.
- Frame `sub esp, 0x20`, plain `ret` (no stack args).
- Locals: `[esp]` = `k*0x7628 + g*0x51` (outer cursor), `[esp+4]` = word-slot byte offset,
  `[esp+8]` = k, `[esp+0xc]` = inner end, `[esp+0x10]` = profile, `[esp+0x14]` = `g*0x10`,
  byte `[esp+0x18]` = flags, byte `[esp+0x1c]` = c. EBP = `k*0x7628` until `0x457bfc`.
- No bounds check on k. Callers pass 0..12 (and 9, 10 from `0x46060c`).

## 2. `0x457920` — body in execution order (V)

**S1 `0x457936`–`0x457a07`: reset the six "work groups".** Group record
`G[k][g]` = `B[k] + 0x7278 + g*0x51` (0x51 bytes; layout §6). For g = 0..5 (outer):
1. dword `G[g].+2` = 0xc0, dword `G[g].+6` = 0xc0, byte `G[g].+0xa` = 0x80.
   `G.+0` (word) is **not** touched.
2. `n = ROW[g].c` (dword `0x4b7ad4 + g*0x10`; the file holds n = g for g 0..5, V).
   For s = 0..34 in order (7 × 5, the split is only loop shape): `w = word G[n].+0xb + 2s`;
   `0x424204(&U[T[w].+2].+0x23, 0x2000000, 2)` (clear); then `word G[n].+0xb+2s = 0`.
   **Called for every slot, also w = 0** (then it clears the bit in the unit of `T[0]`, i.e.
   `U[T[0].+2 w]`). With a zeroed block that is 6 × 35 = 210 clears of `U[T[0].+2].+0x23`
   bit 25 per call.

**S2 `0x457a0d`–`0x457a22`.** dword `B.+4` = k. `B.+0` = `0x47846c(EAX k, EDX profile)`
(returns profile; §3). Entry EBX = 0x50, ECX = 0 (0x47846c reads neither).

**S3 `0x457a28`–`0x457ac6`** (all after the call):
- dword `B.+0x708a` = 0, dword `B.+0x70c7` = 0, byte `B.+0x7089` = 0, byte `B.+8` = flags.
- zero `B+9` .. `B+0x7088` (three `rep stos`: 0x4800 at `+9`, 0x2400 at `+0x4809`, 0x480 at
  `+0x6c09`; contiguous).
- dword `B.+0x75f0` = 0.
- for m = 1..13: dword `B.+0x708f + 4m` = −1 (`+0x7093`..`+0x70c3`) and dword
  `B.+0x75f0 + 4m` = −1 (`+0x75f4`..`+0x7624`).
- Note: `0x47a32c` (run inside S2) may have cleared bits of `B.+0x708a`; S3 overwrites it with 0.
  The group records and the action table it wrote survive.

**S4 `0x457ac8`–`0x457b04`.** If 1 ≤ k ≤ 8 or k = 9 or k = 11: byte `P[k].+0x72 |= 8`, store,
then `&= ~4`, store (two byte stores). k = 0, 10, 12 skip. This happens **after** S2, so the
evaluator sees the old `P[k].+0x72` (§4.6).

**S5 `0x457b0b`–`0x457bf5`: off-map thing for players 9 and 11.** Only k = 9 or 11, word
`P[k].+0x70` = 0 and side ≤ 3 (unsigned). Jump table `0x457910` by side:
subtype 0xc / 0x16 / 0x20 / 0x2a (= `base`, V). Then
`t = 0x42c75c(AL subtype, DL kind 2, BX 0, CL x 0; stack y 0, b14 0, owner k)` (pushes: `k`
zero-extended from the byte `[esp+8]`, then 0, then 0; `0x42c75c` ends `ret 0xc`, so the callee
pops them). It creates a **unit thing at cell (0, 0)**, linked into that cell's chain, the
player's unit list and class list 1 (§5.2). `t` = AX zero-extended (ESI cleared first).
`0x4253ec(AX t, DL 0, BL 0)` unlinks it from the (0, 0) chain again (ported).
`0x424204(&T[t].+0x10, 0x20, 1)` sets "off the map" (I). Word `P[k].+0x70` = t.
**No check of t:** if `0x42c75c` fails (no free thing slot) it posts a message (§5.2) and returns 0.
The routine then unlinks thing 0, sets `T[0].+0x10` bit 5 and leaves `P.+0x70` = 0.
S4 has already set `P[k].+0x72` bit 3, so the new thing gets `T.+0x10` bit 31 when
`[0x61254c]` ≠ 0 (rule in §5.2).

**S6 `0x457bfc`–`0x457cc4`: network retag.** Only `[0x4b66ec]` = 1. `u` = word `P[k].+0x83`
(head of the player's unit list, linked by `T.+0x3d`; `docs/ww1/mission-startup.md`). For each
thing in the chain: `0x424204(&U[T.+2].+0x23, 0x400, flags & 0x10 ? 1 : 2)`, then
`0x424204(same, 0x100, flags & 1 ? 2 : 1)`; next = word `T.+0x3d`.
With k = 0 (the only network mission-start call) the head is the word at `0x5440a4`
(`P[0].+0x83`, below `P[1]`; what lives there is **unknown**). It is not cleared by the per-player
clears of `0x41f64c` (they cover P[1..12]).

**S7 `0x457cca`.** `0x4938c8(EAX k, DL c)`: byte `B.+0x75ef` = c (`0x4938c8` is two
instructions, saves nothing, V).

## 3. `0x47846c(EAX k, EDX profile)` → EAX profile (V)

Saves EBX ECX ESI EDI; **EDX clobbered**. Plain `ret`.
1. If profile ∉ {0, 1} and word `P[k].+0x70` ≠ 0: dword `U[T[P.+0x70].+2].+0x61` = 0xf.
   (For k = 0 this reads `P[0]` = `0x544021`; mission start passes 0/1, so skipped.)
2. For j = 0..38: dword `A[k][j].+1` = dword `0x4b7d3c + profile*0x9c + 4j`;
   dword `A[k][j].+5` = 0. (`A` = action table, §6.) **Profiles 0..3 are all zero in the file**
   (V); 4..7 have weights (e.g. profile 4: j 6,7 → 10; 11,13,15,17,37 → 50; 12,14,16 → 10).
   Profiles ≥ 8 read past the table into unrelated data (no bound).
3. If 1 ≤ k ≤ 8: `0x4793c8(k)`.

## 4. The action evaluator

### 4.1 `0x4793c8(EAX k)` (V)

Saves EBX ECX EDX ESI. For j = 0..38 in order: byte `A[k][j].+0` = (`0x47a32c(k, j)` > 0, signed).
Each `0x47a32c` call reads the `+0` bytes of other records (through `0x478cf0`); records j' > j
still hold their **previous** values (from the last mission, or 0).

(Two small setters follow at `0x4793f8` / `0x479418`: `A[EAX][EDX].+0` = 0 / 1; and a predicate
at `0x479438`: EAX ∈ {0xb, 0xc, 0xe, 0x10} → 1. Not called on this path.)

### 4.2 `0x47a32c(EAX k, EDX j)` → EAX 0/1 (V)

Saves EBX ECX ESI EDI EBP; EDX clobbered. Frame `sub esp, 0x18`; `[esp+8]` = k. ESI = `Q[k]`.
`k = 0` → return 0 (before anything else). No check of k > 12.
The row `ROW[j]` (§7) selects the branch. Branches by j:

| j | branch | rows (c) |
|---|---|---|
| 0..5 | **build group** (`0x47a4dc`), may allocate | c = j |
| 6..10 | **class list has an idle member, unit type affordable** (`0x47a35d`) | c = 2, 4, 12, 12, 12 |
| 11..17 | **train unit type** (`0x47a3c9`) | c = 3, 5, 6, 7, 8, 9, 10 |
| 18..31, 38 | return 0 | – |
| 32 (0x20), 33 (0x21), 34 (0x22), 35 (0x23), 36 (0x24) | **upgrade / special build** checks | – |
| 37 (0x25) | special unit | c = 13 |

**j 6..10 (`0x47a35d`):**
1. `t = 0x474ad8(k, c)` (first thing of class list c whose `T.+0x10` bit 7 is **clear**; §4.5).
   0 → return 0.
2. `ty` = signed low word of dword `0x4b79f0 + side*0x38 + 4(c−1)` (via `sar 16` of the dword
   at `0x4b79ea + side*0x38 + 4c`). Table (V): `E[s][i]` = base+i for i 0..9, `E[s][10]` =
   `E[s][11]` = 0, `E[s][12]` = 0x43+s, `E[3][13]` = 1, else 0. So c = 2 → base+1,
   c = 4 → base+3, **c = 12 → type 0** (off by one against `E[s][12]`; keep).
3. `0x42bc5c(k, ty)` ≠ 0 → return 0, else return 1.

**j 11..17 (`0x47a3c9`):** `[esp+4]` = base.
1. `ty` = base + c − 1 (word). `0x42b958(Q, ty, BX 0)` ≠ 0 → return 0 (requirements missing).
2. `pend = 0x479040(k)`; `[esp]` = dword `P.+2` − pend (money minus pending cost, I).
   `cost = 0x478ed0(a, b, side, c−1)` (`a`/`b` from `ROW[j]` = 1/2). cost > `[esp]`
   (**unsigned**) → return 0.
3. `n = 0x47966c(k)` (count of usable class-2 things, §4.5). `h` = byte `P.+0x21+base`
   (count of type base+2, I), `r` = byte `UT[base+2].+0x19` (`0x4b3c91 + base*0x20`).
4. If j ∈ {11, 12, 14, 16} and n ≤ (h+1)·r (signed): j = 11 → 0; h ≤ 0 → 0; n ≤ 0 → 0;
   n + h ≤ 2 → 0. Otherwise return 1.

**j 0..5 (`0x47a4dc`)**, c = j:
1. `t = 0x47a0bc(k, c)` (word; §4.4, **writes**). `[esp+0x14]` = t. t = 0 → **R** (below).
2. `r = 0x44aacc(AX k, EDX c (signed), EBX T[t].+0 byte)` (§5.2).
3. If r = 0x10000: walk class-3 list (word `P.+0x93`, next `T.+0x41`): first thing `x` with
   `0x47951c(x)` ≠ 0 → `[esp+0x14]` = x, `r = 0x44aacc(k, c, T[x].+0)`, stop. None → r stays.
4. r ≠ 0 → **R**.
5. `m = 0x479a0c(AX [esp+0x14], DX c)` (§5.1). m = 0 → **R**. Else `0x49a486(m)` (CRT free).
6. `0x478d70(EAX j, EDX k)` ≠ −1 → return 1.
7. Else **R2**: in `B[k]`: word `G[c].+0` = 0, dwords `G[c].+2/+6` = 0xc0, byte `G[c].+0xa` = 0x80;
   `B.+0x708a &= ~ROW[j].d`; then the same 35-slot clear as S1 over `G[c]` (bit 25 of the
   unit of each slot thing, slot = 0); return 0.
   **R** (`0x47a6c4`): in `B[k]`: byte `G[c].+0xa` = 0x80, word `G[c].+0` = 0, dwords `+2/+6` =
   0xc0; return 0 (slots untouched).

**j 34/35/36 (0x22/0x23/0x24):**
1. `mask` by side (jump tables `0x47a2fc`, `0x47a30c`, `0x47a31c`; side > 3 → 0, then always
   return 0): 0x22: 0x1f838 / 0x7819 / 0x4e04 / 0x3e50; 0x23: 3 / 2 / 1 / 5;
   0x24: 0x7c4 / 0x1e4 / 0x1fa / 0x4180. If (dword `P.+0x66` & mask) = mask → 0.
2. side = 3 and byte `P.+0x52` ≠ 0 and byte `P.+0x51` ≠ 0 → return 1.
3. Need a count: 0x22: byte `P.+0x20+base` or `P.+0x21+base`; 0x23: `P.+0x25+base` or
   `P.+0x23+base`; 0x24: `P.+0x27+base` — all 0 → return 0.
4. `p = P.+0x70` (word). `0x44b4ec(EAX 4/3/5, EDX sx(T[p].+4 w), EBX sx(T[p].+6 w), ECX k byte;
   push 1)` (§5.2); AX = 0 → return 0.
5. `cost` = signed word at `0x4b61b6 / 0x4b61ac / 0x4b61c0` + 2·side
   (= 1000,1500,2000,1500 / 1000,2000,1500,2000 / 1500,2000,1500,1000, V);
   cost > `P.+2` − `0x479040(k)` (unsigned) → 0, else 1.

**j 32 (0x20):** dword `P.+0x66` bit 1 set → 0. side-3 shortcut as above → 1. Bytes
`P.+0x20+base` and `P.+0x21+base` both ≠ 0 or return 0. `0x44b470(EAX 5, EDX k)`
sign-extended (`cwde`) = −1 → 0. `0x44b4ec(3, x, y, k; push 1)` — **result ignored** (V,
`0x47aabc`). ECX = k is left over from the previous call's setup; `0x44b470` preserves ECX (V).
Cost word `0x4b61ac + 2·side` as for 0x23.

**j 33 (0x21):** `P.+0x66` bit 3 → 0. Side-3 shortcut → 1. Byte `P.+0x21+base` = 0 → 0.
`0x44b4ec(3, x, y, k; push 1)` AX = 0 → 0. Cost word `0x4b61ac + 2·side`.

**j 37 (0x25):** `t = 0x474b70(k)` (AX); 0 → 0. `0x4513bc(sx t, Q)` = 0 → 0.
cost = `0x478ed0(1, 2, side, 12)` = signed word `0x4b61fc + 120 + 2·side` (1000/1200/1300/1200)
vs `P.+2` − `0x479040(k)` (unsigned) → 0/1.

### 4.3 Helpers that only read (V)

- **`0x479040(EAX k)`** → sum. Saves all but EAX. For i = 0..38: `w` = word `A[k][i].+9`;
  if w ≠ 0 and byte `U[T[w].+2].+0x15` = 0x6d: sum += `0x478ed0(ROW[i].a, ROW[i].b, side,
  ROW[i].c − 1)`. ("cost of actions in progress", I.) `A.+9` words are written only during play
  (`0x42edb5`, `0x4722c2`, `0x474ede`…`0x4757d5`) and never cleared by `0x457920` — they carry over
  from the previous mission unless `0x4578bc`/`0x415e04` zeroed the block (§9).
- **`0x478ed0(EAX a, EDX b, EBX side, ECX c−1)`** → cost. Saves ESI only (EDX, ECX clobbered).
  a = 0: only b = 2 → by c (`0x478ebc`): c 0 → word `0x4b61b6+2s`, 1 and 4 → `0x4b61ac+2s`,
  2 and 3 → `0x4b61c0+2s`; else 0. a ≠ 0, by b (`0x478e84`): 1 → `HT[c−1].+0xe` (signed word);
  2 → c ∈ {2, 4, 12}: `UT[E[s][c−1]].+0x17` (signed word), else signed word
  `0x4b61fc + 10(c−1) + 2s`; 3 → unsigned word `0x4b480c + 28(c−1) + 2s`; 4 → `0x4b629c + 2s`;
  5 → by c−1 (`0x478ea4`): `0x4b62a6/0x4b62b0/0x4b62ba/0x4b62ce/0x4b62c4 + 2s`, 5 → 0;
  6, 7 → 0; 8 → `0x4b62d8 + 10(c−1) + 2s`; other → 0. All "signed word" = `sar 16` of a dword
  2 bytes lower. Unit costs (b = 2) by c and side 0..3: c3 250/175/100/175, c5 125/150/175/150,
  c6 100/125/150/125, c7 150/100/200/150, c8 125/100/175/125, c9 150/300/200/100,
  c10 100/250/150/50, c13 1000/1200/1300/1200 (V).
- **`0x42bc5c(AX k, DX type)`** → mask. Saves EBX ECX ESI EDI EBP. `ebx` = 1 if signed word
  `UT[type].+0x17` > dword `P.+2` (**unsigned** compare), else 0. `esi` = ebx | 8. By side:
  `q = sx(P.+0x6e w) / d` (signed `idiv`; d = 4, 3, 4, 5 for side 0..3 from words
  `0x4b47e4/e6/e8/ea`); if q ≥ byte `P.+0x14` then ebx = esi. Side > 3: ebx unchanged. Then
  tail `0x42b958(Q, type, ebx)`. (Food/supply cap, I.)
- **`0x42b958(EAX Q, DX type, BX flags)`** → `((~P.+0x66) & UT[type].+0x1a w) << 16 | bx-bits`.
  Saves ECX ESI EDI EBP; EBX and EDX clobbered. If `[0x4b66ec]` ≠ 1 and byte `P.+0x72` bit 2:
  `[0x4b342e]` = 0 and type = 0xe and `[0x4b66e8]` = 1 → −1; `[0x4b342e]` = 1 and type = 0x1f and
  `[0x4b66e8]` = 2 → −1. Requirement dword `UT.+0x1c` (dl, dh), count byte `UT.+0x19`:
  dl bits 0x2/0x4/0x10/0x20/0x40 → missing when byte `P.+0x12/+0x13/+0x15/+0x16/+0x17` = 0;
  dl bit 0x80 and dh bits 1,2,4,8,0x10,0x20,0x40 → types base+1, +2, +4, +5, +6, +7, +8, +9
  (bytes `P.+0x1f+t`): count = 1: missing when that count is 0; else missing when count <
  (byte `P.+0x1f+type` + 1) · req (`movzx`, signed compare). Bits go to bl 0x80 / bh 1..0x40.
- **`0x47951c(AX t)`** → 0/1 "free worker" (I). Saves EBX ECX EDX ESI. 1 iff `T.+0x10` bit 7,
  `0x47945c(t)` = 0, `U.+0x15` ≠ 0x6d, `U.+0x26` bit 1 clear, dword `U.+0x61` ∈ {0, 7, 0x28},
  and t is not the word `A[o][i].+9` for any i 0..38, o = byte `T.+0x18` (owner's block).
- **`0x47945c(AX t)`** → 0/1. `U.+0x15` ∈ 0x19..0x1c → 1; else if `U.+0x15` = 0x6d or dword
  `U.+0x61` = 0x13: 1 iff t = `A[o][i].+9` for some i 11..17; else 0.
- **`0x47966c(EAX k)`** → count of things on class-2 list (`P.+0x8f`, next `T.+0x41`) with
  `T.+0x10` bit 7, `U.+0x15` ∉ {2, 3} and `0x47945c` = 0. **`0x4795f0`** is the same with
  `0x47951c` ≠ 0 instead.
- **`0x474ad8(EAX k, EDX c)`** → first thing on class-c list (word `P.+0x87+4c`, next `T.+0x41`)
  with `T.+0x10` bit 7 clear, else 0. Saves EBX only (EDX clobbered).
- **`0x474b70(EAX k)`** → class n = 6 / 8 / 3 / 10 by side (table `0x474b60`; **side > 3 leaves
  EDX = caller's value**, here k−1); first thing on list `P.+0x87+4n` whose unit has
  `U.+0x23 & 0x1f` = 0x1f and `U.+0x15` ∉ {1, 0x72}; else 0.
- **`0x4513bc(EAX t (movsx), EDX Q)`** → 0 unless (`[0x4b66ec]` = 1 or `[0x4b66e8]` ≠ 0) and byte
  `P.+0x16` ≠ 0 and `U.+0x23 & 0x1f` = 0x1f; then 1 for `T.+0` = 0x11 & `P.+0x68` bit 0 &
  `P.+0x17`; 0x1d & `P.+0x67` bit 6 & `P.+0x17`; 0x22 & `P.+0x67` bit 6; 0x33 & `P.+0x67` bit 6
  & `P.+0x15`.
- **`0x478d70(EAX j, EDX k)`** → −1 or a score. Saves EBX ECX ESI EDI.
  j = 2: −1 unless `(P.+0x14 − 1)·d < sx(P.+0x6e w)` (d as in `0x42bc5c`).
  j 0..5 (not 2): −1 if byte `P.+0x12 + ROW[j].c` ≠ 0. j = 0xb: class-2 count/ratio test
  (not reached from here). Score = dword `A[k][j].+1` + `A[k][j].+5` + `0x478cf0(j, k)`.
  **On this path only "= −1" matters** (`0x47a5cd`); the score is pure.
- **`0x478cf0(EAX j, EDX k)`** → `0x478b00(j, k)` ≠ 0 → 1; else 1 + Σ over i 0..38 with
  byte `0x4b821c + side*0x5f1 + 39j + i` ≠ 0 and `A[k][i].+0` = 0 of (`A.+1` + `A.+5` + 1)
  (39×39 dependency matrix per side, I). **`0x478b00(j, k)`**: "already have it" byte test:
  j 0..5 → `P.+0x12+j` ≠ 0; 6 → `P.+0x20+base`; 7 → `+0x22+base`; 11 → `+0x21`; 12 →
  `+0x23`; 13 → `+0x24`; 14 → `+0x25`; 15/16/17 → `+0x26/+0x27/+0x28` (+base); 37 → byte
  `P.+0x62+side` (table `0x478af0`); others 0.

### 4.4 `0x47a0bc(EAX k, DX c)` → AX thing (V) — writes

Saves EBX ECX ESI EDI EBP; EDX clobbered. Frame `0x10`.
1. `g` = word `G[k][c].+0`. If g ≠ 0 and byte `G[k][c].+0xa` ≠ 0x80 and `0x47951c(g)` ≠ 0 →
   return g (no writes).
2. Start `x` = g ≠ 0 ? word `T[g].+0x41` (**the stored thing itself is skipped**) : word
   `P.+0x93` (class-3 list head). Walk (next `T.+0x41`): stop at the first x with
   `U.+0x15` ∉ {2, 3} and `0x47951c(x)` ≠ 0.
3. If none: walk class-2 list (`P.+0x8f`): first x with `T.+0x10` bit 7, `U.+0x15` ∉ {2, 3},
   `0x47951c(x)` ≠ 0. May end with x = 0.
4. Writes **in the block of the found thing's owner** `o` = byte `T[x].+0x18` (x = 0 →
   `T[0].+0x18`): dwords `G[o][c].+2/+6` = 0xc0, byte `+0xa` = 0x80, word `G[o][c].+0` = x.
   Then the 35-slot clear (bit 25 of each slot's unit, slot = 0) **in `G[k][c]`** (k, not o).
5. Return x.

At mission start `G.+0xa` was just set to 0x80 by S1, so step 1 never returns early; if the block
was not zeroed before, `G.+0` holds last mission's thing and the walk starts after it.

### 4.5 Registers clobbered by callees (matters only for a register-exact port)

`0x474ad8` EDX; `0x478ed0` ECX EDX; `0x42b958` EBX EDX; `0x47a0bc` EDX; `0x47846c` EDX;
`0x457920` EBX ECX EDX.

### 4.6 State the evaluator reads before `0x457920` updates it

- `P[k].+0x72` bit 2 (human flag, I) is from before S4. `0x41f64c` clears only bits 0, 1, 5
  (`and dl, 0xdc` at `0x41f733`), so bits 2/3 carry over from the previous mission (player 1
  gets bit 2 at `0x41fba8` after these calls).
- `A[k][i].+0` for i > j (previous values), `A.+9`, `G.+0`, `G` slot words: as left by the
  previous mission or zeroed (§9).

## 5. Subtrees analysed separately

### 5.1 `0x479a0c(AX a, DX s)` → EAX heap block or 0 — building-site search (V unless marked)

**Call-graph correction (V):** the listing's `sub_4911b8:` block holds three functions. The real
`0x4911b8` ends at `0x491207`. `0x491208`–`0x491408` and `0x49140c`–`0x4916dc` have no call, jump or
`dd` reference in the listing. A raw byte search of WW.EXE found no absolute pointer to them either,
so they are probably dead. So `0x479a0c` does **not** recurse into `0x47a32c`. The `0x443b78` subtree,
`0x43a850`, `0x42b344`, `0x491168` and `0x4910f0` are **not** in this closure. Real closure:
`0x479a0c` → 41056c, 42421c, 4911b8, 47d890, 4796e8; `0x4796e8` → 47d890, 424e4c, 424f08,
423e58, 425568, 44c208, 423520. No rand and no indirect calls (one jump table, `0x4799f4`).
The only writes are the group record below and the 4-byte block. Everything else only reads,
assuming the ported 423e58 and 425568 are pure.

- Convention: register only. Saves EBX ECX ESI EDI EBP. Frame `0x3c`. Plain `ret`.
  Returns a 4-byte block `{int16 x0, int16 y0}` (footprint top-left) from `0x41056c(4)`, or 0.
  `0x47a32c` frees it with `0x49a486`.
- `o` = byte `T[a].+0x18` (the owner). `Wx` = byte `HT[s].+8`, `Hy` = byte `HT[s].+7` (s 0..5:
  4/4, 5/4, 3/3, 3/4, 3/4, 3/4). `m` = s for s 1..5, and 0 otherwise (table `0x4799f4`).
- **Cache hit:** if word `A[o][m].+9` = a and dword `G[o][s].+2` ≠ 0xc0, return a block with
  the low words of `G.+2/+6`. Nothing is written. **This path is unreachable from `0x47a32c`**,
  because the thing passed has just passed `0x47951c`, which rejects any thing stored in an
  `A[o][*].+9` slot. That holds if `0x44aacc` does not write those slots, and §5.2 says it does not.
- `0x42421c(a, &loc)`: loc = `{T.+4, T.+6}` = (X, Y). Then `0x4911b8(o, sx X, sx Y, ECX 0)`.
  This scans the 20 rectangles at `B[o]+0x745e` (stride 0x14) and returns the first index that
  contains (X, Y), else −1. **The result is discarded** (EAX is overwritten at `0x479b12`), so the call
  has no effect. It also reads dword `[esp−2]` and keeps only its high half (benign).
- **Ring search:** for r = 0..20, with `clamp` = `0x47d890` (clamps to 0..0xbf):
  xl = clamp(X−r), xh = clamp(X+r), yl = clamp(Y−r), yh = clamp(Y+r).
  First the rows: for x = xl..xh, probe (x, yl), then probe (x, yh).
  Then the columns: for y = clamp(yl+1) while y < yh, probe (xl, y), then probe (xh, y).
  **probe(cx, cy):** ax = cx − Wx/2, ay = cy − Hy/2; f = AL of `0x4796e8(a, s, ax, ay)`.
  - f = 0x80: skip.
  - f = 0: return a block `{ax, ay}`. Also write dword `G[o][s].+2` = sx ax, `+6` = sx ay, byte `+0xa` = 0.
  - Otherwise: best = (ax, ay, f). **The last such probe wins.**
  After the rings, if best x = 0xc0 (never set), return 0 with no writes. Otherwise return a block
  and write `G[o][s].+2/+6/+0xa` = best.
  Ring 0 probes (X, Y) twice, and clamping at map edges repeats probes. The exact probe order decides
  which fallback wins, so port it as is.
- **`0x4796e8(EAX a, EDX s, EBX x0, ECX y0)` → AL**, saves ESI EDI EBP (EBX and ECX are clobbered):
  - Returns 0x80 if x0+Wx is off the map, if y0−2 or y0+Hy+2 is off the map, or if any cell fails.
  - Scans cx = x0..x0+Wx−1 and cy = y0−2..y0+Hy+1. For each cell:
    1. If terrain class 0/1 (`0x424e4c`) or 6/7 (`0x424f08`): flag |= 8.
    2. `u = 0x423e58(2, cx, cy)`. If u = a: flag |= 1. If u is another unit: 0x80.
       If there is no unit, the cell must be terrain 0/1/6/7 or pass `0x425568(sx a, &{cx,cy}, 0)`, else 0x80.
    3. A building `b = 0x423e58(1, cx, cy)` there must satisfy all of: `0x44c208(b)` = 4,
       `T[b].+0` = s, `T[b].+4/+6` = (x0, y0), and `0x423520(b)` = 0. Otherwise 0x80.
    4. A map word with ground `0xe800` → 0x80.
- Pure leaves:
  - `0x42421c` copies `T.+4/+6` to `[EDX]`.
  - `0x47d890` clamps.
  - `0x424e4c` and `0x424f08` classify the ground of map word `0x4f1f28` (`w>>11` ∈ {0,1} and
    `w&0xf800` ∈ {0x3000, 0x3800}).
  - `0x44c208(b)`: H = `0x503f28 + 7·T.+2`. Returns 4 if word H.+2 = 0, 2 if H.+2 ≤ word
    `HT[T.+0].+1`/2, else 0.
  - `0x423520(b)` ("a worker is on it", I): a scan of `[0x4b3ae4]` entries at `0x5425b8 + 9i`
    (`% 0x800`, using `idiv`) for a unit with `U.+2` = b and `U.+0x15` in 0x0b..0x10 (house) or
    0x46..0x48 (car).
- Effect on `0x47a32c`, j 0..5:
  - 0 → **R** (resets `G[k][j]`).
  - A block → `G[o][j].+2/+6/+0xa` hold the site. The block is freed, then `0x478d70`. If that
    returns −1, **R2** resets `G[k][j]`. Otherwise the site stays.
  - `o` = k is expected (the thing comes from `P[k]`'s lists) but is not checked (I).

### 5.2 `0x44aacc`, `0x44b4ec`, `0x44b470`, `0x42c75c` (V unless marked)

None of these call rand. Only the `0x48198c` subtree touches the heap (see below).
In this code `T.+0` is the subtype (index into HT/UT) and `T.+1` is the kind (1 house, 2/8 unit,
3 car). House-type category = byte `HT.+0` (0..5); HT index = side·6 + category.
So in `0x47a32c`, j 0..5 means "build a house of category j", and `G[g]` is the build record for
category g (I).

**`0x44aacc(AX k, DX category c (signed), BL subtype s)` → mask or −1.**
Saves ECX ESI EDI EBP. EBX and EDX are clobbered. **Read-only.**
1. Campaign locks, skipped when `[0x4b66ec]` = 1. With r = byte `[0x4b342e]` and m = dword
   `[0x4b66e8]` (signed), return −1 when:
   - r 0: (c = 5 and m ≤ 2) or m = 5 (every category);
   - r 1: (c = 4 and m = 0) or (c = 5 and m ≤ 2);
   - r 2: c = 5 and m ∈ {0, 2}, or c ∈ {1, 3} and m = 0;
   - r 3: c ∈ {3, 4} and m = 0.
2. side' = `0x42b3c0(P.+0x70)` (race of the player's thing; −1 when the subtype is outside the
   race ranges). cost = sx word `HT[side'·6 + c].+0xe`. If cost > dword `P.+2` (unsigned compare),
   set bit 0x1. With side' = −1 the index is c − 6, which reads before the table.
3. By `P.+0` side (c compared unsigned):
   - **side 0:** c 3, 5: s ≠ 0xe → 0x10000; `P.+0x2d` = 0 → 0x100; `P.+0x12` = 0 → 0x2.
     c 4: s ∉ {0xd, 0xe} → 0x8000; `P.+0x13` = 0 → 0x4.
   - **side 1:** c 3: s ∉ {0x17, 0x18} → 0x8000; `+0x12` = 0 → 0x2; `+0x13` = 0 → 0x4.
     c 4: 0x8000 rule; `+0x13` → 0x4. c 5: s ≠ 0x18 → 0x10000; `+0x12` → 0x2; `+0x37` → 0x100;
     `P.+0x66` bit 0 clear → 0x800000.
   - **side 2:** c 3: s ≠ 0x22 → 0x10000; `+0x41` = 0 → 0x100. c 5: the same plus `+0x12` → 0x2.
     Then, for any c: s = 0x22 clears 0x100.
   - **side 3:** c 3: s ∉ {0x2b, 0x2c} → 0x8000; `+0x51` = 0 and `+0x52` = 0 → 0x2000; `+0x4a` = 0 → 0x80.
     c 4: 0x8000 rule; `+0x17` → 0x40; `+0x13` → 0x4; `+0x12` → 0x2.
   - **Other categories or sides:** return the mask as built so far.

   In `0x47a32c`, result 0 = buildable. Exactly 0x10000 means "this worker's subtype is wrong",
   and the evaluator then retries with the class-3 list.

**`0x44b4ec(AX category, DX x, BX y, CL k; stack force)` → EAX thing or 0. `ret 4`** (the callee
pops `force`). Saves ESI EDI EBP; EBX ECX EDX clobbered. **No global writes.**
1. `h = 0x423e58(1, DL x, BL y)` (byte coordinates). If h ≠ 0 and `HT[T[h].+0].+0` = category,
   return h at once. There is no owner, damage or reachability check here.
2. Otherwise walk the house list (head `P.+0x7f`, next `T.+0x3d`). Each house must pass:
   - matching category;
   - `0x44c208` ≠ 4 (not at 0 HP);
   - `0x48198c(T.x, T.y, x, y)` ≠ 0 (connectivity, I);
   - the entrance cell (`T.+4/+6` + `HT.+3/+5` words) passes `0x425568(−1, &e, 1)`.
3. A "found" flag (ESI) is **never reset**. While it is 0, the footprint is scanned with
   `0x4820a8(−1, entrance, cell)`. With force ≠ 0 the flag is set anyway. From `0x47a32c`
   force = 1, so the scans cannot change the result, but they still run until the first house sets the flag.
4. Return the nearest qualifying house: Chebyshev distance from (x, y) to the footprint centre,
   unsigned word compare, strict `<`, start value 65000, first house wins ties.
5. The upper half of EAX can be garbage; callers test AX only (`0x47a7dd` etc. do).

`0x48198c` and `0x4820a8` were not outlined. Checked here (V by closure and grep):
- no rand in either closure;
- no store to an absolute global address in 48198c, 4804f4, 48034c, 4820a8, 47d4e8, 482024 or 43cae4.

`0x4804f4` and `0x48034c` (under `0x48198c`) allocate with `0x41056c` and free with `0x4105a8`
in matching numbers. These are temporary search buffers (I), so they should leave no heap state.
That is **to be confirmed**: they need their own outline before sub-task 3.
`0x48198c` reads the region map `0x605dd0` and the bridge records (`docs/ww1/region-map-481778.md`).

**`0x44b470(AX category, DL k)`** → subtype (zero-extended) of the first house on `P.+0x7f`
(next `T.+0x3d`) with that category and `0x44c208` ≠ 4, else −1. Saves EBX ECX ESI EDI.
So in j 32, ECX is still k when `0x44b4ec` is called.

**`0x42c75c(AL subtype, DL kind, BX w19, CL x; stack y, b14, owner)` → EAX t or 0. `ret 0xc`.**
Saves ESI EDI EBP. Frame 0x14. In call order:
1. `t = 0x424264(kind)` (thing allocator).
   - Search order: first t in 1..0x800 with byte `T.+1` = 0; slot 0x801 is also tried, both past
     the table.
   - Zero the record, set `T.+1` = kind, and push t at the front of the global list
     (`T.+0x4d` = old `[0x4b26d0]`, `T[old].+0x4b` = t, `[0x4b26d0]` = t).
   - For kind 2: `u = 0x42d9d4()` (first unit in 1..255 with `U.+0` = 0; unit 256 is also tried;
     the unit is zeroed). `T.+2` = u and `U.+0` = t.
   - **t = 0:** `0x4183cc(0x41094c(0x80000448, 0xa0), 0xa0)` posts a timed message into the four
     slots at `0x4da378` (timers `0x4da4e8`; shifts them with `0x49a800` when all are full;
     unbounded strcpy). Return 0.
2. `T.+0x19` w = BX, `T.+0` = subtype; `U.+0x10` w = `UT.+1` w; `T.+0xa` d = `UT.+0x13` d.
3. `0x425210(t, x, y)` links the cell chain **while `T.+4/+6` are still 0**.
4. `U.+0x14` = b14; `0x426da4`: `T.+4` = x, `T.+6` = y; `T.+0x18` = owner; `0x42b344(t, 0)`;
   `0x424204(&U.+0x23, 0x1000, 2)`; `U.+2` w = 0.
5. `U.+0x13` = `UT.+0xa`, `U.+0x1b` = `UT.+0x10`, `U.+0x1c` = `UT.+0xf`, `U.+0x1d` = `UT.+3`;
   `U.+0xc` w = `U.+0xe` w = 0xc0; `U.+0x1e` = `UT.+0xe`.
   If `UT.+0` = 0xc and `UT.+0x12` ≠ 0: `U.+0x27` = 0xff.
6. `T.+0x10` bit 31: set (op 1) if owner = byte `[0x4b342c]`, or if `P.+0x72` bit 3 and
   `[0x61254c]` ≠ 0. Otherwise clear it.
7. If `P.+0x72` bit 5 and `UT.+0` ∉ {0xb, 0xc, 0xd}: `T.+0xa` = `UT.+0x13` + 0x2a.
8. Append to the unit list `P.+0x83/+0x85` (links `T.+0x3b/+0x3d`).
9. Append to the class list `P.+0x87+4c/+0x89+4c`, with c = `UT.+0` (links `T.+0x3f/+0x41`).
   For the four S5 subtypes c = 1. Their UT values (class/HP/+3/+0xa/+0xe/+0xf/+0x10/+0x12/+0x13):
   - 0xc: 1/100/8/0x14/1/7/2/0x3c/0x80010028;
   - 0x16: 1/100/8/0x14/0/5/2/0/0x8001002e;
   - 0x20: 1/0x73/8/0x14/0/8/2/0/0x80010034;
   - 0x2a: 1/0x73/9/0x14/3/6/2/0x32/0x8001003a.
10. Return t.

**Open point from this pass:** `docs/ww1/memory-map.md`'s entry for `0x43b89c` indexes the list at
`0x54419d + 0x101·to`. That is `P[to+1].+0x7b` in this numbering, so its player numbering should be
rechecked against the `P.+0x83` unit list used here.

## 6. Block layout `B[k]` as far as this routine shows (V offsets, I names)

| Offset | Size | Written by `0x457920` path | Meaning (I) |
|---|---|---|---|
| `+0` | d | profile (S2) | dispatch index for `0x4578a0` (`[0x4b66c4 + 4*B.+0]`: 0 → 0x4774f4, 1 → 0x477e7c, 2 → 0x4775c0, 3..7 → 0x4774f8) |
| `+4` | d | k | owner id (0xff after `0x4578bc`) |
| `+8` | b | flags | |
| `+9`..`+0x7088` | 0x7080 | zero | (0x4800 + 0x2400 + 0x480: map-sized arrays? 0x4800 = 192·96, 0x2400 = 96·96, 0x480 = 96·96/8, I) |
| `+0x7089` | b | 0 | |
| `+0x708a` | d | 0 (after `&= ~d` by R2) | bitmask of active groups (`ROW.d`) |
| `+0x708e`..`+0x7092` | 5 | – | unknown |
| `+0x7093`..`+0x70c6` | 13 d | −1 | |
| `+0x70c7` | d | 0 | |
| `A[j]` = `+0x70cb + 11j`, j 0..38 | 11 | `+0` b available (4793c8), `+1` d weight (profile), `+5` d 0 | `+9` w thing in progress (not reset) |
| `+0x7278`..`+0x745f` | `G[g]` = `+0x7278 + 0x51g`, g 0..5 | `+0` w thing (not reset by S1), `+2` d 0xc0, `+6` d 0xc0, `+0xa` b 0x80, `+0xb` 35 w slots (zeroed) | work groups |
| `+0x7460`..`+0x75ee` | | – | unknown |
| `+0x75ef` | b | c (S7) | |
| `+0x75f0` | d | 0 | |
| `+0x75f4`..`+0x7627` | 13 d | −1 | |

## 7. Table `ROW[j]` = `0x4b7acc + 16j` (V, from WW.EXE)

| j | a | b | c | d | j | a | b | c | d |
|---|---|---|---|---|---|---|---|---|---|
| 0 | 1 | 1 | 0 | 0x2 | 20 | 1 | 5 | 2 | 0x10000000 |
| 1 | 1 | 1 | 1 | 0x40000000 | 21 | 1 | 5 | 3 | 0x10000000 |
| 2 | 1 | 1 | 2 | 0x1 | 22 | 1 | 5 | 4 | 0x10000000 |
| 3 | 1 | 1 | 3 | 0x4 | 23 | 1 | 3 | 0 | 0x20000 |
| 4 | 1 | 1 | 4 | 0x8 | 24 | 1 | 3 | 1 | 0x40000 |
| 5 | 1 | 1 | 5 | 0x10 | 25 | 1 | 3 | 2 | 0x80000 |
| 6 | 1 | 2 | 2 | 0x40 | 26 | 1 | 4 | 0 | 0x10000000 |
| 7 | 1 | 2 | 4 | 0x20 | 27–31 | 0 | 0 | 0..4 | 0x10000000 |
| 8–10 | 1 | 2 | 12 | 0x10000000 | 32 | 0 | 2 | 3 | 0x10000000 |
| 11 | 1 | 2 | 3 | 0x80 | 33 | 0 | 2 | 4 | 0x10000000 |
| 12 | 1 | 2 | 5 | 0x400 | 34 | 0 | 2 | 0 | 0x10000000 |
| 13 | 1 | 2 | 6 | 0x800 | 35 | 0 | 2 | 1 | 0x10000000 |
| 14 | 1 | 2 | 7 | 0x100 | 36 | 0 | 2 | 2 | 0x10000000 |
| 15 | 1 | 2 | 8 | 0x200 | 37 | 1 | 2 | 13 | 0x10000 |
| 16 | 1 | 2 | 9 | 0x1000 | 38 | 1 | 8 | 0 | 0x8000 |
| 17 | 1 | 2 | 10 | 0x2000 | | | | | |
| 18, 19 | 1 | 5 | 0, 1 | 0x10000000 | | | | | |

`0x47a4e7` and `0x47a515` read `c` as a word / `sar 16` of the dword at `ROW.+6` (same value).

## 8. Effect of the 14 single-player mission-start calls, in order

Arguments `(k, 0, 1, 0)` for k = 0..12, then `(0, 1, 1, 0)`. Branches taken (V from the arguments):
S6 is never taken (`[0x4b66ec]` ≠ 1 on this path). `0x47846c` step 1 is skipped (profile 0 or 1).
All weights `A.+1` = 0 (profiles 0 and 1 are zero rows).

For each call `(k, p, 1, 0)`:
1. **S1:** for g = 0..5, `G[k][g].+2/+6` = 0xc0 and `+0xa` = 0x80. Each of the 35 slots: clear bit 25
   of `U[T[slot].+2].+0x23`, then slot = 0. With a zeroed block every slot is 0, so the target is
   `U[T[0].+2]`, 210 times.
2. `B.+4` = k. Then for each j = 0..38: `A[k][j].+1` = 0 and `A[k][j].+5` = 0.
3. **k = 1..8 only:** for j = 0..38, `A[k][j].+0` = `0x47a32c(k, j) > 0`. Side effects:
   - j 0..5 can do the following:
     - Rewrite `G[o][j]` through `0x47a0bc`, with o the found thing's owner, normally k.
       This sets `G.+0` = the chosen worker.
     - Clear bit 25 of the slot units (all slots are already 0 here, so this hits `U[T[0].+2]` again).
     - Allocate and free one 4-byte block, and write the site into `G[o][j].+2/+6/+0xa` (`0x479a0c`).
     - Reset `G[k][j]` (R or R2).
     - Clear bits in `B.+0x708a` (R2). Step 4 then overwrites that field with 0.
   - Every other j only reads.
   - k = 0 and 9..12 skip the evaluator: their `A.+0` bytes are **not written** and keep their old values.
4. `B.+0` = p. `B.+0x708a` = 0, `B.+0x70c7` = 0, `B.+0x7089` = 0, `B.+8` = 1.
   Zero `B+9..+0x7088`. `B.+0x75f0` = 0. The 13 + 13 dwords = −1.
5. k = 1..9 and 11: `P[k].+0x72` = (old | 8) & ~4.
6. k = 9 and 11, when `P[k].+0x70` = 0 and side ≤ 3: create an off-map thing of type `base`
   owned by k (§5.2), and store it in `P[k].+0x70`.
7. `B.+0x75ef` = 0.

The 14th call `(0, 1, 1, 0)` repeats steps 1, 2, 4 and 7 for `B[0]` with `B.+0` = 1. Step 1 clears
the slots again; they are already 0.

After all 14 calls, `0x41fba3` sets `P[1].+0x72` = (old | 4) & ~8. Then, for each k with bit 8 set
(that is k = 2..9 and 11, plus any k that kept bit 8 from earlier), `0x455f38(k)` runs. In network
mode only the `(0, 1, 1, 0)` call happens, on zeroed blocks. S6 then walks the list headed at
`0x5440a4`, whose contents are unknown.

## 9. Entry state that matters (and where it can come from)

The routine reads a great deal of state that it does not reset:
- `G.+0`, the `A.+9` words, `A.+0` of later records (and of k = 0, 9..12), the bytes of
  `B.+0x7460..0x75ee` (the 20 rectangles at `+0x745e` read by `0x4911b8`), and `P.+0x72` bits 2/3.

In single player, blocks are zeroed only by `0x4578bc`. Its callers:
- `0x415e04` (world teardown, all 13 blocks when `[0x4b2663]`; called from 7 places,
  among them `0x41fe49` and `0x448cdd`/`0x448ec3`)
- `0x415de1` and `0x45a345` (single player).

So whether a block is zero at mission start depends on how the previous mission ended, and on the
first run it is zero (.bss) (I). **A check must seed and dump the 13 blocks before the calls**, not
assume zero.

Other inputs read:
- `P[k].+2`, `+0x12..+0x17`, `+0x1f+t` (type counts), `+0x51`, `+0x52`, `+0x62..+0x65`,
  `+0x66..+0x69`, `+0x6e`, `+0x70`, `+0x72`, and the list heads `+0x83`, `+0x87+4c`
  (c 2, 3, 4, 6, 8, 10, 12).
- `T.+0`, `+2`, `+4`, `+6`, `+0x10`, `+0x18`, `+0x3d`, `+0x41`.
- `U.+0x15`, `+0x23`, `+0x26`, `+0x61`.
- Houses `0x503f28`, cars `0x4e9815`, and the list `0x5425b8` with count `[0x4b3ae4]`.
- The thing map, passability, and the globals `[0x4b66ec]`, `[0x4b66e8]`, `[0x4b342e]`.

## 10. Proposed port split (testable sub-tasks, dependency order)

1. **Pure predicates and costs** (no writes): 478ed0, 479040, 42b958, 42bc5c, 47945c, 47951c,
   47966c, 4795f0, 474ad8, 474b70, 4513bc, 478b00, 478cf0, 478d70, and the tables in §4.3/§7.
   - Direct-call check: per routine, about 50 seeded player/thing/unit states that cover every branch.
     Include side > 3, unsigned-compare edges (cost > money − pending when the difference is negative),
     the `idiv` divisors, and `P.+0x72` bit 2 with `[0x4b342e]`/`[0x4b66e8]` set to 0/1/2.
2. **Site search** 4796e8 + 44c208 + 423520 + 424e4c/424f08 + 4911b8 + 479a0c.
   - Check: returned block contents (walk the pointer, never compare addresses), `G[o][s].+2/+6/+0xa`,
     and NULL on map edges. Include ring clamping and a last-wins fallback (fixture with only f = 8 sites).
3. **Group pick** 47a0bc plus §5.2's 44aacc/44b4ec/44b470.
   - Check: `G` records of every block and `U.+0x23` of all units.
4. **Evaluator** 47a32c, with 4793c8 over j = 0..38.
   - Check: the `A[k][*].+0` bytes and all side effects above, for k 1..8 on each campaign level.
   - Mutants: flip the unsigned cost compare; drop the R2 slot clear.
5. **Thing creation** 42c75c (§5.2) plus S5.
   - Check: `P[9]`/`P[11].+0x70`, the new `T`/`U` records, cell chains, `T.+0x10`, and RNG state.
6. **`0x457920` wrapper** (S1–S7) plus 47846c, 4938c8, and the network S6 walk.
   - Check: the whole mission-start sequence (14 calls) on real levels, with zeroed and with
     non-zeroed (seeded "previous mission") blocks, plus one network map.

## 11. What a QEMU differential check should dump

- **AI blocks:** `0x580a80`–`0x5e0a87` (13 × 0x7628 = 0x60008 bytes; byte-compare everything).
  Report diffs by field using §6.
- **Players:** `0x544021`–`0x544d2d` (P[0]..P[12], 13 × 0x101). Include the word at `0x5440a4`.
- **Things:** `0x5044a0`, 0x800 × 0x7c. Units: `0x4ea7a0`, 0xff × 0x78. Houses: `0x503f28`, 200 × 7.
- **Thing map:** `0x4f1f28`, 0x12000 bytes (only changes if `0x42c75c` links a thing).
- **Heap:** nothing persists from this routine; the block from `0x479a0c` is freed at once. To
  check `0x479a0c` itself, dump the block's 4 bytes from a direct call. List walks: P-lists
  `+0x83` (next `T.+0x3d`) and `+0x87+4c` (next `T.+0x41`) for k 0..12, compared as index
  sequences; the cell chains touched by `0x42c75c`/`0x4253ec`.
- **RNG:** the CRT state at thread block `+0x0c` (`[0x61de10]+0xc`), before and after (§5.2).
- **Watched globals:** `0x4b66ec`, `0x4b66e8`, `0x4b342e`, `0x4b2663`, `0x4b3ae4`.
- **Entry state:** the same areas captured before the first call, so the check can tell
  carried-over block contents from new ones.

## Corrections (2026-12-11)

- `docs/ww1/site-search-48198c.md`: `0x48198c` and `0x4820a8` are reached through `0x44b4ec`
  (`0x44b5ee`, `0x44b6af`), not `0x479a0c`. Their heap use is in `0x4804f4` and is freed per
  call. `0x47faa8`/`0x47fb14` write `[0x612484]` back with the value they read (a global write §5.2
  missed).
- `0x479a0c`, `0x4796e8`, `0x44c208` and `0x423520` are ported and checked as described in §5.1
  (TASKS 2.1k5b), with one difference: in `0x4796e8` a cell with another unit returns 0x80
  whatever its owner (the owner compare at `0x479853` has no effect).
