# Headquarters medal / building-action hover

Reference executable: WARWIND2.EXE 2.0.0.4, SHA-256
`d4e1e094ee7555b695a2fc98a97f5e5fc17a57c675cd9489e4a648110669422e`.

Verified original hover behavior:

- Function `0x456130`, panel dword `0x4c6168 == 2`, dispatches to `0x456c82`.
- Building-action records start at `0x4c5cf8`, stride 13: kind byte +0,
  command index dword +1, restrictions dword +5, displayed frame dword +9.
- `0x456d68..0x456d7e` reads frame and kind. Empty kinds do not submit text.
  Command index and restrictions are not used to suppress hover help.
- `0x456d86..0x456d99` adds 22 to frames 34..36 in the right column
  (cursor x >= 593). `0x456d9c` adds resource base `0x8000002b`.
- `0x456f04` submits the resource to `0x4940a0`, the status-text function.
  Frame 45 resolves to RES.000[0x58]:
  “Extended Training  500R. Increase existing unit skills 1 level.”

The current Headquarters panel (building type 11) creates frame 45 at (596,121),
record slot 11, for the Extended Training action. Its descriptor +0x3e contains
0x800. The reimplementation had no building-action branch in its mission hover
handler; the construction-menu label fix therefore did not cover these icons.
The new handler uses the original record frame, including disabled actions.
Confidence: verified for text selection by the original hover function; the
training effect description above quotes installed game data and is not a new
claim of exhaustive training simulation verification.

Verification procedure:

1. `python3 checks/ww2/check-building-hover.py`: original hover function under QEMU,
   with cursor acquisition and status-text output stubbed. All 678 combinations
   of three columns, empty/active kind, and frames 0..112 match. Disabled records
   have zero command index and restriction bit 0x10000000. The fixture contains
   resource IDs only, not game assets.
2. `sh scripts/build-sdl3.sh --ww2`: zero warnings.
3. `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff`:
   real Headquarters icon creation plus a mouse move produces the exact help
   string. All 678 hover cases match the original fixture. Existing regressions
   and smoke tests also pass.
4. The core library retains no SDL or OS UI imports; the behavior change is in
   the SDL frontend hover handler only.
