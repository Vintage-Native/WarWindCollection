#include "core/main_menu.hpp"

#include <algorithm>

namespace ww1 {

// 0x468348, read DWORD settings with each initialized byte as its default.
// Only the low byte participates in either range check.
void MainMenu::load_settings() {
    auto& m = memory;
    const auto load = [&](const char* name, unsigned address, unsigned pc) {
        const auto fallback = m.u8(address, pc);
        m.w8(address, read_setting ? read_setting(name, fallback) : fallback, pc);
    };
    for (unsigned i = 0; i < std::size(sound_settings); ++i)
        load(sound_settings[i], 0x4b76b0 + i, 0x46835a + 23 * i);
    unsigned pc = 0x4683cd;
    for (const unsigned i : {4u, 0u, 1u, 2u, 3u, 5u}) {
        const auto at = 0x4b76b5 + i;
        load(game_settings[i], at, pc);
        if ((i == 3 || i == 5) && m.u8(at, pc + 5) > 1) {
            m.w8(at, i == 5, i == 5 ? 0x46846d : 0x468439);
            if (write_setting) write_setting(game_settings[i], i == 5);
            if (i == 3) apply_game_settings();
        }
        pc = i == 3 ? 0x46845d : pc + 23;
    }
    apply_game_settings();
}

// 0x41848c, no arguments. Leave the eight intervening bytes untouched.
void MainMenu::reset_mission_state() {
    std::fill_n(mission_state.begin(), 0x168, 0);
    std::fill_n(mission_state.begin() + 0x170, 8, 0);
}

// 0x41f454, EAX=1. 0x411aa4 takes height, width, handle out and
// descriptor in EAX, EDX, EBX, ECX, plus a zero stack argument (RET 4).
void MainMenu::initialize_surfaces() {
    auto& m = memory;
    if (m.u8(0x4b2728, 0x41f45b)) return;
    prepare_game_storage();
    const auto create = [&](unsigned height, unsigned width, unsigned out, unsigned desc, unsigned handle) {
        m.w32(desc, 0x6c, 0x411aae);
        m.w32(desc + 4, 6, 0x411ab9);
        m.w32(desc + 8, height, 0x411ac1);
        m.w32(desc + 0x68, m.u32(0x4b25fc, 0x411ab4), 0x411ac7);
        m.w32(desc + 12, width, 0x411acf);
        m.w32(out, handle, 0x411ad5);
        m.w32(0x4c2c1c, 0, 0x411ad8);
    };
    display.terrain = {518, 453, std::vector<std::uint8_t>(518 * 453)};
    create(453, 518, 0x542528, 0x5424bc, 4);
    // prepare_game_storage allocates the 96-wide map with pitch 128.
    create(96, 96, 0x54252c, 0x542534, 5);
    m.w8(0x4b2728, 1, 0x41f49b);
}

// 0x410cc8 takes EAX sample rate, DX bits and BX channels, plain RET.
// The initial 22050/8/1 request and the format fallback both select
// normal cooperation without SetFormat. Only 0x468542 starts playback.
void MainMenu::initialize_audio(unsigned bits) {
    auto& m = memory;
    if (!m.u32(0x4b2600, 0x410cd3)) return;
    if (!primary) throw Unmapped{bits == 8 ? 0x410d1au : 0x410d53u};
    const auto ensure_primary = [&] {
        if (m.u32(0x4c2b3c, 0x410c2f)) return;
        unsigned handle = 0;
        m.w32(0x4c2c1c, primary->create_primary(handle), 0x410c6f);
        m.w32(0x4c2b3c, handle, 0x410c6c);
        if (!handle) throw Unmapped{0x410c28};
    };
    const auto select = [&](unsigned priority) {
        stop_effects();
        if (m.u32(0x4c2b3c, 0x410ce5)) primary->stop_primary();
        const auto result = primary->level(priority);
        m.w32(0x4c2c1c, result, priority == 2 ? 0x410d56 : 0x410d1d);
        return result == 0;
    };
    const auto normal = [&] {
        if (select(1)) return true;
        primary->close_device();
        m.w32(0x4b2600, 0, 0x410d37);
        return false;
    };
    if (bits == 8) {
        normal();
        return;
    }
    if (select(2)) {
        ensure_primary();
        const auto result = primary->format(22050, bits, 1);
        m.w32(0x4c2c1c, result, 0x410db8);
        if (result && !normal()) return;
    }
    // 0x410c8c starts the looping primary even after a priority error.
    ensure_primary();
    m.w32(0x4c2c1c, primary->start_primary(), 0x410cb2);
}

// 0x415575, entered after window creation on a fresh launch. The host
// supplies the device, resources and clock. A failed first cooperation
// request releases the device before the settings and subtitle checks.
Passage MainMenu::launch() {
    try {
        initialize_audio(8);  // 0x4155a3
        load_settings();      // 0x4155b1, message 0x1400
        if (!memory.u32(0x4c29e8, 0x410b73)) memory.w32(0x4c29ec, 0, 0x410b8b);
        return start_application();  // 0x415714
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x4682e0, EAX 0x1402, after the host has opened the display and archives.
Passage MainMenu::start_application() {
    try {
        auto& m = memory;
        if (!resources.is_open(1)) return {0, 0x41051c};
        m.w32(0x4b6e84, 0, 0x4684ad);
        m.w32(0x4b6e94, read_setting ? read_setting("DisplayHack", 0) : 0, 0x4684b8);
        set_font(resources, text, 0x800100e9 + 4 * m.u8(0x4b342e, 0x4684bf));
        m.w32(0x4c2bf0, 640, 0x4684e0);
        m.w32(0x4c2bec, 480, 0x4684e0);
        m.w32(0x4c2bfc, 8, 0x4684e0);
        initialize_surfaces();
        reset_status();
        reset_mission_state();
        if (!m.u32(0x4b2600, 0x410c7c)) {
            if (write_setting) write_setting(game_settings[3], 1);
            m.w8(0x4b76b8, 1, 0x468536);
            apply_game_settings();
        }
        initialize_audio(16);
        cache.clear();
        display.set_palette(m, 0x80010000);
        const auto cleared = blit_screen(m, display, 0, 0, 480, 640, 0);
        if (cleared.unported) return cleared;
        mission_movie = 1;
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
