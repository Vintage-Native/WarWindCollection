# WW1 implementation notes from 2026-12-12

These notes preserve the state of the WW1 investigation on that date.
For current status, see the [WW1 task ledger](../../TASKS.md) and
[Where to continue](../../README.md#where-to-continue).

The owner deferred the Windows runtime reference (TASKS 0.5) and requested static
analysis for the current pass. The check results below are from earlier runs.

## Where things stand

- Build: `sh scripts/build-sdl3.sh --ww1` is warning-free.
  `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWind-SDL3 --verify-diff` passes with
  0 failures. `source/ww1/core` has no SDL or OS dependency (the only "SDL" in it is a comment in
  `verify.hpp`).
- **Done in this session** (each has a differential check under the QEMU probe, mutants, and a
  `--verify-diff` case unless noted):

  | Task | Routines | Port | Check |
  |---|---|---|---|
  | 2.1k5c | `0x44b4ec` | `ai_block` `reachable_house` | `check-ai-house.py` |
  | 2.1k5d | `0x47a32c`, `0x4793c8` | `evaluate_action(s)` | `check-ai-evaluate.py` (57 of 76 detected in the full run, with `e_j11` detected in a later targeted run; remaining IDs in TASKS) |
  | 2.1k5e | `0x42c75c` | `carry_over` `create_thing` | `check-create-thing.py` |
  | 2.1k5f | `0x457920`, `0x47846c` | `setup_ai_block`, `set_ai_profile` | `check-ai-setup.py` |
  | 2.1k5 | `0x41f4e8`; `0x41fbf1`–`0x41fc83` | `mission_start` `start_network_players`, `start_network_ai` | `check-network-players.py`, `check-network-ai.py` |
  | 2.1k6 parts 1–3 | heap/list helpers, scan `0x45ec2c`, groups `0x42b314` | `core/heap`, `core/lists` | `check-lists.py`, `check-scan.py`, `check-groups.py` |
  | 2.1k6 part 4 | triggers `0x460174/0x460384/0x4603dc/0x460484` | `core/script` | `check-triggers.py` (15/15 mutants detected; `--grid` captures the direct in-binary fixture) |
  | 2.1k6 part 6 | `0x46060c` Ph0–Ph2 | `script_dispatch` | `check-script-start.py` |
  | 2.1k6 part 7 (all 40 cases) | every case body of `0x46060c` | `core/script_cases.cpp`, `core/script_frame.{hpp,cpp}` | `check-script-cases.py` (40/40 equal; one mutant per case, all detected; all 40 also in `--verify-diff`) |
  | 2.1k7 | `0x413eb8`, `0x411954`, `0x41fc8d`–`0x41fca9` | `core/notice` `show_notice`, `notice_frame_size`, `start_closing_notice`; the screen routines through `NoticeScreen` | `check-notice.py` (27/27 equal; 20/20 mutants detected; 27 cases in `--verify-diff`) |

  2.1k5 is closed. `0x48977c` turned out to be the DirectPlay start handshake and moved to
  6.5 Multiplayer (deferred).

## 2.1k6 part 7, the 40 cases of `0x46060c`: closed (2026-12-12)

- **Framework:** `run_scenario_script` calls `script_dispatch`, then
  `run_script_case(ScriptFrame&, case address)`. `core/script_frame.{hpp,cpp}` models the case
  frame:
  - `list` = `[esp]` and `args` = `[esp+4]`, both zeroed in the prologue;
  - `locals[]` for `[esp+8]`…`[esp+0x68]`. These are written only inside inline copy loops; an
    unwritten read throws `Unmapped{instruction}`, because the original reads stale stack there;
  - helpers for the inline patterns: `ai`, `scan`, `flag_and_free`, `copy_to`, `local`, `arg`
    (prepend to `[esp+4]`), `pair`, `trigger`, `each` (which also frees the args), `group`,
    and (2026-12-12) `set_local`, `copy_list_esi`, `copy_head`, `flag_and_free_next`,
    `player_thing`, `thing_x`, `thing_y`.

  Add a helper only when a pattern repeats, and check it against the instructions.
- **Ported:** all 40 case bodies — ids 1–28, 52, 55, 56, 59, 61, 63, 64, 66, 70, 72, 73 and 75
  (`core/script_cases.cpp`). `checks/ww1/check-script-cases.py` matches on all 40; `--mutate [ids]`
  breaks one line per case and every break on record is detected (the breaks for the AI-only
  ids 55, 61 and 66 were added on 2026-12-12, so every ported id has one). All 40 run through
  `--verify-diff` (`scenario_cases` in `source/ww1/core/verify.cpp`; references from
  `python3 -I checks/ww1/check-script-cases.py --grid`). Deliberate breaks in case 28's merged
  list, case 52's first flag operation and case 70's AI flags each fail only their own fixture,
  as do (from the earlier session) case 1's flag operation and the omission of player 2's AI
  setup in case 55.
- **What the last cases added (2026-12-12):**
  - case 28 (side 3, mission 6) merges scans: `set_local` for a scan stored in a local,
    `copy_head` for a reversed copy kept in EDI/ESI/EBP, `copy_list_esi` for `0x45eb10` on a
    second list, then `link_after_last` and `group`. The empty-list results of `0x45eb10` and
    of the register copies are the caller's registers, which the port does not know: it reports
    the reading instruction.
  - case 56's fallback chain (type 6, owner 0 at (1, 7), subtype 8 → 0xc → 0xd → 0) and its
    kind-1 argument.
  - case 63's `flag_and_free_next` (`0x46812e`): the loop frees the successor and walks on over
    the freed block. The port's heap does not model the CRT's free-list links (`0x49c6ea`
    writes them over the node's two words), so a list of two or more nodes reports `0x46815a`.
    LEVELS.DAT 63's scan is empty, so the fixture does not exercise it.
  - cases 26 and 52 read `T[P[1].+0x70]` x/y (`player_thing`, `thing_x`, `thing_y`).
  - cases 52 and 70 are long lists of plain scans, groups and subtype flag loops.
- **Reading a case (learned on ids 2–8):**
  - the scan's owner is EDX *at the call*: a `xor edx, edx` a few instructions earlier is
    usually the store that zeroes `[esp]` or `[esp+4]` while the pushes are on the stack, and a
    `mov edx, N` after it is the owner (case 2's `0x460bfd` gave owner 4, not 0);
  - `0x45e500`, `0x45ea50`, `0x42b314` and `0x424204` all preserve ECX, so a trigger whose ECX
    was loaded before its argument chain still takes that list (case 8, `0x461d28`);
  - a `[esp+0x10]`/`[esp+0xc]` store made while three pushes are on the stack is the case's
    `[esp+4]` (arguments) or `[esp]` (list) — that is where several cases re-zero them.
- **Partly exercised cases (2026-12-12):** on LEVELS.DAT 22 case 22 stores one of its two
  triggers; on LEVELS.DAT 63 and 64 the scans behind the triggers are empty, so those cases store
  no trigger and case 63's successor-freeing loop never runs. Trigger argument chains live in the
  heap, so `--verify-diff` fixtures cannot see them; `check-script-cases.py` walks them.
- **Case 3 is only partly exercised (2026-12-11):** on LEVELS.DAT 3 the three scans behind its
  triggers find nothing, so the original stores no trigger and the flag walk at `0x460ffe` and
  the argument chain leak unobserved. A break in that flag walk, or in the `0xbe` edge of its
  last group rectangle, survives; the mutant on record for id 3 breaks its AI setup instead.
  Case 10's only trigger has no things on LEVELS.DAT 10, and case 11 stores two of its three on
  LEVELS.DAT 11, so those lines are ported but not compared.
- **Argument kinds:** `0x45e500` takes the value in EAX and the kind in EDX. In case 11 the
  first node of each chain is `xor edx, edx; mov eax, 2`, so it is value 2 of kind 0 — not `2:2`
  as the appendix's shorthand can suggest.
- **Quirks to keep** (outline §6):
  - appending to an empty list reads address 4 (cases 7, 10, 15);
  - stale locals when a scan is empty;
  - case 2 pushes cell lookups that can be 0;
  - cases 26 and 52 read `T[P[1].+0x70]` x/y;
  - the dead scans in cases 64 and 75 leak;
  - case 2 calls `0x457920(5, 2, 0x11, 0)` twice;
  - case 13 uses k 9, which may create a thing (`0x42c75c`).

  Where the original reads garbage (address 4, stale stack), the port reports unported; a check
  run that hits those differs by design. Say so instead of "fixing" it.
- **Watch for:** in case 1, the second `0x460484` takes `[esp]` itself, after `push 1` shifts
  the offsets. Read every `[esp+N]` relative to the pushes before it.
- **Never edit `source/ww1/core/*` or `checks/ww1/check-script-cases.py` while a check run is in
  flight.** The check reads those files per case and compiles them with `-Werror`; a half-added
  case body (a function without its dispatch entry) stops that run in the mutant phase.

## 2.1k7, the closing notice `0x413eb8`: closed (2026-12-12)

- **Port:** `core/notice.{hpp,cpp}`. `show_notice` is `0x413eb8` itself (EAX resource, EDX first
  frame, EBX last frame, ECX repeat, one stack byte mode): it writes the notice state
  `0x4c2c24`…`0x4c2d6a`, takes the counter down by one and puts it back when it was 1.
  `notice_frame_size` is `0x411954` (the frame's width and height from the two-byte table at
  `entry + [+0x10]`, with the entry's flag `0x1000` and the signed frame bounds).
  `start_closing_notice` is the mission-start call `0x41fc8d`–`0x41fca9`
  (`0x800100b9 + [0x4b342e]`, frames 0 to 0, repeat −1, mode 0; EBX is zeroed at `0x41fc96`).
- **Screen work:** `0x413c40` (erase a layer), `0x413ab4` (the two layer surfaces) and `0x413e30`
  (advance and draw) touch DirectDraw surfaces. They are one method each of `NoticeScreen`,
  with the registers the original passes; with no screen the port reports the routine's address
  as unported. `0x413c98`, `0x413710` and the frame-loop caller in `0x41bb84` are 5.2 / 6.1.
- **Check:** `checks/ww1/check-notice.py` runs 27 cases in one guest, with the three screen routines
  replaced by stubs that log their tag and registers and the port given a `NoticeScreen` that
  logs the same. 27/27 equal; `--mutate` detects 20 of 20. `--verify-diff` has all 27 cases
  (CRC-32 of `0x4c2b00`…`0x4c2db0` and the screen calls; regenerate with
  `python3 -I checks/ww1/check-notice.py --grid`). In isolated builds a broken counter fails 25 of
  them, a swapped height 10 and a missing erase call 4.
- **Not covered:** the notices' own drawing and animation (`0x413c98`, `0x413e30`, `0x413710`)
  and what the frame loop does with `[0x4b2730]`.

## Then

- The 2.1k6 trigger mutation suite passes all 12 baselines and detects all 15 mutants against
  fresh QEMU captures. The new cleanup count detects `t_fargs`, which skips the call at
  `0x460189`. On LEVELS.DAT 11, seed 11, the original and port free 301 blocks and the mutant
  frees 125.
- 2.1k7 is closed (see above), so the next task is the 2.1 gate: `check-startup` over the
  `0x41f64c` path with its AI headers, and a caller for `run_scenario_script` in the
  application's normal startup. `TASKS.md` 2.1k6 and 2.1k7 are now `[x]`.
- Phases 3–6.

## Tools and conventions learned

- **Probe:** `checks/ww1/qemu_probe.py`, plus `cp.run_loader(path, level, network, guest_asm)` from
  `check-passability.py`, and `cp.dump(addr, size)` (out to port 0xe9).
  - Levels 31, 40 and 44 stop in the loader under the probe.
  - The probe's allocator reclaims only the most recent block. In the trigger check, a wrapper
    counts non-null `free` calls during cleanup and forwards them to the allocator stub.
  - To jump into the middle of a routine, or to stub a call such as `0x41051c`, patch the
    instruction with `mov eax, label; jmp eax` (`patch()` in `check-network-ai.py` and
    `check-triggers.py`).
  - To check a routine whose callees need a screen, replace each callee with a stub that logs its
    tag and registers (`qemu_probe.jump(routine, stub)`) and give the port an interface
    implementation that logs the same (`check-notice.py`). A mutant that does not compile is an
    error, not a detection.
  - To read a heap, save `[0x2f0ff8]` (the malloc cursor) before the run, dump
    `[saved, cursor)`, and walk the lists in Python. The port's heap is `ww1::Heap` at
    `0x10000000`. Never compare addresses.
- **Shared state:** `check-ai-evaluate.py`'s `plan(state, seed)` and `grid(state)` give a loaded
  level with lists linked and units on the map. Most newer checks build on it. `--verify-diff`
  rebuilds the `grid` state in `with_evaluate_grid` (`source/ww1/core/verify.cpp`).
- **Mutant runners:** the runners and mutant lists are in `checks/ww1/mutants/`. Each list line is
  `name ||| old text ||| new text`, with `\n` for newlines. Run the trigger suite with
  `python3 -I checks/ww1/mutants/muttrig.py trigmuts.txt`. Run the evaluator suite with
  `python3 -I checks/ww1/mutants/mutgen.py check-ai-evaluate.py ai_block.cpp evmuts_all.txt`.
  Add `--only NAME` to select a mutation. The runners capture fresh references and check
  the unmodified port before applying any mutations. The evaluator builds one executable
  per source variant and feeds each captured fixture to it. The list, network and scan runners
  use `build/ww1-mutants/` for temporary files.
  - When a mutant fails to compile, it is usually an unused-parameter warning under `-Werror`;
    write a mutant that still uses the parameter.
  - When a mutant survives, first check that the check's data can reach that line. Several did
    not until the generators were aimed at it (two seeds per level, aimed scans, seeded fields).
- **Builds and file lists:** a check driver compiles only the core files in its list.
  `mission_start` and `script` now depend on `ai_block`, `walk_cost`, `cars` and `carry_over`.
  Several checks' lists were extended for that; a link error in a check usually means a missing
  name there. Copy a header only if it exists: `script_cases` has none.
- Follow the [workspace rules](../../AGENTS.md#shared-workspace) for changes
  to shared files and Git operations. Preserve existing line endings.
