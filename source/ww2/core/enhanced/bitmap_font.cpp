#include "core/enhanced/bitmap_font.hpp"

#include <algorithm>

namespace ww2::enhanced {

namespace {

int32_t read_i32(std::span<const uint8_t> b, size_t o) {
    uint32_t v = uint32_t{b[o]} | (uint32_t{b[o + 1]} << 8) | (uint32_t{b[o + 2]} << 16) | (uint32_t{b[o + 3]} << 24);
    return static_cast<int32_t>(v);
}

constexpr uint32_t kCp1252High[32] = {
    0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
    0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178,
};

}  // namespace

int32_t BitmapGlyph::ink() const {
    return static_cast<int32_t>(std::count_if(pixels.begin(), pixels.end(), [](uint8_t v) { return v != 0; }));
}

std::optional<BitmapFont> BitmapFont::parse(std::span<const uint8_t> data) {
    if (data.size() < 28 + 4 * 256) return std::nullopt;
    BitmapFont f;
    f.spacing = static_cast<int32_t>(data[4] >> 4);
    const int32_t frames = read_i32(data, 8);
    std::array<uint32_t, 256> counts{};
    for (int32_t code = 0; code < 256; ++code) {
        const int32_t rel = read_i32(data, 28u + 4u * static_cast<size_t>(code));
        const int64_t fo = int64_t{frames} + rel;
        if (fo < 0 || static_cast<size_t>(fo + 16) > data.size()) continue;
        const size_t o = static_cast<size_t>(fo);
        const int32_t offsets = read_i32(data, o + 8), size = read_i32(data, o + 12);
        BitmapGlyph g;
        g.gx = offsets & 0xffff;
        g.gy = (offsets >> 16) & 0xffff;
        g.width = (size >> 16) & 0xffff;
        g.height = size & 0xffff;
        if (o + 16 + static_cast<size_t>(g.width * g.height) > data.size()) continue;
        g.advance = g.gx + g.width - f.spacing;
        g.pixels.assign(data.begin() + static_cast<ptrdiff_t>(o + 16),
                        data.begin() + static_cast<ptrdiff_t>(o + 16 + static_cast<size_t>(g.width * g.height)));
        for (uint8_t v : g.pixels) if (v) ++counts[v];
        if (g.width * g.height != 0) f.line_height = std::max(f.line_height, g.gy + g.height);
        f.glyphs[static_cast<size_t>(code)] = std::move(g);
    }
    if (f.line_height == 0) return std::nullopt;
    f.main_colour = static_cast<uint8_t>(std::max_element(counts.begin() + 1, counts.end()) - counts.begin());
    return f;
}

uint32_t cp1252_to_unicode(uint8_t code) {
    return code >= 0x80 && code < 0xa0 ? kCp1252High[code - 0x80] : code;
}

}  // namespace ww2::enhanced
