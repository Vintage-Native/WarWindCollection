# QEMU probe of WW.EXE

`checks/ww1/qemu_probe.py` runs routines of the original `WW.EXE` 1.2 (SHA-256
`d0c051f2…7795`, checked on import) headless under `qemu-system-i386`, so the
port can be compared with the original routine by routine. It follows the War
Wind II probe's design (`docs/ww1/lessons-from-war-wind-ii.md`); every address in
it was established for WW.EXE (`docs/ww1/memory-map.md`).

## What it builds

A multiboot kernel image covering physical `0x100000`–`0x650000` (no paging,
physical = virtual):

| Address | Contents |
|---|---|
| `0x100000` | multiboot header (load address = header address, entry at `+0x20`) |
| `0x100020` | probe code: `SETUP` followed by the check's body |
| `0x1ff000` | top of the probe stack |
| `0x1ff004` / `0x1ff008` | saved multiboot information pointer (`MBI`) / first module's address (`MODULE0`) |
| `0x200000` | import stand-ins, 64 bytes each, in IAT slot order |
| `0x2f1000`… | `file_stubs` routines (`ReadFile`, `SetFilePointer`, `CreateFileA`); `0x2f1ffc` the file position |
| `0x2e0000`… | free for a check's own stand-ins (the DirectDraw objects of check-d3gr-frames and check-palette) |
| `0x2f0000` | CRT `malloc`/`free` stand-ins; state at `0x2f0ff4` (end), `0x2f0ff8` (next block) and `0x2f0ffc` (last block) |
| `0x300000`–`0x3fffff` | free (check-d3gr-frames uses it as the locked surface buffer) |
| `0x410000`… | WW.EXE sections at image base + RVA, each by its **raw** size (Watcom wrote VirtualSize 0); `.bss` (`0x4c0000`, `0x15e000` bytes) is left zero |
| `0x651000`… | multiboot modules (`run(modules=[…])`, QEMU's `-initrd`): archives, placed by QEMU after the image |
| heap | served by the `malloc` stand-in: from `0x700000`, or after the last module, to the end of memory (`QEMU_MEMORY`, default 32 MB) |

- **Imports.** Every IAT slot (`0x620130`…) points at a stand-in. The ones a
  probed path needs are listed in `KNOWN` (stdcall, so a stand-in pops its own
  arguments); `run(stubs={name: source})` replaces stand-ins for one run, in
  every slot of that name (`KERNEL32.dll` and `KERNEL32.DLL` both import
  some functions). Every other import writes `0xf8` and its index to port `0xe9`
  and stops the guest; `run` raises `guest stopped at import <name>`. Game
  code reaches imports through the thunk table (`0x4a07ac`–`0x4a0b2a`,
  `jmp [slot]`), which keeps working because only the slots change.
- **CRT heap.** The Watcom `malloc` `0x49a397` (`EAX` = size, result in `EAX`,
  every other register preserved) and `free` `0x49a486` (`EAX` = pointer) are
  replaced by a jump to the stand-ins: 16-byte aligned bump allocation, and
  `free` releases only the most recent block. The CRT heap (`0x4ba75c`) is
  never initialised in the probe, so the original allocator cannot run.
  Exhaustion stops the guest with exit code 7.
- **SETUP.** Loads the stack, runs `fninit` and loads the x87 control word
  `0x127f` as the startup does (`0x49cbc6` → `0x49e5ea`, value from
  `[0x4ba970]`; QEMU itself starts at `0x037f`, observed), then makes the main thread's CRT block as the
  startup does (`0x49c4c8`): `0x49e137(0)` allocates `[0x4ba958]` = `0xe2`
  bytes, sets the RNG state at `+0x0c` to 1 and the thread id at `+0xda`
  (`GetCurrentThreadId` stand-in returns 1); the block goes to `[0x61de10]`,
  which the getter `[0x4ba770]` = `0x49c4a6` returns.
- **Exit.** The body ends with `outl 1, 0xf4` (isa-debug-exit), so a normal
  run exits QEMU with status 3. Output is whatever the body writes to port
  `0xe9` (`-debugcon`).
- **Archives.** `archive_stubs(path)` returns the stand-ins that let the
  original open path `0x4107b8` map `path` as passed in `modules`:
  `GetFileAttributesA` (exists), `CreateFileA` (optionally writing the name to
  port `0xe9`), `GetFileSize`, `CreateFileMappingA`, `MapViewOfFile` (returns
  `MODULE0`); it also raises `QEMU_MEMORY` to fit the file.

Individual checks supply the level and device setup they need.
`checks/ww1/check-level.py` loads the original maps, and
`checks/ww1/check-campaign-timers.py` samples 39 mission starts. For
movies, `checks/ww1/check-movie-presentation.py` exchanges two indexed
pages on each fullscreen Flip and `checks/ww1/check-movie-audio.py`
records DirectSound writes. These stand-ins leave native Windows
driver behavior unverified.

## Files through the CRT

`file_stubs(path)` serves the first module as a disk file to the Watcom
stdio (`fopen`/`fread`/`fseek`/`fclose`): `CreateFileA` (handle `0x100`,
position 0; optionally prints the name), `GetFileType` (disk), `ReadFile`,
`SetFilePointer`, `CloseHandle`. Every `CreateFileA` opens the same module.
**Limitation:** a second `fopen` in one guest stalls (not investigated), so
run one load per guest.

## Calling routines

Watcom register convention: arguments in `EAX`, `EDX`, `EBX`, `ECX`, then
the stack; result in `EAX`; callee preserves the rest. Confirm per routine
from its callers. In assembled snippets `call ADDR` is relative to the
snippet, so call through a register: `movl $0x49a7cc,%ecx; call *%ecx`.

```python
import qemu_probe
data = qemu_probe.run("movl $0x49a7cc,%ecx\ncall *%ecx\noutb %al,$0xe9\n")
```

## Checks

Run `python3 -I checks/ww1/check-things.py`, `python3 -I checks/ww1/check-ai-setup.py`
and `python3 -I checks/ww1/check-startup-full.py` from the repository root.
`checks/ww1/core_driver.py` builds the current `ww1_core` target in
`build/check-drivers` with `WW1_CORE_ONLY=ON` and links each temporary
driver against it. The first run can take longer while CMake compiles
the library. With `--mutate`, each driver links its changed translation
units ahead of the archive. Expect a comparison failure. Neither run
changes the engine source.

| Check | Original | Port | Result |
|---|---|---|---|
| `checks/ww1/check-resources.py` | `0x4107b8` opens each `RES.00n`; slot fields; `0x41094c` for every index up to count + 1 | `ww1::Resources` | all five archives equal (2026-12-10); `--mutate` (table at `+8`) fails |
| `checks/ww1/check-chains.py` | `0x423cd0`, `0x4253ec`, `0x425210`, `0x424fa8` in one sequence per level (global list built first; operations chosen so no thing is linked twice) | `ww1::in_cell`, `unlink`, `link`, `rebuild` | equal on 6 levels (2026-12-10); `--mutate` (cars linked first) fails 1 |
| `checks/ww1/check-things.py` | `0x43b77c`, `0x44b99c`, `0x44a778`, `0x42b3c0`, `0x4562b0`, `0x42b344`, `0x424204`, `0x426ef8` in one sequence per level (`0x41094c` and `0x41051c` replaced to catch the queue-full report) | `ww1::link_2x2` … `add_event` | equal on 6 levels (2026-12-10); `--mutate` (race of 0x42) fails 6 |
| `checks/ww1/check-cars.py` | `0x43c664`, `0x42d9d4`, `0x446dcc`, `0x43c590`, `0x43fb08`, `0x42421c` in one sequence per level after `srand` (tables filled to their overrun ends) | `ww1::free_car` … `make_car` | equal on 6 levels (2026-12-10); `--mutate` (rand for subtype 3) fails 6 |
| `checks/ww1/check-boarding.py` | `0x43c008`, `0x43a678`, `0x43b89c` in one sequence per level (player lists built by `0x43b89c` from −1) | `ww1::board`, `stow_unit`, `change_owner` | equal on 6 levels (2026-12-10); `--mutate` (the tail quirk fixed) fails 6 |
| `checks/ww1/check-carry.py` | `0x44b910`, `0x424264`, `0x426cfc`, `0x469474`, `0x469884` in one sequence per level after synthetic campaign state (copied from the level's records through `0x300000`) | `ww1::free_house` … `place_carried` | equal on 6 levels (2026-12-10); `--mutate` (`T.+0x18` cleared on restore) fails 6 |
| `checks/ww1/check-startup.py` | `0x447058` (all phases) then `0x448fe0`: `0x448983` patched (in the guest, with `call`/`pop` for the position-independent label) to jump back, dump the frame at ESP, call `0x448fe0` and dump state and two rand draws | `ww1::MissionStartup::phases_0_to_7`, `ww1::list_kinds` | equal on 6 runs and on `--all` (42, 2026-12-10); `--mutate` (camera x clamp) fails 2 |
| `checks/ww1/check-mission-start.py` | `0x41f64c`'s inline stretches `0x41f6a2`–`0x41f7b4` and `0x41f83b`–`0x41fa43` after the loader, each end patched to jump back (the pass maps `0x415f1c` with the region maps `0x481778`); archive 1 served from a small image of RES.001's table and entries; synthetic pokes from a first loader run | `ww1::clear_player_tallies`, `reset_after_load`, `rebuild_pass_maps` (with `build_region_maps`), `clear_556410`, `pick_level_resource` | equal on 6 runs (2026-12-11); `--mutate` (ground codes lowered by 2) fails 6 |
| `checks/ww1/check-ai-reset.py` | `0x4578bc` (blocks 0, 3, 8, 9), `0x4270d0` over appended queue entries, `0x47ad88`, then `0x41fba3`–`0x41fc88` (`0x41fc88` patched), after the loader | `ww1::reset_ai_block`, `remove_release_events`, `clear_4b99e0`, `release_flagged_players` | equal on 3 runs (2026-12-11); `--mutate` (kind ignored) fails 3 |
| `checks/ww1/check-ai-predicates.py` | the 14 read-only routines under `0x47a32c` and the group pick (`0x47a0bc`, `0x44b470`, `0x44aacc`) called directly after randomized pokes (chunks of 250 from a fresh load); `--grid` gives the `--verify-diff` reference | `core/ai_block` | equal on 7,200 calls over 3 levels, memory compared after each chunk (2026-12-11); `--mutate` fails |
| `checks/ww1/check-ai-site.py` | `0x44c208`, `0x423520`, `0x4796e8` windows and `0x479a0c` searches after pokes (foundations, busy events, 0xe800 / open windows, cars, cached records); results plus the build records G of all blocks; `--grid` gives the `--verify-diff` reference | `ww1::find_site`, `site_flags`, `house_health`, `worker_on` | equal on 4 runs (2026-12-11); `--mutate` fails 3 |
| `checks/ww1/check-region-link.py` | `0x481778` after the loader, then pokes (bridges, cars and type-5/5 things at chain heads, grouped bridge spans, obstacles, unlabelled cells) and a guest loop over a call table that restores `0x2f0ff8`/`0x2f0ffc` after each call; results plus the region area `0x5e1dd0..0x612490` | `ww1::cells_connected`, `regions_linked`, `span_start_label`, `span_end_label` | equal on 4 runs (2026-12-11); `--mutate` (node 0 dropped) fails 3 |
| `checks/ww1/check-walk-cost.py` | `0x415f1c` after the loader, then pokes (ground codes, type-5 things of subtypes 0–5 at chain heads, U.+0x1d classes, a subtype-4 unit) and the call-table loop, with stubs that pass `0x427970`'s and `0x482024`'s points by pointer | `ww1::walk_cost`, `step_cost`, `passable_for`, `direction_to`, `middle_ground` | equal on 4 runs (2026-12-11); `--mutate` (round, not chop) fails 4 |
| `checks/ww1/check-ai-house.py` | `0x415f1c` after the loader; each owner's houses linked (the loader leaves `P.+0x7f` empty); pokes (0 HP, closed entrances, cut-off labels, units on entrances, obstacles) and a call-table loop that pushes `force` for `0x44b4ec`'s `ret 4` | `ww1::reachable_house` | equal on 4 runs (2026-12-11); `--mutate` (ties to the last house) fails 3 |
| `checks/ww1/check-ai-evaluate.py` | `0x415f1c` after the loader; house lists and class lists linked from each owner's things; pokes (sides, money and exact prices, upgrade bits, counts, `P.+0x70`, records, slots, unit states and placement, worker subtypes, special units, house categories) and a call-table loop over `0x47a32c` / `0x4793c8` that restores the malloc stand-in; results and memory after | `ww1::evaluate_action`, `evaluate_actions` | equal on 12 runs, 6 levels × 2 seeds (2026-12-11); `--mutate` (count test `<`) fails |
| `checks/ww1/check-create-thing.py` | `0x415f1c` after the loader; pokes (`U.+2`, `[0x4b342c]`, `[0x61254c]`, `P.+0x72`, seeded unit and class lists) and a call-table loop that pushes y, b14 and owner for `0x42c75c`'s `ret 0xc`; results and memory after | `ww1::create_thing` | equal on 4 runs (2026-12-11); `--mutate` (`[0x61254c]` ignored) fails 2 |
| `checks/ww1/check-ai-setup.py` | the state of `check-ai-evaluate.py` plus seeded block fields, `A.+5`, `P.+0x72`, unit lists and players 9/11 without `P.+0x70`; a call-table loop over `0x457920` (the 14 mission-start calls first), restoring the malloc stand-in; results and memory after | `ww1::setup_ai_block` | equal on 12 runs (2026-12-11); `--mutate` (S4 for k 10) fails 12 |
| `checks/ww1/check-network-players.py` | the state of `check-ai-evaluate.py` plus seats `0x61a150`, profile bytes `0x6127cc`, name records `0x612565`, destinations, `[0x4b342c]`; one call `0x41f4e8`; memory after (image `0x4ba000`..`0x4c2000` mapped for out-of-table profiles) | `ww1::start_network_players` | equal on 18 runs (2026-12-11); `--mutate` (local player test) fails |
| `checks/ww1/check-network-ai.py` | the network-players state plus `[0x4b2663]`, seeded blocks, release events; a jump into `0x41fbf1` with `0x41fc83` patched and `0x41051c` stubbed to log (level, player) | `ww1::start_network_ai` | equal on 18 runs (2026-12-11); `--mutate` (bit 4 for bit 8) fails |
| `checks/ww1/check-lists.py` | random programs of list operations over 64 slots at `0x3c0000`; the guest heap (from the saved `0x2f0ff8`) and slots dumped and walked | `core/lists` | equal on 8 programs (2026-12-11); `--mutate` (copy order) fails |
| `checks/ww1/check-scan.py` | the evaluator state; 60 scans per run, each list copied into a buffer by the guest | `ww1::scan_rect` | equal on 12 runs (2026-12-11); `--mutate` (owner −1) fails |
| `checks/ww1/check-groups.py` | the evaluator state, `T.+0x31` cleared; 25 scans grouped; every thing's `T.+0x31` walked | `ww1::group_things` | equal on 12 runs (2026-12-11); `--mutate` fails |
| `checks/ww1/check-triggers.py` | the evaluator state, slots and `T.+0x51` cleared, `T.+0x29/+0x2d/+0x10` seeded; random trigger programs, `0x41051c` stubbed to log; heap dumped and walked | `core/script` triggers | equal on 12 runs (2026-12-11); `--mutate` fails |
| `checks/ww1/check-script-start.py` | a trigger program, then `0x46060c` with the 75 table entries pointed at guest stubs and `0x4682d3` patched; a 44-setting dispatch sweep | `ww1::run_scenario_script` | equal on 12 runs (2026-12-11); `--mutate` fails |
| `checks/ww1/check-script-cases.py` | each ported case on its own level (LEVELS.DAT = id), evaluator state, trigger fields seeded, `0x41051c` stubbed; the real `0x46060c` | `ww1::run_scenario_script` cases | equal on ids 1, 55, 61, 66 (2026-12-11); `--mutate 1` fails |
| `checks/ww1/check-d3gr-frames.py` | `0x4135e4` on 18 frames with a stand-in DirectDraw (`CreateSurface`, `Lock` pitch 1024, `Unlock`); the filled rows | `ww1::d3gr_frame` | pixel exact; `--mutate` (height/width swapped) fails on the 9 non-square frames |
| `checks/ww1/check-palette.py` | `0x41191c` on all 12 palettes and one entry without, then `0x411748` at range edges with components above 63; windowed and full screen; the table `0x4c2140` after each step | `ww1::PaletteTable` | equal; `--mutate` (`×255/63`) fails |
| `checks/ww1/check-level.py` | `0x446a20` with the calls from `0x447058` on replaced by NOPs; every table pre-filled with its own byte, then dumped (388,887 bytes); stand-ins `file_stubs`, `PeekMessageA` (none), `GetFileAttributesA` | `ww1::read_campaign_level`, `read_network_level` | 40 campaign levels and 8 network maps equal (`--all`: 146) (2026-12-10); `--mutate` (no `0x446d08`) fails 24/48 |
| `checks/ww1/check-sprites.py` | `0x4138b0` on 18 draws with recording `GetColorKey`/`SetColorKey`/`BltFast`/`Blt` stand-ins (64-byte records at `0x2e2000`) | `ww1::draw_frame` with a recording `Blitter` | 18 draws equal (2026-12-10); `--mutate` (clip without + 1) fails 7 |
| `checks/ww1/check-text.py` | 40 text operations (`0x43fcfc`–`0x4400fc`) in one guest with `RES.000` and `RES.001` both mapped (`MapViewOfFile` steps through the modules) and the recording surface methods of check-sprites | `ww1::set_font` … `draw_centred` | equal (2026-12-10); `--mutate` (no spacing) fails 10 |
| `checks/ww1/check-format.py` | `sprintf` `0x49a559` on 52 formats (cdecl, arguments as 32-bit slots, strings placed at `0x300000`+) | `ww1::format` | equal (2026-12-10); `--mutate` (no 0 flag) fails 14 |
| `checks/ww1/check-pass-maps.py` | `0x416098`, `0x416150`, `0x4165bc`, `0x416a28` over every cell, twice (an area blocked and two opened in between; the second sweep reverse and on even cells), after `check-passability`'s level and edits | `ww1::refresh_cell`, `ww1::refresh_footprints` | equal (2026-12-10); `--mutate` fails 5 of 10 |
| `checks/ww1/check-passability.py` | `0x425568` on every cell after `0x446a20` loads 4 campaign levels and 2 network maps (`--all`: every campaign level), with edits and synthetic movers that reach each branch | `ww1::passable` | equal (2026-12-10); `--mutate` (houses never block) fails; branch mutations (events, unit states, classes, ground `0xf000`, door, type 8) each fail |
| `checks/ww1/check-rand.py` | `rand` `0x49a7cc` from the startup state, and after `srand` `0x49a7f0` with 10 seeds (0, 1, 2, 12345, `0x7fff`, `0x8000`, `0x7fffffff`, `0x80000000`, `0xffffffff`, `0xdeadbeef`), 16 draws each: result and state | `ww1::WatcomRand` (`source/ww1/core/crt.hpp`) | 176 draws equal (2026-12-10); `--mutate` (increment `0x3038`) fails at draw 0 |

Smoke tests (2026-12-10): a body writing `Z` returns `b"Z"`; calling the
`timeGetTime` thunk `0x4a0866` stops with `guest stopped at import timeGetTime`.
