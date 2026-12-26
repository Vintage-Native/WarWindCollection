# Region maps `0x481778` (land/water regions, obstacle components, bridge spans)

Static outline (2026-12-11), written by an analysis pass over `checks/ww1/WW.disasm.txt`. Since then it
has been ported (`source/ww1/core/region_map.{hpp,cpp}`) and checked against the original by
`checks/ww1/check-mission-start.py` (TASKS 2.1k2a). The port follows the instructions; where the two
disagree, the port and its check are authoritative.

Source: `checks/ww1/WW.disasm.txt`, labels `sub_481778:` (line 142949) and the routines below.
V = verified (instructions read), I = inferred (purpose or meaning only).
Conventions as in `docs/ww1/mission-startup.md`: `T[i]` = thing `0x5044a0 + i*0x7c`. `M[y][x]` = thing-map word
`0x4f1f28 + y*0x180 + 2x`, `G(x,y)` = `M[y][x] & 0xf800` (ground code, unsigned 16-bit compare).
`R[y][x]` = byte `0x605dd0 + y*0xc0 + x`, `B[y][x]` = dword `0x5e1dd0 + 4*(y*0xc0 + x)`.
`clamp(v)` = `0x47d890` (signed: `v<0 → 0`, `v>0xbf → 0xbf`, V). "In range" below means `clamp(v) == v`.

**Caller (V):** `0x415f1c` calls it once at `0x416086`, after its two nested 0..0xbf loops (the pass-map
rebuild). `0x415f1c` is TASKS 2.1k2.

**What it builds (I, from the code):**

| Output | Width | Meaning |
|---|---|---|
| `R` `0x605dd0` (0x9000 bytes) | byte, unsigned | **region label** of each cell that is not `0xe000` and not `0x6000`–`0xd800`. 8-connected flood fill. Water (`G == 0xf000`) and non-water cells are never joined. 0 = not labelled. |
| `[0x61248c]` | byte | last label handed out (1..0xff). Not decremented when regions merge. |
| `[0x612480]` | dword | scratch: 1 when the fill in progress is a water region. After the routine: the value for the last fill. |
| `B` `0x5e1dd0` (0x24000 bytes) | dword | **obstacle component id** of each cell with `G` = `0xe000`, `0x3000`, `0x3800` or `0x6000`–`0xd800`. 4-connected fill. 0 = none. |
| `[0x612488]` | dword | number of obstacle components (= the last id). |
| `0x60edd0` (0x36b0 bytes = 1000 × 14) | records | **bridge spans**, built from type-4 things. See `0x47fb80`. |
| `[0x612484]` | dword | number of bridge records. |
| `[0x4ba48c]` | dword | scratch list head for region merges. 0 on entry (DGROUP initial value 0, V from WW.EXE) and 0 after each `0x480fc4`. |

Cells with `G` = `0x3000`/`0x3800` are in both `R` and `B` (V). Neither table is read by the other
fill. So the two fills are independent and could be run as two passes with the same result (I, from
data flow). The port should keep the original interleaving anyway.

Readers outside this subtree (V by xref, purpose unknown): `R` and the bridge table are read by
`0x47f980` (label at clamped-valid (x,y), else 0), `0x47faa8` / `0x47fb14` (EAX packed
`{word x, word y}` → record `+8` / `+9` of the first bridge record containing the point, else 0),
`0x4804f4`, `0x48198c`, `0x482268`, `0x483920`, `0x483b58`, `0x483cb4`, `0x4855fc`, `0x4193d4`.
`0x612488` and `B` are also used by `0x48147c`, `0x4814e0`, `0x481544`, `0x4816a4` (purpose unknown).
`0x61248c` is read by `0x4804f4`. The only `0x4811f4` callers outside itself are `0x48186a` (here) and
`0x481471`. That one sits in an unlabelled block at `0x481460`: `(EAX x, EDX y)` → `0x4811f4(y, x, 1, x; push x)`.
The listing has no reference to `0x481460`, so it is dead or reached through a pointer (unknown).

**No rand (V by call graph):** no call to `0x49a7cc` in the subtree. Callees: `0x49a6a0`, `0x424f08`,
`0x424f48`, `0x480fc4`, `0x480f6c`, `0x480ed4`, `0x480ab0`, `0x4808c8`, `0x4809bc`, `0x480850`,
`0x45ea84`, `0x45ea50` → `0x41056c` (`0x49a397`, `0x41051c`), `0x4105a8` (→ `0x49a486`), `0x4811f4`,
`0x48106c`, `0x481130`, `0x47d890`, `0x47fb80`, `0x423e58`, `0x47f9ac`, `0x424024`.

