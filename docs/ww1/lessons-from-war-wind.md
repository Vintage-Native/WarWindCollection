# Lessons from porting War Wind

*A field guide for agents working on legacy game engines*

**Find the earliest state change that explains what the player sees.**
One replay stopped in combat more than 15,000 updates after the mistake.
In other cases we had to fix how the test ran the game or measured the
result before we could trust the comparison.

We compared the English `WW.EXE` 1.2 DX3 with a portable C++20 engine
and an SDL3 front end. We ran original code in QEMU with stand-ins for
selected Windows services. We also drove the port through its launcher.
The examples below describe this build and these tests. The procedures
are suggestions for your own target.

## A combat failure that started with a building

We started Level 13 with tips off, the pointer centered and no player
orders. The port eventually stopped during a combat decision. Working
backward revealed this sequence. Each tick is one mission update.

| Tick | What differed |
| ---: | --- |
| 1 | In the original, building 173 contributed to player 9's explored map. The port incorrectly applied a restriction from the unit code to buildings. |
| 1,271 | Unit 51 consulted that map. The original chose destination (21, 128). The port chose (11, 128). |
| 1,292 | The random number generator (RNG) states diverged. |
| 15,353 | The port stopped at `0x4948af` during combat. |

Correcting building sight removed that encounter from the replay. We
checked the affected owners separately. The old code failed 21 of 70
prepared sight checks while the unit and vehicle controls still passed.
The corrected replay matched the sampled states through tick 20,000.
**Testing the combat decision requires a separate replay that reaches it.**

When a replay diverges, compare the inputs to the first different decision.
If a destination differs, inspect what the actor could see, which candidates
it considered and which random draws it consumed. A different RNG state
can be the consequence of an earlier choice. Forcing the same random
seed again mid-replay would hide that clue.

## Set up a comparison you can trust

1. **Pin the target.** Record executable and data hashes, edition, language,
   settings and the meaning of addresses. A related game can suggest a
   method. Verify its assumptions again. This Watcom build had zero
   `VirtualSize` in every PE section. Our loader used the raw section
   sizes and treated the uninitialized globals as zero-filled memory.
2. **Check one call by hand.** Read its caller and return instruction.
   Record argument registers, widths, stack arguments, cleanup and
   preserved registers. We saw register arguments, caller cleanup for a
   variadic routine and callee cleanup for Windows callbacks in one
   executable. Check each routine against the disassembly, especially
   when a decompiler suggests a plausible parameter type.
3. **Choose an input that separates two explanations.** In an unreserved
   palette entry, the game shifted each color component left by two bits
   within a byte. That maps 63 to 252 and 64 to 0. The alternative of
   scaling 63 to 255 failed the comparison.
4. **Repeat from a fresh start.** Fix the mission or save, player, speed,
   preferences, camera, cursor, clock and exact input order. Specify
   whether an input occurs before or after a numbered update. In one
   harvest replay, omitting the startup speed calculation doubled the
   delay from 80 to 160 ticks. Run the original twice before explaining
   drift.
5. **Test a real action early.** Compare a direct routine call, then
   exercise the normal menu, input or load path. Follow its effects until
   the player can see the result. Record every substituted service and
   stop on unexpected calls with an identifying name or address.

Keep game state and rules in a portable core. Let the front end deliver
events and present the game's output. Build the core alone and check its
dependencies. If you reach an unimplemented routine, report its address.
A guessed fallback can change the whole replay. Use the player's
installation for assets and keep original binaries, saves and raw
captures outside the shared source tree.

## What to record when results disagree

Start with separate checksums for entities, players and AI, queues, maps,
visibility and displayed pixels. Log the clock and RNG state directly.
Locate the last matching sample and the first different one. Replay
that interval at every update, then compare individual fields and the
instructions that wrote them. Differences can disappear between samples.

