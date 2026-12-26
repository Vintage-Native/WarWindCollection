# Construction icon hover text

Verified against WARWIND2.EXE 2.0.0.4, SHA-256
`d4e1e094ee7555b695a2fc98a97f5e5fc17a57c675cd9489e4a648110669422e`.

Original function `0x456130` dispatches on panel dword `0x4c6168`. Panel 3
reaches construction hover handling at `0x456da7`. Cursor coordinates come
from `0x44c240`, and faction from `0x465460` for selected entity `0x4c5e58`.
The icon grid starts at (505,96), with column stride 30 and row stride 32.
At `0x456e41..0x456e47`, the selected 13-byte record at `0x4c5cf8` provides
kind byte +0 and index dword +1. The restrictions dword +5 is not tested here:
unaffordable construction entries still have hover text.

Instructions `0x456e61..0x456ebc` select RES.000 resources:

- Kind 2, index 0: resource 2 for factions 1/2, resource 3 otherwise.
- Kind 2, nonzero index: index + 3.
- Kind 3, factions 1 through 4: index + 0x82.
- Kind 5: index + 0x0c.

At `0x456ef3..0x456f04`, an active hover submits that string to status-text
function `0x4940a0` with duration -1, unless it is already the current resource
in `0x4c6124`. Confidence: verified for the construction branch and resource
selection. This is status-line help, not evidence of a floating tooltip.

The SDL construction panel created `SubmenuIcon` records without assigning
`label`. `mission_hover_tooltip()` returned that empty label on an icon hit.
The fix assigns original resource text while constructing these icons.
It does not change build availability, commands, costs, or simulation logic.

Verification:

1. `python3 checks/ww2/check-construction-hover.py` executes the original complete
   hover function with cursor/faction providers stubbed and its status request
   recorded. All 768 combinations of four factions, three kinds, and 64 indices
   match. The generated binary stores resource IDs only, not game assets.
2. `sh scripts/build-sdl3.sh --ww2` builds with zero warnings.
3. `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff`
   selects construction-capable units, creates real construction panels across
   four factions, sends mouse moves to 46 generated icons, and compares actual
   status text to the original oracle and installed RES.000. All pass, as do
   the existing roof, Hall, campaign, and smoke checks.
4. The core target retains only the repository source include directory and
   has no SDL or OS UI imports. This fix changes only SDL frontend label wiring.

The oracle does not exhaustively verify hover boundaries or other submenus;
those behaviors are outside this fix's scope.
