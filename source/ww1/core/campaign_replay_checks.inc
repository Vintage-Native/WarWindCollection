// checks/ww1/check-campaign-replay.py runs the options click and each
// subsequent timer in the original with the codec boundary recorded.
void campaign_replay_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Step {
        unsigned side, victories;
        bool full, captions;
        unsigned skips;
        bool restricted, cancel;
        unsigned index, state, front, back, palette, sound;
        std::string_view paths[2];
    };
    constexpr Step steps[] = {
#include "campaign_replay_refs.inc"
    };
    constexpr unsigned fields[][2] = {
        {0x4b25a4,4}, {0x4b7734,12}, {0x4b66e8,4}, {0x4b6e84,8}, {0x4b6e98,4},
        {0x4b342e,1}, {0x4b76f4,12}, {0x4b7704,8}, {0x4c2950,4}, {0x4c2c24,1},
        {0x4c2d57,1}, {0x4b2638,4}, {0x5e1da0,8}, {0x4b2744,4}, {0x4b33c4,4}
    };
    unsigned row = 0;
    while (row < std::size(steps)) {
        const auto& c = steps[row];
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        constexpr unsigned point = (300 << 16) | 501;
        bool ok = !menu.enter().unported && !menu.input(0x100, 0x70 + c.side, [](unsigned) {}).unported
                  && !menu.idle(0).unported;
        m.w32(0x4c2bf0, 640, 0);
        m.w32(0x4c2bec, 480, 0);
        m.w32(0x4c2bfc, 8, 0);
        m.w8(0x4b76ba, c.full, 0);
        m.w8(0x4b76b8, c.captions, 0);
        m.w32(0x4b6e90, c.restricted, 0);
        m.w32(0x4b2600, 0, 0);
        m.w32(0x4c2a08, 1, 0);
        unsigned reads = 0, clips = 0;
        menu.read_victories = [&] { ++reads; return c.victories; };
        menu.write_victories = [&](unsigned) { ok = false; };
        MainMenu::UnitTrace trace;
        menu.unit_trace = &trace;
        ok &= !menu.pointer(point).unported;
        do {
            const auto& step = steps[row++];
            const auto now = (step.index + 1) * 62;
            m.w32(0x4c29ec, now, 0);
            std::vector<std::uint8_t> log, bytes;
            const auto append = [&](unsigned value) {
                for (unsigned i = 0; i < 4; ++i) log.push_back(value >> (8 * i));
            };
            const auto music = [&] {
                for (auto track : trace.music_requests) append(track);
                trace.music_requests.clear();
            };
            const auto sleep = [&](unsigned ms) { music(); append(ms); };
            auto result = step.index == 0 ? menu.input(0x201, point, sleep)
                        : step.index == 1 ? menu.input(0x202, c.cancel ? (300 << 16) | 300 : point, sleep)
                                          : menu.idle(now);
            unsigned count = 0;
            if (!result.unported && menu.movie_pending()) {
                ok &= menu.in_movie_replay();
                result = menu.play_mission_movie([&](std::string_view path, unsigned flags) {
                    ok &= count < 2 && path == step.paths[count] && !path.empty()
                       && flags == ((c.full ? 0x140u : 0) | (c.captions ? 0x2800u : 0))
                       && flags == m.u32(0x5e1da0, 0) && m.u32(0x4b25a4, 0) == 0x4786c4
                       && !m.u32(0x4c2950, 0) && !m.u8(0x4c2c24, 0) && m.u8(0x4c2d57, 0) == 1;
                    ++count;
                    return (c.skips & (1u << clips++)) ? MainMenu::MovieResult::skipped : MainMenu::MovieResult::finished;
                }, sleep);
            }
            music();
            for (const auto& [at, length] : fields)
                for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
            const auto state = crc32(bytes), sound = crc32(log);
            const auto front = crc32(menu.front().pixels), back = crc32(menu.back().pixels);
            const auto palette = crc32(menu.palette().entries());
            const bool match = ok && result.value && !result.unported && !menu.movie_pending() &&
                reads == (step.index && !c.cancel) && count == unsigned(!step.paths[0].empty()) + !step.paths[1].empty()
                && state == step.state && front == step.front && back == step.back && palette == step.palette && sound == step.sound;
            suite.report("campaign replay " + std::to_string(row) + " faction " + std::to_string(c.side), match);
            if (!match)
                suite.out << "  playback " << ok << " count " << count << " reads " << reads << " stop "
                          << std::hex << result.unported << " state " << state << "/" << step.state
                          << " sound " << sound << "/" << step.sound << " pages " << front << "/" << step.front
                          << " " << back << "/" << step.back << " palette " << palette << "/" << step.palette
                          << std::dec << '\n';
        } while (row < std::size(steps) && steps[row].index);
    }
}
