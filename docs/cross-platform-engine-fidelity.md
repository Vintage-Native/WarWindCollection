# Reproducing a game engine on another operating system

**Use the genre to pick the tests. Use the original game to decide what
should happen.** For an exact port, preserve when the engine accepts an
input, which state changes follow, and what the player sees and hears.
Preserve reproducible quirks even if the new OS offers a smoother default.

## Find where the operating system affects the game

Fix the original build, data files, settings, starting state and devices.
Repeat a short action on the original OS. If the runs differ, first find
which inputs, timing conditions or random choices varied.

Put OS calls behind a small interface. Let the platform code read the
clock, collect input, open files and present output. Keep decisions about
when to advance play, accept a command or trigger a sound in the engine.

Compare the values the engine receives after each OS translates device
input. For example, record the button, game coordinates, update number
and event order. The two operating systems can use different APIs.

| Boundary | Behavior to preserve |
| --- | --- |
| Time | Identify what advances the world and animations. Test a late frame, focus loss and resume. Does the original skip work, catch up or slow down? |
| Input | Check queued events versus held buttons, key repeat, pointer capture and rounding from window to game coordinates. |
| Computation | Check integer widths, signedness, overflow and rounding on the target compiler and CPU. Preserve object traversal order and random draws. |
| Graphics | Compare the original resolution before scaling, then inspect the displayed image. Check clipping, palettes, retained pixels and state that drawing changes for the next update. |
| Audio | Identify whether events follow game time, submitted samples or the playback cursor. Test startup, looping and resume. |
| Files and saves | Check filename case, encoding, directory order, field sizes and byte order. Load an original save and compare the first actions after resuming. |

## Choose a test by genre

These are suggested experiments. Choose the rows that match the game's
mechanics. A tick is one simulation update. Count ticks and displayed
frames separately.

| Genre | Test on both operating systems | Compare first |
| --- | --- | --- |
| Real-time strategy | In separate runs, issue an order just before or after a tick. Repeat with an off-screen unit active. | Tick that accepts the order, unit processing order, visibility, target choice and first minimap change. |
| Turn-based strategy or RPG | Hold the confirm key through a turn transition. Repeat from a save made just before it. | Actions consumed, actor order, random draws and the next playable state. |
| Platformer or fighting game | Press and release between two displayed frames near a landing or attack window. | Update that samples the button, first legal action, collision and animation frame. |
| First-person shooter | Replay the same mouse movement before and after losing and regaining pointer capture. | Relative movement received, view angle and aim on the firing tick. |
| Racing or physics simulation | Repeat a steering input near a contact point at two display refresh rates. | Controller value, first difference in position or velocity, contact order and resulting motion. |
| Point-and-click adventure | Click on both sides of a hotspot edge at native size and in a scaled window with borders. | Logical cursor position, selected object, highlighted region and action on release. |
| Rhythm game | Trigger a note on either side of a scoring boundary. Repeat with a different audio buffer size. | Input timestamp, playback position, judgment and audible onset. |

## Isolate a mismatch with two replays

1. **Replay what the engine received.** Record events, clock readings
   and service results at the original engine's interface. Replay them
   in the port. Check that each request matches before supplying its
   recorded answer. Compare state after each update and trace the
   earliest difference to the code that wrote it.
2. **Replay what the player did.** Launch the packaged port on the new OS
   and repeat the action through its normal controls. If the first replay
   matched, compare the real OS events with the recorded ones. If state
   still matches, inspect the frame or audio samples before and after
   the host presents them.

For example, a quick tap can leave a button released at both ends of a
frame. If the original consumed both events, sampling only the final
button state loses the tap. If the original sampled only held buttons,
turning every tap into an action changes the game. Measure which behavior
the original exhibits.

**Verify the test itself.** Shift one input across a tick boundary where
the original produces two different outcomes. Check that the comparison
detects the difference. Report which builds, settings and actions matched
and which services you simulated. Measure physical input, display timing
and audio latency on the actual systems before claiming they match.
