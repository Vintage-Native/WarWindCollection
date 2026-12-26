#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ww2 {

// Row-major slots A–P, one page per block of sixteen.
// -1 is empty. Shared slots resolve against the selection's command mask.
inline constexpr std::array<int, 32> enhanced_action_layout{
    28, 29, 30, 31,
     0,  2, 22,  1,
    23, 15, 18,  4,
     3, 19, -1, -1,

     7,  8,  9, -1,
    12, -1, 16, -1,
    -1, 20, 21, -1,
    24, 25, 26, 27,
};

constexpr int enhanced_action_id(int page, int slot, uint32_t available) {
    if (page == 0) {
        if (slot == 9 && !(available & (1u << 15))) return 13;
        if (slot == 11 && (available & (1u << 5))) return 5;
        if (slot == 12 && (available & (1u << 11))) return 11;
    } else if (page == 1 && slot == 5 && (available & (1u << 15))) {
        return 13;
    }
    return enhanced_action_layout[static_cast<std::size_t>(page * 16 + slot)];
}

} // namespace ww2
