#include "core/text.hpp"

namespace ww1 {
namespace {

std::uint32_t read(std::span<const std::uint8_t> bytes, std::uint64_t at, int size) {
    std::uint32_t value = 0;
    for (int i = 0; i < size; ++i)
        if (at + i < bytes.size()) value |= static_cast<std::uint32_t>(bytes[at + i]) << 8 * i;
    return value;
}

// 0x4119d0(font, c): glyph c's frame record; for c past the frame count (word +0x18) the entry itself.
std::uint64_t frame_record(std::span<const std::uint8_t> font, std::uint8_t c) {
    if (c >= read(font, 0x18, 2)) return 0;  // 0x411a13: the check's error path is NOPs
    return static_cast<std::uint32_t>(read(font, 0x08, 4) + read(font, 0x1c + 4 * c, 4));
}

}  // namespace

std::uint32_t set_font(const Resources& resources, TextState& text, std::uint32_t font) {
    const std::uint32_t previous = text.font;
    text.font = font;
    if (font) text.spacing = static_cast<std::uint8_t>((read(resources.entry(font), 4, 1) >> 4) & 0x0f);
    return previous;
}

std::int32_t glyph_advance(const Resources& resources, const TextState& text, std::uint8_t c) {
    const std::span<const std::uint8_t> font = resources.entry(text.font);
    const std::uint64_t at = frame_record(font, c);
    return static_cast<std::int32_t>(read(font, at + 0x08, 2) + read(font, at + 0x0e, 2)) - text.spacing;
}

bool printable(const Resources& resources, const TextState& text, std::uint8_t c) {
    if (c < 0x20 || c > 0x7f) return false;
    const std::span<const std::uint8_t> font = resources.entry(text.font);
    return read(font, frame_record(font, c) + 0x0e, 2) > 0;
}

std::int32_t text_width(const Resources& resources, const TextState& text, std::span<const std::uint8_t> bytes,
                        std::uint32_t limit) {
    std::int32_t width = 0;
    for (std::size_t i = 0; i < bytes.size() && bytes[i] != 0 && limit != 0; ++i, --limit)
        width += glyph_advance(resources, text, bytes[i]);
    return width;
}

void draw_char(const Resources& resources, TextState& text, const TextTarget& target, std::uint8_t c) {
    draw_frame(target.blitter, target.draw, target.surfaces, resources.entry(text.font), text.font, c, text.x,
               text.y, 0, target.back_buffer, nullptr, 0);  // 0x413a7c
    text.x = static_cast<std::int16_t>(text.x + glyph_advance(resources, text, c));  // 16-bit store
}

void draw_text(const Resources& resources, TextState& text, const TextTarget& target,
               std::span<const std::uint8_t> bytes, std::uint32_t limit) {
    for (std::size_t i = 0; i < bytes.size() && bytes[i] != 0 && limit != 0; ++i, --limit)
        draw_char(resources, text, target, bytes[i]);
}

void draw_centred(const Resources& resources, TextState& text, const TextTarget& target, std::int32_t left,
                  std::int16_t y, std::int32_t box, std::span<const std::uint8_t> bytes, std::uint32_t limit) {
    const std::int32_t width = text_width(resources, text, bytes, limit);
    text.y = y;
    text.x = static_cast<std::int16_t>(left + ((box - width) >> 1));  // sar: rounds down
    draw_text(resources, text, target, bytes, limit);
}

DrawResult wrapped_lines(const Resources& resources, TextState& text, const TextTarget& target,
                         std::span<const std::uint8_t> bytes, LineMode mode, int first, int last,
                         int x, int y, int height, int box) {
    if (bytes.empty() || !bytes.front()) return {};
    int count = 0;
    std::size_t start = 0;
    for (int line = 0; line <= last; ++line) {
        std::size_t end = start;
        int width = 0;
        for (;;) {
            const auto word = end;
            while (end < bytes.size() && bytes[end] > 1 && bytes[end] != ' ') {
                width += glyph_advance(resources, text, bytes[end]);
                ++end;
            }
            // 0x440335 backs up to the separator before the overflowing word.
            if (width > box) {
                if (word == start) return {0, 0x440335};
                end = word - 1;
                break;
            }
            if (end == bytes.size() || bytes[end] != ' ') break;
            width += glyph_advance(resources, text, bytes[end++]);
        }
        if (line >= first) {
            const auto row = bytes.subspan(start, end - start);
            if (mode == LineMode::centred)
                draw_centred(resources, text, target, x, static_cast<std::int16_t>(y), box, row);
            else if (mode == LineMode::left) {
                move_to(text, x, y);
                draw_text(resources, text, target, row);
            }
            ++count;
            y += height;
        }
        if (end == bytes.size() || !bytes[end]) break;
        start = end + 1;
        if (bytes[end] == ' ')
            while (start < bytes.size() && bytes[start] == ' ') ++start;
    }
    return {count, 0};
}

DrawResult draw_movie_caption(const Resources& resources, TextState& text, const TextTarget& target,
                        std::uint32_t message) {
    const auto bytes = resources.entry(resource_id(0, 0x2ea + message));
    const auto lines = wrapped_lines(resources, text, target, bytes, LineMode::centred, 0, 99, 10, 400, 20, 620);
    return {lines.unported ? 0 : 1, lines.unported};
}

}  // namespace ww1
