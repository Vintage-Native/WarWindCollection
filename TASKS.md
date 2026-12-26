# War Wind engine reimplementation tasks

Source of truth: `WW.EXE` 1.2 DX3, SHA-256 `d0c051f2…7795` (`docs/ww1/target-manifest.md`).
Status: `[ ]` pending · `[~]` transcribed, not yet verified · `[x]` verified by a passing
differential check · `[deferred]` out of scope by owner decision.

All 30 in-scope tasks and 481 nested checks passed. The three owner
deferrals are 0.5 (native Windows reference), 6.5 (multiplayer) and
6.6 (Enhanced edition and translations). See 6.4 for the final run.

The [cross-platform guide](docs/cross-platform-engine-fidelity.md)
summarizes how to test engine behavior on a different OS by genre.
The [porting retrospective](docs/ww1/lessons-from-war-wind.md) records
the verified WW1 cases.
The [collection report](docs/ww2-integration.md) covers the paired build
and the launcher for War Wind, War Wind II Classic and War Wind II Enhanced.
This work preserves the WW1 ledger and its three owner deferrals.

## Collection integration

The combined and standalone builds completed without warnings. The
release WW1 `--verify-diff` run passed **197,812 checks** with zero
failures or skips. The first run exposed 13 MIDI failures when the
macOS Java command missed the installed Homebrew JDK. After correcting
the lookup, those 13 checks passed and the other 197,799 pass lines
were identical. The WW1 core changed only in source-path comments.

WW2 `--verify-diff` and all three headless picker choices passed. The
combined program matched the standalone builds on the WW1 menu, 31 WW2
screens and 48 WW2 simulation reports at frame 120. The signed app
ran directly from a different folder. Finder launch and the native
folder dialog remain unverified in this session. The separate WW2
renderer audit reproduced the 11 findings from the WW2 baseline.
See the [evidence and limits](docs/ww2-integration.md#verification).
The [WW1 guide](docs/ww1/porting-guide.md) and [WW2 guide](docs/ww2/war-wind-porting-guide.md)
give the commands for each title from the collection root.

## WW1 verification rules

Record the original addresses, files, checks and supporting evidence. A
task is `[x]` only when its check passes against the original, the build has
no warnings and the regression suite passes. Split a task that touches more
than three to five original routines or more than one session of work.

## Phase 0 — Reconnaissance, harness and skeleton

- [x] **0.1 Disassembly and memory map** — a disassembly of `BEGTEXT` that tolerates
  Watcom's zero VirtualSizes (own PE loader script or Ghidra), the import address table
  with each import's slot address, string and resource cross-references.
  Record: `WinMain`, the window procedure, the screen/mode dispatcher, the frame loop
  and its timer, the Watcom CRT (`rand`/`srand` and its state, `malloc`/`free`, x87 setup),
  the calling conventions in use, and the fixed global tables (entities, players/sides,
  map cells and occupants, visibility, AI blocks).
  - **Done (2026-12-10, static):** `scripts/ww1/disasm.py` (resynchronising decode, jump tables,
    import thunks, string xrefs); `WinMain` `0x4156e8`, window procedure `0x414eec`,
    screen dispatcher `[0x4b25a4]` / switch `0x414048`, timer thread `0x410b00` (20 ms clock
    `[0x4c29ec]`), game tick `0x41bb84`, game frame `0x41a4c0`, world update `0x4295a8`;
    CRT `rand` `0x49a7cc`, `srand` `0x49a7f0`, state at thread block `+0x0c`, `malloc`
    `0x49a397`, `free` `0x49a486`, x87 `0x127f`; calling conventions.
  - **Also done:** the pacing (`0x41bb84`: one step per present, presents 62 ms apart on the
    20 ms clock; `docs/ww1/memory-map.md`); the level tables' bounds (things 2048 × `0x7c`, units
    255 × `0x78`, houses, cars, the maps; 1.2); 13 blocks × `0x7628` at `0x580a84` (`0x41bcb1`).
  - **Also verified:** the dispatch order at `0x41a8d5`–`0x41a984`, including the
    signed 16- and 28-frame cadence and the flag write after world update. See
    `docs/ww1/memory-map.md` ("Frame clock and game tick") for the disassembly and QEMU evidence.
  - **Also verified, static:** the PE resource inventory and references for the network setup
    sheet (templates 100–105), dialog 107 and the `WIZ1` bitmap. See `docs/ww1/memory-map.md`
    ("PE resource references").
  - **Also verified, static:** entry and caller evidence for startup, credits, cinematics,
    main menu, briefing and the shared options and pause menu. See `docs/ww1/memory-map.md`
    ("Screen dispatcher") for the screen mode writes and menu call sites.
  - **Also verified, static:** the in-game help handler `0x47f240`, the in-game entry path
    to `0x41f64c`, and the zero main-window class icon in `0x41538c`.
  - **QEMU evidence:** `python3 -I checks/ww1/check-screen-dispatch.py` verifies screen-switch
    callback order and register state, including switching to the same handler. It also
    checks all nine main-menu hit IDs and the first rectangle's bounds.
  - **Visibility table inventory:** the tree, fog, explored and spell tables have
    addresses and widths in `docs/ww1/memory-map.md` ("Coarse visibility and spell tables").
    `checks/ww1/check-visibility-reference.py` verifies the fog and explored
    bitmap behavior and the spell query and reset boundaries. See 3.1
    for live sight, terrain changes and port comparisons.
  - **Table survey.** See “Globals and tables” in `docs/ww1/memory-map.md` for
    bases, strides, record fields and the instructions that access them.
    The standalone things, AI setup and full startup checks passed 6, 12
    and 8 cases respectively. See 4.4 for the 700-frame comparison.
  - **Icon use.** `checks/ww1/check-application.py` saw a null class icon in
    six startup cases. `checks/ww1/check-dialogs.py` checks the two images,
    all 68 controls and the property sheet and page icon fields. No icon
    use was observed there. Windows shell behavior remains unknown (0.5).
    Further field meanings and individual control paths are tracked in
    Phases 3–5. Full regression passed.
  - **Files:** `scripts/ww1/pe_info.py`, `scripts/ww1/disasm.py`,
    `checks/ww1/WW.disasm.txt` and `checks/ww1/WW.xrefs.txt` (git-ignored)
  - **Docs:** `docs/ww1/memory-map.md`
- [x] **0.2 Data format survey** — `RES.000`–`RES.004` entry tables and entry kinds
  (palettes, sprites, fonts, text, sounds), `LEVELS.DAT` (75 entries), `.LVL` (`WARMAP`),
  `TAGnn.WSC`, `VIDS.CAP`. Use the editors (`SCNEDIT.EXE`, `MAPEDIT.EXE`) as references.
  - **Done (2026-12-10):** each format from its loader in WW.EXE; `scripts/ww1/survey_levels.py`
    parses all 40 campaign levels and 106 network maps to their exact end. Record field
    meanings, the caption units and the editors move to 1.2 and 6.2. Fonts: 1.1c.
  - **Docs:** `docs/ww1/data-formats.md`
- [x] **0.3 Bare-metal QEMU probe** — `checks/ww1/qemu_probe.py` for WW.EXE: map sections by raw
  size at image base + RVA, zero `.bss`, stub the imports a path reaches,
  trap the rest by name, serve the Watcom `malloc`/`free`, call routines with their
  Watcom register conventions, report through port `0xe9`, exit through `isa-debug-exit`.
  Loading a level moves to 1.2 (it needs the level format and loader).
  - **Check:** `python3 -I checks/ww1/check-rand.py`: the CRT `rand` `0x49a7cc` / `srand` `0x49a7f0`
    against `ww1::WatcomRand` (`source/ww1/core/crt.hpp`), 176 draws equal; `--mutate` fails
    (2026-12-10). Smoke: port `0xe9` output, the named import trap.
  - **Docs:** `docs/ww1/qemu-probe.md`
- [x] **0.4 Build skeleton and gates** — CMake with `ww1_core` (C++20, no SDL) and
  `WarWind-SDL3`; `scripts/build-sdl3.sh` (warnings as failures, stops on build failure);
  `--verify-diff` running the in-binary suite; a check that `source/ww1/core/` includes no
  SDL or OS headers. A window that opens and shows a palette and one sprite from `RES.00n`.
  - **Done (2026-12-10):** `source/ww1/CMakeLists.txt` (`-Werror`; `-DWW1_CORE_ONLY=ON` builds the
    core without SDL), `scripts/build-sdl3.sh`, `scripts/check-boundaries.py ww1` (run by the
    build), `--verify-diff` (`source/ww1/core/verify.cpp`: CRT `rand`, archive tables, frames and
    palettes, references captured from the original), a 640×480 window showing `RES.004[19]`
    under the palette `RES.004[15]` (decoded by the core), `--screenshot FILE` for headless
    captures. Each gate was seen to fail when broken (an SDL include in the core, a mutated
    `rand`, a mutated palette conversion).
  - **Launch check:** the startup picture now loads when the executable is launched from
    outside the checkout. Dummy SDL captures from the project directory, an unrelated working
    directory and an explicit `WW1_DATA` installation were byte-identical. A missing explicit
    installation reports an error and exits with status 1.
    The headless verifier uses the same asset lookup. After the installation cleanup, it
    passed all 68 checks with zero skips from both the project root and an unrelated directory.
- [deferred] **0.5 Original runtime reference** — how the owner runs the original (VM, Windows
  version, DirectDraw in use, settings) and how to reach a given mission, for screenshots.
  - **Verified locally:** the installed executable and packaged DirectDraw wrapper match the
    manifest. The port's screenshot command produces byte-identical 640×480 BMPs on repeated
    runs with the dummy SDL driver.
  - **Owner decision (2026-12-11):** skip the Windows reference capture and continue the
    current pass using static analysis. Tasks that require runtime evidence retain that
    verification status.
  - **Docs:** `docs/ww1/target-manifest.md` ("Still to record")

## Phase 1 — Assets and flat memory model

- [x] **1.1a Resource archives, D3GR frames and palettes** (`0x4107b8`, `0x41094c`,
  `0x4135e4`/`0x412dc8`, `0x41191c`/`0x411748`) — offsets from headers only.
  - **Checks:** `checks/ww1/check-resources.py` (every entry of `RES.000`–`RES.004` plus two past
    each table), `checks/ww1/check-d3gr-frames.py` (18 frames, pixel exact),
    `checks/ww1/check-palette.py` (all 12 palettes, windowed and full screen, range edges); each
    fails under `--mutate` (2026-12-10).
  - **Files:** `source/ww1/core/resources.{hpp,cpp}`, `source/ww1/core/graphics.{hpp,cpp}`
  - **Docs:** `docs/ww1/data-formats.md` ("RES archives", "D3GR graphics")
