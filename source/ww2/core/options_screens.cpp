#include "options_screens.hpp"

#include <algorithm>

namespace ww2 {

GameOptions::GameOptions(const Executable& exe) {
    for (size_t i = 0; i < kCount; ++i) {
        values[i] = exe.int32(kBase + 4u * static_cast<uint32_t>(i));
    }
}

const std::vector<std::pair<std::string, uint32_t>>& GameOptions::sound_keys() {
    static const std::vector<std::pair<std::string, uint32_t>> k{
        {"Sound FX Status", 0x4bbd50}, {"Music Status", 0x4bbd54},
        {"Sound FX Volume", 0x4bbd58}, {"Music Volume", 0x4bbd5c},
        {"Music Selection", 0x4bbd60},
    };
    return k;
}

const std::vector<std::pair<std::string, uint32_t>>& GameOptions::game_keys() {
    static const std::vector<std::pair<std::string, uint32_t>> k{
        {"Game Speed", 0x4bbd64}, {"Opponent Difficulty", 0x4bbd68},
        {"Screen Scroll Speed", 0x4bbd6c}, {"Cinematic Subtitles", 0x4bbd70},
        {"Enemy Health Bars", 0x4bbd74}, {"Voices", 0x4bbd78},
        {"Use Food", 0x4bbd7c}, {"Friendly Fire", 0x4bbd80},
    };
    return k;
}

const std::vector<std::pair<std::string, uint32_t>>& GameOptions::game_read_keys() {
    static const std::vector<std::pair<std::string, uint32_t>> k = [] {
        const auto& g = game_keys();
        return std::vector<std::pair<std::string, uint32_t>>{
            g[4], g[0], g[1], g[2], g[3], g[5], g[6], g[7]
        };
    }();
    return k;
}

void GameOptions::load(const std::function<int32_t(const std::string&, int32_t)>& read) {
    for (const auto& [k, a] : sound_keys()) (*this)[a] = read(k, (*this)[a]);
    for (const auto& [k, a] : game_read_keys()) (*this)[a] = read(k, (*this)[a]);
}

// ===== OptionsScreen =====

void OptionsScreen::add(int32_t id, int32_t l, int32_t t, int32_t r, int32_t b, uint32_t sound) {
    controls.push_back(OptionControl{
        static_cast<uint16_t>(l), static_cast<uint16_t>(t),
        static_cast<uint16_t>(r), static_cast<uint16_t>(b),
        static_cast<uint16_t>(id), sound
    });
}

int32_t OptionsScreen::hit(int16_t x, int16_t y) const {
    uint16_t ux = static_cast<uint16_t>(x), uy = static_cast<uint16_t>(y);
    for (const auto& c : controls) {
        if (c.t <= uy && c.b >= uy && c.l <= ux && c.r >= ux) return static_cast<int32_t>(c.id);
    }
    return -1;
}

uint32_t OptionsScreen::hit_sound(int16_t x, int16_t y) const {
    uint16_t ux = static_cast<uint16_t>(x), uy = static_cast<uint16_t>(y);
    for (const auto& c : controls) {
        if (c.t <= uy && c.b >= uy && c.l <= ux && c.r >= ux) return c.sound;
    }
    return 0;
}

void OptionsScreen::register_campaign() {
    mode = 3;
    constexpr uint32_t e1 = 0x800203e1u;
    add(1, 0x7b, 0x106, 0xa6, 0x126, e1); add(2, 0x7b, 0xb7, 0xa6, 0xd7, e1);
    add(0xe, 0x1da, 0x69, 0x205, 0x89, e1); add(0xa, 0x1da, 0xb7, 0x205, 0xd7, e1);
    add(4, 0x7b, 0x69, 0xa6, 0x89, e1); add(5, 0x1da, 0x106, 0x205, 0x126, e1);
    add(0x15, 0x1da, 0x154, 0x205, 0x174, e1); add(0xf, 0xf7, 6, 0x138, 0x2e, e1);
    add(0, 0x148, 6, 0x189, 0x2e, 0x800203e2u); add(0x12, 0x7b, 0x154, 0xa6, 0x174, 0x800203e3u);
    add(0x1f, 0x12c, 0x17b, 0x154, 0x19c, 0x800203e3u); add(0x20, 0x12c, 0x19f, 0x154, 0x1bf, 0x800203e3u);
    bank = 0x8005004bu; art = 0x8004000bu; pressed = -1;
}

void OptionsScreen::campaign_idle(const std::function<void(const OptionsDraw&)>& draw) {
    sub_mode = 3;
    draw(OptionsDraw::font(kFont36c));
}

void OptionsScreen::register_campaign_game() {
    constexpr uint32_t e4 = 0x800203e4u, e5 = 0x800203e5u;
    constexpr std::array<std::pair<int32_t, int32_t>, 3> kSliders{{{0, 0x73}, {1, 0x8c}, {2, 0xa5}}};
    for (auto [k, t] : kSliders) {
        int32_t b = t + 0x10;
        add(0x39 + 2 * k, 0x15d, t, 0x16d, b, e4);
        add(0x3a + 2 * k, 0x1ad, t, 0x1bd, b, e4);
        add(0x41 + k, 0x16d, t, 0x1b6, b, 0);
    }
    constexpr std::array<std::pair<int32_t, int32_t>, 6> kToggles{{{0, 0xc5}, {4, 0xe3}, {6, 0x101}, {8, 0x11f}, {10, 0x13d}, {12, 0x15b}}};
    for (auto [off, t] : kToggles) {
        int32_t b = t + 0x10;
        int32_t off_id = (off == 0) ? 0x40 : (0x41 + off);
        int32_t on_id = (off == 0) ? 0x3f : (0x40 + off);
        add(off_id, 0x18b, t, 0x19b, b, e5);
        add(on_id, 0x1ad, t, 0x1bd, b, e5);
    }
    sub_mode = 6; dirty = 2;
}

void OptionsScreen::register_game() {
    int32_t x = x7c, y = y80;
    constexpr uint32_t e4 = 0x800203e4u, e5 = 0x800203e5u;
    for (int32_t k = 0; k < 3; ++k) {
        int32_t t = y + 0x20 + 0x20 * k;
        add(0x39 + 2 * k, x + 0xb1, t, x + 0xc1, t + 0x10, e4);
        add(0x3a + 2 * k, x + 0x101, t, x + 0x111, t + 0x10, e4);
        add(0x41 + k, x + 0xc1, t, x + 0x10a, t + 0x10, 0);
    }
    constexpr std::array<std::pair<int32_t, int32_t>, 5> kRows{{{0x40, 0x3f}, {0x45, 0x44}, {0x47, 0x46}, {0x49, 0x48}, {0x4d, 0x4c}}};
    for (int32_t k = 0; k < 5; ++k) {
        int32_t t = y + 0x80 + 0x20 * k;
        add(kRows[static_cast<size_t>(k)].first, x + 0xdf, t, x + 0xef, t + 0x10, e5);
        add(kRows[static_cast<size_t>(k)].second, x + 0x101, t, x + 0x111, t + 0x10, e5);
    }
    if (use_food_row) {
        add(0x4b, x + 0xdf, y + 0x120, x + 0xef, y + 0x130, e5);
        add(0x4a, x + 0x101, y + 0x120, x + 0x111, y + 0x130, e5);
    }
    add(0x21, x + 0x2d, y + 0x148, x + 0x63, y + 0x17e, 0x800203e2u);
    add(0x22, x + 0xdf, y + 0x148, x + 0x115, y + 0x17e, 0x800203e3u);
    sub_mode = 6; dirty = 2;
}

void OptionsScreen::register_sound() {
    int32_t x = x78, y = y74;
    constexpr uint32_t e4 = 0x800203e4u, e5 = 0x800203e5u;
    constexpr std::array<std::pair<int32_t, int32_t>, 2> kRows{{{0, 0x21}, {1, 0x41}}};
    for (auto [k, t] : kRows) {
        add(0x25 + 2 * k, x + 0x7e, y + t, x + 0x98, y + t + 0x10, e5);
        add(0x26 + 2 * k, x + 0xa0, y + t, x + 0xb0, y + t + 0x10, e5);
        add(0x29 + 2 * k, x + 0xc0, y + t, x + 0xd0, y + t + 0x10, e4);
        add(0x2a + 2 * k, x + 0x110, y + t, x + 0x120, y + t + 0x10, e4);
        add(0x2d + k, x + 0xd0, y + t, x + 0x119, y + t + 0x10, 0);
    }
    for (int32_t k = 0; k < 8; ++k) {
        add(0x2f + k, x + 0x20, y + 0x6c + 25 * k, x + 0x30, y + 0x7c + 25 * k, e4);
    }
    add(0x21, x + 0x24, y + 0x153, x + 0x5a, y + 0x189, 0x800203e2u);
    add(0x22, x + 0xd6, y + 0x153, x + 0x10c, y + 0x189, 0x800203e3u);
    sub_mode = 4; dirty = 2;
}

void OptionsScreen::register_campaign_sound() {
    constexpr uint32_t e4 = 0x800203e4u, e5 = 0x800203e5u;
    constexpr std::array<std::pair<int32_t, int32_t>, 2> kRows{{{0, 0x71}, {1, 0xa0}}};
    for (auto [k, t] : kRows) {
        add(0x25 + 2 * k, 0x110, t, 0x12a, t + 0x10, e5);
        add(0x26 + 2 * k, 0x132, t, 0x142, t + 0x10, e5);
        add(0x29 + 2 * k, 0x152, t, 0x162, t + 0x10, e4);
        add(0x2a + 2 * k, 0x1a2, t, 0x1b2, t + 0x10, e4);
        add(0x2d + k, 0x162, t, 0x1ab, t + 0x10, 0);
    }
    for (int32_t k = 0; k < 8; ++k) {
        add(0x2f + k, 0xbb, 0xcd + 20 * k, 0xcb, 0xdd + 20 * k, e4);
    }
    sub_mode = 4; dirty = 2;
}

std::vector<OptionsEffect> OptionsScreen::setup_options_list(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    mode = 6;
    int32_t y = 0x78;
    for (int32_t id : {0x13, 1, 0xd, 0xe, 0x10, 0x11, 7, 0x14, 0xf}) {
        add(id, x78, y, x78 + 0x140, y + 0x14, 0x800203e1u);
        y += 0x14;
    }
    bank = 0x8005004bu; art = 0x8004000bu; pressed = -1; sub_mode = 0; dirty = 2;
    std::vector<OptionsEffect> fx;
    for (int i = 0; i < 2; ++i) {
        draw(OptionsDraw::font(kFont36c)); draw(OptionsDraw::world()); draw(OptionsDraw::restore_font());
        auto r = redraw(measure, draw, false);
        fx.insert(fx.end(), r.begin(), r.end());
    }
    return fx;
}

std::vector<OptionsEffect> OptionsScreen::open(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    sub_mode = 0;
    previous_mode = mode;
    controls.clear();
    hold_time = 0;
    hover = -1;
    y74 = 0x19; x78 = 0x148;
    snapshot = options.values;
    if (mode == 3 || mode == 4 || (mode == 1 && lobby_4c94d8 == 0)) { register_campaign(); return {}; }
    if (mode == 5) { y74 = 0x19; x78 = 0x90; return setup_options_list(measure, draw); }
    return {};
}

void OptionsScreen::open_confirm(int32_t a) {
    confirm = 1; confirm_action = a; dirty = 1;
    if (a == 7) confirm_prompt = 0x80000401u;
    else if (a == 0xf) confirm_prompt = 0x80000402u;
    else if (a == 0x10) confirm_prompt = 0x80000403u;
    else if (a >= 0x16 && a <= 0x1d) confirm_prompt = 0x80000406u + static_cast<uint32_t>(a - 0x16);
}

int16_t OptionsScreen::frame_word(int32_t id) const {
    static constexpr std::array<int16_t, 26> kFrameTable{
        37, 14, 18, 16, 24, 26, -1, -1, -1, -1, 22, -1, -1, 22, 20, 33, -1, -1, 35, -1,
        -1, 31, -1, -1, -1, -1
    };
    if (id >= 0 && id < static_cast<int32_t>(kFrameTable.size())) return kFrameTable[static_cast<size_t>(id)];
    auto lo = [](int32_t v) -> int16_t { return static_cast<int16_t>(v); };
    auto hi = [](int32_t v) -> int16_t { return static_cast<int16_t>(v >> 16); };
    int32_t n = static_cast<int32_t>(controls.size());
    switch (id) {
    case 26: return lo(pressed);
    case 27: return hi(pressed);
    case 28: return lo(n);
    case 29: return hi(n);
    case 30: return lo(hover);
    case 31: return hi(hover);
    case 32: return controls.empty() ? 0 : list_head_word;
    default: return -1;
    }
}

void OptionsScreen::render(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    if (confirm != 0) {
        int32_t x = (mode == 10) ? x78 : 0xf0;
        int32_t cols = (mode == 10) ? 0x12 : 9;
        int32_t extra = (mode == 10) ? 2 : 0;
        draw(OptionsDraw::font(kFont36c)); draw(OptionsDraw::font(kFont36c));
        draw(OptionsDraw::panel(bank, x, 0xc8, extra + 4, cols, panel_fill_only()));
        int32_t n = extra;
        if (mode == 10) {
            auto op = OptionsDraw::wrap6(1, x + 0x14, 0xdc, 0x14, 15 * cols, 0);
            n = measure(op); draw(op);
        } else {
            draw(OptionsDraw::cursor(x + 0x14, (extra * 5 + 0x6e) * 2));
            draw(OptionsDraw::prompt(confirm_prompt));
        }
        int32_t y = wrap_mul(wrap_add(wrap_mul(n, 5), 0x7d), 2);
        draw(OptionsDraw::cursor(0x10e, y));
        if (confirm_hover == 1) {
            draw(OptionsDraw::font(kFont36d)); draw(OptionsDraw::text(0x80000404u));
            draw(OptionsDraw::cursor(0x164, y)); draw(OptionsDraw::font(kFont36c));
        } else if (confirm_hover == 2) {
            draw(OptionsDraw::font(kFont36c)); draw(OptionsDraw::text(0x80000404u));
            draw(OptionsDraw::cursor(0x164, y)); draw(OptionsDraw::font(kFont36d));
        } else {
            draw(OptionsDraw::cursor(0x10e, y)); draw(OptionsDraw::text(0x80000404u));
            draw(OptionsDraw::cursor(0x164, y));
        }
        draw(OptionsDraw::text(0x80000405u)); draw(OptionsDraw::font(kFont36c));
        return;
    }
    if (mode == 3) render_campaign(measure, draw);
    if (mode != 6 && mode != 10 && sub_mode != 6 && sub_mode != 3 && sub_mode != 4 && mode != 3) {
        draw(OptionsDraw::font(kFont36c));
    }
    if (sub_mode == 4) { render_sound(draw); return; }
    if (sub_mode == 6) { render_game(draw); return; }
    if (mode == 6) {
        if (sub_mode == 5) {
            if (tutorial_chain) render_tutorial_goal(measure, draw);
            else render_goal(measure, draw);
            return;
        }
        draw(OptionsDraw::panel(bank, x78, 0x64, 0xc, 0x12, panel_fill_only()));
        for (const auto& c : controls) {
            draw(OptionsDraw::font(static_cast<int32_t>(c.id) == hover ? kFont36d : kFont36c));
            draw(OptionsDraw::centered(static_cast<int32_t>(c.l), static_cast<int32_t>(c.t) + 5,
                                       static_cast<int32_t>(c.r) - static_cast<int32_t>(c.l),
                                       static_cast<uint32_t>(c.id) + 0x8000031du));
        }
        draw(OptionsDraw::font(kFont36c));
        return;
    }
    if (mode == 10) return;
    if (mode == 3) {
        for (size_t i = 0; i < controls.size(); ++i) draw(OptionsDraw::font(kFont36c));
        return;
    }
    for (const auto& c : controls) {
        int32_t id = static_cast<int32_t>(c.id), l = static_cast<int32_t>(c.l), t = static_cast<int32_t>(c.t);
        draw(OptionsDraw::font(id == hover ? kFont36d : kFont36c));
        uint32_t label = static_cast<uint32_t>(c.id) + 0x8000031du;
        if (id == 0 || id == 0x12) {
            draw(OptionsDraw::centered(l - 0x17, t + 0x37, 0x60, label));
        } else {
            draw(OptionsDraw::cursor(l + 0x2d, t + 0xf)); draw(OptionsDraw::text(label));
        }
        int16_t frame = frame_word(id);
        if (frame != -1) {
            draw(OptionsDraw::sprite(art, static_cast<int32_t>(frame) + (pressed == id ? 1 : 0), l, t));
        }
    }
}

void OptionsScreen::render_campaign(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    auto spr = [&](int32_t f) { draw(OptionsDraw::sprite(kCampaignArt, f, 0, 0)); };
    for (int32_t f : {0, 3, 7, 0xd, 0xf}) spr(f);
    if (scroll_up == 0) spr(0x11);
    else if (briefing_first >= 0 && briefing_first <= first_lines && scroll_up != 0 && scroll_up_lit != 0) spr(0x12);
    if (scroll_down == 0) spr(0x13);
    else if (briefing_first <= first_lines && briefing_lines > 0x14 && scroll_down != 0) spr(0x14);
    if (quit_latch == 0) spr(0x15);
    spr(briefing_shown != 0 ? 2 : 1);
    spr(load_pressed != 0 ? 6 : 5);
    if (panel_open == 0) { spr(9); spr(0xb); spr(0x19); }
    else {
        if (sub_mode == 4) spr(0xc); else if (sub_mode == 6) spr(0xa);
        spr(0x17); spr(0x1b);
    }
    draw(OptionsDraw::cursor(0x75, 0x14)); draw(OptionsDraw::text(0x8000033cu));
    if (panel_open == 0) { draw(OptionsDraw::cursor(0x1c5, 0x14)); draw(OptionsDraw::text(0x8000033du)); }
    else { draw(OptionsDraw::cursor(0x1ba, 0x14)); draw(OptionsDraw::text(0x8000033eu)); }
    constexpr std::array<std::pair<int32_t, int32_t>, 16> kLabels{{
        {0x2f, 0x6a}, {0x29, 0x7d}, {0x32, 0xb8}, {0x29, 0xcb}, {0x1f, 0x107},
        {0x31, 0x11a}, {0x20, 0x155}, {0x23, 0x168}, {0x218, 0x6a}, {0x229, 0x7d},
        {0x216, 0xb8}, {0x229, 0xcb}, {0x219, 0x107}, {0x220, 0x11a}, {0x22f, 0x155}, {0x229, 0x168}
    }};
    for (size_t i = 0; i < kLabels.size(); ++i) {
        draw(OptionsDraw::cursor(kLabels[i].first, kLabels[i].second));
        draw(OptionsDraw::text(0x80000341u + static_cast<uint32_t>(i)));
    }
    if (panel_open == 0) {
        draw(OptionsDraw::cursor(0x158, 0x18e)); draw(OptionsDraw::text(0x80000351u));
        draw(OptionsDraw::cursor(0x158, 0x1a4)); draw(OptionsDraw::text(0x80000352u));
    }
    if (briefing_shown != 0) {
        briefing_lines = render_briefing(measure, draw);
        if (measure_first != 0) { measure_first = 0; first_lines = briefing_lines; }
    }
}

int32_t OptionsScreen::render_briefing(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    draw(OptionsDraw::font(kFont36c));
    uint32_t res = static_cast<uint32_t>(script) + 0x800004b0u;
    auto m = OptionsDraw::wrap6(2, 0, 0, 0xc, 0x12c, res);
    int32_t n = measure(m); draw(m);
    briefing_count = n;
    briefing_top = 0xbc - wrap_mul(n, 12) / 2;
    auto w = OptionsDraw::wrap(briefing_first, 0x14, 0, 0xbb, 0x73, 0xc, 0x109, res);
    int32_t drawn = measure(w); draw(w);
    return drawn;
}

void OptionsScreen::render_sound(const std::function<void(const OptionsDraw&)>& draw) const {
    if (hold_sfx != 0 && !preview_playing) {
        draw(OptionsDraw::sound(0x800203e0u, options.sfx_attenuation()));
    }
    int32_t x = x78, y = y74;
    if (mode != 3) {
        draw(OptionsDraw::panel(bank, x, y, 0x19, 0x11, panel_fill_only()));
        draw(OptionsDraw::sprite(art, 6, x + 0x18, y + 0x14d));
        draw(OptionsDraw::sprite(art, 0, x + 0xc0, y + 0x21));
        draw(OptionsDraw::sprite(art, 0, x + 0xc0, y + 0x41));
    } else {
        draw(OptionsDraw::panel(bank, 0xa8, 0x5e, 0x10, 0x11, panel_fill_only()));
    }
    if (mode == 6 || mode == 10) draw(OptionsDraw::font(kFont36c));
    if (mode != 3) {
        draw(OptionsDraw::cursor(x + 0x1f, y + 0x23)); draw(OptionsDraw::text(0x8000035bu));
        draw(OptionsDraw::cursor(x + 0x1f, y + 0x42)); draw(OptionsDraw::text(0x8000035cu));
        for (int32_t dy : {0x31, 0x51}) {
            draw(OptionsDraw::centered(x + 0x79, y + dy, 0x17, 0x8000035du));
            draw(OptionsDraw::centered(x + 0x9b, y + dy, 0x17, 0x8000035eu));
        }
    } else {
        draw(OptionsDraw::cursor(0xbb, 0x73)); draw(OptionsDraw::text(0x8000035bu));
        draw(OptionsDraw::cursor(0xbb, 0xa1)); draw(OptionsDraw::text(0x8000035cu));
        for (int32_t yy : {0x81, 0xb0}) {
            draw(OptionsDraw::centered(0x10b, yy, 0x17, 0x8000035du));
            draw(OptionsDraw::centered(0x12d, yy, 0x17, 0x8000035eu));
        }
    }
    for (const auto& c : controls) {
        int32_t id = static_cast<int32_t>(c.id), l = static_cast<int32_t>(c.l), t = static_cast<int32_t>(c.t);
        auto spr = [&](int32_t f, int32_t px, int32_t py) { draw(OptionsDraw::sprite(art, f, px, py)); };
        switch (id) {
        case 0x21: if (pressed == id) spr(7, x + 0x18, y + 0x14d); break;
        case 0x22: if (pressed == id) spr(8, x + 0x18, y + 0x14d); break;
        case 0x25: spr(2 + options.sfx_on(), l, t); break;
        case 0x26: spr(2 + (options.sfx_on() ^ 1), l, t); break;
        case 0x27: spr(2 + options.music_on(), l, t); break;
        case 0x28: spr(2 + (options.music_on() ^ 1), l, t); break;
        case 0x29: case 0x2b: spr(0, l, t); if (pressed == id) spr(0xc, l, t); break;
        case 0x2a: case 0x2c: if (pressed == id) spr(0xd, l - 0x50, t); break;
        case 0x2d: spr(1, l + wrap_add(wrap_mul(57, options.sfx_volume()), 32) / 64, t); break;
        case 0x2e: spr(1, l + wrap_add(wrap_mul(57, options.music_volume()), 32) / 64, t); break;
        default:
            if (id >= 0x2f && id <= 0x36) {
                spr((wrap_sub(id, options.music_track()) == 0x2f) ? 4 : 5, l - 2, t - 4);
                draw(OptionsDraw::cursor(l + 0x20, t + 2));
                draw(OptionsDraw::text(static_cast<uint32_t>(id) + 0x80000330u));
            }
            break;
        }
    }
}

void OptionsScreen::render_game(const std::function<void(const OptionsDraw&)>& draw) const {
    int32_t x = x7c, y = y80;
    if (mode != 3) {
        draw(OptionsDraw::panel(bank, x, y, 0x18, 0x12, panel_fill_only()));
        draw(OptionsDraw::sprite(art, 6, x + 0x21, y + 0x148));
        constexpr std::array<uint32_t, 8> kLabels{
            0x80000369u, 0x8000036au, 0x8000036bu, 0x8000036cu,
            0x8000036du, 0x8000041du, 0x800007dau, 0x80000420u
        };
        for (int32_t k = 0; k < 8; ++k) {
            draw(OptionsDraw::cursor(x + 0x1f, y + 0x22 + 0x20 * k));
            draw(OptionsDraw::text(kLabels[static_cast<size_t>(k)]));
        }
        if (use_food_row) { draw(OptionsDraw::cursor(x + 0x1f, y + 0x122)); draw(OptionsDraw::text(0x8000041fu)); }
        std::vector<int32_t> rows{0x92, 0xb2, 0xd2, 0xf2, 0x112};
        if (use_food_row) rows.push_back(0x132);
        for (int32_t dy : rows) {
            draw(OptionsDraw::centered(x + 0xdb, y + dy, 0x18, 0x8000035du));
            draw(OptionsDraw::centered(x + 0xfd, y + dy, 0x18, 0x8000035eu));
        }
    } else {
        draw(OptionsDraw::panel(bank, 0xa8, 0x5e, 0x10, 0x11, panel_fill_only()));
        constexpr std::array<std::pair<int32_t, uint32_t>, 9> kLabels{{
            {0x75, 0x80000369u}, {0x8e, 0x8000036au}, {0xa7, 0x8000036bu},
            {0xc7, 0x8000036cu}, {0xe5, 0x8000036du}, {0x103, 0x8000041du},
            {0x121, 0x800007dau}, {0x13f, 0x8000041fu}, {0x15d, 0x80000420u}
        }};
        for (auto [yy, r] : kLabels) { draw(OptionsDraw::cursor(0xbb, yy)); draw(OptionsDraw::text(r)); }
        for (int32_t yy : {0xd7, 0xf5, 0x113, 0x131, 0x14f}) {
            draw(OptionsDraw::centered(0x187, yy, 0x18, 0x8000035du));
            draw(OptionsDraw::centered(0x1a9, yy, 0x18, 0x8000035eu));
        }
    }
    for (const auto& c : controls) {
        int32_t id = static_cast<int32_t>(c.id), l = static_cast<int32_t>(c.l), t = static_cast<int32_t>(c.t);
        auto spr = [&](int32_t f, int32_t px) { draw(OptionsDraw::sprite(art, f, px, t)); };
        auto knob = [&](int32_t v) { spr(1, l + wrap_add(wrap_mul(57, v), 2) / 5); };
        switch (id) {
        case 0x21: if (pressed == id) spr(7, l - 0xc); break;
        case 0x22: if (pressed == id) spr(8, l - 0xbe); break;
        case 0x39: case 0x3b: case 0x3d: spr(0, l); if (pressed == id) spr(0xc, l); break;
        case 0x3a: case 0x3c: case 0x3e: if (pressed == id) spr(0xd, l - 0x50); break;
        case 0x3f: spr(2 + (options.subtitles() ^ 1), l); break;
        case 0x40: spr(2 + options.subtitles(), l); break;
        case 0x41: knob(options.game_speed()); break;
        case 0x42: knob(options.difficulty()); break;
        case 0x43: knob(options.scroll_speed()); break;
        case 0x44: spr(2 + (options.health_bars() ^ 1), l); break;
        case 0x45: spr(2 + options.health_bars(), l); break;
        case 0x46: spr(2 + (tips ^ 1), l); break;
        case 0x47: spr(2 + tips, l); break;
        case 0x48: spr(2 + (options.voices() ^ 1), l); break;
        case 0x49: spr(2 + options.voices(), l); break;
        case 0x4a: spr(2 + (options.use_food() ^ 1), l); break;
        case 0x4b: spr(2 + options.use_food(), l); break;
        case 0x4c: spr(2 + (options.friendly_fire() ^ 1), l); break;
        case 0x4d: spr(2 + options.friendly_fire(), l); break;
        default: break;
        }
    }
}

void OptionsScreen::render_goal(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) const {
    int32_t c = wrap_sub(0x12d, x78) & ~7;
    int32_t width = wrap_sub(wrap_mul(2, c), 0x34);
    int32_t cols = wrap_sub(wrap_mul(2, c) / 16, 2);
    draw(OptionsDraw::font(kFont36c));
    uint32_t res = static_cast<uint32_t>(script) + 0x8000047fu;
    auto m = OptionsDraw::wrap6(2, 0, 0, 0x13, width, res);
    int32_t n = measure(m); draw(m);
    int32_t top = wrap_add((-wrap_mul(19, n)) / 2, 0xe0);
    draw(OptionsDraw::panel(bank, x78, wrap_sub(top, 0x10), wrap_add(wrap_mul(19, n) / 16, 3), cols, panel_fill_only()));
    draw(OptionsDraw::wrap6(0, wrap_add(x78, 0x1a), wrap_add(top, 0x10), 0x13, width, res));
    draw(OptionsDraw::font(kFont36c));
}

void OptionsScreen::render_tutorial_goal(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) const {
    draw(OptionsDraw::font(kFont36c));
    uint32_t res = static_cast<uint32_t>(tutorial_script) + 0x800004b2u;
    auto m = OptionsDraw::wrap6(2, 0, 0, 0xc, 0x12c, res);
    int32_t n = measure(m); draw(m);
    int32_t top = wrap_sub(0xbc, wrap_mul(n, 12) / 2);
    draw(OptionsDraw::panel(0x8005004bu, 0x7d, wrap_sub(top, 0xc), wrap_sub(n, 4), 0x14, panel_fill_only()));
    draw(OptionsDraw::wrap6(0, 0x96, wrap_add(top, 0xc), 0xc, 0x12c, res));
}

void OptionsScreen::update_hover() {
    int16_t x = cursor_x, y = cursor_y;
    if (confirm != 0) {
        int16_t top = (mode == 10) ? 0x10e : 0xfa;
        int16_t bottom = (mode == 10) ? 0x122 : 0x10e;
        if (x >= 0x109 && x <= 0x129 && y >= top && y <= bottom) confirm_hover = 1;
        else if (x >= 0x15e && x <= 0x176 && y >= top && y <= bottom) confirm_hover = 2;
        else confirm_hover = 0;
        dirty = 1;
        return;
    }
    if (sub_mode != 0 && sub_mode != 1 && sub_mode != 2) return;
    int32_t old = hover;
    hover = hit(x, y);
    if ((mode == 6 || mode == 10) && dirty == 0 && hover != old) dirty = 1;
}

std::vector<OptionsEffect> OptionsScreen::redraw(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw, bool do_hover) {
    std::vector<OptionsEffect> fx;
    render(measure, [&](const OptionsDraw& op) {
        if (op.kind == OptionsDraw::Kind::Sound) fx.push_back(OptionsEffect::sound(op.res));
        else draw(op);
    });
    if (do_hover) update_hover();
    return fx;
}

std::vector<OptionsEffect> OptionsScreen::press(
    int16_t x, int16_t y,
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    if (confirm != 0) {
        if (confirm_hover == 1) return {OptionsEffect::sound(0x800203e2u)};
        if (confirm_hover == 2) return {OptionsEffect::sound(0x800203e3u)};
        return {};
    }
    std::vector<OptionsEffect> fx;
    pressed = hit(x, y);
    uint32_t s = hit_sound(x, y);
    if (s != 0) fx.push_back(OptionsEffect::sound(s));
    switch (pressed) {
    case 1:
        if (mode == 3) {
            dirty = 2;
            if (panel_open == 0) draw(OptionsDraw::sprite(kCampaignArt, 6, 0, 0));
            load_pressed = (panel_open == 0) ? 1 : 0;
        }
        break;
    case 0x1f:
        dirty = 1; scroll_direction = -1;
        scroll_up = (scroll_up == 0 && briefing_shown != 0) ? 1 : 0;
        break;
    case 0x20:
        scroll_direction = 1; dirty = 1;
        if (scroll_down == 0 && briefing_shown != 0) { scroll_down = 1; scroll_up_lit = 1; }
        else { scroll_down = 0; }
        break;
    case 0x21: case 0x22: dirty = 2; break;
    case 0x23: hold5c = -1; dirty = 2; break;
    case 0x24: hold5c = 1; dirty = 2; break;
    case 0x29: dirty = 2; hold_sfx = 1; break;
    case 0x2a: dirty = 2; hold_sfx = 2; break;
    case 0x2b: dirty = 2; hold_music = 1; break;
    case 0x2c: dirty = 2; hold_music = 2; break;
    case 0x2d: dirty = 2; hold_sfx = 3; break;
    case 0x2e: dirty = 2; hold_music = 3; break;
    case 0x39: step_snapshot = static_cast<uint8_t>(options.game_speed()); dirty = 2; hold_speed = 1; break;
    case 0x3a: dirty = 2; hold_speed = 2; step_snapshot = static_cast<uint8_t>(options.game_speed()); break;
    case 0x3b: step_snapshot = static_cast<uint8_t>(options.difficulty()); dirty = 2; hold_difficulty = 1; break;
    case 0x3c: dirty = 2; step_snapshot = static_cast<uint8_t>(options.difficulty()); hold_difficulty = 2; break;
    case 0x3d: step_snapshot = static_cast<uint8_t>(options.scroll_speed()); dirty = 2; hold_scroll = 1; break;
    case 0x3e: dirty = 2; step_snapshot = static_cast<uint8_t>(options.scroll_speed()); hold_scroll = 2; break;
    case 0x41: dirty = 2; hold_speed = 3; break;
    case 0x42: dirty = 2; hold_difficulty = 3; break;
    case 0x43: dirty = 2; hold_scroll = 3; break;
    case 0: break;
    default: {
        auto r1 = redraw(measure, draw);
        auto r2 = redraw(measure, draw);
        fx.insert(fx.end(), r1.begin(), r1.end());
        fx.insert(fx.end(), r2.begin(), r2.end());
        break;
    }
    }
    return fx;
}

std::vector<OptionsEffect> OptionsScreen::tick(
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    std::vector<OptionsEffect> fx;
    int32_t x = static_cast<int32_t>(cursor_x);
    if (quit_latch != 0) draw(OptionsDraw::sprite(kCampaignArt, 0x16, 0, 0));
    if (scroll_direction != 0 && (scroll_up != 0 || scroll_down != 0) && briefing_shown != 0) {
        int32_t v = briefing_first;
        if (scroll_direction > 0) {
            if (!(v > first_lines) && briefing_lines > 0x14) v = wrap_add(v, scroll_direction);
        } else if (v >= 0 && v <= first_lines) {
            v = wrap_add(v, scroll_direction);
        }
        briefing_first = v;
        if (v < 0) { briefing_first = 0; scroll_up_lit = 0; }
        dirty = 1;
        auto r = redraw(measure, draw);
        fx.insert(fx.end(), r.begin(), r.end());
        dirty = static_cast<uint8_t>(dirty - 1u);
    }
    if (sub_mode == 4) {
        auto step = [&](int32_t hold, int32_t& v) {
            if (hold == 1) { if (v != 0) { dirty = 2; v -= 1; } }
            else if (hold == 2) { if (v < 0x40) { dirty = 2; v += 1; } }
            else if (hold == 3) {
                if (mode != 3) {
                    if (x78 + 0xd0 > x) v = 0;
                    else if (x78 + 0x109 < x) v = 0x40;
                    else v = wrap_sub(wrap_mul(wrap_sub(x, x78), 64), 0x33e4) / 57;
                } else {
                    if (cursor_x < 0x162) v = 0;
                    else if (cursor_x > 0x19b) v = 0x40;
                    else v = wrap_sub(wrap_mul(x, 64), 0x5864) / 57;
                }
                dirty = 2;
            }
        };
        int32_t sfx = options.sfx_volume(), music = options.music_volume();
        step(hold_sfx, sfx); options.set_sfx_volume(sfx);
        step(hold_music, music); options.set_music_volume(music);
        fx.push_back(OptionsEffect::music_attenuation(options.music_attenuation()));
        auto r = redraw(measure, draw);
        fx.insert(fx.end(), r.begin(), r.end());
        dirty = static_cast<uint8_t>(dirty - 1u);
        return fx;
    }
    if (sub_mode == 6) {
        auto step = [&](int32_t hold, int32_t& v, bool tables_flag) {
            if (hold == 1 || hold == 2) {
                if (now <= hold_time + 0x50u) return;
                if (hold == 1) { if (v != 0) { dirty = 2; v -= 1; } }
                else if (v < 5) { dirty = 2; v += 1; }
                hold_time = now;
                if (tables_flag) fx.push_back(OptionsEffect::speed_tables(v + 1));
            } else if (hold == 3) {
                if (mode != 3) {
                    if (x7c + 0xc1 > x) v = 0;
                    else if (x7c + 0xfa < x) v = 5;
                    else v = wrap_sub(wrap_mul(wrap_sub(x, x7c), 5), 0x3a9) / 57;
                } else {
                    if (cursor_x < 0x16d) v = 0;
                    else if (cursor_x > 0x1a6) v = 5;
                    else v = wrap_sub(wrap_mul(x, 5), 0x705) / 57;
                }
                dirty = 2;
                if (tables_flag) fx.push_back(OptionsEffect::speed_tables(v + 1));
            }
        };
        int32_t sp = options.game_speed(), diff = options.difficulty(), sc = options.scroll_speed();
        step(hold_speed, sp, true); options.set_game_speed(sp);
        step(hold_difficulty, diff, false); options.set_difficulty(diff);
        step(hold_scroll, sc, false); options.set_scroll_speed(sc);
        auto r = redraw(measure, draw);
        fx.insert(fx.end(), r.begin(), r.end());
        dirty = static_cast<uint8_t>(dirty - 1u);
        return fx;
    }
    if (mode == 6) {
        update_hover();
        if (dirty != 0) {
            auto r = redraw(measure, draw, false);
            fx.insert(fx.end(), r.begin(), r.end());
            dirty = static_cast<uint8_t>(dirty - 1u);
        }
        return fx;
    }
    uint8_t cl = dirty;
    if (cl == 0) {
        auto r = redraw(measure, draw, false);
        fx.insert(fx.end(), r.begin(), r.end());
        cl = 1;
    }
    dirty = cl;
    if (now >= redraw_time && cl != 0) {
        update_hover();
        dirty = 0;
        redraw_time = now + 0x3eu;
    }
    return fx;
}

std::vector<OptionsEffect> OptionsScreen::key(int32_t vk) {
    if (vk == 0x1b) {
        if (mode != 6 && mode != 10) return {};
        screen_state = 5; mode = 5;
        confirm = 0;
        return {OptionsEffect::return_to_game(false), OptionsEffect::reseed(),
                OptionsEffect::sfx_attenuation(options.sfx_attenuation())};
    }
    if (vk == 0x78) return {OptionsEffect::f9()};
    if (sub_mode == 5 && vk == 0xd) { dirty = 2; sub_mode = 0; }
    return {};
}

std::vector<OptionsEffect> OptionsScreen::save_keys(const std::vector<std::pair<std::string, uint32_t>>& keys) const {
    std::vector<OptionsEffect> out;
    out.reserve(keys.size());
    for (const auto& [k, a] : keys) out.push_back(OptionsEffect::write_setting(k, options[a]));
    return out;
}

std::vector<OptionsEffect> OptionsScreen::save_game() const { return save_keys(GameOptions::game_keys()); }
std::vector<OptionsEffect> OptionsScreen::save_sound() const { return save_keys(GameOptions::sound_keys()); }

std::vector<OptionsEffect> OptionsScreen::apply() const {
    return {OptionsEffect::speed_tables(options.game_speed() + 1),
            OptionsEffect::subtitles(options.subtitles() != 0)};
}

std::vector<OptionsEffect> OptionsScreen::back_to_game() {
    screen_state = 5; mode = 5;
    return {OptionsEffect::return_to_game(true),
            OptionsEffect::sfx_attenuation(options.sfx_attenuation()),
            OptionsEffect::reseed()};
}

std::vector<OptionsEffect> OptionsScreen::confirm_yes() {
    confirm = 0; confirm_hover = 1;
    if (confirm_action == 7) {
        std::vector<OptionsEffect> fx;
        bool from_mission = (mode == 6);
        if (from_mission) {
            fx.push_back(OptionsEffect::music(-1));
            fx.push_back(OptionsEffect::music(1));
            fx.push_back(OptionsEffect::end_mission());
        }
        teardown(); screen_state = 1;
        fx.push_back(OptionsEffect::music(-1));
        fx.push_back(OptionsEffect::music(8));
        fx.push_back(OptionsEffect::main_menu(from_mission));
        return fx;
    }
    if (confirm_action == 0xf) {
        teardown();
        return {OptionsEffect::quit()};
    }
    if (confirm_action == 0x10) {
        teardown(); screen_state = 5; mode = 5;
        return {OptionsEffect::music(-1), OptionsEffect::music(options.music_track()),
                OptionsEffect::restart(), OptionsEffect::end_mission(),
                OptionsEffect::return_to_game(false),
                OptionsEffect::sfx_attenuation(options.sfx_attenuation())};
    }
    return {};
}

std::vector<OptionsEffect> OptionsScreen::release(
    int16_t x, int16_t y,
    const std::function<int32_t(const OptionsDraw&)>& measure,
    const std::function<void(const OptionsDraw&)>& draw) {
    std::vector<OptionsEffect> fx;
    auto append = [&](const std::vector<OptionsEffect>& v) { fx.insert(fx.end(), v.begin(), v.end()); };
    auto finish = [&]() {
        if (pressed != -1 && (sub_mode == 6 || sub_mode == 4)) dirty = 2;
        pressed = -1;
    };
    if (confirm != 0) {
        if (confirm_hover == 1) append(confirm_yes());
        else if (confirm_hover == 2) {
            if (mode == 3 && quit_latch != 0) quit_latch = 0;
            confirm = 0;
        }
        finish();
        return fx;
    }
    if (mode == 3 && sub_mode == 3) { sub_mode = 0; return fx; }
    scroll_up = 0; scroll_down = 0; scroll_direction = 0;
    hold5c = 0; hold_sfx = 0; hold_music = 0; hold_speed = 0; hold_difficulty = 0; hold_scroll = 0;
    if (sub_mode == 5) { sub_mode = 0; dirty = 2; return fx; }
    if (hit(x, y) != pressed) { finish(); return fx; }
    int32_t id = pressed;
    if (mode == 3 && panel_open != 0 &&
        (id == 4 || id == 7 || id == 0x12 || id == 0xf || id == 1 || id == 2 || id == 5 || id == 0x15)) {
        pressed = -1; return fx;
    }
    if (mode == 3 && panel_open == 0 && id > 0x24) { pressed = -1; return fx; }
    if (mode == 3 && game_panel != 0 && !((id >= 0x39 || id == 0xe || id == 0) && id <= 0x4d)) { pressed = -1; return fx; }
    if (mode == 3 && sound_panel != 0 && !((id >= 0x25 || id == 0xa || id == 0xd || id == 0) && id <= 0x36)) {
        pressed = -1; return fx;
    }
    switch (id) {
    case 0:
        if (panel_open == 0) {
            teardown(); sub_mode = 0;
            previous_mode = 3; screen_state = 5; mode = 5; tutorial_index = 0;
            fx.push_back(OptionsEffect::start_campaign_mission());
        } else {
            append(save_game()); append(save_sound());
            panel_open = 0; sound_panel = 0; game_panel = 0; briefing_shown = 1; scroll_up_lit = 1;
            teardown(); register_campaign(); campaign_idle(draw);
            append(redraw(measure, draw, false));
            sub_mode = 0;
            update_hover();
            dirty = static_cast<uint8_t>(dirty - 1u);
        }
        break;
    case 1: fx.push_back(OptionsEffect::load_game()); break;
    case 2: mode = 0; previous_mode = 5; fx.push_back(OptionsEffect::tutorial_lessons()); break;
    case 4: if (mode != 3) { teardown(); campaign_idle(draw); } break;
    case 5: pending_tutorial = tutorial_index; fx.push_back(OptionsEffect::cinematics()); break;
    case 7:
        if (mode == 6) open_confirm(7);
        else {
            screen_state = 1; teardown();
            fx.push_back(OptionsEffect::music(-1));
            fx.push_back(OptionsEffect::music(8));
            fx.push_back(OptionsEffect::main_menu(false));
        }
        break;
    case 0xa: case 0xd:
        if (mode == 6) { teardown(); register_sound(); }
        else if (mode == 3) { briefing_shown = 0; panel_open = 1; sound_panel = 1; game_panel = 0; register_campaign_sound(); }
        break;
    case 0xe:
        dirty = 2;
        append(tick(measure, draw)); append(tick(measure, draw));
        if (mode == 6) { teardown(); register_game(); }
        else if (mode == 3) { briefing_shown = 0; panel_open = 1; game_panel = 1; sound_panel = 0; register_campaign_game(); }
        break;
    case 0xf:
        if (mode == 3) { dirty = 2; quit_latch = 1; }
        open_confirm(0xf);
        break;
    case 0x10: if (tutorial_index != -1) open_confirm(0x10); break;
    case 0x11: dirty = 2; sub_mode = 5; break;
    case 0x12:
        teardown(); sub_mode = 0; screen_state = 1; hold_time = 0;
        measure_first = 1; briefing_lines = 0; first_lines = 0; briefing_first = 0; scroll_direction = 0;
        previous_mode = 3; mode = 1; tutorial_index = -1;
        fx.push_back(OptionsEffect::music(-1));
        fx.push_back(OptionsEffect::music(8));
        fx.push_back(OptionsEffect::main_menu(false));
        break;
    case 0x13:
        dirty = 2; teardown();
        fx.push_back(OptionsEffect::save_game());
        if (mode == 6) append(setup_options_list(measure, draw));
        break;
    case 0x14: teardown(); append(back_to_game()); break;
    case 0x15: fx.push_back(OptionsEffect::credits()); break;
    case 0x21:
        if (sub_mode == 6) append(save_game()); else if (sub_mode == 4) append(save_sound());
        if (mode != 6 || sub_mode == 6) append(apply());
        append(back_to_game());
        break;
    case 0x22:
        options.values = snapshot;
        dirty = 2;
        append(tick(measure, draw)); append(tick(measure, draw));
        teardown();
        if (sub_mode == 4) append(save_sound()); else if (sub_mode == 6) append(save_game());
        sub_mode = 0; dirty = 2;
        if (mode == 6) append(setup_options_list(measure, draw));
        else { append(apply()); register_campaign(); }
        break;
    case 0x23: case 0x24: dirty = 2; break;
    case 0x25: dirty = 2; options.set_sfx_on(0); break;
    case 0x26: dirty = 2; options.set_sfx_on(1); break;
    case 0x27: dirty = 2; options.set_music_on(0); fx.push_back(OptionsEffect::music(-1)); break;
    case 0x28:
        dirty = 2; options.set_music_on(1);
        fx.push_back(OptionsEffect::music(-1));
        fx.push_back(OptionsEffect::music(options.music_track()));
        break;
    case 0x29: case 0x2a: case 0x2d: dirty = 2; hold_sfx = 0; break;
    case 0x2b: case 0x2c: case 0x2e: dirty = 2; hold_music = 0; break;
    case 0x39: case 0x3a: case 0x41:
        dirty = 2;
        if (static_cast<int32_t>(step_snapshot) == options.game_speed() && (id == 0x39 || id == 0x3a)) {
            if (id == 0x39) { if (options.game_speed() != 0) options.set_game_speed(options.game_speed() - 1); }
            else if (options.game_speed() < 5) options.set_game_speed(options.game_speed() + 1);
            fx.push_back(OptionsEffect::speed_tables(options.game_speed() + 1));
        }
        hold_speed = 0;
        break;
    case 0x3b: case 0x3c: case 0x42:
        dirty = 2;
        if (static_cast<int32_t>(step_snapshot) == options.difficulty()) {
            if (id == 0x3b) { if (options.difficulty() != 0) options.set_difficulty(options.difficulty() - 1); }
            else if (id == 0x3c && options.difficulty() < 5) options.set_difficulty(options.difficulty() + 1);
        }
        hold_difficulty = 0;
        break;
    case 0x3d: case 0x3e: case 0x43:
        dirty = 2;
        if (static_cast<int32_t>(step_snapshot) == options.scroll_speed()) {
            if (id == 0x3d) { if (options.scroll_speed() != 0) options.set_scroll_speed(options.scroll_speed() - 1); }
            else if (id == 0x3e && options.scroll_speed() < 5) options.set_scroll_speed(options.scroll_speed() + 1);
        }
        hold_scroll = 0;
        break;
    case 0x3f: dirty = 2; options.set_subtitles(1); break;
    case 0x40: if (sound_device) { dirty = 2; options.set_subtitles(0); } break;
    case 0x44: dirty = 2; options.set_health_bars(1); break;
    case 0x45: dirty = 2; options.set_health_bars(0); break;
    case 0x46: dirty = 2; tips = 1; fx.push_back(OptionsEffect::tips(1)); break;
    case 0x47: dirty = 2; tips = 0; fx.push_back(OptionsEffect::tips(0)); break;
    case 0x48: dirty = 2; options.set_voices(1); break;
    case 0x49: dirty = 2; options.set_voices(0); break;
    case 0x4a: dirty = 2; options.set_use_food(1); break;
    case 0x4b: dirty = 2; options.set_use_food(0); break;
    case 0x4c: dirty = 2; options.set_friendly_fire(1); break;
    case 0x4d: dirty = 2; options.set_friendly_fire(0); break;
    default:
        if (id >= 0x2f && id <= 0x36) {
            dirty = 2; options.set_music_track(id - 0x2f);
            fx.push_back(OptionsEffect::music(-1));
            if (options.music_on() != 0) fx.push_back(OptionsEffect::music(options.music_track()));
        }
        break;
    }
    finish();
    return fx;
}

} // namespace ww2
