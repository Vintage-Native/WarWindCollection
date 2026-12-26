#include "core/main_menu.hpp"
#include "core/carry_over.hpp"
#include "core/mission_start.hpp"

#include <algorithm>
#include <string>

namespace ww1 {
namespace {
void require(Passage p) {
    if (p.unported) throw Unmapped{p.unported};
}

// 0x46a578, AX subtype and result, plain RET. Unlike 0x42b3ce,
// the briefing has no race assignments above subtype 63.
unsigned portrait_race(unsigned type) {
    if (type < 12 || type >= 64) return 0xffff;
    if (type < 52) return (type - 12) / 10;
    constexpr unsigned races[] = {0, 2, 3, 1};
    return races[(type - 52) / 3];
}

// 0x469fd0, AX zero-based slot, plain RET. The first page uses one
// mark without changing the counter. Later pages use the mission cap.
void select_slot(Memory& m, unsigned slot) {
    auto previous = m.u32(0x4b6f18, 0x469fd6);
    auto count = m.u32(0x4b6f60, 0x469fdc);
    const auto mission = m.u32(0x4b66e8, 0x469fe2);
    const bool force = m.u32(0x4b33c8, 0x469fe8) != 0;
    const auto mark = 0x4b6f40 + 4 * slot;
    if (!m.u8(0x4b6f1c, force ? 0x469fff : 0x46a069)) {
        if (!force && m.u32(mark, 0x46a07a) == 1) {
            m.w32(mark, 0, 0x46a088);
            previous = 0xffffffff;
        } else {
            if (static_cast<int>(previous) >= 0)
                m.w32(0x4b6f40 + 4 * previous, 0, force ? 0x46a00e : 0x46a0a5);
            m.w32(mark, 1, force ? 0x46a019 : 0x46a0b0);
            previous = slot;
        }
    } else if (!force && m.u32(mark, 0x46a0d6) == 1) {
        m.w32(mark, 0, 0x46a0ea);
        --count;
        previous = 0xffffffff;
    } else {
        const auto side = m.u8(0x4b342e, force ? 0x46a02b : 0x46a103);
        const auto limit = m.u32(0x4b74d0 + 32 * side + 4 * mission, force ? 0x46a036 : 0x46a10f);
        if (static_cast<int>(count) < static_cast<int>(limit)) {
            if (!m.u32(mark, force ? 0x46a04a : 0x46a117)) {
                m.w32(mark, 1, force ? 0x46a05e : 0x46a120);
                ++count;
            }
            previous = slot;
        }
    }
    m.w32(0x4b6f60, count, 0x46a131);
    m.w32(0x4b6f18, previous, 0x46a137);
}
}  // namespace

// 0x46c018, EAX key and result. Backspace calls 0x46be7c, otherwise
// 0x46bee8 receives the accepted character in AL. All three use plain RET.
Passage MainMenu::briefing_key(unsigned key) {
    if (key == 0x78) return capture_screen();
    const bool erase = key == 8;
    const auto c = erase ? 0 : key_character(key);
    if (!erase && !(memory.u8(0x4b23f4 + std::uint8_t(c + 1), 0x46c050) & 0xc2)) return {1, 0};
    if (memory.u32(0x4b33c8, erase ? 0x46be80 : 0x46beee) == 1) return {1, 0};
    const auto id = memory.u32(0x4b6f14, erase ? 0x46be89 : 0x46befb);
    if (!id || memory.u8(0x4b6f1c, erase ? 0x46be93 : 0x46bf09)) return {1, 0};
    const auto slot = memory.u16(0x5044a2 + 124 * id, erase ? 0x46bea7 : 0x46bf21);
    const unsigned start = 0x4ea7a0 + 120 * slot + 43;
    unsigned end = start;
    while (memory.u8(end, erase ? 0x46bed7 : 0x46bf40)) ++end;
    if (erase) {
        if (end != start) memory.w8(end - 1, 0, 0x46bedc);
    } else if (end - start < 39) {
        std::array<std::uint8_t, 40> name{};
        for (unsigned i = 0; i < end - start; ++i) name[i] = memory.u8(start + i, 0x46bf77);
        if (text_width(resources, text, name) + glyph_advance(resources, text, c) < 96) {
            memory.w8(end, c, 0x46bfca);
            while (memory.u8(end, 0x46c007)) ++end;
            memory.w8(end, 0, 0x46c00c);
        }
    }
    return {1, 0};
}

// 0x46efff and 0x46f74c, campaign options actions 0 and 2.
void MainMenu::first_briefing(bool scenario) {
    memory.w32(0x4b66ec, scenario ? 2 : 0, scenario ? 0x46f758 : 0x46f008);
    if (!scenario) memory.w32(0x4b7708, 0, 0x46f00d);
    clear_both_pages();
    if (scenario) {
        // 0x46edc8, no arguments, EAX mission index, plain RET.
        // 0x478a6c and 0x4789ec take EAX name, EDX default/value.
        constexpr auto name = "Built In Scenarios";
        unsigned mask = read_setting ? read_setting(name, 0) & 255 : 0;
        unsigned mission = 0;
        switch (mask) {
        case 0: case 7: mission = 7; mask = 1; break;
        case 1: mission = 8; mask = 3; break;
        case 3: mission = 9; mask = 7; break;
        }
        if (write_setting) write_setting(name, mask);
        memory.w32(0x4b66e8, mission, 0x46f79a);
    } else {
        memory.w8(0x4b342c, 1, 0x46f052);
    }
    const auto side = memory.u8(0x4b342e, 0x46f061);
    display.set_palette(memory, 0x80010000);
    require(show_notice(memory, resources, 0x800100b9 + side, 0, 0, 0xffffffff, 0, &display));
    require(resume_notice(memory, &display));
    if (scenario) memory.w8(0x4b342c, 1, 0x46f7c7);
    memory.w32(0x4b7704, 4, scenario ? 0x46f7d1 : 0x46f07e);
    require(reset_44_globals(memory));
    // 0x41848c leaves the eight intervening bytes intact.
    reset_mission_state();
    if (!scenario) {
        memory.w32(0x4b66e8, 0, 0x46f08e);
        for (unsigned i = 10; i <= 140; i += 10) memory.w32(0x4b6590 + i, 0, 0x457788);
    }

    // 0x468f94 clears the candidate and selected rosters.
    const auto reset_selection = [&] {
        memory.w32(0x4b6f14, 0, 0x469070);
        memory.w32(0x4b6f18, 0xffffffff, 0x469076);
        memory.w32(0x4b6f60, 0, 0x46907e);
        memory.w8(0x4b6f1c, 0, 0x469084);
    };
    for (unsigned at = 0x4b6f20; at < 0x4b6f60; at += 4) memory.w32(at, 0, 0x468faa);
    std::fill_n(roster.begin(), 0x5e1cfc - 0x5e0bb0, 0);
    reset_selection();

    // 0x414048 sends leave to 0x4713e8 before entry to 0x46c06c.
    memory.w32(0x4b2638, 1, 0x414059);
    leave_options();
    memory.w32(0x4b25a4, 0x46c06c, 0x41406c);
    enter_briefing();
    memory.w32(0x4b2638, 0, 0x41407e);
}

// Message 0x1402 at 0x46c188. Preserve marks until the previous
// mission's returning units have been collected.
void MainMenu::enter_briefing() {
    require(hide_notice(memory, &display));
    display.set_palette(memory, 0x80010000);
    const auto side = memory.u8(0x4b342e, 0x46c1a2);
    require(show_notice(memory, resources, 0x800100b9 + side, 0, 0, 0xffffffff, 0, &display));
    set_font(resources, text, 0x800100e9 + side * 4);
    const auto mode = memory.u32(0x4b66ec, 0x46c1d8);
    memory.w32(0x4b6f14, 0, 0x46c1de);
    memory.w32(0x4b6f60, 0, 0x46c1e4);
    memory.w32(0x4b6f18, 0xffffffff, 0x46c1ea);
    memory.w32(0x4b6f74, 0xffffffff, 0x46c1f0);
    memory.w32(0x4b6e88, memory.u32(0x4b6e84, 0x46c1d3), 0x46c1f6);
    memory.w32(0x4b6e84, 4, 0x46c1fd);
    memory.w8(0x4b6f1c, 0, 0x46c203);
    if (!mode && memory.u32(0x4b66e8, 0x46c20d) && !memory.u32(0x61a1e0, 0x46c216)) {
        require(collect_heroes(memory));
        require(cycle_hero(memory, 1));
    } else if (mode == 2) {
        memory.w8(0x4b6f1c, 2, 0x46c23f);
        memory.w32(0x4b74c4, 0, 0x46c245);
        const auto block = format_briefing();
        const auto lines = briefing_text(block, true);
        require(free_4105a8(heap, block));
        memory.w32(0x4b74c0, lines, 0x46c250);
        memory.w32(0x4b74c8, 2, 0x46c255);
    }
    for (unsigned at = 0x4b6f40; at < 0x4b6f60; at += 4) memory.w32(at, 0, 0x46c26c);
    require(resume_notice(memory, &display));
}

// 0x46a144 and 0x46a20c have different scan limits and share the mission-dependent flags.
unsigned MainMenu::briefing_hit(unsigned packed, bool hint) const {
    const auto page = memory.u8(0x4b6f1c, 0x46a149);
    const unsigned flags = memory.u32(0x4b66e8, hint ? 0x46a271 : 0x46a189) ? 6 : 0;
    const auto x = packed & 0xffff, y = packed >> 16;
    for (unsigned i = 0; i < (hint ? 32u : 15u); ++i) {
        const auto at = 0x4b6f78 + 42 * i;
        if (y < memory.u16(at + 26, 0x46a23d) || y > memory.u16(at + 30, 0x46a24a) ||
            x < memory.u16(at + 24, 0x46a257) || x > memory.u16(at + 28, 0x46a264) ||
            !memory.u16(at + flags + 2 * page, flags ? 0x46a292 : 0x46a281)) continue;
        const auto action = memory.u16(at + 32, 0x46a318);
        if (page == 2 && action < 2 && memory.u32(0x4b74c0, 0x46a1b3) <= 13) continue;
        return at;
    }
    return 0;
}

void MainMenu::briefing_hint() {
    const auto at = briefing_hit(memory.u32(0x4c2c25, 0x413ea0), true);
    const auto page = memory.u8(0x4b6f1c, 0x46a217);
    // 0x440100, EAX string, DX duration, plain RET. 0x49a84d
    // pads the 90-byte status buffer with zeroes.
    const auto literal = [&](unsigned id, unsigned number) {
        const auto label = resources.entry(id);
        std::string line;
        for (unsigned i = 0; i < label.size() && label[i]; ++i) {
            if (id != 0x8000044d && label[i] == '%') {
                if (++i >= label.size() || label[i] != 'd') throw Unmapped{0x49a559};
                line += std::to_string(static_cast<std::int32_t>(number));
            } else line += static_cast<char>(label[i]);
        }
        line.resize(90, 0);
        std::copy(line.begin(), line.end(), status.begin());
        memory.w16(0x4b2720, 0xffff, 0x44011d);
        memory.w32(0x4b271c, 0, 0x440124);
        memory.w32(0x4b2724, 0, 0x44012d);
        memory.w8(0x4b264c, memory.u8(0x4b264c, 0x440115) | 8, 0x440133);
        move_to(text, 26, 313);
        draw_text(resources, text, {blitter, draw, frames, &display.back}, status);
    };
    if (!at) {
        require(reset_44_globals(memory));
        if (page == 1) {
            const auto side = memory.u8(0x4b342e, 0x46a46d);
            const auto mission = memory.u32(0x4b66e8, 0x46a472);
            const auto cap = memory.u32(0x4b74d0 + 32 * side + 4 * mission, 0x46a47b);
            literal(0x8000020e, cap - memory.u32(0x4b6f60, 0x46a482));
        } else if (!page && memory.u32(0x4b66e8, 0x46a496)) literal(0x8000044d, 0);
        return;
    }
    const auto action = memory.u16(at + 32, 0x46a318);
    unsigned hint = memory.u16(at + 34, 0x46a3c1);
    if (action == 2 && (page == 2 || page == 1 || (!page && !memory.u32(0x4b66e8, 0x46a327)))) hint = page == 2 ? 23 : 24;
    else if (page == 2 && action < 2) hint = 25 + action;
    else if (action == 6 && (page == 1 || (page == 2 && memory.u32(0x4b66ec, 0x46a39d) != 2))) hint = 20;
    else if (hint >= 1000) hint = hint - 1000 + 28 + 6 * memory.u8(0x4b342e, 0x46a3dc);
    if (hint == 7) {
        require(reset_44_globals(memory));
        const unsigned slot = (at - 0x4b6f78) / 42 - 7;
        const bool occupied = memory.u32(0x4b6f20 + 4 * slot, 0x46a4e4);
        const bool marked = memory.u32(0x4b6f40 + 4 * slot, occupied ? 0x46a504 : 0x46a4ed);
        literal(occupied ? (marked ? 0x8000020b : 0x80000209) : (marked ? 0x8000020a : 0x800001ff),
                slot + 1);
        return;
    }
    memory.w32(0x4b271c, 0x800001f8 + hint, 0x44013c);
    memory.w16(0x4b2720, 0xffff, 0x440141);
    memory.w8(0x544016, 0, 0x440153);
    memory.w8(0x4b264c, memory.u8(0x4b264c, 0x440148) | 8, 0x440159);
    move_to(text, 26, 313);
    draw_text(resources, text, {blitter, draw, frames, &display.back}, resources.entry(0x800001f8 + hint));
}

// 0x46abc8 measures the same formatted string that 0x46acd4 draws.
unsigned MainMenu::format_briefing() {
    const unsigned side = memory.u8(0x4b342e, 0x46abda);
    const auto id = 0x8000049b + 20 * side + 2 * memory.u32(0x4b66e8, 0x46abe9);
    const auto block = calloc_41056c(memory, heap, 0x1400);
    require(block);
    std::vector<std::uint8_t> bytes;
    const auto append = [&](std::span<const std::uint8_t> part) {
        bytes.insert(bytes.end(), part.begin(), std::find(part.begin(), part.end(), 0));
    };
    const auto format = resources.entry(id);
    for (std::size_t i = 0; i < format.size() && format[i]; ++i) {
        if (format[i] != '%') bytes.push_back(format[i]);
        else {
            if (++i == format.size() || format[i] != 's') throw Unmapped{0x49a559};
            const auto player = memory.u8(0x4b342c, 0x46abf5);
            for (auto at = 0x54410du + 257 * (player - 1); const auto c = memory.u8(at, 0x46ac1e); ++at)
                bytes.push_back(c);
        }
    }
    append(separator);
    append(resources.entry(id + 1));
    if (bytes.size() >= 0x1400) throw Unmapped{0x46ac65};
    for (unsigned i = 0; i < bytes.size(); ++i) memory.w8(block.value + i, bytes[i], 0x46ac65);
    return block.value;
}

unsigned MainMenu::briefing_text(unsigned block, bool measure) {
    const auto side = memory.u8(0x4b342e, 0x46ac80);
    std::vector<std::uint8_t> bytes;
    for (auto at = block; const auto c = memory.u8(at, 0x4401d6); ++at) bytes.push_back(c);
    const int first = measure ? 0 : static_cast<int>(memory.u32(0x4b74c4, 0x46b138));
    set_font(resources, text, 0x800100e7 + 4 * side);
    const auto lines = wrapped_lines(resources, text, {blitter, draw, frames, &display.back}, bytes,
                                     measure ? LineMode::measure : LineMode::left, first,
                                     measure ? 99 : first + 13, 26, 26, 20, 587);
    set_font(resources, text, 0x800100e9 + 4 * side);
    if (lines.unported) throw Unmapped{lines.unported};
    return lines.value;
}

void MainMenu::draw_briefing_page(unsigned now) {
    const auto side = memory.u8(0x4b342e, 0x46aee3);
    const auto id = 0x80040000 + side;
    if (memory.u16(0x4b74cc, 0x46ace2)) {
        // 0x46acf6 overlays the orders page using the preceding timer's choice.
        const auto font = 0x800100e9 + 4 * side;
        set_font(resources, text, font);
        panel_box(0x800100c5 + side, 240, 200, 4, 9, now);
        const TextTarget target{blitter, draw, frames, &display.back};
        move_to(text, 260, 220);
        draw_text(resources, text, target, resources.entry(0x80000000));
        const auto choice = memory.u16(0x5e1d00, 0x46ad54);
        move_to(text, 270, 250);
        set_font(resources, text, font + (choice == 1));
        draw_text(resources, text, target, resources.entry(0x80000420));
        move_to(text, 356, 250);
        set_font(resources, text, font + (choice == 2));
        draw_text(resources, text, target, resources.entry(0x80000421));
        const auto pressed = memory.u32(0x4b74b8, 0x46ae19);
        if (static_cast<int>(memory.u32(0x4b74c0, 0x46ae10)) > 13 && pressed < 2)
            sprite(id, 35 + pressed, 444, 340);
        if (pressed >= 2 && pressed <= 6)
            sprite(id, memory.u16(0x4b6f9c + 42 * pressed, 0x46ae87), 0, 0);
        set_font(resources, text, font);
        return;
    }
    const auto clip = draw.clip;
    if (const auto redraw = memory.u32(0x4b74c8, 0x46aec2)) {
        memory.w32(0x4b74c8, redraw - 1, 0x46aed8);
        const auto block = format_briefing();
        sprite(id, 0, 0, 0);
        sprite(id, 17, 0, 0);
        sprite(id, 41, 0, 0);
        const auto pressed = memory.u32(0x4b74b8, 0x46b010);
        if (memory.u32(0x4b74c0, 0x46afdc) > 13) {
            sprite(id, 34, 444, 340);
            if (pressed < 2) sprite(id, 35 + pressed, 444, 340);
        }
        if (pressed >= 2 && pressed <= 6) sprite(id, memory.u16(0x4b6f9c + 42 * pressed, 0x46b07c), 0, 0);
        draw.clip = {20, 618, 20, 306};
        rng.seed(0x8000);
        for (int y = 20; y < 307; y += 16)
            for (int x = 20; x < 619; x += 16)
                sprite(0x800100c5 + side, briefing_tiles[rng.next() % 4], x, y);
        briefing_text(block, false);
        rng.seed(now);
        draw.clip = clip;
        require(free_4105a8(heap, block));
    }
    draw.clip = {0, 639, 310, 329};
    sprite(id, 0, 0, 0);
    briefing_hint();
    draw.clip = clip;
}

void MainMenu::briefing_button(bool down, unsigned packed) {
    if (memory.u16(0x4b74cc, 0x46bd41)) {
        if (down) return;
        const auto choice = memory.u16(0x5e1d00, 0x46b6ab);
        if (choice == 1) {
            if (memory.u32(0x4b66ec, 0x46b6b8) == 2) pending_launch = Launch::scenario;
            else mission_movie = 4;
        } else if (choice == 2) {
            memory.w16(0x4b74cc, 0, 0x46b716);
            memory.w32(0x4b74c8, 2, 0x46b71f);
            memory.w8(0x4b6f1c, memory.u8(0x4b6f1c, 0x46b710) - 1, 0x46b725);
            for (int i = 0; i < 2; ++i) {
                draw_briefing_page(memory.u32(0x4c29ec, 0x410988));
                require(present_screen(memory, display));
            }
        }
        return;
    }
    if (memory.u16(0x4b74ce, down ? 0x46bd4b : 0x46b74d)) {
        if (!down) memory.w16(0x4b74ce, 0, 0x46b75c);
        return;
    }
    const auto at = briefing_hit(packed, false);
    const unsigned action = at ? memory.u16(at + 32, 0x46a1dc) : 0xffffffff;
    const auto page = memory.u8(0x4b6f1c, 0x46bd10);
    if (down) {
        memory.w32(0x4b74b8, action, 0x46bd71);
        if (action != 0xffffffff)
            if (const auto sound = memory.u32(0x4b6f9e + 42 * action, 0x46bd87)) play_one_shot(sound);
    } else if (action == memory.u32(0x4b74b8, 0x46b77e) && action <= 14) {
        if (action == 2) {
            memory.w8(0x4b6f1c, page + 1, 0x46b79d);
            require(reset_44_globals(memory));
            if (page == 2) {
                memory.w32(0x4b74b8, 0xffffffff, 0x46b872);
                memory.w32(0x4b74c8, 2, 0x46b878);
                for (int i = 0; i < 2; ++i) {
                    draw_briefing_page(memory.u32(0x4c29ec, 0x410988));
                    require(present_screen(memory, display));
                }
                const auto mission = memory.u32(0x4b66e8, 0x46b892);
                if (mission && mission < 7) memory.w16(0x4b74cc, 1, 0x46b8a1);
                else if (memory.u32(0x4b66ec, 0x46b8af) == 2) pending_launch = Launch::scenario;
                else mission_movie = 4;
                return;
            }
            if (!page) {
                for (unsigned a = 0x4b6f40; a < 0x4b6f60; a += 4) memory.w32(a, 0, 0x46b7c8);
                memory.w32(0x4b6f60, 0, 0x46b7d9);
                const auto mission = memory.u32(0x4b66e8, 0x46b7d3);
                if (mission) memory.w16(0x4b74ce, 1, 0x46b7e3);
                const auto side = memory.u8(0x4b342e, 0x46b7ee);
                if (memory.u32(0x4b74d0 + 32 * side + 4 * mission, 0x46b7fc) && mission) {
                    memory.w32(0x4b74b8, 0xffffffff, 0x46bd2d);
                    return;
                }
                memory.w8(0x4b6f1c, 2, 0x46b817);
            }
            memory.w32(0x4b74c4, 0, 0x46b81d);
            const auto block = format_briefing();
            const auto lines = briefing_text(block, true);
            require(free_4105a8(heap, block));
            memory.w32(0x4b74c0, lines, 0x46b828);
            memory.w32(0x4b74c8, 2, 0x46b82d);
        } else if (action < 2 && page == 2) {
            const auto first = memory.u32(0x4b74c4, 0x46ba79);
            const auto last = memory.u32(0x4b74c0, 0x46bad6) - 13;
            memory.w32(0x4b74c4, action ? std::min(first + 1, last) : (first ? first - 1 : 0), 0x46baf8);
        } else if (action < 2) {
            if (!page && memory.u32(0x4b66e8, action ? 0x46bab4 : 0x46ba5d))
                require(cycle_hero(memory, action ? 1 : 2047));
        } else if (action == 3) {
            if (!page) require(place_hero(memory, heap));
        } else if (action == 6) {
            require(reset_44_globals(memory));
            memory.w8(0x4b6f1c, page - 1, 0x46b8fb);
            if (!page || (page == 2 && memory.u32(0x4b66ec, 0x46b9a8) == 2)) {
                for (int i = 0; i < 2; ++i) {
                    require(blit_screen(memory, display, 0, 0, 480, 640, 0));
                    require(present_screen(memory, display));
                    memory.w8(0x5e1d02, 0, 0x46b958);
                }
                display.set_palette(memory, 0x80010001);
                memory.w32(0x4b2638, 1, 0x414059);
                require(reset_44_globals(memory));
                memory.w32(0x4b25a4, 0x4713e8, 0x41406c);
                enter_options();
                require(show_notice(memory, resources, 0x800100bd, 0, 0, 0xffffffff, 0, &display));
                require(resume_notice(memory, &display));
                memory.w8(0x4c2d57, 0, 0x41403e);
                memory.w32(0x4b2638, 0, 0x41407e);
            } else if (page == 1) {
                for (unsigned a = 0x4b6f40; a < 0x4b6f60; a += 4) memory.w32(a, 0, 0x46b991);
            } else {
                for (unsigned a = 0x4b6f40; a < 0x4b6f60; a += 4) memory.w32(a, 0, 0x46ba1f);
                memory.w32(0x4b6f60, 0, 0x46ba30);
                if (!memory.u32(0x4b66e8, 0x46ba2a)) memory.w8(0x4b6f1c, 0, 0x46ba40);
            }
        } else if (action >= 7) {
            select_slot(memory, action - 7);
        } else if (action == 4 || action == 5) {
            if (!page) file_dialog(action == 5, 4, packed);
        }
    }
    if (memory.u8(0x4b6f1c, 0x46bd10) == 2) memory.w32(0x4b74c8, 2, 0x46bd19);
    if (!down) memory.w32(0x4b74b8, 0xffffffff, 0x46bd2d);
}

// 0x41fe00 -> 0x415a68. The phase stays set until the movie
// dispatcher returns from entering the destination screen.
Passage MainMenu::acknowledge_result() {
    const auto mode = memory.u32(0x4b66ec, 0x415a6c);
    if (mode == 1) return {0, 0x415a77};
    if (mode == 2) {
        // 0x415ad3. Both outcomes return to campaign options. The
        // old game handler still sees the result word during 0x1403.
        blank_pages();
        display.set_palette(memory, 0x80010001);
        require(show_notice(memory, resources, 0x800100bd, 0, 0, 0xffffffff, 0, &display));
        memory.w32(0x4b6e84, 1, 0x415b30);
        memory.w32(0x4b2638, 1, 0x414059);
        memory.w32(0x4b25a4, 0x4713e8, 0x41406c);
        enter_options();
        memory.w32(0x4b2638, 0, 0x41407e);
        require(resume_notice(memory, &display));
        memory.w16(0x4b26ca, 0, 0x41fe0c);
        return {1, 0};
    }
    const auto mission = memory.u32(0x4b66e8, 0x4159d9);
    const auto side = memory.u8(0x4b342e, 0x4159f4);
    const bool won = memory.u16(0x4b274e, 0x415b45);
    const bool lost = memory.u16(0x4b2750, 0x415b9a);
    const bool complete = memory.u16(0x4b2752, 0x415be2);
    if (!won && !lost && !complete) return {0, 0x415c3f};
    // 0x4159c0 reads Scenario Victories with a zero default.
    if (!won || static_cast<std::int32_t>(mission) < 7) {
        const auto old = read_victories ? read_victories() : 0;
        const unsigned bit = won ? mission : complete ? 6 : 7;
        if (write_victories) write_victories(old | (1u << ((8 * side + bit) & 31)));
    }
    require(blit_screen(memory, display, 0, 0, 480, 640, 0));
    if (won) memory.w32(0x4b66e8, mission + 1, 0x415b7f);
    mission_movie = won ? 2 : lost ? 3 : 5;
    return {1, 0};
}

// 0x411d38. The host owns the codec, input loop and temporary video
// mode. Each clip has a separate skip latch and a pair of blank pages.
bool MainMenu::play_clip(const Playback& play, std::string_view path, unsigned flags) {
    memory.w32(0x4c2950, 0, 0x411dae);
    require(hide_notice(memory, &display));
    memory.w8(0x4c2d57, 1, 0x411dfc);
    const auto result = play(path, flags);
    if (result == MovieResult::quit) return false;
    if (result == MovieResult::failed) throw Unmapped{0x411d38};
    if (result == MovieResult::skipped) memory.w32(0x4c2950, 1, 0x411c54);
    blank_pages();
    memory.w8(0x4c2d57, 0, 0x412db4);
    return true;
}

// 0x4787c0, EAX kind and EDX destination handler, plain RET.
Passage MainMenu::play_mission_movie(const Playback& play, const std::function<void(unsigned)>& sleep) {
    if (!mission_movie) return {};
    const auto kind = mission_movie;
    const bool replay = in_movie_replay();
    const bool main = kind == 1 || kind == 3 || kind == 5;
    mission_movie = 0;
    try {
        unsigned flags = memory.u8(0x4b76ba, 0x4787c7) ? 0x140 : 0;
        if (memory.u8(0x4b76b8, 0x4787e4)) flags |= 0x2800;
        memory.w32(0x5e1da0, flags, 0x4787de);
        if (kind == 2 || kind == 3 || kind == 5) stop_effects();
        display.sound(memory, 0xffffffff);
        sleep(20);
        const bool enabled = !memory.u32(0x4b6e90, 0x47881b);
        if (enabled) {
            memory.w32(0x4b2638, 1, 0x414059);
            if (kind == 4) require(reset_44_globals(memory));
            if (kind == 1 && memory.u32(0x4b25a4, 0x41405e) == 0x468bf0) leave_main_screen();
            memory.w32(0x4b25a4, 0x4786c4, 0x41406c);
            memory.w32(0x5e1da4, set_font(resources, text, 0x800100fa), 0x478746);
            memory.w32(0x4b2638, 0, 0x41407e);

            const auto movie_path = [&](unsigned at) {
                std::string path;
                for (; const auto c = memory.u8(at, 0x4786a7); ++at) path += static_cast<char>(c);
                return path;
            };
            if (kind == 1) {
                // 0x478784 resumes the cursor between the two independent clips.
                if (!play_clip(play, movie_path(0x4b171c), flags)) return {};
                require(resume_notice(memory, &display));
                if (!play_clip(play, movie_path(0x4b1730), memory.u32(0x5e1da0, 0x47879f))) return {};
            } else {
                // 0x478530, 0x478598, 0x47866c and 0x4785f8 index
                // TH, OB, EA, SH in that order.
                constexpr unsigned formats[][4] = {
                    {0x4b15a8, 0x4b15d8, 0x4b15c0, 0x4b15f0},
                    {0x4b1608, 0x4b1630, 0x4b161c, 0x4b1644},
                    {0x4b16bc, 0x4b16ec, 0x4b16d4, 0x4b1704},
                    {0x4b166c, 0x4b1694, 0x4b1680, 0x4b16a8}};
                const auto side = memory.u32(0x4b6e98, 0x478869);
                if (side >= 4) throw Unmapped{0x47867a};
                auto format = formats[kind - 2][side];
                if (kind == 5 && !side && memory.u16(0x4b2752, 0x47860c) == 2) format = 0x4b1658;
                auto path = movie_path(format);
                if (!main) {
                    const auto marker = path.find("%01d");
                    if (marker == std::string::npos) throw Unmapped{0x4786a7};
                    path.replace(marker, 4, std::to_string(memory.u32(0x4b66e8, 0x478863) + (kind == 4)));
                }

                if (!play_clip(play, path, flags)) return {};
            }
        }
        display.sound(memory, 0xffffffff);
        sleep(20);
        display.sound(memory, main ? 10 : memory.u8(0x4b76b4, 0x4788ab));
        display.set_palette(memory, main ? 0x80010001 : 0x80010000);
        if (enabled) require(resume_notice(memory, &display));
        memory.w32(0x4b2638, 1, 0x414059);
        if (enabled) set_font(resources, text, memory.u32(0x5e1da4, 0x47874f));
        else if (kind == 4) require(reset_44_globals(memory));
        if (kind == 4) {
            memory.w32(0x4b25a4, 0x41fd58, 0x41406c);
            return {1, 0};
        }
        if (replay) {
            memory.w32(0x4b25a4, 0x47182c, 0x41406c);
            memory.w32(0x4b2638, 0, 0x41407e);
            if (kind == 2) require(blit_screen(memory, display, 0, 0, 480, 640, 0));
            // 0x4717fe falls through to the second ending in the same timer.
            if (kind == 3 && memory.u32(0x4b7738, 0x4717fe)) {
                memory.w32(0x4b7738, 0, 0x471813);
                mission_movie = 5;
                return play_mission_movie(play, sleep);
            }
            return {1, 0};
        }
        memory.w32(0x4b25a4, main ? 0x468bf0 : 0x46c06c, 0x41406c);
        if (main) enter_main_screen();
        else enter_briefing();
        memory.w32(0x4b2638, 0, 0x41407e);
        if (kind == 1) return {1, 0};
        if (kind == 5) require(show_notice(memory, resources, 0x800100bd, 0, 0, 0xffffffff, 0, &display));
        require(blit_screen(memory, display, 0, 0, 480, 640, 0));
        require(resume_notice(memory, &display));
        memory.w16(0x4b26ca, 0, 0x41fe0c);
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x46aa59 selects saved slot records or a live editable unit.
void MainMenu::briefing_details() {
    if (memory.u32(0x4b33c8, 0x46aa59) == 1) {
        const auto slot = memory.u32(0x4b6f74, 0x46aa68);
        // At -1 the current slot indexes the page dword immediately before the array.
        if (slot != 0xffffffff && memory.u32(0x4b6f20 + 4 * memory.u32(0x4b6f18, 0x46aa73), 0x46aa78)) {
            if (memory.u32(0x4b6f20 + 4 * slot, 0x46aa82))
                hero_panel(false, 0x5e18a0 + 124 * slot, 0x5e14e0 + 120 * slot,
                           0x5e0ca8 + 248 * slot, 0x5e0ca8 + 248 * slot + 124);
            return;
        }
    }
    const auto id = memory.u32(0x4b6f14, 0x46aae2);
    if (!id || memory.u8(0x4b6f1c, 0x46aaec)) return;
    const auto thing = 0x5044a0 + 124 * id;
    const auto unit = 0x4ea7a0 + 120 * memory.u16(thing + 2, 0x46ab03);
    hero_panel(true, thing, unit, 0x5044a0 + 124 * memory.u16(unit + 22, 0x46ab32),
               0x5044a0 + 124 * memory.u16(unit + 24, 0x46ab1a));
}

// 0x46a674, EAX editable, EDX thing, EBX unit, ECX first item, second item on stack, RET 4.
void MainMenu::hero_panel(bool editable, unsigned thing, unsigned unit, unsigned first, unsigned second) {
    const auto type = memory.u8(thing, 0x46a69e);
    const auto definition = 0x4b3c38 + 32 * type;
    const auto category = memory.u8(definition, 0x46a6bc);
    sprite(0x80040000 + portrait_race(type), memory.u8(0x4b7550 + category, 0x46a6c4), 0, 0);

    // 0x413a98 passes -1 as the colour key to 0x4138b0.
    const auto icon = [&](int frame, int x, int y) {
        constexpr auto id = 0x800100ca;
        const auto result = draw_frame(blitter, draw, frames, resources.entry(id), id, frame, x, y, 0,
                                       &display.back, nullptr, -1);
        if (result.unported) throw Unmapped{result.unported};
    };
    const auto upgrades = memory.u8(unit + 35, 0x46a6ea);
    constexpr int frames_by_bit[] = {124, 126, 128, 132, 130};
    for (int i = 0; i < 5; ++i)
        if (upgrades & (1 << i)) icon(frames_by_bit[i], 2 + 25 * i, 104);
    const auto skills = memory.u8(unit + 39, 0x46a7ab);
    if (skills & 63) {
        const auto group = static_cast<std::uint16_t>((int(type) - 12) / 10);
        // The four copied words at ESP+16 are followed by the mode
        // dword at ESP+24. Subtypes 52–63 index its low or high word.
        if (group > 5) throw Unmapped{0x46a7c4};
        const unsigned base = group < 4 ? memory.u16(0x468f88 + 2 * group, 0x46a7c4)
                                        : unsigned(group == 4 && editable);
        for (int i = 0; i < 6; ++i)
            if (skills & (1 << i)) icon(2 * (base + i), -23 + 25 * i, 129);
    }
    if (memory.u16(unit + 22, 0x46a8c2))
        sprite(memory.u32(first + 10, 0x46a8de), memory.u8(first + 8, 0x46a8db), 262, 337);
    if (memory.u16(unit + 24, 0x46a8e6))
        sprite(memory.u32(second + 10, 0x46a902), memory.u8(second + 8, 0x46a8ff), 287, 337);

    const TextTarget target{blitter, draw, frames, &display.back};
    move_to(text, 74, 337);
    for (unsigned at = unit + 43; const auto c = memory.u8(at, 0x46a919); ++at)
        draw_char(resources, text, target, c);
    if (editable) draw_char(resources, text, target, '_');
    move_to(text, 74, 353);
    draw_text(resources, text, target, resources.entry(0x8000015a + type));

    // 0x4299d8, EAX current, EDX maximum, EBX width (105), plain RET.
    const auto gauge = [&](int x, unsigned current, unsigned maximum, unsigned colour) {
        unsigned width = 0;
        if (current && maximum)
            width = current > maximum ? std::min(maximum, 105u) : (105 * current + maximum / 2) / maximum;
        if (width) require(blit_screen(memory, display, x, 372, 8, width, colour));
        outline(x, 372, x + 105, 379, colour - 5);
    };
    gauge(74, memory.u16(unit + 16, 0x46a99b), memory.u16(definition + 1, 0x46a987), 62);
    if (const auto maximum = memory.u8(definition + 18, 0x46a9e8))
        gauge(181, memory.u8(unit + 18, 0x46aa12), maximum, 94);
}

// 0x46b22c falls through to 0x46b23c on the roster pages.
void MainMenu::draw_briefing_roster(unsigned now) {
    const auto page = memory.u8(0x4b6f1c, 0x46b50e);
    if (page > 1) throw Unmapped{0x46b50e};
    const auto side = memory.u8(0x4b342e, 0x46b24d);
    const auto id = 0x80040000 + side;
    sprite(id, 0, 0, 0);
    const auto mission = memory.u32(0x4b66e8, 0x46a5e3);
    sprite(id, mission + 1, 0, 0);
    const auto previous = set_font(resources, text, 0x800100f9);
    const unsigned first = 21 * side + 3 * mission;
    for (unsigned line = first; line < first + 3; ++line) {
        move_to(text, static_cast<std::int16_t>(memory.u16(0x4b755e + line * 4, 0x46a646)),
                static_cast<std::int16_t>(memory.u16(0x4b7560 + line * 4, 0x46a640)));
        draw_text(resources, text, {blitter, draw, frames, &display.back}, resources.entry(0x800004eb + line));
    }
    set_font(resources, text, previous);
    if (!mission) {
        sprite(id, 17, 0, 0);
    }
    if (page) {
        sprite(id, 41, 0, 0);
    } else if (mission) {
        sprite(id, 40, 0, 0);
        if (memory.u32(0x4b74b8, 0x46b2b6) == 6)
            memory.w32(0x4b74b8, 0xffffffff, 0x46b2bf);
    }
    const auto pressed = memory.u32(0x4b74b8, 0x46b2ee);
    if (pressed <= 6) sprite(id, memory.u16(0x4b6f9c + 42 * pressed, 0x46b311), 0, 0);
    for (unsigned i = 0; i < 8; ++i) {
        const unsigned at = 0x4b6f90 + 42 * (7 + i);
        if (memory.u32(0x4b6f20 + 4 * i, 0x46b337)) {
            const auto type = memory.u8(0x5e18a0 + 124 * i, 0x46b34f);
            const auto category = memory.u8(0x4b3c38 + 32 * type, 0x46b365);
            sprite(0x800100d3 + portrait_race(type), category - 1,
                   memory.u16(at, 0x46b342), memory.u16(at + 2, 0x46b35e));
        }
        if (memory.u32(0x4b6f40 + 4 * i, 0x46b38a))
            outline(memory.u16(at, 0x46b3a2), memory.u16(at + 2, 0x46b395),
                    memory.u16(at + 4, 0x46b3ae), memory.u16(at + 6, 0x46b3bf), 78);
    }
    if (memory.u16(0x4b74ce, 0x46b3f1)) {
        set_font(resources, text, 0x800100e9 + 4 * side);
        panel_box(0x800100c5 + side, 240, 200, 7, 9, now);
        const auto lines = wrapped_lines(resources, text, {blitter, draw, frames, &display.back},
                                         resources.entry(0x8000044e), LineMode::left, 0, 99, 260, 220, 16, 112);
        if (lines.unported) throw Unmapped{lines.unported};
    } else {
        briefing_details();
        briefing_hint();
    }
}

void MainMenu::idle_briefing(unsigned now) {
    if (!memory.u8(0x5e1d02, 0x46b505)) {
        if (static_cast<std::int8_t>(memory.u8(0x4b6f1c, 0x46b50e)) >= 2) draw_briefing_page(now);
        else draw_briefing_roster(now);
        memory.w8(0x5e1d02, 1, 0x46b523);
    }
    if (now < memory.u32(0x4b2744, 0x46b52a)) return;
    if (memory.u16(0x4b74cc, 0x46b469)) {
        const auto x = memory.u16(0x4c2c25, 0x413ea1);
        const auto y = memory.u16(0x4c2c27, 0x413eab);
        unsigned choice = 0;
        if (y >= 250 && y <= 270) {
            if (x >= 265 && x <= 297) choice = 1;
            if (x >= 350 && x <= 374) choice = 2;
        }
        memory.w16(0x5e1d00, choice, 0x46b4a1);
    }
    require(present_screen(memory, display));
    memory.w8(0x5e1d02, 0, 0x46b54a);
    memory.w32(0x4b2744, now + 62, 0x46b550);
}

}  // namespace ww1
