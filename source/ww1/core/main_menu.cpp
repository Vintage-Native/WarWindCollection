#include "core/main_menu.hpp"

#include <algorithm>
#include <string_view>

namespace ww1 {

// 0x47af90, EAX virtual key, AL character, plain RET. The MapVirtualKeyA
// input below is the unshifted US layout used by the campaign probe.
std::uint8_t MainMenu::key_character(unsigned key) const {
    constexpr std::string_view plain = "/,.';-=[]`\\";
    constexpr std::string_view shifted = "?<>\":_+{}~|";
    constexpr unsigned oem[] = {0xbf, 0xbc, 0xbe, 0xde, 0xba, 0xbd, 0xbb, 0xdb, 0xdd, 0xc0, 0xdc};
    const bool shift = memory.u8(0x4b276e, 0x47afb8) != 0;
    if (key >= 'A' && key <= 'Z')
        return shift || memory.u8(0x4b276f, 0x47afc1) ? key : key + 32;
    if (key >= '0' && key <= '9')
        return shift ? memory.u8(0x47ad10 + key - '0', 0x47b085) : key;
    if (key == ' ' || key == 13 || key == 9) return key;
    for (unsigned i = 0; i < plain.size(); ++i)
        if (key == oem[i]) return shift ? shifted[i] : plain[i];
    return 0;
}

namespace {
void check(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
}
}  // namespace

MainMenu::Display::Display(MainMenu& menu, StreamIO* stream, MidiIO* midi)
    : IndexedMissionScreen(menu.resources, menu.blitter, menu.draw, {0, 639, 0, 479}, menu.frames,
                           [this](unsigned handle) -> Surface8& {
                               if (handle == 1) return front;
                               if (handle == 2) return back;
                               throw Unmapped{0x412fe0};
                           }, {}, stream, midi), menu(menu), resources(menu.resources) {}

void MainMenu::Display::sound(Memory& m, std::uint32_t track) {
    if (menu.unit_trace) menu.unit_trace->music_requests.push_back(track);
    IndexedMissionScreen::sound(m, track);
}

void MainMenu::Display::set_cursor(Memory&, unsigned handle) {
    if (handle) throw Unmapped{0x468cc5};
}

unsigned MainMenu::Display::blit_fast(Memory&, unsigned x, unsigned y, unsigned width, unsigned height, unsigned fill) {
    if (x > 640 || y > 480 || width > 640 - x || height > 480 - y) throw Unmapped{0x4146ce};
    for (unsigned row = y; row < y + height; ++row)
        std::fill_n(back.pixels.begin() + row * 640 + x, width, static_cast<std::uint8_t>(fill));
    return 0;
}

unsigned MainMenu::Display::flip_front(Memory&) {
    if (menu.unit_trace) ++menu.unit_trace->flips;
    front.pixels.swap(back.pixels);
    return 0;
}

// 0x46f013, 0x46c59c and mission cleanup all hide the cursor before both fills.
void MainMenu::clear_both_pages() {
    check(hide_notice(memory, &display));
    blank_pages();
}

void MainMenu::blank_pages() {
    for (int i = 0; i < 2; ++i) {
        check(blit_screen(memory, display, 0, 0, 480, 640, 0));
        check(present_screen(memory, display));
    }
}

void MainMenu::Display::set_palette(Memory& m, unsigned id) {
    if (menu.unit_trace) menu.unit_trace->palette_request = id;
    if (!palette.apply(resources.entry(id), false)) throw Unmapped{0x41191c};
    // CreatePalette in the setup wizard reads entries 10 through 245 here.
    std::copy(palette.entries().begin(), palette.entries().end(), menu.globals.begin() + (0x4c2140 - 0x4b2500));
    m.w32(0x4c2c1c, 0, 0x411748);
}

MainMenu::MainMenu(const Resources& r, const ExeImage& exe, StreamIO* stream, MidiIO* midi)
    : resources(r), globals(0x4c2db0 - 0x4b2500), status(90), heap(memory), cache(memory, heap, r),
      frames(std::ref(cache)), display(*this, stream, midi) {
    memory.map(0x61a1e0, std::span<std::uint8_t>(briefing_state));
    memory.map(0x468f60, exe.bytes(0x468f60, 32));
    memory.map(0x468f88, exe.bytes(0x468f88, 8));
    memory.map(0x44c990, exe.bytes(0x44c990, 4));
    // Credits selects 12, just beyond the twelve MIDI filenames. The
    // adjacent DWORD at 0x4ba41c points to 28 bytes before a zero.
    memory.map(0x42da38, exe.bytes(0x42da38, 29));
    memory.map(0x44f830, exe.bytes(0x44f830, 17 * 4));
    memory.map(0x44ec8c, exe.bytes(0x44ec8c, 25 * 4));
    memory.map(0x47ad10, exe.bytes(0x47ad10, 10));
    memory.map(0x4b23f4, exe.bytes(0x4b23f4, 256));
    memory.map(0x4b2500, std::span<std::uint8_t>(globals));
    memory.map(0x4da378, std::span<std::uint8_t>(mission_state).first(0x168));
    memory.map(0x4da4e8, std::span<std::uint8_t>(mission_state).subspan(0x170));
    memory.map(0x5e0bb0, std::span<std::uint8_t>(roster));
    memory.map(0x5e1d10, std::span<std::uint8_t>(option_state));
    const auto briefing = exe.bytes(0x468f90, 4);
    std::copy(briefing.begin(), briefing.end(), briefing_tiles.begin());
    const auto delimiter = exe.bytes(0x4b1490, 3);
    std::copy(delimiter.begin(), delimiter.end(), separator.begin());
    const auto tiles = exe.bytes(0x46c440, 4);
    std::copy(tiles.begin(), tiles.end(), panel_tiles.begin());
    memory.map(0x5440f8, std::span<std::uint8_t>(campaign));
    memory.map(0x544016, std::span<std::uint8_t>(status));
    memory.map(0x5e1da0, std::span<std::uint8_t>(cinematic));
    memory.map(0x4b1598, exe.bytes(0x4b1598, 0x1748 - 0x1598));
    memory.map(0x4b0000, exe.bytes(0x4b0000, 0xc0));
    memory.map(0x4b08c8, exe.bytes(0x4b08c8, 0x4b0fa8 - 0x4b08c8));
    memory.map(0x4b10a4, exe.bytes(0x4b10a4, 24));
    memory.map(0x4b128c, exe.bytes(0x4b128c, 6));
    memory.map(0x4b1890, exe.bytes(0x4b1890, 0x30));
    memory.map(0x4b0618, exe.bytes(0x4b0618, 28));
    memory.map(0x4b0798, exe.bytes(0x4b0798, 16));
    memory.map(0x4b0520, exe.bytes(0x4b0520, 0x1c));
    memory.map(0x4b1868, exe.bytes(0x4b1868, 0x18));
    memory.map(0x4b18c0, exe.bytes(0x4b18c0, 0x80));
    memory.map(0x4b1940, exe.bytes(0x4b1940, 0xbc0));
    memory.map(0x4445a0, exe.bytes(0x4445a0, 16));
    memory.map(0x4604e0, exe.bytes(0x4604e0, 75 * 4));
    const auto initialized = exe.bytes(0x4b2500, 0x8700);
    std::copy(initialized.begin(), initialized.end(), globals.begin());
    memory.w32(0x4b2718, 0x4b128c, 0x468325);
    draw.clip = {0, 639, 0, 479};
    memory.w32(0x4c2b28, 3, 0);
    memory.w32(0x4c2c04, 1, 0);
    memory.w32(0x4c2c08, 1, 0x414442);  // Successful exclusive display setup.
    memory.w32(0x4c2b30, 2, 0);
    memory.w8(0x4c2dad, 2, 0);
    memory.w32(0x4b25fc, 0x840, 0);
}

// 0x440160, no arguments.
void MainMenu::reset_status() {
    memory.w16(0x4b2720, 0, 0x440175);
    memory.w32(0x4b271c, 0, 0x440181);
    memory.w32(0x4b2724, 1, 0x440187);
    std::fill(status.begin(), status.end(), 0);
    memory.w8(0x4b264c, memory.u8(0x4b264c, 0x44019b) | 8, 0x44019b);
}

void MainMenu::enter_main_screen() {
    // Message 0x1402, no previous network session (0x4863d8).
    memory.w32(0x4b66ec, 0, 0x468c97);
    if (memory.u32(0x4ba490, 0x4863dd)) throw Unmapped{0x4863d8};
    reset_status();
    memory.w32(0x4b6e98, 0xffffffff, 0x468cad);
    memory.w32(0x4ba4b4, 1, 0x468cb3);
    display.set_cursor(memory, 0);
    memory.w8(0x4b76bb, 0, 0x468cd7);
    memory.w32(0x4b6e88, memory.u32(0x4b6e84, 0x468cdd), 0x468ce3);
    memory.w32(0x4b6e84, 1, 0x468cef);
    memory.w32(0x4b6ea0, 0, 0x468cf9);
    check(show_notice(memory, resources, 0x800100bd, 0, 0, 0xffffffff, 0, &display));
    check(resume_notice(memory, &display));
    memory.w8(0x4c2d57, 0, 0x41403e);
    memory.w32(0x4b6e9c, 0xffffffff, 0x468d19);
    if (memory.u32(0x4b6e88, 0x468d13) == 6) blank_pages();
    display.set_palette(memory, 0x80010001);
    set_font(resources, text, 0x800100f7);
}

Passage MainMenu::enter() {
    try {
        // 0x415a68 mode 1, entering from a blank display with no active cursor.
        for (unsigned i = 0; i < 2; ++i) {
            check(blit_screen(memory, display, 0, 0, 480, 640, 0));
            check(present_screen(memory, display));
        }
        display.set_palette(memory, 0x80010001);
        display.sound(memory, 10);
        memory.w32(0x4b2638, 1, 0x414059);
        memory.w32(0x4b25a4, 0x468bf0, 0x41406c);

        enter_main_screen();
        memory.w32(0x4b2638, 0, 0x41407e);
        check(resume_notice(memory, &display));
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage MainMenu::pointer(std::uint32_t packed) {
    memory.w32(0x4c2c25, packed, 0x4151a5);
    return redraw_notice(memory, &display);
}

// 0x4685f0 returns the action word, even in restricted mode.
unsigned MainMenu::hit(unsigned packed) const {
    const auto x = packed & 0xffff;
    const auto y = packed >> 16;
    for (unsigned at = 0x4b6ea6; at < 0x4b6ea6 + 108; at += 12) {
        if (y >= memory.u16(at + 2, 0x4685f5) && y <= memory.u16(at + 6, 0x4685fe) &&
            x >= memory.u16(at, 0x468607) && x <= memory.u16(at + 4, 0x468610))
            return memory.u16(at + 8, 0x468619);
    }
    return 0xffffffff;
}

// 0x449170, no arguments, plain RET. The menu and gameplay key handlers
// return one even if all names are taken or opening the file fails.
Passage MainMenu::capture_screen() {
    if (!capture_io) return {0, 0x449170};
    char name[] = "WW00.lbm";
    for (unsigned i = 0; ; ++i) {
        if (i == 100) return {1, 0};
        name[2] = static_cast<char>('0' + i / 10);
        name[3] = static_cast<char>('0' + i % 10);
        if (!capture_io->exists(name)) break;
    }

    // 0x4490a0 copies 640 indices per row using the locked front page's
    // pitch. Surface8 stores the rows contiguously.
    auto buffer = memory.u32(0x4b4af8, 0x4491aa);
    if (!buffer) {
        const auto allocated = calloc_41056c(memory, heap, 640 * 480);
        if (allocated.unported) return allocated;
        buffer = allocated.value;
        memory.w32(0x4b4af8, buffer, 0x4491bd);
    }
    auto pixels = heap.block(buffer);
    std::copy_n(front().pixels.begin(), 640 * 480, pixels.begin());
    const bool opened = capture_io->open(name);
    if (opened) {
        // Convert the installed executable's PBM template once. The
        // palette is rebuilt for every capture, dropping the flags byte.
        auto header = std::span(globals).subspan(0x4b4afc - 0x4b2500, 0x338);
        if (!capture_header_ready) {
            for (unsigned offset : {4, 16, 44, 820})
                std::reverse(header.begin() + offset, header.begin() + offset + 4);
            for (unsigned offset : {20, 22, 24, 26, 32, 36, 38})
                std::swap(header[offset], header[offset + 1]);
            capture_header_ready = true;  // 0x57f1e0
        }
        const auto& entries = palette().entries();
        for (unsigned i = 0; i < 256; ++i)
            std::copy_n(entries.begin() + 4 * i, 3, header.begin() + 48 + 3 * i);
        capture_io->write(header);
        capture_io->write(pixels.first(640 * 480));
    }
    heap.free(buffer);
    memory.w32(0x4b4af8, 0, opened ? 0x4493c1 : 0x4491f1);
    if (opened) capture_io->close();
    return {1, 0};
}

Passage MainMenu::input(unsigned message, unsigned argument, const std::function<void(unsigned)>& sleep,
                        std::array<bool, 4> keys) {
    try {
        if (memory.u32(0x4b25a4, 0) == 0x41fd58) {
            game_keys(keys);
            return game_input(message, argument);
        }
        if (memory.u32(0x4b25a4, 0) == 0x47f240) return help_screen(message, argument);
        if (memory.u32(0x4b25a4, 0) == 0x48a398) return {};
        if (in_movie_replay()) return {message == 0x1402 ? 1u : 0u, 0};
        if (in_credits()) {
            if (message != 0x100 && message != 0x201) return {};
            advance_credits();
            return {1, 0};
        }
        if (in_briefing()) {
            game_keys(keys);
            if (message == 0x1402) {
                enter_briefing();
                return {1, 0};
            }
            if (message == 0x100) return briefing_key(argument);
            if (message == 0x204) {
                memory.w32(0x4b33c8, 1, 0x46c355);
                const auto at = briefing_hit(argument, false);
                const auto action = at ? memory.u16(at + 32, 0x46a1dc) : 0xffffffff;
                if (action >= 7 && action <= 14) {
                    memory.w32(0x4b6f74, action - 7, 0x46be5c);
                    memory.w32(0x4b74b8, action, 0x46be6a);
                }
                return {1, 0};
            }
            if (message == 0x205) {
                memory.w32(0x4b33c8, 0, 0x46c327);
                memory.w32(0x4b6f74, 0xffffffff, 0x46c32d);
                return {1, 0};
            }
            if (message == 0x201 || message == 0x202) {
                memory.w32(0x4b33c4, message == 0x201, 0x46c342);
                briefing_button(message == 0x201, argument);
                return {1, 0};
            }
            return {};
        }
        if (memory.u32(0x4b25a4, 0) == 0x4713e8) {
            game_keys(keys);
            if (message == 0x100) return option_key(argument);
            if (message == 0x201 || message == 0x202) {
                memory.w32(0x4b33c4, message == 0x201, 0x47168b);
                option_button(message == 0x201, argument);
                return {1, 0};
            }
            return {};
        }
        if (message == 0x201) {
            memory.w32(0x4b33c4, 1, 0x468e56);
            memory.w32(0x4b6e9c, hit(argument), 0x468e6d);
            return {1, 0};
        }
        if (message == 0x202) {
            memory.w32(0x4b33c4, 0, 0x468e37);
            const auto pressed = memory.u32(0x4b6e9c, 0x468939);
            if (hit(argument) == pressed) {
                switch (pressed) {
                case 0: enter_setup(); break;
                case 1: case 2: case 3: case 4:
                    if (!memory.u32(0x4b6e90, 0x468996)) memory.w32(0x4b6e98, pressed - 1, 0x4689a9);
                    break;
                case 5:
                    if (memory.u32(0x4b6e90, 0x468a21)) break;
                    clear_both_pages();
                    memory.w32(0x4b6e84, 0, 0x468a70);
                    mission_movie = 1;
                    return {1, 0};  // The host resumes 0x468a76 through the movie dispatcher.
                case 6:
                    if (!memory.u32(0x4b6e90, 0x468a05)) enter_credits(0x468bf0);
                    break;
                case 7:
                    if (!memory.u32(0x4b6e90, 0x468a7d))
                        file_dialog(false, memory.u32(0x4b6e84, 0x468a91), argument);
                    break;
                case 8:
                    clear_both_pages();
                    if (!post_close) throw Unmapped{0x4689f9};
                    post_close();  // WM_CLOSE, before clearing the pressed ID at 0x468bb6.
                    break;
                }
                check(select_campaign(sleep));
            }
            memory.w32(0x4b6e9c, 0xffffffff, 0x468bb6);
            return {1, 0};
        }
        if (message != 0x100) return {};
        if (argument == 0x78) return capture_screen();
        if (argument - 0x70 < 4 && !memory.u32(0x4b6e90, 0x4687bd))
            memory.w32(0x4b6e98, argument - 0x70, 0x4687c6);
        return select_campaign(sleep);
    } catch (const ReportExit&) {
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// Main-menu message 0x1403, also sent when returning to a saved game.
void MainMenu::leave_main_screen() {
    if (memory.u32(0x4b6e84, 0x468e7f)) {
        const auto faction = memory.u8(0x4b6e98, 0x468e88);
        memory.w8(0x544122, faction, 0x468e8d);
        memory.w8(0x4b342e, faction, 0x468e92);
    }
}

// Action zero at 0x468958. 0x48a658 takes the background in EAX, game
// handler in EDX and previous handler in EBX and tail-calls 0x414048.
void MainMenu::enter_setup() {
    auto& m = memory;
    prepare_game_storage();
    m.w32(0x4b66ec, 1, 0x46896e);
    for (unsigned i = 0; i < 0xc0c; ++i) m.w8(0x5440f8 + i, 0, 0x468979);
    m.w32(0x61a1c4, 0x80040005, 0x48a658);
    m.w32(0x61a1cc, 0x41fd58, 0x48a65d);
    m.w32(0x61a1c8, 0x468bf0, 0x48a668);
    m.w32(0x4b2638, 1, 0x414059);
    leave_main_screen();
    m.w32(0x4b25a4, 0x48a398, 0x41406c);
    m.w32(0x4ba4e0, 0, 0x48a4c0);
    const auto id = m.u32(0x61a1c4, 0x48a4b4);
    for (unsigned i = 0; i < 2; ++i) {
        draw_menu_frame(id);
        check(present_screen(m, display));
    }
    // The modal host retains the 640 x 480 front page for repaint.
    m.w32(0x61a1d8, 1, 0x48a4ff);
    if (!run_setup) throw Unmapped{0x486464};
    const auto result = run_setup(heap);
    check(result);
    if (result.value) {
        display.set_cursor(m, 0);
        blank_pages();
        throw Unmapped{0x489acc};
    }
    m.w32(0x4b2638, 0, 0x41407e);
}

// 0x48a398, message 0x1401. Cancel leaves the setup handler installed
// until the next timer. The old bitmap handle survives DeleteObject.
void MainMenu::idle_setup() {
    auto& m = memory;
    if (m.u8(0x612564, 0x48a575)) throw Unmapped{0x48a594};
    const auto previous = m.u32(0x61a1c8, 0x48a57e);
    m.w32(0x4b2638, 1, 0x414059);
    m.w32(0x4b25a4, previous, 0x41406c);
    if (previous != 0x468bf0) throw Unmapped{0x48a583};
    enter_main_screen();
    m.w32(0x4b2638, 0, 0x41407e);
}

// Both 0x4687cb and 0x468ad4 reach this sequence.
Passage MainMenu::select_campaign(const std::function<void(unsigned)>& sleep) {
    const auto faction = memory.u32(0x4b6e98, 0x468ad4);
    if (faction >= 0x80000000 || memory.u32(0x4b6ea0, 0x468ae1)) return {1, 0};
    play_one_shot(0x800201e6);
    sleep(20);
    display.sound(memory, 0xffffffff);
    display.sound(memory, 11);
    for (unsigned i = 0; i < 2; ++i) {
        const auto name = resources.entry(0x80000435 + faction + 4 * i);
        const auto end = std::find(name.begin(), name.end(), 0);
        if (end == name.end()) return {0, 0x41094c};
        unsigned dest = 0x5440f8 + 21 * i;
        for (auto p = name.begin(); p != end + 1; ++p) memory.w8(dest++, *p, 0x46889b);
    }
    memory.w32(0x4b2638, 1, 0x414059);
    leave_main_screen();
    memory.w32(0x4b25a4, 0x4713e8, 0x41406c);
    enter_options();
    memory.w32(0x4b2638, 0, 0x41407e);
    return {1, 0};
}

void MainMenu::draw_menu_frame(unsigned id) {
    const auto result = draw_frame(blitter, draw, frames, resources.entry(id), id, 0, 0, 0, 0, &display.back, nullptr, 0);
    if (result.unported) throw Unmapped{result.unported};
}

void MainMenu::draw_background() {
    draw_menu_frame(0x80040005);
    // 0x45870c -> 0x413ea0 -> 0x468638. All four edges are inclusive.
    const auto x = memory.u16(0x4c2c25, 0x413ea1);
    const auto y = memory.u16(0x4c2c27, 0x413eab);
    unsigned hint = 0;
    for (unsigned at = 0x4b6ea6; at < 0x4b6ea6 + 108; at += 12) {
        if (y < memory.u16(at+2, 0x468642) || y > memory.u16(at+6, 0x46864b) ||
            x < memory.u16(at, 0x468654) || x > memory.u16(at+4, 0x46865d)) continue;
        const auto index = memory.u16(at+10, 0x46868a);
        if (!memory.u32(0x4b6e90, 0x468666) || index == 0 || index == 8) hint = 0x8000025eu + index;
        break;
    }
    memory.w32(0x4b271c, hint, 0x44013c);
    memory.w16(0x4b2720, hint ? 0xffff : 0, 0x440141);
    memory.w8(0x544016, 0, 0x440153);
    memory.w8(0x4b264c, memory.u8(0x4b264c, 0x440148) | 8, 0x440159);
    if (hint) {
        const TextTarget target{blitter, draw, frames, &display.back};
        draw_centred(resources, text, target, 0, 465, 640, resources.entry(hint));
    }
}

// WM_ACTIVATEAPP at 0x415117 calls 0x414dcc with EAX active, EDX thread id, RET.
// The SDL window retains its CPU pages and palette across a focus change.
Passage MainMenu::window_focus(bool active, unsigned now) {
    try {
        memory.w32(0x4c29ec, now, 0);
        if (!active) {
            memory.w32(0x4c2c14, 1, 0x414ed6);
            return {};
        }
        if (window_active()) return {};
        if (memory.u32(0x4c2c35, 0x414e52)) display.build_surfaces(memory);
        cache.clear();
        memory.w32(0x4c2c14, 0, 0x414e99);
        repaint_screen();
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage MainMenu::idle(std::uint32_t now, std::array<bool, 4> keys) {
    try {
        memory.w32(0x4c29ec, now, 0);
        if (!window_active()) return {};  // 0x415780 waits without dispatching 0x1401.
        if (memory.u32(0x4b25a4, 0) == 0x48a398) {
            idle_setup();
            return {1, 0};
        }
        if (memory.u32(0x4b25a4, 0) == 0x41fd58) {
            game_keys(keys);
            return game_tick();
        }
        if (memory.u32(0x4b25a4, 0) == 0x47f240) return help_screen(0x1401);
        if (memory.u32(0x4b25a4, 0) == 0x4713e8) {
            game_keys(keys);
            idle_options(now);
            return {1, 0};
        }
        if (in_briefing()) {
            idle_briefing(now);
            return {1, 0};
        }
        if (in_movie_replay()) {
            idle_movie_replay();
            return {1, 0};
        }
        if (in_credits()) {
            idle_credits(now);
            return {1, 0};
        }
        if (!memory.u8(0x4b6ea4, 0x468d90)) {
            draw_background();
            memory.w8(0x4b6ea4, 1, 0x468da3);
        }
        if (now >= memory.u32(0x4b2744, 0x468da9) && memory.u8(0x4b6ea4, 0x468db1)) {
            check(present_screen(memory, display));
            memory.w8(0x4b6ea4, 0, 0x468dc4);
            memory.w32(0x4b2744, now + 62, 0x468dca);
        }
        return {1, 0};
    } catch (const ReportExit&) {
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
