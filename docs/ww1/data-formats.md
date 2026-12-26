# War Wind data formats

Formats of the data files `WW.EXE` 1.2 (SHA-256 `d0c051f2…7795`) reads, as
established from its code. Hashes of the files: `docs/ww1/target-manifest.md`.
Confidence: **verified** (code read and, where stated, a differential check),
**inferred**, **unknown**.

## RES archives (`RES.000`–`RES.014`)

**Verified** (code and `checks/ww1/check-resources.py`, 2026-12-10, all five
archives of the GOG installation).

- The game opens `RES.000` to `RES.014` (`"RES.%03d"`, 15 slots;
  `0x4108d4`, `0x4107b8`), each one that exists (`0x4107e5`: a missing file
  leaves the slot closed). It first looks for the name as given, then under
  the CD path `[0x4b2718]` (`0x4105b0`). The installation has `RES.000`–`RES.004`.
- Each file is mapped whole (`CreateFileA`, `GetFileSize`,
  `CreateFileMappingA`, `MapViewOfFile`). Slot `n` is `0x14` bytes at
  `0x4c29f4 + 0x14·n`: `+0x00` file handle, `+0x04` mapping handle, `+0x08`
  the file's first dword, `+0x0c` the view, `+0x10` the view + 4.
- File layout: a little-endian dword **count**, then a dword **offset** per
  entry (from the start of the file). Entries have no stored size.
- A **resource ID** is `archive << 16 | index` (`0x410934`: archive = bits
  16–30, index = bits 0–15). `0x41094c(id)` (169 callers) returns
  `view + table[index]`. It checks neither that the archive is open nor that
  `index` < count: an index past the table reads the entry data that follows
  it as an offset (the check covers two such indexes per archive).

| File | Count | Contents (inferred from entry magic) |
|---|---|---|
| `RES.000` | 1646 | NUL-terminated strings (the first is `"Did you select units?"`) |
| `RES.001` | 277 | `D3GR` graphics (276), one 65,536-byte table (entry 2); entries `0xe7`–`0xfe` are fonts (frame n = byte n) |
| `RES.002` | 497 | `RIFF`/`WAVE` sounds |
| `RES.003` | 17 | `RIFF`/`WAVE` (long: music or speech, 6–14 MB each) |
| `RES.004` | 95 | `D3GR` graphics, including 640×480 screens (307,248 bytes) |

In `RES.001`, `RES.002`, `RES.003` and `RES.004` the table has one more
dword than the count, equal to the file size; `RES.000`'s does not. The game
never reads that dword through `0x41094c` unless asked for index = count.

## D3GR graphics

Entries in `RES.001` and `RES.004` starting `"D3GR"`. **Verified** where a
check is named (2026-12-10); offsets are from the start of the entry.

| Offset | Size | Field | Evidence |
|---|---|---|---|
| `+0x00` | 4 | `"D3GR"` (never tested by the code found so far) | data |
| `+0x04` | 4 | flags: `0x2000` palette present (`0x411923`); `0x1000` a per-frame word table at `+[+0x10]` (`0x411998`–`0x4119c6`, read as two bytes per frame); `0x8000` gives the frame surfaces `DDSCAPS_SYSTEMMEMORY` (`0x413668`, caps `0x840` observed); `0x10000` sets draw flag `0x4000` (`0x413675`). Values in the data: `0x1`, `0x11`, `0x1001`, `0x2001`, `0x8001` | code |
| `+0x08` | 4 | frame data start | `0x413625`, check-d3gr-frames |
| `+0x0c` | 4 | palette block offset (with flag `0x2000`) | `0x411929`, check-palette |
| `+0x10` | 4 | per-frame word table offset (with flag `0x1000`) | `0x4119ac` (meaning unknown) |
| `+0x18` | 2 | frame count (zero-extended; palettes have 0) | `0x413617` |
| `+0x1c` | 4·count | per frame: offset from the frame data start | `0x413628` |

**Frame lookup** (`0x413613`, `0x413725`, `0x4138e3`): frame `i` exists
when `0 ≤ i < count` (signed compare); it is at
`entry + [+0x08] + [+0x1c + 4i]` (32-bit sum).

**Frame**, **verified** by `checks/ww1/check-d3gr-frames.py` (18 frames, pixel
exact):

| Offset | Size | Field |
|---|---|---|
| `+0x00` | 4 | size = `0x10` + rows × bytes per row (every frame of both archives) |
| `+0x04` | 4 | kind: 1 or 2 in the data (meaning unknown) |
| `+0x08` | 2 | x offset, added unsigned to the draw position (`0x413950`) |
| `+0x0a` | 2 | y offset (`0x413960`) |
| `+0x0c` | 2 | **rows** (height) |
| `+0x0e` | 2 | **bytes per row** (width) |
| `+0x10` | rows × width | raw 8-bit pixels, row by row, no compression |

