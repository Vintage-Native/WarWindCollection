// checks/ww1/check-level75-travel.py, F2 mission index 9 with tips off.
struct South75Frame {
    unsigned step, state, seed, pass, cells, events, pixels;
};
#include "level75_travel_refs.inc"

void level75_travel_check(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    CampaignReplay replay{screen, south75_orders, screen.pointer(156 | (132 << 16))};
    screen.apply_game_settings();
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    const auto hash = [&](unsigned at, unsigned n) {
        bytes.clear();
        append(at, n);
        return crc32(bytes);
    };
    for (const auto& f : south75_frames) {
        MainMenu::UnitTrace trace;
        trace.checkpoint = 0;
        auto* previous = screen.unit_trace;
        if (f.step == 1729 || f.step == 2308) screen.unit_trace = &trace;
        replay.advance(f.step);
        screen.unit_trace = previous;
        const auto label = "Level 75 travel timer " + std::to_string(f.step);
        if (replay.result.unported) {
            suite.out << label << " stop " << std::hex << replay.result.unported
                      << std::dec << " at " << replay.timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        append(0x4b2640, 2); append(0x4b264c, 1); append(0x4b274c, 8);
        append(0x4b60ec, 6); append(0x5440e4, 2); append(0x4e9828, 120);
        constexpr unsigned ids[][2] = {
            {169,13},{596,137},{597,138},{599,140},{601,142},{612,153},{613,154},{616,157}
        };
        for (const auto& [id, slot] : ids) {
            const unsigned t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
            append(t, 41); append(t + 65, 10); append(u, 4); append(u + 12, 33); append(u + 84, 22);
        }
        for (const auto id : {250,251,255}) {
            const auto t = 0x5044a0 + 124 * id;
            append(t, 41); append(t + 65, 10);
        }
        bytes.push_back(m.u32(0x5e0af4, 0) != 0);
        const auto state = crc32(bytes);
        suite.report(label + " units, vehicles and trigger", state == f.state);
        suite.report(label + " clock and RNG", m.u32(0x542530, 0) == f.step && screen.rng.state() == f.seed);
        suite.report(label + " maps", hash(kPassMaps, kPassMapsSize) == f.pass &&
                     hash(0x4f1f28, 0x12000) == f.cells);
        suite.report(label + " events", hash(0x5425b8, 0x1a5e) == f.events);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        if (f.step == 1729)
            suite.report(label + " command 137", trace.script_moves == std::array<unsigned,5>{4,601,169,13,137});
        if (f.step == 2308)
            suite.report(label + " command 101", trace.script_moves == std::array<unsigned,5>{3,616,169,11,101});
        if (state != f.state)
            suite.out << "  state " << std::hex << state << '/' << f.state << std::dec << '\n';
    }
}
