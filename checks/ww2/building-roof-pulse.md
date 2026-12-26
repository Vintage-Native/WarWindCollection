# Roof flicker caused by application draw-option wiring

Verified against WARWIND2.EXE 2.0.0.4, SHA-256
`d4e1e094ee7555b695a2fc98a97f5e5fc17a57c675cd9489e4a648110669422e`.

## Original evidence (verified)

- Function `0x477620`, instructions `0x47865c..0x478663`: load the byte at
  `0x4c5fb0`, test it, and skip roof submission when nonzero.
- Independently, `0x4781b7..0x4781dc` reads pulse byte `0x4dc8ec` and computes
  the building selection color. It does not set the roof-toggle byte.
- `0x47866f` calls `0x493540` with entity coordinates at signed-word offsets
  `+0x4e/+0x50`. The subsequent descriptor check uses entity type `+0` and
  descriptor `0x4ca5c8 + 110*type`. `0x478694..0x47869a` requires positive
  damage stage; `0x4786c4` pushes layer 5, and `0x4786d1` adds 2 to the stage.
  Queue call `0x4786d6` returns at `0x4786db`.
- `check-building-roof-pulse.py` executes the original dispatcher, roof predicate,
  and submitter in QEMU. It hooks queue insertion only, records the roof frame,
  and covers 14 pulse values, two roof-toggle states, and building HP (`+0xca`)
  values 650 and 225 for Academy #18. All 56 decisions pass: enabled roofs use
  frames 4 and 3 respectively at every pulse; disabled roofs submit no roof.

## Reimplementation cause (verified)

`WorldDrawOptions` field order is health bars, roofs hidden, pulse. The SDL
application initialized it positionally as health bars, pulse, zero. Thus the
14-phase pulse hid roofs for 13 of every 14 ticks. The issue applies to the
shared building-rendering path, not a special case for Academy #18 or combat.
Named C++20 initializers now assign pulse and roofs-hidden independently.

The user's slot-1 replay through `WarWindEngine::step_simulation()` and
`draw_mission_view()` reproduced roof frame 3 at ticks 1, 15, 29, 43, etc.,
and no roof in intervening ticks. Core-only replay did not reproduce it because
it never executed the erroneous frontend initializer. After the fix, all 110
pre-destruction frames in the full application replay retained frame 3.
The user save and diagnostic images were not added to the repository.

## Verification

1. `python3 checks/ww2/check-building-roof-pulse.py`
2. `sh scripts/build-sdl3.sh --ww2` (zero warnings)
3. `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff`

The integrated regression runs the actual application loop for all 14 pulse
phases with intact and damaged Academy states, compares submitted roof frames
to the QEMU fixture, checks that pulse advances, and separately compares the
explicit roofs-hidden toggle. The existing verification and smoke checks pass.
The core rebuilt with only the source include directory; source and undefined
symbol checks found no SDL or OS UI dependencies. Binary and app-bundle
executables compare equal.

This change does not revalidate the previous open-top fog-rendering modification;
that branch is separate from the verified frontend pulse assignment defect.
