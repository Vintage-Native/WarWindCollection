// checks/ww1/check-group-reveal.py compares the normal opening and a
// subtype 7 control made immediately before the assignment.
struct GroupRevealSample {
    unsigned step, sounds, state, seed, pass, cells, pixels;
};
#include "group_reveal_refs.inc"

void group_reveal_check(Suite& suite, MainMenu& screen, unsigned variant) {
    const std::span<const GroupRevealSample> samples = variant ?
        std::span<const GroupRevealSample>(group_reveal_1) : std::span<const GroupRevealSample>(group_reveal_0);
    constexpr unsigned t = 0x5044a0 + 124 * 1085, u = 0x4ea7a0 + 120 * 152;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
    screen.apply_game_settings();
    unsigned timer = 0;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    for (const auto& f : samples) {
        MainMenu::UnitTrace trace;
        trace.checkpoint = 0;
        auto* previous = screen.unit_trace;
        while (!result.unported && timer < f.step) {
            if (timer + 1 == f.step) screen.unit_trace = &trace;
            if (variant && timer == 2172) m.w8(t, 7, 0);
            result = screen.idle(80 * ++timer);
        }
        screen.unit_trace = previous;
        const auto label = "Level 52 group reveal " + std::to_string(variant ? 7 : 10) +
                           " timer " + std::to_string(f.step);
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << " at " << timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        for (const auto& sound : trace.sounds) {
            if (sound[0] != t || (sound[2] != 0x8002008c && sound[2] != 0x8002008d)) continue;
            for (auto value : sound)
                for (unsigned i = 0; i < 32; i += 8) bytes.push_back(static_cast<std::uint8_t>(value >> i));
        }
        const auto sounds = crc32(bytes);
        bytes.clear();
        append(0x542530,4); append(0x4b3ae4,4); append(t,41); append(u,4);
        append(u+12,30); append(u+84,22); append(0x5044a0+124*1200,41);
        append(0x544134,6); append(0x4b274e,6);
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto pass = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        suite.report(label + " sounds", sounds == f.sounds);
        suite.report(label + " state", state == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " maps", pass == f.pass && cells == f.cells);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        if (sounds != f.sounds || state != f.state)
            suite.out << "  sounds " << std::hex << sounds << '/' << f.sounds << " state " << state << '/' << f.state
                      << std::dec << '\n';
    }
}
