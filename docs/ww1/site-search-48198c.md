# `0x48198c` (connectivity test) and `0x4820a8` (straight-walk cost), with their unported callees

Static outline from `checks/ww1/WW.disasm.txt` (WW.EXE 1.2, `docs/ww1/target-manifest.md`). V = verified from
the instructions read, I = inferred. Nothing here has been run under QEMU yet.

Conventions as in `docs/ww1/region-map-481778.md`:
- `T[i]` = thing `0x5044a0 + i*0x7c`. `U[u]` = unit `0x4ea7a0 + u*0x78`. `C[c]` = car `0x4e9800 + c*0x28`.
- `R[y][x]` = byte `0x605dd0 + y*0xc0 + x` (region label). `B[y][x]` = dword `0x5e1dd0 + 4*(y*0xc0 + x)`
  (obstacle component).
- `S[i]` = bridge span `0x60edd0 + i*0xe`: words `+0` x0, `+2` y0, `+4` x1, `+6` y1; bytes `+8` start
  label, `+9` end label; dword `+0xa` orientation. `nS` = dword `[0x612484]`, `N` = byte `[0x61248c]`
  (last region label).
- `clamp` = `0x47d890`. It only changes EAX: v < 0 → 0, v > 0xbf → 0xbf. "In range" means `clamp(v) == v`.
- "Packed point" = a dword `{int16 x (low), int16 y (high)}`.

Already ported and used here as black boxes (`docs/ww1/memory-map.md`): `0x47d890`,
`0x423e58` (`ww1::thing_at`), `0x425568`, `0x43cae4` (`ww1::footprint_open`), `0x424e4c`
(`ww1::open_ground`), `0x42b3c0` (`ww1::race_of`), `0x41056c`, `0x4105a8`.

**Not yet ported** (outlined below): `0x47faa8`, `0x47fb14`, `0x4804f4`, `0x48034c`, `0x427970`,
`0x482024`, `0x47d4e8`, `0x424e94`, `0x49b764`.

## 0. Summary and correction to `docs/ww1/ai-block-457920.md`

- `0x48198c(x0, y0, x1, y1)` → 1/0 answers "can something get from cell P0 to cell P1?" at the level
  of region labels plus the bridge graph. It **allocates nothing itself**. All heap use happens in its
  callee `0x4804f4`, a breadth-first search over a graph built from the bridge spans. That callee is
  called 0 to 16 times per call.
- Every block that `0x4804f4` and `0x48034c` allocate is freed before `0x4804f4` returns (V, below).
  So ai-block §5.1/§5.2 ("temporary buffers … allocated and freed in matching pairs") is **confirmed**
  with one precision: the pairs are per `0x4804f4` call, not per `0x48198c` call. The only
  exception is a path in `0x48034c` that frees a block still linked in a list. It is unreachable while
  every edge is inserted symmetrically (§2.2).
- `0x4820a8(mover, from, to)` takes greedy 8-direction steps from `from` to `to`. It checks each new
  cell with `0x482024` and adds the step costs of `0x47d4e8`. It returns the sum, or 0 when a cell is
  blocked. It uses no heap.
- **Rand:** no call to `0x49a7cc` in either closure (V: the closure is the routines below plus the
  ported, rand-free 423e58/425568/43cae4/424e4c/42b3c0).
- **No recursion** in either closure (V).
- **Global writes:** one store, `0x47faa8`/`0x47fb14` write `[0x612484]` back with the value they
  read. ai-block §5.2 did not list that store. Nothing else in either closure stores to an absolute
  address (V).
- `0x47faa8` and `0x47fb14` have callers only in `0x48198c` (3 each). `0x4804f4` has 14 callers, all
  in `0x48198c`. `0x48034c` has 1 caller (`0x4804f4`) (V).
