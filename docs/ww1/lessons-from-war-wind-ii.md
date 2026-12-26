# Lessons from the War Wind II port

These notes draw on the work on `WARWIND2.EXE` 2.0.0.4 in November
and December 2026. The source and checks are in `source/ww2/` and
`checks/ww2/`. WW1 has its own [target manifest](target-manifest.md).

## War Wind II in the collection

- A 1:1 reimplementation: about 50,000 lines of C++20 in a portable core
  (`source/ww2/core/`, no SDL) and an SDL3 front end (`source/ww2/sdl3/`), loading
  assets from the player's own installation.
- About 150 QEMU differential checks (`checks/ww2/check-*.py`) that run the
  original executable's routines headless and compare them with the port,
  plus an in-binary regression suite (`--verify-diff`).
- Mission startup, simulation (movement, gathering, construction, combat,
  spells, AI, triggers, objectives), HUD, menus, Hall of Heroes, native
  `WARSAV` saves, SMK cinematics with subtitles, and Classic LAN multiplayer
  between two copies of the port.
- An opt-in **Enhanced** edition on top: an action grid, readable TTF text
  (Exo 2), widescreen, briefing scrolling, and translations (gettext `.po`,
  including the game's own dialogs).

## What worked

**Bottom-up, verified one routine at a time.** Asset loaders → flat memory
tables → mission startup → simulation subsystems → live loop → HUD/input →
front end. Each step compared against the original before the next built on
it. Work done this way rarely had to be redone.

**A bare-metal QEMU probe of the original code** (`checks/ww2/qemu_probe.py`,
about 300 lines). It maps the PE sections at the image base into a multiboot
image, loads a real level, stubs the Windows imports the path needs, runs a
snippet, and writes results to port `0xe9`; the guest exits through
`isa-debug-exit`. Two kinds of check:
- *direct call*: set up records, call one routine, compare changed bytes,
  return values, queues and RNG state;
- *frame sequence*: start from a real mission and run the original frame
  dispatcher for N frames, comparing every entity, player and AI block and
  the exact RNG state.

**Mutation testing of the checks.** Deliberately breaking the port (one
branch, one field write) and confirming the check fails caught several checks
that passed for the wrong reason.

**Byte-backed records.** Entities, players and cells as raw byte tables with
typed little-endian accessors at the original offsets. Routines that copy
whole records, read neighbouring records or overlap fields then just work,
and saves are byte-exact.

**Porting the original routine instead of approximating it.** The owner's
standing rule: replace custom code (our own BFS router, a hand-built ground
map) with the complete original chain, never a hybrid of half-ported code
and custom fallbacks. Approximations always produced behaviour the original
never had.

**A truthful ledger.** `TASKS.md` with `[ ]` pending, `[~]` transcribed but
unverified, `[x]` verified, `[deferred]`. A task is `[x]` only with a passing
differential check. Oversized tasks were split (1.8a, 1.8b, ...).

**Handoffs.** Keep one implementation writer at a time. Record the
reproduction steps, the most recent check and what remains unverified.
After changing a probe, regenerate its reference before resuming a
comparison. Record scope decisions in the relevant task notes.

## What went wrong, and the fix

| Problem | Fix |
|---|---|
| Started in Swift with an SDL2 front end, then moved everything to C++20 + SDL3 | Start in C++20 + CMake + SDL3. |
| Enhanced features first went into shared files; separating them later was a large retrofit | From day one: Enhanced code only in `*/enhanced/`, separate CMake targets, a boundary script in the build, shared code reached only through one-line hooks. |
| A probe artifact (an entity-182 scenery write) looked like a game bug | The probe must serve the CRT `malloc`/`free` itself; stubs must not overlap memory the game draws into (the minimap surface). |
| A check passed against a stale reference | Regenerate the reference from the original before trusting a check after the probe changes. |
| A palette offset that worked for one resource broke the defeat screen | Read every offset from the resource header; exercise rarely seen screens. |
| Field addresses misread (`0x8ee40c` is player base + `0x32e`, not offset `0x40c`; unit lists measured from the *next* player record) | Compute one known slot address before naming offsets; watch for one-based indexes. |
| Release builds hid precondition failures in the in-binary checks | Print diagnostics to stderr when a check traps. |
| Scripted picks never fired in live play because a flag was only set by checkers | Test through the normal entry point, not only direct calls. |
| Cursor flicker and text overlap in Enhanced | Reproduce with the real renderer, before and after, at the user's scale. |

## Probe gotchas (QEMU)

- Stub every Win32 import a driven path reaches; give the rest a trap that
  names the import. An unexpected import otherwise ends the capture with a
  stray tag.
- In assembled snippets `call ADDR` is relative; use `call *%reg`.
- Linking the same record into the live list twice hangs the world loop.
- The probe's level load and the port's may differ in what they initialise
  (list heads); seed both the same way.
- Timer tables scale with game speed; set the speed when a scaled timer
  matters.
- Some original reads touch uninitialised stack or `.reloc` data. Observe the
  value, document it as residue, and do not invent a rule.
- Level files used the save (`WARSAV`) format; one codec served both.

## Front end, Enhanced and translations

- **Video**: SMK through libsmacker with `VIDS.CAP` subtitles. War Wind uses
  Cinepak AVI instead (see the target manifest).
- **Hook pattern** (AGENTS.md): a small mode-neutral interface in a shared
  header, a global pointer that is null in Classic, one-line
  `if (g_hook) g_hook->event(...);` calls. Examples: `CanvasObserver`
  (every 8-bit canvas write, used for TTF text) and `GameTextSource` (game
  text as read, used for translations).
- **TTF text over an 8-bit canvas**: a per-pixel sidecar records which glyph
  drew each pixel; text is redrawn per phrase in Exo 2 at window resolution.
  Writes that bypass the hook must clear the sidecar. The pointer is drawn
  on its own layer.
- **Translations**: gettext `.po`; `enhanced.pot` extracted from
  `tr()`/`trf()`/`N_()` and checked by the build; the game's own text exported
  per user from their installation and never committed. Text code page 1252
  cannot hold reaches the original layout code as equal-width stand-in bytes
  and is drawn back as UTF-8. CJK needs line breaking rules and either taller
  rows or smaller glyphs (12-pixel rows were too tight).
- **Multiplayer**: deferred for most of the project, then ported from the
  disassembly as port-to-port UDP lockstep. DirectPlay wire compatibility
  remains open. Enhanced orders that post immediately would desync lockstep,
  so Enhanced stays single-player.

## Applying the method to War Wind

Use the [WW1 porting guide](porting-guide.md) for the verification method
and the [collection rules](../../AGENTS.md) for the shared workspace.
Confirm the following details independently against `WW.EXE`.

- **Compiler.** War Wind II's tooling assumes MSVC conventions. `WW.EXE` is
  built with **Watcom C/C++32**: register calling convention by default
  (arguments in `EAX`, `EDX`, `EBX`, `ECX`, then the stack; **inferred**,
  confirm per function), a different CRT `rand()`, heap and x87 setup, and
  sections with VirtualSize 0.
- **Video** is Cinepak AVI decoded through Video for Windows, not SMK.
- **Music** is General MIDI through MCI, which SDL3 does not play by itself.
- **Win32 UI**: `DialogBoxParamA`, `PropertySheetA` and the common file
  dialogs mean some screens are Windows dialogs from `.rsrc` templates (War
  Wind II's netplay wizard was ported the same way).
- **Networking** is DirectPlay (IPX, modem, KALI).
- Record layouts, offsets, addresses and archive contents are all new, even
  where the formats look alike.
