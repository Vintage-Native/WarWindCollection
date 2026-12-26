# Recording a War Wind II verification task

Describe a player action and the first visible difference. A useful task
can be reproduced from the written steps and checked in isolation.

## What to record

1. **Scenario.** Give the edition, executable version, mission or save, side,
   settings, input sequence and frame where the difference first appears.
2. **Original evidence.** Identify the caller, decisive instructions, field
   offsets and affected records. Label each conclusion verified, inferred
   or unknown and explain the limits of the evidence.
3. **Implementation.** Name the affected WW2 files and the path from the
   changed state to the screen, sound or saved data. Identify any effect
   on both Classic and Enhanced.
4. **Checks.** Give the focused command, fixtures, expected result and
   observed result. Repeat the action through the application. Record the
   build, boundary checks and regression results.
5. **Status.** State what passed and what remains open. When a check fails
   or has yet to run, identify it explicitly. Keep captures and game data
   local and link the written report.

## Example from the WW2 renderer

The [roof flicker report](../../checks/ww2/building-roof-pulse.md)
separates the original draw decision from the way the application
constructed its draw options. The focused check covered 14 pulse values,
two roof settings and two health values for Academy 18, giving 56
decisions. Only the application replay exercised the faulty initialization.
A complete task records both results and their different scopes.

See [WW2 porting and verification](war-wind-porting-guide.md) for the
commands and [WW2 engineering rules](../../source/ww2/AGENTS.md) for the
completion criteria. The [WW1 task ledger](../../TASKS.md) tracks the
first game's checks and deferrals separately.