- Unrelated code inside the listing blocks: `sub_48198c:` also holds `0x481f50` (allocate a 16-byte
  node), `0x481f8c` (free a list linked by `+0xc`) and `0x481fa4` (free a list linked by `+8`).
  `sub_48034c:` holds `0x4804dc` (free a list linked by `+5`). `sub_4804f4:` holds `0x48082c`
  (a `0x45ea84`/`0x45ea50` list helper on `[0x4ba48c]`). None of them has a call or jump reference in
  the listing, and none is reached from these routines (V by grep).

## 1. `0x48198c(EAX x0, EDX y0, EBX x1, ECX y1)` → EAX 0/1 (V unless marked)

### 1.1 Convention, frame
- **Arguments:** register only, four dwords. Every caller passes sign-extended words, either with
  `sar 0x10` of a dword whose high half is the word (`0x44b5d2`–`0x44b5eb`, `0x4840a2`–`0x4840b3`)
  or with `movsx` (`0x426430`). No stack arguments, plain `ret`.
- **Saved registers:** ESI EDI EBP only. **EBX, ECX and EDX are clobbered** (ECX's CH and CL are
  overwritten, and EDX/EBX are reused). Callers must not rely on them.
- **Result:** EAX = 0 or 1. Callers test EAX.
- **Frame** `sub esp, 0x38`:

| Local | Contents |
|---|---|
| `[esp]` | x0 (dword) |
| `[esp+4]` / `+6` | word x0 / word y0, so dword `[esp+4]` = packed P0 |
| `[esp+8]` | L01 (B2b) |
| `[esp+0xc]` | L10 (B2b) |
| `[esp+0x10]` | L00 (B2b) |
| `[esp+0x14]` | X+2 (B2a loop bound) |
| `[esp+0x18]` | y0 (dword) |
| `[esp+0x1c]` / `+0x1e` | word x1 / word y1, so dword `[esp+0x1c]` = packed P1 |
| `[esp+0x20]` | x1 (dword) |
| `[esp+0x24]` | e0b |
| `[esp+0x28]` | r0 (copy) |
| `[esp+0x2c]` | r0 |
| `[esp+0x30]` | e0a |
| `[esp+0x34]` | r1 |

### 1.2 Algorithm (in instruction order)
`bfs(a, b)` = `0x4804f4(AL a, DL b)` (§2). `ea(P)` = `0x47faa8(P)` (the start label of the first span
containing P). `eb(P)` = `0x47fb14(P)` (its end label). Both are 0 when no span contains P (§3).

1. If any of x0, y0, x1, y1 is out of range (in that order, `clamp` once each), return 0.
2. `r1` = R[y1][x1]. The code re-clamps x1 and y1 first. Its "out of range → 0" fallback is
   unreachable after step 1. Then `r0` = R[y0][x0], with the same redundant check.
3. **If r0 == r1, return 1.** This includes r0 = r1 = 0, so two unlabelled cells count as
   connected (quirk).
4. `t0` = `0x423e58(AL 4, DL (u8)x0, BL (u8)y0)`, the bridge piece (type 4) covering P0. The result
   is tested as a word (`test bx, bx`).
5. **A: t0 ≠ 0 (P0 on a bridge).**
   - e0a = ea(P0), e0b = eb(P0).
   - `t1` = `0x423e58(4, (u8)x1, (u8)y1)`.
   - **A1: t1 ≠ 0** (both on bridges). e1a = ea(P1), e1b = eb(P1).
     ```
     if (B[y1][x1] != 0) return 0;
     if (B[y0][x0] != 0) return 0;
     if (e1a && e0a && !bfs(e1a, e0a)) return 0;
     if (e1a && e0b && !bfs(e1a, e0b)) return 0;
     if (e1b && e0a && !bfs(e1b, e0a)) return 0;
     if (!e1b || !e0b) return 1;
     return bfs(e1b, e0b) ? 1 : 0;
     ```
     Every pair that has both labels must be connected (AND, not OR). Keep the order of the calls.
   - **A2: t1 == 0.**
     ```
     if (B[y0][x0] != 0) return 0;
     if (e0a && !bfs(r1, e0a)) return 0;
     if (!e0b) return 1;
     return bfs(r1, e0b) ? 1 : 0;
     ```
     This branch does not check B at P1. With e0a = e0b = 0 it returns 1.
