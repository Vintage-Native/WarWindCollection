# War Wind II engine reimplementation

Match WARWIND2.EXE 2.0.0.4 and its original data, including unusual behavior. Load assets from the user's installation. Keep game assets out of the repository.

## Establish the behavior

- Reproduce the reported action from the same mission, save, and player perspective when available. Record what changes, when it changes, and what the player sees.
- Use disassembly and original runtime observations to establish expected behavior. Treat decompiled pseudocode as a lead. Record function addresses, decisive instructions or observations, relevant field offsets, reproduction steps, and confidence (`verified`, `inferred`, or `unknown`).

## Implement the observed path

- Keep game rules in portable C++20 under `source/ww2/core/`. Keep SDL3 rendering, audio, video, and input in `source/ww2/sdl3/`.
- Put all Enhanced-only gameplay, input, rendering, state, and verification code in `source/ww2/core/enhanced/` or `source/ww2/sdl3/enhanced/`, according to the layer it belongs to.
- Preserve Classic behavior. Shared source files stay a 1:1 port of the original. In shared source files, limit changes for Enhanced to mode-neutral interfaces and launcher hooks needed to reuse existing behavior. Keep Enhanced flags, state, and implementation in the Enhanced modules. Build configuration and packaging may register those modules and entry points.
- Hook pattern: when Enhanced needs to observe or extend shared code, declare a small mode-neutral interface in the shared header, with a global pointer that is null in Classic, and add one-line calls of the form `if (g_hook) g_hook->event(...);`. Keep all logic and state behind the interface in the Enhanced modules. Example: `CanvasObserver` in `source/ww2/sdl3/surface8.hpp`, implemented by `source/ww2/sdl3/enhanced/enhanced_text.cpp`. Describe a new hook before adding it.
- Build Enhanced sources only into `ww2_enhanced_core` (`source/ww2/core/enhanced/`, no SDL) and `ww2_enhanced_sdl3` (`source/ww2/sdl3/enhanced/`). `ww2_core` and the executable's own source list do not include them.
- Preserve field widths, signedness, overflow, rounding, update order, and RNG consumption. Trace each relevant side effect through its caller to its consumer. For example, a harvest changes the cell, redraws the map, and updates the minimap.
- Keep the patch scoped to the demonstrated mismatch. Check other callers when the cause is shared.

## Verify completion

- Compare the original and port from equivalent starting states. Exercise the application's normal entry point and check the first observable result that differed. For a redraw bug, render before and after the action with the same renderer.
- Require the focused differential check to pass, `sh scripts/build-sdl3.sh --ww2` to build without warnings, and `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff` to pass. Verify `ww2_core` has no SDL or OS UI dependencies. `python3 -I scripts/check-boundaries.py ww2` (run by the build script) must pass: it rejects Enhanced includes from shared code, SDL in `source/ww2/core/`, observer use beyond the hook pattern, and Enhanced sources on shared targets.
- Report what was reproduced, what changed, and what the checks cover. Mark implementation work incomplete if a required check fails or remains unrun.

## Shared workspace

Use one implementation writer at a time. Analysis agents write only assigned reports. Reviewers report findings with paths and evidence. Preserve others' edits. Obtain explicit authorization before committing, pushing, running `git reset --hard`, or running `git clean`.
