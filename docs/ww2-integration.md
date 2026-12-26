# Running both War Wind games on macOS

The [collection](../README.md) runs War Wind, War Wind II Classic and
War Wind II Enhanced from one executable. Quit and reopen the app to
switch titles. The picker shuts down its SDL and SDL_ttf session before
the selected game initializes its window.

## Project layout

```text
CMakeLists.txt
source/
  launcher/          picker, artwork, keyboard and pointer input, dispatcher
  shared/            installation search
  ww1/               CMakeLists.txt, core/, sdl3/
  ww2/               CMakeLists.txt, core/, sdl3/
assets/
  launcher/          collection icon
  fonts/             Exo 2 and its license
  ww2/lang/          Enhanced UI catalogs
checks/              joint checks, ww1/, ww2/
scripts/             build and packaging tools, ww1/, ww2/
docs/                joint guides, ww1/, ww2/
gamedata/            optional local installations under ww1/ and ww2/
```

The collection builds both engines from `source/ww1/` and `source/ww2/`.
The launcher can use each original installation in place. Git ignores
local game-text translations, saves, game executables, reference captures
and build products.

## How launch works

- `source/launcher/main.cpp` forwards the selected title to `ww1::run` or
  `ww2::run`. The WW2 Enhanced choice passes `--enhanced`. The two standalone
  programs call the same functions. Each function lives in its title's
  `sdl3/run.cpp`.
- A title's SDL target compiles against only its own core. Both have files
  named `core/graphics.hpp` and `core/level.hpp`. The dispatcher's compiler
  search path includes neither game's source root. WW2 retains its dedicated
  `ww2_enhanced_core` and `ww2_enhanced_sdl3` targets. Both WW2 display
  targets receive the same optional Smacker definition and library.
- `source/shared/installations.hpp` checks directory candidates. Each game
  validates its own executable and data. On startup the picker honors
  `WW1_DATA` and `WARWIND2_DATA`, then its own saved paths, then the game's
  discovery routine. The picker stores only `ww1-path` and `ww2-path` in
  SDL's preferences directory for Strategic Simulations / War Wind Collection.
  Passing `--game` bypasses the picker and its saved paths. Use `--data` to
  select a directory directly.
- `scripts/package-macos.py` stages the icon, fonts, translations, WW1 MIDI
  helper and non-system libraries. It rewrites dependency paths in the staged
  copies, signs them locally and checks the bundle before replacing the
  previous app. The local app has an ad hoc signature. Distribution signing
  and notarization are outside this build.

## Verification