Every frame in `RES.001` (11,572) and `RES.004` (381) is stored raw.
`0x4135e4` makes a DirectDraw surface per frame (description flags `0x6`,
caps `0x40` or `0x840`, the frame's width and height) and `0x412dc8` copies
the rows into it through the surface pitch.

**Palette block** (flag `0x2000`), **verified** by `checks/ww1/check-palette.py`
(all 12 palettes, windowed and full screen): `+0` word count, `+2` byte first
index, `+4` count RGB triples of 6-bit components. `0x41191c(id)` passes them
to `0x411748(rgb, first, count)`, which:

1. does nothing when `first < 0`, `first ≥ 256` or `first + count > 256`;
2. writes PALETTEENTRY `first + i` of the table at `0x4c2140` as each
   component shifted left by 2 **in 8 bits** (values above 63 lose their top
   bits; not `×255/63`), flags `4` (`PC_NOCOLLAPSE`);
3. overwrites the reserved entries from DGROUP: windowed (`[0x4c2bf4]` ≠ 0)
   entries 0–9 from `0x4b25aa` and 246–255 from `0x4b25d2` (the Windows static
   colours, with 8, 9, 246 and 247 black); full screen entry 0 (black) and
   255 (white, `0x4b25f6`); this also happens when `count` is 0;
4. sets the 256 entries on the palette `[0x4c2c00]` (`SetEntries`) or creates
   it (`CreatePalette`, then `SetPalette` on `[0x4c2c04]`).

Entries outside the range keep their previous values. `0x41191c` returns 0
after applying and 1 when the entry has no palette.

Observed pairing (by eye): `RES.004[19]` (a 640×480 picture) is right under
the palette `RES.004[15]`. Which screen uses which palette is set by the
screen handlers (unknown).

## Levels: `SCENARIO/LEVELS.DAT` and `.LVL`

**Verified** by `checks/ww1/check-level.py` (the original loader `0x446a20`
against `ww1::read_*_level`, all 146 levels byte for byte) and by
`scripts/ww1/survey_levels.py`, which parses all 40 campaign levels and all
106 `NETWORK/*.LVL` files to their exact end (2026-12-10). Field meanings
inside the records: TASKS 1.2.

**`LEVELS.DAT`**: dword count (75), then count + 1 dword offsets (the last is
the file size). `0x446a20(level, name)` (`level` 1-based, a byte) reads the
count, stops with `"Scenario number too high (%d)"` when `level` > count,
seeks to `4·level` (`fseek(4·level − 4, SEEK_CUR)` after the count), reads
the offset and seeks there. In network games (`[0x4b66ec]` = 1) it opens the
named `.LVL` file instead. 35 entries (29–51, 53, 54, 57, 58, 60, 62, 65,
67–69, 71, 74) hold `"EMPTY\r\n"` instead of a level.

**Level** (a `LEVELS.DAT` entry or a whole `.LVL` file):

1. `0x444920`: 6 bytes `"WARMAP"` (`"File tag does not match…"` otherwise,
   level 1: a warning) and dword version 1 (`"Map versions do not sync…"`).
2. Nine blocks, each read by `0x444bd4(file, table, stride, max count; name)`:
   dword stored record size, dword stored count, then count records of the
   stored size. Size > stride or count > max stops with `"%s size too
   large"`. Record `i` goes to `table + i·stride`; each table is zeroed
   first, so bytes past the stored size stay 0.

| Reader | Table | Stride | Max | Stored (all files) | Name in the code (`0x444bd4` messages) |
|---|---|---|---|---|---|
| `0x444dbc` | `0x4da4e0` | 1 | 8 | 1 × 8 | `"base set array"` |
| `0x444dbc` | `0x4da4f0` | 1 | 8 | 1 × 8 | `"border set array"` |
| `0x444e3c` | `0x4d5b78` | 2 | `0x2400` | 2 × 9,216 | `"terrain map"` (96 × 96 words?) |
| `0x444efc` | `0x4f1f28` | 2 | `0x9000` | 2 × 36,864 | `"thing map"` (192 × 192 words?) |
| `0x444f3c` | `0x5044a0` | `0x7c` | `0x800` | 32 × 2,048 | `"thing"`: the entity table (2,048 records; the first 32 bytes are stored) |
| `0x444fa0` | `0x4ea7a0` | `0x78` | 255 | 40 × 255 | `"unit"` |
| `0x445004` | `0x503f28` | 7 | 200 | 6 × 50 | `"house"` |
| `0x445068` | `0x4e9800` | `0x28` | 100 | 27 × 100 | `"car"` |
| `0x44516c` | `0x5440f4` | 4 | 1 | 4 × 1 | `"end marker"` |

Then `0x446a20` zeroes `0x1a5e` bytes at `0x5425b8` and `[0x4b3ae4]`; in
network games sets `[0x4b2768]` from entity 0's first byte; **zeroes entity
0** (`0x7c` bytes at `0x5044a0`); and calls `0x446d08`, `0x447058`,
`0x448fe0`, closes the file (`0x49b0a0`) and, in network games,
`0x489ab4([0x542530])`. The writer (`"LEVEL%02d.LVL"`, `"wb"`, `0x4449bc`
…, block writer `0x444b28`) writes the same layout.

## Network scenarios: `NETWORK/TAGnn.WSC`

**Verified** (read: `0x486bfa`–`0x487654`; 39 files). INI files found with
`FindFirstFileA("network\\*.wsc")` and read with `GetPrivateProfileStringA`
/ `GetPrivateProfileIntA`:

| Section | Keys (default when given in code) |
|---|---|
| `[General]` | `Title`, `GameType`, `Victory`, `Duration`, `Author` (`"(no author)"`), `Description` (`"No description available."`), `MapPath` (`"data\\network\\level50.lvl"`) |
| `[Players]` | `Name1`–`Name8`, `Type1`–`Type8`, `Race1`–`Race8` (defaults `"Player 1"`…) |
| `[Alliances]`, `[Resources]`, `[Influences]` | `Player1`–`Player8` |
| `[AI]` | `Production1`–`Production8`, `Stance1`–`Stance8` |

Value meanings: TASKS 6.5 (network play is deferred).

## Cinepak in the installed AVI files

**Verified against the installed files and FFmpeg RGB24 output.**
The 63 movies have 17,231 nonempty 00dc packets and 2,379 empty
ones. The latter do not advance the codec. Each nonempty packet
starts with one flag byte, a big-endian 24-bit total length and
three big-endian words for width 320, height 240 and strip count 2.
Each strip covers the next 120 rows. The second strip inherits the
first strip's books when the frame flag is zero. Otherwise each
strip retains its own previous books.

Chunks 0x2000 and 0x2200 supply fine and coarse vectors. Chunks
0x2100 and 0x2300 selectively replace them via interleaved 32-bit
MSB-first masks. Each vector holds four luma bytes and signed U,V.
RGB conversion clamps Y+2V, Y−trunc(U/2)−V and Y+2U. Block chunks
0x3000 select fine or coarse coding per 4×4 block. 0x3100 also
signals unchanged blocks and 0x3200 uses only coarse vectors.
Some block chunks end with one alignment byte. The independent
check uses FFmpeg passthrough timestamps and hashes packed top-down
RGB24 rows. The Windows codec's indexed output remains **unknown**.

## Cinematic captions: `VIDS.CAP`

**Verified** in part (read: `0x4124a4`–`0x412657`). An INI file found with
`0x4105b0("vids.cap")`; for a video the game reads key `CAPTION` of the
section named after the video (`[WWOPEN]`, `[TH1MS]`, …) into a `0x200`
buffer (default `"x"`) and splits it on spaces (`0x49a589`, `strtok`
**inferred**). The verified triples are zero-based first frame, inclusive
last frame and message ID. The handler selects RES.000 entry 0x2ea
plus the ID. See `docs/ww1/memory-map.md` for the additional dispatch
on token exhaustion and the effect of empty video chunks.

## Not surveyed

The editors (`SCNEDIT.EXE`, `Editor/MAPEDIT.EXE`) were not used yet; they
may name the level fields (TASKS 1.2).

## Setup dialog templates in WW.EXE

**Verified** for the 1.2 DX3 build. `source/ww1/core/dialog.cpp` uses
`ExeImage` to read the resource section at 0x640000 (size 0x7e00).
The directory path is type 5, numeric template ID, language 0.
Directory offsets are section-relative. Leaf data addresses are RVAs
relative to image base 0x400000. Templates 100–105 and 107 contain
68 controls in total. There is no template 106.

Each standard header gives style, extended style, control count, and
four signed 16-bit dialog units. Menu, window class and title follow.
Variable fields use NUL-terminated UTF-16LE or 0xffff and an ordinal.
Style bit 0x40 adds point size and typeface. Each control starts on
a four-byte boundary and gives style, extended style, rectangle, ID,
class, title and a zero creation-data length. The reader preserves
the original order and caption tokens for subsequent localization.

`python3 -I checks/ww1/check-dialogs.py --list` prints the independently
decoded fields and per-template CRCs used in `--verify-diff`. The CRC
input uses little-endian DWORDs for numbers, text lengths and UTF-16
units. Ordinals carry bit 31. Padding and file offsets are excluded.
