# War Wind — Portable C++20 + SDL3 Engine Reimplementation

A 1:1 portable reimplementation of `WW.EXE` 1.2 (DX3), the 1996 Strategic
Simulations real-time strategy game *War Wind*, verified against the original
Win32 executable running under bare-metal QEMU. See the [collection guide](../../README.md) to build both games.
Run these commands from the collection root. The [WW1 porting guide](porting-guide.md)
describes how to verify an engine change.

> **No copyrighted game assets are included in this repository.** Supply
> your own installation of *War Wind* (for example GOG, version 1.2). Copy
> or extract it to `gamedata/`, which git ignores:
>
> ```sh
> innoextract --language en-US -d gamedata "setup_war_wind_1.2_(25952).exe"
> ```

## Status

The launcher plays the logo and opening movie before the main menu.
Press Escape or click to skip the current clip. Click (320,80) on the
menu to replay both clips or (320,420) to quit. The software cursor and
hover hints work. A left-button press can be cancelled by releasing outside the
button. Selecting a faction by click or F1–F4 now opens its campaign
options screen. Click (501,175) to adjust game options or (501,212)
for sound. Both return buttons save changes. Click (501,255) for
faction text. The arrow buttons scroll while held. Click (520,420)
on the options screen to return to the main menu.

On the campaign screen, (501,85) opens Load. The Built In Scenarios
button at (501,126) opens the orders page. Back returns to campaign
options. Start opens the mission without a movie. The selection advances
when you open the page, even if you go back. Close tips to play.
Six starts have been checked through world frame 164. Dismissing
the Level 55 statistics screen returns to campaign options.

Click the button at (375,420) to see the first mission
briefing. Click (530,420) to read the orders. The arrows near (460,350)
and (460,365) scroll the text. Click (580,425) to go back. Advancing
again plays the mission movie. Escape or a left click skips it. Both
completion and skip load the first campaign level and draw its terrain
offscreen. The first gameplay tick evaluates the opening triggers and
draws terrain, fog, HUD, minimap and tips, runs the opening AI pass and
presents the frame with the software cursor. Click the left arrow to
advance tips. The checkbox toggles “Show tips at startup”.

Credits opens from the main menu or the campaign options screen.
Press a key or click during scrolling to jump ahead. On the final picture,
move the pointer over a portrait to see its caption. A key or left click
returns to the menu that opened Credits.

The center of the main menu opens the setup wizard. Single Player
accepts a name, lists the installed custom scenarios and lets you
change the filters and player slots. Press Escape or click Cancel
to return. Play still stops at the unported routine `0x489acc`.
No multiplayer service is connected. CMake uses SDL3_ttf for the
dialog labels when available. Otherwise SDL's built-in font is used.

Switching away from the window suspends regular menu and mission
updates. Returning refreshes the active screen. The game clock keeps
running while the window is inactive.

Hold the left button below the minimap or `[` to see active units.
Hold the right button below it or `]` to see units in the inn. Move
the pointer vertically to scroll longer lists. Right-click the upper
portrait to center on the leader. Click the lower portrait to center
on the selected unit or vehicle. Hold the right mouse button over
that portrait to view its statistics.

With an eligible unit or group selected, hold Alt to preview a route.
Alt-click to add a waypoint. A regular left click finishes it. The game
also sends the order when the route reaches its capacity.

Press Q during play for Save Current Game and Load a Saved Game.
These use the system file chooser. Save suggests the installation’s
`SAVES` directory and adds `.SAV` to extensionless names. Keep separate
copies of original saves. Level 1 checks cover loading from
the main menu, campaign options, briefing and pause menu. The first
F1 briefing supports Save and Load on page zero. The pause save and
resume checks cover the opening missions of all four factions.
Loading a file with two pending route requests leaves the queue
empty, as in WW.EXE.

A bad save signature or version prompts before loading. If the
header is incomplete, Yes at
the abort prompt exits the game. No continues the header checks and
can produce more warnings. For files cut short during the first four
tables, the next prompt depends on the last bytes read and which
screen opened Load. These checks do not establish save recovery.
The first F4 victory also supports a briefing save and reload. In the
verified run a worker carried over to Level 23 at (6, 7).

Prepared campaign states now exercise victory, defeat and campaign
completion. Release the left mouse button on the results to save progress
and start the outcome movie. Level 1 victory leads to the second briefing,
where the final prompt lets you cancel or start level 2. The replay checks
the first 8106 timers, including a vehicle reversing and a neutral AI search.
A complete unassisted campaign playthrough remains unverified.

Closing tips updates sight, the minimap, the software cursor and the
event timers, then processes the first two off-map units and queues
sprites and minimap markers. In level 1 the game completes the entity
pass, draws terrain, sprites, fog and the HUD, then presents the first
world frame. Both display pages match WW.EXE for 700 level 1 frames
after closing tips. With tips disabled, the campaign timer checks cover 39 independent
starts. Unported calls still report the original address.
The right button saves the tip number on press. An unchecked box or
tip number zero saves zero, which skips tips on the next launch. To restore the default tip,
remove the four-byte `tips` file in SDL’s per-user preferences directory
for `Strategic Simulations` / `War Wind`. The installation stays unchanged.

Movies use the SDL RGB24 decoder. The original Windows codec’s indexed
color output remains unverified.
In centered mode, captions use the installed font and current game
palette. The original full-screen mode suppresses captions even when
the setting is on.

Press F9 on the main menu, campaign options or briefing to save the
front page as an indexed LBM file in the same preferences directory.
During play with tips closed, use Ctrl+S or Ctrl+Shift+S.
The game uses the first available name from `WW00.lbm` to `WW99.lbm`.
If all 100 exist, it skips the capture. Use `--screenshot FILE` to
save the first menu frame as a BMP. See `TASKS.md` for progress.

Launch `build/WarWind-SDL3` after building. It looks for `gamedata` in the working
directory, the executable's directory, and its parent. For a separate installation,
set `WW1_DATA` to the directory containing `Data`. The headless verifier uses the same lookup.

The game plays digital music from `Data/RES.003` when present and
uses MIDI if that archive is missing. To preview digital music, run
`./build/WarWind-SDL3 --music-track 0`. The installed `RES.003` has
tracks 0 through 16. Press Ctrl+C to stop. This standalone mode uses
the game timer, stream refill and completion handler.

