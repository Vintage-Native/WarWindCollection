// The straight-line walk cost 0x4820a8 (TASKS 2.1k5c; outline docs/ww1/site-search-48198c.md sections 4
// and 5), called by the AI site choice 0x44b4ec, with what it calls: the direction 0x427970 and its
// step table 0x4b3ac4, the mover's passability switch 0x482024 (0x43cae4 for cars and subtype-4 units,
// else 0x425568), the step cost 0x47d4e8 (x87 sqrt scaled by the double at 0x4b1944, chopped, then the
// ground and mover classes) and the ground test 0x424e94. Points are packed {word x, word y}.
#pragma once

#include <cstdint>

#include "core/passability.hpp"

namespace ww1 {

// 0x427970: EAX -> a, EDX -> b (both non-null here): AL 0..7, the direction from a to b (0 north, 1
// north-east, ... 7 north-west; equal points give 0). Signed 16-bit compares.
std::uint8_t direction_to(std::uint32_t a, std::uint32_t b);

// 0x424e94: AX x, DX y (words, unchecked): 1 when the thing-map ground code is 0x1000..0x2800 or
// 0x4000..0x5800.
Passage middle_ground(const Memory& memory, std::uint16_t x, std::uint16_t y);

// 0x482024: AX mover (sign-extended), EDX -> point, BL flag: byte T[mover].+1 of 3, or 2 with subtype
// 4, asks 0x43cae4 (byte coordinates), anything else 0x425568.
Passage passable_for(const Memory& memory, std::int16_t mover, std::uint32_t point, std::uint8_t flag);

std::int32_t route_distance(const Memory&, std::uint32_t from, std::uint32_t to);

// 0x47d4e8: EAX p0, EDX p1, EBX mover (dword): the cost of the step from p0 to p1.
Passage step_cost(const Memory& memory, std::uint32_t p0, std::uint32_t p1, std::uint32_t mover);

// 0x4820a8: EAX mover (dword), EDX from, EBX to: the summed step costs of the straight walk from `from`
// to `to` (the start cell untested, `to` included), or 0 when a step is blocked.
Passage walk_cost(const Memory& memory, std::uint32_t mover, std::uint32_t from, std::uint32_t to);

}  // namespace ww1
