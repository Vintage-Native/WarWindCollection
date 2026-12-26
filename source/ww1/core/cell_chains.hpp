// Cell chains: WW.EXE 0x423cd0 (membership), 0x4253ec (unlink), 0x425210 (link) and 0x424fa8
// (rebuild a cell from the global thing list) (docs/ww1/memory-map.md, "Cell chains").
// Each cell's thing-map word (0x4f1f28) holds ground bits 0xf800 and the index of its first thing;
// a thing's next is the word at +0x0e. Link and unlink refresh the pass maps (core/pass_maps.hpp).
// checks/ww1/check-chains.py compares them with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/passability.hpp"

namespace ww1 {

// 0x423cd0: EAX thing (or -1 for any), DL x, BL y. With a thing: 1 when it is in the cell's chain and
// covers the cell; with -1: 1 when any member of the chain covers it.
Passage in_cell(const Memory& memory, std::uint32_t thing, std::uint8_t x, std::uint8_t y);

// 0x4253ec: AX thing, DL x, BL y. Takes the thing out of the cell's chain (when it is not found, the
// copy of its next lands in thing 0's), zeroes its next, refreshes the cell's pass maps.
Passage unlink(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing, std::uint8_t x, std::uint8_t y);

// 0x425210: AX thing, DL x, BL y. Types 1, 3, 4 (and 5 of subtype 5) go after the chain's last member
// or its first of type 1, 3 or 4; other types go first. Refreshes the cell's pass maps (the footprint
// maps not for a type-3 thing of subtype 3).
Passage link(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing, std::uint8_t x, std::uint8_t y);

// 0x424fa8: EAX thing, DX x, BX y (words). Rebuilds the cell's chain from the global thing list
// (head [0x4b26d0], next +0x4d): every thing covering the cell, and the given thing, relinked last found first.
Passage rebuild(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing, std::uint16_t x, std::uint16_t y);

}  // namespace ww1
