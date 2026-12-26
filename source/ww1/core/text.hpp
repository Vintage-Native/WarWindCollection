// Bitmap text: WW.EXE 0x43fcfc-0x4400fc (docs/ww1/memory-map.md, "Text").
//
// A font is a D3GR resource (RES.001 entries 0xe7-0xfe) whose frame n is the glyph of byte n. Glyphs
// are drawn with 0x413a7c (draw_frame, colour key 0, no save, onto the back buffer) at a cursor of two
// signed 16-bit words; after each glyph the cursor moves by the frame's x offset + width - spacing,
// where spacing is bits 4-7 of the font's D3GR flags.
#pragma once

#include <cstdint>
#include <span>

#include "core/draw.hpp"
#include "core/resources.hpp"

namespace ww1 {

struct TextState {
    std::uint32_t font = 0;   // 0x556984
    std::int16_t x = 0;       // word 0x556980
    std::int16_t y = 0;       // word 0x556982
    std::uint8_t spacing = 0; // 0x556988
};

struct TextTarget {
    Blitter& blitter;
    DrawState& draw;
    const FrameSurface& surfaces;
    Surface8* back_buffer;  // [0x4c2b30]
};

// 0x43fcfc: selects `font` and returns the previous one; font 0 keeps the spacing.
std::uint32_t set_font(const Resources& resources, TextState& text, std::uint32_t font);

// 0x43fd2c: moves the cursor.
inline void move_to(TextState& text, std::int16_t x, std::int16_t y) {
    text.x = x;
    text.y = y;
}

// 0x440008: how far glyph `c` moves the cursor.
std::int32_t glyph_advance(const Resources& resources, const TextState& text, std::uint8_t c);

// 0x43fd54: c is 0x20-0x7f and its glyph has a width.
bool printable(const Resources& resources, const TextState& text, std::uint8_t c);

// The NUL-terminated text at the start of `bytes` (a RES.000 entry or a string), at most `limit` bytes.
// 0x43ff7c / 0x43ff30 (unlimited) and 0x43ffbc (limited): the width of that text.
std::int32_t text_width(const Resources& resources, const TextState& text, std::span<const std::uint8_t> bytes,
                        std::uint32_t limit = 0xffffffffU);

// 0x43fd80: draws glyph c at the cursor and advances it.
void draw_char(const Resources& resources, TextState& text, const TextTarget& target, std::uint8_t c);

// 0x43fe50 / 0x43fddc (unlimited) and 0x43feb8 (limited): draws the text at the cursor.
void draw_text(const Resources& resources, TextState& text, const TextTarget& target,
               std::span<const std::uint8_t> bytes, std::uint32_t limit = 0xffffffffU);

// 0x440074 / 0x440034 (unlimited) and 0x4400ac (limited): the cursor to (left + (box - width) / 2, y),
// rounding down, then draw_text.
void draw_centred(const Resources& resources, TextState& text, const TextTarget& target, std::int32_t left,
                  std::int16_t y, std::int32_t box, std::span<const std::uint8_t> bytes,
                  std::uint32_t limit = 0xffffffffU);

// 0x4401a8 includes both ends of the requested line interval.
enum class LineMode { left, centred, measure };
DrawResult wrapped_lines(const Resources&, TextState&, const TextTarget&, std::span<const std::uint8_t>,
                         LineMode, int first, int last, int x, int y, int height, int width);

// 0x47870b, cinematic message 0x1405. The caller selects RES.001[0xfa]
// on entry to the cinematic handler and restores the old font on exit.
DrawResult draw_movie_caption(const Resources& resources, TextState& text, const TextTarget& target,
                        std::uint32_t message);
}  // namespace ww1
