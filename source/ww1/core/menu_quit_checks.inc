// Compare the cursor, button state and both pages when PostMessageA
// runs, then again on return from 0x46891c.
void menu_quit_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    using Snapshot = std::array<unsigned, 9>;
    struct Sample {
        bool restricted;
        unsigned x, y;
        Snapshot posted, released;
    };
    constexpr Sample samples[] = {
#include "menu_quit_refs.inc"
    };
    for (const auto& sample : samples) {
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        bool ok = !menu.enter().unported;
        m.w32(0x4b6e90, sample.restricted, 0);
        ok &= !menu.idle(0).unported;
        MainMenu::UnitTrace trace;
        menu.unit_trace = &trace;
        const auto snapshot = [&]() -> Snapshot {
            return {m.u32(0x4b25a4, 0), m.u32(0x4b33c4, 0), m.u32(0x4b6e9c, 0), m.u32(0x4b6e98, 0),
                    trace.flips, m.u8(0x4c2c24, 0), m.u8(0x4c2d57, 0), crc32(menu.front().pixels),
                    crc32(menu.back().pixels)};
        };
        unsigned posts = 0;
        menu.post_close = [&] {
            ++posts;
            ok &= snapshot() == sample.posted;
        };
        const auto sleep = [&](unsigned) { ok = false; };
        const auto press = (420u << 16) | 320;
        const auto release = (sample.y << 16) | sample.x;
        ok &= !menu.pointer(press).unported;
        ok &= !menu.input(0x201, press, sleep).unported;
        ok &= !menu.pointer(release).unported;
        const auto result = menu.input(0x202, release, sleep);
        suite.report("main menu quit at " + std::to_string(sample.x) + "," + std::to_string(sample.y),
                     ok && !result.unported && posts == (sample.posted[0] != 0) && snapshot() == sample.released);
    }
}
