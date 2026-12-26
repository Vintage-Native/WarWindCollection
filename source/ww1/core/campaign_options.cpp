#include "core/main_menu.hpp"
#include "core/save.hpp"
#include "core/mission_start.hpp"
#include "core/pass_maps.hpp"
#include <string_view>

namespace ww1 {

// 0x471529 and 0x46f23c.
void MainMenu::clear_options() {
    auto node = memory.u32(0x4b7700, 0x471529);
    while (node) {
        const auto next = memory.u32(node + 14, 0x471532);
        heap.free(node);
        node = next;
    }
    memory.w32(0x4b7700, 0, 0x471548);
    memory.w32(0x4b76f8, 0, 0x47154e);
}

// The menus keep TextState before the mission's font globals are mapped.
// Once available, the HUD reads the same 0x43fcfc result from memory.
void MainMenu::store_menu_font() {
    if (!tables) return;
    memory.w32(0x556984, text.font, 0x43fd03);
    memory.w8(0x556988, text.spacing, 0x43fd1a);
}

void MainMenu::leave_options() {
    clear_options();
    const auto destination = memory.u32(0x4b7704, 0x471542);
    if (destination == 4 || destination == 5) {
        set_font(resources, text, 0x800100e9 + memory.u8(0x4b342e, 0x471560) * 4);
        store_menu_font();  // 0x47156d
    }
}

// 0x41147c, EAX volume. Active DirectSound buffers require SetVolume.
void MainMenu::set_effects_volume(int volume) {
    memory.w32(0x4c2c1c, 0, 0x411489);
    for (unsigned offset = 12; offset < 0x84; offset += 12)
        if (const auto sound = memory.u32(0x4c2964 + offset, 0x41148f)) {
            if (effects) memory.w32(0x4c2c1c, effects->volume(sound, volume), 0x4114a0);
            else display.buffer_volume(memory, sound, volume, 0x41149d);
        }
}

// 0x414048 with EAX 0x41fd58, called by both pause exit paths.
void MainMenu::return_to_game() {
    memory.w32(0x4b2638, 1, 0x414059);
    leave_options();
    memory.w32(0x4b25a4, 0x41fd58, 0x41406c);
    // 0x41ff78 sees mode 6 and skips mission initialization.
    memory.w8(0x4b264c, 0xff, 0x41ff6f);
    memory.w32(0x4b2638, 0, 0x41407e);
}

// 0x46e094. Both a timer and a button press can arm the hover redraw.
void MainMenu::option_hover() {
    if (memory.u32(0x4b7744, 0x46e09b)) {
        const auto x = static_cast<std::int16_t>(memory.u16(0x4c2c25, 0x413ea0));
        const auto y = static_cast<std::int16_t>(memory.u16(0x4c2c27, 0x413ea0));
        unsigned choice = 0;
        if (y >= 250 && y <= 270) {
            if (x >= 265 && x <= 297) choice = 1;
            else if (x >= 350 && x <= 374) choice = 2;
        }
        memory.w16(0x5e1d94, choice, choice == 1 ? 0x46e0d2 : choice == 2 ? 0x46e103 : 0x46e11d);
        memory.w8(0x5e1d97, 1, choice == 1 ? 0x46e183 : choice == 2 ? 0x46e10c : 0x46e124);
        return;
    }
    if (memory.u32(0x4b7708, 0x46e133) > 2) return;
    const auto old = memory.u32(0x4b76fc, 0x46e15b);
    const auto hit = option_hit(memory.u32(0x4c2c25, 0x413ea0));
    memory.w32(0x4b76fc, hit, 0x46e16c);
    if (memory.u32(0x4b6e84, 0x46e166) == 6 && !memory.u8(0x5e1d97, 0x46e176) && hit != old)
        memory.w8(0x5e1d97, 1, 0x46e183);
}

// 0x471581 -> 0x46e7b8. EAX virtual key and result, plain RET.
Passage MainMenu::option_key(unsigned key) {
    if (key == 0x1b) {
        if (memory.u32(0x4b6e84, 0x46e7cc) == 6) {
            memory.w32(0x4b7704, 5, 0x46e7e3);
            return_to_game();
            memory.w32(0x4b6e84, 5, 0x46e7f4);
            if (memory.u32(0x4b66ec, 0x46e7ee) == 1) return {0, 0x46e7ff};
            rng.seed(memory.u32(0x4c29ec, 0x410988));
            set_effects_volume(memory.u8(0x4b76b0, 0x46e82b) ? 20 * memory.u8(0x4b76b2, 0x46e836) - 1280 : -10000);
            memory.w32(0x4b7744, 0, 0x46e85d);
        }
        return {1, 0};
    }
    if (key == 0x78) return capture_screen();
    const auto field = memory.u32(0x4b7708, 0x46e88b);
    if (field == 5 && key == 13) {
        memory.w8(0x5e1d97, 2, 0x46e89d);
        memory.w32(0x4b7708, 0, 0x46e8a3);
    }
    if (field != 1 && field != 2) return {};
    if (key == 13) {
        memory.w32(0x4b7708, 0, field == 1 ? 0x46e8c4 : 0x46ea0e);
        return {};
    }
    const unsigned player = memory.u8(0x4b342c, field == 1 ? 0x46e8d1 : 0x46ea1a);
    const unsigned start = 0x5440f8 + 257 * (player - 1) + (field == 1 ? 0 : 21);
    unsigned end = start;
    while (memory.u8(end, field == 1 ? 0x46e8f9 : 0x46ea44)) ++end;
    if (key == 8) {
        if (end != start) memory.w8(end - 1, 0, field == 1 ? 0x46e900 : 0x46ea4b);
        return {};
    }
    const auto c = key_character(key);
    if (end - start >= 20 || !(memory.u8(0x4b23f4 + std::uint8_t(c + 1), 0x46e94b) & 0xe6)) return {};
    const auto name = std::span(campaign).subspan(start - 0x5440f8, 21);
    if (text_width(resources, text, name) + glyph_advance(resources, text, c) >= 96) return {};
    memory.w8(end, c, field == 1 ? 0x46e9c2 : 0x46eb17);
    // Both paths rescan after replacing the terminator.
    while (memory.u8(end, field == 1 ? 0x46e9e3 : 0x46eb3c)) ++end;
    memory.w8(end, 0, field == 1 ? 0x46e9ec : 0x46eb45);
    return {};
}

// 0x46cba0 appends an 18-byte packed node. The next link is unaligned.
void MainMenu::append_option(unsigned action, unsigned x, unsigned y, unsigned right, unsigned bottom,
                             unsigned sound) {
    unsigned link = 0x4b7700;
    while (const auto node = memory.u32(link, 0x46cbc8)) link = node + 14;
    const auto node = heap.malloc(18);
    if (!node) throw Unmapped{0x410585};
    memory.w32(link, node, 0x46cbe1);
    memory.w32(node + 14, 0, 0x46cbe6);
    memory.w16(node, x, 0x46cbed);
    memory.w16(node + 2, y, 0x46cbf0);
    memory.w16(node + 4, right, 0x46cbf4);
    memory.w16(node + 8, action, 0x46cbfc);
    memory.w16(node + 6, bottom, 0x46cc00);
    memory.w32(node + 10, sound, 0x46cc08);
    memory.w32(0x4b76f8, memory.u32(0x4b76f8, 0x46cc0b) + 1, 0x46cc0b);
}

// 0x4705b4. The slider tracks overlap the arrows, so preserve list order.
void MainMenu::enter_sound_options() {
    clear_options();
    const unsigned x = memory.u16(0x4b7728, 0x4705cd);
    const unsigned y = memory.u16(0x4b7724, 0x4705b7);
    for (unsigned row = 0; row < 2; ++row) {
        const unsigned top = y + 33 + row * 32;
        append_option(26 + row * 2, x + 126, top, x + 152, top + 16, 0x800201eb);
        append_option(27 + row * 2, x + 160, top, x + 176, top + 16, 0x800201eb);
        append_option(30 + row * 2, x + 192, top, x + 208, top + 16, 0x800201ea);
        append_option(31 + row * 2, x + 272, top, x + 288, top + 16, 0x800201ea);
        append_option(34 + row, x + 208, top, x + 281, top + 16, 0);
    }
    for (unsigned row = 0; row < 10; ++row) {
        const unsigned top = y + 89 + row * 25;
        append_option(36 + row, x + 32, top, x + 48, top + 16, 0x800201ea);
    }
    append_option(22, x + 36, y + 339, x + 90, y + 393, 0x800201e8);
    append_option(23, x + 214, y + 339, x + 268, y + 393, 0x800201e9);
    memory.w32(0x4b7708, 4, 0x470ce7);
    memory.w8(0x5e1d97, 2, 0x470ced);
}

// 0x46ff30. The arrows precede the overlapping slider tracks in the hit list.
void MainMenu::enter_game_options() {
    memory.w8(0x5e1d97, 2, 0x46f5b6);
    for (int i = 0; i < 2; ++i) idle_options(memory.u32(0x4c29ec, 0x410988));
    clear_options();
    const unsigned x = memory.u16(0x4b772c, 0x46ff49), y = memory.u16(0x4b7730, 0x46ff33);
    for (unsigned row = 0; row < 3; ++row) {
        const auto top = y + 32 + 32 * row;
        append_option(46 + 2 * row, x + 177, top, x + 193, top + 16, 0x800201ea);
        append_option(47 + 2 * row, x + 257, top, x + 273, top + 16, 0x800201ea);
        append_option(54 + row, x + 193, top, x + 266, top + 16, 0);
    }
    for (unsigned row = 0; row < 4; ++row) {
        const auto top = y + 128 + 32 * row, action = row ? 56 + 2 * row : 53;
        append_option(action, x + 223, top, x + 239, top + 16, 0x800201eb);
        append_option(action - 1, x + 257, top, x + 273, top + 16, 0x800201eb);
    }
    append_option(22, x + 45, y + 277, x + 99, y + 331, 0x800201e8);
    append_option(23, x + 223, y + 277, x + 277, y + 331, 0x800201e9);
    memory.w32(0x4b7708, 6, 0x4705a3);
    memory.w8(0x5e1d97, 2, 0x4705a9);
}

// 0x41595c, EAX speed plus one, plain RET. Both delay tables use signed words.
void MainMenu::update_speed() {
    const int speed = memory.u8(0x4b76b5, 0x46c6a6) + 1;
    const int half = (speed + 1) / 2;
    for (unsigned i = 0; i < 20; i += 2) {
        const auto base = static_cast<std::int16_t>(memory.u16(0x4b268c + i, 0x415980));
        memory.w16(0x4b26a0 + i, (base + speed / 2) / speed, 0x415998);
        memory.w16(0x4b26b4 + i, (base + half / 2) / half, 0x4159a9);
    }
}

// 0x46c6a4 and 0x46f462.
void MainMenu::apply_game_settings() {
    update_speed();
    auto flags = memory.u8(0x5e1da1, 0x46c6ba);
    memory.w8(0x5e1da1, memory.u8(0x4b76b8, 0x46c6b1) ? flags | 40 : flags & ~40, 0x46c6ba);
}

void MainMenu::adjust_game_setting(unsigned row, unsigned mode) {
    const auto at = 0x4b76b5 + row;
    const int value = memory.u8(at, 0x46e454);
    int next = value;
    if (mode == 1 && value) --next;
    if (mode == 2 && value < 5) ++next;
    if (mode == 3) {
        const int x = static_cast<std::int16_t>(memory.u16(0x4c2c25, 0x413ea0));
        const int delta = x - int(memory.u32(0x4b772c, 0x46e4b9)) - 193;
        next = delta < 0 ? 0 : delta > 57 ? 5 : (5 * delta + 28) / 57;
    }
    if (next != value || mode == 3) {
        memory.w8(at, next, 0x46e50b);
        memory.w8(0x5e1d97, 2, 0x46e51a);
    }
    if (!row) update_speed();
}

// 0x46d791, field 6.
void MainMenu::draw_game_options(unsigned now) {
    const int x = memory.u32(0x4b772c, 0x46d7a7), y = memory.u32(0x4b7730, 0x46d7a1);
    panel_box(memory.u32(0x5e1d78, 0x46d7ad), x, y, 20, 18, now);
    const auto id = memory.u32(0x5e1d7c, 0x46d7c5);
    sprite(id, 6, x + 33, y + 271);
    const TextTarget target{blitter, draw, frames, &display.back};
    constexpr unsigned labels[] = {0x28f, 0x290, 0x291, 0x292, 0x293, 0x42e, 0x42f};
    for (int i = 0; i < 7; ++i) {
        move_to(text, x + 31, y + 34 + 32 * i);
        draw_text(resources, text, target, resources.entry(0x80000000 + labels[i]));
    }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j)
            draw_centred(resources, text, target, x + 219 + 34 * j, y + 146 + 32 * i, 24,
                         resources.entry(0x80000283 + j));
    const auto pressed = memory.u32(0x4b76f4, 0x46dbef);
    for (auto node = memory.u32(0x4b7700, 0x46d9e6); node; node = memory.u32(node + 14, 0x46dd41)) {
        const unsigned action = memory.u16(node + 8, 0x46d9f4);
        const int left = memory.u16(node, 0x46db10), top = memory.u16(node + 2, 0x46db0c);
        if (action == 22 || action == 23) {
            if (pressed == action) sprite(id, action - 15, x + 33, y + 271);
        } else if (action >= 46 && action <= 51) {
            if (!(action & 1)) sprite(id, 0, left, top);
            if (pressed == action) sprite(id, 12 + (action & 1), left - 80 * int(action & 1), top);
        } else if (action >= 54 && action <= 56) {
            const int value = memory.u8(0x4b76b5 + action - 54, 0x46dc52);
            sprite(id, 1, left + (57 * value + 2) / 5, top);
        } else {
            unsigned enabled = 0;
            if (action == 59 || action == 60) {
                if (memory.u32(0x4b66ec, 0x48dd1d) != 1) {
                    if (!read_tips) throw Unmapped{0x478a6c};
                    const auto tip = read_tips();
                    memory.w32(0x4ba514, tip, 0x48dd35);
                    enabled = tip != 0;
                }
            } else enabled = memory.u8(action <= 53 ? 0x4b76b8 : action <= 58 ? 0x4b76b9 : 0x4b76ba, 0x46dacc);
            const bool right = action == 52 || action == 57 || action == 59 || action == 61;
            sprite(id, 2 + (enabled ^ right), left, top);
        }
    }
}

