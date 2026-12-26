#pragma once

// Enhanced: the text cells EnhancedText keeps for each canvas, one per pixel.
//
// For each glyph Canvas8::draw_bytes draws, every pixel of the glyph's cell
// (its advance by the line height) records the font, the character and the
// pixel's place in the cell; the pixels of the glyph's shape are flagged as
// ink and keep both the index drawn there and the index they replaced. The
// CanvasObserver hooks zero the cells under every later write, so the cells
// say which part of each glyph is still visible. An ink pixel whose canvas
// index no longer matches was overwritten without a hook and is dropped.
//
// Text the bitmap font cannot draw (a translation outside code page 1252)
// is a run: nothing is drawn on the canvas, and its cells (its measured
// width by the line height) record the run (EnhancedText's id for the
// string, font and colour) and the pixel's place in it. Runs have no ink.

#include <cstdint>

namespace ww2::text_cell {

// Layout (0 = no text):
//   bit 63     present
//   bits 56-62 font slot (EnhancedText's id for the glyph bank)
//   bits 48-55 character code
//   bits 42-47 column from the glyph's pen position
//   bits 36-41 row from the top of the line
//   bit 35     ink: a pixel of the glyph's shape (otherwise only its cell)
//   bit 34     under the pointer: drawn over, but the text stays whole
//   bit 33     run (then bits 42-55 are the column from the run's start
//              and bits 16-32 the run id)
//   bits 8-15  for ink, the palette index drawn
//   bits 0-7   for ink, the palette index that was under it
constexpr uint64_t kPresent = uint64_t{1} << 63;
constexpr uint64_t kInk = uint64_t{1} << 35;
constexpr uint64_t kPointer = uint64_t{1} << 34;
constexpr uint64_t kRun = uint64_t{1} << 33;
constexpr uint32_t kMaxRun = 0x1ffff;
constexpr int32_t kMaxRunWidth = 0x3fff;

constexpr uint64_t make(uint32_t slot, uint32_t code, uint32_t col, uint32_t row) {
    return kPresent | (uint64_t{slot & 0x7fu} << 56) | (uint64_t{code & 0xffu} << 48) |
           (uint64_t{col & 0x3fu} << 42) | (uint64_t{row & 0x3fu} << 36);
}
constexpr uint64_t make_ink(uint32_t slot, uint32_t code, uint32_t col, uint32_t row, uint8_t drawn, uint8_t under) {
    return make(slot, code, col, row) | kInk | (uint64_t{drawn} << 8) | under;
}
constexpr uint64_t make_run(uint32_t slot, uint32_t run, uint32_t col, uint32_t row) {
    return kPresent | kRun | (uint64_t{slot & 0x7fu} << 56) | (uint64_t{col & 0x3fffu} << 42) |
           (uint64_t{row & 0x3fu} << 36) | (uint64_t{run & kMaxRun} << 16);
}
constexpr bool present(uint64_t c) { return (c & kPresent) != 0; }
constexpr bool is_run(uint64_t c) { return (c & (kPresent | kRun)) == (kPresent | kRun); }
constexpr uint32_t run(uint64_t c) { return static_cast<uint32_t>(c >> 16) & kMaxRun; }
constexpr int32_t run_col(uint64_t c) { return static_cast<int32_t>((c >> 42) & 0x3fffu); }
constexpr bool ink(uint64_t c) { return (c & (kPresent | kInk)) == (kPresent | kInk); }
constexpr bool pointer(uint64_t c) { return (c & kPointer) != 0; }
constexpr uint32_t slot(uint64_t c) { return static_cast<uint32_t>(c >> 56) & 0x7fu; }
constexpr uint32_t code(uint64_t c) { return static_cast<uint32_t>(c >> 48) & 0xffu; }
constexpr int32_t col(uint64_t c) { return static_cast<int32_t>((c >> 42) & 0x3fu); }
constexpr int32_t row(uint64_t c) { return static_cast<int32_t>((c >> 36) & 0x3fu); }
constexpr uint8_t drawn(uint64_t c) { return static_cast<uint8_t>(c >> 8); }
constexpr uint8_t under(uint64_t c) { return static_cast<uint8_t>(c); }
constexpr uint64_t with_colours(uint64_t c, uint8_t drawn_index, uint8_t under_index) {
    return (c & ~uint64_t{0xffff}) | (uint64_t{drawn_index} << 8) | under_index;
}

}  // namespace ww2::text_cell
