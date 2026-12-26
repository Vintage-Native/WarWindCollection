#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ww2 {

struct HallEffect {
    enum class Kind {
        Render, Present, HideCursor, ShowCursor, Palette, FillRect, UpdateCursor,
        ResetHUD, Sound, Transition, CloseApp, Screenshot, LoadGameDialog, SaveGameDialog
    };
    Kind kind = Kind::Render;
    uint32_t res_id = 0;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0;

    static HallEffect render() { return HallEffect{Kind::Render, 0, 0, 0, 0, 0, 0}; }
    static HallEffect present() { return HallEffect{Kind::Present, 0, 0, 0, 0, 0, 0}; }
    static HallEffect hide_cursor() { return HallEffect{Kind::HideCursor, 0, 0, 0, 0, 0, 0}; }
    static HallEffect show_cursor() { return HallEffect{Kind::ShowCursor, 0, 0, 0, 0, 0, 0}; }
    static HallEffect palette(uint32_t id) { return HallEffect{Kind::Palette, id, 0, 0, 0, 0, 0}; }
    static HallEffect fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t col) {
        return HallEffect{Kind::FillRect, 0, x, y, w, h, col};
    }
    static HallEffect update_cursor() { return HallEffect{Kind::UpdateCursor, 0, 0, 0, 0, 0, 0}; }
    static HallEffect reset_hud() { return HallEffect{Kind::ResetHUD, 0, 0, 0, 0, 0, 0}; }
    static HallEffect sound(uint32_t id, int32_t atten) { return HallEffect{Kind::Sound, id, atten, 0, 0, 0, 0}; }
    static HallEffect transition(int32_t target) { return HallEffect{Kind::Transition, 0, target, 0, 0, 0, 0}; }
    static HallEffect close_app() { return HallEffect{Kind::CloseApp, 0, 0, 0, 0, 0, 0}; }
    static HallEffect screenshot() { return HallEffect{Kind::Screenshot, 0, 0, 0, 0, 0, 0}; }
    static HallEffect load_game_dialog() { return HallEffect{Kind::LoadGameDialog, 0, 0, 0, 0, 0, 0}; }
    static HallEffect save_game_dialog() { return HallEffect{Kind::SaveGameDialog, 0, 0, 0, 0, 0, 0}; }
};

struct HallDraw {
    enum class Kind {
        Sprite, FillRect, FrameRect, SetFont, MoveCursor, DrawChar, DrawText,
        DrawStringID, DrawCenteredText, DrawCenteredStringID, DrawWrappedScroll,
        DrawWrappedBox, StonePanel, SetCursor
    };
    Kind kind = Kind::Sprite;
    uint32_t res_id = 0;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0;
    uint8_t ch = 0;
    std::string text;

    static HallDraw sprite(uint32_t res, int32_t frame, int32_t x, int32_t y, int32_t flags) {
        HallDraw h; h.kind = Kind::Sprite; h.res_id = res; h.a = frame; h.b = x; h.c = y; h.d = flags; return h;
    }
    static HallDraw fill_rect(int32_t x, int32_t y, int32_t w, int32_t h_px, int32_t col) {
        HallDraw h; h.kind = Kind::FillRect; h.a = x; h.b = y; h.c = w; h.d = h_px; h.e = col; return h;
    }
    static HallDraw frame_rect(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t thick, int32_t col) {
        HallDraw h; h.kind = Kind::FrameRect; h.a = x1; h.b = y1; h.c = x2; h.d = y2; h.e = thick; h.f = col; return h;
    }
    static HallDraw set_font(uint32_t id) { HallDraw h; h.kind = Kind::SetFont; h.res_id = id; return h; }
    static HallDraw move_cursor(int32_t x, int32_t y) { HallDraw h; h.kind = Kind::MoveCursor; h.a = x; h.b = y; return h; }
    static HallDraw draw_char(uint8_t c) { HallDraw h; h.kind = Kind::DrawChar; h.ch = c; return h; }
    static HallDraw draw_text(std::string t) { HallDraw h; h.kind = Kind::DrawText; h.text = std::move(t); return h; }
    static HallDraw draw_string_id(uint32_t id) { HallDraw h; h.kind = Kind::DrawStringID; h.res_id = id; return h; }
    static HallDraw draw_centered_text(int32_t x, int32_t y, int32_t w, std::string t) {
        HallDraw h; h.kind = Kind::DrawCenteredText; h.a = x; h.b = y; h.c = w; h.text = std::move(t); return h;
    }
    static HallDraw draw_centered_string_id(int32_t x, int32_t y, int32_t w, uint32_t id) {
        HallDraw h; h.kind = Kind::DrawCenteredStringID; h.a = x; h.b = y; h.c = w; h.res_id = id; return h;
    }
    static HallDraw draw_wrapped_scroll(int32_t first, int32_t max_l, int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t id) {
        HallDraw h; h.kind = Kind::DrawWrappedScroll; h.res_id = id;
        h.a = first; h.b = max_l; h.c = mode; h.d = x; h.e = y; h.f = lh; h.g = w; return h;
    }
    static HallDraw draw_wrapped_box(int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t id) {
        HallDraw h; h.kind = Kind::DrawWrappedBox; h.res_id = id;
        h.a = mode; h.b = x; h.c = y; h.d = lh; h.e = w; return h;
    }
    static HallDraw stone_panel(uint32_t id, int32_t x, int32_t y, int32_t rows, int32_t cols) {
        HallDraw h; h.kind = Kind::StonePanel; h.res_id = id; h.a = x; h.b = y; h.c = rows; h.d = cols; return h;
    }
    static HallDraw set_cursor(uint32_t id, int32_t a, int32_t b, int32_t c, int32_t d) {
        HallDraw h; h.kind = Kind::SetCursor; h.res_id = id; h.a = a; h.b = b; h.c = c; h.d = d; return h;
    }
};

} // namespace ww2
