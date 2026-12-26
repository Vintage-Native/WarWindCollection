// checks/ww1/check-ai-upgrades.py. The original calls at 0x499923 through
// 0x499b8c pass EAX player and EDX mask while SI holds the worker.
struct UpgradeSample {
    unsigned step, calls, state, seed, pass, cells, pixels;
};
#include "ai_upgrade_refs.inc"

void ai_upgrade_check(Suite& suite, MainMenu& screen) {
    constexpr unsigned q = 0x5440f8 + 257, a = 0x587b0a + 2 * 0x7628;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
    screen.apply_game_settings();
    unsigned timer = 0;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    const auto word = [&](unsigned value) {
        for (unsigned i = 0; i < 32; i += 8) bytes.push_back(static_cast<std::uint8_t>(value >> i));
    };
    for (const auto& f : upgrade_samples) {
        MainMenu::AiTrace trace;
        auto* previous = screen.ai_trace;
        while (!result.unported && timer < f.step) {
            if (timer + 1 == f.step) screen.ai_trace = &trace;
            result = screen.idle(80 * ++timer);
        }
        screen.ai_trace = previous;
        const auto label = "Level 55 training timer " + std::to_string(f.step);
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << " at " << timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        for (const auto& call : trace.training_checks)
            for (auto value : call) word(value);
        const auto calls = crc32(bytes);
        bytes.clear();
        append(0x542530,4); append(a,8); append(0x588070+2*0x7628,4);
        append(q+42,1); append(q+44,8); append(q+60,6); append(q+96,4);
        append(q+144,8); append(q+169,2);
        for (unsigned id : {8,9,11}) {
            const auto t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * id;
            append(t,41); append(t+65,4); append(u,4); append(u+12,30); append(u+84,5); append(u+97,9);
        }
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto pass = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        suite.report(label + " choices", calls == f.calls);
        suite.report(label + " assignments", state == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " maps", pass == f.pass && cells == f.cells);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        if (calls != f.calls || state != f.state)
            suite.out << "  calls " << std::hex << calls << '/' << f.calls << " state " << state << '/' << f.state
                      << std::dec << '\n';
    }
    // The fixture ends after these calls. Restore the list head for each
    // variant before testing what happens with no house in the list.
    constexpr unsigned masks[] = {0,1,2,3,4,8,16,32};
    constexpr unsigned flags[] = {0,1,2,4,8,16,32,64,128,255};
    const auto head = m.u16(q + 169, 0);
    for (unsigned side = 0; side < 4; ++side) {
        for (unsigned i = 0; i < std::size(masks); ++i) {
            const auto label = "Upgrade test side " + std::to_string(side) + " mask " + std::to_string(masks[i]);
            bytes.clear();
            const auto test = [&](unsigned count3, unsigned count4, unsigned count97, unsigned tech, unsigned list) {
                m.w8(q+42, side, 0); m.w8(q+63, count3, 0); m.w8(q+64, count4, 0);
                m.w8(q+97, count97, 0); m.w8(q+145, tech, 0); m.w16(q+169, list, 0);
                m.w32(a, 0x55020001, 0); m.w32(a+4, 0xaa010001, 0);
                word(screen.ai_training_available(2, masks[i]));
                append(a,8);
            };
            try {
                for (auto tech : flags) test(1,0,0,tech,head);
                test(0,1,1,255,head);
                test(1,1,0,0,head);
                test(1,0,1,0,head);
                test(1,1,1,255,head);
                test(1,1,1,255,0);
            } catch (const Unmapped& stop) {
                suite.out << label << " stop " << std::hex << stop.address << std::dec << '\n';
                suite.report(label, false);
                return;
            }
            suite.report(label, crc32(bytes) == upgrade_controls[side][i]);
        }
    }
}