// 0x471020. Entering pause and returning from its submenus both repaint the mission.
void MainMenu::build_pause_options() {
    const auto side = memory.u8(0x4b342e, 0x4712da);
    memory.w32(0x4b6e84, 6, 0x471030);
    unsigned y = 120;
    for (unsigned action : {19, 1, 13, 14, 16, 17, 7, 20, 15}) {
        append_option(action, 144, y, 464, y + 20);
        y += 20;
    }
    memory.w32(0x5e1d78, 0x800100c5 + side, 0x471284);
    memory.w8(0x5e1d97, 2, 0x471290);
    memory.w32(0x4b76f4, 0xffffffff, 0x471298);
    memory.w32(0x4b7708, 0, 0x4712a3);
    memory.w32(0x5e1d7c, 0x8004000a + side, 0x4712b7);
    paint_pause_pages();
}

// 0x471284 and 0x46ebd5 both draw the frozen mission and panel on each page.
void MainMenu::paint_pause_pages(bool hover) {
    const auto side = memory.u8(0x4b342e, 0x46ebd7);
    for (unsigned pass = 0; pass < 2; ++pass) {
        const auto old = set_font(resources, text, 0x800100e9 + 4 * side);
        draw_paused_game();
        set_font(resources, text, old);
        draw_options(memory.u32(0x4c29ec, 0x410988));
        if (hover) option_hover();
        const auto result = present_screen(memory, display);
        if (result.unported) throw Unmapped{result.unported};
        if (!pass && unit_trace) unit_trace->first_pause_frame = display.front.pixels;
    }
}

