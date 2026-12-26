# War Wind II — Portable C++20 + SDL3 Engine Reimplementation

A 1:1 portable C++20 + SDL3 reimplementation of `WARWIND2.EXE` (2.0.0.4), verified byte-for-byte and pixel-for-pixel against the original Win32 executable running under bare-metal QEMU.

> **No copyrighted game assets are included in this repository.** You must supply your own legal installation of *War Wind II: Human Onslaught* (e.g., GOG 2.0.0.4).

Use the [collection guide](../../README.md) for the combined app.
Run the commands below from the collection root to build WW2 on its own.
The [WW2 porting guide](war-wind-porting-guide.md) covers how to verify a change.

## Repository Layout

- `source/ww2/core/` — Platform-independent C++20 static library (`ww2_core`, zero OS UI or SDL dependencies): PE/resource/D3GR/WARMAP loaders, simulation, pathfinding, combat, spells, AI, triggers, mission objectives, sight/fog, cursor, HUD/menu draw lists, Hall of Heroes, and native `WARSAV` save/load.
- `source/ww2/sdl3/` — Thin cross-platform SDL3 presentation layer (8-bit palettized framebuffer, palette cycling, SDL3 audio stream mixer, optional `libsmacker` `.SMK` cinematic playback with `VIDS.CAP` subtitles, and input forwarding).
- `source/ww2/CMakeLists.txt` — CMake build definition for `ww2_core` and `WarWindII-SDL3`.
- `scripts/ww2/` — Build and helper scripts (`build-libsmacker.sh`, `extract_exe_icon.py`, `audit_port.py`).
- `checks/ww2/` — QEMU differential test harnesses and reference captures.
- `source/ww2/AGENTS.md` — Engineering and reverse-engineering rules.

## Multiplayer (LAN)

Reactivated 2026-12-08. The Classic multiplayer match is ported from the
disassembly: the sequenced message envelope and resend requests, the start
handshake (0x10/0x40–0x44, 0x2e, 0x27), the loading barrier (0x32/0x50), the
lockstep frame of 0x46fc10 with order turns (0x12), stall and drop handling,
the lobby LVL block, team presets and slot table, and the post-load match
setup. Code is in `source/ww2/core/netplay/` (game rules, no OS dependencies) and
`source/ww2/sdl3/net_udp.*`, `source/ww2/sdl3/netplay_cli.*`, `source/ww2/sdl3/netplay_ui.*`,
`source/ww2/sdl3/dialog_view.*` (UDP transport, command line, multiplayer screen).
The [multiplayer notes](netplay-compatibility.md) record the evidence and open questions.

The multiplayer UI is ported too. The main menu's Multiplayer button opens the
setup wizard (dialogs 500–505, page procedures 0x441b30–0x442ea0). The
wizard offers Single Player or the LAN provider, create or connect, a
password, a game name, the session list and a player name. Then comes the
lobby (dialog 607, 0x463b90), with map choice, Show Me filters, seats,
alliances, races, chat and Play!. The dialog layouts, strings and wizard
bitmap are read from the user's WARWIND2.EXE and RES.000. Settings persist
like the original's `NetSetup *` registry values, kept in the preferences
file.

Two instances of this port play each other over UDP (session port 47700,
found by broadcast and 127.0.0.1). The transport is port-only and does not
interoperate with the original game's DirectPlay sessions. Classic only,
POSIX sockets only. The command line can skip the wizard:

```sh
# Lobby on screen, transport opened from the command line
./build/WarWindII-SDL3 --net-host 47700 [--net-name NAME]
./build/WarWindII-SDL3 --net-join 192.168.1.10:47700 [--net-name NAME]

# Headless comparison of two local processes with a scripted lobby
# (prints PASS when the state hashes match)
sh scripts/ww2/netplay-loopback.sh BORDWAR.LVL 300
# In-process checks: the wizard over UDP (Single Player, wrong password,
# host and join), then the lobby and matches over a lossy loopback hub
./build/WarWindII-SDL3 --net-selftest
```

Not yet done: DirectPlay wire compatibility, Windows sockets, and
verification against two original instances. The dialogs use the game font,
since MS Sans Serif is not part of the game data. The game font is wider, so
some long wizard texts are clipped at the template's static height.

## Prerequisites

- C++20 compiler (Clang / GCC / MSVC) and CMake 3.22+
- SDL3 and SDL3_ttf (`brew install sdl3 sdl3_ttf pkg-config` on macOS)
- Optional: `libsmacker` for `.SMK` cinematics (`sh scripts/ww2/build-libsmacker.sh`)
- A local War Wind II installation placed at `gamedata/ww2/` (or passed via `--data <path>` / `WARWIND2_DATA=<path>`)

## Building & Running

```sh
# Build ww2_core, WarWindII-SDL3, and the macOS .app bundle into build/
sh scripts/build-sdl3.sh --ww2

# Launch the game
./build/WarWindII-SDL3 --data gamedata/ww2
# or open ./build/WarWindII-SDL3.app on macOS
```

## Verification

