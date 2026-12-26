// Carry-over between missions (TASKS 2.1g): a new thing 0x424264, a free house slot 0x44b910, a
// carried item 0x426cfc, restore a carried unit 0x469474, fill the carry-over placeholders 0x469884
// (docs/ww1/memory-map.md, "Carry-over"). checks/ww1/check-carry.py compares them with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/passability.hpp"

namespace ww1 {

class Heap;
// 0x469090, no arguments, plain RET. Recover heroes and the leader from the previous mission.
Passage collect_heroes(Memory& memory);
// 0x4699d4, EAX step 1 or 2047, plain RET. The wrapper returns the resulting selection.
Passage cycle_hero(Memory& memory, unsigned step);
// 0x469aa8, no arguments, plain RET. Add or exchange the live hero with the selected slot.
Passage place_hero(Memory& memory, Heap& heap);

// 0x44b910: the first house 1..199 whose word +0 is 0, then house 200 tested last; 0 when that is
// taken too. Houses: 0x503f28, stride 7; house 200 is the first word of thing 0.
Passage free_house(const Memory& memory);
// 0x424264: AL type: the first thing 1..0x800 of type 0, then thing 0x801 tested last (0 when taken;
// things 0x800 and 0x801 lie past the table, before the event queue). The thing is zeroed, given the
// type and pushed on the global list ([0x4b26d0]; +0x4d next, +0x4b back, thing head's +0x4b set even
// when the head is 0). Type 1 takes a house (0x44b910), types 2 and 8 a unit (0x42d9d4), type 3 a car
// (0x43c664): T.+2 = the slot and the slot's word +0 = the thing. Returns the thing.
Passage new_thing(Memory& memory, std::uint8_t type);
// 0x426cfc: AL subtype, DL x, BL y, CX word: a new type-6 thing (0x424264) with T.+0 = subtype,
// T.+0x19 = word, T.+8 = byte 0x4b3b08[2 subtype], T.+0xa = 0x800100e2, T.+4 = x, T.+6 = y.
// Returns the thing, or 0.
Passage new_item(Memory& memory, std::uint8_t subtype, std::uint8_t x, std::uint8_t y, std::uint16_t word);
// 0x469474: EAX slot, EDX thing, EBX mode: copies a carried unit and thing record over the thing's unit
// (T.+2) and the thing (mode 0: slot k of 0x5e14e0 / 0x5e18a0; otherwise 0x5e1468 / 0x5e1c80), keeps
// T.+2, position and T.+0xe, resets the rest, re-creates the unit's two carried items (U.+0x16, +0x18)
// from the records at 0x5e0ca8 + (2k, 2k+1) 0x7c (otherwise 0x5e0bb0, 0x5e0c2c) when their subtype is
// marked at 0x4b6f64. Mode 0 returns the next slot after `slot` whose dword 0x4b6f40 is set (8 when
// none), otherwise `slot`.
Passage restore_unit(Memory& memory, std::uint32_t slot, std::uint16_t thing, std::uint32_t mode);
// 0x469884: slots 0..7 without a unit (dword 0x4b6f40 clear) before the first with one get their
// U.+0x10 refreshed from the unit type when dword 0x4b6f20 is set; then every thing 1..0x7ff whose
// T.+0x18 is 0x5a..0x64 takes the next slot (0x469474), or, when none is left, is unlinked from its
// cell and erased with its unit (unit < 0xff); then slots with 0x4b6f20 set get carried-item words that
// are not 0 set to 0x801.
Passage place_carried(Memory& memory, std::span<std::uint8_t> maps);
// 0x42c75c (ret 0xc): AL subtype, DL kind, BX word, CL x; stack y, b14, owner (bytes). A new thing of
// that kind (0x424264). Then:
// - T.+0x19 = word and T.+0 = subtype; U.+0x10 and T.+0xa come from the unit type UT[subtype];
// - it is linked into the cell (x, y) (0x425210) while T.+4/+6 are still 0;
// - U.+0x14 = b14, T.+4/+6 = x/y (0x426da4) and T.+0x18 = owner; state 0 (0x42b344);
// - U.+0x23 loses bit 0x1000 and U.+2 = 0; U.+0x13/+0x1b/+0x1c/+0x1d/+0x1e and U.+0xc/+0xe = 0xc0
//   are set on the unit read before any of this, and U.+0x27 = 0xff for class 0xc with UT.+0x12 set;
// - T.+0x10 bit 31 is set for the local player ([0x4b342c]), or with P.+0x72 bit 3 and [0x61254c];
//   otherwise it is cleared;
// - with P.+0x72 bit 5 and class not 0xb..0xd, T.+0xa = UT.+0x13 + 0x2a;
// - the thing is appended to the owner's unit list (P.+0x83/+0x85, links +0x3b/+0x3d) and to class
//   list UT[T.+0].+0 (P.+0x87/+0x89 + 4c, links +0x3f/+0x41).
// Returns 0x424264's EAX. No free thing: a timed message (0x4183cc), reported as unported at 0x42ca94.
Passage create_thing(Memory& memory, std::span<std::uint8_t> maps, std::uint8_t subtype, std::uint8_t kind,
                     std::uint16_t word, std::uint8_t x, std::uint8_t y, std::uint8_t b14, std::uint8_t owner);

}  // namespace ww1