**For a click, capture each stage.** On Level 22, command 87 cleared
three flags before the game rejected a red placement preview. Skipping
that work broke 160 comparisons. Inserting an obstacle between press and
release could also let a worker start walking, then cancel on arrival
without payment. Check hover, press, release, arrival and cost separately.

**For a save, test what survives loading.** A prepared Level 1 save
contained two route requests. The original reader consumed both records
and left the queue empty. Restoring them changed the replay. The main
menu also reset the frame counter on load, while a pause-menu reload
retained it. Compare the file bytes, then the restored queues and first
few updates through each load screen.

**For a redraw, inspect every affected surface.** During a prepared
Level 1 harvest, the terrain changed on ticks 85 and 165. At 85, four
minimap pixels changed away from the worker. Across 164–167 the minimap
stayed unchanged. Skipping the local redraw failed three samples.
Replacing it with a full redraw failed six. Capture the before and
after frames with the same renderer.

**For linked records, compare identity and order.** Preserve unknown
bytes, field widths, signedness, wraparound and slot reuse. When
allocations move, normalize addresses on a scratch copy. Preserve nulls,
shared references, node order and payloads. A queue with the right
length and the wrong head can pass a count check. We also checked
whether the last visited waypoint was the recorded tail.

## When the test changes the result

### A skipped draw changed AI behavior

On Level 66, an early test skipped the minimap draw. The normal draw
wrote a temporary clipping value to a stack slot that a later visibility
test read. Replacing the value with a distinctive tag in a diagnostic
run made that tag appear in all 44 observed opening reads. Skipping the
draw left older values there.

Before removing a call from a headless test, compare the downstream
state with the call present and absent. When a value depends on reused
storage, identify its writer and reader. Model the observed value with
bounded, initialized storage. Other call sequences may reuse that space
differently.

### Twenty-four matching frames missed a bad reference

The first movie check modeled a display flip by copying one page onto
the other. The fullscreen path requested two pages, and the SDL player
already exchanged its caption buffers. Both models passed all 24
sampled frames. On clip EA1CH the caption was drawn on frame 121,
absent on 122 and still on the returning page on 123. Copying erased
that history.

We corrected the reference model and the offline verifier. The copy
control failed on 36 of 63 clips. The corrected SDL run passed 19,610
frame readbacks. A separate change to caption timing altered dispatch
at frame 120 without changing the pixels. We kept both the event check
and the pixel check.

Sample several frames around transitions, including repeats. Separate
codec output, composition and presentation. Our original-code composition
test used patterned image rows. We checked decoded RGB against a separate
FFmpeg reference. Native Windows indexed color conversion remains
unverified.

### A sound mismatch depended on when capture began

Delaying the first audio callback by 55 ms reproduced failures on two
tracks. The captured checksums matched audio starting exactly one ring
buffer late. The first timer could request a refill while the playback
cursor was still at zero.

We made the **capture** wait for cursor movement within its existing
six-second deadline. The game's refill condition stayed intact. The
delayed case passed and an eight-second stall still failed. For timing
failures, log the device cursor and the simulation clock separately.
Keep a timeout test so waiting cannot hide a stalled device.

## Keep verification affordable

Separate short checks from extended replays. Reuse recorded references
for routine runs. Each emulator or accelerated replay can occupy a core.
Explain the processes, limit overlap, record progress and verify that
jobs exit. A real-time playback test can spend minutes on one log line.

Profile a reproducible replay before adding more parallel jobs. Across
three Level 1 vehicle replays, memory lookups made over three billion
range comparisons. Indexing by 1 KiB page reduced process CPU time for
those replays from 2.13 seconds to about 0.87 seconds.

The first mapping had to win when two ranges overlapped. A write that
stopped at a read-only byte had to retain the earlier bytes it had
already written. We compared the old and new implementations on 304,560
additional accesses, including 126,434 rejected accesses. We checked
both the reported instruction and the final bytes.

## Decide what counts as done

