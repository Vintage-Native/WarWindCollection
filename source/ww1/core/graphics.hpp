// D3GR graphics resources (docs/ww1/data-formats.md, "D3GR graphics").
//
// A D3GR entry: a 0x1c-byte header ("D3GR", +0x04 flags, +0x08 frame data start, +0x0c palette offset,
// +0x18 word frame count), then a dword per frame at +0x1c: the frame's offset from the data start.
// A frame: +0x00 dword size, +0x04 dword kind, +0x08 / +0x0a words draw offset x / y, +0x0c word rows,
// +0x0e word bytes per row, then rows x bytes-per-row raw 8-bit pixels at +0x10.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace ww1 {

struct D3GRFrame {
    std::uint32_t size = 0;    // +0x00
    std::uint32_t kind = 0;    // +0x04
    std::uint16_t x = 0;       // +0x08, added unsigned to the draw position (0x413950)
    std::uint16_t y = 0;       // +0x0a (0x413960)
    std::uint16_t height = 0;  // +0x0c: rows (0x41368e -> 0x412dc8 EDX)
    std::uint16_t width = 0;   // +0x0e: bytes per row (0x413692 -> 0x412dc8 EBX)
    std::span<const std::uint8_t> pixels;  // +0x10, height * width bytes, row by row
};

// The word at +0x18.
std::optional<std::uint16_t> d3gr_frame_count(std::span<const std::uint8_t> entry);

// 0x413613-0x41362d (also 0x413725, 0x4138e3): frame `index` of `entry`, or empty when index < 0 or
// index >= the frame count (signed compare against the zero-extended word), or when the frame lies
// outside `entry` (the original would read past it).
std::optional<D3GRFrame> d3gr_frame(std::span<const std::uint8_t> entry, int index);

// 0x41191c: the palette block of a D3GR entry whose flags (+0x04) have bit 0x2000, at entry + [+0x0c]:
// +0 word count, +2 byte first index, RGB triples (6-bit components) from +4.
struct D3GRPalette {
    std::uint16_t count = 0;
    std::uint8_t first = 0;
    std::span<const std::uint8_t> rgb;  // from +4 to the end of the entry
};
std::optional<D3GRPalette> d3gr_palette(std::span<const std::uint8_t> entry);

// The PALETTEENTRY table at 0x4c2140 (256 x {red, green, blue, flags}) that WW.EXE hands to
// IDirectDrawPalette::SetEntries. It persists between palette changes (.bss, zero at start).
class PaletteTable {
public:
    // 0x411748(rgb, first, count): nothing when first < 0, first >= 256 or first + count > 256.
    // Otherwise entries first .. first + count - 1 get each component shifted left by 2 in 8 bits and
    // flags 4 (PC_NOCOLLAPSE); then the reserved entries are overwritten from DGROUP: windowed
    // ([0x4c2bf4] != 0) entries 0-9 (0x4b25aa) and 246-255 (0x4b25d2), full screen entries 0 (0x4b25aa)
    // and 255 (0x4b25f6). Returns whether the table changed (the original then sets the palette).
    bool apply(std::span<const std::uint8_t> rgb, int first, int count, bool windowed);

    // 0x41191c: applies the palette of a D3GR entry; false when it has none (the original returns 1).
    bool apply(std::span<const std::uint8_t> entry, bool windowed);

    const std::array<std::uint8_t, 1024>& entries() const { return entries_; }

private:
    std::array<std::uint8_t, 1024> entries_{};
};

}  // namespace ww1