6. **B: t0 == 0.** `t1` = `0x423e58(4, (u8)x1, (u8)y1)`.
   - **B1: t1 ≠ 0** (only P1 on a bridge). e1a = ea(P1), e1b = eb(P1).
     ```
     if (B[y1][x1] != 0) return 0;
     if (e1a && !bfs(e1a, r0)) return 0;
     if (!e1b) return 1;
     return bfs(e1b, r0) ? 1 : 0;
     ```
   - **B2: t1 == 0.** `c` = `0x423e58(AL 3, DL (u8)x0, BL (u8)y0)`, a car (type 3) at P0.
     - **B2a: c ≠ 0.** The routine calls `0x423e58(3, x0, y0)` a second time (same result) to get h.
       X = sx word T[h].+4, Y = sx word T[h].+6, read as `dword[+2] sar 16` and `dword[+4] sar 16`.
       ```
       for (cx = X-1; cx <= X+2; ++cx)        // outer: x
         for (cy = Y-1; cy <= Y+2; ++cy) {    // inner: y
           lab = (clamp(cx)==cx && clamp(cy)==cy) ? R[cy][cx] : 0;
           if (lab != 0 && bfs(r1, lab)) return 1;
         }
       return 0;
       ```
       The loop covers 4×4 cells around the car's 2×2 footprint, the footprint included. The order
       is column-major. The loop bounds are signed int compares (`jle`).
     - **B2b: c == 0.** `f` = `0x423e58(AL 5, x0, y0)` (ECX = full EAX, word used). If f ≠ 0 and
       byte T[f].+0 (subtype) == 5:
       X, Y as above. L00 = Lb(X,Y), L10 = Lb(X+1,Y), L01 = Lb(X,Y+1), L11 = Lb(X+1,Y+1), where
       `Lb` is R if both coordinates are in range, else 0, masked `& 0xff`.
       ```
       return (bfs(r1,L00) || bfs(r1,L10) || bfs(r1,L01) || bfs(r1,L11)) ? 1 : 0;
       ```
       There is no "≠ 0" filter here. A label of 0 with r1 = 0 gives 1 (`0x4804f4` equal → 1). The
       calls short-circuit in this order.
     - **Otherwise** (no type-5 thing, or its subtype is not 5):
       ```
       if (B[y0][x0] != 0) return 0;
       return bfs(r1, r0) ? 1 : 0;
       ```

### 1.3 Reads
- R `0x605dd0`: bytes, unsigned.
- B `0x5e1dd0`: dwords, tested only for ≠ 0.
- T: `+0` byte; `+4`, `+6` signed words. The thing map `0x4f1f28` and the chain fields are read
  through `0x423e58`. S and nS are read through §2/§3, and N through §2.
- No writes except the one in §3.

### 1.4 Quirks
- Step 3: equal labels, 0 included, return 1 before any bridge, B or car logic.
- Every bridge-end and pair test uses labels only. `0x423e58` is called with byte-truncated
  coordinates, which is harmless after step 1.
- In A1 a pair with one zero label is skipped. With all four bridge labels 0 the result is 1.
- The fallback "out of range → 0" label paths at `0x481a12` and `0x481a4a` are unreachable.

## 2. `0x4804f4(AL a, DL b)` → EAX 0/1: bridge-graph BFS (V unless marked)

- **Convention:** register only (AL, DL; the upper bits are ignored). It saves EBX ECX ESI EDI EBP
  and clobbers EDX. Frame `0x1c`: `[esp]` queue head, `[esp+4]` node cursor, `[esp+8]` nodes,
  `[esp+0xc]` visited, `[esp+0x10]` loop counter, `[esp+0x14]` a, `[esp+0x18]` b. Plain `ret`.
