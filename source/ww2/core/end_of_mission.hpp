#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ww2 {

struct PanelTile {
    int32_t frame = 0;
    int32_t x = 0;
    int32_t y = 0;
    bool operator==(const PanelTile&) const = default;
};

struct TextDraw {
    enum class Kind { Cursor, Text };
    Kind kind = Kind::Cursor;
    int32_t a = 0; // x or start
    int32_t b = 0; // y or count

    static TextDraw cursor(int32_t x, int32_t y) { return TextDraw{Kind::Cursor, x, y}; }
    static TextDraw text(int32_t start, int32_t count) { return TextDraw{Kind::Text, start, count}; }
    bool operator==(const TextDraw&) const = default;
};

struct ScreenLayout {
    static std::vector<PanelTile> stone_panel(
        int32_t x, int32_t start_y, int32_t in_rows, int32_t in_cols, bool fill_only, CRand& rng);

    static int32_t measure(
        const std::vector<uint8_t>& s, int32_t start, int32_t count,
        const std::function<int32_t(uint8_t)>& char_width);

    static int32_t wrap(
        const std::vector<uint8_t>& s, int32_t first, int32_t max_lines, int32_t mode,
        int32_t x, int32_t start_y, int32_t line_height, int32_t width,
        const std::function<int32_t(uint8_t)>& char_width, bool& hang,
        const std::function<void(const TextDraw&)>& draw);
};

struct ScreenDraw {
    enum class Kind {
        Font, Centered, Wrap6, Wrap6Entity, Cursor, Formatted, ResourceText, Panel, Sound
    };
    Kind kind = Kind::Font;
    uint32_t res = 0;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0;

    static ScreenDraw font(uint32_t f) { ScreenDraw s; s.kind = Kind::Font; s.res = f; return s; }
    static ScreenDraw centered(int32_t x, int32_t y, int32_t w, uint32_t r) {
        ScreenDraw s; s.kind = Kind::Centered; s.a = x; s.b = y; s.c = w; s.res = r; return s;
    }
    static ScreenDraw wrap6(int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t r) {
        ScreenDraw s; s.kind = Kind::Wrap6; s.a = mode; s.b = x; s.c = y; s.d = lh; s.e = w; s.res = r; return s;
    }
    static ScreenDraw wrap6_entity(int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w) {
        ScreenDraw s; s.kind = Kind::Wrap6Entity; s.a = mode; s.b = x; s.c = y; s.d = lh; s.e = w; return s;
    }
    static ScreenDraw cursor(int32_t x, int32_t y) {
        ScreenDraw s; s.kind = Kind::Cursor; s.a = x; s.b = y; return s;
    }
    static ScreenDraw formatted(uint32_t r, int32_t val) {
        ScreenDraw s; s.kind = Kind::Formatted; s.res = r; s.a = val; return s;
    }
    static ScreenDraw resource_text(uint32_t r) {
        ScreenDraw s; s.kind = Kind::ResourceText; s.res = r; return s;
    }
    static ScreenDraw panel(uint32_t bank, int32_t x, int32_t y, int32_t rows, int32_t cols) {
        ScreenDraw s; s.kind = Kind::Panel; s.res = bank; s.a = x; s.b = y; s.c = rows; s.d = cols; return s;
    }
    static ScreenDraw sound(uint32_t r) {
        ScreenDraw s; s.kind = Kind::Sound; s.res = r; return s;
    }
    bool operator==(const ScreenDraw&) const = default;
};

struct WinCheckHooks {
    std::function<int32_t(int32_t, int32_t)> objective;
    std::function<int32_t(int32_t)> check_402260;
    std::function<void()> side_change;
    std::function<void(int32_t)> post_defeat;
};

struct ModalGeometry {
    int32_t lines = 0;
    int32_t top = 0;
    bool operator==(const ModalGeometry&) const = default;
};

} // namespace ww2
