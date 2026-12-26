# War Wind porting guide

Compare *War Wind* with `WW.EXE` 1.2 DX3 using the same installation,
mission, player perspective and inputs. Establish addresses, record
layouts, timing rules and asset formats against that executable.

## Establish a reference run

Read the [engineering rules](../../AGENTS.md), [WW1 task ledger](../../TASKS.md) and [target manifest](target-manifest.md). Record the executable filename, SHA-256, version metadata, edition, language, PE architecture and image base, plus hashes of the data used by the scenario. Label addresses as virtual addresses, relative virtual addresses, or file offsets. Keep game assets, executable images, and raw captures outside the repository.

Launch the original and preserve a reproducible starting point. Record the VM snapshot or setup procedure, launch arguments, settings, mission or save, player, input sequence, and frame or instruction where the result becomes visible. For a reported mismatch, capture the last matching state and the first difference. For example, a harvest report should show the affected cell and the map and minimap before and after the action, using the same rendering path for both frames in each engine.

The [memory map](memory-map.md) records the routines and fields involved
in startup, resource loading, frame dispatch, input, rendering and saves.
Update the relevant entry as you trace each caller. The [QEMU guide](qemu-probe.md)
describes the reference harness and its limits.

## Divide responsibilities at the platform boundary

WW1 uses C++20 and CMake for its portable engine and SDL3 for its desktop front end.

| Location | Responsibility |
|---|---|
| `source/ww1/core/` | Decode data, own simulation and UI state, resolve orders, cursor and hit tests, produce draw commands and audio cues, restore saves. |
| `source/ww1/sdl3/` | Forward device input, manage the window and lifecycle, present frames, and play sound and video. |
| `checks/ww1/` and `scripts/ww1/` | Run original probes, reconstruct fixtures, build the user-facing executable, and compare results. |
| `docs/ww1/` | Record target identity, disassembly evidence, reproduction procedures, coverage, and open questions. |

Give each entity, player, and map cell one authoritative record. When routines address overlapping fields or copy whole records, byte-backed tables with typed, bounded little-endian accessors preserve the observed layout. A sparse list of known fields can silently zero the rest on load. Read asset offsets from their headers and exercise multiple archives, including rarely displayed screens. In the sequel, a palette offset that worked on one resource shifted the defeat-screen palette on another.

Translate 32-bit references at a defined boundary. Preserve identity, null values, sentinels, list order, and slot reuse. Keep host pointers and compiler padding out of file formats. Track writes during render and hit-test traversal when they affect subsequent input or simulation.

Make SDL discovery optional for a core-only build. Build a minimal frontend early on each intended platform and exercise menu selection through the first mission frame. Keep device clocks, paths, compiler options, and optional media decoders behind their platform boundaries. Check the effect of missing media on timing and event delivery.

## Translate one observed path

1. Identify the original entry point, caller, decisive instructions, and consumer of each change. Use decompiled pseudocode to navigate. Resolve consequential details in disassembly and runtime captures.
2. Record field offsets, widths, signedness, globals, list mutations, and callee arguments in execution order. Classify callees as implemented, recorded at a boundary, unreachable for the named case, or unresolved. A callback trace establishes the invocation and arguments. Its downstream effects require a separate observation.
3. Capture both branch outcomes and relevant limits. Consider signed boundaries, full queues, map edges, missing targets, and deletion during traversal. Implement dependencies in call order where practical and surface any reached unresolved call with its original address.
4. Compare the routine, then repeat the action through the normal input, frame, or load path. Follow the action to completion, such as arrival, deposit, removal, or mission transition. When results differ, locate the first divergent frame and field and trace its writer.

For each behavioral claim record the target hash, routine address and instruction range, fields, exact fixture and command, observed result, and remaining limits. Use **verified** for the named cases, **inferred** for a conclusion with a stated reason, and **unknown** for open behavior. Cite original addresses beside their implementations so a later reviewer can find the evidence.

### Details to resolve in x86

