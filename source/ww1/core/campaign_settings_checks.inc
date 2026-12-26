// checks/ww1/check-campaign-settings.py captures the button list, both
// display pages and calls to the settings and music routines.
void campaign_settings_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Step { unsigned side, event, x, y, now, state, buttons, calls, front, back, palette; };
    constexpr Step steps[] = {
#include "campaign_settings_refs.inc"
    };
    constexpr unsigned fields[][2] = {
        {0x4b25a4,4}, {0x4b6e84,8}, {0x4b6e98,4}, {0x4b76f4,12}, {0x4b7704,32},
        {0x4b33c4,4}, {0x5e1d84,8}, {0x5e1d96,2}, {0x4b76b0,11}, {0x4b26a0,40},
        {0x5e1da0,4}, {0x4b2744,4}, {0x4c2c24,1}, {0x4c2d57,1}
    };
    for (unsigned side = 0; side < 4; ++side) {
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        const auto sleep = [](unsigned) {};
        bool ok = !menu.enter().unported && !menu.input(0x100, 0x70 + side, sleep).unported
                  && !menu.idle(0).unported;
        MainMenu::UnitTrace trace;
        menu.unit_trace = &trace;
        std::vector<std::uint8_t> calls;
        auto append = [&](unsigned n) {
            for (unsigned i = 0; i < 4; ++i) calls.push_back(n >> (8 * i));
        };
        menu.read_tips = [] { return 7u; };
        menu.write_setting = [&](std::string_view key, unsigned value) {
            constexpr unsigned game[] = {0x4b1504,0x4b1510,0x4b1524,0x4b1538,0x4b154c,0x4b1560};
            unsigned address = 0;
            for (unsigned i = 0; i < std::size(menu.sound_settings); ++i)
                if (menu.sound_settings[i] == key) address = 0x4b14b4 + 16 * i;
            for (unsigned i = 0; i < std::size(menu.game_settings); ++i)
                if (menu.game_settings[i] == key) address = game[i];
            append(address);
            append(value);
        };
        unsigned index = 0;
        for (const auto& step : steps) {
            if (step.side != side) continue;
            calls.clear();
            trace.music_requests.clear();
            const unsigned pos = (step.y << 16) | step.x;
            if (step.event == 0x201) ok &= !menu.pointer(pos).unported;
            m.w32(0x4c29ec, step.now, 0);
            const auto result = step.event ? menu.input(step.event, pos, sleep) : menu.idle(step.now);
            for (const auto track : trace.music_requests) {
                append(0);
                append(track);
            }
            std::vector<std::uint8_t> data;
            const auto take = [&](unsigned at, unsigned size) {
                for (unsigned i = 0; i < size; ++i) data.push_back(m.u8(at + i, 0));
            };
            for (auto& [at, size] : fields) take(at, size);
            const auto state = crc32(data);
            data.clear();
            for (auto at = m.u32(0x4b7700, 0); at; at = m.u32(at + 14, 0)) take(at, 14);
            const auto buttons = crc32(data), log = crc32(calls);
            const auto front = crc32(menu.front().pixels), back = crc32(menu.back().pixels);
            const auto palette = crc32(menu.palette().entries());
            const bool match = ok && !result.unported && state == step.state && buttons == step.buttons &&
                               log == step.calls && front == step.front && back == step.back && palette == step.palette;
            suite.report("campaign settings side " + std::to_string(side) + " event " + std::to_string(index++), match);
            if (!match)
                suite.out << "  stop " << std::hex << result.unported << " state " << state << "/" << step.state
                          << " buttons " << buttons << "/" << step.buttons << " calls " << log << "/" << step.calls
                          << " pages " << front << "/" << step.front << " " << back << "/" << step.back
                          << " palette " << palette << "/" << step.palette << std::dec << '\n';
            if (result.unported) break;
        }
    }
}