**Error path (V):** only `0x41056c(8)` in `0x45ea50`. On allocation failure it calls
`0x41051c(3, "Unable to allocate %d bytes", 8)`, level 3 = terminal message box, then quits
(`docs/ww1/memory-map.md`). There is no other error check.

## 1. `0x481778` — driver (V)

- Args: none. Saves EBX ECX EDX ESI EDI EBP. Frame `sub esp, 8`. Plain `ret`.
- Locals: `[esp]` = `y*0xc0`, `[esp+4]` = byte offset into `B` (`4*(y*0xc0+x)`, +4 per x).
  EDI = y, ESI = x, EBP = `y*0x180 + 2x`.
- Order:
  1. byte `[0x61248c]` = 0, dword `[0x612488]` = 0 (both before the memsets).
  2. `memset(0x605dd0, 0, 0x9000)`, then `memset(0x5e1dd0, 0, 0x24000)`.
  3. For y = 0..0xbf (outer), x = 0..0xbf (inner):
     - a. If `G(x,y) != 0xe000` and `!0x424f48(x,y)` and `R[y][x] == 0`, call `0x480fc4(EAX x, EDX y)`.
     - b. Re-read `M[y][x]`. If `G == 0xe000` or `0x424f08(x,y)` or `0x424f48(x,y)` (short-circuit, in
       that order), and `B[y][x] == 0`: `[0x612488]++`, then `push x; 0x4811f4(EAX y, EDX x, EBX 1, ECX x)`.
       Note the swap: `0x480fc4` takes x in EAX, `0x4811f4` takes y in EAX.
     - The coordinates passed to `0x424f08`/`0x424f48` are zero-extended 16-bit values.
  4. `0x47fb80()`, then `0x47f9ac()`.

## 2. Ground predicates (V)

| Routine | Args | Result |
|---|---|---|
| `0x424f48` | AX x, DX y (`and edx, 0xffff`; x via `mov dx, bx`) | 1 when `0x6000 <= G <= 0xd800` (unsigned), else 0 |
| `0x424f08` (address taken too) | same | 1 when `G == 0x3000` or `G == 0x3800`, else 0 |

Both save EBX only, and read `M` without a bounds check. All callers in this subtree pass in-range coordinates (V).

Define `passR(x,y)` = `G != 0xe000 && !0x424f48(x,y)` (cells that can be labelled) and
`water(x,y)` = `G == 0xf000`. Define `obst(x,y)` = `G == 0xe000 || 0x424f08 || 0x424f48`.

## 3. Region fill (`R`)

### 3.1 `0x480fc4(EAX x, EDX y)` — seed one region (V)

- Saves EBX ECX ESI EDI EBP. EDX is an argument and is not saved. No frame.
- Steps:
  1. `[0x612480]` = `water(x,y)` (dword 0/1).
  2. `L = 0x480f6c(x, y)`. If `L == 0`:
     - if byte `[0x61248c] == 0xff`, `L = 1` and the counter stays `0xff`;
     - otherwise `[0x61248c]++` and `L` = the new value.
  3. `0x480ab0(EAX y, EDX x, EBX 1, ECX x; stack: x, 1, L)`. The pushes are `L`, `1`, `x`, so x is the first stack argument. The callee pops 12 bytes. The result is ignored.
  4. Merge: for each node `n` of the list at `[0x4ba48c]`, in list order (most recently prepended first): `0x480850(EAX L, EDX n.value)`, then `free(n)` via `0x4105a8`. Then `[0x4ba48c]` = 0.

### 3.2 `0x480f6c(EAX x, EDX y)` — adopt a neighbour's label (V)

- Saves EBX ECX ESI EDI EBP. Frame 8 bytes.
- Scans rows r = y-1..y+1 (outer) and columns c = x-1..x+1 (inner), skipping (x,y). Returns the first non-zero
  `0x480ed4(EAX c, EDX r)`, else 0.

### 3.3 `0x480ed4(EAX c, EDX r)` (V)

- Saves EBX ECX. Clamps both coordinates first: `c' = clamp(c)`, `r' = clamp(r)`.
- Returns 0 if `water(c',r') != [0x612480]`, or `G(c',r') == 0xe000`, or `0x424f48(c',r')`. Otherwise returns `R[r'][c']`.
- At the map edge the clamped "neighbour" can be the centre cell itself, or a cell already visited. Port the clamp as written.