- Inspect operand widths, narrow stores, sign or zero extension, and signed versus unsigned branches. Express required wraparound with fixed-width unsigned arithmetic and explicit bit interpretation.
- Signed division truncates toward zero. An arithmetic right shift can round a negative value down. Check multiply width, discarded bits, x87 control word, and conversion helpers at the call site.
- Track the stack pointer across pushes and pops. Recover the calling convention, register arguments, and stack arguments from caller and callee. For indexed tables, calculate a known slot address before assigning field offsets, especially when the index is one-based.
- Resume disassembly at a confirmed instruction boundary after inline jump tables. Inspect calls even when the return value is discarded. They may consume randomness, update a list, or dispatch another action.
- Preserve timer placement, traversal and insertion order, queued versus immediate work, and every RNG draw. Investigate reachable reads into adjacent records and reproduce the observed value using bounded host accesses.

## Build the differential harness

For an i386 PE, a bare-metal QEMU probe can execute original routines headlessly. Map sections at the target image base plus their relative addresses, copy initialized data and zero-fill virtual tails. Restore the calling convention, stack, registers, floating-point environment, globals, heap links, and lookup tables required by the selected path. Implement only the platform services the fixture exercises. Give unexpected imports a trap that identifies the import. A debug output port and emulator exit device provide a simple capture channel.

Use two complementary probes:

- **Direct call.** Initialize participating records, including targets outside the watched set. Capture return values, changed bytes, neighboring records, callback arguments, queues, and RNG state. Controlled random draws can isolate a threshold. Use values on both sides and record the substitution.
- **Frame sequence.** Start from a real mission initialization or equivalent captured state. Drive the original dispatcher in its observed order, with the target’s RNG algorithm and starting state. Compare successive frames, including RNG state, entity links, players, AI, timers, paths, fog, and pending work.

On a surprising difference, compare entry state first. Check allocator behavior, omitted setup calls, timer tables, unwatched targets, and missing frame steps. Verify RNG and x87 settings from this target before reusing sequel harness code. Document any address normalization and preserve reference identity. Tie expected results to the original executable hash and probe revision. Regenerate them from the original and explain changed results. For a consequential branch or write, deliberately perturb the implementation and confirm the comparison detects it.

## Integration milestones

| Milestone | Original-to-port comparison |
|---|---|
| Assets and first frame | Load through the normal launcher. Compare palette indices, palette entries, clipping, overlap, draw order, and the resulting pixels. Exercise hit tests that depend on the previous frame. |
| Mission startup | Start with raw level data. Compare all player records, AI headers, live entities, occupancy and links across representative missions from each faction. |
| Simulation and campaign | Exercise movement, combat, harvesting, production, visibility and their visible effects. Evaluate each campaign and tutorial objective in applicable states such as fresh start, partial progress, leader death, and victory. |
| Live loop | Compare at least 30 consecutive full frames as an initial gate. Extend runs across relevant periodic ticks and complete actions. Record the first divergent field and frame, including any change in RNG state. |
| Native saves | Load an original save, compare serialized blocks and translated references, and trace post-load callbacks in order. Compare occupancy, queues, timers and RNG again after controlled play resumes. Check native file round trips separately. |

Keep startup, objective, and live-loop checks runnable alongside routine probes. Record exactly which missions, fields, branches, and durations passed. Multiplayer scope for the first game remains an owner decision. If requested, track command scheduling, synchronization, session setup, transport, and compatibility with original clients separately.

## Completion and handoff

For each implemented path, require a passing focused differential, a check through the user-facing entry point, the applicable regression suite, a warning-free build, and a core-only build without SDL or OS UI dependencies. Run the WW1 build and headless checks from the collection root.

```sh
sh scripts/build-sdl3.sh --ww1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWind-SDL3 --verify-diff
```

Leave the implementation marked incomplete when a required check fails or remains unrun. Distinguish analyzed, implemented, differentially verified, integrated, blocked, and deferred work in the ledger.

In a shared tree, use one implementation writer at a time. When delegation is authorized, assign each analyst a routine range and report path. Reviewers report findings with paths and evidence. Preserve others’ edits and obtain explicit authorization before committing, pushing, resetting hard, or cleaning the tree. A handoff should identify the changed files, original addresses, reproduction steps, checks and results, unresolved branches, and next concrete action.
