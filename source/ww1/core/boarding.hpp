// Boarding and ownership (TASKS 2.1f): seat a unit in a car 0x43c008, take a unit off the map
// 0x43a678, move a thing between players' lists 0x43b89c (docs/ww1/memory-map.md, "Boarding and
// ownership"). checks/ww1/check-boarding.py compares them with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/passability.hpp"

namespace ww1 {

// 0x43ce4c, EAX owner, EDX vehicle or -1, EBX passenger, CL x,
// stack y and reset flag, RET 8. A non-vehicle exit starts at direction 2.
bool place_at_exit(Memory&, std::span<std::uint8_t> maps, unsigned owner, unsigned id,
                   unsigned x, unsigned y, unsigned direction = 2);

// 0x43a678: AX thing (a unit): clears T.+0x10 bit 1; unlinks it from the list through T.+0x47 (back)
// and T.+0x49 (forward) and clears both; a unit in state 0x6b gets T.+0x10 bit 3 cleared, state 0
// (0x42b344) and U.+0x23 bit 12 cleared; then T.+8 = the unit type's +0x11 when the state is 0, 0
// unless it is 2 or 3; then the four pass-map refreshes at its cell.
Passage stow_unit(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing);
// 0x43c008: AX car thing, DX unit thing: unless the car's T.+0x10 has bit 1, the first empty seat
// C[T.+2].+0xc + 2k (2 seats for subtype 4, else 4) takes the unit, 0x43a678 runs on it, the car's
// T.+8 = 1 and the result is 1; otherwise 0.
Passage board(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t car, std::uint16_t unit);
// 0x43b89c: AX thing, DX from, BX to (players, signed words): nothing when from == to. A player
// 0..11 (block 0x544122 + 0x101 p) keeps two lists: head +0x77 / tail +0x79 through T.+0x37 (back)
// and T.+0x39 (forward), and head +0x7b / tail +0x7d through T.+0x3b and T.+0x3d. The thing leaves
// `from`'s lists (when the thing is +0x79, the new tail goes to +0x7d instead), its four links are
// cleared, T.+0x10 bit 31 is set when `to` is the local player [0x4b342c] - 1 or player to-1's byte
// +0x72 has bit 3 and [0x61254c] is set, else cleared, and it is appended to `to`'s lists.
Passage change_owner(Memory& memory, std::uint16_t thing, std::int16_t from, std::int16_t to);

}  // namespace ww1