```sh
# Generate local references on first use or after a probe change
sh scripts/ww2/refresh-references.sh

# Run headless SDL3 pixel and state differential verification
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff

# Enhanced-only code stays in */enhanced/ and the core stays SDL-free
# (also run by scripts/build-sdl3.sh --ww2)
python3 -I scripts/check-boundaries.py ww2
```

With both titles built, run `python3 -I checks/check-integration.py` to
compare the combined app with the standalone WW2 executable at frame 120
on levels 1–48.

## Enhanced edition (opt-in)

Launch `./build/WarWindII-SDL3 --enhanced --data gamedata/ww2`.
On macOS, double-click `build/WarWindII-Enhanced.app` to start Enhanced mode.
The original `WarWindII-SDL3.app` and unflagged binary still start Classic mode. Enhanced uses separate input, order scheduling and
viewport overrides; Classic handlers and simulation rules remain unchanged.

- Left-click selects; clicking an already selected owned unit opens its action menu.
  Empty ground deselects. Escape cancels targeting and deselects.
- Right-click issues contextual move/attack/gather/interact orders.
- A followed by a ground click issues attack-move: engage eligible nearby enemies,
  then resume the destination. Clicking an enemy issues a contextual attack.
- Shift-right-click appends contextual orders. Shift plus an A-ground command
  appends attack-move. Gathering/interacting can remain active until the underlying
  action completes; additional orders wait. S stops and clears queued orders.
- Ctrl+0–9 assigns owned units to a group. A number recalls without moving the
  camera; double-tapping within 350ms also centers it. Empty groups do nothing.
- The centered HUD has separate map, portrait, info, inventory and action panels.
  The battlefield remains visible and clickable beside it. Group icons select
  individual units, status and skills appear in Info, and only the first two
  inventory cells are available for units with storage.
- The 4×4 action grid has two pages. Click the numbered tabs beside the grid. See
  `docs/ww2/doc-ex/action-grid.md` for the slot order and direct clicks.
  Construction and ability choices use their own pages. Selecting a building
  shows its production, training, research, and upgrade commands in the grid.

Enhanced queues and groups are session state, cleared when leaving/restarting a
mission; they are not serialized into original WARSAV files. Explicit legacy
spell/build targets use existing handlers; Shift queuing currently covers
contextual orders and attack-move, not construction or spell chains.
See `docs/ww2/doc-ex/enhanced-controls-review.md` for evidence and verification coverage.

### Enhanced text

Enhanced draws the game's text in [Exo 2](https://github.com/googlefonts/Exo-2.0)
(`assets/fonts/`, SIL Open Font License; see `assets/fonts/OFL.txt`) at window
resolution, with system fonts for characters Exo 2 lacks. The game still lays
the text out with its own bitmap fonts: each phrase starts where the original
one does, on the same baseline and in the same colour, and Exo 2 is sized to the
original's average width so menus keep their layout. Anything drawn over text
later still hides it. Classic still draws the original bitmap glyphs.
`scripts/build-sdl3.sh --ww2` copies the font to `build/fonts` and into both `.app`
bundles; without it Enhanced falls back to the bitmap text.

### Translations (Enhanced)

Enhanced text is translated with gettext `.po` files in `assets/ww2/lang/`:

- `enhanced.pot`: the Enhanced edition's own strings, collected from the
  `tr()`, `trf()`, `trc()` and `N_()` calls in the Enhanced sources by
  `python3 scripts/ww2/i18n.py extract`. The build fails if it is out of date.
- `LANG.po` (such as `zh_CN.po`): a translation. Start one with
  `python3 scripts/ww2/i18n.py init LANG`; after the strings change, run
  `extract` and then `python3 scripts/ww2/i18n.py update`. Keep `{0}`, `{1}`, ...
  where values go (they may be reordered).
- `LANG-game.po`: the game's own text (briefings, unit names, ...), keyed by
  RES.000 entry. `python3 scripts/ww2/i18n.py export-game <game data> --lang LANG`
  creates or updates it from your installation (`export-game <game data>`
  alone writes the template to `build/lang/game.pot`). It contains the game's
  text, so it is ignored by git; it can also live in `<game data>/lang/`.

The language comes from `--lang=LANG`, else `WW2_LANG`, else the choice made
with the main menu's Language button (saved as `enhanced-language.txt` in the
War Wind II settings folder), else the system's preferred languages; English
when no catalogue matches. The button lists English and every language that
has a catalogue, and switches immediately. Text code page 1252
cannot hold (Chinese, say) is drawn whole at window resolution, with system
fonts for the characters Exo 2 lacks, and wraps between CJK characters.
The game's own dialogs and screens (mission objectives, tips, messages,
results) are translated too: the original layout code reads the translation
through the `GameTextSource` hook (`g_game_text`, null in Classic). Text
code page 1252 cannot hold reaches it as stand-in bytes of the same width
(`source/ww2/core/enhanced/stand_in.hpp`), so the original wrapping and placement
are kept, and Enhanced draws the translation where those bytes are drawn.
A translation of the game's text whose `%d`/`%s` directives differ from the
original's is ignored.