I: fills are 8-connected (§3.4), so a labelled same-class 8-neighbour of an unlabelled seed only exists
when an earlier fill was cut by the depth limit (or the label counter saturated). This call continues
such a fill under the old label.

### 3.4 `0x480ab0` — recursive scanline fill (V)

**Convention (V):** EAX y, EDX x, EBX dy (±1), ECX pL. Stack: `[+0x58]` pR, `[+0x5c]` depth, `[+0x60]` L
(after its 3 pushes and the 0x48-byte frame). `ret 0xc`: the callee cleans. It saves ESI EDI EBP only, so EBX and ECX
(argument registers) are clobbered. Returns EAX = xR, the right end of the span it filled, or x when it
refused. `pL`/`pR` = the parent span. The seed call passes `pL = pR = x`, depth 1.

Locals: `[esp]` xR, `[esp+4]` xL (both start at x), `[esp+0x2c]` y, `[esp+0x24]` pL, plus per-pass copies.

1. If `y < 0` or `y > 0xc0` → return x. Note `0xc0` is accepted: off by one, unreachable here because every recursive call has y in range (V).
2. If `depth >= 200` (`0xc8`, signed) → return x **without marking**.
3. `R[y][x] = L` (byte).
4. `0x4808c8(EAX y, EDX &xL, EBX L)`, then `0x4809bc(EAX y, EDX &xR, EBX L)`: extend left, then right (§3.5).
5. **Forward row** `ny = y+dy`. If it is in range: x from `clamp(xL-1)` to `clamp(xR+1)` inclusive (skipped when lo > hi). For each cell `(cx, ny)`, check in this order:
   - skip unless `water(cx,ny) == [0x612480]`; skip if `G == 0xe000`; skip if `0x424f48(cx, ny)`;
   - `v = R[ny][cx]`. If `v == 0`: `cx = 0x480ab0(ny, cx, dy, xL, xR, depth+1, L)`. Then continue at `cx+1`.
   - If `v != 0` and `v != L`: if `0x45ea84(v, [0x4ba48c]) == 0` (not in the list), `0x45ea50(&[0x4ba48c], v)` (prepend).
6. **Back row** `by = y-dy`. If it is out of range, steps 6 and 7 are both skipped.
   x from `clamp(xL-1)` to `clamp(pL+1)`, with the same body, recursing with `-dy`, `xL`, `xR`, `depth+1`.
7. Same back row, x from `clamp(pR-1)` to `clamp(xR+1)`.
8. Return xR.

- The loop bound (`hi`) is computed once per pass. After a recursion the loop index jumps to the child's xR,
  so it can pass `hi` and end (V).
- The 16-bit y given to `0x424f48` is the unclamped `y±dy`, which equals the in-range value (V).
- **Depth limit quirk (V):** at depth ≥ 200 the cell stays 0 and the parent continues at x+1. That
  next cell also refuses (same depth). The driver later reseeds those cells. `0x480f6c` then gives them
  the neighbouring label, or the merge list joins them.
- **Recursion bound:** ≤ 199 active frames of `0x480ab0`. Each is 100 bytes (12 args + ret + 12 saved + 0x48), so about 20 KB.
  There are no other stack or queue arrays.

### 3.5 Span extenders `0x4808c8` (left) and `0x4809bc` (right) (V)

- Args: EAX y, EDX → dword x (in/out), EBX L. They save ECX ESI EDI EBP. Frame 8 bytes.
- They step from x towards x-1… (or x+1…). They stop at:
  - a coordinate outside 0..0xbf;
  - `water != [0x612480]`;
  - `G == 0xe000`;
  - `0x424f48`;
  - `R != 0`. If that label is not L and not yet in the merge list, they prepend it, then stop.
- Otherwise they write `R = L` and continue.
- Out: `*EDX` = the last cell written (left: `ebx+1`; right: `ebx-1`).
- Both clobber EBX/EDX contents (V).

### 3.6 Merge `0x480850(EAX new, EDX old)` (V)

- Saves EBX ECX. Replaces every byte of `R` (0..0x8fff) equal to `old` with `new`. `old` is compared as a
  zero-extended byte against the full dword.
