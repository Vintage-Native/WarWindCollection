# Hall entry confirmation

Verified against WARWIND2.EXE 2.0.0.4 (SHA-256
`d4e1e094ee7555b695a2fc98a97f5e5fc17a57c675cd9489e4a648110669422e`).

The original PE initializes dword `0x4c5560` to `0xffffffff` (-1, no pressed
control). `MovementWorld` previously used an empty sparse `WarsavMemory` for
Hall state, whose absent words read as zero. Zero selects Continue.
The constructor now copies this particular initial value from the executable.
This preserves the distinction between initial state and the original Hall reset
function; it does not force-reset a live selection each time the Hall is rendered.

Original function `0x45c460`, instructions `0x45cf39..0x45cfbf`, reads pressed
control `0x4c5560`; value 0 sets word `0x4c55ac` to 1 at `0x45cfb6`.
Value 9 instead sets quit-dialog word `0x4c55b4`. Negative -1 opens neither.
The confirmation's text is RES.000 entry 0, “Did you select units?”. Its C++
draw request is emitted only when the Continue-dialog word is set.
Confidence: verified for this initialization and renderer branch, not a claim
that every Hall interaction is now exhaustively verified.

Verification procedure:

1. `python3 checks/ww2/check-hall-entry-prompt.py` runs the original renderer branch
   in QEMU using the PE initial value, Continue, and Quit. Only sprite drawing
   is stubbed; an explicit return bounds the execution at `0x45cfcd`.
   Observed continue/quit words: (0,0), (1,0), (0,1).
2. `sh scripts/build-sdl3.sh --ww2` must build without warnings.
3. `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff`
   tests actual Hall entry and idle without a prompt, Continue mouse-down plus
   rendering opening the prompt, and right-click dismissal. It also runs the
   existing next-mission carry-in check.
4. Inspect the rebuilt core's include flags and undefined symbols for SDL or OS
   UI dependencies. The core change is only an executable-data initialization.
