#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace ww1 {

// One decoder per installed AVI. Empty 00dc chunks bypass the codec.
// Discard the decoder on failure, since partial updates may have been applied.
class Cinepak {
public:
    bool decode(std::span<const std::uint8_t> packet);
    std::span<const std::uint8_t> rgb24() const { return pixels_; }

private:
    using Colour = std::array<std::uint8_t, 3>;
    using Vector = std::array<Colour, 4>;
    using Book = std::array<Vector, 256>;
    struct Strip {
        Book fine, coarse;
    };
    std::array<Strip, 2> strips_{};
    std::array<std::uint8_t, 320 * 240 * 3> pixels_{};
    bool ready_ = false;

    static bool update(Book& book, std::span<const std::uint8_t> data, bool selective);
    bool blocks(int strip, int kind, std::span<const std::uint8_t> data);
};

}  // namespace ww1