- The list values are labels 1..0xff, so the order of the merges does not change the result (I).
- The unlabelled block at `0x480878` (right after the `ret`) is an EAX-only variant that walks `[0x4ba48c]` itself. The listing has no reference to it (dead or reached through a pointer, unknown), and it is not used here.

### 3.7 List helpers (V)

| Routine | Args | Effect |
|---|---|---|
| `0x45ea84` | EAX value, EDX head | returns the first node with `node+0 == value`, else 0 |
| `0x45ea50` | EAX → head, EDX value | `malloc(8)` (zeroed), `{value, old head}`, head = node (prepend). Both branches are equivalent. |

Saved registers: `0x45ea84` EBX; `0x45ea50` EBX ECX.

**Label quirks:**
- Labels are bytes. After 255 fresh labels, every new region gets label 1 and silently joins region 1 (V: `0x48100e`).
- Merged labels are not reused, and `[0x61248c]` keeps counting.

## 4. Obstacle components (`B`)

### 4.1 `0x4811f4` — recursive 4-connected scanline fill (V)

**Convention (V):** EAX y, EDX x, EBX dy, ECX pL, one stack argument pR (`[esp+0x38]`). `ret 4`: the
callee cleans. Saves ESI EDI EBP only; EBX and ECX are clobbered. Returns EAX = xR.

Locals: `[esp]` xR, `[esp+4]` xL, `[esp+0xc]` y, `[esp+0x18]` pL.

1. If `y < 0` or `y > 0xc0` → return x. `0xc0` is accepted (off by one).
   - With y = 0xc0 the store below would hit `0x5e1dd0 + 4*(0x9000+x)` = `0x605dd0 + 4x`, i.e. `R`.
   - That is unreachable from `0x481778`: y is always in range (V).
   - Whether `0x481460` can pass y = 0xc0 is unknown.
2. `B[y][x] = [0x612488]` (no check).
3. `0x48106c(EAX y, EDX &xL)`, then `0x481130(EAX y, EDX &xR)` (§4.2).
4. **Forward row** `ny = y+dy`, if in range. x = xL..xR (**no ±1**, so 4-connected):
   - recurse if `obst(x,ny)` and `B[ny][x] == 0`: `x = 0x4811f4(ny, x, dy, xL; push xR)`;
   - then x+1. The bound `[esp]` is re-read each step (it is constant).
5. **Back row** `by = y-dy`. If it is out of range → return; steps 5 and 6 are both skipped.
   x = xL..pL inclusive (skipped if xL > pL), recursing with `-dy`.
6. x = pR..xR inclusive, same back row, recursing with `-dy`.
7. Return xR.

The `obst` test order is: `G == 0xe000`, then `0x424f08`, then `0x424f48`, with 16-bit coordinates.
There is no water class and no depth argument.

**Recursion (V): unbounded.** Each frame is 60 bytes (ret + 12 saved + 0x28 locals + 4-byte arg). There is no explicit stack.

- I: depth grows roughly with the number of spans along a serpentine path through one component. The worst case for 192×192 is thousands of frames.
- WW.EXE's PE header reserves and commits 0x10000 bytes of stack (V, read from the installed WW.EXE). Whether mission start runs on that thread, and the real maximum depth per level, are unknown.
- A port should use recursion with a large enough stack, or an explicit stack that reproduces the same visit order exactly. The visit order matters only for which id a cell gets: every component gets one id either way, and the id is fixed before the fill (I).

### 4.2 Span extenders `0x48106c` (left) and `0x481130` (right) (V)

- Args: EAX y, EDX → dword x (in/out). They save EBX ECX ESI EDI EBP. Frame 8 bytes.
- They step left (or right) while the coordinate is in 0..0xbf, `obst(x,y)` holds and `B == 0`. Each step writes `B = [0x612488]`.
- Out: `*EDX` = the last cell written.

## 5. Bridge spans `0x47fb80` (V)

Saves all six registers. Frame `0x3c`. Plain `ret`. Locals: `[esp]` y, `[esp+0xc]` x, `[esp+0x14]` thing.

The flags `w0` `[+0x18]`, `w1` `[+0x20]`, `w2` `[+0x24]`, `w3` `[+0x1c]` are bytes. `[+0x28]` = `h` (orientation). The labels `a` `[+0x38]`, `b` `[+0x2c]`, `c` `[+0x30]` and `d` `[+0x34]` are bytes.

**Record (14 bytes at `0x60edd0 + 14*i`):**

