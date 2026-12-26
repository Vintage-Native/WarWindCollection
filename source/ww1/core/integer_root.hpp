#pragma once
#include <bit>

namespace ww1 {
// 0x44a68c, EAX in and out, plain RET. Build the root one bit at a time.
inline unsigned integer_root(unsigned n) {
    if (n < 2) return n;
    unsigned shift = (std::bit_width(n) - 1) / 2;
    unsigned root = 1u << shift, square = root << shift;
    while (shift) {
        --shift;
        const auto bit = 1u << shift;
        const auto trial = square + ((2 * root + bit) << shift);
        if (trial <= n) {
            root += bit;
            square = trial;
        }
    }
    return root;
}
}  // namespace ww1