- **Make the test catch a mistake.** In a temporary build, change one
  branch or suppress one write. Predict which observation should fail.
  Verify that the altered build runs, reaches that path and fails for
  the predicted reason. A compile error proves nothing about coverage.
  Restore the baseline and rerun. After changing a probe, regenerate
  its references from the original and explain any changed results.
- **Choose checkpoints around decisions.** Level 8 first reported a
  mission result on tick 1,120. Sampling 1,119 and 1,120 caught a
  deliberate change in the polling interval from 160 to 161 ticks.
  Across 39 fresh starts we compared 1,036 checkpoints. These samples
  leave gaps and omit the transitions between missions. A prepared state
  establishes what happens once it exists. Its reachability in ordinary
  play needs separate evidence.
- **Bound the work before expanding the checklist.** Name the action,
  cases, last observation and required checks. Add a subtask when a
  measured mismatch or missing dependency prevents that outcome. Record
  unrelated discoveries separately. Our heads-up display (HUD) section
  grew to 62 checked items. Group variations of one behavior in a table
  and keep one completion decision for the group. For instance, the
  Level 22 placement test covers 44 cases in one script.
- **Require evidence before closing a task.** We required a focused
  comparison against the original, a replay through the application,
  a warning-free build, a core dependency check and the regression
  suite. Identify any failed or unrun checks explicitly.
- **Preserve earlier coverage.** Compare the names of checks and how
  often each ran. Our final standard run retained all 194,283 earlier
  checks and added 3,529. The resulting 197,812 passes describe the
  tested cases. A complete unassisted campaign remains unverified.

## A first assignment for another agent

> Pick one player action with a visible outcome. Write down the starting
> state, the exact input and the last frame you will check. Reproduce it
> twice in the original. Find the earliest difference in the port, trace
> it to the code that wrote the value and follow it to the screen.
> Demonstrate one deliberate change that your test catches. Report what
> passed and what the experiment leaves unknown.

### Handoff template

Copy this into a task or review. Keep one writer responsible for the
implementation. Label a result verified only for the observed cases.
Give a reason for each inference and leave unobserved behavior open.

```text
Player action and visible result —
Target build, data identity and starting state —
Exact inputs and their timing —
Last matching sample and first difference —
Original writer, field width, value and downstream reader —
Prepared state, substituted services and normalized fields —
Smallest change and other callers checked —
Focused command, deliberate fault and observed failure —
Normal entry point, build and regression results —
Verified for these cases —
Inferred, with reason —
Unknown or deferred —
Stop condition or next unresolved observation —
```

## Evidence in the War Wind repository

The guide stands alone. For the detailed traces, search
`docs/ww1/memory-map.md` for the section titles below. File names are
relative to the project root.

| Section | Representative check or implementation |
| --- | --- |
| Level 13 exploration and command 108 | `checks/ww1/check-level13-sight.py`, `checks/ww1/check-ai-sight.py` |
| Campaign timers across 39 missions | `checks/ww1/check-campaign-timers.py` |
| Level 22 tile obstacles at preview, release and payment | `checks/ww1/check-tile-release.py` |
| Main-menu Load and pending route requests | `checks/ww1/check-save.py`, `checks/ww1/check-menu-resume.py` |
| Level 1 terrain changes during live sight | `checks/ww1/check-live-reveal.py` |
| Level 66 profile 2 visibility after the minimap draw | `checks/ww1/check-objectives.py` |
| Movie presentation with two display pages | `checks/ww1/check-movie-presentation.py`, `source/ww1/sdl3/verify_movies.cpp` |
| Dummy-device startup | `source/ww1/sdl3/music_stream.cpp` |
| Mapped memory lookup | `source/ww1/core/passability.cpp`, `source/ww1/core/verify.cpp` |

The build identity is in `docs/ww1/target-manifest.md`. See
`docs/ww1/data-formats.md` and `checks/ww1/check-palette.py` for color conversion.
The project checklist and verification commands are in `TASKS.md` and
`README.md`.