// Message 0x1c is also sent by the file error handler. 0x41f454(0)
// checks the two offscreen surfaces for loss. Both live in CPU memory.
void MainMenu::repaint_screen() {
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    auto& m = memory;
    const auto handler = m.u32(0x4b25a4, 0x414eb8);
    if (handler == 0x47f240) {
        if (m.u32(0x4ba45c, 0x47f392)) {
            check(redraw_terrain());
            check(draw_minimap(m, map_surface));
            check(help_screen(0x1c));
        }
        return;
    }
    if (handler == 0x471d54 || handler == 0x47182c || handler == 0x4786c4 || handler == 0x48a398)
        return;
    const auto mode = m.u32(0x4b6e84, 0x47159e);
    if (handler == 0x41fd58 || (handler == 0x4713e8 && (mode == 5 || mode == 6))) {
        check(redraw_terrain());
        check(draw_minimap(m, map_surface));
        if (handler == 0x41fd58) m.w8(0x4b264c, 0xff, 0x4201a4);
        else paint_pause_pages(true);
        return;
    }
    const auto now = m.u32(0x4c29ec, 0x410988);
    for (int pass = 0; pass < 2; ++pass) {
        if (handler == 0x468bf0) {
            draw_background();
        } else if (handler == 0x46c06c) {
            if (static_cast<std::int8_t>(m.u8(0x4b6f1c, 0x46c2b2)) >= 2) draw_briefing_page(now);
            else draw_briefing_roster(now);
        } else if (handler == 0x4713e8) {
            draw_options(now);
            option_hover();
        } else throw Unmapped{0x414eb8};
        check(present_screen(m, display));
    }
}

// 0x41051c -> 0x4102c0. Caller removes the level, format and optional arguments.
// Used by file dialogs and the state 105 arrival in the game handler.
void MainMenu::report_message(unsigned level, unsigned message, unsigned label, unsigned offset,
                              const std::string& source) {
    auto& m = memory;
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    const auto string_at = [&](unsigned address) {
        std::string s;
        while (const auto c = m.u8(address++, 0x41032f)) s.push_back(c);
        return s;
    };
    m.w32(0x4c2b2c, m.u32(0x4c2b2c, 0x4102cf) + 1, 0x4102e5);
    check(hide_notice(m, &display));
    const auto caption = string_at(m.u32(0x4b2604 + 4 * level, 0x4103f9));
    auto body = string_at(message);
    if (message == 0x4b09ac || message == 0x4b09cc) {
        body.replace(body.find("%s"), 2, source);
    } else if (label) {
        body.replace(body.find("%s"), 2, string_at(label));
        if (message == 0x4b0a70 || message == 0x4b09ec) body.replace(body.find("%d"), 2, std::to_string(offset));
    }
    body += string_at(m.u32(0x4b2614 + 4 * level, 0x410334));
    for (unsigned i = 0; i <= body.size(); ++i) m.w8(0x4c2540 + i, body[i], 0x410346);
    const bool exclusive = m.u32(0x4c2c08, 0x410384) != 0;
    if (!file_message) throw Unmapped{0x41040c};
    const auto answer = file_message(m.u32(0x4b2624 + 4 * level, 0x4103f2), caption, body);
    if ((level == 1 && answer == 7) || (level == 2 && answer == 6)) {
        if (m.u32(0x4ba490, 0x4863dd)) throw Unmapped{0x4863d8};
        if (!post_close) throw Unmapped{0x49a37f};
        post_close();
        throw ReportExit{};
    }

    // 0x410442 skips the 0x1c dispatch if the dialog did not switch display mode.
    if (exclusive) repaint_screen();
    m.w32(0x4c2b2c, m.u32(0x4c2b2c, 0x410498) - 1, 0x4104a5);
    if (m.u32(0x4c2c35, 0x41049f)) display.build_surfaces(m);
    cache.clear();
    check(resume_notice(m, &display));
}

// 0x46f62c and 0x46f6c5. Both single-player dialogs use OPENFILENAMEA.
void MainMenu::options_file(bool save, unsigned packed) {
    auto& m = memory;
    const auto mode = m.u32(0x4b6e84, save ? 0x46f62e : 0x46f6c5);
    if (mode != 6 && (save || mode != 3)) throw Unmapped{save ? 0x46f62cu : 0x46f6c5u};
    file_dialog(save, mode, packed);
}

// 0x46eb58 skips the two pause paints when called from 0x468a87.
void MainMenu::file_dialog(bool save, unsigned mode, unsigned packed) {
    auto& m = memory;
    if (mode == 6) {
        m.w8(0x5e1d97, 2, 0x46f634);
        idle_options(m.u32(0x4c29ec, 0x410988));
        idle_options(m.u32(0x4c29ec, 0x410988));
    }
    // Briefing hides the cursor before two redraws. Menu and pause
    // capture the visible page first and hide the cursor afterwards.
    if (mode == 4) {
        const auto hidden = hide_notice(m, &display);
        if (hidden.unported) throw Unmapped{hidden.unported};
        for (int pass = 0; pass < 2; ++pass) {
            draw_briefing_roster(m.u32(0x4c29ec, 0x410988));
            const auto shown = present_screen(m, display);
            if (shown.unported) throw Unmapped{shown.unported};
            m.w8(0x5e1d02, 0, 0x46bb5c);
        }
    }
    FileDialog dialog{save, {}, {}, {}, {}, display.front.pixels};
    if (mode == 4) {
        m.w8(0x4b74bc, 1, 0x46bb8a);
    } else {
        m.w8(0x4b76bb, 1, 0x46f66d);
        const auto hidden = hide_notice(m, &display);
        if (hidden.unported) throw Unmapped{hidden.unported};
    }
    if (mode == 6 || mode == 3) m.w32(0x61a1e0, 1, save ? 0x46f683 : 0x46f714);
    if (m.u32(0x4b66ec, 0x448994) == 1) throw Unmapped{save ? 0x444680u : 0x444820u};
    const unsigned buffer = save ? 0x4b48e2 : 0x4b49e6;
    for (unsigned i = 0; i < 260; ++i) m.w8(buffer + i, 0, 0x4445d4);
    const auto title = resources.entry(save ? 0x80000294 : 0x80000295);
    const auto filters = resources.entry(0x80000298);
    for (auto ch : title) {
        if (!ch) break;
        dialog.title.push_back(ch);
    }
    for (auto ch : filters) {
        const bool end = !ch && !dialog.filters.empty() && !dialog.filters.back();
        dialog.filters.push_back(ch);
        if (end) break;
    }
    const auto read_string = [&](unsigned field) {
        std::string value;
        auto at = m.u32(field, 0x444629);
        while (const auto ch = m.u8(at++, 0x444629)) value.push_back(ch);
        return value;
    };
    dialog.directory = read_string(0x4b4af4);
    dialog.extension = read_string(0x4b4aec);
    if (!choose_file) throw Unmapped{save ? 0x44466fu : 0x44480fu};
    const auto path = choose_file(dialog);
    bool loaded = false;
    if (!path.empty() && path.size() < 260) {
        for (unsigned i = 0; i < path.size(); ++i) m.w8(buffer + i, path[i], 0x44466f);
        if (save) {
            if (!open_save) throw Unmapped{0x49aa70};
            const auto write = open_save(path);
            if (!write) {
                report_message(2, 0x4b10a4);
                // No continues into 0x444ac0 with a null stream.
                throw Unmapped{0x49ad8e};
            }
            if (mode == 4) prepare_game_storage();
            write_save(m, map_surface.pixels, write,
                       [this](unsigned format, unsigned label, unsigned offset, const std::string& source) {
                           report_message(2, format, label, offset, source);
                       });
        } else {
            if (!read_game) throw Unmapped{0x49aa70};
            if (const auto stream = read_game(path)) {
                prepare_game_storage();
                if (mode == 4) {
                    // First load maps the backing bytes for the existing briefing font.
                    store_menu_font();
                }
                // 0x448c9f blanks both pages before releasing the mission's lists.
                clear_both_pages();
                const auto shown = resume_notice(m, &display);
                if (shown.unported) throw Unmapped{shown.unported};
                cleanup_mission();
                load_game(m, heap, rng, map_surface.pixels, *stream, packed, load_pump,
                          [this](unsigned level, unsigned message, unsigned label, unsigned offset) { report_message(level, message, label, offset); });
                if (mode == 4 && restore_clock) restore_clock(m.u32(0x4c29ec, 0x410b8b));
                reset_options(m);
                for (unsigned at : {0x4b2752, 0x4b2750, 0x4b274e}) m.w16(at, 0, 0x448dae);
                m.w8(0x4b264c, 255, 0x448dd2);
                display.sound(m, m.u8(0x4b76b4, 0x448ddb));
                loaded = true;
            }
        }
    }
    if (mode == 4) {
        display.set_palette(m, 0x80010000);
        m.w8(0x4b74bc, 0, 0x46bc3f);
        const auto resumed = resume_notice(m, &display);
        if (resumed.unported) throw Unmapped{resumed.unported};
        if (loaded && m.u32(0x4b6e84, 0x46bc5c) != 4) resume_briefing_mission();
        return;
    }
    if (mode == 1) m.w32(0x4b6ea0, loaded, 0x468a9c);
    // 0x46eba4 sees EDX=1 after save, and EDX=0 on cancelled load.
    if (save) m.w32(0x4b6e84, mode, 0x46f690);
    cache.clear();
    m.w8(0x4b76bb, 0, 0x46ebc0);
    const auto resumed = resume_notice(m, &display);
    if (resumed.unported) throw Unmapped{resumed.unported};
    if (loaded) resume_loaded_game(mode);
    if (mode == 1) {
        // EAX=0 at 0x468aa1 skips the pause redraw.
        if (loaded) {
            set_font(resources, text, 0x800100e9 + 4 * m.u8(0x4b342e, 0x468ac2));
            store_menu_font();
        }
        return;
    }
    if (!loaded && !save && mode == 6) paint_pause_pages();
    m.w32(0x61a1e0, 0, save ? 0x46f6ac : 0x46f741);
    if (save) build_pause_options();  // 0x46f6bb appends another nine controls.
}

