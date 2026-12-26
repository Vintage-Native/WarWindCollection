# War Wind Collection

One C++20 and SDL3 app runs **War Wind**, **War Wind II Classic** and
**War Wind II Enhanced**. Each game keeps its own simulation, controls,
save format and preferences. You can play either game with just its own
installation.

## Play on macOS

Open `build/WarWind.app`. Select an edition with the mouse, the arrow keys
or **1**, **2**, **3**. Click **Play**, press **Return** or double-click the
edition. **Esc** closes the picker. Quit and reopen the app to change games.

Use **Game folder** or **O** to choose an installation. If it is missing,
the button reads **Locate game**. The picker remembers one folder per title.
Both WW2 editions use the same installation. Point it at the directory
containing the original executable and data files.

| Game | Expected installation | Optional local path | Environment override |
|---|---|---|---|
| War Wind 1.2 DX3 | `WW.EXE` and `Data/` | `gamedata/ww1/` | `WW1_DATA` |
| War Wind II 2.0.0.4 | `WARWIND2.EXE` and `DATA/` | `gamedata/ww2/` | `WARWIND2_DATA` |

The launcher also recognizes a single installation in `gamedata/` or
installations in adjacent `ww1/gamedata/` and `ww2/gamedata/` folders.
You can use either installation in place. The games, save files and
reference captures stay local. Keep each game's saves with that game.

## Build

Use a C++20 compiler, CMake 3.22 or newer, Python 3, SDL3 and SDL3_ttf.
On macOS the packaging step uses Xcode command line tools. The optional
WW2 movie decoder is libsmacker 1.2.0. WW1 MIDI playback and the full WW1
check require OpenJDK 17 or newer with Gervill. On macOS the MIDI player
checks `JAVA_HOME`, then Java on `PATH` ahead of the macOS stub, then the
standard Apple silicon and Intel Homebrew OpenJDK locations. It falls back
to the system `java` command.

From the project root, run the decoder build once for WW2 cinematics.
It accepts an extracted libsmacker source directory as its argument.
Without an argument it downloads and checks the archive.

```sh
sh scripts/ww2/build-libsmacker.sh
sh scripts/build-sdl3.sh
open build/WarWind.app
```

The build uses one compile job by default. Set `CMAKE_BUILD_PARALLEL_LEVEL`
to change it. The macOS app has one game executable, local copies of its
non-system libraries and an ad hoc signature for local use. The build also
stages two standalone executables for comparison.

To bypass the picker, launch one of these commands. Append `--data "/path/to/game"`
to override the installation for that invocation.

```sh
./build/WarWind --game ww1
./build/WarWind --game ww2
./build/WarWind --game ww2 --enhanced
./build/WarWind --game ww2 --enhanced --lang=zh_CN
```

Enhanced keeps the WW2 language selector, modern controls and widescreen
view. Local game-text catalogs belong in `assets/ww2/lang/*-game.po` and
are ignored. See the [WW2 guide](docs/ww2/README.md) for translation tools.

### Build a single title or the portable libraries

```sh
sh scripts/build-sdl3.sh --ww1
sh scripts/build-sdl3.sh --ww2

cmake -S . -B build/cores -DWW1_CORE_ONLY=ON -DWW2_CORE_ONLY=ON
cmake --build build/cores --parallel 1
```

Both flags accept an optional executable output path. The WW1
build can run without SDL3_ttf. Each core-only option can also be used alone.
The core-only configuration requires neither SDL nor game data.

## Verify

The build checks core and Enhanced boundaries and the WW2 translation
template. For the WW2 differential check, first generate the local reference
files with QEMU, Clang and Python. Regenerate them after a probe change.

```sh
sh scripts/ww2/refresh-references.sh
python3 -I scripts/check-boundaries.py
python3 -I checks/check-boundaries.py
python3 -I checks/check-integration.py
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWind-SDL3 --verify-diff
```

The integration check uses temporary preferences and both installations.
On macOS it copies the app outside the project, tests the three picker
choices, compares captured screens and checks WW2 levels 1–48 at frame 120.
Pass `--reference-ww2 /path/to/WarWindII-SDL3` to compare those reports
with a baseline WW2 build. `WW2_CHECKS` can point to a separate reference folder.
WW1's full verification can keep one CPU core busy for an extended period.

## License

The collection’s original code and documentation use the [MIT License](LICENSE).
The original games and their assets are excluded. Supply your own installations.
Exo 2 is distributed under the [SIL Open Font License](assets/fonts/OFL.txt).
Other third-party components retain their own licenses.

## Where to continue

- Use the [shared build script](#build-a-single-title-or-the-portable-libraries) with `--ww1` or `--ww2` for a single game.
- For WW2 simulation comparisons, build both titles and run
  `python3 -I checks/check-integration.py` from the collection root.

- The combined app passed all three choices under SDL's dummy drivers.
  The full WW1 run passed 197,812 checks and WW2's verifier passed.
  The next desktop check is to open the app in Finder, choose each
  installation and confirm the settings persist after relaunch.
- [Integration report](docs/ww2-integration.md) covers the layout, migration
  checks, remaining desktop test and earlier WW2 audit findings.
- [War Wind](docs/ww1/README.md) covers gameplay. The [WW1 verification guide](docs/ww1/porting-guide.md)
  and [task ledger](TASKS.md) record how to check changes and what passed.
  The native Windows reference, WW1 multiplayer and WW1 Enhanced remain deferred.
- [War Wind II](docs/ww2/README.md) covers Classic, Enhanced, translations
  and Classic LAN play between copies of the port. See the [WW2 verification guide](docs/ww2/war-wind-porting-guide.md)
  for checks and the [multiplayer notes](docs/ww2/netplay-compatibility.md)
  for the limits of DirectPlay support.
- [Cross-platform engine fidelity](docs/cross-platform-engine-fidelity.md)
  describes verification strategies across game genres.
