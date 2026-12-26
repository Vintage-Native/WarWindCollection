// checks/ww1/check-level64-contact.py. F2 mission index 8 with no tips.
void level64_contact_check(Suite& suite, MainMenu& screen) {
    struct Sample {
        unsigned actor, state, seed, pass, cells, pixels;
    };
    constexpr Sample samples[]{
#include "level64_contact_refs.inc"
    };
    auto& m = screen.memory;
    const auto thing = [](unsigned id) { return 0x5044a0 + 124 * id; };
    const auto move = [&](unsigned id, int col, int row) {
        screen.step_unit(id, m.u32(thing(id) + 4, 0), col, row);
    };
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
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
    unsigned step = 0;
    for (const auto& f : samples) {
        ++step;
        if (step == 3) {
            m.w8(thing(253) + 24, 9, 0);
            m.w8(thing(263) + 24, 10, 0);
            move(253, 8, 176);
            move(263, 3, 176);
        }
        if (step == 4) move(253, 8, 175);
        if (step == 5) move(263, 3, 177);
        MainMenu::UnitTrace trace;
        trace.checkpoint = 0;
        auto* previous = screen.unit_trace;
        screen.unit_trace = &trace;
        if (!result.unported) result = screen.idle(80 * step);
        screen.unit_trace = previous;
        const auto label = "Level 64 contact timer " + std::to_string(step);
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        unsigned sounds = 0, actor = 0;
        for (const auto& request : trace.sounds) {
            if (request[2] != 0x800201f0) continue;
            actor = request[0];
            ++sounds;
        }
        bytes.clear();
        append(0x542530, 4); append(0x4b274c, 6); append(0x4b264c, 1);
        append(0x5440f8 + 60, 98); append(0x5440f8 + 169, 8);
        append(0x5440f8 + 233, 6); append(0x5425b8, 0x1a5e);
        constexpr unsigned ids[][2] = {{75,48},{77,50},{253,16},{263,54}};
        for (const auto& [id, slot] : ids) {
            const unsigned t = thing(id), u = 0x4ea7a0 + 120 * slot;
            append(t, 41); append(t + 59, 12); append(u, 4); append(u + 12, 108);
        }
        suite.report(label + " sound", sounds == (f.actor != 0) && actor == f.actor);
        suite.report(label + " ownership, actors and events", crc32(bytes) == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " maps", hash(kPassMaps, kPassMapsSize) == f.pass &&
                     hash(0x4f1f28, 0x12000) == f.cells);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
    }
}