// 0x46bc69, a mission selected from briefing page zero.
void MainMenu::resume_briefing_mission() {
    auto& m = memory;
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    for (unsigned i = 0; i < 0x480; ++i) m.w8(0x545190 + i, 0xff, 0x42a443);
    resources.entry(0x80010019);
    check(initialize_game_lists(m.u32(0x4c29ec, 0x410988)));
    check(build_coarse_map(m));
    check(rebuild_pass_maps(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800)));
    check(draw_minimap(m, map_surface));
    for (unsigned at : {0x4b2752, 0x4b2750, 0x4b274e}) m.w16(at, 0, 0x46bc95);
    check(hide_notice(m, &display));
    for (int pass = 0; pass < 2; ++pass) {
        check(blit_screen(m, display, 0, 0, 480, 640, 0));
        check(present_screen(m, display));
        m.w8(0x5e1d02, 0, 0x46bcd2);
    }
    display.set_palette(m, 0x80010000);
    check(resume_notice(m, &display));
    m.w32(0x4b2638, 1, 0x414059);
    check(reset_44_globals(m));
    m.w32(0x4b25a4, 0x41fd58, 0x41406c);
    m.w8(0x4b264c, 0xff, 0x41ff6f);
    const auto loaded_mode = m.u32(0x4b6e84, 0x41ff69);
    if (loaded_mode != 6 && loaded_mode != 7) throw Unmapped{0x41ff87};
    m.w32(0x4b2638, 0, 0x41407e);
    m.w32(0x4b6e84, 5, 0x46bd0a);
}

// 0x46ec34, EAX previous mode, plain RET. The loaded mode selects the destination.
void MainMenu::resume_loaded_game(unsigned mode) {
    auto& m = memory;
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    if (m.u32(0x4b6e84, 0x46ec3b) == 4) {
        const auto previous = m.u32(0x4b6e88, 0x46ec54);
        m.w32(0x4b7704, 4, 0x46ec5c);
        clear_both_pages();
        display.set_palette(m, 0x80010000);
        const auto side = m.u8(0x4b342e, 0x46eca6);
        check(show_notice(m, resources, 0x800100b9 + side, 0, 0, 0xffffffff, 0, &display));
        check(resume_notice(m, &display));
        m.w32(0x4b2638, 1, 0x414059);
        if (mode == 1) leave_main_screen();
        else leave_options();
        m.w32(0x4b25a4, 0x46c06c, 0x41406c);
        enter_briefing();
        m.w32(0x4b2638, 0, 0x41407e);
        m.w32(0x4b6e84, 4, 0x46eccc);
        m.w32(0x4b6e88, previous, 0x46ecd2);
    } else {
        check(rebuild_pass_maps(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800)));
        check(draw_minimap(m, map_surface));
        check(redraw_terrain());
        clear_both_pages();
        display.set_palette(m, 0x80010000);
        check(resume_notice(m, &display));
        m.w32(0x4b7704, 5, 0x46ed43);
        m.w32(0x4b6e84, mode, 0x46ed49);
        if (mode == 1 || mode == 3) {
            // 0x41ff9a and 0x41ffa3 skip the scenario loader for
            // campaign options and the main menu after list setup.
            m.w32(0x4b2638, 1, 0x414059);
            if (mode == 1) leave_main_screen();
            else leave_options();
            m.w32(0x4b25a4, 0x41fd58, 0x41406c);
            m.w8(0x4b264c, 0xff, 0x41ff6f);
            m.w8(0x5440dd, 0, 0x41ff89);
            check(initialize_game_lists(m.u32(0x4c29ec, 0x410988)));
            m.w32(0x4b2638, 0, 0x41407e);
        } else {
            return_to_game();
        }
        set_effects_volume(m.u8(0x4b76b0, 0x46ed54) ? 20 * m.u8(0x4b76b2, 0x46ed5f) - 1280 : -10000);
        m.w32(0x4b6e84, 5, 0x46ed89);
        m.w8(0x5440dd, 0, 0x46ed8f);
    }
    const auto now = m.u32(0x4c29ec, 0x410988);
    if (restore_clock) restore_clock(now);
    rng.seed(now);
    check(reset_44_globals(m));
    reset_mission_state();
}

// 0x47130c, reached from mode 1 via message 0x1402.
void MainMenu::enter_options() {
    memory.w32(0x4b7708, 0, 0x471327);
    memory.w32(0x4b6e88, memory.u32(0x4b6e84, 0x471322), 0x47132d);
    memory.w32(0x4b76fc, 0xffffffff, 0x471332);
    memory.w32(0x4b7700, 0, 0x471338);
    memory.w32(0x4b76f8, 0, 0x47133e);
    memory.w32(0x4b7724, 25, 0x471344);
    memory.w32(0x4b7728, 328, 0x47134a);
    memory.w32(0x4b772c, 328, 0x471355);
    memory.w32(0x4b7730, 59, 0x47135b);

    if (memory.u32(0x4b6e88, 0x47139f) == 5) {
        const auto side = memory.u8(0x4b342e, 0x4713ac);
        const auto notice = show_notice(memory, resources, 0x800100b9 + side, 0, 0, 0xffffffff, 0, &display);
        if (notice.unported) throw Unmapped{notice.unported};
        memory.w32(0x4b7724, 25, 0x4713c7);
        memory.w32(0x4b7728, 144, 0x4713cd);
        memory.w32(0x4b772c, 144, 0x4713d2);
        memory.w32(0x4b7730, 59, 0x4713d7);
        build_pause_options();
        return;
    }
    build_campaign_options();
}