- [x] **1.1b Sprite drawing** (`0x4138b0`, clip `0x411a34`, colour key `0x412e60`, blit
  `0x412fe0` DirectDraw path) — into an 8-bit surface in the core; `check-sprites`.
  - **Done (2026-12-10):** `source/ww1/core/draw.{hpp,cpp}`: `clip_rects`, `set_source_key`, `blit`,
    `draw_frame` make the original's DirectDraw calls through `Blitter`; `SoftwareBlitter`
    performs them on `Surface8` (8-bit) as DirectDraw documents them (**inferred**: the pixel
    effect of `BltFast`/`Blt` is DirectDraw's; confirm with the runtime reference, 0.5).
  - **Check:** `checks/ww1/check-sprites.py`: 18 draws (key set / already set / none, clipping on
    each edge, mirror with and without the axis `[0x4b25a8]`, flags 4, off screen, frame out of
    range, save-under with and without a surface, no screen, skip flags): result, every
    `GetColorKey`/`SetColorKey`/`BltFast`/`Blt` call with its arguments, and the save rectangles
    equal; `--mutate` (clip without the inclusive + 1) fails 7. `--verify-diff`: 2 draw cases.
  - **Not ported:** the software path of `0x412fe0` (flag bit 31, `0x413009`; helpers
    `0x44a50c`, `0x44a53c`): `blit` reports it. See 1.1d.
- [x] **1.1d Software blit path** (`0x413009`–`0x41334b`, `0x44a50c`, `0x44a53c`, table
  `[0x4c2b24]`) — first find which callers pass flag bit 31; port only if reached.
  - **Done (2026-12-10, static, verified): not reached; not ported.** Every flags value passed to
    `0x4138b0`, `0x413a7c`, `0x413a98` and `0x412fe0` is traced to its source: 138 calls push 0;
    the register pushes are 0 on the paths that reach them (`0x419c4d`, `0x418xxx` `xor`s;
    `0x45746a` only from `0x457265` after `xor edi,edi`; `0x4576c5` from `0x457505` after
    `xor esi,esi`; `0x46b26d` and `0x46d154` only when the pushed `edx` is 0; `0x48a4b9`),
    `0x4227fc`'s local `[esp+0x34]` is 0 or 2 (mirror), `0x47ec44` loads `0x10`
    (`DDBLTFX_ROTATE180`). `0x413a7c`/`0x413a98` forward their stack argument and clean it
    (`ret 4`). So the flags in use are 0, 2 and `0x10`; `blit` still reports bit 31 as unported
    at `0x413009`. Rotate-180 as both mirrors in `SoftwareBlitter` is inferred (DirectDraw
    semantics); confirm at runtime (0.5).
- [x] **1.1c Fonts** (`0x43fcfc`–`0x4400fc`, frame lookup `0x4119d0`) — find and port the font
  format and glyph drawing.
  - **Done (2026-12-10):** fonts are D3GR entries `RES.001[0xe7]`–`[0xfe]` (260 or 264 frames,
    frame n = glyph of byte n); spacing = bits 4–7 of the D3GR flags. `source/ww1/core/text.{hpp,cpp}`:
    `set_font`, `move_to`, `glyph_advance`, `printable`, `text_width`, `draw_char`, `draw_text`,
    `draw_centred` (by string or `RES.000` entry, with or without a length), drawing through
    `draw_frame` (1.1b). Kept: the signed 16-bit cursor wraps; `0x4119d0` returns the entry itself
    for a glyph past the frame count (unreachable with these fonts, ported anyway).
  - **Check:** `checks/ww1/check-text.py`: 40 operations in sequence (results, text state and every
    DirectDraw call) equal; `--mutate` (no spacing) fails 10. `--verify-diff`: 2 text cases.
  - **Not here:** the status-line routines after `0x440100` (message buffer `0x544016`): UI, later.
- [x] **1.2 Level loader and flat tables** (`0x446a20` to `0x447058`, `0x444920`, `0x444bd4`,
  the nine block readers, `0x446d08`) — byte-backed entity, player, AI and cell tables at the
  original strides; raw level data into them (`check-level`).
  - **Done (2026-12-10):** `source/ww1/core/level.{hpp,cpp}`: `LevelTables` (base and border sets,
    terrain and thing maps, things 2048 × `0x7c`, units 255 × `0x78`, houses, cars, end marker,
    and the globals `0x446a20` clears) and `read_campaign_level` / `read_network_level`, which
    return `continues_unported` at `0x447058`. Errors go to an `ErrorSink` with `0x41051c`'s
    levels; where the original would carry on with stale locals or write past a table, the port
    stops and names the address.
  - **Check:** `checks/ww1/check-level.py`: 40 campaign levels and 8 network maps byte for byte
    (388,887 bytes each, tables pre-filled so zeroing shows); `--all`: 146/146; `--mutate`
    (no `0x446d08`) fails 24/48. `--verify-diff`: 3 level cases.
  - **Moved:** player and AI tables are not in the level file; `0x447058` builds them (2.1).
    The probe stalls on a second `fopen` in one guest, so the check uses one guest per level.
  - **Docs:** `docs/ww1/data-formats.md` ("Levels"), `docs/ww1/memory-map.md` ("Level loading")
- [x] **1.3 Text and string tables** (`0x49a559`) — `RES.000` strings, formatting
  (`wsprintfA` uses), fonts and text drawing (`check-text`).
  - **Done (2026-12-10):** fonts and text drawing in 1.1c; `RES.000` strings through
    `Resources::entry`; `source/ww1/core/format.{hpp,cpp}`: `ww1::format`, the Watcom CRT `sprintf`
    `0x49a559` (31 callers) with its quirks: `h` cuts to 16 bits, the `0` flag pads `%c`/`%s`,
    a null `%s` prints nothing, `%#o` adds a 0 before any digits, an unknown conversion prints
    its letter and takes no argument (`"% t"` in the help pages). `wsprintfA` is used only by the
    CRT crash handler (`0x49ddfb`, `0x49de42`): not game text.
  - **Check:** `checks/ww1/check-format.py`: 52 cases (every literal format in WW.EXE, the `RES.000`
    conversions, edges) equal; `--mutate` (no 0 flag) fails 14. `--verify-diff`: 3 cases.
  - **Not covered:** floating-point conversions (`%f`, `%e`, `%g`) and `%p`/`%n`: no format in
    WW.EXE or `RES.000` uses them; `format` prints them as unknown conversions.

## Phase 2 — Mission startup (gate 1)

- [x] **2.1 Mission startup pipeline** (`0x447058`–`0x44898f`) — level init, entity and player
  lists, leader placement. Outline, callees and rand order: `docs/ww1/mission-startup.md`.
  - **Gate:** `check-startup` matches every player block, AI header and live entity on
    representative levels from each race's campaign and a network map.
    Status (2026-12-10): player blocks and live entities after `0x447058` and `0x448fe0` match on
    every campaign level (all four races as player 1) and two network maps (2.1h–2.1j); the AI
    headers are 2.1k.
    `check-startup.py` drives `0x447058` and `0x448fe0`. The existing core driver
    `start_mission` also calls `run_scenario_script` through the `0x41f64c` path.
    `checks/ww1/check-startup-full.py` matches that path in 8 representative runs. The
    `--races` sweep matches 42/42 runs across all 40 campaign missions and two network
    maps up to the DirectPlay handshake `0x48977c`.
    The check compares player and AI blocks, entities, maps, event state, decoded heap lists,
    minimap bytes, screen boundary calls and the next two RNG draws. Inverting the scenario
    script condition causes mismatches in all six campaign fixtures.
    The in-binary `--verify-diff` suite also runs the existing driver on LEVELS.DAT 11
    from raw level data. It compares player and AI records, entities, occupancy, events,
    trigger count, minimap bytes, boundary call count and RNG against the original
    (`python3 -I checks/ww1/check-startup-full.py --grid`).
    Verified 2026-12-13 with the timer dependency included in the
    isolated driver. The 8 representative and 42 campaign/network
    comparisons pass. `checks/ww1/check-game-entry.py` and its `--world`
    run cover all four opening missions through terrain drawing and
    first world frames. The DirectPlay handshake remains in 6.5.
  - [x] **2.1a Passability core** — `0x425568` (922 instructions, 96 callers), `0x423e58`,
    `0x427864`, `0x43bfa0`, `0x44aea8`.
    - **Done (2026-12-10):** `source/ww1/core/passability.{hpp,cpp}` (`ww1::passable`, `thing_at`,
      `find_event`, `outside_footprint`, `house_lets_through`) reading absolute addresses through
      `ww1::Memory`; a read outside the mapped tables is reported as unported with its instruction.
      `source/ww1/core/exe.{hpp,cpp}`: WW.EXE's initialised data (unit types `0x4b3c38`, house types
      `0x4b5e4c`) read from the installation. Rules: `docs/ww1/memory-map.md`, "Passability".
    - **Check:** `checks/ww1/check-passability.py`: every cell (and 7 out-of-range coordinates) for 18
      movers × 2 flags on 4 campaign levels and 2 network maps (216 cases) equal, 0 unported;
      `--all` covers every campaign level. Edits reach each branch (flag bit 1, unit states, events
      as `t` and `t + 0x800`, ground `0xf000` with type-4/5 things, type-8 things, synthetic
      movers of classes `0xd`/4/`0xb` and car subtypes 0–4). Mutations that each fail: houses never
      block (8), event alias, event kind, unit state 3, class `0xd`, car subtype 3 mode, subtype-3
      `0xf000` skip, mover −4 on type 5, door cell, type-8 subtype 1. The −2 exemption in modes 0 and
      3 is unreachable (−2 selects mode 1), so its mutation cannot fail. `--verify-diff`: 4 cases
      (LEVELS.DAT 1 after the port's loader, movers −1, −3, −4, −5).
  - [x] **2.1b Bitmap refresh** — `0x416098`, `0x416150`, `0x4165bc`, `0x416a28`; the 192×192-bit
    maps `0x57a990`, `0x57bb90`, `0x57cd90`, `0x57df90`.
    - **Done (2026-12-10):** `source/ww1/core/pass_maps.{hpp,cpp}`: `refresh_cell` (`0x416098`, mover −1,
      map `0x57cd90`) and `refresh_footprints` (`0x416150`/`0x4165bc`/`0x416a28`: one routine with
      movers −6/−2/−3 and maps `0x57a990`/`0x57df90`/`0x57bb90`, verified by diffing the three
      listings). A footprint that is not open keeps its bit (stale until a later refresh).
    - **Check:** `checks/ww1/check-pass-maps.py`: every cell through the four routines in row order, then
      an area blocked and two opened and the even cells refreshed in reverse; the four maps equal after
      each sweep on 4 campaign levels and a network map (10/10). `--mutate` (a blocked cell keeps its
      `(x−1, y−1)` bit) fails 5; clearing a failed footprint's bit fails 5. `--verify-diff`: 2 cases;
      dropping any of the three neighbour-corner sets fails the second.
  - [x] **2.1c Cell chains** — `0x423cd0`, `0x4253ec`, `0x425210`, `0x424fa8` (`0x423e58` is
    ported with 2.1a).
    - **Done (2026-12-10):** `source/ww1/core/cell_chains.{hpp,cpp}`: `in_cell`, `unlink`, `link`,
      `rebuild` over a writable `ww1::Memory`; link and unlink call the 2.1b refreshes. The rebuild's
      malloc'd list (`0x45ea50` prepends, `0x415dec` frees) is a vector: it leaves no game state.
      Quirks kept: an unlink that does not find the thing copies its next into thing 0; a tail link
      stops at the first type 1/3/4 member and drops the rest of the chain; linking a thing that is
      already its cell's head makes it its own next (an endless walk afterwards, in the original too;
      found by the check, LEVELS.DAT 11).
    - **Check:** `checks/ww1/check-chains.py`: per level a global list over all things, then queries,
      unlinks (also at cells the thing is not in), relinks, head relinks (rebuild) and direct rebuilds
      of multi-thing cells; every query and the final things, map, pass maps and list head equal on
      4 campaign levels and 2 network maps. `--mutate` (cars linked first) fails 1; the thing-0 copy
      mutation fails 6; the rebuild's relink order 3; the subtype-3 car skip 1. `--verify-diff`:
      2 cases (24 queries, 10 unlinks, 10 links on LEVELS.DAT 1).
  - [x] **2.1d Footprints and helpers** — `0x43b77c`, `0x44b99c`, `0x44a778`, `0x42b3c0`,
    `0x4562b0`, `0x42b344`, `0x424204`, event queue `0x426ef8`.
    - **Done (2026-12-10):** `source/ww1/core/things.{hpp,cpp}` (`link_2x2`, `link_house`,
      `unlink_house`, `race_of`, `scripted`, `set_unit_state`, `flag_op`, `add_event`); `Memory::w32`.
      Quirks kept: `0x426ef8` writes entry count+1, so the 0x2ee-th entry ends 9 bytes past the
      loader's 0x1a5e block; `0x42b344` tests `U.+0x25` bit 0 and ignores the result; `0x4562b0`
      compares only the low 16 bits of the thing. The full-queue message `0x80000449` goes to a
      `MessageSink` (the reporter `0x41051c`; its text from RES.000 `0x449` is the front end's).
    - **Check:** `checks/ww1/check-things.py`: per level houses unlinked and relinked, cars and type-4
      things unlinked from 4 cells and relinked by `0x43b77c`, races of every live thing and of
      subtypes 0–255, script-table entries, unit states, flag operations (twice), events through the
      queue's overflow; equal on 4 campaign levels and 2 network maps. `--mutate` and 10 more mutants
      (one per routine branch) fail 4–6 levels. `--verify-diff`: 2 cases (races 0–255; houses and
      events on LEVELS.DAT 1).
  - [x] **2.1e Allocators and cars** — `0x43c664`, `0x42d9d4` (both overrun by design),
    `0x446dcc` (draws rand), `0x43c590`, `0x43fb08`, `0x42421c`.
    - **Done (2026-12-10):** `source/ww1/core/cars.{hpp,cpp}` (`free_car`, `free_unit`,
      `thing_position`, `settle`, `park_car`, `make_car` with a `WatcomRand`). Quirks kept: the
      free-car search ends at car 101, and cars 100 and 101 are the first bytes of the unit table; the
      free-unit search ends at unit 256, and units 255 and 256 are the thing map's first words, which
      it zeroes when they read 0; a subtype-3 car is parked before its record's `+0x15` is written,
      so it reads the old one; a car number of 100 or more zeroes the thing and leaves it in its cell
      chains.
    - **Check:** `checks/ww1/check-cars.py`: per level 18 things made cars (cars, units, subtypes 3 and 4
      written in), free-car queries between them, parks and placements, the car and unit tables
      filled to their overrun ends, cars 100 and 0x150, two rand draws after; answers and final
      state equal on 4 campaign levels and 2 network maps. `--mutate` (rand for subtype 3) and 9 more
      mutants fail; two survive: zeroing a free unit's first word (equivalent, it is 0) and swapping
      two of the four unlinks (no effect in this data). `--verify-diff`: 2 cases (LEVELS.DAT 1).
  - [x] **2.1f Boarding and ownership** — `0x43c008`, `0x43a678`, `0x43b89c`.
    - **Done (2026-12-10):** `source/ww1/core/boarding.{hpp,cpp}` (`board`, `stow_unit`,
      `change_owner`). Quirks kept: when the thing leaving a player is its first list's tail,
      `0x43b9f8` stores the new tail in the second list's tail (`P.+0x7d`), leaving `+0x79` stale, so
      the next append links the departed thing; the owner flag (`T.+0x10` bit 31) reads player
      to−1's byte `+0x72` (player −1's for `to` 0); `0x43a678`'s state tests for 2 and 3 after
      `== 0x6b` never hold.
    - **Check:** `checks/ww1/check-boarding.py`: per level the local player, `[0x61254c]` and `+0x72`
      bits set; every live thing given to a player from −1; heads, tails, a tail's predecessor and
      middles moved (to the same player, to 12, to −1, to 0), the newcomers moved on again; units
      chained through `+0x47/+0x49`, given states 0, 2, 3, 5, `0x6b`, and seated in cars (one busy,
      one of subtype 4) or stowed; answers and final state equal on 4 campaign levels and 2 network
      maps. `--mutate` (the tail quirk fixed) and 17 more mutants fail. `--verify-diff`: 2 cases
      (LEVELS.DAT 11).
  - [x] **2.1g Carry-over** — `0x469474`, `0x469884`, `0x426cfc`, `0x424264`, `0x44b910`.
    - **Done (2026-12-10):** `source/ww1/core/carry_over.{hpp,cpp}` (`free_house`, `new_thing`,
      `new_item`, `restore_unit`, `place_carried`). Quirks kept:
      - The new-thing search ends at things 0x800 and 0x801, past the table (`0x5424a0`,
        `0x54251c`).
      - The free-house search ends at house 200, which is thing 0's first word.
      - A new thing sets `T[head].+0x4b` even when the list is empty, so thing 0 gets it.
      - `0x469474` stores the slot number in the source record's `+0x53`, keeps `T.+0x18` from the
        carried record, and sets `T[0].+0x10` bit 5 when an item cannot be made.
      - `0x469884` erases surplus placeholders but leaves them on the global list.
    - **Check:** `checks/ww1/check-carry.py`, per level:
      - campaign state is built from the level's own unit and thing records, with marked and
        unmarked item subtypes;
      - new things of types 0–9 and two items are made, then units are marked `0x59`–`0x65`;
      - `0x469884` restores the marked units, then `0x469474` runs directly in modes 0 and 1;
      - the slots are emptied and `0x469884` runs again, which erases;
      - finally the house and thing tables are filled to their overrun ends.
      Answers and final state are equal on 4 campaign levels and 2 network maps. `--mutate` (`T.+0x18`
      cleared on restore) and 15 more mutants fail. Building this check found a bug in the check's
      own campaign blob (it assigned into a slice copy), which the mutants exposed. `--verify-diff`:
      2 cases (LEVELS.DAT 1).
  - [x] **2.1h `0x447058` phases 0–3** (stop at `0x448627`), single player and network.
    - **Done (2026-12-10):** `source/ww1/core/mission_startup.{hpp,cpp}`, `ww1::MissionStartup`:
      `phases_0_to_2` (`0x447058`–`0x447577`) and `phases_0_to_3` (through `0x448621`).
      - The routine's 0xa90-byte stack frame is modelled (`StartupFrame`): bytes it has written are
        known. A read of an unwritten byte, or an access outside the frame, is reported as unported at
        its instruction. Examples are `side[owner]` (never initialised), a side outside 0–3 indexing
        the four "taken" flags, and `[esp+0xa8c]` when `0x42b3c0` returns more than 3.
      - Kept quirks: the dead "seen" store for a car index of 0x60 or more lands inside `side[]`, and
        for unit 256 (type 8) on seen-houses[0]. An owner 0x5a–0x64 zeroes unit `+2` even for
        non-units, including unit 0. Units of subtype 8 and 9 become type 8. In network games the
        type-6 test reads dword `0x4b2770` (mission index −1).
      - The type-3 player list (`0x44857d`) cannot be reached: `0x446dcc` always zeroes the owner.
      - `0x4157a4` (it removes `WM_MOUSEMOVE` messages only) is a caller-supplied `pump`. The error
        reporter that `0x426ef8` calls at 750 events is surfaced as unported at `0x41051c`.
      - Fixed against the outline: the player number goes to `P.+1`; class 0xc sets `U.+0x27` only
        when `UT.+0x12` > 0.
    - **Check:** `checks/ww1/check-startup.py` runs the original with `0x448627` patched to jump back
      into the guest, which dumps the state, the frame and two rand draws. It covers:
      - 4 campaign levels (missions 0 and 3, the latter with check-carry's campaign state; the
        restored hero is class 1 for player 1, two carried units have subtypes 2 and 0xa);
      - 2 network maps with slot tables and both values of `[0x61254c]` and `[0x612765]`;
      - synthetic cases: orphan units, things moved off their chains, stale class links, a
        placeholder owner, units with record 0xfe, subtypes 0, 0x34 (scripted), 0x38, 0x42, 0x43,
        0x46, and things made type 5 subtype 5, type 6 kind 5 and type 8.

      State, known frame bytes and rand are equal on all 6 (stopped at `0x448627` then; 2.1i moved
      the stop to the end). `--mutate` fails, as do 76 of 79 mutants across phases 0–3. Three mutants survive:
      - the car-list append (unreachable);
      - type 6's `r%100 > 50` boundary (needs a draw of exactly 50);
      - the mission-level 0x38 at (1, 0x49) case.

      `--verify-diff`: 4 cases (LEVELS.DAT 11, phases 0–2b and 0–3).
  - [x] **2.1i Phases 4–7** (stop at `0x44898f`): `check-startup`.
    - **Done (2026-12-10):** `ww1::MissionStartup::phases_0_to_7`, the whole routine:
      - phase 4: units seated in the car on their cell (`0x423e58`, `0x43c008`, `0x43b89c`,
        `0x42b344`), carried things marked off the map;
      - phase 5: every thing-map word `&= 0xf800`;
      - phase 6: the global list's `+0xe` cleared;
      - phase 7: the list relinked through table `0x447038`.

      Register use checked: `0x43c008` does not save EDI but never writes it; `0x43b89c` never
      writes EBP. Equivalent here: phase 4's unlink of a seated unit, since phases 5–7 rebuild the
      chain and relink the car on that cell.
    - **Check:** `checks/ww1/check-startup.py` stops at `0x448983`, where the frame is released (the
      `ret` at `0x44898f` would lose it). Added synthetic cases: `U.+0x23` bits 0x1000/0x2000 on
      every unit, and a house whose record names an unused unit carrying a thing. Results:
      - equal on the 6 default runs and on `--all`: 42/42, every campaign level, player 1's side
        0, 1, 2 and 3 in 8, 9, 10 and 10 levels, plus the 2 network maps;
      - 23 of 24 phase 4–7 mutants fail; the survivor is the equivalent unlink;
      - `--verify-diff`: 2 more cases (LEVELS.DAT 11, phases 0–7).
  - [x] **2.1j `0x448fe0`** (the loader's next call): class-0xb unit kinds into `0x57f1b0`.
    - **Done (2026-12-10):** `ww1::list_kinds` (`0x448fe0`) and `ww1::kind_list_skips` (`0x451918`)
      in `source/ww1/core/mission_startup.{hpp,cpp}`. The search starts at thing 0. Its skips for
      subtypes 6, 8 and 9 cannot fire after `0x447058`: phase 2 makes subtype-6 units cars and
      phase 3 makes subtypes 8 and 9 type 8.
    - **Check:** `checks/ww1/check-startup.py` runs it in the guest after the stop, as the loader does,
      and dumps `[0x4b48c4]` and `0x57f1b0`. Lists of 2–5 kinds, equal on all runs. Mutants of
      the class, bit 7, the cap, the duplicate test and the subtype-2 and 4 skips fail. The
      subtype-6/8/9 skips and the start at thing 0 (thing 0 is empty) survive. `--verify-diff`:
      1 case (LEVELS.DAT 11: 3 kinds, 7, 3, 0xa).
  - [x] **2.1k The rest of mission start, with the AI headers, for the gate.** Neither `0x447058`,
    `0x448fe0` nor the loader writes the AI blocks. These are 0x7628-byte blocks (stride from the
    `imul` at `0x490988`), with fields from `0x587b09`. The work happens in the loader's caller
    `0x41f64c` (V, read 2026-12-11), after its call at `0x41f836`, in this order:
    1. `0x440160`, `0x43fcfc`, `0x42a324`, `0x415f1c`, `0x42a1bc`;
    2. `0x42a450` (if `[0x4b266d]`), `0x4216fc`, `0x41913c(1)`;
    3. `P[1].+0xa` from table `0x4b28c4`, indexed by `[0x4b342e]` and the mission;
    4. `0x455f38(local)`;
    5. the per-player starting values from list `0x4b2964` (records of 0x10 bytes, matched on
       `0x4b2774[P[1].+0][mission]`) and `0x4b2824`;
    6. if `[0x4b2663]`: `0x457920(k, 0, 1, 0)` for k = 0..12, then `0x457920(0, 1, 1, 0)`;
    7. `0x46060c` (8,968 instructions) if `[0x4b2666]`;
    8. `P[1].+0x72` bit 2 set and bit 3 cleared, `0x455f38` for players flagged 8;
    9. in network games instead `0x4578bc(k)` for k = 0..12 and `0x4270d0(P.+0x70)`, then
       `0x457920(0, 1, 1, 0)` and `0x41f4e8(1)`;
    10. `0x48977c`, `0x47ad88`.

    Split (2026-12-11, static; the check for each stops `0x41f64c`, the mission start, at the
    sub-task's end and compares state). `check-startup` so far starts at the loader, so it skips
    the prologue clears in 2.1k1:
    - [x] **2.1k1 Prologue and post-load clears.** Covers:
      - `0x41f64c`–`0x41f836`: srand from `0x410988` (single player) or `[0x4b2650]`;
        `0x422098` and `0x47c854` in network games; the per-player clears for all 12 players
        (words `+0xe`, `+0x10`, `+0x6c`, `+0x6e`, `+0x70`, `+0x77`…`+0x85`, `+0xbf`, `+0xc1`,
        `+0xc3`; dword `+0x66`; `+0x72 &= 0xdc`; the class-list heads and tails `+0x87 + 4c`,
        c = 0..13; bytes `+0x12..+0x18`, `+0x19..+0x1e`, `+0x1f..+0x65`);
      - after the loader: the `[0x4b342e] == −1` error (`0x8000044c`), the `0x4b2640`… words,
        `0x440160` (0x5a bytes at `0x544016`), the 0x168 bytes at `0x4da378` and 8 at
        `0x4da4e8`, `0x43fcfc(0x800100e9 + 4·side)`, `0x42a324` (the 96×96 bitmap `0x544d10`
        via `0x42a2c4` → `0x424e4c`);
      - the ground-code pass over the thing map (`0x41f8cf`–`0x41f9ad`).

      The screen calls (SetCursor, `0x413fc8`, `0x41468c`, `0x414588`, `0x41191c`, `0x413eb8`,
      `0x413ff8`) go behind an interface for `source/ww1/sdl3`.
      - **Done (2026-12-11):** `source/ww1/core/mission_start.{hpp,cpp}`: `clear_player_tallies`
        (`0x41f6a2`–`0x41f7ae`) and `reset_after_load` (`0x41f83b`–`0x41f9ad`) with
        `reset_44_globals` (`0x440160`), `select_side_resource` (`0x43fcfc`, through
        `ww1::Resources`), `build_coarse_map` (`0x42a324`), `coarse_open` (`0x42a2c4`) and
        `open_ground` (`0x424e4c`).
        - `0x410988` returns the dword `[0x4c29ec]` (the seed for srand); `0x47c854` is sound;
          `0x413fc8` and `0x413ff8` count cursor hides; `0x41191c` sets a palette. None of them
          writes game tables.
        - The srand step, the network calls and the screen calls are left for the 2.1 gate's
          driver of `0x41f64c`.
        - Quirk kept: the ground pass can move a cell twice. Codes 3–5 and 9–0xb lose 3, then
          codes 2 and 8 (5 and 0xb before) gain 2. Its test for codes 3 and 9 after the first
          step can never hold.
      - **Check:** `checks/ww1/check-mission-start.py` runs `0x41f64c`'s own two stretches after the
        loader, each end patched to jump back. Setup: archive 1 is a small image of RES.001's
        table and entries; the player blocks, `0x4b2640`, `0x4da378` and the bitmap are filled
        with a pattern; 32 cells get every ground code with high index bits. Results:
        - equal on 4 campaign levels (sides 0–3) and 2 network maps;
        - `--mutate` and 23 of 24 mutants fail; the survivor is the never-true test above;
        - `--verify-diff`: 1 case (LEVELS.DAT 11, side 1, from the port's loader).
    - [x] **2.1k2 `0x415f1c`** (the four pass maps via `0x425568`, `0x43cae4`, `0x481778`),
      **`0x42a1bc`** (it only zeroes `0x556410`, 0x480 bytes), and the `[0x4b2768]` choice by
      mission level (`0x41f9bd`–`0x41fa43`).
      - **Done (2026-12-11), all but `0x481778`:**
        - `ww1::rebuild_pass_maps` (`0x415f1c` up to `0x416086`) and `ww1::footprint_open`
          (`0x43cae4`), both in `core/pass_maps`.
        - `ww1::clear_556410` and `ww1::pick_level_resource` in `core/mission_start`.
        - Quirks kept:
          - `0x43cae4` tests byte +0 of `T[mover]` (the subtype, not the type) for its
            "house" path. For the negative movers it reads before the table, in the house table
            (`T[-6]` is `0x5041b8`, `T[-3]` is `0x50432c`).
          - Mover −5 gives 1 for two or three open cells and 0 for four.
          - The footprint's x + 1 and y + 1 can be 192. The chain scan then reads the next row,
            or past the map into the house table.
        - Mover −1 and −5 paths and the car count are not reached from `0x415f1c`. They are
          checked only through equivalence: mutants of the ground tests and the car count
          survive, because mover −2 needs four cells of ground `0xf000` anyway.
      - **Check:** `checks/ww1/check-mission-start.py` now runs to `0x41fa43`, with the call of
        `0x481778` at `0x416086` patched out. Pokes:
        - a unit in unit state 2 and a house thing, each alone inside 3×3 water;
        - `T[-3].+0` = 1 in three runs;
        - player 1's side and the mission index for levels 3, 4, 0x1a and 0xe;
        - patterns on the maps and on every byte the steps clear.

        Results: equal on 6 runs; `--mutate` fails 6; every non-equivalent mutant fails.
        `--verify-diff` has 1 case (LEVELS.DAT 11, mission level 3 → `0x800100b3`).
        check-pass-maps is unchanged (10/10).
      - [x] **2.1k2a `0x481778`** (done 2026-12-11): `source/ww1/core/region_map.{hpp,cpp}`,
        `ww1::build_region_maps`, called at the end of `rebuild_pass_maps` as `0x415f1c` does.
        Outline: `docs/ww1/region-map-481778.md`, now checked. It covers the region fill
        (`0x480fc4`, `0x480f6c`, `0x480ed4`, `0x480ab0`, `0x4808c8`, `0x4809bc`, `0x480850`,
        the merge list), the obstacle fill (`0x4811f4`, `0x48106c`, `0x481130`), the bridge
        spans `0x47fb80` and `0x47f9ac` with `0x424024`, which is ported for type 5 only (other
        types report `0x4240d7`).
        - The merge list keeps the labels in a vector; heap nodes are not modelled.
        - The obstacle fill recurses without a bound, as in the original. Whether a level
          overflows WW.EXE's 64 KiB thread stack is unknown.
        - **Check:** `checks/ww1/check-mission-start.py`, without the `0x416086` patch, dumps
          `0x5e1dd0`–`0x612490` and `[0x4ba48c]`. More pokes:
          - type-5 subtype-5 things on water, on land, and with flag 0x20, their footprints
            pointing into another region;
          - a 40×40 block of 400 one-cell regions in two runs, for the label saturation;
          - type-4 pieces: on a north shore, an east shore, two stacked in open water, and on a
            2×2 pond inside land.

          Results: equal on 6 runs. 25 of 27 mutants fail; the two survivors are equivalent.
          `d_nclamp`: a clamped neighbour is always a real neighbour or the seed. `s_all`: four
          water corners and the cells beyond them are one water region.
          `--verify-diff` covers it (LEVELS.DAT 11; a depth limit of 100 fails it).
    - [x] **2.1k3 `0x42a450`** (`0x545190` via `0x42a578`), **`0x4216fc`** (terrain `0x4d5b78`,
      thing map, `0x5425xx`, via `0x42a0d8`), **`0x41913c(1)`** (view and camera; 7 callees,
      some may be screen-side).
      - **Done (2026-12-11):**
        - `ww1::clear_4b274c` (`0x41fa43`–`0x41fa5b`).
        - `ww1::draw_minimap` (`0x4216fc`), drawing into a `Surface8` the way `core/draw`
          does. Quirk kept: the terrain index (bits 2–5) runs past the 8-byte base set
          `0x4da4e0` into `0x4da4e8`. The Lock and Unlock results it stores at `0x5425b4`
          are not modelled.
      - **Rendering paths:**
        - **`0x42a450`** runs only when the reveal-map cheat byte `[0x4b266d]` is set. It is
          toggled by command `0x2f3a` at `0x421b42`, 0 in WW.EXE, and cleared by `0x422098`.
          It explores every coarse cell through `0x42a578`, which recodes ground, sets
          `0x556410` bits, writes minimap pixels through the surface lock and calls
          `0x4185f0`/`0x47bc68`. The port reports it unported at `0x41fa56`. Its port
          belongs with the fog and minimap (TASKS 3.1).
        - **`0x41913c(1)`** is the terrain view redraw. It draws tiles through `0x4138b0`
          and ground overlays through `0x419880`, sets the clip rect `0x4c2120`–`0x4c212c` through
          `0x414a54`, and saves the drawn camera (`[0x5440e5]`/`[0x5440e4]`) in
          `[0x4b272a]`/`[0x4b272c]` for the scroll redraws `0x418764`–`0x418ebc`. It zeroes
          `[0x4b2672]` and restores it. The campaign screen now implements this path
          (TASKS 6.1). The isolated level 11 fixture still uses a screen double.
      - **Check:** `checks/ww1/check-mission-start.py` now runs to `0x41fa60`. A stand-in
        DirectDraw surface at `[0x54252c]` provides Lock and Unlock, with pitch 0x80. The
        check then calls `0x4216fc` again over a patterned `0x556410`, with terrain words
        poked to every base-set index 0..15.
        - Equal on 6 runs; the 8 minimap mutants fail.
        - `--verify-diff` covers it: the minimap CRC (a colour-table mutant fails it) and the
          cheat byte's `0x41fa56` report.
    - [x] **2.1k4 Player starting values** (`0x41fa6a`–`0x41fb65`): `P[1].+0xa` from `0x4b28c4`,
      `0x455f38(local)` (it uses `0x424204` and `0x426ef8`), list `0x4b2964` and `0x4b2824`.
      - **Done (2026-12-11):** `ww1::player_start_values` (`0x41fa6a`–`0x41fb65`) and
        `ww1::release_player_thing` (`0x455f38`).
        - `[0x4b66ec]` == 1 leaves at once for `0x41fbf1` (2.1k5).
        - Campaign mission 0 or network mode 2: `P[1].+0xa` = `[0x4b28c4 + 0x28·side +
          4·mission]`. Another campaign mission leaves it alone. Mode 2 has mission −1, so the
          read lands at `0x4b28c0`.
        - The list `0x4b2964` (160 entries of {level, player, v, w}, up to `0x4b3364`) sets
          `P[player].+2`, `+6` and `+0xa` where the level matches.
        - Then `P[1].+2` = `+6` = `[0x4b2824 + 0x28·side + 4·mission]`.
        - `0x455f38` clears bit 0x8000 of the player thing's `T.+0x14`, queues event 0xf
          (delay 0x1e or 0x180 by `[0x4b2661]`) and zeroes `0x57f1ec + 4·T.+0x18`.
      - **Check:** `checks/ww1/check-mission-start.py` runs a third stretch, from `0x41fa6a`
        (skipping the view redraw) to `0x41fb65`, with `0x41fbf1` also patched. Setup:
        - a house thing goes in the local player's `P.+0x70` between the stretches, with
          `T.+0x14` = `0x5a5e9a5d`;
        - a pattern over `0x57f1ec`;
        - `[0x4b2661]` set in three runs;
        - mode 2 in one network run, and a seventh run on mission 0.

        Results: equal on 7 runs; all 13 mutants fail. `--verify-diff` covers the stretch;
        a list mutant fails it.

    - [x] **2.1k5 AI blocks:** `0x457920` (263 instructions; calls `0x42c75c`, `0x47846c`,
      `0x4938c8`), `0x4578bc`, `0x4270d0` and network `0x41f4e8`; the 0x7628-byte blocks from
      `0x587b09` and `0x580a80`.
      - **Done so far (2026-12-11):**
        - `ww1::reset_ai_block` (`0x4578bc`): clears `P[k].+0x72` bit 8 for k 1–8, zeroes block
          `0x580a80 + 0x7628·k` and sets its `+4` = 0xff.
        - `ww1::remove_release_events` (`0x4270d0`, in `core/things`): removes the kind-0xf
          queue entries whose thing word % 0x800 is the thing, using memmove `0x49a800`, and
          writes the count back as a dword.
        - `ww1::clear_4b99e0` (`0x47ad88`, the 2.1k7 tail).
        - **Check:** `checks/ww1/check-ai-reset.py`, on 2 campaign levels and 1 network map. It
          patterns blocks 0, 3, 8 and 9, and appends queue entries covering aliases, other
          kinds, consecutive matches and the last two. Results: equal on 3; `--mutate` and
          8 mutants fail. `--verify-diff` covers it (LEVELS.DAT 11).
      - **Open:** `0x457920`. Its static outline is `docs/ww1/ai-block-457920.md` (2026-12-11).
        No rand anywhere in its closure; no heap list outlives a call. The port follows its
        §10 split:
        - [x] **2.1k5a** Pure predicates and costs: `0x478ed0`, `0x479040`, `0x42b958`,
          `0x42bc5c`, `0x47945c`, `0x47951c`, `0x47966c`, `0x4795f0`, `0x474ad8`,
          `0x474b70`, `0x4513bc`, `0x478b00`, `0x478cf0`, `0x478d70`. Checked by direct calls
          over seeded states.
          - **Done (2026-12-11):** `source/ww1/core/ai_block.{hpp,cpp}`, ported from the
            instructions; the outline was used only as a guide. The port keeps:
            - the unsigned cost-against-money compare (`0x42bc5c`);
            - `0x42b958` ORs its bits into the caller's whole EBX;
            - side > 3 in `0x474b70` keeps the caller's EDX;
            - `0x478ed0` b = 5, 6 give `side ^ side`;
            - the `0x42bc5c` supply division truncates. Its divisor table is constant;
              a zero divisor is reported as unported at `0x42bcb7`.
          - **Check:** `checks/ww1/check-ai-predicates.py`. It runs 1,200 (now 2,400) direct calls per level
            (LEVELS.DAT 11 and 21, and a network map) in chunks of 250, after randomized
            pokes (players, acyclic class lists, things, units, unit types, action records,
            cost tables, mode globals). Results: equal on all 3,600; `--mutate` fails.
          - **Mutants:** 64 of 65 fail. The survivor is equivalent within the modelled range:
            `0x42bc5c` with a type of 0x8000 or more would index `0x42b958`'s table past
            0x5b0000.
          - **`--verify-diff`:** the `--grid` case, with 3,612 calls on LEVELS.DAT 11 and
            CRC `0xd4e0bab4`; a mutant fails it.
          - **Probe quirk:** LEVELS.DAT 40 does not load under the probe (MessageBoxA).
        - [x] **2.1k5b** Site search: `0x479a0c` with `0x4796e8`, `0x44c208`, `0x423520` and
          `0x4911b8` (the last only reads; its result is discarded).
          - **Done (2026-12-11):** `ww1::find_site` and friends in `core/ai_block`. The
            4-byte heap block is modelled as a returned `Site`; `0x41056c` stops on failure,
            and the caller frees the block at once. The port keeps:
            - the ring order (rows yl then yh, then columns xl then xh);
            - repeated probes at clamped edges;
            - "the last fallback wins";
            - the owner re-read for the record writes;
            - the cached path (table `0x4799f4`: subtypes other than 1–5 use record 0).
          - **Check:** `checks/ww1/check-ai-site.py`, on 3 campaign levels and 1 network map
            (about 800–970 calls each). It sets up:
            - foundations and HP edges;
            - units at work through events (including the last entry);
            - 0xe800 cells, and walled or open windows (no site; fallback);
            - house footprints on open ground;
            - cars with `T.+0x10` bit 1;
            - edge columns;
            - the cached path.

            Results: all equal. `--mutate` (first fallback kept) fails 3 of 4. 33 of 34
            mutants fail; the survivor is equivalent: an off-map right edge also ends in
            0x80 through the column test. `--verify-diff`: the `--grid` case (280 calls,
            CRC `0x77cf79aa`); a probe-order mutant fails it.
        - [x] **2.1k5c** Group pick: `0x47a0bc`, `0x44aacc`, `0x44b4ec`, `0x44b470`. `0x44b4ec`
          brings in `0x48198c` and `0x4820a8`, outlined in `docs/ww1/site-search-48198c.md`
          (2026-12-11). Their port split:
          1. the helpers;
          2. the graph search `0x4804f4` + `0x48034c`, whose heap lists are freed within
             each call;
          3. `0x48198c`;
          4. the step cost `0x47d4e8` (x87 `sqrt`);
          5. `0x482024` + `0x4820a8`.
          - **Done so far (2026-12-11):** `ww1::pick_worker` (`0x47a0bc`),
            `house_of_category` (`0x44b470`) and `build_blocked` (`0x44aacc`) in
            `core/ai_block`. The port keeps:
            - `0x47a0bc`'s EAX upper half (the `0x7c·x` of the last link read);
            - its writes into the found thing's owner block, while the slot clear stays in
              `G[k][c]`;
            - `0x44aacc`'s locks, read from the instructions: side 2 clears 0x100 for subtype
              0x22 whatever the category, and sides 1 and 3 re-read the side byte.
          - **Check:** `checks/ww1/check-ai-predicates.py` now also compares memory after each
            chunk, and runs 2,400 cases per level, weighted toward these routines. Results:
            equal; 37 of 38 mutants fail. The survivor is equivalent: `0x47951c` already
            rejects off-map things. `--grid` / `--verify-diff`: 3,840 calls, CRC
            `0x1401d51a`; a `0x47a0bc` mutant fails it.
          - **Region connectivity (2026-12-11):** `ww1::cells_connected` (`0x48198c`),
            `regions_linked` (`0x4804f4` + `0x48034c`, host containers for the heap lists; a span
            label above N is reported unported at `0x480456`, the dangling path at `0x48047b`) and
            `span_start_label` / `span_end_label` (`0x47faa8` / `0x47fb14`) in `core/region_map`.
            **Check:** `checks/ww1/check-region-link.py`. The original builds the region maps (`0x481778`)
            after the loader; pokes add bridges, cars and type-5/5 things at chain heads, spans in
            label groups (a chain, node-0 joins, two-label components, labels past N, overlaps, a
            0xffff box), obstacles and unlabelled cells; a guest loop runs ~2,500 calls per level,
            restoring the malloc stand-in after each. Results: 4/4 levels equal, and the region area
            after the calls is equal too. `--mutate` (node 0 dropped) fails 3 of 4.
            35 of 38 mutants fail; the 3 survivors are equivalent (an undirected graph, and the
            queue discipline only changes heap traffic). `--verify-diff` case `region link`:
            10,826 calls, CRC `0x811d36ef`, from the port's own region maps; a mutant fails it.
          - **Walk cost (2026-12-11):** `ww1::walk_cost` (`0x4820a8`), `direction_to` (`0x427970`),
            `passable_for` (`0x482024`), `step_cost` (`0x47d4e8`: sqrt × the double at `0x4b1944`,
            chopped as `0x49b764` does, NaN → `0x80000000`) and `middle_ground` (`0x424e94`) in
            the new `core/walk_cost`. A step from a cell off the map reads the thing map outside its
            bounds in the original. The port reports that read unported, at `0x424e6c`.
            **Check:** `checks/ww1/check-walk-cost.py`. The original runs `0x415f1c` after the loader;
            pokes add mixed ground codes, type-5 things of subtypes 0–5 at chain heads (mostly on
            other ground), U.+0x1d 0..10 and beyond, and a subtype-4 unit. `0x427970` and `0x482024`
            are called through pointer stubs. Results: 4/4 levels equal (about 2,500 calls each);
            `--mutate` (round, not chop) fails 4. All 42 mutants fail, after 2 equivalent mutants
            were dropped. `--verify-diff` case `walk cost`: 13,913 calls, CRC `0x91091382`; the
            round mutant fails it.
          - **Reachable house (2026-12-11):** `ww1::reachable_house` (`0x44b4ec`, `ret 4`) in
            `core/ai_block`. The port keeps:
            - the found flag, which is never reset across houses;
            - the 16-bit signed footprint bounds;
            - the unsigned-word Chebyshev compare;
            - EAX's upper half (`0x7c` × the house before the one returned).
            After the loader the house lists at `P.+0x7f` are empty, because mission start fills
            them. The check therefore links each owner's houses in index order, and the verify
            case does the same.
            **Check:** `checks/ww1/check-ai-house.py`. The original runs `0x415f1c` after the loader;
            pokes add houses at 0 HP, entrances on closed ground, cut-off regions, closed cells
            around entrances, units on entrances and obstacles. Calls come from points around
            houses, on cars and 5/5 things, and at equal distances from two houses. A guest loop
            pushes `force` and restores the malloc stand-in. Results: 4/4 levels equal;
            `--mutate` (ties to the last house) fails 3 of 4. 18 of 22 mutants fail; the
            survivors are reported, not claimed equivalent:
            - `0x48198c`'s argument order, which only matters for differently labelled cells
              decided by the car or bridge logic;
            - the footprint's last row and column, which only matter when every footprint walk
              fails;
            - the entrance's `0x425568` flag.
            `--verify-diff` case `ai house`: 714 calls, CRC `0x571dc6a0`; the tie mutant fails it.
        - [x] **2.1k5d** Evaluator: `0x47a32c` with `0x4793c8`, j 0..38.
          **Done (2026-12-11):** `ww1::evaluate_action` / `evaluate_actions` in `core/ai_block`,
          ported from the instructions. They keep:
          - the side masks from jump tables `0x47a2fc`/`0x47a30c`/`0x47a31c` (side > 3 → 0);
          - j 6..10's type word at `0x4b79ec`;
          - unsigned price compares against money minus the pending cost;
          - the count test `n <= (h + 1)·r`;
          - for j 0..5: the class-3 walk after a 0x10000, the `G` reset `R` and the `R2` clear
            (`B.+0x708a` bits and the 35 slots);
          - j 32's ignored `0x44b4ec`;
          - j 37's EDX = k − 1;
          - `0x4793c8`'s EAX (the j 38 byte).
          **Check:** `checks/ww1/check-ai-evaluate.py`, over 6 levels × 2 seeds. Levels 31, 40 and 44
          stop in the loader under the probe. After the loader and `0x415f1c` it:
          - links house lists and class lists from each owner's things;
          - places most units on the map (the loader leaves `T.+0x10` bit 7 clear);
          - varies sides, money (including exact prices), upgrade bits and masks, built houses,
            counts, records and pending actions, slots, worker subtypes, special units and
            house categories 3–5;
          - sets up the class-3 walk;
          - adds k = 0 calls.
          About 1,050 calls per run go through a guest loop, comparing results and memory after.
          The previous full rerun caught 57 of 76 mutants on 14 matching fixtures. A later
          targeted rerun matched all 15 baseline fixtures and caught one additional survivor,
          `e_j11`. The directed LEVELS.DAT 11 fixtures
          also exercise action 12 with an empty class-2 list (`n = 0, h = 3, r = 1`) and action
          37 for player 1 on side 4. The action 12 fixture returns 0 in WW.EXE and the port,
          and 1 if the `n <= 0` test at `0x47a4aa` is removed. The action 37 fixture returns
          1 in WW.EXE and the port, and 0 with the `e_37e` mutant. The original keeps
          EDX = `k - 1` for side 4, where class 0 contains a ready unit and class 1 is empty.
          With one eligible class-2 worker (`n = 1, h = 3, r = 1`), actions 11 and 12 return
          `[0, 1]` in both WW.EXE and the port. Removing the action-11 branch at `0x47a499`
          yields `[1, 1]`. Final mapped memory still matches.
          Rerun selected mutations using the command in `docs/ww1/handoff.md`.
          The following 18 mutations survived the previous full run and remain unverified
          against the additional action-11 fixture:
          - `e_k0`: k = 0, where `G[0]` gets the same writes either way;
          - `e_who2`, `e_rne`: the class-3 walk's EAX and `r` test;
          - `e_sitef`, `e_slots`, `e_force`: a site search failure, the 35th slot and `force`;
          - `e_m22`, `e_m24`, `e_s4`: side masks and side 4;
          - `e_22b`: j 0x22's second count byte;
          - `e_upr`, `e_t23`, `e_tcs`, `e_pend`: upgrade price ties, the j 0x23 table,
            signed cost words and halved pending cost;
          - `e_20c`, `e_20t`, `e_21h`: deeper j 32/33 paths;
          - `e_37z`: j 37's zero-thing test.
          `--verify-diff` case `ai evaluate`: 328 calls, CRC `0xe0cdd5b9`; a mutant fails it.
        - [x] **2.1k5e** Thing creation: `0x42c75c` (players 9 and 11).
          **Done (2026-12-11):** `ww1::create_thing` in `core/carry_over` (`ret 0xc`). The port
          keeps the original's order:
          - the cell link (`0x425210`) runs while `T.+4/+6` are still 0;
          - the unit-type fields go to the unit read before anything changes;
          - `T.+0x10` bit 31 comes from the local player or `P.+0x72` bit 3 with `[0x61254c]`;
          - the `P.+0x72` bit 5 bonus;
          - appends to the unit list and to class list `UT[T.+0].+0`.
          The return is `0x424264`'s EAX. With no free thing the original posts a message through
          `0x4183cc`; the port reports that unported at `0x42ca94`.
          **Check:** `checks/ww1/check-create-thing.py`. After the loader and `0x415f1c`, pokes set
          `U.+2`, `[0x4b342c]`, `[0x61254c]` and `P.+0x72` bits, and seed unit and class lists. A
          guest loop pushes y, b14 and owner. It makes 300 calls per run (kinds 1..8, all subtypes,
          the map edge, owners 0..13) and compares the results and memory after. Results: 4/4 runs
          equal; `--mutate` (`[0x61254c]` ignored) fails 2. 40 of 44 mutants fail. Three
          survivors are equivalent: `0x424264` zeroes the record (the two link-field clears), and
          its EAX has no upper half. The fourth is the no-slot path, which is not reached.
          `--verify-diff` case `create thing`: 96 calls, results CRC `0xe83497e4`, things, units
          and players after; a `U.+0x1d` mutant fails it.
        - [x] **2.1k5f** The `0x457920` wrapper with `0x47846c`, `0x4938c8` and the network walk.
          Checked over the 14 mission-start calls, with zeroed and seeded blocks.
          **Done (2026-12-11):** `ww1::setup_ai_block` (`0x457920`) and `set_ai_profile`
          (`0x47846c`) in `core/ai_block`. Their order:
          - S1: the six groups, slots of `G[ROW[g].c]`, slot 0 included;
          - S2: `B.+4` = k, then the profile and the evaluator;
          - S3: clears and −1 fills;
          - S4: `P.+0x72` bit 3 set, bit 2 cleared, for k 1..9 and 11;
          - S5: players 9 and 11 get a new unit (`create_thing`) at (0, 0), unlinked again, with
            `T.+0x10` bit 5;
          - S6: the network retag of `P.+0x83`'s units;
          - S7: `0x4938c8`.
          It returns 0x7628 k.
          **Check:** `checks/ww1/check-ai-setup.py`. It uses the evaluator check's state, plus seeded
          block fields, `A.+5`, `P.+0x72` and unit lists, and players 9 and 11 without `P.+0x70`.
          `[0x4b66ec]` = 1 in about half the runs. The 14 mission-start calls come first, then 40
          random calls. Results: 12/12 runs equal (results and memory); `--mutate` (S4 for k 10)
          fails 12. 33 of 34 mutants fail. The survivor is equivalent: `ROW[g].c` = g, so S1 clears
          every group's slots in either order.
          `--verify-diff` case `ai setup`: 22 calls, results CRC `0x779050da`, blocks, things and
          units after; a `B.+8` mutant fails it.

        - `ww1::start_network_players` (`0x41f4e8`, 2026-12-11). For players 1..8 it
          clears bit 0x80 of `+0x72`, then acts on seat kind `0x61a150 + 14 i`:
          - 8 or 0x10: bit 4 set, bit 8 cleared; bit 0x80 set unless the player is the local
            player; then `0x455f38`;
          - 1: bit 8 set, bit 4 cleared; `0x457920(k, profile, byte 0x6127cd + 42 i, 1)`;
            then `0x455f38`;
          - other kinds: bit 0x10 set, bits 4 and 8 cleared.

          The profile is byte `d` = `0x6127cc + 42 i` of the routine's stack frame: d 0..3 index
          {4, 6, 5, 7} (`0x415958`), d 4..11 take bytes of the two other locals, and d ≥ 12 is
          reported unported at `0x41f59e`. After that, the first name record `0x612565`
          (stride 0x3c) with the seat's id gives `Q[k]` its name through strncpy `0x49a84d`,
          0x14 bytes, zero-padded.
          **Check:** `checks/ww1/check-network-players.py`, 18 runs (6 levels × 3 seeds). It varies
          seat kinds, profile bytes 0..11 (including out-of-table reads up to `0x4c193c`) and
          name records: matches in any slot, a repeated id, bytes after the terminator, and
          seeded destinations. Results: 18/18 equal; `--mutate` fails. 24 of 26 mutants fail;
          the two survivors are equivalent, because S4 of `0x457920` sets bit 8 and clears
          bit 4 again.
        - `ww1::start_network_ai`, `0x41f64c`'s instructions `0x41fbf1`–`0x41fc83`
          (2026-12-11). With `[0x4b2663]` set it calls:
          1. `0x4578bc` for blocks 0..12;
          2. `0x4270d0` for `P[1..12].+0x70`;
          3. `0x457920(0, 1, 1, 0)` and `0x41f4e8(1)`.

          Then, for each of players 1..8 flagged 8 with a zero `+0x70` word, it calls
          `0x41051c(2, 0x8000044c, player)`. `0x41051c` and `0x41094c` preserve EDX and ECX.
          A new `PlayerMessageSink` carries the player argument; when the player answers Yes,
          the routine returns 1, where the original exits the process.
          **Check:** `checks/ww1/check-network-ai.py`, 18 runs. It jumps into `0x41fbf1` with
          `0x41fc83` patched, and `0x41051c` is replaced by a stub that logs (level, player).
          It adds seeded bytes in blocks 0..12, release events for player 12 and others, and
          `+0x70` words of 0x100..0x300. Results: 18/18 equal (10 errors logged); `--mutate`
          fails; 8 of 8 mutants fail.
          `--verify-diff` cases `network players` and `network ai` cover the routine, the
          errors, and the blocks, things, units, player area and queue; a mutant fails each.

        `0x48977c` is not part of this task. Read 2026-12-11, it is the network start handshake:
        - it opens a wait notice with `0x413fc8`;
        - it sends packet 0x32 through `0x4868cc`;
        - it polls DirectPlay with `0x484db0`/`0x484af0`, marking seats that answer 0x32
          (byte +1 = seat) or 0x33 (matched on the `0x61a151` ids), and resends on 0x27/0x2e;
        - it re-sends 0x33 to silent human seats each `0x410988` tick, and gives up after 60;
        - it closes with `0x413ff8`.

        It moves to 6.5 Multiplayer.
    - [x] **2.1k6 `0x46060c`** (8,968 instructions; static outline in `docs/ww1/ai-start-46060c.md`).
      It is a per-scenario script: a 75-way switch with 40 cases, and no rand. Its order:
      1. heap and list helpers;
      2. the rectangle scan `0x45ec2c`;
      3. groups `0x42b314`;
      4. the trigger table `0x460174`/`0x460384`/`0x4603dc`/`0x460484` (50 slots at `0x5e0ae0`);
      5. `0x457920` (shared with 2.1k5; its callees need an outline first);
      6. the prologue and dispatch;
      7. the cases, one task per side.

      Its checks must compare lists by walking them, not by heap address.
      - **Done so far (2026-12-11), parts 1–3:**
        - **Heap (`core/heap`):** the CRT `malloc`/`free` (`0x49a397`/`0x49a486`) are a `ww1::Heap`
          arena mapped into `ww1::Memory` at `0x10000000`, reusing freed blocks per size.
          `calloc_41056c` reports the original's fatal "Unable to allocate" as unported at
          `0x41057d`. Heap addresses are not game state, so the checks walk lists and never
          compare addresses.
        - **List helpers (`core/lists`), part 1:** `new_arg` `0x45e500`, `push_value` `0x45ea50`,
          `find_value` `0x45ea84`, `copy_list` `0x45eb10`, `append_list` `0x45eb40`,
          `free_list` `0x415dec`, `copy_args` `0x45e534`, `free_args` `0x45ebd0`. Quirks kept:
          - `0x45eb10` returns the caller's ESI for an empty list;
          - `0x45eb40` reads address 4 for an empty first list;
          - `0x45e534` stores the stale EDI (first node) or EBP (later nodes) for an empty thing
            list, and its nested copies keep their own EDI/EBP;
          - a kind above 5 copies nothing and moves the tail to its next field;
          - `0x45ebd0` zeroes `+0` of an owning node before freeing it.

          **Check:** `checks/ww1/check-lists.py` runs 8 random programs of about 160 operations over
          64 slots. They cover every kind, copies, appends, finds and frees, plus a prelude for
          the nested registers; one walker serializes both sides. Results: 8/8 equal;
          `--mutate` fails. 17 of 20 mutants fail. The survivors are a kind-6 node mid-chain,
          where the original would write address 8; zeroing before free; and a missing free.
          Freeing cannot be observed, because the probe's `free` is a stub. With poisoned frees
          (scratch run) all programs still match: no program reads freed memory.
        - **Rectangle scan `0x45ec2c`, part 2** (`ww1::scan_rect`, over the ported `0x423e58`):
          signed inclusive loops, rows outer; low bytes of x and y go to the cell lookup; owner
          and subtype are compared as 32-bit values, −1 meaning any; the result is deduplicated
          and pushed on the front. **Check:** `checks/ww1/check-scan.py`: the evaluator check's 12
          runs, 60 scans each, 60% aimed at live things, plus reversed, negative and
          wrapping rectangles, with 150–1,246 things listed per run. Results: 12/12 equal;
          `--mutate` fails; 6 of 6 mutants fail.
        - **Groups `0x42b314`, part 3** (`ww1::group_things`): each member's `T.+0x31` gets a
          reversed copy of the list (the old one is not freed); then the list is freed.
          **Check:** `checks/ww1/check-groups.py`: 25 overlapping aimed groups per run, then every
          thing's `T.+0x31` is walked. Results: 12/12 equal; `--mutate` (order kept) fails.
          `--verify-diff` case `script groups`: 25 groups on LEVELS.DAT 11, 164 things,
          CRC `0x9ae07220`; a mutant fails it.
        - **Triggers, part 4 (`core/script`):**
          - `free_triggers` `0x460174`;
          - `take_trigger_slot` `0x460384`: when all 50 slots are taken, the level-1 warning
            "Too many triggers created!" (message `0x4b1268`, the string's address) and 0x32
            without storing; a quit there is reported unported at `0x4603ca`;
          - `create_trigger` `0x4603dc`: c0 and c1 on the stack, `ret 8`; ECX = 0 frees the record
            and leaks the args;
          - `create_thing_triggers` `0x460484`: args copied with EDI = action and EBP = condition.

          **Check:** `checks/ww1/check-triggers.py`, 12 runs of random programs: argument chains of
          kinds 0, 1, 2, 4 and 5; `0x4603dc` and `0x460484` on aimed scans or no things; one
          `0x460174` part-way; and in half the runs more than 50 triggers, so the warning shows,
          with `0x41051c` stubbed to log. `T.+0x29`, `+0x2d` and `+0x10` bit 0x800 are seeded. It
          compares slots (args walked by kind), `T.+0x51` walked, `+0x29`, `+0x2d`, `+0x10`, the
          other memory byte for byte, and the warnings. Results: 12/12 equal; `--mutate` fails.
          Cleanup at `0x460174` also compares the number of non-null CRT frees with the drop
          in the port's live heap blocks. At `0x460186` the original puts the argument chain
          from the record's `+8` field in EAX and calls `0x45ebd0` at `0x460189`. Its frees
          go through `0x4105a8` to the CRT at `0x49a486`. The probe counts those calls during
          cleanup and forwards them to the existing allocator stub. The count cannot establish
          which individual blocks were freed or their order.
          **Headless fixture:** `checks/ww1/check-triggers.py --grid` captures LEVELS.DAT 11 with one
          two-level argument chain and one word-pair argument. In `--verify-diff`, creating and
          cleaning up both triggers leaves no occupied slots and retains thing 3's trigger links
          [1, 0], action 8 and flags 0x80. Both sides count 8 frees during cleanup. Skipping the
          argument-chain cleanup at `0x460189` fails the fixture in an isolated build.
        - **`0x46060c` Ph0–Ph2, part 6 (`ww1::run_scenario_script`):**
          - Ph0 `0x460174`;
          - Ph1: bit 0x100 of `U.+0x23` for owner 0, subtype 5 units;
          - Ph2: the `[0x4b66ec]` gate, then the unchecked read
            `[0x4b2774 + 0x2c·side + 4·mission]`, the unsigned `id − 1 > 0x4a` test and the table
            at `0x4604e0`.

          The 40 cases report their address as unported until part 7.
          **Check:** `checks/ww1/check-script-start.py`, 12 runs. Each makes triggers first, then
          uses mode 0..3, side 0..9 and mission 0..15 (reads past the table), with all 75 table
          entries pointed at guest stubs and the epilogue patched; then a sweep of the 44 side
          and mission pairs per run, which reaches all 40 cases. Results: 12/12 equal (memory as
          in the trigger check, plus every outcome); `--mutate` (Ph1 subtype) fails 8.
          `--verify-diff` case `script start`: 45 outcomes on LEVELS.DAT 11 and the units after;
          a mutant fails it.
        - **Trigger mutation runner.** Run `python3 -I checks/ww1/mutants/muttrig.py trigmuts.txt`
          from the checkout. It captures the original in QEMU, verifies the unmodified port on
          all 12 fixtures, then tries each mutation until it finds a mismatch. It exits with an
          error if a mutant survives or cannot be evaluated.
          **Verified:** 12/12 baseline fixtures match and 15/15 mutants fail. On LEVELS.DAT 11,
          seed 11, the original and unmodified port both free 301 blocks during cleanup.
          `t_fargs` skips the argument-chain cleanup call at `0x460189` and frees 125 blocks.
          The rest of the fixture comparison matches for this mutant.
        - **Part 7, the cases: done (2026-12-12).** The framework:
          - `ww1::script_dispatch` returns the case address, and `run_scenario_script` runs the
            case;
          - `core/script_frame.{hpp,cpp}` holds `ScriptFrame`: `[esp]` and `[esp+4]`, and optional
            locals `[esp+8..0x68]` whose uninitialized reads report their instruction, plus helpers
            for the inline patterns (`ai`, `scan`, `flag_and_free`, `flag_walk` (nodes kept),
            `flag_and_free_skip` (a subtype is skipped), `flag_and_group_free` (a thing in no group
            gets a list of itself), `copy_to`, `local`, `arg`, `pair`, `trigger`, `each`, `group`,
            `cell`, `push`, `singleton_group`, `local_player`, and (2026-12-12) `set_local`,
            `copy_list_esi`, `copy_head`, `flag_and_free_next`, `player_thing`, `thing_x`,
            `thing_y`);
          - `core/script_cases.cpp` has one function per case, dispatched by case address.

          **All 40 case bodies are ported (2026-12-12):** ids 1–28, 52, 55, 56, 59, 61, 63, 64,
          66, 70, 72, 73 and 75. **Check:** `checks/ww1/check-script-cases.py [ids]` runs the real,
          unpatched `0x46060c` on each case's own level (LEVELS.DAT level = id), with the
          evaluator state seeded by the id. It compares slots, argument chains, `T.+0x51` and
          `T.+0x31` walked, the trigger fields, warnings, and all other memory. Results: 40/40
          equal on fresh runs. `--mutate [ids]` breaks one line of each named case; all 40 breaks
          on record are detected (case 1 at `0x4eb7b4`: original `0x24`, mutant `0x20`).
          `--verify-diff` also executes all forty case bodies through `run_scenario_script` on
          the fixed evaluator fixture for each level, with the case's side byte and mission. It
          checks the counts of groups by thing, occupied trigger slots and warnings, along with
          CRCs of thing records with heap pointers masked, unit records, and changes to the AI
          area with trigger slots masked. Regenerate the references with
          `python3 -I checks/ww1/check-script-cases.py --grid`. All forty pass. In isolated builds,
          changing the flag operation in case 1 and skipping player 2 AI setup in case 55 each
          fail the corresponding check; so do (2026-12-12) case 28's merged list, case 52's first
          flag operation and case 70's AI flags, each failing only its own fixture.
          **Not reached by this check (2026-12-11):** on LEVELS.DAT 3 the three scans behind case
          3's triggers (`0x460e26`, `0x460f01`, `0x460fe1`) find no things, so the original stores
          no trigger; its `0x460ffe` flag walk and its argument chain (with the type-6 house list)
          leak and are not compared. A break in `0x460ffe`'s flag operation therefore survives, as
          does a break in the `0xbe` edge of case 3's last group rectangle (no owner-0
          subtype-`0xb` unit sits in that column). The mutant used for id 3 is a break in its AI
          setup `0x457920(6, 2, 0x10, 0)`, which the check observes at `0x5b455f`. On LEVELS.DAT 10
          case 10's only trigger (`0x462ae3`) has no things either, so its argument chain and the
          type-5/type-6 list merge are not compared; on LEVELS.DAT 11 case 11 stores two of its
          three triggers.
          **Also not reached (2026-12-12):** on LEVELS.DAT 22 case 22 stores one of its two
          triggers (one single-cell scan is empty); on LEVELS.DAT 64 case 64 stores none, because
          the scans behind its two `0x4603dc` calls are empty; on LEVELS.DAT 63 case 63 stores
          none and its last scan is empty, so the loop at `0x46812e` is ported but not exercised
          (see below). Argument chains and trigger records live in the heap, so the
          `--verify-diff` fixtures do not see them; the QEMU check walks them.
          **New patterns ported (2026-12-12):**
          - case 28's four merged lists and its whole-map owner 2/3/4 merge: a scan stored in a
            local (`set_local`), a reversed copy into another local or kept in a register
            (`copy_head`), and `0x45eb10` on the second list (`copy_list_esi`). An empty list
            leaves the caller's ESI/EDI/EBP, which the port does not know: it reports the address
            of the instruction that reads it.
          - case 56's first thing of type 6, owner 0 at (1, 7) with subtype 8, else 0xc, else
            0xd, passed as a kind-1 argument.
          - case 63's `flag_and_free_next`: the loop at `0x46812e` flags the node, advances to
            its successor and frees that successor (EAX is the new `[esp]`), so it walks on over
            a freed block. A list of one node ends there; with two or more the CRT's `free`
            (`0x49c6ea`) has replaced the node's two words with free-list links, which the
            port's heap does not model: the port reports `0x46815a`.
          - cases 26 and 52 read the player's thing coordinates through `player_thing`,
            `thing_x` and `thing_y`.
    - [x] **2.1k7 Tail:** `P[1].+0x72` bits, `0x455f38` for players flagged 8, the missing-unit
      error (`0x41fc41`), network `0x48977c`, `0x47ad88` (`0x4b99e0`), the closing
      `0x413eb8` (screen). Then the 2.1 gate.
      - **Done (2026-12-11):** `ww1::release_flagged_players`, the single-player path
        `0x41fba3`–`0x41fc88`:
        - `P[1].+0x72` |= 4, then &= ~8. Because bit 8 is cleared first, player 1 is never
          released here.
        - With `[0x4b2663]` set, `0x455f38` runs for each player 1–12 whose `+0x72` has
          bit 8.

        `ww1::clear_4b99e0` (`0x47ad88`) is also done. Check: `checks/ww1/check-ai-reset.py`, which
        jumps into `0x41fba3` with `0x41fc88` patched. It uses 5 players naming things and
        `[0x4b2663]` off in the network run. Results: equal on 3; 6 of 7 mutants fail. The
        survivor is equivalent: a loop starting at player 2. `--verify-diff` covers it.
      - **The closing notice, done (2026-12-12):** `core/notice.{hpp,cpp}`:
        - `ww1::notice_frame_size` — `0x411954`: the frame's width and height, from the
          per-frame two-byte table at `entry + [+0x10]` when the entry's flags have `0x1000`
          (byte +5 bit 0x10) and the frame is in `0..count-1` (signed); 0 for `id == 0` or
          otherwise.
        - `ww1::show_notice` — `0x413eb8`: the notice state `0x4c2c24`…`0x4c2d6a`
          (resource, first, last and current frame, mode, direction 1, frame delay 0x64, repeat
          count, next-frame time on the 20 ms clock, the counter taken down by one and put back
          when it was 1, last := first when the mode is 0).
        - `ww1::start_closing_notice` — `0x41fc8d`–`0x41fca9`, the mission-start call
          (`0x800100b9 + [0x4b342e]`, frames 0 to 0, repeat −1, mode 0).

        The three routines that touch DirectDraw surfaces (`0x413c40` erase, `0x413ab4`
        surfaces, `0x413e30` draw) go through the `NoticeScreen` interface, one method per
        routine with the registers the original passes; with no screen, `show_notice` reports
        the routine's address as unported. The animation step `0x413c98` also runs from
        the timer thread at `0x410b5d`. Its screen integration and the draw `0x413710`
        belong to 5.2 / 6.1.
        **Check:** `checks/ww1/check-notice.py`: 27 cases in one guest — the mission-start call for
        sides 0–3 and 5, a notice already showing (both layers), windowed, counters
        0/1/2/3/0x80/0xff, modes 0–2, first == last, frames past the count and negative, an entry
        without flag `0x1000`, id 0, the clock wrapping. Results: 27/27 equal (917 state bytes
        changed, 35 screen calls logged); `--mutate`: 20 of 20 mutants detected. `--verify-diff`:
        27 notice cases (CRC-32 of `0x4c2b00`…`0x4c2db0` and the screen calls); in isolated
        builds a broken counter fails 25 of them, a swapped height 10 and a missing erase call 4,
        and nothing else.
      - **Network path:** nothing left here: `0x41fbf1`–`0x41fc83` is `ww1::start_network_ai`
        (2.1k5), and `0x48977c`, the DirectPlay handshake, belongs to 6.5.

## Phase 3 — World and simulation

- [x] **3.1 Visibility, sight and fog** (`0x42a0d8`, `0x42a42c`, `0x42a578`, `0x42aa64`,
  `0x42aa9c`) — `check-sight`, pixel-exact fog and minimap.
  - [x] **Terrain changes during live sight.** The 30 Level 1 samples in
    `checks/ww1/check-live-reveal.py` cover first and repeated sight, a
    pending full redraw, and two tree and cliff pickups each. Skipping
    the clipped redraw failed three checks and a full redraw in its
    place failed six. The SDL replay passed 361 readbacks. Fifteen
    focused checks also compare fog and spell queries. See “Level 1
    terrain changes during live sight” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **AI visit stamps and occupancy.** The 70 prepared sight passes
    and five Level 1 timer comparisons match at changed and repeated
    epochs. Removing the same-house write breaks ten comparisons.
    See `checks/ww1/check-ai-sight.py`,
    `checks/ww1/check-ai-sight-live.py` and “AI visit stamps and occupancy”
    in `docs/ww1/memory-map.md`.
  - [x] **Player reveal of level 7 neutral 212.** From a prepared
    starting cell, select unit 9 and click the ground. The original
    and port match at all 55 checkpoints including the one-frame loss
    of sight at timer 38. Skipping fog row 64 breaks all 55. Omitting
    212 breaks exactly 26. The temporary SDL replay matched every
    frame and RNG state. The full suite passed 81,856 checks.
    See `checks/ww1/check-player-reveal.py` and the matching section
    in `docs/ww1/memory-map.md`.
  - [x] **Visible remembered house.** The level 4 mode 5 replay
    in `checks/ww1/check-level4-ai.py` reaches the removal of (171,176)
    at timer 3893. It compares bucket 247 and a 288 × 352 image
    region on timers 3891–3895. Omitting removal fails timer 3893
    even though the pixels agree. The cache scan ends immediately
    when removal returns. End-of-mission cleanup shares `0x47bbd8`.
  - [x] **Local vehicle sight at `0x43f1a4`.** Four owned vehicle
    replays compare clipped sight, fog, exploration, minimap and
    presented frames. A separate mixed-terrain check distinguishes
    the vehicle and unit scans at all four sites. See “Vehicle
    removal and local vehicle sight” in `docs/ww1/memory-map.md`.
  - [x] **Opening sight pass.** `source/ww1/core/sight.cpp` follows the live
    list at `0x4293ec` through house and unit rows. The five `--world`
    comparisons cover fog, exploration, spell and AI masks, minimap,
    cache buckets and terrain. Removing the local fog write fails all
    five. The harvest check in 3.4 covers the shared redraw at
    `0x4185f0`. The live comparison above exercises both fine rows.
  - **Original reference:** `python3 -I checks/ww1/check-visibility-reference.py` verifies
    the explored and fog reset and cell operations. It also verifies that the
    spell table saves 12 slots but the periodic reset covers eight, and checks
    query behavior for all five planes. See `docs/ww1/memory-map.md`.
  - **Sight-row reference:** the same probe runs `0x42a578` across a word boundary,
    compares the original's minimap before and after, and logs terrain writes at
    the redraw boundary. All three fog modes pass. The full-width row can write
    the following fog word, so reveal-all clears the first spell word on row 95.
  - **Live-list reference:** the probe verifies populated cache eviction and calls
    `0x4293ec` after advancing a prepared waypoint through the original stepper,
    with an opposing owner and with the off-map flag set. It compares fog,
    explored and spell bits and minimap pixels, and detects skipped cache
    eviction and an inverted owner branch.
  - **Scheduled sight reference:** the synthetic detour runs 32 original
    timer ticks. Occupancy reaches the destination on frame 14 and the
    sampled sight word reflects it on frame 15. The original's incremental
    minimap matches its full redraw on both frames. The port's full minimap
    renderer matches both original checksums from the captured map and
    explored bits in `--verify-diff`.
  - **Terrain redraw reference:** `checks/ww1/check-terrain-reveal.py` uses the
    original view renderer with synthetic tiles and compares every pixel
    before reveal, after the clipped redraw, and after the full redraw.
    The two redraws change different regions. Skipping the reveal redraw
    or inverting a fog branch fails.
  - **Loaded terrain reference:** the same check loads levels 1 and 11
    and decodes the installed `RES.001` tiles through the original sprite
    routines. It checks three full indexed-frame checksums per level and
    catches a skipped view-renderer call during the clipped redraw.
  - **Loaded campaign sight:** `checks/ww1/check-loaded-move.py` compares the
    full explored and fog tables and minimap during 36 original timer frames
    after a move in level 1. The destination sight update follows arrival
    by one frame. Independent replays stop at frames 26–28 and redraw
    the terrain through `0x41913c(1)` with installed tiles. The 640 × 480
    indexed terrain surface has CRC32 `0xb468800b` at all three checkpoints
    while sight and minimap state change. Skipping the checkpoint draw
    fails the surface check.
  - **Loaded world view:** the original queue consumer `0x44442c` calls
    `0x4227fc` to draw the sprites over that terrain. The captures check
    the full indexed surface on each checkpoint and locate 994 changed
    pixels on arrival and 980 on the sight-update frame. Skipping the
    foreground draw fails the check.
  - [x] **Level 1 overlays.** From frame 176 the non-building
    path at `0x422c83` draws frames 2 and 0 from resource
    `0x80010108`. Skipping them leaves both page CRCs unchanged
    but fails the comparison of 90 calls through frame 220.
  - **Loaded minimap differential:** on frames 27 and 28, the original's
    incremental minimap matches its full `0x4216fc` redraw byte for byte.
    Seven pixels change on frame 28. `--verify-diff` supplies the captured
    explored words and the equivalent level 1 map to `draw_minimap` and
    matches both full surfaces. Regenerate the references with
    `python3 -I checks/ww1/check-loaded-move.py --minimap-grid`.
  - **Original presentation:** the same replay enables terrain copy,
    sprites, minimap HUD and Flip on timer frames 27 and 28. Six of seven
    new minimap pixels appear in the presented HUD. The camera outline
    covers the seventh. Skipping the HUD minimap draw fails the capture.
  - For command input, HUD and world presentation see 5.1–5.3 and
    6.1. The Level 1 comparisons above include the presented world
    and minimap. The Level 11 terrain example uses a direct row call.
- [x] **3.2 Passability, cell search, pathfinding and unit stepping** (`0x437b7c`, `0x42e140`, `0x425568`,
  `0x438962`–`0x4389f5`) — `check-movement`.
  - [x] **Spell check after a step.** In eight prepared Level 7
    replays `checks/ww1/check-spell-step.py` compares the unit, selection,
    item, occupancy and spell maps, RNG and frames. All 192 focused
    checks and 224 SDL readbacks passed. A scan limited to eight slots
    failed 29 comparisons. Treating removal as death failed eleven.
    See “Spell check after a Level 7 step” in the memory map. Full
    regression passed.
  - [x] **Level 1 live unit steps.** The 700-frame live comparison
    covers the phase test at `0x438904`, ordinary cell commits,
    blocked-step reversal, waypoint release and idle transition.
    Suppressing thing 8's commit fails frame 4 in this startup.
  - [x] **First pursuit route to an occupied cell.** On frame 40
    unit 7 requests (23,62) from (24,81). The first alternative
    (24,63) is open and connected. The route preserves the target
    separately. Changing the distance stored at 0x57f1a4 fails
    the pursuit check.
  - [x] **Search past a blocked destination.** On frame 413 unit 8
    rejects (24,64) and accepts (24,63). Run
    `python3 -I checks/ww1/check-live-loop.py --search` for the original
    sequence and the forced second ring after frame 446. The suite
    compares all 12 visits and the accepted cell.

  - [x] **Waiting for a route.** Units 105 and 220 have requests
    pending on frame 413. Compare their directions, queue bits and
    sprites through frame 415. Unit 105 turns from 7 to 0.
  - [x] **Blocked waypoint retry.** On frame 447 unit 105 remains
    at (23,64). The retry from the discarded waypoint (24,58)
    preserves (24,57) as the saved destination. A second call from
    the actual cell requests a route to (24,58). Compare both calls
    with `python3 -I checks/ww1/check-live-loop.py --retry`.
  - [x] **Linked waypoint retries in level 1.** Compare both group
    walks around the route retry against nine endpoint refreshes at
    steps 23, 25 and 42. Omitting the forward walk fails the trace at
    23 and 25. Skipping the refresh fails 12 checkpoints. See the
    group order replay under 3.3.
  - Vehicle append at 0x443ceb now handles open destinations and
    blocked goals within two cells on both axes. The level 1 replay
    also covers saved destinations after the final unit waypoint.
    The Level 4 timer 1704 probe covers a newly installed tail.
    The Level 1 vehicle paths below include retries after a new obstacle.
  - [x] **Blocked first step in state zero.** Run
    `python3 -I checks/ww1/check-live-loop.py --blocked fast` (24 frames)
    and repeat with `--blocked slow` (28 frames). Thing 219 waits
    ten ticks for a faster unit. A slower unit facing the same way
    waits twenty ticks while 219 retries its adjacent destination.
    A shortened delay or missing same-tick animation fails frame 7.
    See “Blocked first step” in `docs/ww1/memory-map.md`.
  - [x] **Head-on movement inside Level 1 house 49.** Both units
    stop when a human owner is involved or two computer owners
    meet east to west. All 1,344 checks and 432 SDL readbacks
    passed across 24 replays. Skipping the second stop failed
    688 comparisons. See “Head-on movement inside Level 1 house 49”
    in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Kind 5 tile speed for subtypes 3 and 4.** Two prepared
    level 1 `--world` cases put a tile behind thing 1 at (24,57).
    Removing the +2 or +4 adjustment fails the corresponding unit
    record and full unit table. See the level 4 timer 33696 check for
    subtype 2 and the level 22 trap cases in 5.3 for subtype 0.
  - **Commit reference:** `checks/ww1/check-visibility-reference.py` runs two prepared
    adjacent positions through `0x42e140`, compares the source and destination
    occupancy and thing coordinates, and follows the new position into the sight
    dispatcher. Omitting the unlink or coordinate store fails. See
    `docs/ww1/memory-map.md` ("Unit cell commit").
  - **Route reference:** the open fixture refreshes the passability bitmap
    through `0x416098`, builds one waypoint with `0x443b78` and callback
    `0x42da38`, then calls `0x437b7c` through arrival, cleanup and idle.
    A separate blocked-cell fixture starts with a supplied waypoint and
    checks reversal, westward movement and the turn back east with the
    route still queued. The probe compares per-tick unit state and occupancy
    and catches a skipped install callback, inverted passability branch and
    skipped arrival cleanup.
  - **Detour reference:** the blocked straight route sets the pending bit and
    queues one search record via `0x47dc00`. The consumer `0x47e004` clears
    the bit and installs a two-waypoint detour. The unit follows it to arrival,
    route cleanup and idle. The probe checks occupancy on every tick and
    catches a skipped enqueue, pending-bit clear or solution callback.
  - **Level 1 detour reference.** Run
    `python3 -I checks/ww1/check-live-loop.py --detour`. Frame 153 queues
    unit 218 from (23,74) to (24,66). The original installs waypoints
    (23,70) and (24,66) on that tick. Skipping the enqueue fails the
    chain check.
  - [x] **Unit route requests through solver entry.** Compare
    `check_detour_queue` in `checks/ww1/check-visibility-reference.py`
    and `check-live-loop.py --detour` with `--verify-diff`. The port
    queues mode 0 requests at `0x444341`, orders them by priority,
    updates a waiting goal in place and ages remaining requests on
    dequeue. Changing the aging increment or pending bit fails the
    comparison. The live replay checks unit 218’s four solver inputs
    and unit 681’s death phase. See “Frame 153 route” in
    `docs/ww1/memory-map.md`.
  - [x] **Single-obstacle detour through installation.** Compare both
    local paths from `0x482268`, extended costs 841 and 923, conversion
    at `0x4838e8`, movement and cleanup with `--detour` and the live
    frame checks. Changing costs and reversing the choice fails on
    frame 153. The competing-request fixture also checks all three
    installations and release of temporary search nodes.
  - [x] **One surviving detour.** Frame 447’s right path rotates
    past a second blocked cell. The left path reaches the exit first.
    `--retry` checks the surviving chain, null right pointers, cost
    641 and installed waypoints (23,63) and (24,58).
  - [x] **Queued turn and clear route.** `--queued-turn` forces a
    replacement while unit 7 is moving. Frames 41–42 compare the
    random turn at `0x437c16`, removal from the moving list and the
    single waypoint installed at `0x484539`. See “Moving unit waiting
    for a route” in `docs/ww1/memory-map.md`.
  - [x] **Retry with a surviving waypoint.** On frame 154 unit 218
    discards the blocked waypoint and retries the next one. Compare
    `--blocked direct` and `--blocked detour` through frame 155.
    `checks/ww1/check-visibility-reference.py` and `--verify-diff` also
    check duplicate endpoints and suffix retention at `0x42dacc`.
  - [x] **Successive obstacles.** Compare both chains from the
    merge at `0x48454c`, waypoints (67,9) and (68,10) and cleanup
    with `checks/ww1/check-visibility-reference.py` and `--verify-diff`.
    `--blocked successive` also checks level 1 frames 41–42.
  - [x] **Enclosed mover.** Verify full-turn cleanup at `0x4824b2`,
    failed fallback at `0x47dd50` and cancellation through `0x4379f8`.
  - [x] **Sealed destination.** Two consecutive status 3 searches
    shorten the route to the previous approach and retain pursuit.
  - [x] **Search limit.** Iteration 513 releases both chains. Verify
    retry at the last open cell, the retained point and the status 4
    moving blocker case that skips retry. See “Blocked pursuit and
    fallback” in `docs/ww1/memory-map.md` for all four level 1 replays.
  - [x] **Fixed obstacle.** Status 2 at `0x4843ae` saves the previous
    order and installs order 11. Verify invalid and repeated orders,
    obstacle targeting and the pursuit timer with `--blocked fixed`.
  - [x] **Disappearing obstacle.** Verify restoration at `0x496cbf`
    and movement toward the saved goal with `--blocked removed`.
    Both level 1 differential checks cover frames 40–42.
  - [x] **Fixed obstacle impact.** Compare damage, sound requests,
    removal and the restored route through frame 46 with `--blocked fixed`
    and `--blocked surviving`. The latter retains 84 of 100 HP.
  - [x] **Blocked queued destination.** The consumer repeats the search
    at `0x443988`. Compare a closer substitute, both waypoints and
    rejection of an equal-distance candidate with `check_queued_destination`.
  - [x] **Destination search exhaustion.** Compare all six visit
    sequences, final cells and distances with `check_exhausted_destinations`.
  - [x] **Building destination.** Verified `0x441eb8` and both callers
    against `check_blocked_entrance` and `check_open_entrance` for the
    south cell, ring fallback, entrance, interior and point lifetimes.
  - [x] **Building exit.** Verified straight and detoured routes from
    a different source building and cancellation at a closed door
    with `check_building_exit`. See docs/ww1/memory-map.md for level 1 replays.
  - [x] **Repeated obstacle component.** Verified `0x483920` at
    `0x484150` with zero, matching and distinct labels across a gap.
    Check both exit cells, search count, merged chains and waypoints.
  - [x] **Map edge detours.** Verified initial and later turns at both
    edges with `check_edge_detours` and controlled level 1 replays.
  - [x] **Closed turns during a detour.** On the first timer after
    a Level 1 move, both full rotations now release the two lists
    and use only the exhausted side's blockers. The 502 comparisons
    and 240 SDL readbacks passed. Dropping cleanup failed both
    direct cases. See “Closed turns during a detour” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Blocked subtype 4 footprint search.** In the prepared
    level 1 `--contact` case at timer 702, unit 101 refreshes the
    four class 2 footprints and rejects (0,0) for goal (140,191).
    The pass maps and distance match. Adding one to the distance
    fails the footprint check.
  - [x] **Vehicle footprint routes and retries.** All six subtypes
    use the original solver in 36 prepared Level 1 cases. Vehicle
    671 encounters object 9 and writes 11 to unit slot 1 +97, while
    vehicle +32 stays zero. All 4,428 checks and 1,620 SDL readbacks
    passed. Stopping the retry early failed 347 checks. See “Level 1
    vehicle paths and the order written to unit slot 1” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - **Competing detours:** three requests verify priority ordering, arrival
    order on ties, priority aging, and an in-place goal update that preserves
    accrued priority. Each consumer call installs just one route.
  - **Ground click and scheduled detour:** the probe sends a left press and
    release through `0x414eec` for a selected idle unit and verifies order 7's
    queued route request. Then it runs 32 timed frames with display calls
    stubbed, checking route installation on frame 1, occupancy at the
    destination on frame 14, and route cleanup on frame 19.
  - **Loaded campaign movement:** the level 1 original replay starts at
    `0x41f64c` and preserves AI and scenario updates. It verifies occupancy,
    animations, route fields, event count, frame clock, and RNG through
    arrival and cleanup for a five-cell ground order.
    `checks/ww1/check-water-route.py` covers subtype 4 shoreline detours
    through tick 80, blocked destinations, append order and the car
    tail lookup. With vehicle append and last-waypoint retries, all
    115 focused checks and 115 SDL checks passed. Changing the
    footprint class failed 25 checks. Moving the vehicle limit down
    or up one cell failed one or ten samples respectively.
  - The movement differential includes loaded orders, group and
    formation clicks, direct solver comparisons, timed unit and vehicle
    steps, occupancy, retry and arrival through the rendered frame.
    Specific command branches are tracked in 3.3 and 5.3.
- [x] **3.3 Orders, combat, damage, death** (`0x45c3cc`, `0x45aa4c`) — `check-orders`, `check-combat`.
  - [x] **Level 10 worker response and retreat.** Port the category
    2/3 response at `0x494b1a`. The 34-input replay used to stop at
    11,130. Worker 12 now takes three individual orders. A prepared
    control checks retreat to (118,8). All 805 comparisons and 123 SDL
    readbacks passed. The two mutations failed 141 and 103 checks.
    See `checks/ww1/check-level10-orders.py` and the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 10 group attack on house 31.** Eight player inputs
    earn 2,800 at timer 985. Four unit losses reduce the balance
    to 1,800. All 952 checks and 140 SDL readbacks passed. Changing
    the credit and penalty failed 46 and 26 checks respectively.
    See `checks/ww1/check-level10-siege.py` and the matching section in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 22 hidden unit on approach.** At timer 1,054,
    unit 80 enters state 82 when the leader is one cell away.
    The port previously stopped at `0x4747b0`. All 541 checks
    through victory passed in the 5.4 replay. See “Level 22 victory
    and the Level 23 roster” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 52 group response by hidden units.** Unit 1085
    responds to target 1200 at timer 2,173 with state 82 and sound
    0x8002008d. The subtype 7 control enters state 84 with sound
    0x8002008c. Both enter state 1 on 2,185. All 315 comparisons
    and 71 SDL readbacks passed. See `checks/ww1/check-group-reveal.py`
    and the matching section of `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Rejected local orders and automatic pickup.** On Level 1,
    a unit in state 2 or 3 or with the seated flag ignores the tested
    orders after both flag clears. Other selected members still
    receive their orders. The old port stopped on 36 clicks and
    six pickup comparisons. All 4,752 click checks, 64 pickup checks
    and 1,968 SDL readbacks passed. See “Level 1 orders rejected
    after the command flags clear” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Neutral deaths, recovery and the subtype 5 list.** Levels
    1, 8 and 7 cover removal from the head, middle and tail, a hidden
    victim and unit 135's return to 500 HP. Five SDL replays, 170
    samples and 106 direct frame checks passed. Omitting the rebuild
    failed 31 samples. See “Neutral unit damage and frame selection”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 1 consecutive leader ground orders with effects off.**
    `checks/ww1/check-command-overlay.py` and the port compare eleven frames,
    both destinations, marker restart and expiry, voice toggle and the
    first step. Dummy SDL matched all eleven. A one-pixel marker offset
    fails nine frames.
  - [x] **Command 145 before local ground and construction orders.**
    Ground clicks on level 1 and placement on level 22 now clear the
    two flags and the previous unit order. All 35 focused samples and
    SDL frames match WW.EXE. Clearing only the low byte fails at the
    second ground destination. See “Verified local order cancellation
    on release” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 seven-unit ground order.** Drag to select units 1–6
    and 681, then click (365,195). `checks/ww1/check-command-overlay.py`
    and the port compare movement links, positions, destinations,
    flags, marker, all four passability maps and 26 full frames through
    step 120. Dummy SDL matched every sampled frame. Omitting endpoint
    reservation or clearing the previous link fails the first order.
    See 5.3 for other group members and active effects.
  - [x] **Level 1 Control-click formation.** The original picks thing 4
    as anchor before reducing seven units to 1, 6 and 681. Compare
    selection links, states, destinations, maps and frames at 26
    checkpoints through step 120. Dummy SDL with simulated Control
    matched all 26. Changing the limit or using thing 1 as anchor
    fails 25 checks. The additional leader classes and edge tests
    are recorded with `check-orders.py` below.
  - [x] **Vehicle clicks with formation offsets.** Level 1 keeps
    each member's destination when the vehicle changes the order.
    Twenty cases cover all six subtypes, boarding, pursuit, Space
    and rejected targets. All 1,980 checks and 740 SDL readbacks
    passed. Losing the offsets failed 635 comparisons. See “Level 1
    vehicle clicks with formation offsets” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Level 15 subtype 11 death.**
    `checks/ww1/check-campaign-openings.py` records the call to
    `0x45a1f4` at 18527 and removal at 18549. The port checks
    thing 337, unit 28 and the sound request. Incrementing the
    sound ID fails just that check. See “Neutral deaths, recovery and
    the subtype 5 list” above for the other sampled deaths.
  - [x] **Pursuit limit.** Compare `--pursuit-radius 11` and
    `--pursuit-radius 12` on frames 40–41. Unit 7 cancels at distance
    19 with limit 18 and continues at equality. See “Pursuit limit”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 1 pursuit and surviving hits.** The live replay checks
    the first impact on frame 78, threshold 59, draw 18, HP change
    −24, sound 0x8002019e and alert at (23,62). The group response,
    stationary restart and close-range pursuit continue through
    frame 151. Changing the event delay or HP fails on frame 78.
  - [x] **Impact and moving sprite rendering.** Compare the trail,
    hit overlay, movement offsets and HUD on both indexed pages.
    Adding a pixel to movement offsets fails the hit bank and
    front page on frame 81.
  - [x] **First lethal impact in level 1.** Unit 7 kills unit 681
    on frame 152. Compare both players’ records, unit state, event
    queue, sound request and both pages in the live replay. Changing
    the kill increment and sound ID fails the player CRC and sound
    check. See “First lethal impact” in `docs/ww1/memory-map.md`.
  - [x] **State 3 death sprite.** The frame 161 transition clears
    the phase. `--poll` and `--verify-diff` compare the return of
    `0x42d344` through frame 172. Holding sprite 42 instead of 43
    fails the selector check even when both pages match.
  - [x] **Unit 681 removal.** Frame 173 reaches `0x42bfb4`. The
    original `--poll` and port compare the cleared unit and thing,
    cell, player counts, category head and adjacent links. A double
    decrement fails the removal and player checks on frame 173.
  - [x] **Dying pursuer and idle roll.** `check-live-loop.py --drop`
    and the port compare unit 7 on frames 232 and 240. It loses its
    target while its death animation continues. On frame 285 unit 5
    returns to idle after killing 219. Keeping the old state skips
    one RNG call and changes unit 218’s miss to a hit.
  - [x] **Contact events during death.** On frame 467 `0x4276d4`
    uses the event id modulo 2048 to look up a different unit.
    Compare the 19 remaining events with `--retry` and `--verify-diff`.
  - [x] **Unit 682 contact expiry.** On frame 662 the unit consumes
    the kind-31 event flag at `0x43957a` and clears contact at
    `0x423777`. Compare frames 660–662 with `--contact` and `--verify-diff`.
  - [x] **Selected foreign contact expiry.** In the prepared level 1
    case on timer 701, `0x423823` calls `0x41cb5c` to remove unit 101
    from selection. The original and SDL end with empty selection
    and six events. Skipping cleanup fails the new `--contact` case.
  - [x] **Subtype 4 contact and sound.** At timer 702 the script
    writes selection sound 0x80020075 before clearing it. Contact
    expiry requests 0x800201ee and restores state 104. Both
    sound changes fail their respective checks in a temporary
    build. The dummy SDL run matches the final record CRC.
  - **AI leader replacement.** Deaths on levels 3 and 4 reset the AI block and start
    profile zero. Level 7 promotes thing 70 and keeps profile 2.
    `checks/ww1/check-ai-leader.py` compares the block, timers 96–122,
    six rendered pages and ownerless frames for subtypes 7 and 10.
    The focused SDL replay and all 152,695 full-suite checks passed.
  - **Selected victims and damage reveals.** `checks/ww1/check-combat.py`
    covers single attack and command-panel selections, a seven-unit
    group down to empty, and two hits each on hidden subtypes 7 and
    10. All 137 focused SDL samples and 152,832 full-suite checks passed.
    `checks/ww1/check-combat-targets.py` covers the level 1 bridge, ignored
    hits, level 3 house destruction and level 64 kind 8 removal. All 33 SDL
    snapshots passed with the original probe delay tables. Unlinking
    only the origin fails both post-destruction cell checks. Omitting
    the focus dirty bit fails all four level 64 hits.
    Excluding the house footprint's last column fails the corner case.
    `checks/ww1/check-orders.py` replays ground, group and formation orders
    and 66 object order snapshots. All 66 matched in SDL. Dropping
    subtype 2 fails exactly its 22 snapshots. All 152,931 full-suite checks passed.
    The same probe covers vehicle map orders against obstacles, units,
    houses and vehicles. Keeping a failed target breaks 21 timers and
    suppressing retaliation breaks 42. All 286 SDL snapshots and
    153,217 full-suite checks passed.
    `checks/ww1/check-nearby-score.py` covers vehicle contributions per
    occupied cell. All 44 focused comparisons and SDL replays passed.
    Counting only the origin fails nine cases and changes three decisions.
    Eight Control-click replays cover classes 6 and 8, the no-leader
    path and edge clipping. All 16 SDL snapshots matched. Incorrect
    lower and upper clipping failed two and one replays respectively.
    Empty vehicle scans preserve previous values from damage alerts,
    survivor HP and contact sounds. Zeroing the saved target pointer
    changes three decisions. Active channels, full mixer, contact
    removal, vehicle line of sight, vertical and adjacent shots
    with known caller inputs and three mixer failures match WW.EXE.
    `checks/ww1/check-pursuit-queue.py` covers waypoint resumption after
    losing a target. All 77 focused and SDL checks passed. Dropping
    the selection link fails 42 checks. All 47 cases in
    `checks/ww1/check-damage-sources.py` matched in focused and SDL runs,
    including subtype 1 response through expiry, subtype 4 healing,
    effect-source hits, death callbacks and recurring events. Changes
    to the delay, healing comparison and event 8 failed eight cases.
    The target dispatch at 0x434abb now covers reused slots, kind 4
    corner overlap, kind 8 hits and pursuit, and subtype 4 loss of
    contact. Mutations failed seven cases. The full suite passed all
    153,516 checks.
    Queued subtype 4 detours at 0x443414 are covered under 3.2.
  - See 5.3 for the two Level 14 house hits, destruction and the
    state 51 chase with a pending replacement route.
  - **Remaining:** other combat variants. Unknown incoming stack values, failed wave
    parsing and native SDL creation failures can still stop an
    empty scan if it needs an unavailable guest address.
- [x] **3.4 Economy, harvesting, production, construction** (`0x4306d0`, `0x4315ec`, `0x431a44`) — `check-gather`, `check-production`.
  - [x] **Order 17 pickup and capacity limits.** Run
    `python3 -I checks/ww1/check-order17.py --harvest`. At timers 987
    and 1007 worker 31 clears the next reservation entry, leaving
    its own entry intact. A full inventory skips the clear. Failed
    creation displays a warning. The 63 original samples and 404
    existing checks passed, with 6,061 SDL readbacks across six
    replays. Changing the cleared index, resetting the saved type
    on a full inventory or shortening the warning failed at pickup.
    See “Order 17 pickup and capacity limits” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Level 22 arrival revalidation.** Reject foreign and mismatched
    houses, check the perimeter and payment, or resume an existing
    matching foundation without charging again. See 5.3 for the
    six prepared replays including the resource warning.
  - [x] **Level 22 local construction through completion.** Builder 3
    reaches the visible site on tick 20 after release, spends 1500 and
    creates house 87. Event 5 adds two HP on tick 861 and every four
    ticks until 750 HP on tick 2357. The worker returns to state 0.
    Compare 107 state bytes per tick from 22 through 2360 and 13 frames
    with `checks/ww1/check-command-overlay.py` and `--verify-diff`.
    Dummy SDL matched all checkpoints. HP increment, panel flag and
    worker reset mutations fail at ticks 861, 1147 and 2357.
  - [x] **First level 4 gathering events.** Timers 281, 308 and 334
    produce carried items 438, 468 and 469. `checks/ww1/check-level4-ai.py`
    and `--verify-diff` compare the complete fine and coarse maps
    and item records from 280 through 339. Omitting the terrain
    write fails timer 281. The camera excludes all three cells.
  - [x] **Level 4 first two-item delivery.** Workers 441, 440 and
    442 gather items 543, 545 and 547 at timers 441, 468 and 494.
    At 568 worker 441 turns in items 438 and 543 at house 29 and
    requests a return route. Both counters gain 400. Reducing the
    second credit fails the comparison even with matching RNG.
  - [x] **Visible level 4 cliff harvest.** Run
    `python3 -I checks/ww1/check-cliff-search.py`. With the cursor disabled,
    the clipped redraw changes 726 terrain pixels at 172. Skipping it
    or redrawing the entire map fails the terrain check immediately
    and the presented map at 173. Changing unit 459's sprite resource
    fails its queue check and both presented maps.
  - [x] **Level 7 delivery retries.** Cases 18 and 19 of
    `checks/ww1/check-house-delivery.py` clear the house ID after
    the order, with an empty or occupied last waypoint. The blocked
    case previously stopped at `0x423ae2` on timer 13. All 2,546
    Level 7 command comparisons and 228 SDL readbacks passed.
    Forcing proximity failed 13 checks. See “Level 7 delivery after
    the house ID is cleared” in the memory map. Full regression passed.
  - The other approach and production checks are recorded under 4.3
    and 5.3. Level 4 covers the blocked base at 21289, training at
    340 and failed payment at 23092. Level 7 covers delivery of
    subtypes 1–5 and 14, including mixed slots with subtype 6.
    The Level 1 placement replays cover payment through creation of
    bridges and both kind 8 subtypes. Level 15 covers building and
    boarding vessel 311.
- [x] **3.5 Spells, abilities, items, vehicles and cargo** (`0x454ef6`, `0x44fb60`, `0x43c008`) — `check-campaign-spells.py`, `check-boarding.py`.
  - See 5.3 for commands 53, 56, 60 and 68 on campaign targets,
    including both live house and vehicle dispatch.
  - [x] **State 105 arrival warning and collection.** The Level 1
    replay checks both replies and both display settings. The old
    build stopped at `0x43796c`. All 651 comparisons and 267 SDL
    readbacks passed. See “State 105 arrival warning and collection”
    in `docs/ww1/memory-map.md`. A regression in the setup comparison
    exposed the exclusive display call. All 40 setup snapshots now
    pass in both modes. Full regression passed.
  - [x] **State 106 deposits above 65,535.** The Level 1 replay
    checks the carry, both slots, eight directions and blocked
    destinations. The old build stopped in 13 cases. All 768 checks
    and 320 SDL readbacks passed. See `checks/ww1/check-deposit.py` and
    the matching section in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Shared states and stationary animation.** All 425 direct
    frame checks and 630 Level 1 timer comparisons passed, with
    294 SDL readbacks. States 106 and 107 use idle frames. In
    state 10 event 4 clears the terrain bits of the facing cell.
    Losing the occupant failed 64 comparisons. See “Stationary units,
    facing cells and shared state bytes” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Level 19 vehicle loss.** Destruction of vehicle 41
    previously stopped at `0x45aa1a`. A surviving hit, two lethal
    hits and three controls now match the loss flag, timing,
    cleanup, palette and result screens. All 30 focused samples
    and 54 SDL readbacks passed. Changing the seat, subtype or
    mission test failed four samples each. See “Level 19 vehicle
    loss” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 1 vehicle effect after removal.** The distance from
    vehicle 671 changes on timer 26, its effect bit clears on timer
    27 and the overlay disappears on timer 28. Four separations and
    an undamaged control passed 165 focused samples and five SDL
    replays. The wrong frame shift failed 50 samples. See “Level 1
    vehicle effect after removal” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 vehicle damage.** All six subtypes and an occupied
    subtype 3 passed 154 focused comparisons and seven SDL replays.
    Wrong subtype 3 frames and the wrong subtype 5 sound failed 63
    samples. See the Level 19 comparison for the call at `0x45aa1a`.
    See “Verified Level 1 vehicle damage” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 healing a dying unit.** Cases 1266 and 1366
    of `checks/ww1/check-spell-response.py` compare the frame read from
    caster unit +52 on timer 224. Using the type frame failed 18
    comparisons. The two cases and three controls passed 75 focused
    comparisons and five SDL replays. See “Level 22 healing a dying
    unit” in `docs/ww1/memory-map.md`.
  - [x] **Level 4 release of passenger 455.** After natural boarding,
    prepared destruction of vehicle 467 at timers 43 and 104 checks
    order 22 cleanup, placement, owner list writes and ten subsequent
    timers in each case. Both SDL replays and 48 focused checks pass.
    See “Level 4 release of passenger 455” in `docs/ww1/memory-map.md`.
  - [x] **Level 4 blocked vehicle exits.** Cases 2–6 of
    `checks/ww1/check-vehicle-release.py` cover recursive placement,
    exhausted search and owner-indexed states 2 and 3. Cases 7–8
    compare the four-word seat test on timer 49. All nine SDL replays
    and 216 focused checks pass. See “Level 4 blocked vehicle exits”
    in `docs/ww1/memory-map.md`.
  - [x] **Local vehicle command 101 at `0x48ae3f`.** Prepared
    cases 68–70 in `checks/ww1/check-command-overlay.py` compare 30
    states and frames for subtypes 0–2. All three SDL replays matched
    through tick 227. Changing the phase, HP, sprite or placement
    fails on tick 219. See “Local vehicle command 101” in
    `docs/ww1/memory-map.md`. The scripted source is covered in 5.3.
    The player input source remains unknown.
  - [x] **Order 11 idle countdown and subtype 2 relocation.**
    Cases 61–64 compare 60 states and frames. All four prepared SDL
    replays matched. Triggering on 250 fails case 63 at tick 222.
    Ignoring zero fails case 62 at tick 226. Changing the random
    divisor, sound, HP, links, builder cleanup or state 0x51 frame
    fails case 61 at tick 222. See “Order 11 idle countdown and
    subtype 2 relocation” in `docs/ww1/memory-map.md`.
  - [x] **Vehicle-occupied relocation and removal at `0x43bbe4`.**
    Six level 22 cases compare 90 states and SDL frames through
    tick 232. They cover the destruction sound, both direct removal
    calls in the car tick, list cleanup and local sight. Leaving
    the global head stale fails at tick 222 or 224. See “Vehicle
    removal and local vehicle sight” in `docs/ww1/memory-map.md`.
  - [x] **Relocation onto buildings and units.** Level 22 cases
    7–12 of `checks/ww1/check-vehicle-removal.py` compare 90 states and
    frames plus a second SDL view at the destination. Removing an
    owned building updates its category count only with nonzero HP.
    The cases cover both owner endpoints, middle removal and one
    or two units. See “Relocation onto buildings and units” in
    `docs/ww1/memory-map.md`.
  - [x] **Rejected terrain and stacked items during relocation.**
    Cases 65–67 compare 45 states and frames through tick 232.
    All three prepared SDL replays matched. Accepting either boundary
    of the rejected terrain range or removing just one item from
    the stack fails at tick 222. See “Rejected terrain and stacked
    items during relocation” in `docs/ww1/memory-map.md`.
  - [x] **Vehicle order writes during player travel and construction.**
    The shared watch reproduced the Level 15 and 64 traces. Level 75
    had no stores through timer 5,600. Level 23 had 105 through
    30,551. Neither set order 11. Its source in play is unknown.
    The three ordinary campaign references matched after regeneration.
    See “Vehicle order store trace” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Level 22 vehicle order 11 with unit slot state 2.**
    Cases 57–60 compare 60 states and frames through tick 232.
    All four prepared SDL replays matched. Skipping unit cleanup
    or applying the empty-route flag fails on tick 219. Changing
    mode 2, skipping dispatch or leaving temporary motion set fails
    on tick 220. The last change requires comparing flags before
    request consumption. See “Order 11 on a vehicle with a queued
    route” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle order 11 across unit states 0–114.**
    The last 69 prepared variants add 1,035 comparisons of timers
    218–232 and 1,311 SDL readbacks. Changing the sprite in state
    106 fails 14 checks. Skipping the animation advance in state
    10 fails 13. This covers the shared slot in case 60. The source
    of the order in play is unknown. See the runtime traces above.
    Full regression passed.
  - [x] **Level 22 vehicle order 11 with unit slot states 0, 3, 4 and 107.**
    Four prepared replays compare 60 states and SDL frames through
    tick 232. Vehicle 88 uses the unit facing but the vehicle period
    and direction table. The wrong table first moves it twice on
    tick 220. See “Vehicle order 11 with shared unit states” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle fallback points after a failed search.**
    Cases 54–56 compare 45 states and frames, including the returned
    point, the surviving goal and the second request on tick 227.
    All three prepared SDL replays matched. Omitting the retry,
    replacing the route or failing to back up one cell breaks
    case 54 on tick 219. See “Vehicle fallback points after a failed
    search” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 distant blocked vehicle destinations.** Cases
    43–48 compare 90 states and frames through tick 232. All six
    prepared SDL replays matched. Reversing the search direction,
    skipping the alternate or dropping its distance fails case 43.
    Accepting equal distance fails case 47, also on tick 219.
  - [x] **Level 22 empty vehicle routes and null fallback.** Cases
    49–53 compare 75 states and frames including solver and fallback
    returns. All five prepared SDL replays matched. Removing the
    null fallback flag fails case 52 on tick 219. Removing the empty
    route flag or treating status 4 as failure breaks case 49 on the
    same tick. See “Empty vehicle routes and failed searches” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 22 queued vehicle detours around a worker.** Cases
    40–42 in `checks/ww1/check-command-overlay.py` compare 45 states and
    frames through tick 232. All three prepared SDL replays matched.
    Skipping the queue or changing priority or mode fails on tick 219.
    Shortening the foreground scan fails on tick 228. See “Queued
    vehicle detours around a worker” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 two-waypoint vehicle routes.** Cases 33–36 in
    `checks/ww1/check-command-overlay.py` compare 40 states and frames.
    All four SDL replays matched. Omitting the duplicate point,
    reusing the old heading or saving the wrong destination fails
    at tick 219. See “Vehicle routes with two waypoints” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle blocked by another vehicle.** Cases 37–39
    compare 30 states and frames for head-on, stationary and
    same-direction encounters. All three SDL replays matched.
    A five-tick delay fails at tick 219. See “Vehicle blocked by
    another vehicle” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle blocked by its builder.** Cases 28–32
    in `checks/ww1/check-command-overlay.py` compare 53 states and frames.
    All five prepared SDL replays matched. Wrong delay, self filtering,
    waypoint removal, saved destination or retry fails at tick 219.
    See “Vehicle blocked by its builder” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 moving vehicle over a trap.** Cases 23–27 in
    `checks/ww1/check-command-overlay.py` compare 50 states and frames
    through tick 227. Five prepared SDL replays matched. Changing
    the phase or target, skipping the stop, omitting empty vehicle
    release or retaining the builder's target fails. See “Moving
    a vehicle onto a trap” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle construction over a trap.** Prepared
    cases 17–22 in `checks/ww1/check-command-overlay.py` compare 50
    observations for neutral and owned traps, rejected terrain,
    short funds and completion of subtypes 0 and 2. All six SDL
    replays matched, including normal speed through tick 918.
    Changing owner, delay, HP increment or priority fails. See
    “Vehicle construction over a trap” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 first-slot pickup.**
    `checks/ww1/check-campaign-openings.py` records command 110 at timer
    18612 for actor 4 and item 87. The slot, item flags, location,
    sound request and six world fields match. Moving the item to
    the second slot and changing the sound fail both local checks
    while all six fields still agree.
  - [x] **Level 1 item effects and inventory slots.**
    `checks/ww1/check-item-pickup.py` moves item 264 to the leader. The
    29 setups cover research (13), ability grants (12), ordinary
    storage, both slots and rejection. Two timers each compare item
    and player state, map links, pass maps, sound, RNG and pixels.
    A shuffle instead of in-place copies fails six checks. Ignoring
    capacity fails four. Changing research priority and race 3 extras
    fails six. Eight dummy SDL runs matched both frames and RNG.
    The full suite passed 62,714 checks.
  - [x] **Level 2 empty vehicle.** After the level 1 victory replay,
    `checks/ww1/check-result-display.py` compares 124 timers for subtype 3
    thing 33. Motion, passability, occupancy, events, sound requests and
    displayed pixels match through the stop, reversal and departure.
    A phase or loop change fails timer 1. Shortening the 112-tick wait
    or skipping the owner-zero decrement at `0x54403d` fails timer 9.
    Removing the departure sound fails timer 121.
  - [x] **Level 2 subtype 3 passenger fares and unloading.** Five
    prepared state 6 approaches cover exact payment, three riders,
    insufficient funds, partial boarding and a fifth fare charged
    despite all four seats being occupied. All 620 timer checks and
    SDL frames match. Changing the price, omitting the rejection flag
    or refunding the fifth fare breaks timer 1. See “Verified level 2
    passenger fares and unloading” in `docs/ww1/memory-map.md`.
  - [x] **Level 2 player approach to vehicle 33.** Place unit 4 on
    the east bank, then select it and click the stopped vehicle.
    With 99 funds the passenger stays outside. With 100 it boards
    on timer 31 and unloads at (47,39) on timer 148. Changing the
    fare to 99 breaks both runs on timer 31. All 320 comparisons and
    both SDL replays passed. See “Verified level 2 player approach
    to vehicle 33” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 player boarding order.** After command 101 places
    a neutral vehicle, select the leader and click its top edge.
    Subtypes 0 through 2 and funded subtype 3 take the leader on
    timer 19. Unfunded subtype 3 leaves the leader selected outside.
    All 125 state and frame checks and five SDL replays passed.
    Moving the outline three pixels right breaks timer 1 in all five
    cases. See “Verified level 1 vehicle click and approach” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 2 blocked subtype 3 vehicle.** Three prepared paths
    cover both stop calls, the kind 0 delay, reversal and waiting
    while both directions are blocked. All 372 timer comparisons and
    SDL frames matched. Changing the reversal phase or dropping the
    reverse footprint test breaks timer 113. See “Verified level 2
    blocked vehicle” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 dropped item.** Frame 285 reuses thing 3 and
    links it ahead of 219 at (24,70). Frame 286 queues the item
    below the visible area. `--drop` and the suite check its record
    and the sprite arguments. Changing the priority fails the queue check.

## Phase 4 — Campaign systems and live loop (gates 2 and 3)

- [x] **4.1 Map triggers and scripted events** (`0x4601c8`) — `check-triggers`.
  - [x] **Deferred campaign orders.** Thirteen opening replays
    from `checks/ww1/check-deferred-orders.py` passed 65 comparisons
    and 117 SDL readbacks. Level 7 keeps the original command word
    183. Level 13 covers ownership after combat, unmet training
    requirements and both reinforcement orders. Tests caught changes
    to each. See “Deferred campaign orders” and “Level 13 responses
    and reinforcement orders” in the memory map. Full regression passed.
  - [x] **Immediate scripted movement.** Levels 17 and 28 stopped at
    `0x45fad4` on their first matching timer. Both now call the
    existing move routine. A repeating request and a one-shot
    request passed all 20 comparisons and 36 SDL readbacks. Skipping
    the call broke ten samples. See `checks/ww1/check-immediate-move.py`
    and “Immediate scripted movement on Levels 17 and 28” in the
    memory map. Full regression passed.
  - [x] **Opening trigger pass.** `source/ww1/core/trigger_tick.cpp` follows
    the first evaluations of conditions 1, 3, 4, 7 and 11. Level 8
    assigns coordinates to five members. Level 1 queues action 2 for
    thing 102 at 20 and 19 HP and keeps both triggers at 21 HP.
    Rejecting equality changes the 20 HP slots, flags and arguments.
    This check ends before the unit consumes the deferred action.
    The Level 15 cases below cover positive member and structure targets.
  - [x] **Level 15 structure damage trigger.** Eight prepared
    replays of condition 3 at `0x45f2e4` cover both damage
    comparisons, target list order, missing targets and a non-unit
    match. All 24 samples and 56 SDL readbacks passed. Each altered
    comparison and a unit-only filter failed three samples. See
    `checks/ww1/check-structure-trigger.py` and “Level 15 structure damage
    trigger” in the memory map. Full regression passed.
  - [x] **Level 10 condition 6 at 0x45f548.**
    The 3052-timer opening keeps slot 0 live. A separate positive
    control checks the first matching position and all 13 deferred
    action 2 argument lists. Suppressing the match fails the control.
    See 5.3 for the probe.
  - [x] **Level 15 deferred action 9 and condition 3.**
    `checks/ww1/check-level15-builder.py` checks the six flag updates and
    removal of slots 1 and 0 on timers 32 and 33. Omitting mask 0x2000
    or rejecting target 315 fails those timers. See 5.3 for the replay.
  - [x] **Perimeter dispatch to nonmatching members.** Verify the 13
    action 8 calls on both rows and the two completed frames with
    `python3 -I checks/ww1/check-live-loop.py --blocked perimeter`.
  - [x] **Matching perimeter member.** Verified unit 102 removal,
    group cleanup and the speed write after removal with
    `python3 -I checks/ww1/check-live-loop.py --blocked exit`.
  - [x] **Deferred action 2, level 1 ground order.** Verified temporary
    selection, movement, group cleanup and restored HUD at 20 HP.
    Run `python3 -I checks/ww1/check-live-loop.py --blocked health` and
    repeat with `--blocked selected` for frames 2–4.
  - [x] **Immediate action 4.** Verified level 4's countdown, first member
    dispatch at `0x45fe68` and unit flags through 203 evaluator calls.
    The continuous level 4 replay also checks slot identity and the
    countdown through timer 203. See 4.3 for the AI and world state.
  - **Original runtime reference:** the level 1 replay checks the evaluator
    call and trigger heap on 36 timer ticks. See TASKS 4.4.
  - **Condition and deferred-action reference:** `checks/ww1/check-trigger-dispatch.py`
    checks 1,404 false condition returns during that move. A second fixture
    sets thing 102's health to 21, 20 or 19 out of 40 before the first tick.
    At 20 and 19, slots 0 and 25 fire in order, action 2 runs and installs
    the five-node route to `(140, 191)`. Both slots clear and the thing
    drops its group list. At 21, both slots remain and no action runs.
    Changing the comparison at `0x45f4ea` to reject equality fails on 20.
  - **Immediate-action reference:** the same probe runs level 4 with no
    ground command. Slot 1's countdown fires on ticks 1, 102 and 203.
    Each evaluation calls action 4 immediately for thing 433, the first
    of 33 members, then resets the count to 100 and retains the slot.
    Clearing unit 37's `0x400` bit before tick 102 shows it set again
    at the action's return. Skipping the immediate call fails the trace.
  - The 49 `trigger` and `each` calls in `source/ww1/core/script_cases.cpp`
    use conditions 1, 3–8 and 11 and actions 2, 4, 8 and 9. The tests
    cover each of those conditions and actions. Several conditions use
    prepared inputs. Their timing during unaided play is unknown.
- [x] **4.2 Objectives and win/loss** (`0x459d48`, `0x45890c`) — **Gate:** `check-objectives` over every
  campaign objective record in fresh, partial, leader-death and victory states.
  - [x] **Partial objectives at timers 160 and 161.** For 39
    records, leave one requirement unmet and compare both updates
    with `checks/ww1/check-partial-objectives.py`. All 312 comparisons
    and 234 SDL readbacks passed. The Level 73 boundary comparison
    covers the remaining record separately. See “Partial objectives
    at timers 160 and 161” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **First live objective poll.** `python3 -I checks/ww1/check-live-loop.py --poll`
    compares the first 160 level 1 timers. Only the fourth player
    passes the race test. All three result words stay zero. Skipping
    `0x41a7df` fails the original call sequence. Omitting player 8
    fails the port check. See “First objective poll” in `docs/ww1/memory-map.md`.
  - [x] **Fresh campaign evaluations.** After `start_mission` for
    each of the 40 campaign records, compare the local evaluator
    result, leader presence and all three result words with
    `checks/ww1/check-objectives.py`.
  - [x] **Objective threshold comparisons.** Check balance for 17,
    building and race counters for 2 and 8, leader positions for
    26, 59 and 61, area boundaries for 6, 11, 19, 24, 25, 27, 56
    and 66, and nine versus ten stacked items for 16. These checks
    stop at the evaluator return. Rejecting equality fails the
    balance, position and area checks.
  - **Original campaign reference:** `checks/ww1/check-objectives.py` loads all
    40 campaign records with a living leader and checks that each evaluator
    returns incomplete with all result flags clear. It then removes each
    local leader through the original removal routine and checks defeat,
    the result phase, and event cleanup at tick 160 in all 40 missions.
  - **Original level 1 outcomes:** the probe uses the original removal routine
    to prepare casualties. One remaining qualifying unit keeps the objective
    pending at tick 160. With all 29 removed, tick 159 stays pending and tick
    160 gives victory. Removing the leader gives defeat even if the enemies
    are gone. The probe checks cleanup, the palette request, and the original
    left-button acknowledgement through its registry and movie call boundaries.
    Inverting the poll branch fails at tick 159.
  - **Original level 7 campaign ending:** removing only one of the two
    target races, or leaving one qualifying unit, keeps the result pending.
    Removing all 81 sets the campaign-ending flag at tick 160. Left-button
    acknowledgement preserves the mission index, records the campaign win,
    requests movie mode 5 with the main-menu callback, and sets the closing
    notice. Redirecting the flag write to ordinary victory fails this case.
  - **Additional original elimination records:** one-survivor and victory
    fixtures cover levels 3, 5, 9, 10, 13, 14, 21, 22, 23, 52, 55, 63,
    64, 70 and 72. The probe records the candidates from the original scan.
    It reloads the level before preparing removals and checks both result
    states at tick 160, including the faction-specific victory palette.
    Skipping the third race makes level 55 declare victory with a survivor.
  - **Original player count thresholds:** levels 2, 8 and 15 exercise each
    required building class one below its minimum and at the exact minimum.
    Level 8 also checks the leader's race-specific unit counter against a
    qualifying count in another race's bank. Level 15 requires its building
    minima and the removal of all ten qualifying units from the two target
    races. Skipping building class 4 produces early victory in level 2.
  - **Original leader location thresholds:** levels 26, 59 and 61 exercise
    the loaded target coordinates and leader offsets on both sides of the
    two-cell boundary. The probe checks passability, prepares the move
    through the original cell commit, and verifies destination occupancy,
    the outcome and event count at tick 160. Rejecting equality on the
    positive x boundary fails in level 61.
  - **Original level 20 subtype objective:** the last of three live units
    matching type 2 and subtype `0x16` blocks victory. Removing it through
    the original routine gives victory at tick 160 and clears the last
    trigger slot. Skipping this type/subtype check causes early victory.
  - **Original level 17 threshold:** the tick 160 poll remains pending at a
    balance of 9,999 and gives victory at 10,000.
  - **Original area objectives:** levels 4, 6, 11, 12, 16, 19, 24, 25, 27,
    56, 66 and 75 exercise the matching object count in the goal area. The
    probe prepares occupancy through the original cell commit routines.
    Level 16 distinguishes stacks of nine and ten items. Levels 6 and 12
    require the leader at the end marker and the item near a separate house.
    Level 75 requires both delivery and elimination of 114 race-3 units.
  - **Original remaining records:** level 18 requires all 47 race targets
    and 66 qualifying things owned by player 9 or 10 to be gone. Level 28
    accepts exactly nine subtype `0x33` units in its rectangle. Its nested
    sequence creates a unit, pans the camera, and finishes at tick 185.
    The port matches the eight and ten controls and all 25 indexed
    viewport samples with nine units at 80 ms per pump. The dummy SDL
    replay also matched. See “Level 28 nested presentation and AI response”
    in `docs/ww1/memory-map.md`.
    Level 73's victory fixture clears the elimination requirement and
    prepares leader coordinates near the loaded off-map marker `(200, 200)`.
  - [x] **Level 7 reinforcement.** `checks/ww1/check-objectives.py` and
    `objective_boundaries` cover the 39/40 threshold with 30 remaining.
    Equality spawns thing 36 and unit 4 via `0x42310c`. The checks compare
    both records, the local leader target, passability and occupancy,
    then repeat the poll with subtype 54 present. Changing >= to >
    fails creation and the repeat check. Nine timer 160 comparisons
    cover empty, occupied and stacked cells and the first order 3 route.
    All matched in the focused and SDL replays. Reloading the cell after
    removal fails the stacked case. See “Level 7 occupied reinforcement
    cell and first order” in `docs/ww1/memory-map.md`.
  - [x] **Three terminal outcomes.** The local missing-leader path
    sets defeat through command 127. The timer handles ordinary victory,
    defeat and campaign completion through cleanup at `0x415e04` and
    result phase `0x41a892`. See 5.4 for the presentation checks.
  - Level 11 allows delivery at three losses. At four, command 127
    receives player index zero and leaves all result words clear.
    Seven prepared counter and area cases matched WW.EXE at timer 160
    in both the focused test and SDL replay. See “Level 11 loss limit
    and delivery” in `docs/ww1/memory-map.md`.
  - Level 1 visible race 2 units on any edge prevent victory. Hidden
    units are filtered before the penalty check. All eight timer 160
    cases matched WW.EXE in the focused check and SDL replay.
  - All 40 campaign records match the immediate missing-leader
    command and the result screen after leader removal at tick 160.
    Level 13 requires trigger condition 8 before the poll. See
    “Campaign leader removal before timer 160” in `docs/ww1/memory-map.md`.
  - Level 1 lethal hits at 136 and 159 match every timer through
    defeat at 160 and 320. The four special casualty branches at
    `0x42c211` match ten removal cases including Level 7 completion
    value 2. See “Level 1 lethal leader hits and campaign casualties”
    in `docs/ww1/memory-map.md`.
  - Ten prepared lethal hits on the same victims match WW.EXE
    through removal and the next timer, including recruit records and
    death sounds. See “Special unit damage through removal (4.2)”
    in `docs/ww1/memory-map.md`. Level 66 matches both the fresh opening
    and the casualty replay without injected stack values. The final
    edge of the minimap outline supplies the tier-5 visibility word.
    All 40 prepared victories match WW.EXE through trigger cleanup
    and the first rendered statistics page, including the palette.
    Run `python3 -I checks/ww1/check-campaign-results.py` to replay the
    original. All 40 instrumented SDL mission entries passed. The full
    suite passed 152,640 checks.
  - **Level 73 limit.** With all 35 race targets removed, the leader
    check accepts 198 through 202 on both axes around (200, 200).
    Passability-checked movement rejects all 25 positions. These
    facts alone do not establish whether the level is unwinnable.
- [x] **4.3 Computer player and periodic ticks** (`0x41bb84`, `0x4578a0`, `0x451768`) — `check-ai-ticks.py`, `check-campaign-timers.py`.
  - [x] **Campaign timers across 39 missions.** Compare through
    timer 1,000 in each, plus 1,119 and 1,120 on Level 8. The 314
    samples passed 2,198 checks and 470 SDL readbacks. Changing
    the objective and recharge periods failed seven and three checks.
    See `checks/ww1/check-campaign-timers.py --quick` and the matching
    section in `docs/ww1/memory-map.md`. Full regression passed.
    The extended reference includes 1,036 checkpoints through
    20,000 or the first result. A separate port replay matched all 20
    values per checkpoint. The core passed all 7,252 comparisons
    with `WW1_LONG_TIMERS=1`.
  - [x] **Level 13 exploration and command 108.** House 173
    marks player 9's sight from timer 1, changing unit 51's choice
    on timer 1,271. Compare all 29 transfers through timer 20,000,
    including 14 houses. Level 64 covers both prepared kind 8
    transfers. All 70 sight controls, 1,176 mission checks and 178
    SDL readbacks passed. See “Level 13 exploration and command 108”
    in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Door and wall construction and research requests.**
    Level 72 reaches the decision on timer 2 and Level 3 on 15,336.
    Compare the two openings through 3,000 and 16,000 with
    `checks/ww1/check-ai-edges.py` and 11,392 original calls across all
    four sides with `checks/ww1/check-edge-controls.py`. All 486 checks
    and 84 SDL readbacks passed. See the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 55 training prerequisites.** The first checks at
    timer 397 and the next 1,603 updates now run through the side 2
    branch at `0x48e048`. Compare the four sides, missing houses,
    counts and research flags with `checks/ww1/check-ai-upgrades.py`.
    All 182 checks and 34 SDL readbacks passed. See “Level 55 training
    prerequisites” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 20 training assignments.** Player 3 issues command
    132 to worker 313 at timer 475. With startup speed applied,
    worker 310 receives it at 315. The two openings and thirteen
    prepared decisions passed 560 comparisons and 172 SDL readbacks.
    See `checks/ww1/check-ai-training.py` and “Level 20 training
    assignments” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 3 command 67.** Player 5 selects unit 2 and sends
    command 67. With the initial tables this occurs at timer 736.
    With startup speed applied the probe sees it at 373. Run
    `checks/ww1/check-ai-command67.py` for both schedules and 40 prepared
    decisions across tasks 32–36. All 532 comparisons and 301 SDL
    readbacks passed. See “Level 3 command 67” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 64 target ranking.** Vehicle 81 compares vehicle HP
    and distance, then switches to unit ranking when it finds a unit.
    `checks/ww1/check-target-ranking.py` also checks sight tiers and the
    category-one shortcut. All 600 comparisons and 400 SDL readbacks
    passed. The old code failed 323 checks. See “Level 64 target
    ranking” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 10 player 5 requests.**
    Track both request dwords and six construction assignments through
    timer 3052. Forcing task 37 to type 67 fails at timer 1. Task 4
    assigns worker 12 at 1275. See 5.3 for the probe.
  - [x] **Level 15 neutral unit 337.**
    `checks/ww1/check-campaign-openings.py` records the ownerless frame
    at timer 18451, target 305 at 18474 and the adjacent maneuver
    at 18494. Disabling the unit flag change fails the last check
    while the world CRC stays unchanged. See “Campaign openings
    without tips” in `docs/ww1/memory-map.md`.
  - [x] **Level 2 after victory, neutral AI.** Run
    `python3 -I checks/ww1/check-result-display.py --tier5 original`,
    then repeat with `tag` and `zero`. The stack read at `0x45d54d`
    uses the minimap outline's saved EBX. The port checks the first
    8106 timers and the comparison for things 31 and 20. Forcing
    rejection fails the comparison even though the world CRC agrees.
    See “Level 66 profile 2 visibility after the minimap draw” in
    `docs/ww1/memory-map.md` for a second caller. Other unobserved stack
    layouts and tiers above 5 remain outside these comparisons.
  - [x] **Level 4 mode 5 training route.** The campaign replay in
    `checks/ww1/check-level4-ai.py` checks worker 440 through timer 2500.
    At 1121 order 19 selects house 164 and starts a route to (28,98).
    Omitting the target store fails the timer and sequence checks.
    The no-house branch at `0x498042` is verified separately in
    Level 1 root U case 40, including repeated assignments.
  - [x] **Level 4 opening AI through command 13.** Profile `0x4774f8`
    assigns worker 439 to (54,50). The first campaign timer matches
    the RNG, task masks, worker and vehicle records and single waypoint
    at the call to `0x499c70`. Run `python3 -I checks/ww1/check-level4-ai.py`.
  - [x] **Level 4 profile 3 unit loop, first timer.** Verified the
    order assignments, both routes to vehicle 467, the resulting
    waypoints and group removal with `checks/ww1/check-level4-ai.py`
    and the campaign replay in `--verify-diff`.
  - [x] **Level 4 second timer orders 5 and 20.** Match the 12
    exploration routes and three interleaved routes to house 166.
    At order 40 entry after order 15, the RNG and 15 normalized
    thing, unit and waypoint records match. See “Second level 4 timer”
    in `docs/ww1/memory-map.md`. Removing the first draw fails both
    new checks. The full suite passes 2770 checks.
  - [x] **Level 4 order 40 original trace.** Check seven calls to
    `0x43a678`, four route requests and two immediate walks. Forcing
    the branch at `0x4994ac` to skip walking fails the effects check.
  - [x] **Level 4 second timer orders 40 and 18.** Verified all 11
    ground searches, four additional requests and the five unit and
    waypoint records. Changing the fallback tie rule fails three checks.
  - [x] **Level 4 second timer state 6 scans.** Things 454 and 455
    scan for 467 and walk. Match 16 cell calls, both records, RNG
    and four pass maps at `0x490c19`. Rotating the scan fails the
    focused comparison. Full differential suite passes 2775 checks.
  - [x] **Level 4 second task original trace.** Compare request words,
    tasks 2 and 11 and command 129 in `checks/ww1/check-level4-ai.py`.
    See “Second profile 3 task” in `docs/ww1/memory-map.md`.
  - [x] **Level 4 task 11 and command 129.** Frame 2 matches all
    six selector inputs from startup, four worker distances and
    the twentieth route. Using house X for the first distance axis
    fails the worker, route and record comparisons.
  - [x] **Level 4 timers 3–14.** Order 19 walks with temporary state
    zero. Match the original RNG, requests, 22 normalized records
    with first waypoints and four pass maps after every timer.
    Omitting the state restore fails timer 3. The SDL replay reaches
    timer 15 and the full differential suite passes 2789 checks.
  - [x] **Level 4 timer 15 construction reference.** The extended
    `checks/ww1/check-level4-ai.py` verifies the nine links and four
    pass-map updates per cell, building records and worker event.
    Suppressing the tail store fails the new check.
  - [x] **Level 4 subsequent timers through 203.** Run
    `python3 -I checks/ww1/check-level4-ai.py`, `checks/ww1/check-trigger-dispatch.py`
    and `--verify-diff`. The SDL run reaches RNG 0xa00ce2c9. The
    extended suite through timer 339 passes 3,114 checks. See “Level 4 timers
    15–203” in `docs/ww1/memory-map.md`.
    - [x] **Construction.** Worker 439 places house 437 at timer 15,
      pays 600 and queues event 5. Omitting the player tail fails
      timer 15. Check the nine links and the active event queue.
    - [x] **Boarding.** Unit 455 claims 467 on timer 42. Command 89
      stops 454's approach and order 22 keeps 455 aboard. Omitting
      ownership fails timer 42. Removing the return fails timer 43.
      The second vehicle joins the lists at timer 103.
    - [x] **Gathering.** Unit 441 faces the adjacent goal at timer
      119 and starts event 2 at timer 120. Requiring exact arrival
      or changing the delay fails the corresponding timer.
  - [x] **Level 4 stationary order 19.** Unit 436 pays 175 at
    timer 259 and queues event 12. The port follows the six-phase
    training animation through timer 339. Changing the charge fails
    timer 259 and using four phases fails timer 268. See “Level 4
    timers 259–280” in `docs/ww1/memory-map.md`.
  - [x] **Level 4 training completion reference.** The original
    `checks/ww1/check-level4-ai.py` trace covers payment, subtype change,
    exit route and event 21. Omitting the order 43 write fails timer 340.
  - [x] **Level 4 training completion.** At timer 340 follow
    `0x432934` through `0x42b47c` and `0x4721c4`. Compare worker
    436, player lists, house 166, RNG and request bits after the
    exit route. See “Level 4 timer 340” in `docs/ww1/memory-map.md`.
    Omitting the link update for thing 439 fails the comparison.
    The SDL replay matches RNG through 340 and 3,115 checks pass.
  - [x] **Level 4 exit movement.** Order 43 retries at phase zero
    through `0x494e20` and `0x437ca2`. Retrying every tick fails at
    timer 342. The SDL replay matches through 374 and 3,149 checks pass.
  - [x] **Level 4 construction progress.** At timer 375 follow
    worker 439 at `0x42ea3b`, house 437, event 5 and the AI request
    at `0x479338`. Health reaches 6 at timer 383. Doubling the
    category increment fails timer 375. All 3,158 checks pass.
  - [x] **Level 4 release roll.** At timer 384 follow the nonempty
    list at `0x4567e0`, creation inside house 163 and the subsequent
    AI check at `0x490661`. Changing the new unit's facing fails
    timer 384. The SDL replay matches through 440 and 3,215 checks pass.
  - [x] **Level 4 second carried item.** Follow worker 441 at timer
    441 through `0x431834` and `0x43afa0`. Compare terrain, item
    records, return route and movement toward house 29. Changing
    the second item slot fails 441. All 3,287 checks pass through 512.
  - [x] **Level 4 return movement.** Trace the class 3 checks for
    worker 436 at 513, the stationary retry at 536 and occupied
    goal check at 564. Omitting the retry fails at 536. All 3,343
    checks pass through the first delivery to house 29 at timer 568.
  - [x] **Level 4 task 14.** At timer 569 follow `0x4751a2` and
    command 131 for worker 441. Using the task 11 slot fails at 569.
    The SDL replay matches through timer 608 and 3,383 checks pass.
  - [x] **Level 4 task 6.** Unit 470 takes the class 2 path at
    timer 609. Compare both 64-cell searches for worker 436 at 610,
    training and animation for 390 at 626 and order 7 assignment at
    636. Changing the search subtype fails the trace check even
    when the final records agree. All 3,411 checks pass.
  - [x] **Level 4 order 7.** Follow worker 436 from 0x4996b1 at
    timer 637 through the route retry at 663. SDL and 3,466 checks
    pass through 691. A wrong destination divisor fails at 650.
  - [x] **Level 4 ground search.** Follow 442 at timer 692 from
    0x43748a through 0x426344. Compare all four search arguments.
    Changing X fails at 692. SDL and 3,550 checks pass through 775.
  - [x] **Level 4 house exit.** Follow 439 at 0x497ccf and the
    next task 2 evaluation at 0x48f0b4 on timer 776. Compare the
    route, worker slot and request words. Removing the exit fails
    at 776. The SDL replay and 3,575 checks pass through 800.
  - [x] **Level 4 order 19, state 27.** Worker 441 receives command
    98 at 829. Event 12 changes its subtype and routes it from house
    164 at 909. The replay also covers event 13 for 390 at 866 and
    the order 7 step and event 29 setup for 436 at 881 and 888.
    SDL matches through 920. All 3,695 checks pass.
  - [x] **Level 4 stationary exit and gathering.** Compare idle state
    4 for 390 at 922 and the search after worker 440 picks up an
    item at 948. Follow 0x431d14 into 0x426344. Incorrect animation
    and search coordinates fail at 942 and 948. SDL matches through
    timer 1000 and 3,775 checks pass.
  - [x] **Level 4 assignment after training.** At 1336 compare all
    13 calls to 0x48e048, including the four alternatives after
    0x49999a for units 390 and 443. Skipping mask 2 fails the trace
    even with identical unit records.
  - [x] **Level 4 event 29.** At 1368 worker 436 creates class 5
    thing 438. Compare the worker ID, record, cell and pass maps.
    Clearing the worker ID fails at 1368. SDL matches through
    timer 1380 and all 4,155 differential checks pass.
  - [x] **Level 4 occupied exit.** Unit 444 encounters 392 at
    (28,80) on timer 1644. Compare the retry from 0x43d028 and
    route at 0x47247e. Changing the initial direction fails at 1644.
  - [x] **Level 4 waypoint refresh and task 14.** Verify all four
    refreshes at 1704 and the type 28 prerequisite check at 1718.
    Mutating their order or type fails at the corresponding timer.
    SDL matches through 1726 and all 4,501 checks pass.
  - [x] **Level 4 order 20 cancellation and order 15 movement.**
    Worker 388 cancels at 1727. Skipping the owner count decrement
    fails the gathering checksum. Skipping 435's movement at 1960
    fails the walk trace even though the records agree. The original
    replay and SDL RNG agree through 1960. All 4,735 checks pass.
  - [x] **Level 4 order 44 approach and order 15 house search.**
    Unit 436 starts moving at 1990. Unit 435's route to (50,82)
    fails at 1994. Removing dispatch or changing the house center
    fails the corresponding timer. SDL agrees through 2003 and
    all 4,778 checks pass.
  - [x] **Level 4 state 21 and order 44 action start.** Worker
    388 completes training at 2244. Unit 436 steps west at 2183
    and schedules event 29 at 2189. Mutating the direction, price
    table or training increment fails its timer. SDL matches through
    2431 and all 5,206 checks pass.
  - [x] **Level 4 order 44 completion.** Unit 436 creates object
    545 at 2432. Changing its frame fails the gathering checksum.
    SDL matches through 2555 and all 5,330 checks pass.
  - [x] **Level 4 gathering retry and task 7.** Unit 436 searches
    again at 2556. Player 3 checks type 25 at 2688 and dispatches
    worker 553 at 2840. Changing the origin, type or worker category
    fails the corresponding timer. SDL matches through timer 3000.
    The probe now computes the cell map CRC in the guest and
    reproduces the references made with raw map bytes.
  - [x] **Level 4 target search.** At 4097 unit 425 records house
    348 in the owner pair's cache at 0x59e2f0 and chooses 349.
    Event 30 at 4117 leads to group pursuit at 4118. Skipping
    cache reads, retaining stale order state, changing the leader
    balance or changing the follow target fails focused checks.
    Original replay and SDL RNG agree through 4138.
  - [x] **Level 4 house pursuit in range.** Unit 425 stops at
    timer 4139 and turns toward house 349. At 4142 the shared
    health routine refreshes the footprint. The original and
    port agree on 544 current HP, 550 saved HP, the alert and
    targets of units 548, 549 and 552. Omitting the saved HP
    write fails at 4142. SDL RNG matches through 4142.
  - [x] **Level 4 damaged house drawing.** The original and port
    match the 288 by 192 house crop at 4142–4144. The queue
    check covers sprite 0x80010107, fog and the six-timer phase
    wrap. Removing the sprite fails the last two pixel checks.
    Unit 425 receives the three responses at 4145 and restarts
    event 1 at 4148. Bypassing the leader check fails at 4145.
    Original replay and SDL RNG match through 4596.
  - [x] **Level 4 leader effect expiry.** At 4597 unit 435
    consumes bit 30 and retains speed 5. The event and speed
    checks cover 4595–4600. Omitting the clear fails at 4597.
  - [x] **Level 4 release fallback.** At 4608 compare all 14
    subtype checks and the fallback to subtype 23. Changing the
    shuffle divisor fails even with matching RNG and unit CRC.
    The controlled recruitment checks below cover successful selection.
  - [x] **Level 4 empty detour pair.** At 4644 unit 430 receives
    a direct waypoint (155,189). Retaining the empty pair fails
    at 4644. The original replay and SDL RNG agree through 5000.
  - [x] **Level 4 ground search at the current cell.** At 5160
    unit 436 takes state 0x6f, reaches (58,47) and searches again
    at 5169. Forcing state 7 fails both the focused state check
    and the unit checksum. The replay agrees through 6500.
  - [x] **Special recruitment.** Run
    `python3 -I checks/ww1/check-special-recruits.py` for 34 controlled
    threshold cases, creation of subtype 59 and duplicate rejection.
    Accepting equality at 0x456681 fails case 22.
  - [x] **Level 4 continued replay through 8500.** Compare the
    request intervals beginning at 6626, 7048 and 8005. Unit 439
    keeps facing east at 7109 when it pops the head next to an
    occupied gathering goal. Restoring the unconditional turn
    fails at 7109.
  - [x] **Cliff search through event scheduling.** Run
    `python3 -I checks/ww1/check-cliff-search.py` for worker 436.
    Forcing state 8 instead of 0x70 fails at timer 0. The repeat
    search at 8 faces east and kind 3 starts at 9.
  - [x] **Cliff gathering and delivery.** Event 3 expires at 169.
    The worker gathers at 172. A second controlled run adds an
    adjacent cliff and enables fast gathering after 169. Worker
    436 delivers two items at 303 for 900. Reusing the first
    draw fails at 303. Relabeling the first matching neighbor
    fails both component split checks.
  - [x] **Level 4 action 34.** The full replay matches through
    9250. At 9025 and 9026 neither worker class supplies a unit.
    At 9027 worker 439 receives command 135 for house 166.
    Putting task 34 in the order field fails at 9027. At 9110
    command 99 fails payment and the worker leaves.
  - [x] **Paid category 4 research for side 1.** Run
    `python3 -I checks/ww1/check-cliff-search.py`. In the two-item
    case worker 442 starts event 11 at 465 and gains bit 0x800
    at 1186. Reducing the secondary cost by one fails at 465.
    Shuffling only 31 slots fails at 1186. The replay checks
    RNG, research, units, balances and events through 1210.
    See 5.2 for availability across the four factions and the Level 1
    local notice. The Level 4 refund is covered at 30351.
  - [x] **Level 64 category 5 research for side 1.** At timer 1547
    worker 107 receives mask 0x60 after 110 reserves the first bit
    of 0x64. Research becomes 0x20. Omitting the first bit fails
    the block ending at 1550. See “Level 64 site reuse and category
    5 research” in `docs/ww1/memory-map.md`.
  - [x] **Level 4 full load return.** The replay matches through
    10600. At 10517 worker 436 carries items 559 and 561. Order 40
    selects house 29 and sets state 9 before order 44 takes over
    in the same tick. Omitting the full load branch fails at 10517.
  - [x] **Level 4 state 20.** Unit 392 reaches `0x4320af` at 12452.
    Event 13 sets the flag at 12689. At 12692 the unit gains one
    point at U+26, sets bit zero of U+35 and leaves house 166.
    Incrementing by two first fails the unit CRC at 12692. The
    original and port agree through 13000 for the computer owner.
  - [x] **Level 4 house collisions.** The replay checks the exit of 447
    at 13800, the delay for 449 at 13863 and both movement phases
    for 442 at 13899. Changing the exit direction fails at 13800.
    Skipping the mover's phase update changes the unit CRC at
    13899 and the RNG at 13908.
  - [x] **Task 34 without a reachable house.** Worker 436 changes
    from order 21 at 14815 to order 40 at 14816 and order 7 at
    14817. Keeping the stale assignment fails the CRC at 14816.
    The replay checks both request words through timer 15500.
  - [x] **Idle roll after movement restarts.** At 14833 unit 449
    consumes the first roll and retains its direction. Omitting
    the movement check changes the RNG immediately and unit 429's
    exploration point at 14834.
  - [x] **Task 34 with a reachable house.** At 16197 worker 439's
    second search returns house 166 and the route request goes
    from (27,81) to (28,77). The previous port stopped at
    `0x4987f1`. The replay now matches through 18000.
  - [x] **Level 4 state 23.** The replay matches through 21000.
    Unit 389 enters at 18337 and exits at 18577. Unit 442 exits
    at 18590. Both gain two speed points and set U+35 bit 4.
    Adding one instead fails the exit check and unit CRC at 18577.
  - [x] **Level 4 blocked base approach.** At 21289 worker 436
    reaches `0x43b1c8`, repeats (45,66) and requests (44,66)
    at `0x43b734`. Skipping the repeat fails the sequence check
    even though the route and unit records match. All eight
    directions agree in a controlled all-blocked comparison.
  - [x] **Level 4 failed cell payment.** At 23092 worker 436
    cannot pay 600 for order 7. Omitting the state reset fails
    the order check and unit CRC. Order 40 takes over in the
    same timer and the worker moves in state 7 at 23093.
  - [x] **Level 4 state 22.** Unit 388 enters at 23808 and exits
    at 24048. Unit 389 exits at 24077. Adding three instead of
    four to U+28 fails at 24048. The replay matches through 24500.
  - [x] **Level 4 later research.** At 28095 three player fields
    change in the snapshot containing vehicle 467. The vehicle
    record stays unchanged. At 30351 worker 439 receives the
    research refund. Adding one extra credit to the second counter
    fails the balance and gathering checks. The replay matches
    through 30360.
  - [x] **Level 4 category 3 research.** At 31196 worker 436
    selects bit 8 from mask 9. Player 3 advances from 0x3800 to
    0x3808. Omitting bit 1 fails the mask check even though the
    same bit wins. The replay matches through 31200.
  - [x] **Level 4 request bit 0x40.** At 31727 the lookup at
    0x490ab0 leaves bit 0x20000000 clear. Type 23 passes and
    0x4906a3 changes 0x1009b150 to 0x1009b110. Worker 470 gets
    task 6 twice. Suppressing the write at 31727 fails that timer.
    The replay matches through 32000.
  - [x] **Level 4 empty pursuit route.** At 32827 unit 432 reaches
    0x43336b, drops target 345 and acquires 549. At 32828 it
    starts moving again. Setting 0x40000 instead of 0x80000
    fails both checks at 32827. The replay matches through 32931.
  - [x] **Level 4 house loss.** At 32932 house 345 loses its owner
    and event 10 starts. Units 433 and 434 switch to house 346.
    An extra credit fails the player checks. The wrong rubble
    variant fails the pixel comparisons at 32933–32935. The
    replay matches through 33000.
  - [x] **Level 4 remembered rubble.** House 346 keeps remembered
    frame 5 at 33184. The overlay draws rubble and skips hit
    recording. Forcing the hit fails 33184–33186. The replay
    matches through 33200.
  - [x] **Level 4 event 10 expiry.** At 33412 house 345 leaves the
    footprint and active list. Dropping the cached resource and
    skipping its draw fails the record checks and four pixel
    comparisons. The replay matches through 33500.
  - [x] **Level 4 tile hit and remembered damage.** At 33696 tile
    484 deals 6 damage to unit 429 without a contact event.
    One extra point fails both checks. At 33728 house 347 draws
    frames 2 and 3 under fog. Omitting the second draw fails the
    pixels and overlay order through 33730. The replay matches
    through 33800.
  - [x] **Level 4 order 40 retry.** Worker 439 exhausts three
    searches at 33822. Event 6 expires at 33832. The next search
    at 34075 fails and schedules another ten timers. The search
    at 34309 succeeds. Changing the delay to 11 fails at 33822.
  - [x] **Level 4 cached damage after removal.** House 347 leaves
    the live list at 34207. Its cached frames keep the same pixels
    under fog. Omitting the second draw fails 34207–34209. The
    permanent replay matches through 35000.
  - [x] **Level 4 replay after 35000.** Construction, events,
    gathering, unit and pass maps, RNG and both request words
    match through 40000. Removing the request change at 37279
    fails that exact timer. The original probe and the headless
    suite read the same list of transitions.
  - [x] **Level 4 replay through 50000.** The two additional
    WW.EXE batches cover 40001–45000 and 45001–50000. The SDL
    entry run matches RNG on all 49,998 timers. Removing the
    request change at 40001 fails the headless comparison on
    that timer. See “Replaying past 40000” in the memory map.
  - [x] **Opening AI through the first target or route query.**
    `source/ww1/core/ai_tick.cpp` follows profiles 0, 1 and 2 on the opening
    paths. `checks/ww1/check-game-entry.py --tick` compares the RNG, unit
    direction, state, flags, destination and outgoing registers at
    `0x471f48` or `0x443b78`. Clock 1216 exercises the level 1 mode-zero
    movement branch. Adding one to the stored goal x fails all three
    movement cases. See “Opening AI requests” in `docs/ww1/memory-map.md`.
  - [x] **Opening AI through all 13 slots.** `--tick` compares the
    ordered no-match cell scans and route requests, waypoint heads and
    tails, moving flags, RNG and four pass maps. See `source/ww1/core/ai_tick.cpp`
    and `source/ww1/core/unit_route.cpp` for the ordinary-unit paths through
    `0x471f48`, `0x443b78`, `0x42da38` and `0x43a850`. Skipping the
    first scan column or clearing the waypoint tail fails all eight cases.
  - **Original scheduler reference:** `checks/ww1/check-ai-ticks.py` compares the
    ordered trace of 14,410 calls over 448 consecutive level 1 timer ticks.
    The check includes all 13 block arguments and profile dispatches per tick,
    level 4's five-call profile 3 chain, the independent AI and trigger gates,
    and the periodic dispatch order at the 16-, 28- and 160-tick boundaries.
  - [x] **Live recovery at frame 28.** The level 1 comparison checks
    all unit records after `0x451768`. Moving recovery to frame 29
    fails on frame 28.
  - [x] **Live balance reset.** `--search` and `--verify-diff` check
    player 4’s balance of 2,645 on frame 419 and 5,000 on frame 420.
    The live player CRC covers the other slots.
  - **Original periodic state:** prepared level 1 runs check visibility and
    cache reset gates at tick 16, unit recovery at tick 28, and the selective
    player balance refresh at tick 420.
  - **Original AI route reference:** the first level 1 tick with AI enabled
    issues seven routes. The probe checks their original register arguments
    and RNG states, then follows thing 8 through occupancy transfer on tick 5
    and waypoint cleanup on tick 8. With AI disabled it stays in the source
    cell. Skipping the route call or the cell commit fails.
  - **Original AI construction reference:** level 4 spends 600 from player 3's
    balance on tick 15, creates house 437 at `(53, 49)`, and appends it to the
    house list. The probe checks the original creation arguments and the
    corresponding occupancy and list writes. Suppressing the tail write
    fails even though the house is present on the map.
  - [x] **First level 1 AI order and pursuit.** `check-live-loop.py`
    follows `0x494830` on frame 39. Unit 219 chooses target 681.
    The two scores are 14 and 11. Both output dwords are 2.
    `0x45bac8` assigns units 219 and 7. Unit 7 requests a pursuit
    route on frame 40. Changing either score or the two-tick delay
    fails the comparison.
  - [x] **Category 4 group order.** On frame 349 the jump table at
    `0x4947fc` sends unit 263 to `0x494d09`. The call at `0x494d23`
    assigns target 5 with EBX zero. Compare `--drop` and `--verify-diff`.
  - [x] **First AI mode change.** On frame 61 `0x47714c` counts 29
    units for player 4 and `0x492ca1` writes mode 2. The comparison
    includes all 13 mode dwords and detects mode 1 in place of 2.
  - [x] **First clear pursuit line.** Compare `0x45cb6c` across
    9,025 endpoints after frame 74. Unit 219 reaches the clear
    return in `0x45ced0` on frame 75. Removing the initial
    half-step fails the sweep.
  - [x] **First pursuit event and two stationary ticks.** Frame 75
    consumes two draws at `0x432f80`, stops unit 219, frees the
    route, schedules kind 1 with delay 23 and writes the offsets
    at `0x433074`. Adding one tick fails event field 13. Frames
    76 and 77 repeat the draws while the event remains pending.
  - [x] **First pursuit sound.** On frame 78 `0x47c368` selects
    0x8002000f for unit 219. The view check clips it before fog.
    Changing the resource or skipping clipping fails the comparison.
  - [x] **Second level 1 order.** On frame 109 unit 218 selects 681.
    The second score is zero and leaves the previous search row 88
    in the output slot. Preserving the original stack depth in the
    probe agrees with the separate unwrapped caller. Zeroing the
    row in the port fails the order and decision check.
  - [x] **Blocked pursuit of unit 8.** In the level 1 research replay
    units 2 and 4 encounter blocked sight at `0x45cf1f` on timers
    635–651. Treating blocked sight as clear fails timer 635.
    Setting thing 2's +16 mask 0x40 before timer 637 isolates the
    restart at `0x45d13a`. Omitting it leaves 0xc2 instead of 0x82
    and fails the state comparison in both builds.
    The saved goal stays at distance five and is replaced at six.
    Disconnecting the target stops things 2 and 4 on timers 637 and
    638. All 45 focused SDL comparisons passed, including pass maps.
    The full suite passed 152,685 checks.
  - Level 3 player 5's side 3 request selector dispatches task 17
    to worker 729 on timer 15. See `checks/ww1/check-combat.py`.
  - **Remaining:** other house and visibility cases, indirect and queued
    routes, later AI decisions and longer periodic checks.
- [x] **4.4 Live mission loop** (`0x41fd58`, `0x41a4c0`) — **Gate:** `check-live-loop`, 30+ full frames
  from a real startup: entities, players, AI, timers and the exact RNG state.
  - [x] **First timer through fog drawing.** Run
    `python3 -I checks/ww1/check-game-entry.py --tick`. The core enters
    `0x41bb84` from the campaign menu, calls `0x4601c8`, then enters
    `0x41a4c0` with tips enabled. The checks include the frame buffers
    at `0x4c2de8`, eight AI tables and the 518 × 453 viewport. Both
    full playback and Escape reached the level 1 tips window in SDL runs.
    See `source/ww1/core/game_entry.cpp` and `docs/ww1/memory-map.md`.
  - [x] **First Flip and subsequent tips frames.** The pending frame at
    1136 waits for deadline 1178. Changing the deadline comparison to
    exclude equality fails seven cases. `checks/ww1/check-game-entry.py --tips-frames`
    checks 32 level 1 Flips, RNG, pass maps, timer and tips state. The
    world counter remains zero.
  - [x] **Close tips through the first sight update.** Run
    `python3 -I checks/ww1/check-game-entry.py --world` for all four
    campaign openings and a level 1 pending frame. At (345, 240)
    a pending page flips before the world counter advances. The
    comparison includes both display pages, drawing lists, RNG and
    visibility state. SDL entry with movie skip and full playback
    reached the cursor update after advancing and closing tips.
  - [x] **First world cursor update.** The `--world` cases
    run through the cursor call at `0x41a92f` (5.1). Full playback and
    Escape both reached `0x4295a8` under dummy SDL.
  - [x] **Opening events through first unit dispatch.** All 16
    `--world` checks reach `0x4391e8` with matching thing pointer,
    index and probe clock. Four level 1 variants exercise event expiry,
    a frozen timer, short reload and the kind-5 house lookup. Skipping
    the shifted entry after removal fails the expiry and house cases.
    SDL reached the unit call on both movie paths.
  - [x] **First two off-map units.** `checks/ww1/check-game-entry.py --world`
    compares both complete thing and unit records, the owner counters,
    RNG and the next drawing dispatch. The level 1 variants cover a
    forced turn, animation rescaling, release command 0x71 and a
    separate unit clock. Omitting the idle roll fails all 16 checks.
  - [x] **Drawing queues through the first on-map unit call.**
    The 19 `--world` cases compare the ordered `0x429134` calls,
    remembered frames, sprite and marker nodes, priority buckets,
    hit banks and next unit arguments. Level 1 variants exercise
    mirroring, equal priorities and the frame 15 marker table.
    Dropping the previous tail link fails levels 15 and 22 and the
    shared-priority case. Both SDL movie paths reach `0x4391e8`.
  - [x] **First on-map unit update in each opening.** The 19
    `--world` cases now compare state after `0x4391e8` returns,
    including both records, script slot and route endpoints. The
    level 8 unit checks the adjacent cell and advances its walking
    animation. Suppressing the phase advance fails this comparison.
    Both SDL movie paths reach kind 4 at `0x42963a` in level 1.
  - [x] **Level 1 opening entity pass and terrain redraw.** The
    `--world` case compares 677 drawing dispatches, 50 sprite nodes,
    87 marker nodes, 17 sound requests, unit state, pass maps and
    display pages after `0x47bb34`. No sound starts in this case.
    Skipping kind 4 fails dispatch order and count. A level 8
    variant fails if the neutral subtype 5 walker uses six frames.
  - [x] **Level 1 queued sprites and fog.** The `--world` checks
    compare the backbuffer before and after fog, including a mirrored
    variant. Disabling mirroring fails all three pixel checks. See
    “First level 1 world presentation” in `docs/ww1/memory-map.md`.
  - [x] **First level 1 world presentation.** The 28 `--world` cases
    include the minimap marker pass and the complete tick at 1240.
    The port matches the original front and back pages, RNG, unit
    state, pass maps, pending flag and deadline. Removing marker
    pixels fails both the HUD and presentation comparisons.
    Both SDL movie paths reach `0x4388c3` on the next world step.
  - [x] **700 consecutive level 1 world frames.** Run
    `python3 -I checks/ww1/check-live-loop.py` and `--verify-diff`.
    The port continues from the campaign menu and first presentation
    through clock 44578. All 700 page exchanges match, including both
    page CRCs, RNG, timers, entities, players, AI, occupancy, pass
    maps, visibility, events, waypoint chains and script lists.
    See “Level 1 live loop” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 without tips in mode 5.** Run
    `python3 -I checks/ww1/check-live-loop.py --campaign`. Compare the
    timer, RNG, passability, occupancy, fog and event table through
    14130. The minimap changes at (546,171) on timer 14128. Thing 292
    queues frame 4 before its animation advances. Substituting frame
    zero fails the sprite check while the minimap still matches.
  - **Other campaign openings without tips (verified through 2000).**
    Run `python3 -I checks/ww1/check-campaign-openings.py` for WW.EXE
    references. Levels 8, 15 and 22 match all six fields. Level 8
    sets its loss word on timer 1120 and stops advancing. Dropping
    group orders fails level 8. Changing the race frame on level 15
    or skipping the pursuit offsets on level 22 fails the respective
    actor check even though the world records still match. The loss
    word is checked before and after timer 1120. See “Campaign openings
    without tips” in `docs/ww1/memory-map.md`.
  - **Original opening AI schedule.** `checks/ww1/check-game-entry.py --ai`
    compares the ordered register arguments and call sites through
    `0x41bd08` for all four opening missions. With tips visible all
    13 slots dispatch while the world frame counter stays at zero.
  - **Original reference in progress:** `checks/ww1/check-loaded-move.py`
    exercises 36 consecutive timer messages through `0x41fd58` and
    `0x41a4c0`, with one 640 × 480 indexed capture per Flip. It matches every
    frame's sampled unit state and deadline, occupancy, explored and fog
    tables, minimap, and CRT RNG to the existing replay. Erasing the backbuffer
    between frames fails on frame 3. Regenerate the frame checksums with
    `python3 -I checks/ww1/check-loaded-move.py --presentation-grid`.
  - **Original state differential:** on all 36 ticks, the display-enabled
    and display-stubbed replays also match the whole thing, house, car,
    player, AI and event tables. All 255 unit records match outside the
    two waypoint addresses. Each chain is compared by ordered payload
    and length, with its tail validated in each replay. Changing the
    first waypoint's x value in one replay fails on frame 1.
  - **Script heap differential:** the same 36 ticks compare trigger records,
    ordered typed arguments and thing membership, and the script lists
    attached to things. The first tick has 39 occupied slots and 13 things
    with each kind of list. The outer scheduler runs one trigger evaluation,
    13 AI block calls and one route-consumer call per tick. A changed linked
    argument or a skipped trigger evaluation fails on the first tick.
  - **Beyond the gate:** compare other missions and heap-owned state
    beyond waypoint and script chains. The controlled SDL run matched
    both pages and RNG through frame 700. A real-time
    mouse-skip run reached `0x433219` from saved tip 12 and a later
    run reached `0x437c16`. Controlled cases cover both branches
    with different timing (3.2 and 3.3). The next saved tip 12
    run reached `0x4382de` after 370 presentations. After porting the
    retry (3.2), another launch reached the 1,800-presentation limit.
    Exact real-time timing equivalence is still unknown.
    Two full-movie launches from tip 12 reached `0x4442d0`. The
    logged run took unit 7 from (22,83) toward (22,63) on frame 40.
    See “Next branch” in `docs/ww1/memory-map.md`.

## Phase 5 — HUD, input, menus, saves (game logic in `source/ww1/core/`)

- [x] **5.1 Cursor resolver and hit tests** (`0x41b868`, `0x422598`, `0x423e58`) — `check-cursor`.
  - **Original input and hit tests:** `checks/ww1/check-cursor.py` checks signed
    mouse coordinates, window scaling, native cursor suppression, inclusive
    sprite rectangles, reverse draw order, owner filtering, and house
    footprints from the original map-cell lookup.
  - **Original timed cursor:** levels 1 and 4 resolve real rendered hit lists
    through two timer frames after `WM_MOUSEMOVE`. The fixtures check terrain,
    the x=517 panel boundary, command mode, hidden and excluded units, and
    a house's interior and edge. The panel sprite is checked for all four
    factions. Cursor-layer drawing is stubbed in these fixtures.
  - [x] **Opening cursor drawing.** `checks/ww1/check-game-entry.py --world`
    compares cursor state and both display pages across all four opening
    missions. Level 1 variants cover x=517, command mode 3 and a prepared
    one-pixel hit on thing 1 with and without unit flag 1. Making the
    bottom edge exclusive fails the unit animation comparison.
  - [x] **First level 1 hit bank.** The opening `--world` cases
    compare counts and both generated banks through presentation.
    Writing to the active bank instead of its opposite fails both.
  - [x] **Level 4 hit banks and cover.** `checks/ww1/check-cursor.py` and
    `--verify-diff` compare both banks, 320 owner-filter queries and
    cursor animation at the edge and interior through five timers.
    Three prepared unit hits isolate `0x44c674`. Ignoring cover fails
    the covered origin. Ignoring owner equality fails eight frames.
    A temporary port replay also matched all 26 timed observations,
    12 sprite cases and eight map-cell cases from the original probe.
- [x] **5.2 HUD, panels, command buttons, notices** (`0x4181b4`) — pixel-exact.
  - [x] **Level 1 secondary gauge with zero maximum.** Unit 2 uses
    base frame 15 without event 28. Two prepared event durations test
    the timed bar and one-pixel minimum. Dropping the minimum fails
    only the last frame of the control-group replay.
  - [x] **Mode 2 without selection.** `checks/ww1/check-panel-hints.py` and
    `--verify-diff` compare two full level 1 frames and five command
    member lookups. A dummy SDL replay matched both frame CRCs.
    Restoring the stop at `0x44ca14` fails both frames.
  - [x] **Mode 2 overlay drawing and hints.** `checks/ww1/check-command-overlay.py`
    and `--verify-diff` compare 20 full frames with prepared rows and
    285 hire prices. A temporary dummy SDL replay matched all 20.
    Including the right edge fails four frames. Changing the class 12
    price for subtype 54 fails the price check.
  - [x] **Level 1 selection rows and M/A activation with effects off.**
    Compare ten lists, 68 subtypes in five states, five generated buttons
    and Z M A M Z through Flip. Dropping the group 0x40 exception,
    skipping saved unit state or changing the slot stride fails the replay.
  - [x] **Ability mask at 0x455674.** Compare 32 prepared queries
    across four races and the natural level 64 AI calls through
    timer 790. Removing the category 9 filter fails cases 1, 9 and 17.
  - [x] **Research availability and H.** `checks/ww1/check-research.py`
    compares 150 masks and rows across four races, including reservations
    and cost boundaries. Clearing all bits per reservation fails 11 cases.
    `checks/ww1/check-research-key.py` checks command 99 and 740 timers
    including the grant and local notice on timer 721. Changing the
    notice fails that timer. A temporary dummy SDL replay matched all
    740 frames and RNG states. Full suite passed 62,656 checks.
  - [x] **Pre-timer display probe.** Before H and after H the original
    has zero flips and an unchanged, nonblack live page. The black
    capture was unused storage. Mutating one live pixel fails the
    probe. All 741 regenerated samples match.
  - [x] **Construction availability for all four factions.**
    `checks/ww1/check-build-limits.py` compares 1,892 reason masks at
    `0x4508dc`. Changing the cost boundary, race 2 limit and race 0
    upgrade fails 57 checks. The B replay checks the empty-menu notice
    and subtype 57 portrait. A wrong portrait fails three frames.
  - [x] **Level 1 ability rows and right-click selection.**
    `checks/ww1/check-ability-rows.py` exercises L, hover and selection
    of unit 4 in 148 prepared cases. All 740 focused samples and 444
    dummy SDL frames match. Full suite passed 102,425 checks.
    Swapping race 3 bits 17 and 18 fails on L in 17 cases. See
    “Level 1 ability rows and right-click selection” in `docs/ww1/memory-map.md`.
  - [x] **Group 5 purchases at 0x44fb60 and order 41.**
    `checks/ww1/check-ability-purchases.py` checks 20 grants, exact and
    insufficient funds, and payment after walking to a category 5
    house. All 17,720 focused checks and 177 SDL frames match. The
    full suite passed 120,145 checks. Raising the price or
    changing the saved choice fails sample 1 of cases 21 and 22.
    See “Level 1 ability purchases and order 41” in `docs/ww1/memory-map.md`.
  - [x] **Order 41 house loss and relocation.** Full suite passed 123,483 checks.
    `checks/ww1/check-ability-purchases.py --loss` tests seven changes to
    the house footprint and list. All 3338 samples and 116 dummy SDL
    frames match. Skipping the last assignment, leaving events queued
    and suppressing the replacement route fail cases 25, 26 and 30.
    See “Training house loss and relocation during order 41” in
    `docs/ww1/memory-map.md`.
  - [x] Level 22 race 0 AI response at `0x493f48`. Five prepared
    state 51 hits cover commands 51, 52 and 54, a failed roll,
    low mana and previously learned abilities. All 75 state and
    frame comparisons matched, including the dummy SDL replay.
    Strict mana comparisons failed 27 samples. The full suite
    passed 123,558 checks. See “Level 22 race 0 spell responses”
    in `docs/ww1/memory-map.md`.
  - [x] Level 22 race 1 and 2 spell responses to units. Eleven
    prepared hits cover commands 55, 62, 63 and 64, including both
    conversion outcomes and pursuit. All 165 state and frame checks
    matched WW.EXE and the dummy SDL replay. Strict mana tests and
    disabling conversion failed 63 checks. Full suite passed 123,723
    checks. See “Level 22 race 1 and 2 spell responses to units”
    in `docs/ww1/memory-map.md`.
  - [x] Trace race 1 command 56 against a house via `0x493c5c`
    and `0x49433d`. Seven prepared Level 1 calls match 70 samples,
    63 SDL frames and 70 separately traced RNG states. Taking the
    last tie fails 50 comparisons. Full suite passed 123,793 checks.
    See “Level 1 race 1 command 56 against houses” in
    `docs/ww1/memory-map.md`. Natural house targeting remains unverified.
  - [x] Verify D and U at `0x44eecb` and `0x44eef4` through item
    placement and passenger release. Ten prepared Level 1 cases
    matched 280 samples and 260 SDL frames. Changing the search
    direction and suppressing passenger release failed 159 checks.
    Full suite passed 124,073 checks. See “Level 1 drop and unload
    commands” in `docs/ww1/memory-map.md`. Audio playback and the
    subtype-change caller remain unverified.
  - [x] Verify G at `0x44ef1c` through selection trimming and
    release at `0x4282d3`. Three Level 1 runs matched 78 checkpoints
    and 78 dummy SDL frames. Taking the last flagged member failed
    24 checks. Full suite passed 124,151 checks. See “Level 1 G
    formation order” in `docs/ww1/memory-map.md`. Other leader classes
    and edge clipping remain open.
  - [x] **Level 1 C spell rows at 0x44ef4a and 0x44e530.**
    `checks/ww1/check-ability-rows.py --spells` covers all four races,
    hover and right-click selection. All 180 samples and 108 dummy
    SDL frames matched. Omitting race 2 bit 5 failed ten samples.
    Full suite passed 124,331 checks. See “Level 1 C spell rows”
    in `docs/ww1/memory-map.md`.
  - [x] Trace group 2 spell selection at `0x44fa1c`, mana rejection
    at `0x45564d` and both branches of `0x454d98` through casting.
    `checks/ww1/check-spell-keys.py` compares all 20 shortcuts at exact
    cost and one mana below. All 360 samples and 280 SDL frames
    matched. Mutations failed 26 checks. Full suite passed 124,691
    checks. See “Level 1 spell shortcuts and casting” in
    `docs/ww1/memory-map.md`. Vehicle and house fallback targets and
    longer-term effects need separate verification.
  - [x] **Level 1 O and Y orders 91 and 90.** Check the balance cap,
    healing, event 30 replacement, order 124 expiry and music switch
    via `checks/ww1/check-leader-keys.py`. Nine cases matched 122 samples
    and 104 SDL frames. Six additional stream cases cover 0x47c8d4.
    Mutations failed 28 checks. Full suite passed 124,819 checks.
    See “Level 1 leader commands O and Y” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 W gathering orders.** Root bit 10 at `0x44f08f`
    and the cliff check at `0x428137`. Six adjacent and distant
    cases in `checks/ww1/check-gather-click.py --work` matched 2,022
    samples and SDL frames. Omitting the second cliff code failed
    336 comparisons. Full suite passed 126,841 checks. See “Level 1
    W gathering orders” in `docs/ww1/memory-map.md`.
  - [x] Port R at `0x44f0b2` through order 49, event 20, payments
    and completion for same-owner vehicles and houses. All 901 samples
    and 14 SDL replays matched. A one-HP vehicle increment failed 380
    checks starting at timer 33. Full suite passed 127,742 checks.
    See “Level 1 R vehicle repair, original trace” in `docs/ww1/memory-map.md`.
  - [x] Trace zero-HP house ownership transfer at `0x42ef69` through
    `0x44be14`, including both owner lists and visibility. All 1,141
    repair checkpoints and 18 SDL replays matched. Clearing the new
    tail failed 72 checks starting at timer 25. Full suite passed
    127,982 checks. See “Level 1 R house ownership transfer”.
  - [x] Verify root bit 12 at `0x44f0db` through order 92. All 81
    withdrawal checkpoints and nine SDL replays matched. Skipping
    the zero-value item failed nine group checks. Full suite passed
    128,063 checks. See “Level 1 root T withdrawals” in `docs/ww1/memory-map.md`.
  - [x] Verify root N (bit 13 at `0x44f15c`) through order 9,
    including the carried items from T. All 777 T/N samples and
    17 SDL replays matched. Removing the nearest base lookup failed
    486 checks. Full suite passed 128,759 checks. See “Level 1 root
    N deliveries” in `docs/ww1/memory-map.md`.
  - [x] Verify root I (bit 15 at `0x44f246`) through `0x44dc2c`,
    submenu selection and upgrade effects. All 7,617 samples and
    279 SDL frames matched in 30 cases. Retaining order 20 after
    completion failed 46 checks. Full suite passed 136,376 checks.
    See “Level 1 root I upgrades” in `docs/ww1/memory-map.md`.
  - [x] Trace root U (bit 16 at `0x44f2fc`) by unit category
    through `0x44df9c` and `0x44e0a4`, selection and effects.
    All 12,354 samples and 442 SDL frames matched across 42 cases.
    Skipping assignment 38 failed 104 checks from timer 52. Full
    suite passed 148,730 checks. See “Level 1 root U transformations”
    for case 39's probe-only stack words and the local house exit.
  - [x] Root S (bit 17 at `0x44f473`) through local order 93.
    Five prepared Level 1 selections matched 20 samples and 15 SDL
    frames. Restricting dispatch to member 4 broke eight checks.
    See “Level 1 root S and order 93” for selection and mask coverage.
  - [x] Root H (bit 18 at `0x44f4e5`) through local order 94 for
    neutral owners 11 and 12, subtypes 12 and 18. Seven open rows,
    28 samples and 21 SDL frames matched. Raising the price by one
    broke 12 samples. See “Level 1 root H, neutral hiring”.
  - [x] Local order 94 at `0x48c3af` through `0x42bc5c`, payment,
    placement and the failed placement relink at `0x48c612`.
    Seven prepared Level 1 cases matched 28 samples and 21 SDL
    frames. Omitting the relink broke four samples. See “Level 1
    root H, local inn placement” for the unreimbursed payment.
  - [x] Scheduled ordinary recruitment into a prepared Level 1 inn.
    Thing 7 appears at timer 768 with Thing+16 zero. Right-clicking
    sets flags 5 and opens the S/H row. Two balances matched 30
    samples and 26 SDL frames. Skipping the first interior column
    broke 20 samples. See “Level 1 scheduled inn selection”.
  - [x] Scheduled special choice at `0x4563c7` through creation,
    selection and hiring. The seeded Level 4 replay matched all 11
    candidate checks in order, 15 samples and 13 SDL frames. See
    “Level 4 scheduled special inn selection” for the prepared
    recipient and the shuffle divisor negative control.
  - [x] Root W (bit 20 at `0x44f5e4`) through order 96. All members
    use the command actor's race. Eight Level 1 cases matched 32
    samples and 24 SDL frames. Using each member's own race broke
    20 samples. See “Level 1 root W, order 96”.
  - [x] Root Q (bit 21 at `0x44f65b`) through local order 102 at
    keydown. Four Level 1 actor and state comparisons and four SDL
    frames matched. Clearing the pending byte broke the leader case.
    See “Level 1 root Q, order 102”.
  - [x] Level 1 single-player pause timer `0x41bacc` through mode 6,
    the nine nodes and both entry flips. Skipping the second pass
    broke all 16 samples. See “Level 1 pause menu and Escape”.
  - [x] Pause hover `0x46e736` and Escape `0x46e7d9` through cleanup
    and two resumed game timers. The two replays matched 16 SDL
    samples, including the unchanged hover and keydown.
  - [x] Mouse resume (action 20 at `0x46f0a8`) through palette
    restoration, handler switch and two resumed frames. The centre,
    inclusive corner and cancelled release matched all 24 new samples
    and SDL frames. Omitting the palette call broke six samples.
    See “Level 1 pause menu mouse resume”.
  - [x] Actions 7, 15 and 16 through confirmation at `0x46c444`,
    drawing at `0x46d027`, hover and cancellation. All 39 samples
    and SDL frames matched. Excluding x 374 from No broke 15 samples.
    See “Level 1 pause confirmations and cancellation”.
  - [x] Confirm quit via Yes at `0x46c508` and `0x46c597` through
    both blank pages and the posted close message at `0x46c5e2`.
    Six samples and two SDL exits matched. Posting early broke both
    release checks. See “Level 1 confirmed Quit Game”.
  - [x] Confirm return to main menu at `0x46c543` through cleanup
    and the first menu presentation. Eight samples and SDL frames
    matched. Skipping cleanup failed all eight state checks. See
    “Level 1 confirmed Return to Main Menu”.
  - [x] Confirm restart at `0x46c5ee` through reloading Level 1 and
    three game timers. All eight samples and SDL frames matched.
    Ignoring the scenario tag broke four samples. See “Level 1
    confirmed Restart Scenario”.
  - [x] Review Scenario Goal (action 17 at `0x46f5f6`) through
    drawing at `0x46ce90` and dismissal by click and Enter.
    Both pages matched at 50 samples in the core and SDL replays.
    Rounding up broke 32 samples. See “Level 1 Review Scenario Goal”.
  - [x] Change Sound Options control list (action 13 at `0x46f23c`
    through `0x4705b4`). See “Level 1 Change Sound Options control list”.
  - [x] Draw Change Sound Options at `0x46d195` on both pages.
    See “Level 1 Change Sound Options redraw” in docs/ww1/memory-map.md.
  - [x] Sound controls and return through `0x46f305` and `0x471020`.
    See “Level 1 sound controls and return” in docs/ww1/memory-map.md.
  - [x] Active effects buffer volume at `0x41149d` with controlled responses.
    See “Level 1 effects volume on Q and Escape”.
  - [x] Effects preview status and reuse at `0x410e03`, `0x410e18`,
    `0x410eac` and `0x410ffc`. See “Level 1 effects preview and buffer reuse”.
  - [x] Preview creation, split copy and playback at `0x4111f8` and
    `0x411140` with controlled DirectSound responses.
  - [x] Stop inactive loops and result effects at `0x410f24` and
    `0x410f58`. See “Effects startup, stop order and SDL mixing”.
  - [x] Command and order voices at `0x41d23f`, `0x41e229` and
    `0x41ea50`. See “Command and order voice requests”.
  - [x] Verify requested-loop playback, stopping and muted restart at
    `0x47c70c`. See “Level 1 requested loop at 0x47c70c”.
  - [x] Verify the effect stop for victory, defeat and completion and
    its absence on briefing entry. See “Mission movie effect stop at 0x478803”.
  - [x] Verify active-device requests for single selection, group drag,
    tips and briefing. See “Selection, tip and briefing effects”.
  - [x] Verify active-device requests for construction, alerts and spells.
    Research and training completion follow local ownership. See
    “Mission effects and local completion sounds”.
  - [x] Change Game Options (action 14 at `0x46f5b6`) through
    `0x46ff30`, controls and return. The Level 1 replay checks 118
    events and eight resumed frames, including both pages, saved
    settings, health bars and camera movement. See “Change Game
    Options and resumed play” in `docs/ww1/memory-map.md`.
  - [x] Save Current Game and Load a Saved Game (actions 19 and 1 at
    `0x46f62c` and `0x46f6c5`) through native dialog callbacks, cancellation
    and return to the Level 1 mission. See 5.6 for file verification.
  - [x] Category 12 pricing (`0x4569fc`) and subtype 52–66 processing
    (`0x456c94`). The 38 new cases compare 152 samples including
    script records and 114 SDL frames. Disabling subtype 66 conversion
    broke four samples. See “Level 1 category 12 hires” for thresholds
    and two additional temporary rejection checks.
  - [x] Verify remaining nonzero masks through AI order handlers, other dispatch
    targets at `0x44ec8c` and active effects at `0x411226`. Level 22
    race 3 research and Level 1 root bits 22 and 23 matched 363
    samples in the core and instrumented SDL runs. See “Level 1 root
    bits 22 and 23 and Level 22 research masks” in `docs/ww1/memory-map.md`
    for the negative controls and active-device coverage.
  - [x] **Panel hover and status text.** The level 1 no-tips replay
    compares 24 presentations, including entry, exit and expiry of an
    inline message. Six full pointer grids cover empty selection, four
    factions and occupied slots. Excluding the right edge fails all six
    grids. Freezing the countdown fails frames 22–24. A temporary dummy
    SDL event replay matched all 24 strip checksums.
  - [x] **Opening HUD.** `source/ww1/core/hud.cpp` draws the player panel,
    empty selection panel, minimap surround and status strip. Run
    `python3 -I checks/ww1/check-game-entry.py --panel` for all four upper
    rectangles at (518, 0) with campaign names from RES.000.
    Changing the leader health fill from 93 to 92 fails all four.
  - [x] **First no-tips Flip.** `checks/ww1/check-campaign-openings.py`
    and `--verify-diff` compare the full indexed frame on levels 1,
    8, 15 and 22 with default player names and centered cursor.
    The probe restores the cursor routines and uses the destination
    surface pitch for each saved background. Omitting the name
    fails the frame comparison while world records still match.
  - [x] **Opening minimap and tips.** The `--tick` probe compares the
    640 × 480 indexed backbuffer after `0x4184c8` and `0x48d9c0`,
    the panel redraw counters, clip, font, cursor, hint and RNG.
    Excluding x=145 from the left button fails the 19 HP case.
  - [x] **Tips controls and cursor presentation.** `checks/ww1/check-tip-buttons.py`
    verifies 16 messages including wrap, press cancellation, mismatched
    releases and two registry writes. The SDL port saves a DWORD in its
    per-user preferences directory. Advancing by two instead of one
    fails frame 3 in `--tips-frames` and 14 input cases.
    Selection and inline messages are covered by the command and panel replays above.
  - **Notice animation** — `ww1::advance_notice` ports `0x413c98`.
    `checks/ww1/check-notice-step.py` and the in-binary checks cover 19
    states, including both endpoint reversals, zero and infinite repeats,
    signed visibility, deadline wrap and message 0x1404 after the final
    frame measurement. Suppressing the upper reversal fails the bounce
    check. `ww1::tick_notice` ports the 0x410b5d timer branch through
    0x413dc0. Eight `checks/ww1/check-notice-timer.py` traces cover early
    return, both layers and all five redraw gates. Removing the draw
    layer XOR fails both redraw cases.
  - **Notice layers** — `NoticeLayers` implements 0x413c40 and 0x413e30
    on existing surfaces, including the notice path of 0x413710.
    Eight `checks/ww1/check-notice-layers.py` cases compare state and pixels
    after draw and erase against replayed original blit calls. Clearing
    the saved width on full clipping fails both offscreen cases.
  - **Notice surface replacement** — `NoticeLayers::build_surfaces` ports
    0x413ab4 through the DirectDraw method boundary. Ten cases from
    `checks/ww1/check-notice-surfaces.py` exercise 0x413eb8 with existing and
    empty slots, invalid ranges and failed allocations. Excluding the last
    frame fails four cases.
  - **Notice sequence** — `IndexedNoticeDevice` owns both save surfaces.
    `IndexedMissionScreen` shares them across show, timer, present, hide
    and resume. Ten consecutive checkpoints in
    `checks/ww1/check-notice-sequence.py` compare state and all four indexed
    surfaces against replayed original calls. Omitting the post-flip erase
    fails at the first flip and all six later checkpoints. The later
    `--world` probe compares both indexed mission pages with cursor
    drawing enabled. Moving the map cursor one pixel failed four
    cases. See “Mission display notice comparison” in `docs/ww1/memory-map.md`.
    Native display hardware is outside the indexed pixel comparison.
  - **Timer dispatch** — `source/ww1/core/timer.{hpp,cpp}` ports one iteration
    of 0x410b00 and the stream refill at 0x410990. Fourteen original
    traces in `checks/ww1/check-timer-dispatch.py` cover suspension, cursor
    edges, failed and split locks, wrap, end padding and message 0x1500
    before the notice step. Uniform byte padding fails four cases.
    The notice sequence runs the full iteration with no active stream.
    Independent timer thread scheduling remains open.
  - **Mission music** — `mission_music` and `start_stream` in
    `source/ww1/core/timer.cpp` port the RES.003 path of 0x47c854 through
    0x41165c, RIFF parsing, seek, buffer reuse or replacement, initial
    refill and Play. `IndexedMissionScreen::sound` uses the supplied
    `StreamIO`. The 27 `checks/ww1/check-stream-start.py` traces include
    stops, failed creation and playback, short tracks, volume settings
    and the leader music selector.
    Installing the id early fails two cases. Changing the volume scale
    fails three. The window procedure branch for 0x1500 now restarts
    from the current id after the screen callback. Using lParam fails
    four cases. Live mission event routing remains open.
  - **Frame cache** — The notice sequence uses `FrameCache` in
    `source/ww1/core/draw.{hpp,cpp}`. Eleven `checks/ww1/check-frame-cache.py`
    checkpoints cover repeated frames, full resource ids, counter wrap,
    saved HRESULT, pixel copies and two clears. Masking the id high bit
    fails steps 5 through 11. Only successful indexed surface operations
    are covered. DirectDraw failures and display reset remain open.
  - **Original minimap HUD reference:** `0x4184c8` blits the map, draws
    its queued markers and overlays the camera outline. The level 1
    timer fixture checks the resulting region at Flip. The consecutive
    run also observes panel drawing during the first two timer ticks and
    checks the retained pixels. The opening HUD and first no-tips Flip
    checks above include the panel and cursor.
- [x] **5.3 Mouse, selection, placement previews, hotkeys** — `check-input`.
  - [x] **Alt route preview and entry.** The original and the port
    matched at 74 preview cases and 94 Level 1 checkpoints for units,
    groups and four vehicle types. A temporary SDL launcher showed the
    preview, accepted two clicks, and matched six post-order frames.
    See “Alt route preview and entry” in `docs/ww1/memory-map.md` for the
    mutation checks. Full regression passed. Native GDI rasterization
    remains unverified under 0.5.
  - [x] **Gameplay Ctrl+S.** Seven original key messages cover
    modifier and tip checks, all names taken, failed open and two
    successful writes. The SDL launcher produced matching LBM bytes
    for Ctrl+S and Ctrl+Shift+S. Removing the Alt test failed just
    Ctrl+Alt+S. Full regression passed. See “F9 capture” in
    `docs/ww1/memory-map.md`.
  - [x] **Vehicle orders from the command row.** Board a Level 1
    vehicle and use M, A or U. All 546 original comparisons and 923
    SDL readbacks passed. The same tile gives action 0 with M and
    action 7 with an ordinary click. Treating M as an ordinary click,
    dropping an attack target or making U a move failed 37 checks
    each. See “Vehicle orders from the command row” in the memory map.
  - [x] **Vehicle right-click and command feedback.** Level 1
    neutral and occupied vehicles cover repeat clicks, Shift, empty
    ground and a rejected command row. All 168 comparisons and 360
    SDL readbacks passed. Ignoring Shift failed seven checks. Changing
    the mode or notice duration failed eleven each. Two prepared
    rejections on a leader and a stationary unit also passed 32
    comparisons and 30 readbacks. See “Vehicle right-click and
    command feedback” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 stationary selection.** Both kind 8 subtypes now
    respond to left clicks. Prepared health, ownership and repeat
    clicks check the panel, command state and hint duration. The
    112 new samples and seven SDL replays passed. Resetting the hint
    on a repeat click failed seven samples, omitting it failed 22 and
    skipping local selection failed ten. See “Level 64 stationary
    selection” in `docs/ww1/memory-map.md`.
  - [x] **Building selection, panel and sound.** Click two buildings,
    then right-click empty ground in Levels 22, 4 and 3. Eight cases
    include a partially visible building, altered HP and two owner
    controls. All 136 comparisons, eight SDL replays and three SDL
    mixer checks passed. Changing the portrait, omitting the category
    2 text, drawing a portrait for owner zero or changing the sound
    comparison to include equality failed 83, 46, six and one checks
    respectively. See “Building selection, panel and sound” in
    `docs/ww1/memory-map.md`.
  - [x] **Neutral selection and health bars.** Levels 1 and 7 show
    the subtype portrait, full and reduced HP and selection cleanup.
    Level 8 supplies a hidden-unit control. Six SDL launches and 96
    direct samples passed. Using the wrong portrait, omitting the
    minimum gauge width or keeping focus after release failed 45,
    ten and twelve comparisons. See “Neutral selection and health
    bars” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 direct vehicle selection.** Ten mouse replays cover
    neutral and occupied subtypes 0 through 3, a damaged vehicle and
    loss of selection when fog covers the origin. All 70 comparisons
    and ten SDL replays matched. Shifting passenger text breaks the
    first occupied frame and skipping deselection breaks fog timer 3.
    See “Verified level 1 direct vehicle selection” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 1 group boarding and passenger lists.** Drag-select
    two, three or four riders, order them aboard, then select the
    vehicle. All 152 comparisons and four SDL replays matched. Changing
    the name separator to a space breaks step 34 in every case.
    See “Verified level 1 group boarding and passenger lists” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 1 leader click through M, A and Z.** Eight observations
    compare held state, delayed outline, selection, status and full frames
    with WW.EXE. Dummy SDL matched seven presentations. Treating 16
    pixels as a drag fails at release.
  - [x] **Level 1 box release and group panel.** Forward and reverse
    drags select 1–6 and 681. A 17-pixel drag clears the list. The
    original probe and port compare both links, selection bits, focus,
    status and four presentations. Dummy SDL matched all four. Raising
    the boundary fails the clear. Shifting the portrait fails three frames.
    See “Group orders with active effects” below for the other replays.
  - **Original selection reference:** After two rendered timer ticks in level 1,
    `checks/ww1/check-input.py` replays 25 gestures through `0x414eec`. It checks
    selection and button state at press and release, Shift add and remove,
    empty-space clicks, box selection order in both directions, and the 16/17
    pixel boundary on each axis. Shift and both drag-boundary mutations are detected.
  - **Original drag-box reference:** The same check compares eleven complete
    frames at Flip against a replay with only the outline draw bypassed. It
    verifies the one-tick delay, reverse motion, the right-edge clamp at x=504,
    the palette index as it rises and falls, and removal on release. The clamp
    and color mutations are detected.
  - [x] **Level 22 builder 3 construction preview.** B opens the build
    row, C stays disabled and I enters mode 6. The live replay checks
    fogged, blocked and valid sites, delayed drawing, right and top
    clipping, held right button and release over empty ground.
    `checks/ww1/check-command-overlay.py` and the port compare 106 state
    bytes and the visible page at 15 steps. Dummy SDL matched all 15.
    Mutating the command bit, fog color, right edge or cancellation
    flag breaks the comparison.
  - [x] **Original level 22 construction confirmation reference.** Compare
    builder 3 before press, on press, on release and one tick later at
    blocked, fogged and valid points. Changing the rejection color in
    WW.EXE probe memory breaks both affected cases.
  - [x] **Level 22 left-click construction confirmation.** Compare 88
    state and page pairs across rejection over the worker, a fogged
    destination through tick 57 and a visible destination through tick
    21. Dummy SDL matched all three. Rejection color, target row,
    order state and foundation category mutations fail. See 3.4 for
    the visible site's completion.
  - [x] **Level 22 construction arrival changes.** After tick 19
    prepare a matching, foreign or wrong-type foundation, a blocked
    edge cell, or 1499 resources with an empty or full message queue.
    Compare balance, worker, house, message timers and pixels over
    56 observations. All six prepared SDL replays matched. Mutations
    to owner, delay, terrain, duration and line spacing fail.
  - [x] **V and Control-function keys.** Compare the version message,
    player list, individual and collective toggles and ignored slots.
    `checks/ww1/check-command-overlay.py` and dummy SDL matched 13 frames
    with a prepared level 1 roster and simulated Control. Check the
    category 2 house response by actor 676 in the same replay. Wrong
    slot numbering, local inclusion, toggle, version duration and
    skipped assignment mutations fail.
  - [x] **Level 22 foundation item removal.** Compare 15 observations
    over ticks 19–23 for opposite corner stacks, a blocked cell and
    duplicate kinds. All three prepared SDL replays matched. Skipping
    either removal, draining a stack or omitting cached sprites fails
    the state comparison. See “Objects under a new foundation”.
  - [x] **Level 22 trap activation during construction.** Compare
    25 observations for a surviving armed trap, friendly and spent
    traps, and direct hits with surviving and dying builders. All
    five prepared SDL replays matched. Shortening the scan, changing
    direct damage, skipping armor or returning placement success
    fails the comparison. See “Trap activation during construction”.
  - [x] **Worker placing a tile over a trap.** Level 22 cases 14–16
    compare 26 observations for states 74 and 76, including worker
    death, damage to the new tile and a second paid placement. All
    three prepared SDL replays matched. Wrong direct target, missing
    death exit and missing follow-up order fail at tick 21. See
    “Worker placing a tile over a trap” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 build shortcuts and order release.** Compare S, O,
    R and prepared K, G, U from worker selection through the first
    tick after release. All 60 state and frame checks and six dummy
    SDL replays passed. Wrong order, footprint size, passability class,
    stored cell, phase reset and route destination fail the comparison.
    See “Level 22 build shortcuts and order release” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 tile orders through the second payment.** S and R
    use the starting worker. P uses prepared subtype 44. Compare 63
    arrival, placement and follow-up observations plus ten P input
    steps. Three dummy SDL replays matched. Changing the price, tile
    sprite or follow-up order failed at tick 50 or 132.
  - [x] **Level 22 G placement at the shore.** Three prepared camera
    and upgrade cases compare 30 input steps and 19 later frames
    through vehicle creation and tick 200 on the first route. All
    three SDL replays matched. Horizontal, vertical and stored cell
    mutations fail on release. See the matching sections in
    `docs/ww1/memory-map.md`.
  - [x] **Level 23 southward G route and neutral movement.** Ten
    checkpoints cover the fourth orientation on original terrain with
    prepared upgrades and camera, four off-screen kind 8 subtype 8
    entities and RNG through tick 8. SDL matched. Wrong shoreline
    offset fails on release. Suppressing wandering or changing the
    animation parity fails at selection.
  - [x] **Level 22 successive tile extensions.** Compare 66 more
    observations through six S and R tiles and two P tiles, including
    previous neighbors, map words and balances. All three SDL replays
    matched. Omitting the neighbor update fails on S tick 316 and R
    tick 308. Changing the second tile sprite fails on all three.
    See the matching sections in `docs/ww1/memory-map.md`.
  - [x] **Level 23 visible subtype 8 and event 8.** Thirteen comparisons
    follow neutral 239 through fog, mirrored and forward palette blending,
    two prepared event expirations and the next redraw. SDL matched all
    frames. A one-pixel mirror shift fails at tick 4 and a wrong event
    delay fails at tick 12. The port requests both expected sounds.
    See “Level 23 visible neutral and event 8” in `docs/ww1/memory-map.md`.
  - [x] **Level 23 natural event 8 scheduling.** Compare 1760 original
    ticks with the mission queue intact, all four neutral entities,
    RNG, sound arguments and 22 full frames. SDL matched. Changing
    the startup delay fails the first block. Changing the repeat
    multiplier fails at tick 320.
  - [x] **Level 7 subtype 9.** Verify 1760 ticks with three subtype 9
    and two subtype 8 entities, including simultaneous expirations.
    The wrong sound fails at tick 160. Eight extra views cover thing
    212 crossing a cell. Relocating 209 before tick 193 exercises three
    hits and the warning through tick 196. Looking for buildings fails
    at tick 193. All 35 sampled frames matched in SDL. See “Natural
    event 8 and level 7 subtype 9” and “Level 7 subtype 9 scan” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 64 stationary kind 8 subtypes 0 and 1.** Follow the
    original through 590 natural timers, including player 2's explorer
    group, worker 278 and the rejection of target 107 on timer 574.
    Four prepared views check fog, mouse targets and health 39/40.
    All 126 level checks and 63 SDL samples passed. See “Level 64
    explorers, worker 278 and stationary kind 8” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 natural timers through 790.** Compare the actor
    and mask at 0x493fbe, including 124 on 597..609 and 126 on 691
    and 723. All 79 frames and RNG states matched in dummy SDL.
    See “Level 64 timer 597 and available abilities” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 order 17 site rejection.** At 799 worker 31
    clears assignment 2 and both coordinates become 192 before 32
    takes over. Keeping 31 or resetting x to 191 fails at 800.
    The natural replay matches through 1800 including 180 SDL samples.
  - [x] **Level 64 moving orders 7 and 44.** At 3185 worker 60
    clears its route and leaves the moving list in state 74.
    Prepared order 44 on worker 24 tests the same cell, a two-cell
    separation and diagonal adjacency, including maps and three SDL
    frames. See “Level 64 moving orders 7 and 44” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 state 9 delivery retry.** Worker 245 requests
    another route at 5920 and clears it at 5921. Skipping the retry
    fails the 5920 block. All 593 sampled frames and RNG states
    matched in dummy SDL. See “Level 64 worker 245 delivery retry”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 64 partial load after a failed ground search.**
    At 6550 worker 110 requests routes to the edge and center of
    house 9. It unloads at 6637. Removing either request fails at
    6550. See “Level 64 worker 110 returns a partial load” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 64 category 1 building count.** At 6783 player 2
    counts three and declines the request. Seven prepared cases
    cover mode, count, pending costs, equality and unsigned wrap.
    All 751 sampled SDL frames and RNG states match through 12480.
    See “Level 64 category 1 building count” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 disconnected destinations.** At 12485 worker
    61 keeps (88,101) in its goal fields while the route solver
    receives (87,101). Eleven prepared paths cover gaps, turns and
    endpoint exclusion. The natural replay matches through 15000.
    See “Level 64 disconnected destinations” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 cliff arrival and explorer vehicle selection.**
    Worker 65 drops its occupied waypoint at 21439. Explorer 124
    selects vehicle 81 at 21518 and leaves its group. Unit 125
    boards first at 21591. The replay matches through that timer.
    See “Level 64 cliff arrival and explorer vehicle selection” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 64 vehicle exploration.** At 21592 vehicle 81
    starts order 5 toward (148,177). At 29250 the queued search
    replaces blocked (79,1) with (80,0). The natural replay matches
    through 30000. See “Level 64 vehicle exploration” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 64 vehicle target command.** Prepared vehicle 81
    finds unit 83. T+19 bit 7 gates command 1 at `0x495a63`.
    The command and control match through timer 2, including
    owner and trail sprites, route endpoints and visible movement.
    See “Level 64 vehicle target command” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 vehicle pursuit and release.** Vehicle 81 closes
    on unit 83, exchanges hits, resumes exploration and loses its
    owner when the unit is removed at timer 115. The prepared replay
    matches through 125. See “Level 64 vehicle pursuit and release”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 64 pursuit of a moving unit.** Vehicle 81 updates
    the goal at timer 19 after unit 83 moves at 17. The obstructed
    case replaces a stale goal at 9. All four replays match across
    179 frames including passability maps and trail placement.
    See “Level 64 pursuit of a moving unit” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 disconnected pursuit and range limit.** Five
    replays through timer 16 compare the different unit and car
    target writes, route cancellation and order 5 reacquisition.
    See “Level 64 disconnected pursuit and range limit” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 4 exhausted house exits.** Three prepared replays
    compare 39 timers through recursive success and both fallback
    links at `0x47229e` and `0x47267e`. All 78 checks and all 39
    SDL frames matched. Omitting the links breaks timers 1644 and
    13800. Reverting stationary walking frames breaks timer 1643.
    See “Level 4 exhausted house exits” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle destinations inside a foundation.** Two
    prepared routes compare timers 218–251, including the original
    interior tail retained through timer 248. All 68 state and frame
    checks and 68 SDL frames matched. Bypassing the building lookup
    breaks both queues on timer 219. See “Vehicle destinations inside
    a foundation” in `docs/ww1/memory-map.md`.
  - [x] **Missing delivery goals at `0x437725`.** Prepared level 1
    state 9 arrivals with a missing column or row clear the target
    and return to idle. Only local workers show the courthouse warning.
    The foreign selection panel and warning expiry match through 175
    timers. All 531 core and SDL samples passed. Removing the row
    check failed on timer eight. The full suite passed 74,591 checks.
    See “Missing delivery coordinates on level 1” in `docs/ww1/memory-map.md`.
  - [x] **Construction after a positive `0x47917c` decision.** In
    two prepared level 64 runs, player 2 selects training or sends
    worker 60 to construct building 138. The second run checks
    payment, construction and exit through timer 8402. All 218
    comparisons and SDL frame and RNG samples passed. State 13
    instead of 12 fails at 6783. The suite passed 74,809 checks.
    See “Level 64 category 1 construction after a positive request”
    in `docs/ww1/memory-map.md`. The natural source of the counter
    discrepancy remains unverified.
  - [x] **Level 64 construction worker retry.** Four prepared calls
    to `0x474cb4` kept worker 31, selected 29 after a busy or empty
    selection, or issued no command. All 36 focused checks and 48 SDL
    readbacks passed. Skipping either the clear or the retry broke
    18 samples. See `checks/ww1/check-worker-retry.py` and “Level 64
    construction worker retry” in the memory map. Full regression passed.
  - [x] **Vehicle order 11 at the loader boundary.** Compare all
    100 vehicle orders in each of 40 campaign levels and 106 network
    maps. All are zero after loading the installed 27-byte records.
    A temporary 40-byte record preserves 11. See “Vehicle order field
    at load and during dispatch” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle order 11 on retry and movement.** Compare
    case 63 states 0, 4 and 6 and case 60 states 1, 6–9, 11, 19,
    74, 85, 104, 111, 112 and 114. All 240 new replay checks and
    SDL frames passed. Suppressing stationary dispatch and the
    state 104 transition broke checks at ticks 222 and 228.
    The full suite passed 75,049 checks.
  - [x] **Level 64 vehicle orders through timer 50000.** Check all
    100 slots every timer. The only observed write set slot 6 to 5
    at timer 21591. Suppressing it broke the new check at 21600.
    All 625 SDL checkpoints and 75,674 full suite checks passed.
    See “Level 64 vehicle order writes through timer 50000” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 22 vehicle routes to other building entrances.**
    Compare direct and queued goals for types 6, 18, 19, 20 and 21.
    Type 20 needs five queue entries and stops one timer later.
    All 340 SDL frames and 75,946 full suite checks passed. Forced
    entrance offsets broke comparisons at timer 219. See “Vehicle
    routes to different entrance offsets” in `docs/ww1/memory-map.md`.
  - [x] **Level 1 G selection after research and after house loss.**
    With a prepared worker, house and balances, earn bit 4 through
    H on timer 761 and select command 71 on 763. The three-H case
    loses house 49 on 2025 and G remains disabled. Port right-click
    cancellation over houses and correct the shared non-unit target
    multiplier. All 2,928 checkpoints, 2,926 SDL frames and 78,874
    suite checks passed. Mutations failed at 634 and 762. See
    “Level 1 vehicle research and house loss” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 mixed tile neighbors and blocked extensions.**
    Eight S, O, R and P replays cover neighbor frames and payment
    timing, including R and P stopping at subtype 1 and continuing
    over subtype 2. All 2,140 focused checkpoints and SDL frames
    matched WW.EXE. Removing the secondary match broke 804 checks
    and bypassing passability broke 48. The full suite passed
    81,094 checks. Eight further cases cover subtype 3 and 4 obstacles
    to the north. S and O stack while R and P stop before payment.
    All 2,140 additional comparisons and SDL frames matched. Allowing
    subtype 3 for R and P failed 38 comparisons. See the matching section in `docs/ww1/memory-map.md`.
  - [x] **Level 64 worker 31 order 17 site results and full inventory.**
    `checks/ww1/check-order17.py` covers results 0, 1 and 8 alongside
    the existing natural rejection (128), the command guard, delivery
    with and without a base and the missing base request. All 707
    checkpoints and temporary SDL replay frames matched WW.EXE.
    Changing the midpoint, reservation stride, cleared coordinate and
    guard broke five cases at timer 799. The full suite passed 81,801
    checks. See “Worker 31” in `docs/ww1/memory-map.md`.
  - [x] **Level 7 minimap travel from spawn.** Unit 9 reveals neutral
    212 at timer 231. Ported minimap right-button release and dragging
    and the mission's command 147 resource updates. All 254 checkpoints
    from `checks/ww1/check-minimap-travel.py` matched, including a temporary
    SDL mouse replay for presentation and RNG. Changing the horizontal
    clamp broke three checks and changing one resource increment broke
    133. The full suite passed 82,110 checks. See “Level 7 minimap
    travel from spawn” in `docs/ww1/memory-map.md`.
  - [x] **Level 64 player-driven visibility from spawn.**
    `checks/ww1/check-level64-travel.py` covers unit 75's direct route,
    death and removal. With `--waypoint` the unit reaches (92,108)
    and reveals 266 and 253..258. All 958 checkpoints matched WW.EXE,
    including frames and RNG in temporary SDL replays. Omitting 258
    broke 90 checks. Suppressing the direct hit broke the first route
    at timer 319. The full suite passed 83,068 checks. See “Level 64
    minimap travel and reveal” in `docs/ww1/memory-map.md`.
  - [x] **Order 17 across six house types and successful task 0 dispatch.**
    `checks/ww1/check-order17.py` now compares 1,212 checkpoints. The
    six site scans in `checks/ww1/check-site-results.py` matched a temporary
    port sweep at 205,350 origins across the types. The only writes to
    CL in 0x4796e8 rule out result mask 2 at 0x497853.
    `checks/ww1/check-base-dispatch.py` adds 202 checkpoints for worker 29
    and the inclusive area scan after a prepared base loss. Changing
    the build commands broke 500 samples and changing the bounds broke
    200. All 14 temporary SDL replays matched through 898. The full
    suite passed 83,775 checks. See “Order 17 across the six house
    types” and “Level 64 task 0 dispatch” in `docs/ww1/memory-map.md`.
  - [x] **Stop and restart during movement on level 7.**
    `checks/ww1/check-stop-command.py` covers S twice for unit 9 and
    for units 9 and 10 together. The 52 samples compare command and
    unit state, route presence, passability, RNG and presented pixels.
    Both temporary SDL replays matched. Omitting movement cleanup
    failed 36 samples. The full suite passed 83,827 checks.
    See “Stop during movement on level 7” in `docs/ww1/memory-map.md`.
  - [x] **Stop while gathering trees and cliffs.** On prepared level 1
    terrain, S just before the first pickup cancels the queued event.
    `checks/ww1/check-gather-click.py --stop` and temporary SDL replays
    matched all 676 samples. `checks/ww1/check-action-cleanup.py` covers
    247 states at `0x427280`. Canceling event 3 instead of 2 failed
    178 checks. The full suite passed 84,750 checks. See “Stop before
    resource collection” in `docs/ww1/memory-map.md`.
  - [x] **Stop during house and vehicle construction.** All nine
    states at `0x427280` match the level 1 prepared orders in
    `checks/ww1/check-stop-construction.py`. The 208 samples cover
    refunds and removal, early cancellation, retained sites and the
    remaining vehicle event 16 through timer 620. All 13 temporary
    SDL replays matched. Clearing the target before checking for work
    failed 66 samples. See “Stop during construction on level 1” in
    `docs/ww1/memory-map.md`.
  - [x] **Vehicle order 11 and training event 12.** Level 22 case 60
    now covers shared states 18, 25..29, 48 and 95. The level 4
    replay follows unit 441 through completion and exit for states
    25..28. All 156 new comparisons and 12 temporary SDL replays
    passed. Omitting the event restart failed 52 samples. Using
    state 27's subtype for 26 and 28 failed 16. The full suite passed
    85,114 checks. See “Shared training states and event 12” in
    `docs/ww1/memory-map.md`.
  - [x] **Level 22 stationary spell states 50 and 69.** `checks/ww1/trace-vehicle-spells.py`
    matches all 30 WW.EXE snapshots and frames with counters enabled
    and disabled. Both states dispatch at 0x430c25 on timer 224.
    Expecting 225 fails at 224. `checks/ww1/check-vehicle-spells.py`
    covers 30 state and frame comparisons through timer 232,
    including both allocations, events and the visibility plane.
    A temporary SDL replay matched all 30 frames. Omitting the
    mana charge failed 18 checks. The full suite passed 85,144.
    See “Level 22 spell dispatch and
    Thing 89” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 stationary states 51..68 with target (0,0).**
    `checks/ww1/trace-spell-range.py` confirms the matching-destination
    return for 13 states. States 52, 58, 59, 65 and 67 exercise
    five handlers, including research, death and the visible overlay.
    `checks/ww1/check-vehicle-spells.py` now covers all 20 states with
    300 samples. A temporary SDL replay matched all 300 frames.
    Breaking the early return and handler effects failed 66 samples.
    Changing the overlay image failed three. The full suite passed
    85,414 checks. See “Level 22 stationary states 51 through 68”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 22 walking spells and changed destinations.**
    `checks/ww1/check-walking-spells.py` covers four changes to (100,140)
    and eight empty walking routes. The 180 state and frame samples
    include the calls at 0x43803d, the zero-target paths for 51 and
    60, and the second summons in 58 and 69. A temporary SDL replay
    matched 180 frames. Skipping the call failed 104 samples and
    corrupting two target writes failed eight. The full suite passed
    85,594 checks. See “Level 22 walking spells and changed destinations”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 22 in-range spells with target ID zero.**
    `checks/ww1/check-in-range-spells.py` covers 53..57, 61..64, 66 and
    68 at (94,140) over timers 218..232. All 165 state and frame
    comparisons passed, as did 165 temporary SDL replay frames.
    Four deliberate changes failed 35 samples. Full suite passed
    85,759 checks. See “Level 22 in-range spells with target ID zero”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 22 live spells on Thing 84.**
    `checks/ww1/check-live-spells.py` covers the live paths for 51, 57,
    60, 62, 66 and 68, all six existing effects replaced by 60,
    and accelerated expiry of events 23, 25, 26 and 27. All 240
    state and frame samples and 240 temporary SDL replay frames
    matched. Changing the removal and idle frame writes failed
    87 samples. Full suite passed 85,999 checks. See “Level 22
    live spells on Thing 84” in `docs/ww1/memory-map.md`.
  - [x] **Level 22 state 51 AI response and vehicle pursuit.**
    `checks/ww1/trace-live-spell-ai.py` verifies both score inputs and
    the vehicle route call at 230. `checks/ww1/check-spell-response.py`
    covers two AI owners at timers 218..232. All 30 comparisons
    and SDL frames matched. Skipping the response failed 18 samples
    and skipping the arrival failed six. Full suite passed 86,029
    checks. See “Level 22 state 51 AI response and vehicle pursuit”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 22 effect removal and event 19.**
    `checks/ww1/check-spell-timers.py` follows all 49 state 56 effects
    through removal at 304, regeneration at full and reduced health,
    and four injected state 95 payment cases through 320. All 189
    state comparisons and SDL frames matched. Skipping removal
    failed six samples, using the low ID for spell renewal failed
    38 and reducing the cost failed 96. Full suite passed 86,218
    checks. See “Level 22 effect removal and event 19” in
    `docs/ww1/memory-map.md`.
  - [x] Level 7 T command through 0x44f567 and 0x48c66a into
    state 95, deselection and the first three event 19 payments.
    `checks/ww1/check-heal-command.py` covers single and group selection
    with prepared occupancy, full health and outside-house rejection.
    All 265 samples and SDL frames matched. Stopping after the first
    member failed 50 samples. Full suite passed 86,483 checks.
    See “Level 7 healing command and first payment” in `docs/ww1/memory-map.md`.
  - [x] Level 22 state 52 scatter at 0x45200c with three and four
    affected units. Both event orders, worker states and movement
    through 232 matched in 30 comparisons and SDL frames. Lowering
    the limit to three failed nine samples. Full suite passed 86,513
    checks. See “Level 22 scatter targets” in `docs/ww1/memory-map.md`.
  - [x] Level 22 scatter event 21 through timer 1192. The event
    leaves the queue at 1184. The phase check delays the return to
    state zero. Record the shared solver result for units as well
    as vehicles. All 60 samples and SDL frames matched. Skipping
    the expiry branch failed 15 samples. Full suite passed 86,543
    checks. See “Level 22 scatter targets” in `docs/ww1/memory-map.md`.
  - [x] Level 22 events 23..27 at their original durations.
    States 57, 59, 60, 62 and 68 matched 120 samples and SDL
    frames through 17 ticks after expiry, including the charge
    at 2160 after regeneration ends. Skipping 23 and 27 failed
    14 samples. Full suite passed 86,588 checks. See “Level 22
    full-duration spell expiry” in `docs/ww1/memory-map.md`.
  - [x] Successful level 22 casts of states 63 and 64 at 100 mana.
    State 63 creates 21 effects. Check all five damage ticks, the
    shared dying-target guard and removal at 320. State 64 covers
    target zero, same-owner and cross-owner transfer and the status
    badge. All 78 comparisons and SDL frames matched. Delaying
    damage failed 27 samples and omitting unlink failed nine.
    Full suite passed 86,666 checks. See “Level 22 successful casts
    of states 63 and 64” in `docs/ww1/memory-map.md`.
  - [x] Level 22 state 61 terrain changes. The prepared ground
    and relocated caster cases changed 17 and seven cells. All
    30 samples and SDL frames matched. Keeping the old terrain
    bits failed 18 samples. The original suite passed 86,696 checks.
    The expanded comparison found nine stale camera samples with
    a prepared prior origin. All 30 samples and 484 SDL readbacks
    passed after the full redraw. Full regression passed.
    See “Level 22 terrain changes in state 61” in `docs/ww1/memory-map.md`.
  - [x] Level 22 race 3 support abilities at 0x493a08 and 0x493e04.
    Seven prepared state 51 responses matched 105 samples and SDL
    frames. Changing tie handling and self-cast return failed 18
    samples. Full suite passed 86,801 checks. See “Level 22 race 3
    support abilities” in `docs/ww1/memory-map.md`.
  - [x] Level 22 active event 14 at `0x430b25` and state 25
    categories 2, 5, 7 and 9. All 120 prepared samples and SDL
    frames matched. Replacing the ability OR failed 18 samples.
    Forcing the fallback row failed 40. Full suite passed 86,921
    checks. See “Shared training states and event 12” in
    `docs/ww1/memory-map.md`. Active audio device playback remains open.
  - [x] Level 7 travel to the healing house. With HP prepared,
    class 4 stops outside and class 5 enters and heals. All 1,345
    samples from `checks/ww1/check-heal-travel.py` and SDL frames matched.
    Restoring the stop at 0x428b0c failed both house clicks. Full
    suite passed 88,266 checks. See “Level 7 travel to the healing
    house” in `docs/ww1/memory-map.md`.
  - [x] Level 7 ruined-house clicks and class-zero command 9 at
    0x428c32. Eleven prepared cases in `checks/ww1/check-house-delivery.py`
    cover empty, single and mixed inventories, payment and return.
    All 792 samples and SDL frames matched. Changing the center
    calculation failed 205 samples and changing payouts failed 172.
    Full suite passed 89,058 checks. See “Level 7 ruined house and
    class-zero delivery” in `docs/ww1/memory-map.md`.
  - [x] Level 22 spell replacement and vehicle event 22.
    `checks/ww1/check-spell-replacement.py` covers state 53 on units,
    a house and a vehicle, plus states 57, 59, 62 and 68. All 180
    samples and SDL frames matched. Omitting removal, the badge
    pass or vehicle expiry failed 27, 42 or seven samples. Full
    suite passed 89,238 checks. See “Level 22 spell replacement
    and vehicle event 22” in `docs/ww1/memory-map.md`.
  - [x] Level 64 effect 1 during pursuit and destruction.
    `checks/ww1/check-vehicle-target.py` cases 9..11 verify the calls
    at 0x43e13e, 0x434a98 and 0x45a973. Corrected moving-unit
    pursuit of a vehicle at timer 33. All 240 checks and 120 SDL
    frames matched. Omitting the removals failed 66 comparisons.
    Full suite passed 89,478 checks. See “Level 64 effect 1 during
    pursuit and destruction” in `docs/ww1/memory-map.md`.
  - [x] **Prepared B → G previews for factions 1–3.**
    Cases 6–8 in `checks/ww1/check-build-commands.py` match 15 WW.EXE
    samples and nine temporary dummy SDL frames. Clearing the upgrade
    dword fails all 15 samples. Faction 2 still selects command 71.
    Full suite passed 89,493 checks. See “Vehicle command G for factions
    1 through 3” in `docs/ww1/memory-map.md`.
  - [x] **Level 15 construction and command 108.**
    `checks/ww1/check-level15-builder.py` follows 304 through B, T, construction
    and a rejected G. Matched 1850 timers, including the transfer of 314
    from owner 10 to 1. A wrong recruitment count fails timer 99.
    Dummy SDL matched 31 frames. See “Level 15 builder 304, trigger slots
    and neutral recruitment” in `docs/ww1/memory-map.md`.
  - [x] **Level 15 G from an unmodified start.**
    `checks/ww1/check-level15-vehicle.py` checks 5211 timers including
    C, gathering, neutral order 4, state 106, the death of 327 with
    item 302, T and command 71. Changing the debit or the dropped
    item's column fails timers 1434 and 3960 respectively. Dummy SDL
    matched 50 frames. Full suite passed 96,554 checks.
    See “Level 15 vehicle preview after earning
    the construction costs” in `docs/ww1/memory-map.md`.
  - [x] **Level 15 shoreline placement and sailing.** Full suite passed 98,632 checks.
    `checks/ww1/check-level15-sailing.py` compares 2078 timers beyond the
    G preview, including interrupted construction at 132 HP and a
    delayed placement that lets builder 304 board vessel 311 and sail
    to (81,70). Moving the destination east by one cell fails at 6315.
    Dummy SDL matched 69 and 82 frames including the common opening.
    See “Level 15 shoreline placement and sailing” in `docs/ww1/memory-map.md`.
  - [x] **Level 10 builder 197.** Full suite passed 101,685 checks.
    `checks/ww1/check-level10-builder.py` covers G rejection, C placement
    in fog, house 167, a second rejected G and the condition 6 control.
    All 3053 focused checks and 27 sampled SDL frames match. See
    “Level 10 builder 197 and player 5 construction requests” in
    `docs/ww1/memory-map.md`. The 3.3 house attack earns sufficient funds.
    See the separate research purchase below for the spending check.
  - [x] **Level 10 research purchase and boarding.** Two player
    sequences earn 2,850, spend 2,500 and acquire different research
    bits. On the second, G enables vehicle 270 and worker 197 boards.
    All 1,869 checks and 275 SDL readbacks passed. Changing worker
    197's price or the bit tested failed 17 and 216 checks. See
    `checks/ww1/check-level10-orders.py` and the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 23 vehicle construction after the Level 22 victory.**
    The F4 replay continues from the restored roster. Worker 363
    trains and completes both research steps. G fails at 1,675,
    succeeds at 2,475 and the vessel costs 1,750. The worker boards
    and moves one cell. All 1,375 comparisons and 352 SDL readbacks
    passed. Testing bit 5 instead of 4 failed 136 comparisons. See
    `checks/ww1/check-level22-campaign.py --vehicle` and the matching
    section of `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 75 perimeter reached with player orders.** Eleven
    inputs from the loaded mission reach command 137 on timer 1,729
    and command 101 on 2,308. Slot 5 clears and three vehicles appear.
    All 527 checks and 109 SDL readbacks through 5,600 passed.
    See `checks/ww1/check-level75-travel.py` and the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Campaign spell targets, draw order and pending movement.**
    Six player sequences in Levels 7, 14, 21 and 24, plus three
    controls, compare 339 samples. Fixed house priority and layers
    on timer 6 and a pending caster route on 47. All 1,695 checks
    and 375 SDL readbacks passed. The three mutations failed 92,
    5 and 138 checks. See `checks/ww1/check-campaign-spells.py` and the
    matching section of `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 22 tile obstacles at preview, release and payment.**
    Use command 87 at `0x41de1f` before rejecting the last preview.
    Test all five obstacle subtypes before preview and after press for
    S, O, R and P. With the startup speed applied, 792 comparisons and
    968 SDL readbacks passed. Three mutations failed 160, 54 and 36
    checks. See `checks/ww1/check-tile-release.py` and the matching section
    in `docs/ww1/memory-map.md`. Full regression passed.
  - **Full table and seated worker.** Level 22 full table comparisons
    pass in the focused harness and in SDL with the
    original probe timing tables. With the seated flag set, the worker
    finishes the paid tile and skips the next order. All 48 samples
    matched in both replays. See “Level 22 seated flag at tile completion”.
    See “Level 75 perimeter command 101” and “Level 22 full tile table”
    in `docs/ww1/memory-map.md`.
    See 3.5 for `0x43c23e` and `0x43eaa5`.
  - [x] **Construction submenu B, D and N through preview.**
    `checks/ww1/check-build-commands.py` compares 30 samples, including
    18 frames also matched by a temporary dummy SDL replay. Swapping D
    and N and changing the empty-menu notice fails 14 samples.
    `checks/ww1/check-bridge-sites.py` covers 112 terrain and neighbor
    combinations. Allowing four matching corners without a complete
    neighbor fails two. Full suite passed 64,748 checks.
  - [x] **Level 1 valid placement releases for 73, 79 and 80.**
    `checks/ww1/check-build-release.py` follows the key, mouse release,
    approach, payment, event 29, creation and drawing. The bridge
    completes on timer 730 and kind 8 subtypes 1 and 0 on 242 and
    722. A fast two-segment bridge checks the follow-up order.
    Four dummy SDL replays matched all 1,752 pixel and RNG samples.
    Skipping the extension fails timer 10. Swapping unit +28 values
    fails 243 and 723. Omitting bridge frame retention fails 738.
    Full suite passed 66,500 checks.
  - [x] **Bridge directions, obstruction and invalidation.** Level 1
    release variants 4 through 9 add 222 samples. South, east and west
    extend on timer 10 and finish on 22. A dry or occupied site before
    payment cancels at 8. Draining after payment cancels at 10 without
    a refund. See “Bridge directions and invalidated sites” in
    `docs/ww1/memory-map.md`.
  - [x] **Active kind 8 with an empty route.** Release variants 10
    and 11 set state 1 after placement. D uses event 1 and state 5.
    N skips that delay. The comparison covers animation, queue, HP,
    removal, RNG and frames. Mutating the delay fails D at 14 and
    skipping half damage fails N at 18. See “Active kind 8 after D
    and N placement” in `docs/ww1/memory-map.md`. Full suite passed 66,796 checks.
  - [x] **Movement and occupied centers for kind 8.** Level 1
    release variants 12 and 13 install single waypoints ending on
    actors 2 and 3. A missing phase advance fails both on timer 15.
    Omitting the center hit fails D on 32 and N on 25.
  - [x] **Player activation for D and N.** Variants 14 and 15
    right-click the new object, choose its sole command and click
    open ground. Compare selection, panel, menu, route, movement,
    event delay and removal through 288 and 42 timers. Reversing the
    first bend fails D at 17. Changing N's destination fails at 13.
  - [x] **Northwest minimap destination.** Variants 16 and 17
    use the same command sequence with a click at (530,136).
    D reaches (0,0) and is removed at 379. N reaches (4,9) and is
    removed at 118. Adding one to its range limit fails at 13.
    Full suite passed 67,712 checks. See “Kind 8 movement and player orders” in `docs/ww1/memory-map.md`.
  - [x] **Long D and N routes.** Variants 18–23 exercise the other
    three minimap corners. D uses the raw destination beyond 96 cells.
    N stops at range 48. Changing either fails at timer 13.
  - [x] **Shift-right-click selection.** Variants 24 and 25 add the
    new object to the worker selection at timer 9 and cancel at 11.
    Forcing replacement fails at 9.
  - [x] **Worker bridge obstruction matrix.** Compare all 16 water
    masks at four corners for 17 controlled cell chains, including
    unit states, vehicles, bridges, house doors and interiors. See
    “Worker bridge obstruction matrix” in `docs/ww1/memory-map.md`.
  - [x] **Occupied D and N orders.** Variants 26–28 click the worker
    and compare the marker, route, HP and removal. The last case
    changes ownership only during the click. Omitting the other-owner
    highlight fails at 13. See “Long routes, Shift selection and
    occupied destinations” in `docs/ww1/memory-map.md`.
    Full suite passed 71,639 checks.
  - [x] **Mode 1 target priority and Space.** Verified 180 target
    and command pairs plus level 1 variants 29–31 through timer 42.
    Ignoring tile priority fails at timer 13. All 129 SDL frame and
    RNG comparisons matched. See “Mode 1 target priority and Space”
    in `docs/ww1/memory-map.md`. Full suite passed 71,948 checks.
  - [x] **Single unit dispatch at `0x428326`.** Level 1 actors 2
    and 3 use A and click worker 1 with and without Space. The
    foreign cases also verify the implicit order at `0x428ffd`.
    Forcing state 1 fails 126 of the first 258 samples.
  - [x] **House range on dispatch.** Eight further cases verify
    the inclusive endpoint test at `0x44c17c` and route creation.
    Ordinary rectangle overlap fails 57 samples. All 602 samples
    and 574 SDL frame and RNG comparisons matched. The full suite
    passed 72,550 checks. See “Single unit orders on an occupied
    cell” and “House endpoints in a unit order” in `docs/ww1/memory-map.md`.
  - [x] **Group A orders and foreign formation targets.** The
    16 level 1 replays check mixed eligibility, selection links,
    Control offsets, Space, both route endpoints and all four
    passability maps. Removing endpoint reservations fails 164
    samples. All 672 checks and 656 SDL frame and RNG comparisons
    matched. The full suite passed 73,222 checks. See “Group A
    orders and foreign formation targets” in `docs/ww1/memory-map.md`.
  - [x] **Level 9 pursuit of a standing house.** With camera,
    visibility and selection prepared, actor 117 targets foreign
    house 169 with A and with A plus Space. The original script
    also orders worker 23 to gather. Both HP changes, the outline,
    the change of target and return to idle match through 80 timers.
    All 164 checks and 162 SDL frame and RNG comparisons passed.
    The full suite passed 73,386 checks. See “Level 9 pursuit of a
    standing house” in `docs/ww1/memory-map.md`.
  - [x] **Adjacent resource clicks at `0x48cd96`.** Orders 7 and 8
    match immediate facing, arrival, event timing, both pickups,
    terrain redraws, minimap and the return to idle without a base.
    All 674 comparisons passed in core and through dummy SDL.
    Omitting the cell redraw caused four frame failures. The full
    suite passed 74,060 checks. See “Adjacent resource clicks on
    level 1” in `docs/ww1/memory-map.md`.
  - **Original placement and build hotkeys:** In level 22 with its default
    camera, clicking builder 3 and pressing B opens the construction menu.
    C leaves that menu open, I enters mode 6, and right-click cancels.
    The check compares eight full frames and covers tile snapping, palette
    indices 77 and 10, the draw delay, and clipping at the map-panel and top
    boundaries. The build-key and placement-color mutations are detected.
  - [x] **Level 1 control groups with command menu closed.** Compare
    Shift assignment, Control suppression, digit recall, empty and
    overwritten slots, the off-map stop and Backspace through Flip.
    `checks/ww1/check-command-overlay.py` and the port compare all ten
    slots, selection links, camera, sound queue and 17 frames plus two
    prepared gauge frames. Dummy SDL matched all 19 with simulated
    modifiers. Terminator, camera redraw and off-map mutations fail.
  - [x] **Level 22 group keys in the construction menu.** B, Backspace,
    Control+1, all plain and shifted digits, then I match WW.EXE on
    all 24 returns, state samples and SDL frames. Reporting group keys
    as handled breaks 22 checks. See “Verified open-menu group keys”
    in `docs/ww1/memory-map.md`.
  - [x] **Level 1 carried-unit recentering.** Group recall searches
    the local vehicle list at `0x43c5f4`. All four seats and both
    fallback cases match across six camera and SDL frame checks.
    Skipping seat 3 breaks the fourth recall. See “Verified carried-unit
    recall” in `docs/ww1/memory-map.md`. Boarding is prepared.
  - **Original control groups and viewport selection:** The level 1 replay
    checks Shift+digit assignment, digit recall, Control+digit suppression,
    the Backspace selection, camera recentering, empty slots, overwritten
    slots, and a saved group with an off-map entry. Terminator, off-map
    guard, and camera-call mutations are detected.
  - [x] **Level 1 construction previews and cancellation.** All 17
    shortcuts match across 408 comparisons of both pages, state and
    RNG, plus 425 SDL readbacks. Wrong color, footprint and cancellation
    mutations fail. The probe prepares the builder and menu prerequisites
    after two opening frames. See “Level 1 construction previews” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Portrait clicks, statistics and minimap holds.** Fixed both
    release handlers and the saved camera after recentering. Twelve
    Level 1 runs matched 300 samples and 282 SDL readbacks. Another
    120 rating triples cover damage, armor and equipment. All five
    deliberate changes failed. See “Level 1 portraits and the saved
    camera” and “Holding the lower portrait” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] **Active units and units in the inn.** Both buttons below
    the minimap and both bracket keys match across 153 comparisons
    and 945 SDL readbacks. Both press sounds match. Six deliberate
    changes fail. See “Active units and units in the inn” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Home, End, Escape, speed and music.** Level 1 now
    handles the two portrait keys, the direct pause order and the
    four punctuation keys with or without Shift. All 166 new checks
    and 148 SDL readbacks passed, including 18 saved track changes.
    Nine deliberate changes failed. See “Home, End and Escape during
    Level 1 play” and “Speed and music shortcuts” in the memory map.
    Full regression passed.
  - [x] **F2 through F12 during play.** Four Level 1 runs cover
    an idle keyboard, a pending move, an open command row and
    prepared leader states. All 50 comparisons and 51 SDL readbacks
    passed. Four deliberate changes failed. See “Function keys and
    player modes” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **In-game help.** F1 during Level 1 play opens the topic
    index. Follow a link, change pages, go back, restore focus and
    return to play. All 237 pages match. The three runs passed 313
    comparisons, including effects volume with a command row open.
    The SDL launcher passed 322 readbacks. Eight deliberate changes
    failed. See “In-game help and page history” in the memory map.
    Full regression passed.
  - [x] **Keyboard input during a construction preview.** With
    the outline visible, Shift keeps it, M selects a move target,
    B opens the building row and Tab or Shift+slash cancels. All
    148 samples and 197 SDL readbacks passed. Four deliberate edits
    failed. See “Keyboard cancellation of a construction preview”
    in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Group orders with active effects.** Check Level 1 drag
    selection and ten orders under two playback statuses. All 2,880
    comparisons and 800 SDL readbacks passed. Dropping the second
    span broke 46 comparisons. See “Level 1 group orders with active
    effects” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Command menu coverage across four factions.** A temporary
    trace of `0x450052` reached all 25 root command bits and all 17
    construction choices. The tests include builders from each faction
    and all seven menu handlers. See the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
- [x] **5.4 Main menu, campaign and briefing, end of mission, credits** — `check-menu`.
  - [x] **Level 22 victory and the Level 23 roster.** From the
    first F4 mission with opponent difficulty 0, issue 20 player
    commands through timer 3,551. WW.EXE declares victory on 4,000.
    Compare both movie requests, the briefing, a survivor save and
    reload, then Level 23 entry and 24 samples through timer 500.
    All 730 checks and 147 SDL readbacks passed. See
    `checks/ww1/check-level22-campaign.py` and the matching section of
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **F9 on the main menu, options and briefing.** Run
    `python3 -I checks/ww1/check-screen-capture.py` for the three original
    key handlers, padded front surface, exhausted names, failed open
    and two successful captures. Converting the header twice fails
    the repeated-capture check. A temporary SDL launcher sent F9 on
    all three screens. Files WW01.lbm through WW03.lbm each matched
    all 308024 guest bytes and the pre-existing WW00.lbm survived.
    SDL uses the War Wind preferences directory for these files.
    See 5.3 for the gameplay Ctrl+S caller.
  - **Ported main menu display.** Normal launch enters the
    mode 1 menu after the intro. `--screenshot` enters it directly. The core renders the
    background, cursor and timed hover text. `checks/ww1/check-menu-idle.py`
    covers 19 original frames including restricted hints, clipped cursors,
    pending redraws and deadline overflow. Changing the interval to 63 ms
    breaks the 62 ms frame. Dummy SDL screenshot RGB CRC32 matches the
    original at `6dc94e80`.
  - **Ported faction selection up to options entry.** The launcher routes
    left press/release and function keys to the main menu. The no-effects
    path waits 20 ms, stops music, requests slot 11, copies the two names
    and writes the faction on leave. `checks/ww1/check-menu-input.py` compares
    17 routes including restricted input, cancellation and inclusive edges.
    Removing the faction decrement fails five cases. SDL dummy events
    reached `0x4713e8` by mouse and F3. See the Credits, setup, intro,
    Quit and Load checks below and the effects checks in 6.1.
  - **Ported campaign options entry and idle display.** Checks cover
    twelve linked controls, 32 original frames across all four factions,
    hover timing, RNG and pending frames. Making the bottom edge exclusive
    fails all four factions. Dummy SDL F1 and mouse selection matched
    both original RGB frames with the cursor at (375,420).
  - [x] **Campaign options keys.** `checks/ww1/check-menu-options.py`
    compares Escape, ordinary keys, Enter and Backspace, including
    empty names. Suppressing Escape's return or the prepared prompt's
    redraw flag fails the corresponding check.
  - [x] **Campaign name editing.** `checks/ww1/check-option-names.py`
    and the SDL entry run compare 28 frames after selecting the
    two fields with the mouse. Omitting the underscore fails at
    124 ms. Raising the width limit fails at 558 ms. The SDL
    mapping assumes a US keyboard layout.
  - **First briefing display.** `checks/ww1/check-briefing-display.py` captures
    200 events across four factions. The core handles options presses,
    cancellation and action 0 through the palette and cursor change,
    menu cleanup and the first mission page with hover text. Waiting past
    equality fails the 124 ms frame for every faction. Dummy SDL captures
    after mouse and F1 selection both match the original briefing RGB
    CRC32 `a5665ac3`.
  - **Mission-zero orders page.** Press, cancel, advance, scroll and
    back work through re-entry from options. The probe checks both
    final flips and stops at the kind 4 movie call. The core now shares
    wrapped text measurement and drawing with movie captions. Removing
    the inclusive last line fails the first visible orders frame. Dummy
    SDL F1 and mouse routes match the original orders RGB CRC32
    `30656211`. See the separate campaign menu and briefing checks below.
  - **Briefing keys.** `checks/ww1/check-briefing-keys.py` compares 35
    returns and name checksums after entering the first briefing.
    Prepared records exercise page and selection guards, Shift,
    whitespace, deletion and length and width limits. Substituting the
    options mask fails step 12. Dummy SDL stays in the first briefing
    through A, Backspace, Enter, Escape and Tab. See the F9 check above.
  - **Hall of Heroes.** `checks/ww1/check-briefing-roster.py` enters the
    first briefing, then prepares later missions and roster slots.
    All 58 frames match, including portraits, hover text, marks, the
    quota notice, a refused second slot, orders and both Back clicks.
    Dummy SDL replay matched each indexed frame. Border colour 77
    fails at 310 ms and allowing an extra slot fails at 2728 ms.
  - **Hero details.** `checks/ww1/check-briefing-details.py` covers 46
    frames with prepared slots, two-stage right-click eligibility,
    item and skill icons, both gauges and live name editing. Ignoring
    the current slot fails at 248 ms. Dummy SDL matched every frame.
  - **Hero placement.** `checks/ww1/check-briefing-placement.py` covers
    30 frames of forward and reverse cycling, insertion, exchange,
    item allocation and exhausting the candidate list. Preserving
    saved unit +83 fails at 1054 ms with unchanged pixels. Dummy SDL
    matched the frames and selections. Both probes prepare records.
  - **Returning heroes.** `checks/ww1/check-briefing-return.py` re-enters
    the briefing via 0x1402 after preparing mission records. The port
    matches the original roster, live units, flags and first frame for
    skipped collection, normal collection and mode 2. Retaining an
    absent hero fails at 248 ms. Dummy SDL matched all three frames
    and candidate IDs. The level 1 victory replay below reaches this
    handler through the cinematic handoff with prepared objective inputs.
  - [x] **Results and campaign progress.** `checks/ww1/check-result-display.py`
    compares nine snapshots from levels 1 and 7. Each case checks the
    outcome palette, statistics, input guard, one read and write of
    Scenario Victories, the movie request and the first destination frame.
    The SDL adapter keeps the DWORD beside the tips preference. Wrong art
    and an extra mission increment both fail. The noncampaign return
    is covered under “Built In Scenarios after tips”.
  - [x] **Results with active channels and a pending briefing.**
    All four factions match on first wins and losses, seventh mission
    completion, and the extra blank frame when a briefing is pending.
    All 268 comparisons and 112 SDL readbacks passed. Dropping slot
    ten failed 49 checks. See `checks/ww1/check-result-effects.py` and
    the matching section in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Second mission entry.** The same replay checks eleven frames
    through the roster notice, orders, confirmation, cancel and retry.
    Accepting requests TH2MS.AVI and reuses the mapped tables for level 2.
    Terrain and occupancy match the original. Excluding x 297 from Yes
    fails at the last prompt. Refusing a second load fails the map check.
    The dummy launcher played the installed movies for all three outcomes
    with temporary preferences. It reached the same level 2 map after
    victory. A temporary SDL replay matched the next 124 world timers.
    The additional `--hero` route selects a surviving Level 1 unit
    through the briefing and checks seven frames and its Level 2
    records. See “Level 1 survivor into Level 2” in the memory map.
    The Level 22 replay above earns a win with player orders.
  - [x] **Return to gameplay mode 5.** Both `--tick` and `--panel` in
    `checks/ww1/check-game-entry.py` cover direct entry and the caller's
    mode write for all four sides. Omitting the write fails all four
    campaign checks. Omitting the HUD draw at `0x4181d4` changes the
    first level 4 AI order's RNG state from 3a243062 to 37fab32d.
    The 50000-timer replay still uses direct entry in mode 4.
  - **Mission movie dispatch.** `checks/ww1/check-mission-movie.py` captures
    kind 4 dispatch, the two 20 ms sleeps, music slots, per-faction paths,
    flags and destination. Interchanging the OB and EA formats fails
    exactly those two faction checks. Both full playback and Escape
    reach gameplay entry `0x41fd58` in the dummy launcher.
  - [x] **Campaign initialization.** Message `0x1402` now initializes the two
    drawing lists, aligned lookup and visibility tables, then loads level
    1, 8, 15 or 22. `checks/ww1/check-game-entry.py` compares the return
    from mission start at `0x42000f`. Removing the faction offset failed
    three of four level checks. See `source/ww1/core/game_entry.cpp` and
    the campaign entry section in `docs/ww1/memory-map.md`.
  - [x] **Tips and first timer dispatch.** `checks/ww1/check-game-tips.py`
    isolates the tail of `0x41fd58`, including `0x48dd1c` and
    `0x478a6c`. Missing tips settings default to 1. Changing
    the default to zero fails the first campaign check. Both mouse
    selection with Escape and F1 with uninterrupted playback reach
    `0x41bb84` and present the tips frame. The entry, settings and
    live checks in 4.4, 5.2 and 6.1 cover the rendered mission.
    Native display timing remains outside the current pass under 0.5.
  - **Original campaign entry:** `checks/ww1/check-menu.py` enters the main menu
    via `0x414048` and uses window messages to select all four factions by
    mouse and F1–F4. It verifies a release outside the pressed button, hover
    hints, the 62 ms presentation deadline, campaign options, and the first
    mission briefing. It checks the campaign names against RES.000 and frame
    and palette checksums at Flip. Timing, faction, hint, and briefing
    mutations are detected. `checks/ww1/check-menu-options.py` verifies the
    F1 options globals and all twelve linked button records.
  - **Original credits:** A main-menu click opens the installed credits
    file. The replay checks line-ending conversion and the escape marker,
    the 31/32 ms scroll boundary, the natural finish, the Escape jump to
    the final page, and both mouse and keyboard return to the main menu.
    It checks frame and palette checksums and detects mutations at the
    interval, parser, final-page boundary, and return dispatch. On a
    second visit in the same guest the line count doubles to 456.
    The replay checks the second jump, Enter at equality, final page,
    and return, including a mutation of the equality branch.
  - [x] **Credits from both menus.** The port reads the installed file,
    scrolls, draws the final page and responds to all 35 portrait areas.
    The focused replay passed 56 two-page samples and five longer checks.
    Dummy SDL input reached both return screens and matched the picture
    and first portrait.
    See “Credits callers and portrait captions” in the memory map.
  - **Original end-of-mission screens:** The replay uses the level 1
    victory and defeat fixtures and level 7 campaign completion. It
    checks the palette on the objective tick, the next result frame at
    Flip, acknowledgement on left-button release, the registry update,
    the cinematic request, and the destination frame. Victory continues
    to the next briefing. Defeat and campaign completion return to the
    main menu. Mutations to the art selection and mission increment are
    detected. AVI playback is stubbed at its entry point.
  - **Original intro replay:** `checks/ww1/check-intro.py` uses the main-menu
    button to open the installed logo and opening AVIs in order. It
    verifies the original reader, codec requests, centered picture,
    release and press handling, clip cleanup, and the menu redraw.
    Mutations to the first movie path and skip flag are detected.
  - **First briefings to gameplay:** The music probe in 6.3 follows
    F1–F4 through two advance clicks, each mission-opening AVI request,
    and the original entry and map load for levels 1, 8, 15 and 22.
    Changing the F2 level to 9 fails at mission entry.
  - **Startup handler:** The intro probe sends 0x1402 with mounted
    resources and simulated display setup. It checks the 640×480×8
    request, no-sound subtitle fallback, both skips and menu redraw.
  - [x] **Application settings, intro and Quit.** The portable startup
    and main-menu ID 5 paths passed five settings and ten dispatch
    comparisons. ID 8 passed four close and cancellation comparisons.
    The normal launcher played both clips, returned to the menu and
    handled replay and Quit. See “Verified application settings” through
    “Verified main-menu Quit” in the memory map.
  - [x] **Campaign settings and faction text.** All 220 original
    timer and input samples matched across four factions. Both settings
    buttons save changes. Faction text scrolling and a return from an
    active name field also passed the dummy launcher test. See “Campaign
    menu returns and faction text” in the memory map.
  - [x] **Campaign movie replay.** Action 5 passed all 59 comparisons
    from `checks/ww1/check-campaign-replay.py` across four factions.
    The SDL launcher replayed two chapters and both endings, skipped
    each and returned to the campaign menu. See “Campaign movie replay”
    in the memory map. All 154,834 regression checks passed.
  - [x] **Campaign Load.** The dialog, cancellation and failed open
    match on release and the following timer. Level 1 and briefing
    loads match through four more timers, including both header warnings
    and the HUD font selected at `0x47156d`. Six SDL runs passed.
    See “Campaign Load and the faction font” in the memory map.
    Full regression passed.
  - [x] **Built In Scenarios.** The 226 menu comparisons cover four
    factions, settings, scrolling, Back and direct Start. The 42 WinMain
    checks extend six starts through the first tips frame and include
    task 5 and the profile 2 comparison described under “Built In
    Scenarios” in the memory map. All eight SDL starts and returns
    passed. Full regression passed.
  - [x] **Built In Scenarios after tips.** Six starts reach timer 164.
    On Level 52 unit 1135 keeps walking in state 84 after a hit.
    The Level 55 controls cover the poll at 160 and both result
    screens through the return to campaign options. All 1,006 new
    comparisons and 1,056 SDL readbacks passed. Moving the poll to
    timer 161 failed eight samples. See `checks/ww1/check-scenario-world.py`
    and “Built In Scenarios after tips” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - Platform installation checks outside the manifest environment
    remain unverified.
- [x] **5.5 Win32 dialogs** (`DialogBoxParamA`, `PropertySheetA` users) — layouts and strings
  read from WW.EXE's `.rsrc`, behaviour from their dialog procedures.
  - `checks/ww1/check-dialogs.py` reads all seven templates and 68 controls.
    The caption helper and WM_INITDIALOG for pages 100–105 passed with
    Win32 substitutes. Fourteen activation traces cover all six pages
    and worker replacement and failure. Twelve WM_COMMAND traces cover
    selections, double-clicks and choice buttons.
    Eight Next traces cover pages 101–102 and empty input on 103.
    Seven more cover create and join requests on pages 103–104 with
    simulated provider results. See “Setup create and join requests”
    in the memory map. Eight Finish traces on page 105 cover name validation,
    provider bypass, retry followed by success and failure at the retry limit.
    All six pages passed 24 Back and QueryCancel traces with and without
    a provider. Dialog 107 passed three initialization traces with simulated
    helper calls. Thirteen further traces cover filters, chat, cancel, start
    and timer paths. Sixteen selection traces check item data, empty rows
    and the separate control 300 query. Fourteen incoming traces check message copies,
    replies and fallback dispatch. Seven chat traces exercise the original
    player lookup through SetWindowTextA. Seven player control
    traces cover fallback, chat availability and focus. Three populated list
    traces cover duplicate filtering and selection. Six refresh traces cover
    initialization, empty selection and selected maps in both modes.
    Two selection traces check option limits and fallback across eight slots.
    Eight outgoing traces cover selection updates and Start failure handling.
    Four Start preparation and two Cancel traces check assignment scanning,
    timeout and recipient selection. Three Start traces cover acknowledgement
    timing and retries. Nine selection callbacks check Start availability
    across create and join modes. Two map profile traces check 71 reads
    and 916 output bytes. Empty and two-file searches check directory
    restoration and map records. Six wrapper traces cover return values,
    map cleanup and slot conversion. Six caller traces cover opening conditions,
    return values and Cancel cleanup. First setup and reopen traces
    verify provider list reuse and WIZ1 bitmap calls with simulated APIs.
    The portable reader in `source/ww1/core/dialog.cpp` loads the seven templates
    through ExeImage. All 68 controls and headers match the independent
    decoder in `--verify-diff`. The portable caption helper matches the
    original resource offsets and text for 32 controls and eight conversion
    cases. The six portable WM_INITDIALOG paths apply captions in ID order
    and match the original traces with simulated controls, including provider
    insertion, limits and focus.
  - [x] **Setup page activation and navigation.** The portable callbacks
    in `source/ww1/core/setup.cpp` matched 73 guest traces. The full run
    passed 154,016 checks. See “Portable setup page callbacks” in the
    memory map.
  - [x] **Player setup and menu return.** The focused comparison passed
    52 dialog 107 events, map reads, slot conversion, cleanup, wizard
    bitmap and reopen checks. Both ways of cancelling setup matched
    at 20 points from the main-menu click through redraw. See “Portable
    player setup and the main menu” in the memory map. The SDL launcher
    passed keyboard and mouse visits, Back, profile filtering, Cancel
    and reopen. All 916 bytes of the TAG30.WSC profile matched.
    All 154,834 regression checks passed. Window pixels are unverified under 0.5.
    Play reaches `0x489acc`. Multiplayer transport remains deferred under 6.5.
- [x] **5.6 Native save/load** (`0x448990`, `0x448c30`) — byte-identical files and post-load state
  (`check-save`); the Windows file dialogs replaced by an in-game equivalent only with
  the owner's decision.
  - [x] **Pause saves in the F2, F3 and F4 openings.** The six
    core and SDL files matched WW.EXE byte for byte at paired list
    addresses. All 24 focused checks passed, as did 78 SDL readbacks
    covering both versions of each save. Clearing the restored
    selection failed 15 comparisons. See the matching section in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Earned survivors after Level 22.** The 5.4 replay adds
    one worker, saves, adds a second and loads. All 879,169 bytes
    matched WW.EXE. The first worker returns on Level 23 as thing 3.
    Clearing its slot after Load failed 11 checks. See “Level 22
    victory and the Level 23 roster” in `docs/ww1/memory-map.md`.
    Full regression passed.
  - [x] Establish the Level 1 WW.EXE save stream and verify original
    reload of tick, camera and thing 1. See “Native save and load reference”
    in `docs/ww1/memory-map.md`.
  - Level 1 pause replay passed. All 889,643 bytes matched with paired
    allocation addresses. Both WW.EXE and SDL saves restored the mission
    through four more ticks. See “Level 1 pause files and native stream
    parity” for verification and limitations.
  - Main-menu Load now covers cancellation, failed open, restricted
    input and a valid Level 1 file through four gameplay ticks.
    A two-request save matched all 889,719 bytes with paired addresses.
    The original consumes both requests and leaves the queue empty.
    See “Main-menu Load and pending route requests” in `docs/ww1/memory-map.md`.
  - First F1 briefing Save and Load passed 33 focused checks and 28
    instrumented SDL samples. All 879,169 bytes matched. Loading from
    main menu, briefing and pause covers the first four timers. See
    “First briefing saves and loads” in `docs/ww1/memory-map.md`.
  - Save signature and version warnings support continuing or exiting.
    The replay compares both pages between warnings from the main menu,
    briefing and pause. The direct header tests cover aborting. See
    “Save header decisions” in `docs/ww1/memory-map.md`.
  - `checks/ww1/check-save-errors.py` verifies the five record error prompts
    in WW.EXE and the destination offset after declining a payload abort.
    Single-player records use the original labels. Eight menu checks cover
    the base and border sets, zero-size items and a partial terrain
    payload observed at the dialog. Three more cover rightclicked, selid
    and the last inn packages item. The first four tables have
    additional checks for incomplete sizes and counts below.
  - Save open and header write failures prompt for abort. Three briefing
    checks cover Yes. No after failed open stops at the null stream
    access at 0x49ad8e. Save writes now follow 0x444b28 item by item.
    Four more briefing checks cover size, count and two payload failures.
    An injected SDL failure left the exact 19-byte prefix on disk.
    No continued without retry. All 879,168 bytes and both display
    pages matched the original in the first briefing.
  - Prepared mission indices 2 and 6 passed twelve checks including direct
    placement into prepared map placeholders after Load. Both 879,169-byte files and eight SDL page pairs matched.
    See “Prepared later briefing saves” in `docs/ww1/memory-map.md`.
  - The prepared Level 1 victory replay now saves and reloads a collected
    hero before Level 2. All 879,169 bytes, nine briefing frames and
    the placed hero matched. Both routes matched 124 Level 2 timers
    with no player orders. See “Survivor gameplay after loading” in
    the memory map.
  - [x] **Saving a moving Level 1 group.** Select seven units and
    issue a ground order. Reselect the leader to pause on timer 9.
    All 890,079 bytes matched WW.EXE with paired allocation addresses.
    Both the original and SDL files matched through the next 120
    timers. All 123 focused checks and 274 SDL readbacks passed.
    Losing unit 681's second waypoint failed 117 checks. See “Saving
    a moving Level 1 group” in `docs/ww1/memory-map.md`.
  - [x] **Short headers and repeated write errors.**
    `checks/ww1/check-short-header.py` follows 24 incomplete headers from
    the main menu and briefing through 96 prompts and 24 exits.
    `checks/ww1/check-persistent-save.py` checks 25 prompts and four saved
    prefixes. All 171 focused checks passed. The SDL launcher matched
    eleven short-file cases and four injected persistent failures.
    Zeroing unread bytes failed eight checks and retrying writes failed
    21. See “Continuing after a short save header” and “Repeated errors
    when writing a briefing save” in `docs/ww1/memory-map.md`.
    All 154,834 regression checks passed.
  - [x] **Interrupted record reads.** After a complete header,
    `checks/ww1/check-short-header.py --records` covers the first four
    tables. All 92 prompts and 46 exits matched across the menu,
    first F1 briefing and campaign options. The 350 focused checks
    include header and complete-file controls. All 21 SDL files
    matched. Clearing the unread bytes of the size or count failed
    three or sixteen checks respectively. See “Continuing after a
    short record size or count” in the memory map. Full regression passed.
  - [x] **Interrupted entity and global table reads.** The first F1
    briefing save was interrupted at 14 later headers. All 256 prompts,
    128 exits, 40 table checks and 41 SDL replays matched. Clearing
    unread bytes failed 45 comparisons. Omitting the first word of
    each clear failed 40. See `checks/ww1/check-save-tables.py` and
    “Interrupted entity and global table reads” in the memory map.
    Full regression passed.
  - [x] **Interrupted routes, scripts and final tables.**
    `checks/ww1/check-save-tables.py` with `--later`, `--moving` and
    `--requests` covers 384 interrupted reads and 768 prompts.
    All 1,926 combined checks passed, plus 728 checks using port-written
    Level 1 files and 154 SDL replays. Three deliberate changes failed.
    See “Interrupted route, script and final table reads” in the memory
    map. Full regression passed.
  - [x] **Three remembered sprites in one save bucket.** With
    `--campaign --cache`, both Level 1 saves matched all 889,727
    bytes from WW.EXE at paired addresses. The reloaded chain and
    four gameplay frames matched. All 128 focused checks passed,
    including 40 interrupted reads. Both complete files and 15
    interrupted loads passed in SDL. See “Remembered sprites in a
    Level 1 save” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Nested script parameters.** The Level 1 pause save with
    two prepared lists matched all 889,899 bytes at paired addresses.
    The old loader stopped after the first prompt on 24 of 128
    interrupted loads. Both complete saves and all 128 interruptions
    now pass in SDL. All 391 focused comparisons passed, including
    both values of the eight-byte pair. See “Nested parameters in a
    Level 1 save” in `docs/ww1/memory-map.md`. Full regression passed.
  - Further error continuation and post-load behavior outside the
    tested missions remain unverified.

## Phase 6 — Front end and release

- [x] **6.1 SDL3 front end** — 8-bit palettized presentation, palette effects, sound mixer,
  input forwarding; no game rules.
  - [x] **Window focus and idle dispatch.** The front end waits while
    inactive and handles the redraw requested by each screen on return.
    The five menu and two mission replays passed all 49 focused checks
    and 34 SDL readbacks. Issuing idle messages during the wait broke
    31 checks, skipping the menu redraw broke 12 and skipping the
    terrain and minimap refresh broke six. The 171 file checks passed
    with the shared redraw path. See `checks/ww1/check-window-focus.py`,
    `checks/ww1/check-game-focus.py` and “Window focus and idle dispatch”
    in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] SDL effects mixer and F1 startup. See “Effects startup, stop
    order and SDL mixing” in docs/ww1/memory-map.md for device coverage.
  - [x] **Opening viewport with fog.** The tips frame copies terrain
    through `0x4193d4` and groups fog draws through `0x419b84`.
    Skipping fog fails all seven viewport comparisons, including
    a patterned mask. For presented game frames see 3.1 and 4.4.
  - [x] **Opening terrain.** The campaign screen draws the full view through
    `0x41913c(1)`, with base tiles, keyed borders, ground overlays
    `0x419880` and clip restoration. All four 640 × 480 indexed surfaces
    match the original. Skipping overlays failed all four comparisons.
    For clipped reveal see 3.1. Scroll redraws `0x418764` through
    `0x418ebc` are covered by Change Game Options in 5.2. Native
    DirectDraw overlap behavior remains unverified under 0.5.
- [x] **6.2 Cinematics** — Cinepak AVI 320×240 at 15 fps with its audio and `VIDS.CAP` subtitles.
  - [x] **Movie presentation with two display pages.** The fullscreen
    Flip at `0x41460a` exchanges the two pages. A copy first diverged
    at EA1CH frame 123. Compare 19,610 presentations and 17,231
    decodes across all 63 clips with `checks/ww1/check-movie-presentation.py`.
    All 360 focused checks passed. With `WW1_LONG_MOVIES=1` all 63
    clips played to completion and passed 19,610 SDL readbacks. Both
    the single-page change and a one-row subtitle shift failed.
    See “Movie presentation with two display pages” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **SDL display recovery.** The four WW.EXE focus traces,
    both intro reset tests, four setup visits and four launcher
    readbacks passed. Retaining stale movie, caption or setup pixels,
    losing the logical display size or missing the menu notification
    failed focused comparisons. See “SDL display recovery” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Opening movies in SDL.** The launcher plays both clips with
    independent skip handling. Centered and full-screen modes passed
    readback checks, including a repeated logo frame and the first
    WWOPEN caption. Shifting the centered movie right one pixel failed.
    Indexed codec colors remain unknown.
  - **Original intro reference:** `checks/ww1/check-intro.py` runs the
    installed intro files through the original AVI parser, codec request
    path, picture presentation, and skip handling. The probe uses a
    synthetic codec frame at the Video for Windows boundary. Menu replay
    disables subtitles. Startup enables them with no sound device and
    exercises both caption path failure and the installed WWOPEN entry.
    The replay checks the first caption at frame 20 and the rendered
    subtitle area at Escape. An uninterrupted WWOPEN replay verifies all
    six caption intervals and gaps over 1,905 frames, including the extra
    final dispatch at frame 1891 and natural return to the menu. Start,
    end and token exhaustion mutations are detected.
  - **Original campaign reference** — `checks/ww1/check-cinematics.py` checks
    profile requests, per-frame caption dispatch and natural completion
    across 61 installed movies (17,210 frames). The end mutation fails
    at EA1CH frame 120. See 5.4 for caller coverage and the clock,
    audio and SDL checks below for playback.
  - **Caption dispatch** — `source/ww1/sdl3/movie_captions.cpp` reads the
    installed VIDS.CAP triplets. The verifier checks all 63 movies,
    including frames with empty video chunks and LOGOS without a section.
    Removing the final extra dispatch fails 60 movies.
  - **Caption rendering** — the centred cinematic path through
    `0x4403a4` and `0x4401a8` uses the installed font and message
    resources. `checks/ww1/check-caption-pixels.py` captures all 66 final
    cursors and subtitle area checksums. Shifting y by one fails all 66.
    WWOPEN covers live caption onset. An oversized first word
    remains unported at `0x440335`.
  - **Indexed movie composition** — `MovieCaptions::compose` runs the
    unscaled 320×240 copy, two-frame clearing and empty-chunk repeat
    before subtitle drawing. The verifier matches 24 presented frames
    from WWOPEN, EA2MS and OB2CH with patterned codec output. Skipping
    the front-buffer copy fails eight frames.
  - **Cinepak RGB24** — `source/ww1/sdl3/cinepak.cpp` decodes the installed
    320×240 two-strip streams. The 63 output CRCs match FFmpeg for all
    17,231 nonempty video packets. Counts match the WW.EXE codec probe.
    Replacing signed division by two with a right shift fails all 63.
    The original Video for Windows indexed palette conversion remains open. The in-tree decoder
    is provisional pending the owner decision below.
  - **Live first mission movies.** The SDL launcher runs the default
    0x140 path with a 320×240 logical display, Cinepak RGB24, the PCM
    ring and one event per record. The dummy EA1MS replay checks 195
    presentations, including 179 decoded frames against RGB CRC32
    `b86f36e3`, repeats, display restoration and Escape during preload.
    Other video modes, indexed output and physical hardware remain open.
  - **Movie clock** — `checks/ww1/check-movie-clock.py` samples the
    original EA1CH replay after each of 132 flips. Six traces cover
    single-precision deadlines, an initial timer above 2^24 ms, the
    0x400 wait bypass, cursor boundaries, wrap and catch-up. The SDL
    clock matches all six with simulated inputs. Including the interval
    end fails all three sound cases.
  - **Focus recovery** — `checks/ww1/check-movie-clock.py --focus` delivers
    WM_ACTIVATEAPP through the original window procedure. The two
    additional SDL clock checks cover inactive polling, deadline reset
    and sound restart. Suppressing the restart fails the focus sound
    case. The original probe also checks surface loss and
    palette reapplication. The SDL tests inject focus and reset events.
    Native display and physical audio tests remain open.
  - **Movie input** — `checks/ww1/check-movie-input.py` verifies EA1CH
    skip during audio preload, Escape, left click, and ignored inputs
    followed by A. The SDL verifier dispatches one synthetic event
    per active record and checks PCM, write and decode counts. The
    focus traces also exercise SDL event translation. Switching skip
    to left release fails the click case. The SDL event pump removes
    one queued event per poll. Consuming two fails the Escape, left
    click and mixed input sequences. Native input remains unverified.
  - **Original movie audio reference** — `checks/ww1/check-movie-audio.py`
    compares DirectSound writes against indexed PCM through EOF for all
    63 installed movies and on Escape for EA1CH. A one-sample source mutation fails at byte zero.
    Cursor timing is synthetic.
  - **SDL stream checks** — `--verify-diff` walks all 63 movies' interleaved
    records, checks the PCM format and passes samples through an offline
    SDL3 stream. The three-decode and EOF checks compare write counts,
    sizes and CRCs with WW.EXE. Counting empty video chunks as decodes
    fails the 47 affected movies.
  - **SDL audio device** — `MovieAudio` supplies the 88,200-byte looping
    buffer to the SDL playback callback. EA1CH runs twice on the dummy
    device through the last frame, uninterrupted and with a 60 ms pause
    at the first cursor wrap. Both compare 385,140 submitted PCM bytes
    and reject a two-byte write offset mutation. A separate WW.EXE
    trace checks the burst of frames after an earlier restart with a
    stalled cursor. Hardware output latency remains open.
  - **SDL window diagnostic** — both EA1CH device replays render 132
    decoded pictures into a hidden 640×480 SDL window. Readback checks
    the black margins and the RGB24 checksum of the 320×240 image.
    A one-pixel shift fails both runs. Focus loss and gain travel through
    the SDL queue. Indexed codec output, native input and physical
    display recovery remain unverified.
- [x] **6.3 Music** — General MIDI playback of `Data/MIDI/*.MID` as the original's MCI calls order it.
  - [x] **Music at later campaign results.** After the second through
    seventh mission in each campaign, compare every MIDI command
    through the menu or next mission. The 24 prepared victories and
    four defeats passed 348 comparisons and 312 SDL readbacks.
    Changing the menu track failed 16 checks. Skipping the stop
    before the result clip failed 28. See “Music at later campaign
    results” in `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Complete digital music tracks.** All 17 installed tracks
    matched WW.EXE through the first repeated block, including
    final padding and each completion message. Advancing the
    restart offset by one byte failed all 17. All 35 dummy SDL
    playback checks passed. See “Complete RES.003 tracks” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **First mission music in all four campaigns.** The WinMain
    comparison now checks 72 snapshots including the MCI commands
    and song-open flag. Eight SDL launches matched each movie,
    digital track or MIDI sequence and 40 renderer readbacks.
    Selecting the wrong MIDI filename failed only the three affected
    missions. See “First mission music in all four campaigns” in
    `docs/ww1/memory-map.md`. Full regression passed.
  - [x] **Level 1 result music.** The 13 MCI checkpoints in
    `checks/ww1/check-result-display.py --music` cover both result movies,
    the menu after defeat and the next briefing and Level 2 entry.
    The SDL launcher matched the tracks and 36 screen readbacks.
    A changed slot failed five checks and a late stop failed two.
    See “Music at Level 1 results” in the memory map. Full regression passed.
  - [x] **Music from launch through the first mission.**
    The installed RES.003 selects digital playback. The launcher
    matched tracks 10, 11 and the selected mission track. Removing the
    archive from a temporary installation view exercised MIDI with
    the same inputs. The setup dialog uses the same completion handler.
    `checks/ww1/check-stream-start.py --menu-loop` and the SDL callback
    matched 3,219,456 bytes through the first repeated block. Ignoring
    the completion event failed the comparison. See “Menu and campaign
    playback” in the memory map. Full regression passed.
  - **Original MCI reference:** `checks/ww1/check-music.py` verifies the
    main-menu transition, F1 campaign selection, all 12 selection slots
    covering nine installed tracks, the music toggle at selection, MCI
    completion notifications, MCI errors, and window destruction. The
    probe records the original commands and song-open flag with a
    Windows MCI stand-in. All four campaigns verify silence at the
    briefing movie request and the selected track already open at
    the level archive read. F1 also checks slot 7 and music off.
    A mutation to the mission track read is detected.
  - **Digital music playback** — `source/ww1/sdl3/music_stream.{hpp,cpp}`
    implements `StreamIO` over the installed RES.003 and an SDL audio
    stream. The standalone `--music-track N` mode runs the 20 ms timer
    and routes queued 0x1500 events through the window procedure branch.
    `checks/ww1/check-stream-start.py --pcm` records the original 96 KiB fill
    plus the first 8 KiB refill on each of 17 tracks. A shortened copy
    also exercises completion and the next refill. Consuming the event
    before restart fails the replay. Hardware latency remains unverified.
  - **Portable MIDI commands** — `mission_music` selects the MIDI path
    when archive 3 is absent. `music_message` handles MM_MCINOTIFY and
    stream completion. The 22 `checks/ww1/check-music-dispatch.py` cases
    compare selections, disabled music, errors and callback suppression
    at the MCI boundary. Changing the notification success code fails
    three cases.
  - **SDL MIDI playback** — `MidiPlayer` handles the SONG commands,
    uses the installed executable's filename table and plays synthesized
    stereo PCM via SDL. `--midi-slot N` runs the selection and completion
    paths in isolation. The OpenJDK helper uses the host instrument bank.
    All twelve slots match the lengths from `checks/ww1/check-midi-duration.py`.
    Adding one sample frame fails all twelve. The dummy device check also
    drains the last song and verifies notification, seek, replay and stop.
    Opening a song currently blocks during synthesis. The menu requests slot 10.
    The later missions are checked above. Physical output remains unverified.
- [x] **6.4 Headless `--verify-diff` suite** covering every gate.
  - [x] **Mapped memory lookup.** In three Level 1 vehicle replays
    the old lookup checked 3,074,101,472 ranges for 94,202,847 byte
    accesses. Indexing the first range per page reduced CPU time from
    2.13 to 0.87 seconds. All 126 game comparisons and 304,560 direct
    reads and writes agreed. Prioritizing a later overlapping range
    failed the new check. See “Mapped memory lookup” in the memory
    map. Full regression passed.
  - [x] **Application startup.** `checks/ww1/check-application.py` enters
    WinMain and follows the first F1 briefing through Level 1 entry.
    The SDL check passed 36 stage comparisons across six audio cases
    and one complete menu song. Skipping the first cooperation request
    failed 30 checks and bypassing RES.003 failed 24. See “WinMain
    through the first mission” in the memory map. Full regression passed.
  - [x] **Dummy audio startup during PCM capture.** A forced 55 ms
    delay reproduced the wrap failures on tracks 1 and 16 and the
    shortened track 0 replay. Both wrap CRCs matched PCM starting
    one ring late. Capture now waits for the play cursor to advance
    before starting timer iterations. All 18 checks passed with the
    delay. An eight-second stall still failed at the six-second
    deadline. See “Dummy-device startup” in `docs/ww1/memory-map.md`.
  - The standard dummy SDL run passed 197,812 checks with zero failures
    or skips. It includes 2,674 new Level 10 order checks, 792 Level 22
    tile checks and 63 movie checks. See 4.3 and 6.2 for the separate
    extended runs. The SDL and core-only builds completed without
    warnings. The core boundary check passed. This run includes the
    mission-start fixture in 2.1 and the 700-frame live gate in 4.4. The 4.2
    objective gate passed for all 40 campaign records in all four states.
    These comparisons cover prepared states and do not establish that
    every campaign can be completed by playing it.
- [deferred] **6.5 Multiplayer** (DirectPlay, IPX, KALI) — until the owner decides scope.
  Includes the mission-start handshake `0x48977c`, called at `0x41fc83` after
  `ww1::start_network_ai` (2.1k5 notes).
  Reached network paths log their original address.
- [deferred] **6.6 Enhanced edition and translations** — until Classic reaches Phase 5;
  then follow the War Wind II design (`docs/ww1/lessons-from-war-wind-ii.md`).

## Owner decisions

Record each answer here with its date.

- 2026-12-11: defer the Windows runtime reference (0.5) and use static analysis for the current pass.
- The owner controls the first commit. Obtain explicit authorization before committing or pushing.

## Implementation notes

- WW1 decodes Cinepak in `source/ww1/sdl3/cinepak.cpp`. MIDI playback uses
  OpenJDK's Gervill synthesizer through `source/ww1/sdl3/MidiRender.java`.
- The shared launcher starts WW1, WW2 Classic or WW2 Enhanced. Each game
  keeps its own core and SDL3 front end. The [integration report](docs/ww2-integration.md)
  records the boundaries and comparisons.
- The collection uses the [MIT License](LICENSE) for original code and
  documentation. The current WW2 frame comparison runs through
  `checks/check-integration.py` with both titles built.
- The shared build script now accepts `--ww1` and `--ww2` and calls
  `scripts/check-boundaries.py` directly for each selected game.
