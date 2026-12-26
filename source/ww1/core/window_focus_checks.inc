// WM_ACTIVATEAPP and WinMain's idle branch. See checks/ww1/check-window-focus.py.
Passage focus_step(MainMenu& menu, unsigned step, unsigned now) {
    if (!step) return {};
    if (step == 1) return menu.window_focus(false, now);
    if (step == 4 || step == 5) return menu.window_focus(true, now);
    return menu.idle(now);
}

void window_focus_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Sample { unsigned mode, step, now, state, front, back, palette; };
    constexpr Sample refs[] = {
#include "window_focus_refs.inc"
    };
    static_assert(std::size(refs) == 5 * 7);
    constexpr unsigned fields[][2] = {
        {0x4b25a4,4}, {0x4b6e84,4}, {0x4c2c14,4}, {0x4c29ec,4}, {0x4b2744,4},
        {0x4c2c24,5}, {0x4c2d55,3}, {0x4b6ea4,1}, {0x4b6f1c,1}
    };
    for (unsigned mode = 0; mode < 5; ++mode) {
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        menu.read_credits = [&] { return read_file(suite.data_directory / "CREDITS.TXT"); };
        unsigned stop = menu.enter().unported;
        const auto check = [&](Passage p) { if (!stop) stop = p.unported; };
        const auto sleep = [](unsigned) {};
        const auto click = [&](unsigned x, unsigned y) {
            const auto point = x | (y << 16);
            check(menu.pointer(point));
            check(menu.input(0x201, point, sleep));
            check(menu.input(0x202, point, sleep));
        };
        if (mode == 4) {
            click(510, 270);
            check(menu.idle(80));
        } else {
            check(menu.idle(0));
            if (mode >= 1) {
                check(menu.input(0x100, 0x70, sleep));
                check(menu.idle(80));
            }
            if (mode >= 2) {
                click(375, 420);
                check(menu.idle(160));
            }
            if (mode == 3) {
                click(530, 420);
                check(menu.idle(240));
            }
        }
        for (const auto& s : refs) {
            if (s.mode != mode) continue;
            check(focus_step(menu, s.step, s.now));
            std::vector<std::uint8_t> data;
            for (auto [a, n] : fields)
                for (unsigned i = 0; i < n; ++i) data.push_back(m.u8(a + i, 0));
            const auto front = crc32(menu.front().pixels), back = crc32(menu.back().pixels);
            const auto palette = crc32(menu.palette().entries()), state = crc32(data);
            const bool ok = !stop && state == s.state && front == s.front && back == s.back && palette == s.palette;
            suite.report("window focus " + std::to_string(mode) + " step " + std::to_string(s.step), ok);
            if (!ok) suite.out << "  stop " << std::hex << stop << " state " << state << " front " << front
                               << " back " << back << " palette " << palette << std::dec << '\n';
        }
    }
}

// checks/ww1/check-game-focus.py alters a tile and explored word between messages.
void game_focus_checks(Suite& suite, MainMenu& menu, bool paused) {
    struct Sample { bool paused; unsigned step, now, state, rng, front, back, terrain, minimap; };
    constexpr Sample refs[] = {
#include "game_focus_refs.inc"
    };
    static_assert(std::size(refs) == 14);
    constexpr unsigned fields[][2] = {
        {0x4b25a4,4}, {0x4b6e84,4}, {0x4c2c14,4}, {0x4c29ec,4}, {0x4b2744,4},
        {0x4c2c24,5}, {0x4c2d55,3}, {0x4b264c,1}, {0x4b33c0,1}, {0x5425b8,0x1a5e}
    };
    auto& m = menu.memory;
    menu.apply_game_settings();
    Passage result{};
    if (paused) {
        result = request_pause(menu, 3);
        if (!result.unported) result = menu.idle(320);
    } else {
        m.w32(0x4b2744, 0, 0);
        result = menu.pointer(300 | (240 << 16));
        for (unsigned i = 1; !result.unported && i <= 3; ++i) result = menu.idle(i * 80);
    }
    for (const auto& s : refs) {
        if (s.paused != paused) continue;
        if (s.step == 2) {
            m.w16(0x4d5b78 + 2 * (96 * 25 + 8), 0x8001, 0);
            m.w32(0x556410 + 12 * 25, 0, 0);
        }
        if (!result.unported) result = focus_step(menu, s.step, s.now);
        std::vector<std::uint8_t> data;
        for (auto [a, n] : fields)
            for (unsigned i = 0; i < n; ++i) data.push_back(m.u8(a + i, 0));
        const auto front = crc32(menu.front().pixels), back = crc32(menu.back().pixels);
        const auto terrain = crc32(menu.terrain().pixels), map = crc32(menu.minimap().pixels);
        const auto state = crc32(data), rng = menu.rng.state();
        const bool ok = !result.unported && state == s.state && rng == s.rng && front == s.front &&
                        back == s.back && terrain == s.terrain && map == s.minimap;
        suite.report((paused ? "paused mission focus " : "mission focus ") + std::to_string(s.step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << " rng " << rng
                           << " front " << front << " back " << back << " terrain " << terrain
                           << " minimap " << map << std::dec << '\n';
    }
}