// 0x470df0, shared with the return from sound, game and faction text.
void MainMenu::build_campaign_options() {
    memory.w32(0x4b6e84, 3, 0x470e16);
    append_option(8, 353, 0, 496, 64);
    append_option(9, 497, 0, 640, 64);
    unsigned top = 64;
    for (unsigned action : {1, 2, 14, 10, 4, 5, 21, 15}) {
        append_option(action, 353, top, 640, top + 43);
        top += 43;
    }
    append_option(0, 353, 408, 403, 480, 0x800201e8);
    append_option(18, 497, 408, 547, 480, 0x800201e9);
    memory.w32(0x4b76f4, 0xffffffff, 0x471006);
    memory.w32(0x5e1d78, 0x800100c9, 0x47100c);
    memory.w32(0x5e1d7c, 0x8004000e, 0x471012);
}

// 0x46f9c0. Keep the selected byte in its original position. The two
// ending flags are latched separately and consumed only by 0x47174c.
void MainMenu::enter_movie_replay() {
    const auto shift = (8u * memory.u8(0x4b342e, 0x46f9cc)) & 31;
    const auto selected = (read_victories ? read_victories() : 0) & (0xffu << shift);
    memory.w32(0x4b7734, selected, 0x46f9e8);
    if (selected & (0x40u << shift)) memory.w32(0x4b7738, 1, 0x46fa01);
    if (selected & (0x80u << shift)) memory.w32(0x4b773c, 1, 0x46fa25);
    const auto chapters = selected & ~(0xc0u << shift);
    memory.w32(0x4b7734, chapters, 0x46fa4b);
    if (!chapters && !memory.u32(0x4b7738, 0x46fa53) && !memory.u32(0x4b773c, 0x46fa5c)) return;
    memory.w32(0x4b2638, 1, 0x414059);
    leave_options();
    memory.w32(0x4b25a4, 0x47182c, 0x41406c);
    memory.w32(0x4b2638, 0, 0x41407e);
}

// Message 0x1401 at 0x471894 dispatches 0x47174c once. Each chapter
// returns to this screen. The next empty timer rebuilds the options.
void MainMenu::idle_movie_replay() {
    if (movie_pending()) return;
    const auto chapters = memory.u32(0x4b7734, 0x471894);
    if (!chapters && !memory.u32(0x4b7738, 0x47189d) && !memory.u32(0x4b773c, 0x4718a6)) {
        memory.w32(0x4b6e84, 1, 0x4718c0);
        memory.w32(0x4b2638, 1, 0x414059);
        memory.w32(0x4b25a4, 0x4713e8, 0x41406c);
        enter_options();
        memory.w32(0x4b2638, 0, 0x41407e);
        display.set_palette(memory, 0x80010001);
        return;
    }
    const unsigned shift = 8u * memory.u8(0x4b342e, 0x471759);
    for (unsigned chapter = 0; chapter < 6; ++chapter) {
        const auto bit = 1u << ((shift + chapter) & 31);
        if (!(chapters & bit)) continue;
        memory.w32(0x4b66e8, chapter + 1, 0x471784);
        memory.w32(0x4b7734, chapters & ~bit, 0x47178d);
        const auto clear = blit_screen(memory, display, 0, 0, 480, 640, 0);
        if (clear.unported) throw Unmapped{clear.unported};
        mission_movie = 2;
        return;
    }
    if (memory.u32(0x4b773c, 0x4717d7)) {
        memory.w32(0x4b773c, 0, 0x4717f3);
        mission_movie = 3;
    } else if (memory.u32(0x4b7738, 0x4717fe)) {
        memory.w32(0x4b7738, 0, 0x471813);
        mission_movie = 5;
    }
}

// 0x46c56a, 0x46f281 and 0x46f2bc all select mode 1 and track 10.
void MainMenu::return_to_main_menu() {
    memory.w32(0x4b7704, 1, 0x46c56a);
    display.sound(memory, 0xffffffff);
    display.sound(memory, 10);
    memory.w32(0x4b2638, 1, 0x414059);
    leave_options();
    memory.w32(0x4b25a4, 0x468bf0, 0x41406c);
    enter_main_screen();
    memory.w32(0x4b2638, 0, 0x41407e);
}

// 0x470cf8, no arguments, plain RET. The measured and displayed
// fonts are selected through two different resource ranges.
void MainMenu::enter_faction_text() {
    clear_options();
    append_option(22, 220, 369, 274, 423, 0x800201e8);
    append_option(23, 398, 369, 452, 423, 0x800201e9);
    append_option(24, 313, 374, 357, 398, 0x800201ea);
    append_option(25, 313, 398, 357, 422, 0x800201ea);
    memory.w8(0x5e1d97, 2, 0x470d87);
    const auto side = memory.u8(0x4b342e, 0x470d95);
    memory.w32(0x4b7708, 3, 0x470d9f);
    memory.w32(0x5e1d88, 0, 0x470daa);
    set_font(resources, text, 0x800100e7 + 4 * side);
    const auto lines = wrapped_lines(resources, text, {blitter, draw, frames, &display.back},
                                     resources.entry(0x80000497 + side), LineMode::measure,
                                     0, 99, 46, 43, 20, 560);
    if (lines.unported) throw Unmapped{lines.unported};
    memory.w32(0x5e1d84, lines.value, 0x470de5);
}

void MainMenu::draw_faction_text(unsigned now) {
    panel_box(memory.u32(0x5e1d78, 0x46d667), 16, 25, 25, 36, now);
    const auto side = memory.u8(0x4b342e, 0x46d675);
    set_font(resources, text, 0x800100fb + side);
    const auto first = static_cast<std::int32_t>(memory.u32(0x5e1d88, 0x46d6ab));
    const auto lines = wrapped_lines(resources, text, {blitter, draw, frames, &display.back},
                                     resources.entry(0x80000497 + side), LineMode::left,
                                     first, first + 15, 40, 43, 20, 560);
    if (lines.unported) throw Unmapped{lines.unported};
    set_font(resources, text, 0x800100f7);
    const auto id = memory.u32(0x5e1d7c, 0x46d6d0);
    sprite(id, 6, 208, 363);
    sprite(id, 9, 313, 374);
    const auto action = memory.u32(0x4b76f4, 0x46d6f5);
    if (action == 22 || action == 23) sprite(id, action - 15, 208, 363);
    if (action == 24 || action == 25) sprite(id, action - 14, 313, 374);
}

unsigned MainMenu::option_hit(unsigned packed, bool sound) const {
    const auto x = packed & 0xffff, y = packed >> 16;
    auto node = memory.u32(0x4b7700, 0x46cb11);
    for (auto n = memory.u32(0x4b76f8, 0x46cb07); n; --n) {
        if (y >= memory.u16(node + 2, 0x46cb1c) && y <= memory.u16(node + 6, 0x46cb22) &&
            x >= memory.u16(node, 0x46cb28) && x <= memory.u16(node + 4, 0x46cb2d))
            return sound ? memory.u32(node + 10, 0x46cb87) : memory.u16(node + 8, 0x46cb33);
        node = memory.u32(node + 14, 0x46cb3f);
    }
    return sound ? 0 : 0xffffffff;
}

void MainMenu::finish_confirmation() {
    if (memory.u32(0x4b76f4, 0x46ef4f) != 0xffffffff) {
        const auto field = memory.u32(0x4b7708, 0x46ef58);
        if (field == 4 || field == 6) memory.w8(0x5e1d97, 2, 0x46ef67);
    }
    memory.w32(0x4b76f4, 0xffffffff, 0x46ef78);
}

