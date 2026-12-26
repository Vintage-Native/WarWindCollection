// Level loading: WW.EXE 0x446a20 up to and including 0x446d08 (docs/ww1/data-formats.md, "Levels").
//
// A level is "WARMAP", dword version 1, then nine blocks (0x444bd4): dword stored record size, dword
// stored count, count records. Record i goes to table + i * stride; bytes past the stored size keep
// what the table held (the "thing", "unit", "house" and "car" readers zero their table first).
//
// After the blocks, 0x446a20 continues with 0x447058 (mission startup, TASKS 2.1), 0x448fe0, the
// file close and, in network games, 0x489ab4. Those are not ported: read_*_level returns
// LevelStatus::continues_unported with next_address 0x447058 when the load itself succeeded.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace ww1 {

// The globals the loader writes, byte-backed at the original sizes; little-endian words.
struct LevelTables {
    std::array<std::uint8_t, 8> base_set{};              // 0x4da4e0 "base set array"
    std::array<std::uint8_t, 8> border_set{};            // 0x4da4f0 "border set array"
    std::array<std::uint8_t, 0x2400 * 2> terrain_map{};  // 0x4d5b78 "terrain map", 96 x 96 words
    std::array<std::uint8_t, 0x9000 * 2> thing_map{};    // 0x4f1f28 "thing map", 192 x 192 words
    std::array<std::uint8_t, 0x800 * 0x7c> things{};     // 0x5044a0 "thing", 2048 x 0x7c
    std::array<std::uint8_t, 0xff * 0x78> units{};       // 0x4ea7a0 "unit", 255 x 0x78
    std::array<std::uint8_t, 200 * 7> houses{};          // 0x503f28 "house", 200 x 7
    std::array<std::uint8_t, 100 * 0x28> cars{};         // 0x4e9800 "car", 100 x 0x28
    std::array<std::uint8_t, 4> end_marker{};            // 0x5440f4 "end marker"
    std::array<std::uint8_t, 0x1a5e> block_5425b8{};     // event queue: 9-byte entries from 1 (0x426ef8)
    std::uint8_t byte_4b3ae4 = 0;  // low byte of the event count dword 0x4b3ae4: 0x446a20 clears only it
    std::uint32_t dword_4b2768 = 0;                      // set in network games (0x446bc6)
};

// 0x41051c's levels: 0 information, 1 warning (Yes/No; No quits), 2 error (Yes/No; Yes quits),
// 3 terminal (always quits). The sink shows the message and returns true when the game quits.
using ErrorSink = std::function<bool(int level, const std::string& message)>;

enum class LevelStatus {
    continues_unported,  // the tables are loaded; the original goes on to next_address
    quit,                // the sink chose to quit (the original exits the process)
    unported,            // the original continues past an error in a way not ported (next_address)
};

struct LevelResult {
    LevelStatus status;
    std::uint32_t next_address;
};

// Campaign: LEVELS.DAT (the whole file) and the 1-based level number (a byte, as in 0x446a20).
LevelResult read_campaign_level(std::span<const std::uint8_t> levels_dat, std::uint8_t level,
                                LevelTables& tables, const ErrorSink& sink);

// Network game ([0x4b66ec] == 1): a whole .LVL file. `level` only appears in error messages.
LevelResult read_network_level(std::span<const std::uint8_t> file, std::uint8_t level, LevelTables& tables,
                               const ErrorSink& sink);

// 0x446d08: marks thing-map cells over terrain whose border set is 6-11 and whose bits 0xfc0 are 0xa80.
void mark_border_things(LevelTables& tables);

}  // namespace ww1
