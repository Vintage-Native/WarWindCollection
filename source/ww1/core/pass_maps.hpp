// The passability bitmaps: WW.EXE 0x416098, 0x416150, 0x4165bc, 0x416a28 (docs/ww1/memory-map.md,
// "Passability"). Four 192 x 192 bit maps, bit y*192 + x, MSB first (mask table 0x4b48b4):
//   0x57a990 mover -6, 0x57bb90 mover -3, 0x57cd90 mover -1, 0x57df90 mover -2.
// The -1 map holds each cell's own result; the others hold whether a 2x2 footprint whose top-left
// corner is the cell can be entered. checks/ww1/check-pass-maps.py compares them with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/passability.hpp"

namespace ww1 {

constexpr std::uint32_t kPassMaps = 0x57a990;  // the four maps, 0x1200 bytes each, in address order
constexpr std::size_t kPassMapsSize = 4 * 0x1200;

enum class FootprintMap : std::uint32_t {
    mover_minus6 = 0x57a990,  // 0x416150
    mover_minus2 = 0x57df90,  // 0x4165bc
    mover_minus3 = 0x57bb90,  // 0x416a28
};

// 0x427cb4, EAX signed column, EDX signed row, plain RET.
void reserve_endpoint(const Memory&, std::span<std::uint8_t> maps, int col, int row);

// 0x427e60, EAX signed column, EDX signed row, plain RET.
void release_endpoint(const Memory&, std::span<std::uint8_t> maps, int col, int row);

// 0x416098: EAX {word x, word y}. Sets or clears the cell's bit in 0x57cd90 from passable(-1, flag 1).
// `maps` is the 0x4800 bytes at 0x57a990. `memory` must map what passable reads and the mask table.
// A write outside the maps is reported as unported at its instruction.
Passage refresh_cell(const Memory& memory, std::span<std::uint8_t> maps, std::int16_t x, std::int16_t y);

// 0x416150 / 0x4165bc / 0x416a28 (one routine with three movers and maps): when the cell is blocked,
// clear the bits of the four footprints that cover it; when it is open, set the bit of each of those
// footprints whose other three cells are open (a footprint that is not open keeps its bit).
Passage refresh_footprints(const Memory& memory, std::span<std::uint8_t> maps, FootprintMap map, std::int16_t x,
                           std::int16_t y);

// 0x43cae4: SI mover (word), DL x, BL y (bytes), CL flag. Counts the open cells (0x425568) of the 2x2
// footprint (x..x+1, y..y+1, words, so x + 1 can be 192). For movers -2 and -5 and things whose
// byte +0 (the subtype, not the type) is 1, it also walks each cell's chain: a house or unit there
// gives 0, a car other than the mover is counted, and ground 0x3000, 0x3800, 0x6000..0xd800 and
// 0xe000 give 0. Then: mover -1 and -2 need all four cells; -5 gives 1 for two or three open cells
// (four gives 0); otherwise it reads byte +0 of T[mover] again (for a negative mover a byte before
// the table): when 1, no counted car and two open cells; otherwise four.
Passage footprint_open(const Memory& memory, std::int16_t mover, std::uint8_t x, std::uint8_t y, std::uint8_t flag);

// 0x415f1c: clears the four maps, then for y, x in 0..191 sets the bits of 0x57cd90 from
// 0x425568(-1, flag 1), 0x57a990 from 0x43cae4(-6), 0x57df90 from 0x43cae4(-2) and 0x57bb90 from
// 0x43cae4(-3), all with flag 0; then the region maps 0x481778 (core/region_map.hpp).
Passage rebuild_pass_maps(Memory& memory, std::span<std::uint8_t> maps);

}  // namespace ww1