void MainMenu::option_button(bool down, unsigned packed) {
    if (memory.u32(0x4b7744, down ? 0x46fb51 : 0x46ef23)) {
        // Both messages use the last timer's choice, even after a pointer move.
        const auto choice = memory.u16(0x5e1d94, down ? 0x46fb62 : 0x46ef2d);
        if (down) {
            if (choice == 1 || choice == 2) play_one_shot(0x800201e7 + choice);
            return;
        }
        if (choice == 1) {
            // 0x46c508 dispatches the saved action, independent of the release point.
            memory.w32(0x4b7744, 0, 0x46c50e);
            const auto action = memory.u32(0x5e1d74, 0x46c519);
            memory.w16(0x5e1d94, 1, 0x46c51e);
            if (action == 7) {
                if (memory.u32(0x4b6e84, 0x46c543) == 6) {
                    if (memory.u32(0x4b66ec, 0x46c4b6) == 1) throw Unmapped{0x46c4bf};
                    display.sound(memory, 0xffffffff);
                    display.sound(memory, 1);
                    cleanup_mission();
                }
                return_to_main_menu();
            } else if (action == 15) {
                if (memory.u32(0x4b66ec, 0x46c4b6) == 1) throw Unmapped{0x46c4bf};
                clear_both_pages();
                if (!post_close) throw Unmapped{0x46c5e2};
                post_close();
            } else if (action == 16) {
                if (memory.u32(0x4b66ec, 0x46c5ee) == 1) throw Unmapped{0x46c5f7};
                display.sound(memory, 0xffffffff);
                display.sound(memory, memory.u8(0x4b76b4, 0x46c618));
                const auto index = 44 * memory.u8(0x544122, 0x46c624) + 4 * memory.u32(0x4b66e8, 0x46c63f);
                const auto scenario = memory.u32(0x4b2774 + index, 0x46c644) - 1;
                // 0x457744 compares the zero-extended tag to the full EAX.
                for (unsigned offset = 0; offset < 140; offset += 10)
                    if (memory.u8(0x4b659d + offset, 0x45774f) == scenario)
                        for (unsigned i = 0; i < 4; ++i) memory.w8(0x4b659a + offset + i, 0, 0x457759);
                cleanup_mission();
                memory.w32(0x4b7704, 5, 0x46c660);
                memory.w32(0x4b6e84, 5, 0x46c666);
                memory.w32(0x4b2638, 1, 0x414059);
                leave_options();
                memory.w32(0x4b25a4, 0x41fd58, 0x41406c);
                // Resume the release after the host supplies LEVELS.DAT to 0x41fd58.
                pending_launch = Launch::restart;
                return;
            } else {
                throw Unmapped{0x46c508};
            }
        }
        if (choice == 2) memory.w32(0x4b7744, 0, 0x46ef49);
        finish_confirmation();
        return;
    }
    if (down) {
        const auto action = option_hit(packed);
        memory.w32(0x4b76f4, action, 0x46fc09);
        if (const auto sound = option_hit(packed, true)) play_one_shot(sound);
        if (action == 24 || action == 25) {
            memory.w32(0x4b770c, action == 24 ? 0xffffffff : 1, 0x46fc71);
            memory.w8(0x5e1d97, 2, 0x46fc77);
            return;
        }
        if (action == 22 || action == 23) {
            memory.w8(0x5e1d97, 2, 0x46fcae);
            return;
        }
        if (action >= 30 && action <= 35) {
            // 0x46fc62. The timer applies the first volume change.
            const bool music = action == 32 || action == 33 || action == 35;
            const unsigned mode = action >= 34 ? 3 : 1 + (action & 1);
            memory.w8(0x5e1d97, 2, 0x46fccb);
            memory.w32(music ? 0x4b7714 : 0x4b7710, mode, 0x46fcd0);
            return;
        }
        if ((action >= 46 && action <= 51) || (action >= 54 && action <= 56)) {
            const auto row = action >= 54 ? action - 54 : (action - 46) / 2;
            if (action < 54) memory.w8(0x5e1d96, memory.u8(0x4b76b5 + row, 0x46fd95), 0x46fda0);
            memory.w8(0x5e1d97, 2, 0x46fd9a);
            memory.w32(0x4b7718 + 4 * row, action >= 54 ? 3 : 1 + (action & 1), 0x46fda5);
            return;
        }
        // 0x46fefa skips the immediate pair of flips for action zero only.
        if (action) {
            for (int i = 0; i < 2; ++i) {
                draw_options(memory.u32(0x4c29ec, 0x410988));
                option_hover();
                const auto result = present_screen(memory, display);
                if (result.unported) throw Unmapped{result.unported};
            }
        }
        return;
    }
    for (unsigned at = 0x4b770c; at <= 0x4b7720; at += 4) memory.w32(at, 0, 0x46ef83);
    if (memory.u32(0x4b7708, 0x46efa7) == 5) {
        // 0x46efc5 returns before the usual pressed-action reset.
        memory.w8(0x5e1d97, 2, 0x46efb9);
        memory.w32(0x4b7708, 0, 0x46efbf);
        return;
    }
    const auto action = option_hit(packed);
    if (action == memory.u32(0x4b76f4, 0x46efe0) && action <= 0x3e) {
        switch (action) {
        case 0: first_briefing(false); break;
        case 1: options_file(false, packed); break;
        case 2: first_briefing(true); break;
        case 4: enter_faction_text(); break;
        case 5: enter_movie_replay(); break;
        case 8: memory.w32(0x4b7708, 1, 0x46f2db); break;
        case 9: memory.w32(0x4b7708, 2, 0x46f2ea); break;
        case 10:
        case 13: enter_sound_options(); break;
        case 14: enter_game_options(); break;
        case 7:
            if (memory.u32(0x4b6e84, 0x46f269) != 6) {
                return_to_main_menu();
                break;
            }
            [[fallthrough]];
        case 15:
        case 16: {
            // 0x46c444 copies the question through its terminating NUL.
            memory.w32(0x4b7744, 1, 0x46c447);
            memory.w32(0x5e1d74, action, 0x46c453);
            memory.w8(0x5e1d97, 1, 0x46c458);
            const auto question = resources.entry(action == 7 ? 0x8000041d : action == 15 ? 0x8000041e : 0x8000041f);
            unsigned dest = 0x5e1d10;
            for (auto c : question) {
                memory.w8(dest++, c, 0x46c495);
                if (!c) break;
            }
            break;
        }
        case 17:
            memory.w8(0x5e1d97, 2, 0x46f5fd);
            memory.w32(0x4b7708, 5, 0x46f603);
            break;
        case 18:
            memory.w32(0x4b7708, 0, 0x46f2b6);
            return_to_main_menu();
            break;
        case 19: options_file(true, packed); break;
        case 20:
            memory.w32(0x4b7704, 5, 0x46f0b2);
            display.set_palette(memory, 0x80010000);
            return_to_game();
            set_effects_volume(memory.u8(0x4b76b0, 0x46f0c7) ? 20 * memory.u8(0x4b76b2, 0x46f0d2) - 1280 : -10000);
            memory.w32(0x4b6e84, 5, 0x46f100);
            if (memory.u32(0x4b66ec, 0x46f0fa) == 1) throw Unmapped{0x46f10b};
            rng.seed(memory.u32(0x4c29ec, 0x410988));
            break;
        case 46: case 47: case 48: case 49: case 50: case 51: {
            const auto row = (action - 46) / 2;
            if (memory.u8(0x5e1d96, 0x46f7f2) == memory.u8(0x4b76b5 + row, 0x46f7fd))
                adjust_game_setting(row, 1 + (action & 1));
            break;
        }
        case 54: case 55: case 56: break;
        case 52: case 53:
            if (action == 52 || memory.u32(0x4b2600, 0x410c7c))
                memory.w8(0x4b76b8, action == 52, 0x46f915);
            break;
        case 57: case 58: memory.w8(0x4b76b9, action == 57, 0x46f94c); break;
        case 59: case 60:
            memory.w32(0x4ba514, action == 59, 0x48dde1);
            if (!save_tips) throw Unmapped{0x4789ec};
            if (!save_tips(action == 59)) throw Unmapped{0x41051c};
            break;
        case 61: case 62: memory.w8(0x4b76ba, action == 61, 0x46f9a0); break;
        case 21: enter_credits(0x4713e8); break;
        case 22:
        case 23: {
            memory.w8(0x5e1d97, 2, 0x46f305);
            idle_options(memory.u32(0x4c29ec, 0x410988));
            idle_options(memory.u32(0x4c29ec, 0x410988));
            clear_options();
            const auto field = memory.u32(0x4b7708, 0x46f32f);
            if ((field == 4 || field == 6) && !write_setting) throw Unmapped{0x4789ec};
            if (field == 4) {
                for (unsigned i = 0; i < std::size(sound_settings); ++i)
                    write_setting(sound_settings[i], memory.u8(0x4b76b0 + i, 0x46f34d + 18 * i));
            } else if (field == 6) {
                for (unsigned i = 0; i < std::size(game_settings); ++i)
                    write_setting(game_settings[i], memory.u8(0x4b76b5 + i, 0x46f3a9 + 18 * i));
            }
            if (memory.u32(0x4b6e84, 0x46f40e) != 6) {
                memory.w32(0x4b7708, 0, 0x46f4ad);
                memory.w8(0x5e1d97, 2, 0x46f4b4);
                apply_game_settings();
                build_campaign_options();
                break;
            }
            if (field == 6) {
                if (memory.u32(0x4b66ec, 0x46f424) == 1) throw Unmapped{0x48a684};
                apply_game_settings();
            }
            memory.w32(0x4b7708, 0, 0x46f48c);
            memory.w8(0x5e1d97, 2, 0x46f492);
            build_pause_options();
            break;
        }
        case 24:
        case 25:
            memory.w8(0x5e1d97, 2, 0x46f2f9);
            break;
        case 26:
        case 27:
            memory.w8(0x5e1d97, 2, 0x46f4e2);
            memory.w8(0x4b76b0, action - 26, action == 26 ? 0x46f4eb : 0x46f4fd);
            break;
        case 28:
        case 29:
            memory.w8(0x5e1d97, 2, 0x46f509);
            memory.w8(0x4b76b1, action - 28, action == 28 ? 0x46f512 : 0x46f535);
            display.sound(memory, 0xffffffff);
            if (action == 29) display.sound(memory, memory.u8(0x4b76b4, 0x46f542));
            break;
        case 30: case 31: case 34:
            memory.w8(0x5e1d97, 2, 0x46f555);
            memory.w32(0x4b7710, 0, 0x46f55b);
            break;
        case 32: case 33: case 35:
            memory.w8(0x5e1d97, 2, 0x46f569);
            memory.w32(0x4b7714, 0, 0x46f56f);
            break;
        default:
            if (action < 36 || action > 45) throw Unmapped{0x46eff7};
            memory.w8(0x4b76b4, action - 36, 0x46f583);
            memory.w8(0x5e1d97, 2, 0x46f58d);
            display.sound(memory, 0xffffffff);
            if (memory.u8(0x4b76b1, 0x46f598)) display.sound(memory, memory.u8(0x4b76b4, 0x46f5a7));
            break;
        }
    }
    if (memory.u32(0x4b76f4, 0x46fa81) != 0xffffffff) {
        const auto field = memory.u32(0x4b7708, 0x46fa8a);
        if (field == 4 || field == 6) memory.w8(0x5e1d97, 2, 0x46fa9a);
    }
    memory.w32(0x4b76f4, 0xffffffff, 0x46faa1);
}

