# Target manifest

This manifest identifies the English WW1 executable and data used for
War Wind comparisons. It records the static inspection of the GOG
installation on 2026-12-09. For runtime results, see the
[WW1 task ledger](../../TASKS.md).

## Source

| Item | Value |
|---|---|
| Installer | `setup_war_wind_1.2_(25952).exe` (GOG, Inno Setup data 5.6.2, game ID 1455545518) |
| Installer SHA-256 | `d31c06e89eed9c1cc7e8859ad1bbb023fd5303ac35da109b62840c6e752616d2` |
| Extracted with | `innoextract --language en-US -d gamedata <installer>` (nothing run) |
| Installation used | `gamedata/` (English, git-ignored) |

The installer also carries German and French files; only the English set
is extracted and covered here.

## Executable

| Item | Value | Confidence |
|---|---|---|
| File | `WW.EXE`, 716,288 bytes | verified |
| SHA-256 | `d0c051f219e0b5bb8bb351d306ecaed62690e4a17d214d63f04b41c9ad5c7795` | verified |
| Version | "War Wind version 1.2 DX3" (string in the image); Readme: "Version 1.2 for DirectX 3.0 and KALI", January 10, 1997 | verified |
| Link time stamp | `0x32d55b78` = 1997-01-09 20:56:24 UTC | verified |
| Compiler / runtime | Watcom C/C++32 (runtime string "WATCOM C/C++32 Run-Time system ... 1988-1995"; linker 2.18) | verified |
| Machine / subsystem | i386 (`0x14c`), PE32, Windows GUI | verified |
| Image base | `0x400000` | verified |
| Entry point | RVA `0x9a6b8` (VA `0x49a6b8`) | verified |
| Image size | `0x250000` | verified |
| Relocations | present (`.reloc`, 0xa008 bytes) | verified |
| Registry key | `Software\Strategic Simulations Inc.\War Wind\1.0` | verified (string) |

`python3 -I scripts/ww1/pe_info.py` reprints this section, the sections and the
imports below, with each import's address table slot (VA).

WW1 addresses are virtual addresses (`0x4xxxxx`) unless marked
RVA or file offset.

### Sections

Watcom wrote every section with **VirtualSize 0**. The mapped size is the
raw size rounded up to the 64 KiB section alignment (or up to the next
section). Tools that trust VirtualSize fail on it (`objdump -p` stops at the
import table), so the loader and the probe derive sizes themselves.

| Name | VA | Raw offset | Raw size | Flags | Contents |
|---|---|---|---|---|---|
| `BEGTEXT` | `0x410000` | `0x400` | `0x90c00` | code, exec, read | code |
| `DGROUP` | `0x4b0000` | `0x91000` | `0xac00` | data, read, write | initialised data |
| `.bss` | `0x4c0000` | — | `0x15e000` (virtual) | uninit, read, write | zero-filled globals |
| `.idata` | `0x620000` | `0x9bc00` | `0x1200` | data, read, write | imports |
| `.reloc` | `0x630000` | `0x9ce00` | `0xa200` | data, discardable | base relocations |
| `.rsrc` | `0x640000` | `0xa7000` | `0x7e00` | data, read | network wizard bitmap, dialog templates and icons |

### Imports

| DLL | Functions | What it implies |
|---|---|---|
| `DDRAW.DLL` | `DirectDrawCreate` | 8-bit DirectDraw display |
| `DSOUND.DLL` | `DirectSoundCreate` | sound effects |
| `DPLAYX.DLL` | `DirectPlayCreate`, `DirectPlayEnumerate` | network play (IPX, modem, KALI) |
| `MSVFW32.dll` | `ICOpen`, `ICSendMessage`, `ICClose` | AVI cinematics through Video for Windows codecs |
| `WINMM.dll` | `mciSendCommandA`, `mciSendStringA`, `timeGetTime` | MIDI music (and possibly CD audio) through MCI; frame clock |
| `GDI32.dll` | 15, incl. `BitBlt`, `TextOutA`, `CreatePalette`, `LineTo` | some drawing through GDI |
| `USER32.dll` / `USER32.DLL` | 46 + 2, incl. `DialogBoxParamA`, `SetTimer`, `wsprintfA` | Win32 dialogs, timers |
| `COMCTL32.DLL` | `PropertySheetA` | six-page network setup sheet |
| `comdlg32.dll` | `GetOpenFileNameA`, `GetSaveFileNameA` | save and load through the Windows file dialogs |
| `ADVAPI32.dll` | 5 registry functions | settings in the registry |
| `KERNEL32.dll` / `KERNEL32.DLL` | 29 + 40 | files, memory-mapped files, threads, events |