Run the [verification commands](../README.md#verify) from the project root.
The integration test compares the combined app with standalone builds.
The QEMU tests compare specific behavior with each original game.

| Check | Result during the migration |
|---|---|
| File comparison | Integration changed only paths in comments across 435 WW1 core files. Of 76 WW2 core files, only `data_path.cpp` changed. |
| Core-only build | All 104 C++ files built without SDL. Compiler dependency lists contained no SDL or OS UI headers. |
| Source boundaries | Both missing-entry-point cases and 15 deliberately invalid edits were rejected. |
| Release builds | The joint build and both per-title builds completed without warnings. The macOS app passed strict signature verification. Its single executable and ten local libraries resolved in a relocated copy. |
| Independent build | A separate copy built with no installations, generated game translations, local test captures or optional decoder. The picker opened without either title. Supplying external data and references then passed the integration suite. |
| WW1 regression | The final standalone run passed 197,812 checks with no failures or skips. After removing the system Java diagnostics from the earlier log, all 197,799 previous passing lines matched. Only the 13 MIDI outcomes and final failure count changed. |
| WW1 focused checks | The menu BMP matched the standalone WW1 baseline. All 176 random draws, five resource archives and 19 notice steps matched the original. A mutated generator failed on draw zero and a mutated notice step failed on the bounce check. |
| WW1 C++ driver | The independent driver linked the relocated core. Four campaign levels and two network maps matched the original. A deliberate change to the race lookup produced a difference. |
| WW1 launches | Regenerating 114 snapshots across 12 application starts and six scenario starts reproduced both reference files exactly. |
| WW1 audio setup | The original Java command could not locate the installed JDK. The relocated app found Homebrew OpenJDK 25 with a system-only `PATH`. Both WW1 audio paths started and stopped on the dummy device. All 12 MIDI slots and the completion check passed in a focused run against the rebuilt library. |
| WW2 focused checks | The three regenerated hover and roof references matched the earlier captures. The extra fog and minimap checks matched 620,640 and 21,700 pixels respectively, including ten markers. |
| WW2 simulation | The standalone WW2 baseline and the combined program reported the same random state, live count, position and health hash, and exploration count after 120 frames on each level from 1 through 48. |
| WW2 screens | The 31 verifier BMPs matched the standalone WW2 baseline byte for byte. The verifier exercised both Classic and Enhanced, including the optional movie decoder and intro dismissal. |
| Startup | All three choices passed through the picker's SDL event loop and into the selected game. Separate tests exercised invalid data, a single installed title, saved paths, environment overrides and nested and sibling installations. Both WW2 editions also started with the movie decoder disabled. |

A relocated executable initially missed an adjacent installation when
started from one game's folder. The search now also checks for a
`ww1/gamedata/` or `ww2/gamedata/` folder next to the working directory.
Some WW1 checks also compare the generator comment at the top of a reference
file. Updating those paths restored the full-file comparisons. The recorded
values are unchanged. The local build logs, regression output and the two
renderer reports are under `build/verification/collection/`.

### Limits

These comparisons cover selected actions and checkpoints. They provide
no new evidence for an entire campaign, original DirectPlay interoperability
or switching titles inside one running game.

The separate WW2 `run-map-refresh-audit.py` diagnostic reports 62 passes
and 11 failures. Ten involve live scenery changes and one involves a
harvested resource on the minimap. Running the same diagnostic against
the standalone WW2 baseline produced byte-identical output. This diagnostic alone cannot establish a mismatch
with the original Windows game.

The Finder launch and the native folder chooser need a check in a desktop
session. LaunchServices returned `-10827` for both the collection and the
standalone WW2 app in the build session. A standalone AppKit call to
`NSApplication.sharedApplication` also aborted. These results leave actual
desktop behavior unknown. For a manual check, open the app outside the
project, choose each installation, relaunch and check that the picker
remembers both folders. Start each choice and confirm its first menu.

## Why the games keep separate cores

The following measurements come from the initial C++ source comparison
and local experiments before the move. In this section, `core/` and
`sdl3/` are relative to the corresponding title's source folder.

The games share familiar RTS concepts, including cells, occupants, routes,
command masks and indexed graphics. Their implementations give those concepts
different meanings.

| Area | WW1 | WW2 |
|---|---|---|
| World | `core/level.hpp` stores 96 × 96 terrain and 192 × 192 occupancy grids, 2,048 things of 124 bytes and separate unit, house and vehicle tables. | `core/level.cpp`, `core/types.hpp` and `core/entities.hpp` use a 128 × 128 grid of six-byte cells and 2,048 runtime entities of 640 bytes each. |
| Movement | `core/passability.cpp` and `core/route_solver.cpp` follow occupant chains through `Memory` and allocate linked search nodes. | `core/world.cpp` and `core/path_setup.cpp` use `MovementWorld`, entity flags, held cells and per-entity paths. |
| Random numbers | `core/crt.hpp` uses the Watcom sequence. Seed 1 yielded **16,838**. | `core/types.hpp` uses the MSVC sequence. Seed 1 yielded **41**. |
| Saved state | `core/save.cpp` writes `WARSAV` version 1. Its level loader recognizes `WARMAP`. | `core/warsav.cpp` writes `WARMAP` version 1, skips six bytes on load and then checks the version. |

Replacing either random generator with the other changes the first draw.
Changing map dimensions alone would leave incompatible movement rules.
The shared `WARMAP` tag is ambiguous. Route files through the selected
game and keep its save directory and preferences private.

### Which graphics and text code can be shared

For each top-level `D3GR` entry in the installed `RES.*` archives, I passed
the same bounded byte range to WW1's `d3gr_frame` and WW2's
`D3GRBank::frame` in the two `core/graphics.cpp` files.

| Installation | D3GR entries | Frame slots | Identical nonempty frames | Empty frames returned only by WW1 |
|---|---:|---:|---:|---:|
| WW1 | 371 | 11,953 | 9,734 | 2,219 |
| WW2 | 1,070 | 31,621 | 27,014 | 4,607 |
| Total | 1,441 | 43,574 | 36,748 | 6,826 |

All nonempty frames agreed on dimensions, offsets and palette-index bytes.
Empty frames matter because an empty glyph can still move the pen. These
counts cover entries beginning with `D3GR` and exclude embedded graphics.

Three synthetic comparisons show why the public readers should stay separate
even if the byte decoding is shared.

| Same input to both C++ ports | WW1 | WW2 |
|---|---:|---:|
| One-pixel frame, X field `0xffff` | 65,535 | −1 |
| Palette component 63 at nonreserved index 20 | 252 | 255 |
| First entry of a two-entry archive with 2 and 3 payload bytes, via `core/resources.cpp` | 5 bytes to archive end | 2 bytes to next offset |

WW2's specialized `core/enhanced/bitmap_font.cpp` retains empty glyphs. On WW1
`RES.001` entries `0xe7` through `0xfe`, it matched WW1's `set_font`,
`glyph_advance` and `d3gr_frame` for spacing, offsets, dimensions, advances
and pixels across 24 fonts and 6,144 glyph slots, including 1,895 empty
glyphs. This establishes font decoding on these files. Screen placement,
wrapping and translated text in WW1 still need independent tests.

## Potential future WW1 Enhanced work

WW1 Enhanced remains deferred. These are candidate areas for further testing.

* **Text.** WW2's `core/enhanced/catalog.cpp`, `core/enhanced/stand_in.cpp` and
  `sdl3/enhanced/text_plane.hpp` are candidates for reuse. Keep each
  game's translation catalog separate because the same resource number can
  mean different text. WW2 observes `Canvas8` writes and glyphs. WW1 uses
  `Surface8`, its blitter and `IndexedMissionScreen`. A future WW1 observer
  needs to account for glyphs, overwrites, copies and restoration.
* **Controls.** WW2's `sdl3/enhanced/enhanced_action_layout.hpp` uses action
  IDs through 31. WW1's `core/command_row.cpp` resolves a clicked slot through
  bits 0–24 and dispatches by row group. A common grid can display actions
  supplied by each game. Each game must resolve availability, targeting and
  the command that actually runs.
* **Orders and widescreen.** WW2's `core/enhanced/enhanced_orders.hpp`
  reads entity fields and posts to `MovementWorld`. Its
  `sdl3/enhanced/enhanced_view.hpp` couples drawing and hit testing.
  WW1 needs its own selection, order, camera and minimap integration. Keep
  any future Enhanced code behind the existing mode-neutral hook rules and
  out of Classic.