- **Early exits:**
  1. a == b → 1 (no allocation; this includes 0 == 0).
  2. a == 0 or b == 0 → 0.
  3. a > N or b > N (unsigned, N = byte `[0x61248c]`) → 0.
- **Allocations** (`0x41056c` zero-fills, then each is `memset(…, 0, …)` again with `0x49a6a0`):
  - `nodes` = `10*(N+1)` bytes. Node r at `nodes + 10r`: byte `+0` = r (written for r ≥ 1,
    **never read**), `+1..+5` unused, dword `+6` = head of r's edge list.
  - `visited` = `4*N + 4` bytes, one dword per label 0..N.
- **Build the graph:** for r = 1..N (outer, `[esp+0x10]`), node[r].+0 = (u8)r. Then for i = 0 to
  nS−1 (inner, signed `jl`; nS is re-read after each call):
  - if byte S[i].+8 == r: call `0x48034c(EAX nodes, DL r, EBX S[i].+9, ECX i)`;
  - else if byte S[i].+9 == r: call `0x48034c(nodes, r, S[i].+8, i)`.
  Each span p≠q with both ends in 1..N is offered twice (from r = p and r = q), and the second offer
  is a duplicate. A span with one end 0 is offered once, so **label 0 is a real node**: every region
  that has a bridge end labelled 0 is joined through node 0. `0x47fb80` leaves `+9` = 0 on spans that
  were never extended (`docs/ww1/region-map-481778.md` §5), so single-piece bridges all connect to each
  other here (quirk; game effect I).
- **BFS.** The queue entries are 8-byte blocks `{dword label, dword next}`.
  - The head is `[esp]` (initially 0), the tail is EBP. EBP is uninitialised on entry, but it is only
    dereferenced after the first append sets it.
  1. visited[a] = 1.
  2. For each entry e of node[a]'s list, in list order (ascending label): append `{e.label, 0}` at
     the tail.
  3. If the queue is non-empty: visited[head.label] = 1.
  4. Loop while head ≠ 0 **and** visited[b] == 0:
     - For each e in node[head.label]'s list (in order): if visited[e.label] == 0, append
       `{e.label, 0}`. The size is the constant 8 kept in EDI. The branch for a zero tail at
       `0x48073c` is dead.
     - Free the head and advance. While the new head ≠ 0 and visited[head.label] ≠ 0, free it and
       advance.
     - If head ≠ 0: visited[head.label] = 1.
     Nodes are marked visited when dequeued, not when enqueued, so duplicates can sit in the queue.
     The skip loop drops them.
  5. result = visited[b] ≠ 0. If found, free the rest of the queue (via `+4`). If not found, the
     queue is already empty.
- **Teardown:** for r = 0..N: free node[r]'s edge list (via `+5`) and set node[r].+6 = 0. Then free
  `nodes`, then `visited`. Return result.
- **Heap balance:** every block is freed (V for all reachable paths). Count per call that passes the
  early exits: 2 arrays, plus 2 blocks per first offer of each edge, plus 2 blocks (allocated, then
  freed at once) per duplicate or self-loop offer, plus one queue block per enqueue.
- **Out of range (I, unreachable when S is consistent with R):** a span label > N would make
  `0x48034c` read and write `nodes + 10*label + 6` past the array, and make the BFS index `visited`
  past its end. `0x47fb80` takes span labels from R, and R labels are ≤ `[0x61248c]`.
- The span index stored in the edge entries (`+1`) is never read.

### 2.1 Result semantics (I)
The result is "b is reachable from a in the undirected graph whose vertices are labels 0..N and
whose edges are the span pairs (S.+8, S.+9) with at least one end in 1..N". Self-loops and duplicate
edges are dropped. The list order and the queue discipline affect only the heap traffic, not the
result. Even so, port the structure as is (see §7).

