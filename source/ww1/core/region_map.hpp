// The region maps 0x481778 (TASKS 2.1k2a; outline in docs/ww1/region-map-481778.md), called by the pass-map
// rebuild 0x415f1c at 0x416086. It fills:
//   R 0x605dd0 (192 x 192 bytes): the region label of every cell whose ground is not 0xe000 and not
//     0x6000..0xd800, by an 8-connected scanline fill (0x480fc4, 0x480ab0) that never joins water
//     (0xf000) and other ground, stops at depth 200 and merges touching labels (0x480850);
//     [0x61248c] the last label handed out (it sticks at 0xff, and new regions then get 1);
//     [0x612480] whether the fill in progress is water;
//   B 0x5e1dd0 (192 x 192 dwords): the obstacle component of every cell of ground 0xe000, 0x3000,
//     0x3800 or 0x6000..0xd800, by an unbounded 4-connected scanline fill (0x4811f4); [0x612488] the
//     number of components;
//   0x60edd0 (1000 x 14 bytes) the bridge spans from type-4 things (0x47fb80), [0x612484] their count;
// then 0x47f9ac copies a cell's label onto the 2x2 footprint of a type-5 subtype-5 thing standing on
// non-water ground. No rand. The merge list [0x4ba48c] is heap nodes in the original; the port keeps
// the labels in a vector and writes [0x4ba48c] = 0 where the original does.
// Quirks kept: the depth limit leaves cells unlabelled for a later seed; label saturation; the edge
// reads of 0x47fb80 (raw thing-map reads one cell outside the map) and the unchecked writes of
// 0x47f9ac. The obstacle fill recurses without a bound, as the original does (WW.EXE's thread stack
// is 64 KiB; whether a level can overflow it is unknown).
#pragma once

#include <cstdint>

#include "core/passability.hpp"

namespace ww1 {

// 0x47d890: EAX v (signed): 0 below 0, 0xbf above 0xbf.
constexpr std::int32_t clamp_cell(std::int32_t v) { return v < 0 ? 0 : (v > 0xbf ? 0xbf : v); }

// 0x424f48: AX x, DX y (words): 1 when 0x6000 <= ground <= 0xd800. 0x424f08: 1 on ground 0x3000 or
// 0x3800. Neither checks the coordinates.
Passage rough_ground(const Memory& memory, std::uint16_t x, std::uint16_t y);
Passage cliff_ground(const Memory& memory, std::uint16_t x, std::uint16_t y);

// 0x424024: AL type, DL subtype, BL x, CL y (bytes). Ported for type 5 only (the only use here);
// another type is reported unported at 0x4240d7.
Passage typed_thing_at(const Memory& memory, std::uint8_t type, std::uint8_t subtype, std::uint8_t x, std::uint8_t y);

// 0x481778: the whole routine.
Passage build_region_maps(Memory& memory);

// 0x4816a4, EAX x, EDX y, plain RET.
Passage remove_obstacle(Memory& memory, int x, int y);

// 0x47faa8 / 0x47fb14: EAX packed point {word x, word y}. The first bridge span (0x60edd0, count
// [0x612484]) whose box holds the point (record words zero-extended, point sign-extended, signed
// compares) gives its start label S.+8 / end label S.+9; none gives 0 (AL only). Both store the count
// back to [0x612484].
Passage span_start_label(Memory& memory, std::uint32_t point);
Passage span_end_label(Memory& memory, std::uint32_t point);

// 0x4804f4 with 0x48034c: AL a, DL b. 1 when b is reachable from a in the graph of labels 0..N
// (N = [0x61248c]) whose edges are the span pairs (S.+8, S.+9) offered from an end in 1..N: a == b
// gives 1 (0 included), a or b of 0 or above N gives 0. The heap blocks of the original are host
// containers here; no block outlives the call. A span label above N is outside the node array in the
// original and is reported unported (0x480456 / 0x4803b4); the dangling path 0x48047b likewise.
Passage regions_linked(const Memory& memory, std::uint8_t a, std::uint8_t b);

// 0x48198c: EAX x0, EDX y0, EBX x1, ECX y1 (signed dwords). 1 when (x0, y0) reaches (x1, y1) by region
// labels, bridges, a car's surroundings or a type-5 subtype-5 footprint; see
// docs/ww1/site-search-48198c.md section 1.
Passage cells_connected(Memory& memory, std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1);

}  // namespace ww1
