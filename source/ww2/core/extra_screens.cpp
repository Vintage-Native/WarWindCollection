#include "extra_screens.hpp"
#include "types.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace ww2 {

// ===== CreditsScreen =====

std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> CreditsScreen::open(
    const std::vector<uint8_t>& credits_data, uint32_t ret_handler, uint32_t now) {
    return_handler = ret_handler;
    finished = false;
    lines.clear();
    line_count = 0;
    std::string cur;
    for (uint8_t b : credits_data) {
        if (b == 0x1b) break;
        if (b == 0x0a) {
            lines.push_back(cur);
            cur.clear();
            line_count += 1;
        } else if (b == 0x0d) {
            cur.push_back(' ');
        } else {
            cur.push_back(static_cast<char>(b));
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    scroll_y = 0x1e0;
    last_tick = now;
    std::vector<CreditsDraw> draws{
        CreditsDraw::fill_rect(0, 0, 640, 480, 0), CreditsDraw::present(),
        CreditsDraw::fill_rect(0, 0, 640, 480, 0), CreditsDraw::present(),
    };
    std::vector<CreditsEffect> effects{
        CreditsEffect::music(-1), CreditsEffect::music(8), CreditsEffect::hide_cursor(),
    };
    return {draws, effects};
}

std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> CreditsScreen::tick(uint32_t now) {
    int32_t elapsed = static_cast<int32_t>(now - last_tick);
    if (elapsed <= 0x1f) return {{}, {}};
    auto res = draw_frame_420710();
    last_tick = now;
    return res;
}

std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> CreditsScreen::draw_frame_420710() {
    std::vector<CreditsDraw> draws;
    std::vector<CreditsEffect> effects;
    if (lines.empty()) {
        draws.push_back(CreditsDraw::fill_rect(0, 0, 640, 480, 0));
        return {draws, effects};
    }
    scroll_y = wrap_sub(scroll_y, 2);
    int32_t div14 = scroll_y / 14;
    int32_t y = (div14 <= wrap_sub(0x23, line_count))
        ? wrap_sub(0x1e8, wrap_mul(14, line_count))
        : scroll_y;
    draws.push_back(CreditsDraw::fill_rect(0, 0, 640, 480, 0));
    for (const auto& line : lines) {
        if (y >= -12 && y < 480) {
            draws.push_back(CreditsDraw::draw_centered_text(0, y, 640, line));
        }
        y = wrap_add(y, 13);
    }
    if (div14 < wrap_sub(0xc, line_count)) {
        auto [cd, ce] = close_420810();
        draws.insert(draws.end(), cd.begin(), cd.end());
        effects.insert(effects.end(), ce.begin(), ce.end());
    }
    draws.push_back(CreditsDraw::present());
    return {draws, effects};
}

std::pair<std::vector<CreditsDraw>, std::vector<CreditsEffect>> CreditsScreen::close_420810() {
    finished = true;
    std::vector<CreditsDraw> draws{
        CreditsDraw::fade_out(0, 0x19, 0xa),
        CreditsDraw::fill_rect(0, 0, 640, 480, 0), CreditsDraw::present(),
        CreditsDraw::fill_rect(0, 0, 640, 480, 0), CreditsDraw::present(),
    };
    std::vector<CreditsEffect> effects{
        CreditsEffect::transition(return_handler),
        CreditsEffect::music(-1),
        CreditsEffect::music(8),
        CreditsEffect::show_cursor(),
    };
    return {draws, effects};
}

// ===== CinematicsReplayQueue =====

std::vector<CinematicsEffect> CinematicsReplayQueue::tick_1401() {
    std::vector<CinematicsEffect> out;
    if (mask_4bbe84 != 0) {
        for (int32_t bit = 0; bit < 12; ++bit) {
            uint32_t b = 1u << static_cast<uint32_t>(bit);
            if ((mask_4bbe84 & b) != 0) {
                mission_index = bit;
                mask_4bbe84 &= ~b;
                out.push_back(CinematicsEffect::play_victory(bit));
                break;
            }
        }
    }
    if (mask_4bbe84 == 0) out.push_back(CinematicsEffect::return_to_options());
    return out;
}

// ===== TutorialSlidesScreen =====

TutorialSlidesScreen::TutorialSlidesScreen(const Executable& exe) {
    for (int32_t i = 0; i < 4; ++i) {
        int32_t b = 0x4b7ee0 + 16 * i;
        hitboxes[static_cast<size_t>(i)] = Hitbox{
            exe.int32(b), exe.int32(b + 4), exe.int32(b + 8), exe.int32(b + 12)
        };
    }
}

int32_t TutorialSlidesScreen::hit_test_40e030(int32_t x, int32_t y) const {
    for (int32_t i = 0; i < 4; ++i) {
        const auto& r = hitboxes[static_cast<size_t>(i)];
        if (x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2) return i;
    }
    return 4;
}

std::pair<std::vector<TutorialDraw>, std::vector<TutorialEffect>> TutorialSlidesScreen::open_1402(
    const Executable& exe, int32_t cursor_x, int32_t cursor_y,
    const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box) {
    auto draws = draw_40e540(exe, cursor_x, cursor_y, measure_wrap_box);
    std::vector<TutorialEffect> effects{TutorialEffect::music(-1), TutorialEffect::set_font(0x8001036cu)};
    return {draws, effects};
}

std::vector<TutorialEffect> TutorialSlidesScreen::key_down(int32_t vk, const Executable& exe) {
    switch (vk) {
    case 0x25:
        if (slide_index <= 0) return {};
        slide_index -= 1;
        anim_counter = exe.byte(0x4b7f2c + 16 * slide_index);
        return {TutorialEffect::sound(0x800203e3u)};
    case 0x27:
        if (slide_index >= 0x46) return {};
        slide_index += 1;
        anim_counter = exe.byte(0x4b7f2c + 16 * slide_index);
        return {TutorialEffect::sound(0x800203e3u)};
    case 0x7a:
        return {TutorialEffect::screenshot()};
    default:
        return {};
    }
}

std::vector<TutorialEffect> TutorialSlidesScreen::l_button_down(int32_t x, int32_t y) {
    mouse_down = true;
    int32_t hit = hit_test_40e030(x, y);
    if (hit == 4) return {};
    if (hit == 1 || hit == 2) return {TutorialEffect::sound(0x800203e3u)};
    return {TutorialEffect::sound(0x800203e2u)};
}

std::vector<TutorialEffect> TutorialSlidesScreen::l_button_up(int32_t x, int32_t y, const Executable& exe) {
    mouse_down = false;
    switch (hit_test_40e030(x, y)) {
    case 0:
        return {TutorialEffect::return_to_main_menu()};
    case 1:
        if (slide_index > 0) {
            slide_index -= 1;
            anim_counter = exe.byte(0x4b7f2c + 16 * slide_index);
        } else {
            slide_index = 0x46;
        }
        return {};
    case 2:
        if (slide_index < 0x46) {
            slide_index += 1;
            anim_counter = exe.byte(0x4b7f2c + 16 * slide_index);
        } else {
            slide_index = 0;
        }
        return {};
    case 3:
        return {TutorialEffect::start_tutorial_mission()};
    default:
        return {};
    }
}

std::vector<TutorialDraw> TutorialSlidesScreen::draw_40e540(
    const Executable& exe, int32_t cursor_x, int32_t cursor_y,
    const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box) {
    std::vector<TutorialDraw> draws;
    draws.push_back(TutorialDraw::fill_rect(0, 0, 640, 400, 0));
    int32_t rec = 0x4b7f20 + 16 * slide_index;
    int32_t bg_frame = exe.int32(rec + 8);
    draws.push_back(TutorialDraw::blit_opaque(0x8001037eu, bg_frame, 0, 0));

    uint32_t text_res = static_cast<uint32_t>(slide_index) + 0x8000070au;
    draws.push_back(TutorialDraw::wrap_box(2, 0, 0, 0xc, 0x12c, text_res));
    int32_t lines = measure_wrap_box ? measure_wrap_box(2, 0, 0, 0xc, 0x12c, text_res) : 0;
    draws.push_back(TutorialDraw::stone_panel(0x8005004bu, 0xa, 0x1c, wrap_add(lines, 4), 0x14));
    draws.push_back(TutorialDraw::wrap_box(0, 0x23, 0x30, 0xc, 0x12c, text_res));
    if (measure_wrap_box) (void)measure_wrap_box(0, 0x23, 0x30, 0xc, 0x12c, text_res);

    int32_t btn_y = wrap_add(wrap_mul(14, lines), 0x24);
    button_top_y = btn_y;
    for (int32_t i = 0; i < 4; ++i) {
        draws.push_back(TutorialDraw::sprite(0x80010385u, 2 * i, 0x10, btn_y));
        hitboxes[static_cast<size_t>(i)].y1 = btn_y;
        hitboxes[static_cast<size_t>(i)].y2 = wrap_add(btn_y, 0x30);
    }

    int32_t anim_kind = exe.int32(rec + 0xc);
    if (anim_kind != 3) {
        int32_t cur = static_cast<int32_t>(anim_counter);
        anim_counter = static_cast<uint8_t>(anim_counter + 1u);
        int32_t ax = wrap_sub(exe.int32(rec + 0), 0x9f);
        int32_t ay = wrap_sub(exe.int32(rec + 4), 0x64);
        uint32_t a_res = static_cast<uint32_t>(anim_kind) + 0x80010386u;
        draws.push_back(TutorialDraw::sprite(a_res, cur & 3, ax, ay));
    }

    int32_t hit = hit_test_40e030(cursor_x, cursor_y);
    if (hit != 4) {
        if (mouse_down) draws.push_back(TutorialDraw::sprite(0x80010385u, 2 * hit + 1, 0x10, button_top_y));
        draws.push_back(TutorialDraw::move_cursor(0xd, 0x1d1));
        draws.push_back(TutorialDraw::draw_string_id(static_cast<uint32_t>(hit) + 0x80000751u));
    }
    draws.push_back(TutorialDraw::present());
    return draws;
}

// ===== SmkSubtitles =====

SmkSubtitles SmkSubtitles::parse(const std::vector<uint8_t>& vids_cap_data, const std::string& video_file_name) {
    std::string section = video_file_name;
    if (section.size() >= 5 && section[section.size() - 4] == '.') {
        section.resize(section.size() - 4);
    }
    auto upper = [](std::string s) {
        for (char& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        return s;
    };
    auto trim = [](const std::string& s) {
        size_t a = 0;
        while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
        size_t b = s.size();
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
        return s.substr(a, b - a);
    };
    std::string target = upper(section);
    std::string text(vids_cap_data.begin(), vids_cap_data.end());
    std::istringstream iss(text);
    std::string raw_line;
    bool in_section = false;
    std::optional<std::string> caption_value;
    while (std::getline(iss, raw_line)) {
        std::string line = trim(raw_line);
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            std::string name = upper(trim(line.substr(1, line.size() - 2)));
            in_section = (name == target);
            continue;
        }
        if (!in_section) continue;
        size_t eq = line.find('=');
        if (eq != std::string::npos) {
            std::string key = upper(trim(line.substr(0, eq)));
            if (key == "CAPTION") {
                caption_value = trim(line.substr(eq + 1));
                break;
            }
        }
    }
    if (!caption_value.has_value() || caption_value->empty() || caption_value->front() == 'x') {
        return SmkSubtitles{};
    }
    std::istringstream vss(*caption_value);
    std::vector<int32_t> tokens;
    std::string tok;
    while (vss >> tok) {
        try { tokens.push_back(std::stoi(tok)); } catch (...) {}
    }
    SmkSubtitles out;
    for (size_t i = 0; i + 2 < tokens.size(); i += 3) {
        out.entries.push_back(SmkSubtitleEntry{tokens[i], tokens[i + 1], tokens[i + 2]});
    }
    return out;
}

std::optional<uint32_t> SmkSubtitles::active_string_id(int32_t frame) const {
    for (const auto& e : entries) {
        if (frame >= e.start_frame && frame <= e.end_frame) return e.string_res_id();
    }
    return std::nullopt;
}

} // namespace ww2
