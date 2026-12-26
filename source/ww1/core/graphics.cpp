#include "core/graphics.hpp"

#include <algorithm>
#include <iterator>

namespace ww1 {
namespace {

std::optional<std::uint32_t> dword(std::span<const std::uint8_t> d, std::uint64_t at) {
    if (at + 4 > d.size()) return std::nullopt;
    return static_cast<std::uint32_t>(d[at]) | static_cast<std::uint32_t>(d[at + 1]) << 8 |
           static_cast<std::uint32_t>(d[at + 2]) << 16 | static_cast<std::uint32_t>(d[at + 3]) << 24;
}

std::optional<std::uint16_t> word(std::span<const std::uint8_t> d, std::uint64_t at) {
    if (at + 2 > d.size()) return std::nullopt;
    return static_cast<std::uint16_t>(d[at] | d[at + 1] << 8);
}

}  // namespace

std::optional<std::uint16_t> d3gr_frame_count(std::span<const std::uint8_t> entry) { return word(entry, 0x18); }

std::optional<D3GRFrame> d3gr_frame(std::span<const std::uint8_t> entry, int index) {
    const std::optional<std::uint16_t> count = d3gr_frame_count(entry);
    if (!count || index < 0 || index >= static_cast<int>(*count)) return std::nullopt;
    const std::optional<std::uint32_t> start = dword(entry, 0x08);
    const std::optional<std::uint32_t> offset = dword(entry, 0x1c + 4 * static_cast<std::uint64_t>(index));
    if (!start || !offset) return std::nullopt;
    // 0x413623-0x41362d: entry + [entry+8] + [entry+0x1c+4*index], 32-bit wrap.
    const std::uint64_t at = static_cast<std::uint32_t>(*start + *offset);
    D3GRFrame f;
    const auto size = dword(entry, at);
    const auto kind = dword(entry, at + 4);
    const auto x = word(entry, at + 8);
    const auto y = word(entry, at + 10);
    const auto height = word(entry, at + 12);
    const auto width = word(entry, at + 14);
    if (!size || !kind || !x || !y || !height || !width) return std::nullopt;
    const std::uint64_t bytes = static_cast<std::uint64_t>(*height) * *width;
    if (at + 16 + bytes > entry.size()) return std::nullopt;
    f.size = *size;
    f.kind = *kind;
    f.x = *x;
    f.y = *y;
    f.height = *height;
    f.width = *width;
    f.pixels = entry.subspan(at + 16, bytes);
    return f;
}

std::optional<D3GRPalette> d3gr_palette(std::span<const std::uint8_t> entry) {
    if (entry.size() < 0x10 || !(entry[5] & 0x20)) return std::nullopt;  // 0x411923
    const std::optional<std::uint32_t> offset = dword(entry, 0x0c);        // 0x411929
    if (!offset || std::uint64_t{*offset} + 4 > entry.size()) return std::nullopt;
    D3GRPalette p;
    p.count = *word(entry, *offset);    // 0x411939
    p.first = entry[*offset + 2];       // 0x41193d
    p.rgb = entry.subspan(*offset + 4);  // 0x411932
    return p;
}

namespace {

// DGROUP 0x4b25aa (entries 0-9), 0x4b25d2 (entries 246-255), 0x4b25f6 (entry 255, full screen):
// red, green, blue, flags.
constexpr std::uint8_t kLowEntries[40] = {
    0, 0, 0, 0,   128, 0, 0, 0,   0, 128, 0, 0,   128, 128, 0, 0,   0, 0, 128, 0,
    128, 0, 128, 0,   0, 128, 128, 0,   192, 192, 192, 0,   0, 0, 0, 0,   0, 0, 0, 0};
constexpr std::uint8_t kHighEntries[40] = {
    0, 0, 0, 0,   0, 0, 0, 0,   128, 128, 128, 0,   255, 0, 0, 0,   0, 255, 0, 0,
    255, 255, 0, 0,   0, 0, 255, 0,   255, 0, 255, 0,   0, 255, 255, 0,   255, 255, 255, 0};
constexpr std::uint8_t kLastEntry[4] = {255, 255, 255, 0};

}  // namespace

bool PaletteTable::apply(std::span<const std::uint8_t> rgb, int first, int count, bool windowed) {
    if (first < 0 || first >= 0x100 || first + count > 0x100) return false;  // 0x41174f-0x41176b
    for (int i = 0; i < count; ++i) {                                         // 0x411771-0x4117bc
        for (int c = 0; c < 3; ++c) {
            const std::size_t at = 3 * static_cast<std::size_t>(i) + c;
            const std::uint8_t v = at < rgb.size() ? rgb[at] : 0;
            entries_[4 * (first + i) + c] = static_cast<std::uint8_t>(v << 2);
        }
        entries_[4 * (first + i) + 3] = 4;
    }
    if (windowed) {  // 0x4117be-0x4117f5
        std::copy(std::begin(kLowEntries), std::end(kLowEntries), entries_.begin());
        std::copy(std::begin(kHighEntries), std::end(kHighEntries), entries_.begin() + 4 * 246);
    } else {         // 0x4117f7-0x411834
        std::copy(kLowEntries, kLowEntries + 4, entries_.begin());
        std::copy(std::begin(kLastEntry), std::end(kLastEntry), entries_.begin() + 4 * 255);
    }
    return true;
}

bool PaletteTable::apply(std::span<const std::uint8_t> entry, bool windowed) {
    const std::optional<D3GRPalette> p = d3gr_palette(entry);
    if (!p) return false;
    apply(p->rgb, p->first, p->count, windowed);
    return true;
}

}  // namespace ww1
