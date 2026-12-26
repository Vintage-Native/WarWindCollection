# War Wind II porting and verification

Use `WARWIND2.EXE` 2.0.0.4 and the matching installation for WW2 comparisons.
The [WW2 guide](README.md) covers setup, Classic and Enhanced. The
[engineering rules](../../source/ww2/AGENTS.md) define the boundaries
between the two modes.

## Reproduce a difference

Record the level or save, side, edition, settings, inputs and first frame
where the results differ. Trace the original caller, the fields it changes
and the code that consumes those changes. Distinguish what the original
executable shows from what the port does. Record the limits of each
comparison using the [task-writing guide](how-to-write-tasks.md).

Keep simulation code in `source/ww2/core/` and presentation and device
handling in `source/ww2/sdl3/`. Enhanced code belongs in the `enhanced/`
subdirectories of those two layers. Keep Classic behavior intact when
adding a mode-neutral hook.

## Verify the result

Run the focused check in `checks/ww2/` and repeat the action through the
normal application path. Compare state and visible output at the first
frame that differed. For example, the [roof flicker investigation](../../checks/ww2/building-roof-pulse.md)
used both an original draw-queue check and a replay through the SDL renderer.

From the collection root, generate local references on first use and after
changes to the probes that produce them. Regenerate any additional focused
reference with its own script.

```sh
sh scripts/ww2/refresh-references.sh
sh scripts/build-sdl3.sh --ww2
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff
```

Some additional scripts write to `movement/` relative to `checks/ww2/`.
For those scripts, create the local directory once with
`mkdir -p checks/ww2/movement`. Git ignores its contents.

The WW2 build checks the Enhanced boundary and the translation template.
Use the [collection checks](../../README.md#verify) for changes to the
shared launcher or packaging. The [integration report](../ww2-integration.md#verification)
distinguishes those comparisons from tests against the Windows executable.