For MIDI, run `./build/WarWind-SDL3 --midi-slot 10` and press Ctrl+C
to stop. Slots 0–11 select nine installed songs through the game's
filename table. MIDI playback and the MIDI part of `--verify-diff`
require OpenJDK 17+ and the Gervill synthesizer. See the
[Java search order](../../README.md#build) on macOS.
The build script places `MidiRender.java` beside the command-line executable
and in the app's Resources folder.
On macOS it uses the system GS instrument bank. Elsewhere it uses the
JDK default bank. Set `WW1_SOUNDBANK` to an installed DLS or SF2 file
to override the bank. Opening a song renders it fully in memory before
playback begins.

## Repository layout

- `source/ww1/core/` — portable C++20 library `ww1_core`, no SDL or OS UI:
  loaders, simulation, AI, triggers, objectives, HUD and menu draw lists,
  saves.
- `source/ww1/sdl3/` — thin SDL3 front end: palettized presentation, audio,
  AVI cinematics, digital music, MIDI, input forwarding.
- `checks/ww1/` — QEMU differential probes of the original and their reference
  captures.
- `scripts/build-sdl3.sh --ww1` builds WW1. The tools in `scripts/ww1/` inspect the executable and level data.
- `docs/ww1/` — target identity, evidence per subsystem, open questions.
- `gamedata/` — the user's installation (git-ignored). `workspace/` holds
  the installer (git-ignored).

## Documents

| File | What it is |
|---|---|
| `AGENTS.md` | Engineering and reverse-engineering rules for every session |
| `TASKS.md` | The task ledger, in dependency order, with owner decisions |
| `docs/ww1/target-manifest.md` | Executable and data identity: hashes, PE layout, imports, files |
| `docs/ww1/porting-guide.md` | How to port a routine and verify it (method) |
| [Reproducing a game engine on another operating system](../cross-platform-engine-fidelity.md) | Standalone guide to preserving behavior across operating systems, with tests by genre |
| [Lessons from porting War Wind](lessons-from-war-wind.md) | Case studies and supporting evidence from this port |
| `docs/ww1/lessons-from-war-wind-ii.md` | What the War Wind II port learned, and what differs here |
| [Running both War Wind games from one project](../ww2-integration.md) | Source comparison, launcher design and integration results |
| `docs/ww1/memory-map.md` | WW.EXE routines, calling conventions, globals and tables found so far |
| `docs/ww1/qemu-probe.md` | The QEMU probe of the original and the checks built on it |
| `docs/ww1/data-formats.md` | Data formats as WW.EXE reads them (RES archives, D3GR, palettes) |

## Gates

```sh
sh scripts/build-sdl3.sh --ww1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWind-SDL3 --verify-diff
```

The headless run advances game time without waiting for player input.
It can keep a CPU core busy, and long mission and audio checks can
leave the last printed line unchanged for several minutes. The
`qemu-system-i386` probes below are separate runs of the original.
They are needed when refreshing or checking a reference. A normal
`--verify-diff` run uses the reference data already in the tree.

Two optional environment variables extend the same command. Set
`WW1_LONG_TIMERS=1` for 1,036 checkpoints across 39 fresh campaign
starts, up to timer 20,000 or the first result. Set `WW1_LONG_MOVIES=1`
for real-time silent playback and SDL readback of all 63 movies, about
22 minutes of video. The default run checks the shorter mission
samples and every movie's indexed composition, decoded RGB and PCM.

`python3 -I scripts/ww1/pe_info.py` prints the executable's layout and imports;
`python3 -I scripts/ww1/survey_levels.py` parses every level of the installation.
The following checks compare against the original in QEMU. Where
supported, `--mutate` deliberately changes behavior to test whether
the comparison detects it.

```sh
python3 -I checks/ww1/check-rand.py
python3 -I checks/ww1/check-resources.py
python3 -I checks/ww1/check-d3gr-frames.py
python3 -I checks/ww1/check-palette.py
python3 -I checks/ww1/check-level.py      # --all: every network map
python3 -I checks/ww1/check-sprites.py
python3 -I checks/ww1/check-text.py
python3 -I checks/ww1/check-format.py
python3 -I checks/ww1/check-passability.py
python3 -I checks/ww1/check-pass-maps.py
python3 -I checks/ww1/check-chains.py
python3 -I checks/ww1/check-things.py
python3 -I checks/ww1/check-cars.py
python3 -I checks/ww1/check-boarding.py
python3 -I checks/ww1/check-carry.py
python3 -I checks/ww1/check-startup.py
python3 -I checks/ww1/check-mission-start.py
python3 -I checks/ww1/check-ai-reset.py
python3 -I checks/ww1/check-notice.py
python3 -I checks/ww1/check-ai-predicates.py
python3 -I checks/ww1/check-ai-site.py
```

 Tools used so far: `innoextract`, `qemu-system-i386`, `cmake`, `clang`
and LLVM `objdump` (Xcode), SDL3, Python 3 (Homebrew on macOS).

## Where to continue

The [combined app](../../README.md) offers both games and WW2 Enhanced.
See the [integration report](../ww2-integration.md) for test coverage and limits.

The [cross-platform guide](../cross-platform-engine-fidelity.md) explains
how to distinguish engine differences from changes in OS behavior and
suggests tests for seven genres. The [War Wind retrospective](lessons-from-war-wind.md)
keeps the detailed evidence for this port.

All 30 in-scope tasks in [TASKS.md](../../TASKS.md) passed their checks.
The remaining entries are owner deferrals for the native Windows
reference (0.5), multiplayer (6.5) and the Enhanced edition and
translations (6.6).

Start with the [build and verification commands](#gates).
The sections below group the checks by subsystem.
[The memory map](memory-map.md) records the evidence and limits
for each comparison. A complete unassisted campaign playthrough
remains unverified.

The 0.1 survey in “Globals and tables” and “PE resource references” in
`docs/ww1/memory-map.md` identifies the fixed tables, observed fields and
startup and dialog icon checks. See `docs/ww1/qemu-probe.md` for running
the standalone comparisons against the current core.

For 3.1 and 4.3, replay Level 13 with
`python3 -I checks/ww1/check-level13-sight.py` and the prepared
Level 64 controls with `python3 -I checks/ww1/check-level64-contact.py`.
Player 9's house sight changes exploration on timer 1,271.
All 70 sight controls, 1,176 mission checks and 178 SDL readbacks
passed. Full regression passed. See “Level 13 exploration and
command 108” in `docs/ww1/memory-map.md`.

For 3.1, run `python3 -I checks/ww1/check-ai-sight.py` for scheduled
unit and vehicle sight and `python3 -I checks/ww1/check-ai-sight-live.py`
for five Level 1 frames with prepared counter values. Both pass in
the full suite. Run
`python3 -I checks/ww1/check-live-reveal.py` for clipped and full redraws
and the two harvests at normal speed. The 30 samples and 15 fog and
spell query checks and full regression passed.
See “AI visit stamps and occupancy” and “Level 1 terrain changes
during live sight” in `docs/ww1/memory-map.md`.

For 3.2, run `python3 -I checks/ww1/check-movement.py` for two units
meeting inside a house. The 24 prepared replays compare both
units, routes, map occupancy, events and frames for 14 timers.
All 1,344 comparisons and 432 SDL readbacks passed. Full regression
passed. See “Head-on movement inside Level 1 house 49” in
`docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-vehicle-paths.py` for 36 Level 1
routes with all six subtypes, including a barrier added after
movement begins. All 4,428 checks and 1,620 SDL readbacks passed.
Full regression passed. See “Level 1 vehicle paths and the order
written to unit slot 1” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-detour-turns.py` and
`python3 -I checks/ww1/check-visibility-reference.py` for the two
closed turns and their open controls. All 502 focused checks
and 240 SDL readbacks passed. Full regression passed.
See “Closed turns during a detour” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-spell-step.py` for the
twelve-slot spell check on a cell change. The prepared Level 7 cases
passed 192 focused comparisons and 224 SDL readbacks. Full regression
passed. See “Spell check after a Level 7 step” in the memory map.

For 3.3 and 5.3, run `python3 -I checks/ww1/check-vehicle-click.py --restricted`
for single and group orders in states 2 and 3 and with the seated flag.
Run `python3 -I checks/ww1/check-item-pickup.py` for automatic pickup.
The 4,816 comparisons and 1,968 SDL readbacks passed. Full regression
passed. See “Level 1 orders rejected after the command flags clear”
in `docs/ww1/memory-map.md`.

Use `python3 -I checks/ww1/check-vehicle-click.py --effects` for Level 1
group selection followed by ground, tree and vehicle orders. The
2,880 comparisons and 800 SDL readbacks passed with controlled sound
channels. Full regression passed. See “Level 1 group orders with
active effects” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-vehicle-click.py --formation`
for individual and group clicks on all six vehicle subtypes. The
1,980 comparisons include the two live pages, route endpoints,
orders and seats. All 740 SDL readbacks passed. Full regression
passed. See “Level 1 vehicle clicks with formation offsets” in
`docs/ww1/memory-map.md`.

For 3.4, `python3 -I checks/ww1/check-order17.py --harvest` continues
the Level 64 tree and cliff orders through pickup, with separate
full-inventory and item-creation failure cases. See “Order 17 pickup
and capacity limits” in `docs/ww1/memory-map.md`. All 467 focused checks
and the full regression suite passed.

Run `python3 -I checks/ww1/check-house-delivery.py` for the Level 7
delivery comparisons. Cases 18 and 19 check the next route after
the house ID is cleared. The 2,546 Level 7 command comparisons and
228 SDL readbacks passed. Full regression passed. See “Level 7
delivery after the house ID is cleared” in the memory map.
For production and construction, see the Level 4 AI replay in 4.3
and the Level 22 builder checks in 5.3. The full suite covered
training, payment, blocked delivery and construction through 750 HP.

For 3.5, run `python3 -I checks/ww1/check-collection-warning.py` to
regenerate `collection_warning_refs.inc` for both answers to the
state 105 prompt. All 651 comparisons and 267 SDL readbacks passed.
Full regression passed. See “State 105 arrival warning and collection”
in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-deposit.py` to compare
the state 106 return at and above 65,535 with both inventory
slots and blocked cells. All 768 comparisons and 320 SDL readbacks
passed. Full regression passed. See “State 106 deposits above
65,535” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-unit-frame.py` and
`python3 -I checks/ww1/check-unit-stationary.py` for frame selection
and event 4. All 425 direct checks, 630 timer comparisons and
294 SDL readbacks passed. Full regression passed. See “Stationary
units, facing cells and shared state bytes” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-vehicle-loss.py` to compare
Level 19 vehicle 41 at 1 HP and on destruction. The 30 comparisons
include three controls for the campaign entry, subtype and local
seat. All 54 SDL readbacks and the full regression passed.
See “Level 19 vehicle loss” in `docs/ww1/memory-map.md`.

For 5.3, run `python3 -I checks/ww1/check-activity-panels.py` and
`python3 -I checks/ww1/check-input-effects.py --activity` for the buttons
below the minimap and the bracket keys. All 153 panel checks, 945
SDL readbacks and both sound checks passed. Full regression
passed. See “Active units and units in the inn” in the memory map.

Run `python3 -I checks/ww1/check-portrait-camera.py` for Level 1
portrait clicks, minimap holds, Home and End. Run
`python3 -I checks/ww1/check-panel-ratings.py` for the damage and armor
thresholds. Add `python3 -I checks/ww1/check-escape-pause.py` and
`python3 -I checks/ww1/check-setting-keys.py` for Escape, speed and music.
All 586 comparisons and 430 SDL readbacks passed. Full regression
passed. See “Home, End and Escape during Level 1 play”, “Speed
and music shortcuts” and “Level 1 portraits and the saved camera”
in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-ingame-help.py` for F1 during Level 1
play, the 237 installed help pages, links, focus and return to play.
All 313 comparisons and 322 SDL readbacks passed. Full regression
passed. See “In-game help and page history” in the memory map.

Run `python3 -I checks/ww1/check-player-mode-keys.py` for F2 through F12
during Level 1 play. All 50 comparisons and 51 SDL readbacks passed.
Full regression passed. See “Function keys and player modes” in
`docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-preview-keys.py` for keyboard cancellation,
reopening the building choices and switching to another command.
The seven runs passed 148 comparisons and 197 SDL readbacks. Full
regression passed. See “Keyboard cancellation of a construction
preview” in the memory map.

Run `python3 -I checks/ww1/check-build-previews.py` to compare
all 17 construction shortcuts, site colors and right-click cancellation
after two opening frames on Level 1. The 408 samples and 425 SDL
readbacks passed. Full regression passed. See “Level 1 construction
previews” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-house-panel.py` for building
selection, replacement and release. Run
`python3 -I checks/ww1/check-input-effects.py --buildings` for the three
Level 22 sounds. All 136 focused samples and eleven SDL replays
passed. Full regression passed. See “Building selection, panel
and sound” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-vehicle-right.py` to check neutral and
occupied vehicles, Shift and command rejections. Add `--orders` for M,
A and U from the vehicle command row. The 714 comparisons and 25 SDL
launches passed. See “Vehicle right-click and command feedback” and
“Vehicle orders from the command row” in `docs/ww1/memory-map.md`. Full
regression passed.

`python3 -I checks/ww1/check-neutral-panel.py` replays clicks on visible
and hidden neutral units, and on Level 64 things 253 and 266. The
240 comparisons and fifteen SDL replays passed, including two
command rejections. Full regression passed. See “Neutral selection
and health bars” and “Level 64 stationary selection” in the memory map.

For 5.3, `python3 -I checks/ww1/check-screen-capture.py` covers the
gameplay Ctrl+S dispatcher as well as the three F9 menu handlers.
Run `python3 -I checks/ww1/check-route-overlay.py` for the drawing requests
and `python3 -I checks/ww1/check-waypoint-input.py` for Level 1 route entry,
movement and rejection messages. The original Windows pen pixels still
need a native comparison. See “Alt route preview and entry” in
`docs/ww1/memory-map.md`.

For 5.3, run `python3 -I checks/ww1/check-level75-travel.py` for
the player-directed approach to the perimeter. All 527 comparisons and
109 SDL readbacks passed. Full regression passed. See “Level 75
perimeter reached with player orders” in `docs/ww1/memory-map.md`.

For 5.4, run `python3 -I checks/ww1/check-result-effects.py` to compare
the two sound stops, movie, campaign progress and first two frames
after each prepared result. The four factions passed 268 comparisons
and 112 SDL readbacks. Full regression passed. See “Results with
active channels and a pending briefing” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-menu-setup.py` for opening setup with
and without exclusive display mode. The 40 snapshots passed, including
the order of the display call. Full regression passed.

For 5.4, campaign replay, both Credits callers, startup settings, opening movies and Quit
passed the full regression suite.
Run `python3 -I checks/ww1/check-credits.py` for both pages and the palette,
and `python3 -I checks/ww1/check-menu.py` for natural scrolling and re-entry.
For startup, replay and Quit, run `checks/ww1/check-startup-settings.py`,
`checks/ww1/check-intro-dispatch.py`, `checks/ww1/check-intro.py` and
`checks/ww1/check-menu-quit.py` with `python3 -I`. Run
`python3 -I checks/ww1/check-campaign-settings.py` for the settings,
scrolling and main-menu return. Run `python3 -I checks/ww1/check-campaign-replay.py`
for campaign movie selection, timing and menu restoration. For Built In
Scenarios, run `python3 -I checks/ww1/check-scenario-menu.py` and
`python3 -I checks/ww1/check-application.py --scenarios`. Continue with
`python3 -I checks/ww1/check-scenario-world.py` for the six openings,
Level 52 movement after a hit and the prepared Level 55 results.
All 1,006 focused samples and 1,056 SDL readbacks passed. Full
regression passed. See “Built In Scenarios after tips” in
`docs/ww1/memory-map.md`. For Load, run
`python3 -I checks/ww1/check-menu-load.py --campaign` and
`python3 -I checks/ww1/check-menu-resume.py --from-campaign` with and
without `--briefing` and `--warnings`. Both paths passed the focused
checks and the full regression suite. The Windows codec palette and native
display recovery remain open in 6.2.

For 5.5, run
`python3 -I checks/ww1/check-dialogs.py --setup-crcs` for the 73 original
notification and command traces. Run `python3 -I checks/ww1/check-lobby.py`
for 52 player dialog events and `python3 -I checks/ww1/check-menu-setup.py`
for Cancel and the menu redraw. `python3 -I checks/ww1/check-setup-profile.py`
checks the installed TAG30.WSC profile. The SDL checks in
`source/ww1/sdl3/verify_setup.cpp` passed both Cancel paths in the full run. See “Portable
player setup and the main menu” in `docs/ww1/memory-map.md`. Native window
pixels are unverified. Multiplayer transport is deferred.

For 5.6, run `python3 -I checks/ww1/check-save.py --campaign --side N --resume`
for N = 1, 2, 3 and concatenate the results for `load_side_refs.inc`.
Use `--compare PATH` to check all bytes with paired list addresses.
All 24 checks, six file comparisons and 78 SDL readbacks passed.
Full regression passed. See “Pause saves in the F2, F3 and F4
openings” in `docs/ww1/memory-map.md`.

For the Level 1 group save in 5.6, run
`python3 -I checks/ww1/check-save.py --campaign --moving --resume`.
Use `--compare FILE` in place of `--resume` for byte comparison.
The 123 focused checks and both SDL launches passed through 120
updates after Load. See “Saving a moving Level 1 group” in
`docs/ww1/memory-map.md`. Full regression passed.

For the three remembered sprites in 5.6, run
`python3 -I checks/ww1/check-save.py --campaign --cache --resume`.
Use `--compare FILE` in place of `--resume` to compare the full file
with the original at paired addresses. Run
`python3 -I checks/ww1/check-save-tables.py --cache` for 40 interrupted
reads. Both complete files and 15 interrupted loads passed in SDL.
All 128 focused checks and the full regression suite passed. See
“Remembered sprites in a Level 1 save” in `docs/ww1/memory-map.md`.

For nested script parameters in 5.6, use
`python3 -I checks/ww1/check-save.py --campaign --nested --resume`
and `python3 -I checks/ww1/check-save-tables.py --nested`. The prepared
save uses all six parameter types. Both complete files and 128
interruptions matched in SDL. All 391 focused checks passed.
Full regression passed. See “Nested parameters in a Level 1
save” in `docs/ww1/memory-map.md`.

For 3.3, 5.4 and 5.6, run `python3 -I checks/ww1/check-level22-campaign.py`
for `level22_campaign_refs.inc`. Use `--compare-save PATH` to compare a
briefing save from the same replay. Player orders lead to a Level 22
win, two roster choices separated by a save and a reload into Level 23.
All 730 checks and 147 SDL readbacks passed. Full regression passed.
This completes 5.4 together with the four campaign menu paths,
briefings, results, built-in scenarios and both routes to Credits.
Native Windows display checks remain deferred under 0.5.
See “Level 22 victory and the Level 23 roster” in `docs/ww1/memory-map.md`.

For 5.6, run `python3 -I checks/ww1/check-result-display.py --hero-save`
for the prepared victory and save round trip. Add `--hero-world` for
the first 124 Level 2 timers. Run
`python3 -I checks/ww1/check-briefing-files.py --roster 2` and repeat with
`--roster 6`. See “Prepared later briefing saves” in `docs/ww1/memory-map.md`.
Use `python3 -I checks/ww1/check-save-errors.py` for file errors and
`python3 -I checks/ww1/check-menu-resume.py --warnings` for main-menu warnings.
Run `python3 -I checks/ww1/check-short-header.py` for the two Load paths
and `python3 -I checks/ww1/check-persistent-save.py` for repeated Save errors.
See “Continuing after a short save header” and “Repeated errors when
writing a briefing save” in `docs/ww1/memory-map.md`. All 171 focused
checks and the full regression suite passed.

Add `--records` to `python3 -I checks/ww1/check-short-header.py` for
46 interrupted size and count reads. See “Continuing after a short
record size or count” in the memory map. The 350 focused checks and
21 SDL replays passed. For the entity tables, timers and globals,
run `python3 -I checks/ww1/check-save-tables.py`. All 774 combined checks
and 41 further SDL replays passed. See “Interrupted entity and global
table reads” in the memory map. Add `--later`, `--moving` or
`--requests` for 384 more interruptions. The 1,926 combined checks
and 154 further SDL replays passed. See “Interrupted route, script
and final table reads” for the limits of the comparison. Full
regression passed. Further error continuation remains open.

For 6.1, run `python3 -I checks/ww1/check-window-focus.py` for the menus and
`python3 -I checks/ww1/check-game-focus.py` for the active and paused
mission. The 49 focused checks passed. See “Window focus and idle
dispatch” in `docs/ww1/memory-map.md`. Full regression passed.

For 6.2, run `python3 -I checks/ww1/check-movie-clock.py --focus` for
the four original focus and surface traces. The dummy driver tests
in `source/ww1/sdl3/verify_movies.cpp` and `source/ww1/sdl3/verify_setup.cpp`
simulate a renderer reset in LOGOS, WWOPEN and both setup dialogs.
The focused tests and launcher readbacks passed. See “SDL display
recovery” in `docs/ww1/memory-map.md`. Full regression passed.

For 6.3, run `python3 -I checks/ww1/check-campaign-music.py` to
regenerate `later_music_refs.inc`. The 28 prepared results passed
348 comparisons and 312 SDL readbacks, with 76 MIDI starts. Full
regression passed. See “Music at later campaign results” in
`docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-result-display.py --music` for
the Level 1 results and the transition into Level 2. The 13 command
and song-state checks passed. See “Music at Level 1 results” in
`docs/ww1/memory-map.md`. Full regression passed.

For the 17 digital tracks in 6.3, run
`python3 -I checks/ww1/check-stream-start.py --loops`. The dummy SDL
checks play the tracks concurrently and compare each separately
through the first repeated block. All 35 checks passed. Full
regression passed. See “Complete RES.003 tracks” in the memory map.

For 6.3 and 6.4, run `python3 -I checks/ww1/check-application.py` for WinMain
through the first mission of each campaign. Use `--scenarios` for the
six scenario starts and `python3 -I checks/ww1/check-stream-start.py --menu-loop`
for a complete menu song. The 72 launch samples, 42 scenario samples
and menu song passed. Full regression passed.
See “First mission music in all four campaigns” in `docs/ww1/memory-map.md`.

For 6.4, the first four `--verify-diff` checks cover address lookup,
overlaps, partial writes and independent copies of the map. See
“Mapped memory lookup” in `docs/ww1/memory-map.md` for the focused
performance comparison. Full regression passed.

The standard dummy SDL run passed 197,812 checks with zero failures
or skips. These include mission startup (2.1), all 40 objective
records in four states (4.2) and 700 consecutive Level 1 frames
(4.4). The last 3,529 additions cover Level 10 orders and research,
Level 22 tile placement and all 63 movies. The longer campaign
and movie runs are reported separately under 4.3 and 6.2.

For TASKS 3.3 and 3.5, run `python3 -I checks/ww1/check-neutral-death.py`
to replay hits on levels 1, 8 and 7. Use `check-unit-frame.py` for
106 direct frame controls and `check-vehicle-effect.py` for the effect
on vehicle 671 after unit 286 leaves the list. These three scripts
print the rows for `neutral_death_refs.inc`, `unit_frame_refs.inc`
and `vehicle_effect_refs.inc` under `source/ww1/core/`. All 441 focused
samples and ten dummy SDL replays passed. See “Neutral unit damage and
frame selection” and “Level 1 vehicle effect after removal” in
`docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-group-reveal.py` for
`group_reveal_refs.inc`. The Level 52 group response and subtype
control passed 315 checks and 71 SDL readbacks. Full regression passed.
See “Level 52 group response by hidden units” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-ai-leader.py` for TASKS 3.3. Levels
3 and 4 exercise the AI reset after a lethal hit. Level 7 preserves
the AI profile when thing 70 takes over. The focused SDL replay matched
all six rendered pages. Run `python3 -I checks/ww1/check-combat.py` for
selected casualties, damage reveals and level 3 task 17. Add
`--generate` to refresh both combat reference files. The 137 focused
samples passed. Run `python3 -I checks/ww1/check-combat-targets.py` for
ignored hits, level 1 bridge destruction, level 3 house destruction
and level 64 kind 8 removal.
Add `--generate` to refresh its 33 snapshots. See “Level 64 kind 8 damage”
in `docs/ww1/memory-map.md` for the original delay tables needed for SDL
replay. Run `python3 -I checks/ww1/check-orders.py` for ground, group,
formation, object and vehicle map orders. Its `--generate` refreshes
16 formation, 66 object and 286 vehicle snapshots. See “Level 1 vehicle map orders”
in `docs/ww1/memory-map.md`. Run `python3 -I checks/ww1/check-nearby-score.py`
for 44 vehicle scoring and response cases. Add `--generate` to refresh
the references. See “Formation limits and clipping” in `docs/ww1/memory-map.md`.
See “Combat response after an empty scan” for the hit, cooldown and miss
cases, including active effects channels and vehicle line of sight.
Run `python3 -I checks/ww1/check-pursuit-queue.py` to replay 11 cases
of units and vehicles resuming waypoints after losing a target.
Run `python3 -I checks/ww1/check-damage-sources.py` for effect-source hits,
death callbacks, explosions, drops, pursuit through timer 80,
post-kill healing and target slot reuse. Add `--generate` to refresh
the references. Run `python3 -I checks/ww1/check-water-route.py` for
23 cases covering subtype 4 shoreline detours, vehicle append and
final waypoint retries under 3.2 and 3.5.

TASKS 2.1 and 2.1k pass the mission startup check. Run
`python3 -I checks/ww1/check-startup-full.py --races` for 40 campaign
missions and two network maps. Network comparisons end before
the DirectPlay handshake at `0x48977c` (TASKS 6.5).

Run `python3 -I checks/ww1/check-menu-idle.py` to compare the original's
19 cursor and hover frames with the stored references. The SDL verifier
checks the core against those references. Run `python3 -I checks/ww1/check-menu-input.py`
for the original press, cancellation, and faction selection traces.
Run `python3 -I checks/ww1/check-menu-options.py` and
`python3 -I checks/ww1/check-options-display.py` for the twelve option
records and 32 display comparisons. Run
`python3 -I checks/ww1/check-briefing-display.py` for the transition to
each faction’s first briefing, scrolling, return to options, re-entry
and the final two frames before playback. Run
`python3 -I checks/ww1/check-mission-movie.py` to verify the four movie
requests and the return to gameplay. Run
`python3 -I checks/ww1/check-game-entry.py` for all four opening levels
through the return from `0x41f64c`. Run
`python3 -I checks/ww1/check-game-tips.py` for the tips setting and the
first timer dispatch. With no saved preference the default is 1.
Run `python3 -I checks/ww1/check-game-entry.py --tick` to compare all four
openings through the first Flip, three level 1 health thresholds and a
second clock. Both `--tick` and `--panel` cover the direct handler
in mode 4 and the return to gameplay mode 5. Use `--panel` for the upper HUD, `--ai` for the original
scheduler trace and `--tips-frames` for 32 level 1 presentations while
the world counter stays zero. Run `python3 -I checks/ww1/check-tip-buttons.py`
for the input and registry write sequence.

Run `python3 -I checks/ww1/check-game-entry.py --world` for all four
openings after closing tips, a pending level 1 page and the cursor,
event, unit, tile speed, sprite and marker variants. Run
`python3 -I checks/ww1/check-live-loop.py` to check 700 original level 1
frames including the AI order on frame 39, the pursuit route on
frame 40, the first impact on frame 78 and the second AI order
on frame 109, followed by unit 681’s lethal hit on frame 152
and the first campaign objective poll on frame 160. Unit 681 is
removed on frame 173 and two overlay draws begin on frame 176.
Run `python3 -I checks/ww1/check-live-loop.py --contact` to check the
natural expiry on frame 662, the prepared foreign selection on
frame 701 and the subtype 4 sounds and blocked footprint search
on frame 702. Run `--verify-diff` to compare the port. See “Level 1
live loop” in `docs/ww1/memory-map.md` for the timer sequence and the
9,025 sight lines from unit 219.

Run `python3 -I checks/ww1/check-live-loop.py --campaign` for level 1
without tips, including the ownerless unit at timer 14128. Continue
with `python3 -I checks/ww1/check-campaign-openings.py` for the original
first Flip on all four levels with campaign names and centered
cursor. Levels 8, 15 and 22 match six world fields
through timer 2000. Level 8 ends in a loss on timer 1120 and its
world counter stays there. The suite also checks the level 15 race overlay
and surrounding pixels and the level 22 pursuit offsets. Extended
checks follow level 15 unit 337 through targeting, movement, death
and removal on timer 18549, and level 22 actor 4 through its pickup
on timer 18612. Longer diagnostics matched all six fields through
timer 40,000 on both levels.

The TASKS 4.3 replay matches WW.EXE through level 4 timer 50000,
including construction, events, gathering and both AI request words.

For TASKS 5.4, run `python3 -I checks/ww1/check-menu-options.py` and
`python3 -I checks/ww1/check-option-names.py` for the campaign options
keys and both editable names. The SDL mapping assumes a US keyboard.
Run `python3 -I checks/ww1/check-briefing-keys.py` for briefing keys
and prepared unit names. Run `python3 -I checks/ww1/check-briefing-roster.py`
for Hall of Heroes portraits, slot selection, the quota notice and
returning from orders. Run `python3 -I checks/ww1/check-briefing-details.py`
and `python3 -I checks/ww1/check-briefing-placement.py` for right-click
details, editing, candidate selection and swaps with prepared heroes.
Run `python3 -I checks/ww1/check-briefing-return.py` for the next briefing
with prepared mission records. Run `python3 -I checks/ww1/check-result-display.py`
for the result frames, campaign record, movie requests and destination
screens. The victory replay continues through cancellation, confirmation
and 124 timers on the level 2 map. To regenerate `result_blocked_refs.inc`,
concatenate the output of the same script with `--blocked 1`,
`--blocked 2` and `--blocked 3` in order. These cover vehicle 33
stopping and reversing or waiting for a clear route. For
`result_cargo_refs.inc`, concatenate the output of `--cargo 1` through
`--cargo 5` in order. These cases prepare state 6 beside vehicle 33
and start it before timer 2. They check payment before the seat test,
rejection, unloading at timer 10 and departure at timer 122.
`python3 -I checks/ww1/check-vehicle-click.py` generates
`vehicle_click_refs.inc` for level 1. The leader approaches a vehicle
placed by command 101 and boards on timer 19, unless the subtype 3
fare exceeds the balance. The same probe selects neutral and occupied
vehicles and checks the panel, damage gauge and fog deselection.
Add `--group` to generate `group_boarding_refs.inc` for two through
four passengers, including the four fares on subtype 3.
Run `python3 -I checks/ww1/check-vehicle-hit.py` for `vehicle_hit_refs.inc`.
The seven Level 1 runs compare the selected vehicle, the immediate hit
and 20 following timers for all six subtypes and one paid rider.
See “Verified Level 1 vehicle damage” in `docs/ww1/memory-map.md`.
For level 2 concatenate the outputs of `checks/ww1/check-result-display.py`
with `--approach 99` and `--approach 100` for `result_approach_refs.inc`.
Unit 4 starts on the east bank. Mouse clicks initiate the approach
to vehicle 33 and the paid rider unloads on timer 148.
Regenerate `research_refs.inc` and `research_key_refs.inc` with
`python3 -I checks/ww1/check-research.py` and
`python3 -I checks/ww1/check-research-key.py` respectively. Level 1 H
completes on timer 721. Before the first Flip the probe checks
the live page for changes during H. All 740 subsequent frames match.
At timer 637 the check sets thing 2's +16 bit 6 to verify the pursuit
restart clears it. To refresh `pursuit_refs.inc`, concatenate the
outputs of the same probe with `--pursuit equal`, `--pursuit far` and
`--pursuit disconnected`, in that order.

For 4.3, run `python3 -I checks/ww1/check-ai-edges.py` for
`ai_edge_refs.inc` and `python3 -I checks/ww1/check-edge-controls.py`
for `edge_control_refs.inc`. The two openings and the construction
and research decisions passed 486 checks and 84 SDL readbacks.
Full regression passed. See “Door and wall construction and research
requests” in `docs/ww1/memory-map.md`.

For 4.3, run `python3 -I checks/ww1/check-ai-upgrades.py` for
`ai_upgrade_refs.inc`. The Level 55 replay through timer 2,000
and 480 calls to the availability test passed 182 comparisons
and 34 SDL readbacks. Full regression passed. See “Level 55
training prerequisites” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-ai-training.py` for
`ai_training_refs.inc`. The Level 20 cases compare the worker,
training site, player resources, RNG, maps and frames across seven
requests. All 560 checks and 172 SDL readbacks passed. Full regression
passed. See “Level 20 training assignments” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-ai-command67.py` for
`ai67_refs.inc`. The Level 3 replays include the original delay
tables and the speed applied at startup. All 532 focused comparisons
and 301 SDL readbacks passed. Full regression passed. See
“Level 3 command 67” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-target-ranking.py` to compare
vehicle 81's choice and the following 12 timers across 25 prepared
Level 64 encounters. The first incorrect order affected the displayed
frame on timer 4. All 600 focused checks and 400 SDL readbacks passed.
Full regression passed. See “Level 64 target ranking” in the
memory map.
Add `--vehicle` for `vehicle_research_refs.inc` or `--interrupted`
for `interrupted_research_refs.inc`. From prepared worker, house
and balance states the first earns bit 4 and selects G. The second
loses house 49 before the third H completes. See “Level 1 vehicle
research and house loss” in `docs/ww1/memory-map.md`.
Regenerate `item_pickup_refs.inc` with
`python3 -I checks/ww1/check-item-pickup.py`. The 29 level 1 setups cover
both inventory slots and the immediate grants from items 12 and 13.
See the inventory notes in `docs/ww1/memory-map.md` for the fixtures.
For construction, run `python3 -I` on `checks/ww1/check-build-limits.py`,
`checks/ww1/check-build-commands.py` and `checks/ww1/check-bridge-sites.py` to
regenerate `build_limit_refs.inc`, `build_command_refs.inc` and
`bridge_site_refs.inc` respectively. All factions reach the B menu.
Build command cases 6–8 check G through two preview frames for factions
1–3 with prepared upgrades. For the two unmodified faction 2 routes,
run `python3 -I checks/ww1/check-level15-builder.py` and
`python3 -I checks/ww1/check-level15-vehicle.py` to regenerate
`level15_builder.inc` and `level15_vehicle.inc`. Building T first leaves
750 and blocks G. Building C first lets workers gather, then T and G
succeed. See “Level 15 vehicle preview after earning the construction
costs” in `docs/ww1/memory-map.md` for the inputs. Run
`python3 -I checks/ww1/check-level15-sailing.py` to regenerate
`level15_sailing.inc`. Immediate placement at (79,74) stalls at 132 HP.
Waiting 100 timers before panning lets 304 finish and board 311.
See “Level 15 shoreline placement and sailing” for both routes.
Continue from timer 6350 at (81,70) for vehicle orders. Vehicle +32
remains zero throughout these runs. For Level 10, run
`python3 -I checks/ww1/check-level10-builder.py` to regenerate
`level10_builder.inc`. G fails before and after builder 197 completes
C. This test stops at timer 3052 before the separate condition 6 control.
Run `python3 -I checks/ww1/check-level10-siege.py` for the eight inputs
that earn 2,800 at +52. Four subsequent unit deaths leave 1,800.
All 952 checks and 140 SDL readbacks passed. Full regression passed.
See “Level 10 group attack on house 31” and “Level 10 builder 197
and player 5 construction requests” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-level10-orders.py` to regenerate
`level10_order_refs.inc`. The response and retreat cases cover the
first stop at 11,130 and a prepared control. The other two runs
earn and spend research funds. H after 14,152 yields bit 12.
H after 14,157 yields bit 3, enabling G and the vessel that takes
197 aboard at 17,001. All 2,674 checks and 398 SDL readbacks passed.
Full regression passed. See “Level 10 worker response and retreat”
and “Level 10 research purchase and boarding” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-build-release.py` to regenerate
`build_release_refs.inc`. The level 1 B, D and N replays follow orders
73, 79 and 80 through creation and drawing. All four bridge
directions, dry and occupied sites, and cancellation before or
after payment are covered. Variants 10–13 use controlled activation
with empty routes and occupied centers. Variants 14–23 cover player
orders on open ground and all four minimap corners. Variants 24–28
cover Shift selection, cancellation and orders on an occupied cell.
Run `python3 -I checks/ww1/check-bridge-obstacles.py` to regenerate
`bridge_obstacle_refs.inc` for the worker's site check. See “Long
routes, Shift selection and occupied destinations” and “Worker bridge
obstruction matrix” in `docs/ww1/memory-map.md`. Variants 29–31
hold Space over a worker, an overlapping tile and an excluded house.
Run `python3 -I checks/ww1/check-order-targets.py` to regenerate
`order_target_refs.inc`. See “Mode 1 target priority and Space” in
`docs/ww1/memory-map.md`. Run `python3 -I checks/ww1/check-unit-click.py`
to regenerate `unit_click_refs.inc` for single-unit A orders, implicit
orders and house range checks with and without Space. See “Single
unit orders on an occupied cell” and “House endpoints in a unit
order” in the same document. Run `python3 -I checks/ww1/check-group-click.py`
to regenerate `group_click_refs.inc` for group A orders, formation
offsets, mixed eligibility and endpoint reservations.
`python3 -I checks/ww1/check-house-click.py` regenerates `house_click_refs.inc`
for level 9 actor 117 and foreign house 169 through two HP changes
and the return to idle. See “Level 9 pursuit of a standing house”
in `docs/ww1/memory-map.md` for the camera and visibility setup.
Run `python3 -I checks/ww1/check-gather-click.py` to regenerate
`gather_click_refs.inc` for level 1 adjacent tree and cliff clicks
through two pickups and the return to idle without a base.
Run `python3 -I checks/ww1/check-delivery-goal.py` to regenerate
`delivery_goal_refs.inc` for prepared state 9 arrivals with one
missing coordinate, including the local warning and foreign panel.
Run `python3 -I checks/ww1/check-house-construction.py` to regenerate
`house_construction_refs.inc` for the two prepared level 64 decisions
and worker 60’s construction and exit through timer 8402.
Run `python3 -I checks/ww1/check-worker-retry.py` for four prepared
construction requests at the start of Level 64. All 36 focused
checks passed. Full regression passed. See “Level 64 construction
worker retry” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-vehicle-order-load.py` to compare
the vehicle order field in all installed maps and a full-width
control. Regenerate the prepared level 22 replays with
`python3 -I checks/ww1/check-vehicle-order.py` and
`python3 -I checks/ww1/check-vehicle-idle-order.py`.
Use `python3 -I checks/ww1/check-vehicle-order.py --shared` for the
69 additional unit states in case 60. All 1,035 comparisons and
1,311 SDL readbacks passed. Full regression passed. See “Vehicle
order 11 with shared unit states” in `docs/ww1/memory-map.md`.
Regenerate `source/ww1/core/level64_orders.inc` with
`python3 -I checks/ww1/check-vehicle-order-writes.py`. In 50,000 timers
on level 64 the only observed vehicle order write was 5 at timer
21,591. Regenerate `source/ww1/core/order17_refs.inc` with
`python3 -I checks/ww1/check-order17.py`. Twelve prepared worker 31 cases
cover all six house types and full inventory through timer 898.
Run `python3 -I checks/ww1/check-site-results.py` for the site sweep and
`python3 -I checks/ww1/check-base-dispatch.py` to regenerate
`source/ww1/core/base_dispatch.inc` for task 0 and its area records.
Regenerate `source/ww1/core/player_reveal.inc` with
`python3 -I checks/ww1/check-player-reveal.py`. Level 7 unit 9 now
reveals neutral 212 by ground click from a prepared starting cell
in the replay. Regenerate `source/ww1/core/minimap_travel.inc` with
`python3 -I checks/ww1/check-minimap-travel.py` for the reveal from the
original level 7 spawn, including right-click and drag on the minimap.
Run `python3 -I checks/ww1/check-level64-travel.py` to regenerate
`source/ww1/core/level64_travel.inc` for the direct route. Add `--waypoint`
for `source/ww1/core/level64_reveal.inc`. Sending unit 75 through (62,98)
reveals 266 and 253..258 from the original level 64 spawn.
Regenerate `source/ww1/core/stop_command.inc` with
`python3 -I checks/ww1/check-stop-command.py` for S during movement on
level 7. See “Stop during movement on level 7” in `docs/ww1/memory-map.md`.
Use `python3 -I checks/ww1/check-gather-click.py --stop` to regenerate
`gather_stop_refs.inc` and `python3 -I checks/ww1/check-action-cleanup.py`
for `action_cleanup.inc`. Regenerate `stop_construction.inc` with
`python3 -I checks/ww1/check-stop-construction.py` for the six house and
three vehicle refunds, early stops and retained sites. The K replay
follows event 16 through expiry. See “Stop during construction on
level 1” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-vehicle-training.py` for
`vehicle_training.inc` and `python3 -I checks/ww1/check-training-completion.py`
for `training_completion.inc`. See “Shared training states and event 12”
in `docs/ww1/memory-map.md`. Run `python3 -I checks/ww1/trace-vehicle-spells.py`
to reproduce Thing 2 creating Thing 89 on timer 224 in level 22.
Regenerate `vehicle_spells.inc` with `python3 -I checks/ww1/check-vehicle-spells.py`.
The 309 stationary comparisons cover states 50..69 at timers 218..232
and state 59 through timer 5041.
Run `python3 -I checks/ww1/trace-spell-range.py` to confirm the 13 early
returns. Run `python3 -I checks/ww1/check-walking-spells.py` for
`walking_spells.inc`. Run `python3 -I checks/ww1/check-in-range-spells.py`
for `in_range_spells.inc`. Of 225 comparisons, 165 cover target ID zero
at (94,140) in states 53..57, 61..64, 66 and 68. See “Level 22
in-range spells with target ID zero” in `docs/ww1/memory-map.md`.
The other 60 cover state 52 redirecting three and four units.
See “Level 22 scatter targets” for event order and movement.
Event 21 expires at 1184. The replay follows movement through 1192.
Run `python3 -I checks/ww1/check-terrain-spell.py` for `terrain_spell.inc`.
The 30 state 61 samples cover prepared terrain and a caster moved
within range of existing terrain. They now check the camera words
saved by the redraw. All passed, including 484 SDL readbacks.
Full regression passed. See “Level 22 terrain changes in state
61” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-spell-success.py` for `spell_success.inc`.
The 78 comparisons set mana to 100, follow state 63 through timer
321 and check three state 64 ownership cases. See “Level 22
successful casts of states 63 and 64” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-live-spells.py` for `live_spells.inc`.
The 276 samples cover Thing 84, replacement by state 60, and
both accelerated and full-duration expiry. See “Level 22
full-duration spell expiry” in `docs/ww1/memory-map.md`. Run `python3 -I checks/ww1/check-spell-response.py`
for `spell_response.inc`. Cases 1266 and 1366 check the caster's
frame when the target is dying on timer 224. See “Level 22 healing
a dying unit” in `docs/ww1/memory-map.md`. The two AI owners in cases
1251 and 1351 reach the shared vehicle route on timer 230.
`python3 -I checks/ww1/trace-live-spell-ai.py`
checks the score inputs and route arguments. See “Level 22 state
51 AI response and vehicle pursuit” in `docs/ww1/memory-map.md`.
Run `python3 -I checks/ww1/check-spell-timers.py` for `spell_timers.inc`.
The 189 samples cover state 56 removal at 304 and both forms of
event 19 through timer 320. See “Level 22 effect removal and event
19” in `docs/ww1/memory-map.md`. Run `python3 -I checks/ww1/check-heal-command.py`
for `heal_command.inc`. The 265 level 7 samples exercise T through
state 95 and payment at timers 20, 36 and 52. The probe prepares
occupancy before T. Run `python3 -I checks/ww1/check-race3-abilities.py`
for `race3_abilities.inc`. Ten level 22 cases prepare unit 84 for
the state 51 response before timer 224, including three with initially
clear ability flags. Run
`python3 -I checks/ww1/check-training-event.py` for `training_event.inc`
and `python3 -I checks/ww1/check-training-categories.py` for
`training_categories.inc`. These cover event 14 completion and all
four special state 25 delay rows. Run
`python3 -I checks/ww1/check-heal-travel.py` for `heal_travel.inc`.
Both level 7 routes start at spawn with only the injury prepared.
Thing 9 stops outside and Thing 21 enters and heals. Run
`python3 -I checks/ww1/check-house-delivery.py` for `house_delivery.inc`.
These cases prepare Thing 9 near house 1, change its inventory and
set the house HP or class to zero. They cover movement to the
center, command 9, both delivery slots and the return trip.
For 4.3 use `python3 -I checks/ww1/check-campaign-timers.py` to regenerate
`campaign_timer_refs.inc`. The `--quick` option generates only the
default checkpoints and `--level N` selects one mission. The standard
suite samples 39 campaign starts through timer 1,000 and the first
result on Level 8. All 2,198 comparisons and 470 SDL readbacks passed.
The extended core run with `WW1_LONG_TIMERS=1` passed 7,252 comparisons
at 1,036 checkpoints, including the default samples. See “Campaign
timers across 39 missions” in `docs/ww1/memory-map.md`.

For 3.3, 3.5 and 5.3, run `python3 -I checks/ww1/check-campaign-spells.py`
for `campaign_spell_refs.inc`. Add `--trace-pending` to check the
Level 14 branch on timers 47, 59 and 65. All 1,695 comparisons
and 375 SDL readbacks passed. Full regression passed. See “Campaign
spell targets, draw order and pending movement” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-spell-replacement.py` for
`spell_replacement.inc`. State 53 replaces effects before scheduling
event 22. Case 4753 extends the range and shortens the countdown.
Run `python3 -I checks/ww1/check-vehicle-target.py` for
`vehicle_target_refs.inc`. Cases 9..11 seed effect 1 during level 64
pursuit and isolate the vehicle destruction call in case 11.
For 5.3, run `python3 -I checks/ww1/check-level22-campaign.py --vehicle`
to repeat the F4 victory, roster save and Load, then earn both
research upgrades in Level 23. All 1,375 comparisons and 352 SDL
readbacks passed. Full regression passed. See “Level 23 vehicle
construction after the Level 22 victory” in `docs/ww1/memory-map.md`.
For the vehicle watch add `--trace-orders` to that command and to
`checks/ww1/check-level75-travel.py`. Neither trace contained order 11.
The Level 15 and 64 traces also passed. Full regression passed.
See “Vehicle order store trace” in `docs/ww1/memory-map.md`. Level 75
slot 5 produces command 101 on row 101 both in the prepared case
and with player orders.

Add `--tier5 original` to the result display probe to check
through timer 8106. The `tag` and `zero` variants trace the stack
slot shared by the minimap and the neutral AI. A separate diagnostic
matched 30000 timers. Other tier 5 callers remain open.

The level 4 mode 5 replay checks worker 440 through timer 2500,
then the house cache and displayed pixels on timers 3891–3895.
The 50000-timer mode 4 trace enters gameplay directly. A separate
mode 5 diagnostic matched the timer, RNG and both player 3 request
words through 50000. For menu F9 and in-game Ctrl+S, run
`python3 -I checks/ww1/check-screen-capture.py`.

Run `python3 -I checks/ww1/check-level4-ai.py` for the original replay.
Run `python3 -I checks/ww1/check-cliff-search.py` for the controlled
cliff search, delivery and research through 1210 and the visible
harvest at 172 and 173. See `docs/ww1/memory-map.md` for the observed
calls and branches. All 85,114 headless checks passed.
Use `python3 -I checks/ww1/check-stream-start.py --pcm` for the original
17 PCM captures and completion replay. The dummy-device verifier
waits for playback to advance before its first refill check. See
“Dummy-device startup” in `docs/ww1/memory-map.md` for the delayed
callback reproduction.

For trigger slot 1 firing on timers 1, 102 and
203, run `python3 -I checks/ww1/check-trigger-dispatch.py`.

Level 1 deferred action 2
now matches the 20 HP ground order with an empty selection and with
thing 1 restored. Replay `python3 -I checks/ww1/check-live-loop.py --blocked health`
and repeat with `--blocked selected` to check the original frames.
The level 1 `--blocked perimeter` and `--blocked exit` replays
now cover both outcomes of action 8, including removal of thing
102 and the final speed write to unit 37.

Run `python3 -I checks/ww1/check-live-loop.py --blocked fixed` and repeat
with `--blocked surviving` for the frame 44 obstacle impact through
frame 46. Use `--blocked removed` for restoration before impact.
See “Fixed obstacle and displaced order” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-visibility-reference.py` for isolated
route failures, shortened routes and allocation lifetimes. Run
`python3 -I checks/ww1/check-live-loop.py --blocked enclosed` and repeat
with `sealed`, `limit` and `moving` for level 1 frames 40–42.
See “Blocked pursuit and fallback” in `docs/ww1/memory-map.md`.

Run `python3 -I checks/ww1/check-live-loop.py --blocked successive`
for the level 1 two-obstacle merge. The visibility probe also
checks both merged chains, installed waypoints and cleanup.
Run `python3 -I checks/ww1/check-live-loop.py --blocked direct` and
repeat with `--blocked detour` for unit 218's blocked step and
surviving waypoint on frames 154–155.
Run `python3 -I checks/ww1/check-live-loop.py --pursuit-radius 11` and
repeat with 12 to compare cancellation and continued pursuit at
the limit. Use `--queued-turn` for the moving unit's random turn
and replacement waypoint on frames 41–42.
Run `python3 -I checks/ww1/check-live-loop.py --contact` to check unit 682’s
timer and flags through frame 662. Run `python3 -I checks/ww1/check-live-loop.py --retry`
for unit 105’s waypoint replacement and the events after unit 6 dies.
Run `python3 -I checks/ww1/check-live-loop.py --search`
to check blocked destinations, waiting units and the frame 420 balance.
Run `python3 -I checks/ww1/check-live-loop.py --poll` for the first
objective poll, held sprite, removal and overlays. Use `--drop`
for the dying pursuer, frame 285 hit rolls and item placement,
the queued sprite and the frame 349 group order.
The suite compares fresh objectives across all 40 campaign missions and checks selected
thresholds against `python3 -I checks/ww1/check-objectives.py`.
The Level 7 check covers subtype 54 at (131,123), removal of the
original occupant and the first two waypoints. Level 28 matches
25 nested viewport samples at 80 ms per pump through tick 185.
Level 1 matches WW.EXE with visible and hidden units on all four
edges at timer 160. Direct leader removal reaches defeat on all 40
campaign records. Two Level 1 damage replays and ten special casualty
removals match WW.EXE. Ten prepared lethal hits on those special units
also match through the timer following removal. The Level 66 opening
and casualty replay both match the rendered minimap visibility reads
at `0x45d54d`. Run `python3 -I checks/ww1/check-campaign-results.py` to compare
all 40 prepared campaign victories with WW.EXE through the first
statistics page. All 40 SDL mission entry replays passed. Run
`python3 -I checks/ww1/check-partial-objectives.py` to refresh
`partial_objective_refs.inc`. All 39 additional partial objectives
passed 312 comparisons and 234 SDL readbacks at timers 160 and 161.
Full regression passed. The separate Level 73 boundary check
shows that passability-checked movement rejects every winning
position. This leaves actual playthrough completion unverified.
Run `python3 -I checks/ww1/check-live-loop.py --detour` to check both
candidate chains, final costs and installed waypoints for unit 218
on frame 153. Earlier real-time
launches reached `0x433219` with mouse skip and the queue branch
`0x4442d0` with the full movie. Those timings need separate replays.
Run `python3 -I checks/ww1/check-live-loop.py --blocked fast` and repeat
with `--blocked slow` for the 24- and 28-frame movement comparisons
in TASKS 3.2. The house and detour replays above use Level 1.
Windows reference capture remains deferred (TASKS 0.5).

1. Owner: decide the items under "Owner decisions" in `TASKS.md`
   (git first).
2. Regenerate the listing: `python3 -I scripts/ww1/disasm.py`
   (`checks/ww1/WW.disasm.txt`, `checks/ww1/WW.xrefs.txt`).
3. Start with `docs/ww1/handoff.md` (2026-12-12). TASKS 2.1k6 (`0x46060c`, outline in
   `docs/ww1/ai-start-46060c.md`) is done, parts 1–7 (`core/heap`, `core/lists`, `core/script`,
   `core/script_frame`, `core/script_cases`; `checks/ww1/check-lists.py`, `check-scan.py`,
   `check-groups.py`, `check-triggers.py`, `check-script-start.py`, `check-script-cases.py`).
   All 40 case bodies (ids 1–28, 52, 55, 56, 59, 61, 63, 64, 66, 70, 72, 73, 75) match fresh
   captures in `checks/ww1/check-script-cases.py` and run through `--verify-diff`. Regenerate the
   headless references with `python3 -I checks/ww1/check-script-cases.py --grid`;
   `python3 -I checks/ww1/check-script-cases.py --mutate` must fail every case.
   Run the trigger mutation suite with `python3 -I checks/ww1/mutants/muttrig.py trigmuts.txt`.
   All 12 baselines match and all 15 mutations are detected, including skipped argument-chain
   cleanup. The headless suite also runs a two-trigger fixture captured with
   `python3 -I checks/ww1/check-triggers.py --grid`.
   2.1k7 is done too: the closing notice `0x413eb8`, the frame measurement `0x411954` and
   the mission-start call `0x41fc8d`–`0x41fca9` are `core/notice.{hpp,cpp}`
   (`ww1::show_notice`, `notice_frame_size`, `start_closing_notice`); the screen routines
   `0x413c40`/`0x413ab4`/`0x413e30` go through `NoticeScreen` and are reported unported
   without one. `checks/ww1/check-notice.py`: 27/27 equal, `--mutate` detects 20 of 20, and the 27
   cases run in `--verify-diff` (regenerate with `python3 -I checks/ww1/check-notice.py --grid`).
   Run `python3 -I checks/ww1/check-panel-hints.py` to compare 24 level 1
   status-strip frames and six panel hit maps against WW.EXE. Refresh
   with `--generate source/ww1/core/panel_hint_refs.inc`. The maps use
   prepared selections. Check command clicks separately from hover.
   For TASKS 5.2 run `python3 -I checks/ww1/check-notice-step.py` to check the
   animation trace. Add `--mutate` to suppress reversal or
   `--generate source/ww1/core/notice_step_refs.inc` to refresh the 19 cases.
   Run `python3 -I checks/ww1/check-notice-timer.py` for the eight timer traces
   at 0x410b5d. Regenerate with `--generate source/ww1/core/notice_timer_refs.inc`.
   `python3 -I checks/ww1/check-notice-layers.py` checks draw and erase on
   existing surfaces. Add `--generate source/ww1/core/notice_layer_refs.inc`
   to refresh the eight cases. Run `python3 -I checks/ww1/check-notice-surfaces.py`
   for surface replacement at 0x413ab4. Add
   `--generate source/ww1/core/notice_surface_refs.inc` to refresh the ten cases.
   Run `python3 -I checks/ww1/check-notice-sequence.py` for ten consecutive
   checkpoints across two flips. Regenerate with
   `--generate source/ww1/core/notice_sequence_refs.inc`. The sequence uses
   `FrameCache` with RES.001 and models the display flip in the test.
   Run `python3 -I checks/ww1/check-frame-cache.py` for lookup and teardown.
   Add `--generate source/ww1/core/frame_cache_refs.inc` for the eleven cases.
   Run `python3 -I checks/ww1/check-timer-dispatch.py` for 14 timer and
   stream cases. Regenerate with `--generate source/ww1/core/timer_dispatch_refs.inc`.
   The notice sequence now enters 0x410b00 for each timer event.
   Run `python3 -I checks/ww1/check-stream-start.py` for the 27 stream,
   mission and leader music cases. Add `--generate source/ww1/core/stream_start_refs.inc`
   to refresh them. Run `python3 -I checks/ww1/check-music-dispatch.py` for
   MIDI selection and notification handling. Add
   `--generate source/ww1/core/music_dispatch_refs.inc` to refresh the 21 cases.
   Run `python3 -I checks/ww1/check-stream-start.py --pcm` to compare the
   original audio writes for all 17 tracks and a shortened replay.
   Add `--generate source/ww1/sdl3/music_pcm_refs.inc` to regenerate. The
   headless SDL test plays through the first ring wrap for each track.
   Run `python3 -I checks/ww1/check-midi-duration.py` for independent track
   lengths. Add `--generate source/ww1/sdl3/midi_duration_refs.inc` to refresh
   them. The dummy SDL run checks all slots and loops the final song.
   Check later mission transitions, live display and cache cleanup on reset.
   The 2.1 core startup differential matches 8/8 representative runs and 42/42 in the
   full campaign and network sweep. Run
   `python3 -I checks/ww1/check-startup-full.py` to compare the `0x41f64c` path from the
   raw level file, including players, AI blocks, entities, decoded heap lists and RNG.
   `--races` selects all 40 campaign missions and the two network maps.
   `--mutate` must detect the omitted scenario script on the six campaign fixtures.
   The in-binary suite runs the LEVELS.DAT 11 startup fixture through the existing core
   driver. Regenerate its references with `python3 -I checks/ww1/check-startup-full.py --grid`.
   The normal in-game SDL entry path and rendered mission frame are still open.
   The network comparison ends at handshake `0x48977c` (6.5).
   Done: 2.1k5 (AI blocks): 2.1k5a predicates (`checks/ww1/check-ai-predicates.py`), 2.1k5b site search
   (`checks/ww1/check-ai-site.py`), 2.1k5c group pick and reachable house
   (`checks/ww1/check-region-link.py`, `check-walk-cost.py`, `check-ai-house.py`),
   2.1k5d evaluator (`checks/ww1/check-ai-evaluate.py`), 2.1k5e thing creation
   (`checks/ww1/check-create-thing.py`), 2.1k5f AI block setup `0x457920`
   (`checks/ww1/check-ai-setup.py`), network `0x41f4e8` and `0x41fbf1`–`0x41fc83`
   (`checks/ww1/check-network-players.py`, `check-network-ai.py`), and `0x4578bc`/`0x4270d0`/`0x47ad88`
   (`checks/ww1/check-ai-reset.py`).
   The evaluator checks detect 57 of 76 mutations in the full run and one more in a targeted
   action-11 fixture.
   The handoff documents how to rerun the outstanding mutations from this checkout.
4. Run `python3 -I checks/ww1/check-screen-dispatch.py` for the screen switch
   and main-menu hit tests. Run `python3 -I checks/ww1/check-application.py`
   and `python3 -I checks/ww1/check-dialogs.py` for window registration and
   setup resources. The Windows shell remains unverified (0.5).
5. TASKS 3.1 has an original reference for the coarse visibility and spell tables.
   Run `python3 -I checks/ww1/check-visibility-reference.py` for the table operations,
   sight-row terrain writes and minimap comparisons, reveal-all boundary, populated
   cache eviction and the live-list sight dispatcher after steps from a prepared
   waypoint. For TASKS 3.2 the probe builds an open straight route in the original
   and steps it through arrival, route cleanup and idle. It also checks the
   two-waypoint detour the queue consumer installs around a blocked cell and
   follows it through arrival and idle. The competing-request fixture checks
   queue order, priority aging, and a goal update while the request waits.
   The scheduled fixture sends a ground click through the original window
   procedure, then checks the route, occupancy and sight over 32 timer ticks
   with display calls stubbed. Use
   `python3 -I checks/ww1/check-visibility-reference.py --minimap-grid` to
   regenerate the two minimap renderer references used by `--verify-diff`.
   Run `python3 -I checks/ww1/check-terrain-reveal.py` to compare original terrain
   pixels before reveal and after both clipped and full redraws, including
   campaign levels 1 and 11 with the installed tiles.
   Run `python3 -I checks/ww1/check-loaded-move.py` for 36 original timer frames
   after campaign startup and a ground click in level 1. The probe redraws
   terrain and queued sprites with installed assets at frames 26–28.
   It checks the matching terrain and changing foreground, and compares the
   original's incremental minimap to its full redraw at frames 27 and 28.
   The same check captures all 36 consecutive frames at Flip and compares
   the entity, player, AI and event tables, unit routes and script lists
   against the display-stubbed replay. Six new minimap pixels reach the HUD on frame 28.
   The camera outline covers the seventh. Use
   `python3 -I checks/ww1/check-loaded-move.py --presentation-grid`
   to regenerate the frame checksums.
   Use `python3 -I checks/ww1/check-loaded-move.py --minimap-grid` to regenerate
   the loaded-mission minimap references for `--verify-diff`.
   See the 3.2 replays above for the movement differential and 5.3
   in `TASKS.md` for command selection and dispatch.
6. Run `python3 -I checks/ww1/check-trigger-dispatch.py` for TASKS 4.1. It checks
   the level 1 trigger calls during the ground-click replay and drives the
   loaded half-health triggers for thing 102 through the campaign timer.
   It also runs level 4 without a ground command and checks the recurring
   immediate action on ticks 1, 102 and 203. Run
   `python3 -I checks/ww1/check-structure-trigger.py` for Level 15
   structure damage and target selection. All 24 focused checks
   passed. Run `python3 -I checks/ww1/check-immediate-move.py` for
   the 20 repeated and one-shot move checks and
   `python3 -I checks/ww1/check-deferred-orders.py` for 65 checks of
   unit orders, including Level 7's command word and Level 13's
   reinforcements. All 17 order replays passed through the dummy SDL
   launcher. Together these tests cover the campaign condition and
   action types used by `source/ww1/core/script_cases.cpp`. Several cases
   use prepared positions or health. Full regression passed.
   See “Level 15 structure damage
   trigger”, “Immediate scripted movement on Levels 17 and 28” and
   “Deferred campaign orders” in `docs/ww1/memory-map.md`.
7. Run `python3 -I checks/ww1/check-objectives.py` for TASKS 4.2. It checks all
   40 objective records fresh and in prepared partial, leader-loss and victory
   states. Level 11 checks delivery at and above three losses with prepared
   counters. It also checks level 1 and 7 result acknowledgements and runs
   level 28's nested sequence using supplied clock ticks. For Level 73, passability-checked
   movement rejects all 25 winning positions. These comparisons do
   not establish whether the level can be completed in play.
8. Run `python3 -I checks/ww1/check-ai-ticks.py` for TASKS 4.3. It checks 448
   original level 1 timer ticks, level 4's AI profile 3, the periodic
   world updates, and the first seven level 1 AI routes. It follows thing 8
   through arrival and route cleanup and checks level 4's first AI house
   through its cost, occupancy, and list insertion. Other decisions and
   original-to-port runtime parity remain open.
9. Run `python3 -I checks/ww1/check-cursor.py` for TASKS 5.1. It checks mouse
   scaling and native cursor suppression, sprite and map-cell hit tests,
   and the cursor selected after two original timer frames in campaign
   views. Level 4 checks both banks and owner filtering over five frames
   at the house edge and interior. Three prepared hits isolate roof cover.
   Run `python3 -I checks/ww1/check-panel-hints.py` for the two level 1
   mode 2 frames and five selection-list cases. For TASKS 5.2 run
   `python3 -I checks/ww1/check-command-overlay.py` for the 20 prepared
   frames, 285 prices, live rows, the leader click through M, A and Z,
   box selection, consecutive ground clicks, ordinary and Control-click
   movement through step 120, control groups, the event gauge and the
   15-step level 22 construction preview through right-click cancel.
   The same probe compares three left-click outcomes with the port.
   It also repeats ground clicks and construction placement with
   prepared unit orders to check command 145 on release. See “Verified
   local order cancellation on release” in `docs/ww1/memory-map.md`.
   It follows the fogged site through foundation placement and the
   visible site through 750 HP and worker reset at tick 2357.
   It also checks six changes at arrival, timed messages, the V
   version shortcut and Control-function keys on a prepared roster.
   See “Construction confirmation” and “Timed messages and function
   keys” in `docs/ww1/memory-map.md`. Refresh with
   `--generate source/ww1/core/command_overlay_refs.inc`.
10. The extended core run exercised all 25 root commands in `0x44ec8c`,
    17 construction shortcuts and five other menus. The trace covers
    95 combinations of handler and command bit across player actions
    and prepared states. See “Command menu coverage across four
    factions” in `docs/ww1/memory-map.md`.
    Full regression passed. Run `python3 -I checks/ww1/check-input.py` for
    TASKS 5.3. It checks click and Shift selection, drag release,
    selection-box pixels, Shift+digit group assignment, digit recall,
    and Backspace selection in level 1.
    It also covers the B and I build hotkeys, placement outline, and
    right-click cancel in level 22. See `--help` for mutation options.
    The command overlay check also covers three prepared item stacks
    and nineteen trap cases covering foundations, tile orders,
    vehicle construction and prepared vehicle routes. Forty-three more cases
    cover blocked steps, two-waypoint routes, encounters between
    vehicles, queued detours, blocked destinations, failed searches,
    fallback points, order 11 with unit slot state 2, subtype 2
    relocation and local command 101. See “Objects under a new
    foundation” through “Local vehicle command 101” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-vehicle-release.py` to regenerate
    `vehicle_release_refs.inc`. Level 4 compares passenger 455 before
    and after vehicle 467 is destroyed at timers 43 and 104.
    See “Level 4 release of passenger 455” in `docs/ww1/memory-map.md`.
    Cases 2–8 compare recursive placement, removal after failed
    placement, the owner-indexed state test and the blocked step of
    unit 454. See “Level 4 blocked vehicle exits” in `docs/ww1/memory-map.md`.
    Level 4 also verifies the house exits of workers 444 and 447,
    including both old-cell fallback links and stationary worker
    frames. See “Level 4 exhausted house exits” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-vehicle-order.py` to regenerate
    `vehicle_order_refs.inc` for 17 variants of case 60. The `--shared`
    option generates `vehicle_shared_refs.inc` for another 69. With
    the base, training and spell cases these cover states 0–114.
    Run `python3 -I checks/ww1/check-vehicle-removal.py` to regenerate
    `vehicle_removal_refs.inc`. Cases 1–6 cover a
    vehicle at the relocation site, direct removal and local sight
    at the interior and map boundaries. Cases 7–12 cover buildings,
    foundations and units at the relocation site. See “Relocation
    onto buildings and units” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-vehicle-building.py` to regenerate
    `vehicle_building_refs.inc`. Both routes to type 20 stop at
    (89,149) on timer 250. Types 6, 18, 19 and 21 stop at (89,150)
    on timer 249. See “Vehicle routes to different entrance offsets”
    in `docs/ww1/memory-map.md`.
    See “Vehicle order writes” in `docs/ww1/memory-map.md` for the known
    assignments of 0 and 5. The installed maps omit vehicle +32.
    The four traces leave the source of order 11 unknown. The Level 10
    research and boarding replay above covers the funding check.
    Run `python3 -I checks/ww1/check-menu-groups.py` to regenerate
    `menu_group_refs.inc` for digits and Backspace while the level 22
    construction menu is open. Run `python3 -I checks/ww1/check-carrier-camera.py`
    to regenerate `carrier_camera_refs.inc` for level 1 group recall
    with prepared passengers. See “Control groups and viewport selection”
    in `docs/ww1/memory-map.md`.
    Level 22 compares S, O and R plus prepared K, G, U and P through
    release. S and R continue through six tiles and P through two.
    Three prepared G cases cover shoreline approaches, one through
    vehicle creation and tick 200. Level 23 covers the fourth approach
    and four off-screen neutral entities through tick 8. See “Level 23
    southward G route and neutral movement” and “Level 22 successive
    tile extensions” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-mixed-tiles.py` to regenerate
    `source/ww1/core/mixed_tile_refs.inc`. Sixteen Level 22 cases check
    S and O matching their own subtype, R and P connecting across
    subtypes, and blocked or stacked extensions. With subtype 3 or 4
    to the north, S and O stack while R and P stop before payment. Run
    `python3 -I checks/ww1/check-command-overlay.py --neutral` to regenerate
    `source/ww1/core/neutral_refs.inc` on stdout. The level 23 check covers
    neutral 239 in fog and in view, both blend directions and two
    prepared event 8 expirations through tick 15. Run
    `python3 -I checks/ww1/check-neutral-events.py --level 23` for 1760
    ticks with the original queue and fog. The generated output is
    `source/ww1/core/neutral_events_23.inc`. Use `--level 7` for the mixed
    subtype replay and eight additional frames of thing 212 in
    `source/ww1/core/neutral_events_7.inc`. Run
    `python3 -I checks/ww1/check-neutral-scan.py` for `source/ww1/core/neutral_scan.inc`
    and the three hits on tick 193. Run
    `python3 -I checks/ww1/check-level64.py` for `source/ww1/core/level64_refs.inc`.
    It covers 590 natural timers and four prepared views of stationary
    kind 8 subtypes 0 and 1. Add `--natural` for `level64_natural.inc`
    through timer 12480 including site reassignment at 799,
    research at 1547, order 7 at 3185, worker 245's delivery
    retry at 5920 and worker 110's partial load at 6550.
    Run `python3 -I checks/ww1/check-abilities.py`
    for the 32 prepared masks in `source/ww1/core/ability_refs.inc`.
    Run `python3 -I checks/ww1/check-ability-rows.py` to regenerate
    `source/ww1/core/ability_row_refs.inc`. See “Level 1 ability rows
    and right-click selection” in `docs/ww1/memory-map.md`. Run
    `python3 -I checks/ww1/check-ability-purchases.py` to regenerate
    `source/ww1/core/ability_purchase_refs.inc`. See “Level 1 ability
    purchases and order 41” for prices and timing. Add `--loss` to
    regenerate `ability_loss_refs.inc` for cases 24–30. Removing
    house 49 before timer 773 prevents the grant. Removing it before
    774 leaves the ability learned. Run
    `python3 -I checks/ww1/check-race0-abilities.py` to regenerate
    `source/ww1/core/race0_abilities.inc` for the Level 22 state 51
    response. Run `python3 -I checks/ww1/check-race12-abilities.py`
    for `source/ww1/core/race12_abilities.inc`. See “Level 22 race 1
    and 2 spell responses to units” for the two conversion outcomes.
    Run `python3 -I checks/ww1/check-house-spell.py` to regenerate
    `source/ww1/core/house_spell_refs.inc` for seven prepared Level 1
    command 56 cases. See “Level 1 race 1 command 56 against houses”
    for the search and range boundary. Run
    `python3 -I checks/ww1/check-drop-unload.py > source/ww1/core/drop_unload_refs.inc`
    for bits 4 and 5. See “Level 1 drop and unload commands” in
    `docs/ww1/memory-map.md`. Run
    `python3 -I checks/ww1/check-formation-key.py > source/ww1/core/formation_key_refs.inc`
    for G. See “Level 1 G formation order” for the two selection
    passes. Run
    `python3 -I checks/ww1/check-ability-rows.py --spells > source/ww1/core/spell_row_refs.inc`
    for C. See “Level 1 C spell rows” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-spell-keys.py > source/ww1/core/spell_key_refs.inc`
    for the twenty shortcuts. See “Level 1 spell shortcuts and casting”
    for mana thresholds, targeting and immediate orders. Run
    `python3 -I checks/ww1/check-leader-keys.py > source/ww1/core/leader_key_refs.inc`
    for O and Y. See “Level 1 leader commands O and Y” for the
    480-tick expiry and music switch. Run
    `python3 -I checks/ww1/check-gather-click.py --work > source/ww1/core/gather_work_refs.inc`
    for W. Run
    `python3 -I checks/ww1/check-repair.py > source/ww1/core/repair_refs.inc`
    for R, including ownership changes at timer 25 in cases 14–15.
    See “Level 1 R house ownership transfer” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-withdraw.py > source/ww1/core/withdraw_refs.inc`
    for T and N. See “Level 1 root T withdrawals” and “Level 1 root N
    deliveries” for group balances and missing bases.
    Run `python3 -I checks/ww1/check-upgrades.py > source/ww1/core/upgrade_refs.inc`
    for I. See “Level 1 root I upgrades” for prices, travel and
    event 13. Run
    `python3 -I checks/ww1/check-transform.py > source/ww1/core/transform_refs.inc`
    for U and `python3 -I checks/ww1/check-transform-stack.py` for the
    prepared tier 254 read. See “Level 1 root U transformations”
    for the loss cases and limits of the stack evidence. Regenerate
    the five root S cases with
    `python3 -I checks/ww1/check-dismiss.py > source/ww1/core/dismiss_refs.inc`.
    Regenerate neutral and local root H hires with
    `python3 -I checks/ww1/check-hire.py > source/ww1/core/hire_refs.inc`.
    Start with the command row open for neutral owners and closed
    for local inn hires. See “Level 1 category 12 hires” for pricing,
    script updates and subtype 66 conversion. Regenerate ordinary
    scheduled recruitment with
    `python3 -I checks/ww1/check-inn-selection.py > source/ww1/core/inn_selection_refs.inc`.
    This prepares the inn and lets the game create its occupant.
    Regenerate the seeded Level 4 special hire and candidate order with
    `python3 -I checks/ww1/check-special-inn.py > source/ww1/core/special_inn_refs.inc`.
    Regenerate the mixed selection root W cases with
    `python3 -I checks/ww1/check-worker-command.py > source/ww1/core/worker_refs.inc`.
    Regenerate root Q keydown with `python3 checks/ww1/check-pause-order.py`.
    Regenerate the Level 1 pause timer, hover, Escape and mouse cases with
    `python3 checks/ww1/check-pause-menu.py > source/ww1/core/pause_menu_refs.inc`.
    Regenerate confirmation hover and cancellation for actions 7,
    15 and 16 with
    `python3 checks/ww1/check-pause-confirm.py > source/ww1/core/pause_confirm_refs.inc`.
    Regenerate the confirmed quit cases with
    `python3 checks/ww1/check-pause-quit.py > source/ww1/core/pause_quit_refs.inc`.
    Regenerate Return to Main Menu with
    `python3 checks/ww1/check-pause-return.py > source/ww1/core/pause_return_refs.inc`.
    Regenerate Restart Scenario with
    `python3 checks/ww1/check-pause-restart.py > source/ww1/core/pause_restart_refs.inc`.
    Regenerate Review Scenario Goal with
    `python3 checks/ww1/check-pause-goal.py > source/ww1/core/pause_goal_refs.inc`.
    Regenerate the sound control list and redraw samples with
    `python3 checks/ww1/check-pause-sound.py > source/ww1/core/pause_sound_refs.inc`.
    Regenerate the controls and both return buttons with
    `python3 checks/ww1/check-pause-sound.py --controls > source/ww1/core/pause_sound_controls.inc`.
    Regenerate occupied-buffer checks with
    `python3 checks/ww1/check-pause-volume.py > source/ww1/core/pause_volume_refs.inc`.
    Regenerate the controlled effects preview cases with
    `python3 checks/ww1/check-pause-preview.py > source/ww1/core/pause_preview_refs.inc`.
    Run `python3 checks/ww1/check-effects-start.py` for the original primary
    format and F1 requests. Regenerate stop order and voice requests with
    `python3 checks/ww1/check-stop-effects.py > source/ww1/core/stop_effects_refs.inc`
    and `python3 checks/ww1/check-voice-requests.py > source/ww1/core/voice_requests.inc`.
    Regenerate the five Level 1 loop timers with
    `python3 checks/ww1/check-loop-effects.py > source/ww1/core/loop_effects_refs.inc`.
    Run `python3 checks/ww1/check-menu.py` and `python3 checks/ww1/check-mission-movie.py`
    for result and briefing movie stops. Regenerate the seven input
    sound cases with
    `python3 checks/ww1/check-input-effects.py > source/ww1/core/input_effects_refs.inc`.
    Regenerate the Level 1 completion, alert and spell cases with
    `python3 checks/ww1/check-mission-effects.py > source/ww1/core/mission_effects_refs.inc`.
    Regenerate Change Game Options and the resumed camera frames with
    `python3 checks/ww1/check-pause-game.py > source/ww1/core/pause_game_refs.inc`
    and `python3 checks/ww1/check-pause-game.py --resume > source/ww1/core/pause_game_resume_refs.inc`.
    Regenerate the four player modes and J targeting checks with
    `python3 checks/ww1/check-root-commands.py > source/ww1/core/root_command_refs.inc`.
    TASKS 5.2 passed the indexed pixel comparisons. Run
    `python3 -I checks/ww1/check-game-entry.py --world` for both mission
    pages with notice drawing enabled and `--panel` for the four
    faction panels. See “Mission display notice comparison” in
    `docs/ww1/memory-map.md`. For 5.6, run `python3 -I checks/ww1/check-menu-load.py`
    and `python3 -I checks/ww1/check-menu-resume.py`. Add `--requests` to
    the second command for two pending routes. Run
    `python3 -I checks/ww1/check-briefing-files.py` for both buttons.
    Use `--briefing` and/or `--from-briefing` with
    `checks/ww1/check-menu-resume.py` to select the file and starting screen.
    For pause to briefing compare `python3 -I checks/ww1/check-save.py
    --campaign --resume --load-briefing` with `source/ww1/core/pause_briefing_refs.inc`.
    Regenerate the pause file and resume checks with
    `python3 checks/ww1/check-pause-files.py > source/ww1/core/pause_file_refs.inc`
    and `python3 checks/ww1/check-save.py --campaign --resume > source/ww1/core/load_game_refs.inc`.
    Run `python3 checks/ww1/check-save.py --campaign --records` for the record
    layout. For the prepared Level 1 fixture only, use
    `python3 checks/ww1/check-save.py --campaign --compare FILE` to compare
    every byte at matching heap addresses. See “Level 1 pause files and
    native stream parity” in `docs/ww1/memory-map.md`.
    See “Level 1 R vehicle repair, original trace” in
    `docs/ww1/memory-map.md` for the first repair at timer 33.
    Run `python3 -I checks/ww1/check-cell-action.py` for the three
    prepared order 44 views in `source/ww1/core/cell_action_refs.inc`.
    Run `python3 -I checks/ww1/check-house-request.py` for seven
    building-count and budget cases in `source/ww1/core/house_request_refs.inc`.
    Use `--routes` with `check-level64.py` for `level64_routes.inc`
    through 15000 and run `python3 -I checks/ww1/check-connected-destination.py`
    for the eleven prepared paths in `connected_destination_refs.inc`.
    Run `python3 -I checks/ww1/check-level64.py --vehicles` to regenerate
    `level64_vehicles.inc` through timer 30000. Unit 125 boards
    vehicle 81 at 21591. It starts exploring at 21592 and takes an
    alternate route at 29250. Run `python3 -I checks/ww1/check-vehicle-target.py`
    for `vehicle_target_refs.inc`. In the prepared case vehicle 81
    targets unit 83, exchanges hits and loses ownership at timer 115.
    Compare through 125 and run the direct event removal check.
    See “Level 64 vehicle pursuit and release” in `docs/ww1/memory-map.md`.
    Cases 2 and 3 cover a moving unit through timer 36 and a stale
    destination with obstructed sight through 16. See “Level 64 pursuit
    of a moving unit” in `docs/ww1/memory-map.md`. Cases 4–8 cover loss of
    connectivity and the range limit through timer 16. See “Level 64
    disconnected pursuit and range limit” for the different target
    writes.
    For allocation failure and the seated flag at tile completion run `python3 -I checks/ww1/check-full-tiles.py`.
    For the default startup speed run `python3 -I checks/ww1/check-tile-release.py`
    to regenerate `tile_release_refs.inc`. All 44 cases compare obstacles
    at preview and payment and the command 87 release. All 792 checks
    and 968 SDL readbacks passed. Full regression passed. See “Level 22
    tile obstacles at preview, release and payment” in `docs/ww1/memory-map.md`.
11. Run `python3 -I checks/ww1/check-menu.py` for TASKS 5.4. It follows the
    original main menu through campaign options to the first briefing
    for every faction, using mouse and keyboard selection. It checks the
    hover frame, screen state, and palette at Flip. It also checks the
    original credits through both natural scrolling and an Escape jump,
    then verifies the return to the main menu. A second visit checks the
    cumulative line count and Enter at the jump boundary. The end-of-mission replay
    checks the result frame and cinematic request for victory, defeat,
    and campaign completion.
12. Run `python3 -I checks/ww1/check-intro.py` for TASKS 5.4 and 6.2. It
    verifies the original intro's file sequence, Video for Windows
    requests, centered frame, skip input, and menu redraw. The startup replay
    starts at message 0x1402, checks the no-sound subtitle fallback,
    and reaches the first menu redraw. With the installed VIDS.CAP it
    checks the first subtitle's pixels and all six cue intervals through
    the opening movie's natural return to the menu.
    Run `python3 -I checks/ww1/check-cinematics.py` for all 61 campaign
    movies through EOF. Add `--mutate` to reproduce an early caption
    cutoff at EA1CH frame 120. Both probes substitute synthetic video.
    Regenerate the observed campaign and WWOPEN caption intervals with
    `python3 -I checks/ww1/check-cinematics.py --generate source/ww1/sdl3/movie_caption_refs.inc`.
    Rebuild and run `--verify-diff` to check per-frame message IDs,
    including LOGOS with no captions. Regenerate the 66 individual
    subtitle pixel and cursor references with
    `python3 -I checks/ww1/check-caption-pixels.py --generate source/ww1/sdl3/caption_pixels.inc`.
    Use `--mutate` to detect a one-row shift against the WWOPEN capture.
    Run `python3 -I checks/ww1/check-movie-frames.py` for 24 full frames
    around caption changes. Add `--generate source/ww1/sdl3/movie_frame_refs.inc`
    to refresh the CRCs. Add `--mutate` to suppress the front-buffer copy
    and fail OB2CH frame 161. These checks use patterned scanlines at
    the codec boundary. Run `python3 -I checks/ww1/check-movie-presentation.py`
    for all 19,610 presentations with two display pages. Use
    `--generate source/ww1/sdl3/movie_presentation_refs.inc` to refresh
    those checksums. Add `--mutate` to move captions down one row.
    With `WW1_LONG_MOVIES=1`, all 63 clips played to completion and
    all 19,610 SDL readbacks passed. The copy control failed on the
    36 clips where the two display pages produced different results.
    All 360 focused checks and the full regression passed. See
    “Movie presentation with two display pages” in `docs/ww1/memory-map.md`.
    Run `python3 -I checks/ww1/check-cinepak.py` with FFmpeg installed to
    independently check the 63 RGB24 references. Regenerate them with
    `--generate source/ww1/sdl3/cinepak_refs.inc`. The SDL3 binary decodes
    installed Cinepak packets in `--verify-diff` without linking FFmpeg.
    Compare indexed Video for Windows output when available.
    Run `python3 -I checks/ww1/check-movie-audio.py` to compare original
    DirectSound writes to EA1CH's AVI index on Escape and through EOF.
    Add `--mutate` to check rejection of a shifted PCM source.
    Use `--all` to check all 63 installed movies through EOF. Regenerate
    the offline SDL3 stream references with
    `python3 -I checks/ww1/check-movie-audio.py --generate source/ww1/sdl3/movie_audio_refs.inc`.
    Rebuild and run `--verify-diff` to compare the PCM checksums, audio
    writes and nonempty video chunk counts.
    Run `python3 -I checks/ww1/check-movie-input.py` to replay the four
    EA1CH input sequences. Add `--mutate` to make left release skip
    a record early. The SDL checks push the sequences through the event
    queue and remove one event per poll. Native input remains open.
    Run `python3 -I checks/ww1/check-movie-clock.py` for the six EA1CH clock
    traces used in `--verify-diff`. Add `--mutate` to make the sound wait
    include its end position. The original probe advances 32 ms per
    Sleep and 490 bytes per cursor poll in the baseline runs.
    Run `python3 -I checks/ww1/check-movie-clock.py --focus` to deactivate
    EA1CH after 30 frames and reactivate it after 600 simulated ms.
    Add `--mutate` to suppress the sound restart. Three additional
    in-binary traces check pause and resume, including a stalled cursor.
    The suite also runs EA1CH in a hidden SDL window with dummy video
    and audio twice, uninterrupted and with a pause at the first wrap.
    Readback checks all 132 RGB24 frames in each run. The Windows
    indexed palette conversion remains unverified. Allow about
    18 seconds for these device tests in addition to offline checks.
    Physical device latency and native display recovery remain unverified.
13. Run `python3 -I checks/ww1/check-music.py` for TASKS 5.4 and 6.3. It
    checks the original MCI requests from the main menu through the first
    briefing and level load for each faction, all MIDI selection slots,
    completion notifications, and shutdown. The SDL launch checks above
    cover both playback sources. For later mission results, see the
    campaign music checks in TASKS 6.3.