void MainMenu::sprite(unsigned id, int frame, int x, int y) {
    const auto result = draw_frame(blitter, draw, frames, resources.entry(id), id, frame, x, y, 0,
                                   &display.back, nullptr, 0);
    if (result.unported) throw Unmapped{result.unported};
}

void MainMenu::name_box(int x, int y, unsigned now) {
    panel_box(memory.u32(0x5e1d78, 0x46de83), x, y, 1, 7, now);
}

// 0x46c6cc, single-player boxes. The one-row case uses random edge tiles.
void MainMenu::panel_box(unsigned id, int x, int y, int rows, int columns, unsigned now) {
    rng.seed(0x8000);
    const auto border = [&](int base, int row) {
        sprite(id, base, x, row);
        sprite(id, base + 1, x + 16, row);
        for (int i = 2; i < columns; ++i) sprite(id, base + 4 + rng.next() % 4, x + 16 * i, row);
        sprite(id, base + 2, x + 16 * columns, row);
        sprite(id, base + 3, x + 16 * (columns + 1), row);
    };
    border(0, y);
    for (int row = 1; row <= rows; ++row) {
        const int edge = rows == 1 ? 12 : row == 1 ? 8 : row == rows ? 16 : 12;
        const int top = y + row * 16;
        sprite(id, edge == 12 ? 12 + rng.next() % 4 : edge, x, top);
        for (int i = 1; i <= columns; ++i)
            sprite(id, panel_tiles[rng.next() % 4], x + i * 16, top);
        sprite(id, edge == 12 ? 20 + rng.next() % 4 : edge + 3, x + 16 * (columns + 1), top);
    }
    border(24, y + (rows + 1) * 16);
    rng.seed(now);
}

// 0x46d195, field 4 of 0x46d014.
void MainMenu::draw_sound_options(unsigned now) {
    if (memory.u32(0x4b7710, 0x46d195) && !check_channels(0x800201e6))
        play_one_shot(0x800201e6);
    const int x = memory.u32(0x4b7728, 0x46d1f0);
    const int y = memory.u32(0x4b7724, 0x46d1ea);
    panel_box(memory.u32(0x5e1d78, 0x46d1f6), x, y, 25, 17, now);
    const auto id = memory.u32(0x5e1d7c, 0x46d213);
    sprite(id, 6, x + 24, y + 333);
    sprite(id, 0, x + 192, y + 33);
    sprite(id, 0, x + 192, y + 65);
    if (memory.u32(0x4b6e84, 0x46d26c) == 6)
        set_font(resources, text, 0x800100e9 + 4 * memory.u8(0x4b342e, 0x46d277));
    const TextTarget target{blitter, draw, frames, &display.back};
    const auto label = [&](int left, int top, unsigned resource) {
        move_to(text, left, top);
        draw_text(resources, text, target, resources.entry(resource));
    };
    label(x + 31, y + 35, 0x80000281);
    label(x + 31, y + 66, 0x80000282);
    draw_centred(resources, text, target, x + 121, y + 49, 23, resources.entry(0x80000283));
    draw_centred(resources, text, target, x + 155, y + 49, 23, resources.entry(0x80000284));

    const auto pressed = memory.u32(0x4b76f4, 0x46d434);
    for (auto node = memory.u32(0x4b7700, 0x46d320); node; node = memory.u32(node + 14, 0x46d641)) {
        const unsigned action = memory.u16(node + 8, 0x46d32e);
        const int left = memory.u16(node, 0x46d366), top = memory.u16(node + 2, 0x46d362);
        if (action == 22 || action == 23) {
            if (pressed == action) sprite(id, action - 15, x + 24, y + 333);
        } else if (action >= 26 && action <= 29) {
            const auto enabled = memory.u8(0x4b76b0 + (action - 26) / 2, 0x46d35c);
            sprite(id, 2 + (enabled ^ (action & 1)), left, top);
        } else if (action == 30 || action == 32) {
            sprite(id, 0, left, top);
            if (pressed == action) sprite(id, 12, left, top);
        } else if (action == 31 || action == 33) {
            if (pressed == action) sprite(id, 13, left - 80, top);
        } else if (action == 34 || action == 35) {
            const int volume = memory.u8(0x4b76b2 + (action - 34), 0x46d4b9);
            sprite(id, 1, left + (57 * volume + 32) / 64, top);
        } else if (action >= 36 && action <= 45) {
            sprite(id, memory.u8(0x4b76b4, 0x46d5e8) == action - 36 ? 4 : 5, left - 2, top - 4);
            label(left + 32, top + 2, 0x80000261 + action);
        }
    }
}

