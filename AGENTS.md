# War Wind collection

The joint app uses `source/launcher/` and installation discovery in
`source/shared/`. Keep each title's behavior, assets, verification inputs,
preferences and saves separate. Use `source/ww2/AGENTS.md` for WW2 work,
including `scripts/ww2/` and `checks/ww2/`. Run the affected game's checks
and `python3 -I checks/check-integration.py` for launcher or packaging changes.

## War Wind engine reimplementation

Match WW.EXE 1.2 (DX3, Watcom build, SHA-256 `d0c051f2…7795`; see
`docs/ww1/target-manifest.md`) and its original data, including unusual behavior.
Load assets from the user's installation. Keep game assets, executables and
raw captures out of the repository.

Read `docs/ww1/porting-guide.md` for the method and
`docs/ww1/lessons-from-war-wind-ii.md` for what the War Wind II port learned.
Use `source/ww2/` for engineering and verification examples. Verify
addresses, offsets, record layouts and conventions independently against
`WW.EXE` before using them for WW1.

## Establish the behavior

- Reproduce the reported action from the same mission, save, and player perspective when available. Record what changes, when it changes, and what the player sees.
- Use disassembly and original runtime observations to establish expected behavior. Treat decompiled pseudocode as a lead. Record function addresses, decisive instructions or observations, relevant field offsets, reproduction steps, and confidence (`verified`, `inferred`, or `unknown`).
- WW.EXE is a Watcom build. Establish each routine's calling convention (register arguments, stack arguments, who cleans the stack) from its callers before porting or probing it.

## Implement the observed path

- Keep game rules in portable C++20 under `source/ww1/core/`. Keep SDL3 rendering, audio, video, and input in `source/ww1/sdl3/`.
- Port the complete original routine chain. Do not ship approximations or hybrids of ported and custom logic; surface a reached, unported call with its original address instead.
- Preserve field widths, signedness, overflow, rounding, update order, and RNG consumption. Trace each relevant side effect through its caller to its consumer. For example, a harvest changes the cell, redraws the map, and updates the minimap.
- Keep the patch scoped to the demonstrated mismatch. Check other callers when the cause is shared.
- Shared source files are a 1:1 port of the original. Any later edition (Enhanced) lives only in `source/ww1/core/enhanced/` and `source/ww1/sdl3/enhanced/`, on its own CMake targets, and reaches shared code only through mode-neutral hooks: a small interface in the shared header, a global pointer that is null in Classic, and one-line calls `if (g_hook) g_hook->event(...);`. Describe a new hook before adding it.

## Verify completion

- Compare the original and port from equivalent starting states. Exercise the application's normal entry point and check the first observable result that differed. For a redraw bug, render before and after the action with the same renderer.
- Require the focused differential check to pass, `sh scripts/build-sdl3.sh` to build without warnings, and `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWind-SDL3 --verify-diff` to pass, once those exist (TASKS.md 0.4). Verify `ww1_core` has no SDL or OS UI dependencies.
- After a probe change, regenerate the references from the original before trusting a comparison. Confirm a new check fails when the implementation is deliberately broken.
- Report what was reproduced, what changed, and what the checks cover. Mark implementation work incomplete if a required check fails or remains unrun. Keep `TASKS.md` truthful.

## Shared workspace

Use one implementation writer at a time. Analysis agents write only assigned reports. Reviewers report findings with paths and evidence. Preserve others' edits. After each finished task, update `TASKS.md` and the "Where to continue" section of `README.md`. Obtain explicit authorization before committing, pushing, running `git reset --hard`, or running `git clean`.