### 2.2 `0x48034c(EAX nodes, DL a, BL b, ECX i)` → nothing (V)
- Saves ESI EDI EBP. EBX (BH), ECX and EDX are clobbered (the caller reloads them). Frame `0xc`.
- `n1 = malloc(9)`, then `n2 = malloc(9)`. Edge entry layout: byte `+0` label, dword `+1` span index,
  dword `+5` next.
- If b == a: free n1, free n2, return.
- n1 = `{b, i}`, n2 = `{a, i}`.
- Insert n1 into a's list, which is kept ascending: skip entries with label < b (unsigned).
  - If an entry with label == b exists: free n1, free n2, return. The duplicate is dropped, and the
    first span index is kept.
  - Otherwise link n1 before that entry (or at the head).
- Insert n2 into b's list the same way (skip labels < a).
  - If an entry with label == a exists: **free n1 (already linked into a's list) and n2**, then
    return. That leaves a dangling pointer, followed by a double free at teardown. It is unreachable
    because every edge is inserted into both lists or into neither (I). Do not port the dangling state.
    Surface it as an assertion naming `0x48047b`.

## 3. `0x47faa8(EAX P)` / `0x47fb14(EAX P)` → AL label (V)

- They save EBX ECX EDX ESI. Frame 4. EAX = packed point. x is read as `dword[esp-2] sar 16`, which
  reads 2 bytes below ESP but keeps only the low word of P. y is read as `dword[esp] sar 16`.
- For i = 0..nS−1 (nS signed; nS ≤ 0 → none): the first span with
  `S.+0 ≤ x ≤ S.+4 and S.+2 ≤ y ≤ S.+6` (record words zero-extended, point sign-extended, signed
  compares) gives `S.+8` (`0x47faa8`) or `S.+9` (`0x47fb14`). No match → 0.
- **Global write:** both store nS back to `[0x612484]` unchanged.
- The upper bytes of EAX are garbage on the match path (AL only). Callers use AL.

## 4. `0x4820a8(EAX mover, EDX from, EBX to)` → EAX cost or 0 (V unless marked)

- **Convention:** register only. EDX and EBX are packed points. It saves ECX ESI EDI and clobbers
  EBX and EDX. Frame `0xc`: `[esp]` cur, `[esp+4]` to, `[esp+8]` next. Plain `ret`.
- **Callers pass EAX:**
  - −1 as a full dword (`0x44b6a7`, from `0x44b4ec`);
  - or `xor eax,eax; mov ax,si`, a **zero-extended** word (`0x441fce`, `0x48361a`, `0x484088`, …).
- The mover is used two ways:
  - **sign-extended** (`movsx eax, cx`) for `0x482024`;
  - **as the full dword** (EBX = ECX) for `0x47d4e8`.
  So a word mover 0xffff passed zero-extended would be −1 for passability but 65535 (> 0, the
  thing-table read far out of range) for the cost. Whether any zero-extending caller passes a negative
  SI: unknown.
- **Algorithm:**
  ```
  cur = from; d = 0x427970(&cur, &to); next = cur + D[d]   // 16-bit adds
  sum = 0
  loop:
    if (!0x482024(sx16(mover), &next, BL 1)) return 0;
    sum += 0x47d4e8(cur, next, mover);           // int32, wraps
    if (next.x == to.x && next.y == to.y) return sum;
    d = 0x427970(&next, &to); cur = next; next = cur + D[d];
  ```
  `D` = table `0x4b3ac4`, 9 entries `{int16 dx, int16 dy}` read from WW.EXE DGROUP:
  `0:(0,-1) 1:(1,-1) 2:(1,0) 3:(1,1) 4:(0,1) 5:(-1,1) 6:(-1,0) 7:(-1,-1) 8:(0,0)`. Only 0..7 are
  used here.
- **Quirks:**
  - The start cell is never tested. The target cell is.
  - **from == to:** `0x427970` gives 0 for equal points, so the walk steps north to (x, y−1) and back.
    The result is the cost of two steps, or 0 if (x, y−1) is blocked or off the map (y = 0 →
    `0x425568` gets y = −1 → 0).
  - A result of 0 is ambiguous: blocked, or a path whose step costs are all 0 (mover kinds 0, 1 and
    ≥ 4 give step cost 0, §6).
  - The loop always ends. Each step reduces the Chebyshev distance by 1, so there are at most
    max(|dx|, |dy|) iterations.

### 4.1 `0x427970(EAX *a, EDX *b)` → AL direction from a to b (V)
- It saves EBX. The upper EAX bits are left from the pointer (callers use AL / `mov dl, al`).
- Null a or b → 0. The comparisons are signed 16-bit:

  | x vs y | a.y > b.y | a.y == b.y | a.y < b.y |
  |---|---|---|---|
  | a.x == b.x | 0 | **0** (equal points) | 4 |
  | a.x < b.x | 1 | 2 | 3 |
  | a.x > b.x | 7 | 6 | 5 |

### 4.2 `0x482024(AX mover, EDX *pt, BL flag)` → EAX 0/1 (V)
- It saves ECX ESI. EBX and EDX are clobbered. `k` = byte `T[sx16 mover].+1`, with no range check.
  For mover −1 that byte is `0x504425`, which is house-table byte H[182].+3 (I: 0 unless the level
  has more than 182 houses). For −1, `T.+0` is `0x504424` (H[182].+2).
  - k == 3, or (k == 2 and byte `T.+0` == 4) → `0x43cae4(EAX = SI = zero-extended word mover,
    DL (u8)pt.x, BL (u8)pt.y, CL flag)`. The coordinates are byte-truncated.
  - Otherwise → `0x425568(EAX sx16 mover, EDX pt, EBX flag & 0xff)`.

## 5. `0x47d4e8(EAX p0, EDX p1, EBX mover)` → EAX step cost (V unless marked)

- **Convention:** register only. EAX and EDX are packed points, EBX is the mover dword. It saves
  ECX ESI EDI EBP and clobbers EBX and EDX. Frame `0x1c`: `[esp]`/`[esp+0xc]` p0, `[esp+8]`/
  `[esp+0x18]` p1, `[esp+0x10]` mover, `[esp+0x14]` (u16)p0.y, `[esp+4]` FPU scratch. 16 callers.
- **Distance:** `d2 = (x0−x1)² + (y0−y1)²` (signed words, int32 arithmetic). The x87 sequence is
  `fild d2; fsqrt; fabs; fmul qword [0x4b1944]` (= **100.0**, read from WW.EXE),
  `call 0x49b764; fistp`.
  - `0x49b764` sets the control word's high byte to `0x1f` (chop, 64-bit precision), runs
    `frndint`, and restores the control word.
  - So `c = trunc(sqrt(d2) * 100)`: 100 orthogonal, 141 diagonal.
  - Double precision is enough for any d2 on the map. A non-square d2 stays at least about 1/(2k)
    away from an integer k after scaling (I).
  - d2 overflow (coordinates far off the map) would give NaN → `0x80000000`. Unreachable from
    `0x4820a8` (I).
- **Mover class:** if mover > 0 (signed), k = byte T[mover].+1:
  - k < 2 or k > 3 → **return 0**;
  - k == 2 → `u` = U[word T.+2] (zero-extended index, no range check);
  - k == 3 → `car` = C[word T.+2], only tested for ≠ 0 (no field of the car record is read).
  - mover ≤ 0 → neither.
- **Ground of p0** (words zero-extended):
  1. `0x424e4c(x0, y0)` (ground code 0 or 0x800):
     - unit: if `0x42b3c0(word mover)` == 2 → c. Else by byte `U.+0x1d`: 5, 6 → 3c/2; 7, 8 → 2c;
       0..4 → c; ≥ 9 → 5c/3.
     - car → 5c/3. Neither → 2c.
  2. Else `0x424e94(x0, y0)`: true when `M & 0xf800` is in 0x1000..0x2800 or 0x4000..0x5800 (V,
     two raw map reads of the same cell). Let q = 5c/4.
     - unit: race 2 → c. `U.+0x1d`: 5, 6 → 3c/2; 7, 8 → 4c/3; 0..4 → c; ≥ 9 → q.
     - car → q. Neither → 4c/3.
  3. Else (other ground):
     - `s` = `0x423e58(5, (u8)x1, (u8)y1) & 0xffff` (the type-5 thing at **p1**). If s ≠ 0:
       - subtype T[s].+0 == 4:
         - unit: `U.+0x1d` < 5 → c/2; 5, 6 → 3c/5; 7, 8 → 4c/5; ≥ 9 → c unchanged;
         - car → unchanged; neither → 3c/5.
       - subtype 3: neither unit nor car → 3c/4, else unchanged.
       - other subtypes → unchanged.
     - Then `s2` = `0x423e58(5, (u8)x0, (u8)y0) & 0xffff` (at **p0**). If s2 ≠ 0:
       - subtype 2 → return **400·c'**;
       - subtype 0 and mover > 0 and byte `T[s2].+0x18` == `T[mover].+0x18` (same owner) →
         return **300·c'**;
       - otherwise c'.
     c' is the value after the p1 adjustment.
  All divisions are signed and truncate toward zero (`cdq; idiv`, or the `sar`/`sbb` idiom for /2
  and /4). c ≥ 0 here, so they act as floor.
- **Reads:**
  - T `+0`, `+1`, `+2` (word), `+0x18`;
  - U `+0x1d`;
  - the map `0x4f1f28` (through 424e4c, 424e94 and 423e58);
  - the double `0x4b1944`;
  - the race (`0x42b3c0`).
  No writes. The FPU stack is balanced.
- **Meanings (I):** `U.+0x1d` is copied from `UT.+3` at creation (ai-block §5.2), probably a
  movement class. 424e4c/424e94 are probably road/terrain cost classes. Unknown beyond that.

### 5.1 `0x424e94(AX x, DX y)` → EAX 0/1 (V)
It saves EBX ECX. `w = word 0x4f1f28[y*0xc0 + x] & 0xf800`, with x and y as zero-extended words and
no range check. 1 if `0x1000 ≤ w ≤ 0x2800` or `0x4000 ≤ w ≤ 0x5800`, else 0. 2 callers.

## 6. Callers (V, `call` sites in the listing; no absolute pointers in WW.EXE)

- **`0x48198c`**: 22 call sites in 15 routines:
  - `0x426344` (×4), `0x433184` (×2), `0x437b7c`, `0x441ae8`;
  - `0x443b78` (dead per ai-block §5.1), `0x44b4ec`, `0x44b7a8`, `0x45ced0` (×2), `0x4721c4`;
  - `0x47f6cc` (×2), `0x4818ac`, `0x483cb4`, `0x490da0`, `0x490ea4`, `0x493480` (×2).
- **`0x4820a8`**: 12 call sites:
  - `0x441eb8`, `0x4433ac`, `0x44b4ec`;
  - `0x4835a0` (×4), `0x483868` (×2), `0x483b58`, `0x483cb4` (×2).
- The site search `0x479a0c` does **not** call either routine. They are reached from the evaluator
  `0x47a32c` through `0x44b4ec` (j 32..36):
  - `0x48198c(T.x, T.y, x, y)` at `0x44b5ee`;
  - `0x4820a8(−1, entrance, cell)` at `0x44b6af`.
  There, the 4820a8 mover is −1, so `0x482024` → `0x425568(−1, …, 1)` (unless H[182].+3 is 2 or 3),
  and `0x47d4e8` takes the "neither" branches.

## 7. Proposed port split

1. **Leaves:**
   - `0x47faa8` / `0x47fb14` (`span_start_label` / `span_end_label`, including the write-back);
   - `0x427970` (direction) and the table `0x4b3ac4`;
   - `0x424e94`;
   - `0x49b764` semantics inside the step cost.
   Each is small and pure, so check them exhaustively.
2. **`0x4804f4` + `0x48034c`** (`bridge_regions_connected`). Port the structure:
   - sorted adjacency lists with duplicate and self-loop drop;
   - node 0 included;
   - a FIFO with mark-on-dequeue and skip-visited;
   - the early exits in order.
   Host containers may replace the 9/8/10-byte blocks, because no block outlives the call and the
   contents are not observable afterwards. Record the allocation count if the port mirrors the heap
   traffic. Surface the `0x48047b` path as a reached-unported marker.
3. **`0x48198c`** (`cells_connected`) on 1 and 2, with the ported 423e58 and clamp. All branches
   A1/A2/B1/B2a/B2b and the fallback.
4. **`0x47d4e8`** (`step_cost`) on `0x424e4c`, `0x424e94`, `0x423e58`, `0x42b3c0`. Use
   `std::trunc(std::sqrt(double(d2)) * 100.0)` with the documented NaN case.
5. **`0x482024` + `0x4820a8`** (`passable_for` / `walk_cost`). Keep the sx16 vs full-dword mover split
   and the `T[-1]` read (house-table byte).

## 8. QEMU differential check

From each level after the loader and `0x415f1c` (pass maps plus `0x481778`), hold equal:
- the map `0x4f1f28`;
- T `0x5044a0`, U `0x4ea7a0`, C `0x4e9800`, H `0x503f28`;
- R, B, S, `[0x612484]`, `[0x61248c]`.

Then dump:

- **`0x4804f4`:** EAX for every (a, b) in 0..N+1 × 0..N+1. N+1 hits the range exit; the a == b
  diagonal and the zeros are included.
- **`0x47faa8` / `0x47fb14`:** AL for every cell, plus `[0x612484]` after the calls (unchanged).
- **`0x48198c`:** EAX for a pair list that covers:
  - cells on bridges (A1, A2, B1);
  - cells under cars (B2a) and under type-5/subtype-5 things (B2b);
  - unlabelled cells (r = 0);
  - cells with B ≠ 0;
  - out-of-range coordinates (−1, 192);
  - a few hundred random pairs with a fixed seed.
- **`0x47d4e8`:** EAX for every one of the 8 neighbours from sample cells of each ground class and
  each type-5 subtype, for movers −1, 0, a house, units with `U.+0x1d` 0..10 and race 2, and a car.
  Include a same-owner subtype-0 case.
- **`0x427970`:** every pair in a 3×3 grid, including a or b null.
- **`0x4820a8`:** EAX for (−1, door, cell) as `0x44b4ec` uses it, from=to, blocked paths, and a car and
  a subtype-4 unit mover (the `0x43cae4` branch). Pass a zero-extended 0xffff mover only if the port
  chooses to reproduce the out-of-range read. Otherwise record it as unknown.
- **Heap:** after each call, compare the stand-in's live-block count, not addresses. The probe's bump
  allocator (`docs/ww1/qemu-probe.md`) frees only the most recent block, so reset `0x2f0ff8` between calls
  in a long pair list or it will run out of heap.
- **Mutations that must fail:**
  - drop node 0 from the graph (or skip spans whose end is 0);
  - make step 3 of `0x48198c` require r ≠ 0;
  - round instead of chop in `0x47d4e8` (141.42 is unaffected, so also mutate the 100.0 to 99.9);
  - swap the AND in A1 to OR.