| Field | Contents |
|---|---|
| `+0` | word x0 |
| `+2` | word y0 |
| `+4` | word x1 |
| `+6` | word y1 |
| `+8` | byte start label |
| `+9` | byte end label |
| `+0xa` | dword h (0/1) |

The words are compared zero-extended against signed ints.

1. `memset(0x60edd0, 0, 0x36b0)`; `[0x612484]` = 0.
2. For y = 0..0xbf (outer), x = 0..0xbf (inner): `t = 0x423e58(AL 4, DL x, BL y)`, the type-4 thing covering the cell (ported; `docs/ww1/memory-map.md`). Skip if 0. Then:
   - `tx` = signed word `T[t].+4`, `ty` = signed word `T[t].+6`. Both are read as `dword[+2] sar 16` and `dword[+4] sar 16`.
   - `Lb(x,y)` = `R[y][x]` if both are in range, else 0.
   - Labels: `a=Lb(tx,ty)`, `b=Lb(tx+1,ty)`, `c=Lb(tx,ty+1)`, `d=Lb(tx+1,ty+1)`.
   - Water flags: `w0=water(tx,ty)`, `w1=water(tx+1,ty)`, `w2=water(tx,ty+1)`, `w3=water(tx+1,ty+1)`. These are raw `M` reads with **no bounds check**.
   - `h` = byte `T[t].+8 > 2` (unsigned).
   - For each corner whose flag is set, look one cell further out, in the order w0, w1, w2, w3. The label is re-read with `Lb` (bounds-checked) and the flag is replaced by `water` of the new cell (raw read):
     - `h == 0` (vertical): w0 → (tx, ty-1); w1 → (tx+1, ty-1); w2 → (tx, ty+2); w3 → (tx+1, ty+2).
     - `h == 1` (horizontal): w0 → (tx-1, ty); w1 → (tx+2, ty); w2 → (tx-1, ty+1); w3 → (tx+2, ty+1).
   - **Skip** if `!w0 && a==b && a==c && a==d`. Only w0 is tested (V, `0x480026`).
   - Search the records i = 0..count-1 until one matches (`found`). Skip a record unless `+0xa == h`. Then:
     - Vertical: if `ty == y1+1 && tx == x0 && +9 == 0` → `y1 = ty+1`.
     - Horizontal: if `tx == x1+1 && ty == y0 && +9 == 0` → `x1 = tx+1`.
     - In both extension cases, `+9` = the label of the first corner in order (a,w0), (b,w1), (c,w2), (d,w3) whose flag is 0. If all four flags are set, `+9` is not written. `found` = 1 either way.
     - Otherwise `found` = 1 if `x0 <= tx <= x1 && y0 <= ty <= y1`.
   - If not found, append record `count`:
     - `{tx, ty, tx+1, ty+1}` (words), `+0xa = h`, count++.
     - `+8` = the label of the first corner whose flag is 0. If all flags are set, the first non-zero of a,b,c,d, else 0.
     - `+9` stays 0 (the memset).
     - The two orientation branches (`0x480219` / `0x4802a5`) are equivalent.

**Quirks (V unless marked):**
- **No capacity check.** Record 1000 would start at `0x612480`. It would overwrite `[0x612480]`, the count `[0x612484]`, `[0x612488]` and `[0x61248c]`. Reaching it needs more than 1000 bridge pieces that open new records (I: not expected).
- **Raw `M` reads at the edges.** With `ty = 0`, `ty-1` reads before the map (`0x4f1da8…`). With `ty+2 = 192` it reads `0x503f28…` (the house table). With `tx-1 = -1` or `tx+2 = 192` it reads the neighbouring row's cell. The label reads are bounds-checked (0 outside); the water reads are not.
- A piece found again from one of its other covered cells matches by containment (it uses `tx,ty`, not the scan cell).
- I (meaning): type-4 things are 2×2 bridge pieces (passability: `0xf000` is enterable with a type-4 thing). `+8` and `+9` are the land region labels at the two ends of a chained bridge. The readers are `0x47faa8` and `0x47fb14`.

## 6. `0x47f9ac` — type-5/subtype-5 footprints (V)

