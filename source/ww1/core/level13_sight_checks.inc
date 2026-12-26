// checks/ww1/check-level13-sight.py. Start from the F2 briefing with
// mission index 5, no tips, startup speed and no player orders.
struct Level13Sample {
    unsigned step, requests, state, seed, sight, events, pass, cells, pixels;
};
constexpr Level13Sample level13_samples[]{
#include "level13_sight_refs.inc"
};

void level13_sight_check(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
    screen.apply_game_settings();
    unsigned timer = 0;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    const auto hash = [&](unsigned at, unsigned n) {
        bytes.clear();
        append(at, n);
        return crc32(bytes);
    };
    constexpr unsigned ai = 0x580a80 + 9 * 0x7628;
    constexpr unsigned actors[][2] = {{51,82},{41,72},{90,121}};
    constexpr unsigned houses[] = {193,164,176,168,161,163,180,190,174,186,169,173,155,175,182,184};
    for (const auto& f : level13_samples) {
        MainMenu::UnitTrace trace;
        trace.checkpoint = 0;
        auto* previous = screen.unit_trace;
        while (!result.unported && timer < f.step) {
            if (timer + 1 == f.step) screen.unit_trace = &trace;
            result = screen.idle(80 * ++timer);
        }
        screen.unit_trace = previous;
        const auto label = "Level 13 timer " + std::to_string(f.step);
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << " at " << timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        for (const auto& request : trace.sounds) {
            if (request[2] != 0x800201f0) continue;
            for (const auto value : {request[0],request[2]})
                for (unsigned i = 0; i < 32; i += 8) bytes.push_back(static_cast<std::uint8_t>(value >> i));
        }
        const auto requests = crc32(bytes);
        bytes.clear();
        append(0x542530,4); append(0x4b274e,6); append(0x4b3ae4,4); append(0x544098,8); append(0x556890,2);
        append(ai+0x6c09+64*12,4); append(0x544194+8*257,4);
        for (const auto& [id,slot] : actors) {
            const unsigned t = 0x5044a0 + 124*id, u = 0x4ea7a0 + 120*slot;
            append(t,41); append(t+65,6); append(u,4); append(u+12,108);
        }
        for (const auto id : houses) {
            const unsigned t = 0x5044a0 + 124*id;
            append(t,41); append(t+59,4);
        }
        for (const auto owner : {1,9,10}) {
            const unsigned p = 0x5440f8 + 257 * (owner-1);
            append(p+60,88); append(p+150,8); append(p+169,8); append(p+233,6);
        }
        const auto state = crc32(bytes);
        const auto sight = hash(ai+9,0x7080), events = hash(0x5425b8,0x1a5e);
        const auto pass = hash(kPassMaps,kPassMapsSize), cells = hash(0x4f1f28,0x12000);
        const auto pixels = crc32(screen.front().pixels);
        suite.report(label + " recruitment sounds", requests == f.requests);
        suite.report(label + " actors, owners and counters", state == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " player 9 sight", sight == f.sight);
        suite.report(label + " events", events == f.events);
        suite.report(label + " maps", pass == f.pass && cells == f.cells);
        suite.report(label + " pixels", pixels == f.pixels);
        if (state != f.state || requests != f.requests)
            suite.out << "  state " << std::hex << state << '/' << f.state
                      << " sounds " << requests << '/' << f.requests << std::dec << '\n';
    }
}