Two KERNEL32 and two USER32 entries exist (probably the game code and the
Watcom runtime importing separately; **inferred**). Threads (`CreateThread`, `TerminateThread`, events)
are used; find out for what before porting timing.

## Data files

Hashes of the files the first tasks read (SHA-256):

| File | Size | SHA-256 |
|---|---|---|
| `Data/RES.000` | 213 KiB | `c5f5fe217af25714add8b5c5a6a84ac854e215dff6ca5a711b3ccb83bc3faf58` |
| `Data/RES.001` | 10.5 MiB | `5cb2b3e751fce39e5f602802dc48bc4f6117c0c7370d55fb5df87da93610796a` |
| `Data/RES.002` | 19.4 MiB | `81442841b3ae33ea834552d6b2c9fa74ece13273afcabdb6b76d66848c593fcf` |
| `Data/RES.003` | 120 MiB | `4ffdf2e45d1d9ba799825e75a9c0c8ee2765025bcecf5e7a477013a005d2ce14` |
| `Data/RES.004` | 28 MiB | `fcbafed3ad9c084af90e268f31ee7750a8757cd810536a5ef71699962af5d369` |
| `Data/SCENARIO/LEVELS.DAT` | 6.5 MiB | `e4f2f96caad963979b6ff0fbc722f255a680101f7e44c48cb633428509be0a1f` |
| `Data/VIDS.CAP` | 1.9 KiB | `5720cfea3725ee1badcd3eb8d7b75dcc122dabbc3228f76b3f3aad0a0536fc3d` |

Other content:

- `Data/NETWORK/`: `BLANKnn.LVL` / `LEVELnn.LVL` multiplayer maps (166 KiB
  each, magic `WARMAP`) and `TAGnn.WSC` (about 1 KiB each, format unknown).
- `Data/VIDS/`: `OPEN/WWOPEN.AVI`, `OPEN/LOGOS.AVI`, and per race
  (`TH`, `OB`, `EA`, `SH`) `xxNMS.AVI`, `xxNCH.AVI`, `xxGOOD*.AVI`,
  `xxBAD.AVI`. All checked files are Cinepak (`cvid`), 320×240, 15 fps,
  with an audio stream.
- `Data/VIDS.CAP`: subtitle timing, INI style (`[WWOPEN]`,
  `CAPTION = start end text-id ...`), like War Wind II's.
- `Data/MIDI/*.MID`: nine General MIDI tracks.
- `Data/CREDITS.TXT`.
- `SCNEDIT.EXE` (scenario editor) and `Editor/MAPEDIT.EXE` with
  `Editor/Data/RES.000`, `RES.005`: the original editors; useful as format
  references.
- `Dependency Charts.pdf`: the manual's tech trees.

First format observations (static, **inferred**):

- `RES.00n` starts with a 32-bit entry count followed by 32-bit offsets, the
  same layout as War Wind II's RES files (`RES.000`: 0x66e entries).
- `LEVELS.DAT` starts with a count (0x4b = 75) followed by 76 offsets (the
  last is the end), so 75 levels.

## Not part of the original

`ddraw.dll` in the installation root is the GOG DirectDraw wrapper built
with MSVC. Its SHA-256 is
`02086f74b7ba3b46965be61e53d9cd6e01bb7123fdfb5f4ddc316f232dbc5e37`.
This identifies the packaged DLL on disk. Record the loaded DirectDraw
module and its path when capturing the original runtime.
`goggame-*` files, `__redist/`, `commonappdata/`, `tmp/` and `app/` are
installer support files.

The [memory map](memory-map.md#watcom-crt) records the Watcom CRT routine
addresses, RNG state, calling conventions and x87 setup for this image.

## Still to record

- German and French data hashes, if those languages come into scope.

## Deferred Windows runtime reference

The owner deferred TASKS 0.5 on 2026-12-11 and requested static analysis
for the current pass. If a Windows environment becomes available later,
record the VM or physical machine, Windows
version, how `WW.EXE` was launched, the loaded DirectDraw path, display mode,
and the menu steps to reach the chosen mission. Include the mission, faction,
player perspective, and the precise point reached in the mission. Keep the raw
screenshot and any save outside the repository.
