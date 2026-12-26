// The dispatcher probe records both pages and the menu state before
// and after the first timer. See checks/ww1/check-intro-dispatch.py.
void intro_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Settings {
        unsigned values[11], defaults, state;
    };
    constexpr Settings settings[] = {
#include "startup_settings_refs.inc"
    };
    const std::string_view names[] = {"Sound FX Status", "Music Status", "Sound FX Volume", "Music Volume",
        "Music Selection", "Enemy Health Bars", "Game Speed", "Opponent Difficulty", "Screen Scroll Speed",
        "Cinematic Subtitles", "Full Screen Cinematics"};
    for (unsigned i = 0; i < std::size(settings); ++i) {
        const auto& ref = settings[i];
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        std::vector<std::uint8_t> values;
        const auto append = [&](unsigned address, unsigned size) {
            for (unsigned j = 0; j < size; ++j) values.push_back(m.u8(address + j, 0));
        };
        m.w32(0x5e1da0, 0x01024608, 0);
        append(0x4b76b0, 11);
        bool ok = crc32(values) == ref.defaults;
        unsigned reads = 0;
        menu.read_setting = [&](std::string_view name, unsigned fallback) {
            constexpr unsigned offsets[] = {0,1,2,3,4,9,5,6,7,8,10};
            if (reads >= std::size(names)) { ok = false; return fallback; }
            ok &= names[reads] == name && fallback == values[offsets[reads]];
            return ref.values[reads++];
        };
        std::vector<unsigned> writes, expected;
        if ((ref.values[9] & 255) > 1) expected.push_back(10);
        if ((ref.values[10] & 255) > 1) expected.push_back(11);
        menu.write_setting = [&](std::string_view name, unsigned value) {
            writes.push_back(reads);
            ok &= (reads == 10 && name == names[9] && value == 0) || (reads == 11 && name == names[10] && value == 1);
        };
        menu.load_settings();
        values.clear();
        append(0x4b76b0, 11);
        append(0x4b26a0, 40);
        append(0x5e1da0, 4);
        append(0x4b6e90, 4);
        suite.report("startup settings " + std::to_string(i), ok && reads == 11 && writes == expected &&
                     crc32(values) == ref.state);
    }

    struct Frame { unsigned state, front, back, palette; };
    struct Case {
        bool startup, audio, full, captions;
        unsigned skips;
        bool restricted;
        unsigned request, effective;
        Frame initial, idle;
    };
    constexpr Case cases[] = {
#include "intro_refs.inc"
    };
    struct Device final : PrimaryAudio {
        bool fallback = false;
        std::vector<unsigned> log;
        int level(unsigned n) override { log.push_back(0x1800 + n); return 0; }
        int create_primary(unsigned& handle) override { log.push_back(0xc); handle = 1; return 0; }
        int format(unsigned rate, unsigned bits, unsigned channels) override {
            log.insert(log.end(), {0x38, rate, bits, channels});
            return fallback;
        }
        void stop_primary() override { log.push_back(0x48); }
        int start_primary() override { log.push_back(0x30); return 0; }
        void close_device() override { log.push_back(8); }
    };
    unsigned index = 0;
    for (const auto& c : cases) {
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        Device device;
        device.fallback = !c.full;
        menu.primary = &device;
        MainMenu::UnitTrace trace;
        bool ok = true;
        const auto check = [&](Passage p) {
            if (p.unported) suite.out << "  intro stopped at " << std::hex << p.unported << std::dec << '\n';
            ok &= !p.unported;
        };
        if (!c.startup) check(menu.enter());
        menu.unit_trace = &trace;
        m.w32(0x4c2bf0, 640, 0);
        m.w32(0x4c2bec, 480, 0);
        m.w32(0x4c2bfc, 8, 0);
        m.w8(0x4b76ba, c.full, 0);
        m.w8(0x4b76b8, c.captions, 0);
        m.w32(0x4b6e90, c.restricted, 0);
        m.w32(0x4b2600, c.audio, 0);
        m.w32(0x4c2a08, 1, 0);
        unsigned writes = 0, clips = 0, pauses = 0;
        menu.write_setting = [&](std::string_view key, unsigned value) {
            ++writes;
            ok &= key == "Cinematic Subtitles" && value == 1;
        };
        const auto sleep = [&](unsigned ms) {
            ++pauses;
            ok &= ms == 20 && trace.music_requests.size() == pauses && trace.music_requests.back() == 0xffffffff;
        };
        if (c.startup) {
            check(menu.start_application());
            const bool surfaces = m.u32(0x5424bc, 0) == 108 && m.u32(0x5424c0, 0) == 6 &&
                m.u32(0x5424c4, 0) == 453 && m.u32(0x5424c8, 0) == 518 &&
                m.u32(0x54253c, 0) == 96 && m.u32(0x542540, 0) == 96 &&
                m.u32(0x542528, 0) && m.u32(0x54252c, 0);
            ok &= surfaces;
        } else {
            constexpr unsigned point = (80 << 16) | 320;
            check(menu.pointer(point));
            check(menu.input(0x201, point, sleep));
            check(menu.input(0x202, point, sleep));
        }
        std::vector<unsigned> audio;
        if (c.startup && c.audio) {
            audio = {0x1802, 0xc, 0x38, 22050, 16, 1};
            if (device.fallback) audio.insert(audio.end(), {0x48, 0x1801});
            audio.push_back(0x30);
        }
        ok &= device.log == audio && writes == (c.startup && !c.audio);
        const bool dispatch = c.startup || !c.restricted;
        ok &= menu.movie_pending() == dispatch;
        if (menu.movie_pending())
            check(menu.play_mission_movie([&](std::string_view path, unsigned flags) {
                ok &= clips < 2 && pauses == 1 && path == (clips ? "VIDS\\OPEN\\WWOPEN.AVI" : "VIDS\\OPEN\\LOGOS.AVI")
                    && flags == c.request && m.u32(0x5e1da0, 0) == flags
                    && MainMenu::movie_options(flags) == c.effective && m.u32(0x4b25a4, 0) == 0x4786c4
                    && m.u32(0x4c2950, 0) == 0 && m.u8(0x4c2c24, 0) == 255 && m.u8(0x4c2d57, 0) == 1;
                return c.skips & (1u << clips++) ? MainMenu::MovieResult::skipped : MainMenu::MovieResult::finished;
            }, sleep));
        std::vector<unsigned> music;
        if (dispatch) music = {0xffffffff, 0xffffffff, 10};
        ok &= trace.music_requests == music && pauses == 2 * dispatch && clips == (c.restricted ? 0 : 2);
        const auto compare = [&](const Frame& expected) {
            constexpr unsigned fields[][2] = {
                {0x4b25a4,4}, {0x4b6e84,8}, {0x4b6e98,8}, {0x4c2950,4}, {0x4c2c24,1}, {0x4c2d57,1},
                {0x4b2638,4}, {0x4b76b8,1}, {0x4b76ba,1}, {0x5e1da0,8}, {0x4b2728,1}
            };
            std::vector<std::uint8_t> bytes;
            for (const auto& [at, size] : fields)
                for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at + i, 0));
            const Frame f{crc32(bytes), crc32(menu.front().pixels), crc32(menu.back().pixels),
                          crc32(menu.palette().entries())};
            const bool match = f.state == expected.state && f.front == expected.front &&
                               f.back == expected.back && f.palette == expected.palette;
            if (!match || !ok)
                suite.out << "  intro dispatch " << ok << " clips " << clips << " pauses " << pauses
                          << " state " << std::hex << f.state << " pages " << f.front << ' ' << f.back
                          << " palette " << f.palette << std::dec << '\n';
            return match;
        };
        const bool initial = compare(c.initial);
        check(menu.idle(200));
        const bool idle = compare(c.idle);
        suite.report(std::string(c.startup ? "startup" : "menu") + " intro dispatch " + std::to_string(index++),
                     ok && initial && idle);
    }
}
