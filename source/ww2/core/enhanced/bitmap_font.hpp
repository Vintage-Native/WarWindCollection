#pragma once

// Enhanced only: reads one of the game's bitmap fonts (RES.001 0x36c /
// 0x36d and the other D3GR glyph banks drawn by Canvas8::draw_bytes) so the
// Enhanced text renderer can tell where a word lies and how large its
// letters are.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ww2::enhanced {

struct BitmapGlyph {
    int32_t gx = 0, gy = 0, width = 0, height = 0;
    int32_t advance = 0;          // gx + width - spacing, as draw_bytes moves the pen
    std::vector<uint8_t> pixels;  // palette indices, 0 = transparent
    int32_t ink() const;          // nonzero pixels
};

struct BitmapFont {
    int32_t spacing = 0;
    int32_t line_height = 0;      // lowest glyph row
    uint8_t main_colour = 0;      // the colour most used by the glyphs
    std::array<std::optional<BitmapGlyph>, 256> glyphs;

    // The D3GR glyph bank layout read by Canvas8::draw_bytes. Empty glyphs
    // (such as the space) are kept for their advance.
    static std::optional<BitmapFont> parse(std::span<const uint8_t> data);
};

// Windows-1252 byte to Unicode (the game's strings are in this code page).
uint32_t cp1252_to_unicode(uint8_t code);

}  // namespace ww2::enhanced
