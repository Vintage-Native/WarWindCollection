#pragma once

#include "core/executable.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ww2 {

// ===== Credits (0x420600, 0x420710, 0x420810, 0x4208a0, 0x4208c0) =====

struct CreditsDraw {
    enum class Kind { FillRect, DrawCenteredText, Present, FadeOut };
    Kind kind = Kind::Present;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0;
    std::string text;

    static CreditsDraw fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t color) {
        return CreditsDraw{Kind::FillRect, x, y, w, h, color, ""};
    }
    static CreditsDraw draw_centered_text(int32_t x, int32_t y, int32_t w, std::string t) {
        return CreditsDraw{Kind::DrawCenteredText, x, y, w, 0, 0, std::move(t)};
    }
    static CreditsDraw present() { return CreditsDraw{Kind::Present, 0, 0, 0, 0, 0, ""}; }
    static CreditsDraw fade_out(int32_t a, int32_t b, int32_t c) {
        return CreditsDraw{Kind::FadeOut, a, b, c, 0, 0, ""};
    }
};

struct CreditsEffect {
    enum class Kind { Music, HideCursor, ShowCursor, Transition };
    Kind kind = Kind::HideCursor;
    int32_t value = 0;
    uint32_t handler = 0;

    static CreditsEffect music(int32_t track) { return CreditsEffect{Kind::Music, track, 0}; }
    static CreditsEffect hide_cursor() { return CreditsEffect{Kind::HideCursor, 0, 0}; }
    static CreditsEffect show_cursor() { return CreditsEffect{Kind::ShowCursor, 0, 0}; }
    static CreditsEffect transition(uint32_t h) { return CreditsEffect{Kind::Transition, 0, h}; }
};

struct CreditsScreen {
    uint32_t return_handler = 0x424f00u;
    std::vector<std::string> lines;
    int32_t line_count = 0;
    int32_t scroll_y = 0x1e0;
    uint32_t last_tick = 0;
    bool finished = false;

    std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> open(
        const std::vector<uint8_t>& credits_data, uint32_t ret_handler, uint32_t now);
    std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> tick(uint32_t now);
    std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> draw_frame_420710();
    std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> close_420810();
};

// ===== Cinematics Replay Queue (0x420540, 0x4204c0) =====

struct CinematicsEffect {
    enum class Kind { PlayVictoryCinematic, ReturnToOptions };
    Kind kind = Kind::ReturnToOptions;
    int32_t mission = 0;

    static CinematicsEffect play_victory(int32_t m) { return CinematicsEffect{Kind::PlayVictoryCinematic, m}; }
    static CinematicsEffect return_to_options() { return CinematicsEffect{Kind::ReturnToOptions, 0}; }
};

struct CinematicsReplayQueue {
    uint32_t mask_4bbe84 = 0;
    int32_t mission_index = 0;

    std::vector<CinematicsEffect> tick_1401();
};

// ===== Tutorial Slideshow (0x40e030..0x40e540) =====

struct TutorialDraw {
    enum class Kind { FillRect, BlitOpaque, Sprite, StonePanel, WrapBox, MoveCursor, DrawStringID, Present };
    Kind kind = Kind::Present;
    uint32_t res_id = 0;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0;

    static TutorialDraw fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t color) {
        return TutorialDraw{Kind::FillRect, 0, x, y, w, h, color};
    }
    static TutorialDraw blit_opaque(uint32_t res, int32_t frame, int32_t x, int32_t y) {
        return TutorialDraw{Kind::BlitOpaque, res, frame, x, y, 0, 0};
    }
    static TutorialDraw sprite(uint32_t res, int32_t frame, int32_t x, int32_t y) {
        return TutorialDraw{Kind::Sprite, res, frame, x, y, 0, 0};
    }
    static TutorialDraw stone_panel(uint32_t res, int32_t x, int32_t y, int32_t rows, int32_t cols) {
        return TutorialDraw{Kind::StonePanel, res, x, y, rows, cols, 0};
    }
    static TutorialDraw wrap_box(int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t res) {
        return TutorialDraw{Kind::WrapBox, res, mode, x, y, lh, w};
    }
    static TutorialDraw move_cursor(int32_t x, int32_t y) {
        return TutorialDraw{Kind::MoveCursor, 0, x, y, 0, 0, 0};
    }
    static TutorialDraw draw_string_id(uint32_t res) {
        return TutorialDraw{Kind::DrawStringID, res, 0, 0, 0, 0, 0};
    }
    static TutorialDraw present() { return TutorialDraw{Kind::Present, 0, 0, 0, 0, 0, 0}; }
};

struct TutorialEffect {
    enum class Kind { Sound, Music, SetFont, ReturnToMainMenu, StartTutorialMission, Screenshot };
    Kind kind = Kind::Screenshot;
    uint32_t res_id = 0;
    int32_t value = 0;

    static TutorialEffect sound(uint32_t id) { return TutorialEffect{Kind::Sound, id, 0}; }
    static TutorialEffect music(int32_t track) { return TutorialEffect{Kind::Music, 0, track}; }
    static TutorialEffect set_font(uint32_t id) { return TutorialEffect{Kind::SetFont, id, 0}; }
    static TutorialEffect return_to_main_menu() { return TutorialEffect{Kind::ReturnToMainMenu, 0, 0}; }
    static TutorialEffect start_tutorial_mission() { return TutorialEffect{Kind::StartTutorialMission, 0, 0}; }
    static TutorialEffect screenshot() { return TutorialEffect{Kind::Screenshot, 0, 0}; }
};

struct TutorialSlidesScreen {
    struct Hitbox { int32_t x1 = 0, y1 = 0, x2 = 0, y2 = 0; };
    int32_t slide_index = 0;
    uint8_t anim_counter = 0;
    bool mouse_down = false;
    int32_t button_top_y = 0;
    std::array<Hitbox, 4> hitboxes{};

    explicit TutorialSlidesScreen(const Executable& exe);
    int32_t hit_test_40e030(int32_t x, int32_t y) const;
    std::pair<std::vector<TutorialDraw>, std::vector<TutorialEffect>> open_1402(
        const Executable& exe, int32_t cursor_x, int32_t cursor_y,
        const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box);
    std::vector<TutorialEffect> key_down(int32_t vk, const Executable& exe);
    std::vector<TutorialEffect> l_button_down(int32_t x, int32_t y);
    std::vector<TutorialEffect> l_button_up(int32_t x, int32_t y, const Executable& exe);
    std::vector<TutorialDraw> draw_40e540(
        const Executable& exe, int32_t cursor_x, int32_t cursor_y,
        const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box);
};

// ===== SMK Subtitles (VIDS.CAP) =====

struct SmkSubtitleEntry {
    int32_t start_frame = 0;
    int32_t end_frame = 0;
    int32_t caption_id = 0;
    uint32_t string_res_id() const { return static_cast<uint32_t>(caption_id) + 0x8000078du; }
};

struct SmkSubtitles {
    static constexpr uint32_t kFontResID = 0x80010394u;
    static constexpr int32_t kWrapX = 10;
    static constexpr int32_t kWrapY = 0x1a4;
    static constexpr int32_t kWrapLineHeight = 0x14;
    static constexpr int32_t kWrapWidth = 0x26c;

    std::vector<SmkSubtitleEntry> entries;

    static SmkSubtitles parse(const std::vector<uint8_t>& vids_cap_data, const std::string& video_file_name);
    std::optional<uint32_t> active_string_id(int32_t frame) const;
};

} // namespace ww2