Saves all six registers. Frame `0x10`. Locals: `[esp]` y, `[esp+4]` x, `[esp+8]` `y*0xc0`, `[esp+0xc]` `y*0x180`.
Loop y = 0..0xbf (outer), x = 0..0xbf (inner):
- `t = 0x424024(AL 5, DL 5, BL x, CL y)`. If `t != 0` and `G(x,y) != 0xf000`:
  - `v = R[y][x]`;
  - write v to `R` at (tx,ty), (tx+1,ty), (tx,ty+1), (tx+1,ty+1), where `tx` = signed word `T[t].+4` and `ty` = `T[t].+6`.
  - The writes are **unchecked**. tx or ty = 191 spills into the next row or past `R`. Past `R` is `0x60edd0`, the bridge table just built (I: reachability unknown).
- The writes change `R` cells that the scan reads later. Keep the row-major order.

### `0x424024(AL type, DL subtype, BL x, CL y)` (V)

- Saves ESI EDI EBP and clobbers EBX ECX. Frame `0xc`.
- `x >= 0xc0` or `y >= 0xc0` (unsigned bytes) → 0.
- Walk the chain from `M[y][x] & 0x7ff`; the next link is the whole word `T.+0xe`. Stop at the first record whose type `T.+1` is 0, or whose type == AL and `T.+0 == DL`.
  - Chain index 0 → return 0.
  - Quirk: a non-zero index of a type-0 record is returned as the hit for type 5.
- If `T.+0x10 & 0x20` → 0.
- Then a switch on `AL-1` (0..7, table `0x424004`):
  - type 5 → return the thing;
  - types 3/4 check `x,y` against the 2×2 at `T.+4/+6`;
  - types 1 and 2/6/8 check a house footprint or the exact cell;
  - type 7 → 0.
- Only type 5 is used here. There is no coverage check for type 5, so any cell whose chain holds the thing matches.

## 7. Proposed port split (testable sub-tasks)

1. **Predicates and helpers.**
   - Contents: `0x424f08`, `0x424f48`, `0x47d890`, `0x424024` (all eight type branches, or type 5 plus a reached-unported marker for the others).
   - Check: every cell of several levels, compared against the original via QEMU.
2. **Obstacle fill.**
   - Contents: `0x48106c`, `0x481130`, `0x4811f4`, plus the B half of the driver loop.
   - Check: dump `B` and `[0x612488]` after `0x481778` with `0x480fc4`/`0x47fb80`/`0x47f9ac` stubbed to `ret`, or simply compare the full run's `B`.
   - Also record the maximum recursion depth per level from the port.
3. **Region fill.**
   - Contents: `0x480ed4`, `0x480f6c`, `0x4808c8`, `0x4809bc`, `0x480ab0` (depth limit 200), the merge list (`0x45ea84`/`0x45ea50`/free), `0x480850`, `0x480fc4`, plus the R half of the driver.
   - Check: dump `R`, `[0x61248c]`, `[0x612480]` and `[0x4ba48c]` (must be 0).
   - Include a synthetic map with a long serpentine passage to hit the depth limit and the merge list, and one with more than 255 regions for the label-1 saturation.
4. **Bridge spans `0x47fb80`** on the ported `0x423e58`. Check: the 14000-byte table and `[0x612484]`, on levels with bridges in both orientations, including a chained bridge.
5. **`0x47f9ac`** and the driver order (memsets, clears, call order). Check: the full outputs below.
6. **Accessors** `0x47f980`, `0x47faa8`, `0x47fb14`, when their callers are ported (not part of `0x481778`).

**QEMU differential dump** (after running `0x481778` from a loaded level, e.g. after `0x446a20` plus `0x415f1c`'s pass maps):

| Address | Size | Contents |
|---|---|---|
| `0x605dd0` | 0x9000 | `R` |
| `0x5e1dd0` | 0x24000 | `B` |
| `0x60edd0` | 0x36b0 | bridge records |
| `0x612480` | 4 | water flag |
| `0x612484` | 4 | bridge record count |
| `0x612488` | 4 | obstacle component count |
| `0x61248c` | 1 | label counter |
| `0x4ba48c` | 4 | merge list head |

- Inputs to hold equal: `0x4f1f28` (0x12000) and the thing table `0x5044a0` (0x3e000). For edge cases, also the bytes around the map (`0x4f1da8`–`0x4f1f28` and `0x503f28`+).
- The probe's malloc stand-in serves `0x41056c`.
- The probe stack (top `0x1ff000`, about 1 MB) is enough for the expected depth of `0x4811f4` (I). Confirm with the port's depth counter.
- To confirm the check bites: break the depth limit (e.g. 201) or the 0xff saturation and see the `R` comparison fail on the synthetic maps.