void MainMenu::draw_options(unsigned now) {
    if (memory.u32(0x4b7744, 0x46d019)) {
        const auto font = 0x800100e9 + 4 * memory.u8(0x4b342e, 0x46d029);
        const TextTarget target{blitter, draw, frames, &display.back};
        set_font(resources, text, font);
        panel_box(memory.u32(0x5e1d78, 0x46d04c), 240, 200, 4, 9, now);
        move_to(text, 260, 220);
        draw_text(resources, text, target, std::span(option_state).first(100));
        const auto choice = memory.u16(0x5e1d94, 0x46d07e);
        move_to(text, 270, 250);
        set_font(resources, text, font + (choice == 1));
        draw_text(resources, text, target, resources.entry(0x80000420));
        move_to(text, 356, 250);
        set_font(resources, text, font + (choice == 2));
        draw_text(resources, text, target, resources.entry(0x80000421));
        set_font(resources, text, font);
        return;
    }
    const auto field = memory.u32(0x4b7708, 0x46d15d);
    if (field == 5 && memory.u32(0x4b6e84, 0x46dd52) == 6) {
        // 0x46ce90 rounds the outer width down to a whole number of tiles.
        const auto left = memory.u32(0x4b7728, 0x46ce9e);
        const int width = static_cast<std::int32_t>((2 * (320u - left) - 37) & ~15u);
        const auto side = memory.u8(0x4b342e, 0x46cec4);
        const auto font = 0x800100e9 + 4 * side;
        set_font(resources, text, font);
        const auto id = 0x8000049c + 20 * side + 2 * memory.u32(0x4b66e8, 0x46cee7);
        const auto lines = [&](LineMode mode, int x, int y) {
            const auto result = wrapped_lines(resources, text, {blitter, draw, frames, &display.back},
                                              resources.entry(id), mode, 0, 99, x, y, 19, width - 52);
            if (result.unported) throw Unmapped{result.unported};
            return result.value;
        };
        const int height = 19 * lines(LineMode::measure, 0, 0);
        const int top = 224 - height / 2;
        panel_box(memory.u32(0x5e1d78, 0x46cf55), left, top - 16, height / 16 + 3, width / 16 - 2, now);
        lines(LineMode::left, left + 26, top + 16);
        set_font(resources, text, font);
        return;
    }
    if (memory.u32(0x4b6e84, 0x46d154) != 6 && field != 6) {
        sprite(0x80040006 + memory.u8(0x4b342e, 0x46d16b), 0, 0, 0);
        set_font(resources, text, 0x800100f7);
    }
    if (field == 3) return draw_faction_text(now);
    if (field == 4) return draw_sound_options(now);
    if (field == 6) return draw_game_options(now);
    if (field > 2) throw Unmapped{0x46d186};
    if (memory.u32(0x4b6e84, 0x46dd52) == 6) {
        const auto font = 0x800100e9 + 4 * memory.u8(0x4b342e, 0x46ddbd);
        panel_box(memory.u32(0x5e1d78, 0x46dd81), memory.u32(0x4b7728, 0x46dd7b), 100, 12, 18, now);
        const TextTarget target{blitter, draw, frames, &display.back};
        for (auto node = memory.u32(0x4b7700, 0x46dd8b); node; node = memory.u32(node + 14, 0x46ddf7)) {
            const auto action = memory.u16(node + 8, 0x46dd9d);
            set_font(resources, text, font + (action == memory.u32(0x4b76fc, 0x46dd97)));
            const int x = memory.u16(node, 0x46ddea), y = memory.u16(node + 2, 0x46dde6);
            draw_centred(resources, text, target, x, y + 5, memory.u16(node + 4, 0x46dde0) - x,
                         resources.entry(0x80000267 + action));
        }
        set_font(resources, text, font);
        return;
    }
    const TextTarget target{blitter, draw, frames, &display.back};
    for (auto node = memory.u32(0x4b7700, 0x46de18); node; node = memory.u32(node + 14, 0x46e081)) {
        const int x = memory.u16(node, 0x46de6e), y = memory.u16(node + 2, 0x46de71);
        const auto action = memory.u16(node + 8, 0x46de2e);
        set_font(resources, text, 0x800100f7 + (action == memory.u32(0x4b76fc, 0x46de28)));
        const auto label = resources.entry(0x80000267 + action);
        if (action == 8 || action == 9) {
            draw_centred(resources, text, target, x, y, 96, label);
            name_box(x - 20, y + 16, now);
            draw_centred(resources, text, target, x, y + 32, 96,
                         std::span(campaign).subspan(action == 8 ? 0 : 21));
            if (field == action - 7u) draw_char(resources, text, target, '_');
            continue;
        }
        if (action == 0 || action == 18)
            draw_centred(resources, text, target, x - 23, y + 55, 96, label);
        else {
            move_to(text, x + 45, y + 15);
            draw_text(resources, text, target, label);
        }
        const auto frame = static_cast<std::int16_t>(memory.u16(0x4b76c0 + 2 * action, 0x46e049));
        if (frame != -1)
            sprite(memory.u32(0x5e1d7c, 0x46e077), frame + (action == memory.u32(0x4b76f4, 0x46e05a)), x, y);
    }
}

void MainMenu::idle_options(unsigned now) {
    const auto field = memory.u32(0x4b7708, 0x46e1a3);
    if (field == 3) {
        const auto delta = memory.u32(0x4b770c, 0x46e3a2);
        if (delta) {
            auto line = memory.u32(0x5e1d88, 0x46e3ac) + delta;
            if (static_cast<std::int32_t>(line) < 0) line = 0;
            const auto count = memory.u32(0x5e1d84, 0x46e3cb);
            if (static_cast<std::int32_t>(line + 15) >= static_cast<std::int32_t>(count)) line = count - 15;
            memory.w32(0x5e1d88, line, 0x46e3db);
            memory.w8(0x5e1d97, 2, 0x46e3e0);
        }
    }
    if (field == 6) {
        for (unsigned row = 0; row < 3; ++row) {
            const auto mode = memory.u32(0x4b7718 + 4 * row, 0x46e41b);
            if (mode == 3 || ((mode == 1 || mode == 2) && now % 50 == 0))
                adjust_game_setting(row, mode);
        }
    }
    if (field == 4) {
        const int x = static_cast<std::int16_t>(memory.u16(0x4c2c25, 0x413ea0));
        const auto adjust = [&](unsigned mode, unsigned address) {
            int volume = memory.u8(address, 0x46e1d1);
            if (mode == 1 && volume) --volume;
            else if (mode == 2 && volume < 64) ++volume;
            else if (mode == 3) {
                const int delta = x - static_cast<int>(memory.u32(0x4b7728, 0x46e218)) - 208;
                volume = delta < 0 ? 0 : delta > 57 ? 64 : (64 * delta + 28) / 57;
                memory.w8(address, volume, 0x46e279);
                memory.w8(0x5e1d97, 2, 0x46e27e);
                return;
            } else return;
            memory.w8(0x5e1d97, 2, 0x46e1df);
            memory.w8(address, volume, 0x46e1ea);
        };
        adjust(memory.u32(0x4b7710, 0x46e1b2), 0x4b76b2);
        adjust(memory.u32(0x4b7714, 0x46e285), 0x4b76b3);
        display.stream_volume(memory, memory.u8(0x4b76b1, 0x46e344)
                                      ? 20 * memory.u8(0x4b76b3, 0x46e34f) - 1280 : -10000);
    }
    if (field == 3 || field == 4 || field == 6) {
        if (!memory.u8(0x5e1d97, 0x46e372)) return;
        draw_options(now);
        option_hover();
        const auto result = present_screen(memory, display);
        if (result.unported) throw Unmapped{result.unported};
        memory.w8(0x5e1d97, memory.u8(0x5e1d97, 0x46e38e) - 1, 0x46e38e);
        return;
    }
    if (memory.u32(0x4b6e84, 0x46e736) == 6) {
        option_hover();
        if (!memory.u8(0x5e1d97, 0x46e744)) return;
        draw_options(now);
        const auto result = present_screen(memory, display);
        if (result.unported) throw Unmapped{result.unported};
        memory.w8(0x5e1d97, memory.u8(0x5e1d97, 0x46e757) - 1, 0x46e757);
        return;
    }
    if (!memory.u8(0x5e1d97, 0x46e76d)) {
        draw_options(now);
        memory.w8(0x5e1d97, 1, 0x46e77d);
    }
    if (now < memory.u32(0x4b2744, 0x46e783)) return;
    option_hover();
    const auto result = present_screen(memory, display);
    if (result.unported) throw Unmapped{result.unported};
    memory.w8(0x5e1d97, 0, 0x46e7a3);
    memory.w32(0x4b2744, now + 62, 0x46e7a9);
}

}  // namespace ww1
