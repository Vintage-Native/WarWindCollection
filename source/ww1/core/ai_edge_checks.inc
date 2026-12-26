// checks/ww1/check-ai-edges.py records the register inputs at 0x491a3f,
// 0x491c97 and 0x49073e as well as the state after each sampled tick.
struct EdgeSample {
    unsigned step, calls, state, seed, pass, cells, pixels;
};
#include "ai_edge_refs.inc"

void ai_edge_check(Suite& suite, MainMenu& screen, unsigned level) {
    const std::span<const EdgeSample> samples = level == 72 ?
        std::span<const EdgeSample>(edge_samples_72) : std::span<const EdgeSample>(edge_samples_3);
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
        MainMenu::AiTrace trace;
        auto* previous = screen.ai_trace;
        while (!result.unported && timer < f.step) {
            if (timer + 1 == f.step) screen.ai_trace = &trace;
            result = screen.idle(80 * ++timer);
        }
        screen.ai_trace = previous;
        const auto label = "Level " + std::to_string(level) + " construction timer " + std::to_string(f.step);
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << " at " << timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        for (const auto& call : trace.construction_checks)
            for (auto value : call)
                for (unsigned i = 0; i < 32; i += 8) bytes.push_back(static_cast<std::uint8_t>(value >> i));
        const auto calls = crc32(bytes);
        bytes.clear();
        append(0x542530,4); append(0x4b3ae4,4); append(0x4b274e,6);
        for (unsigned k = 2; k <= 5; ++k) {
            const unsigned q = 0x5440f8 + (k-1)*257, a = 0x587b0a + 0x7628*k;
            append(a,8); append(q+42,1); append(q+44,12); append(q+60,6);
            append(q+85,40); append(q+144,8);
            for (unsigned task = 32; task <= 36; ++task) append(a+74+11*task,2);
        }
        if (level == 72) {
            for (unsigned id : {301,302}) {
                const unsigned t = 0x5044a0 + 124*id, u = 0x4ea7a0 + 120*(id-198);
                append(t,41); append(u,4); append(u+12,30); append(u+84,22);
            }
        }
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto pass = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        suite.report(label + " calls", calls == f.calls);
        suite.report(label + " state", state == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " maps", pass == f.pass && cells == f.cells);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        if (calls != f.calls || state != f.state)
            suite.out << "  calls " << std::hex << calls << '/' << f.calls << " state " << state << '/' << f.state
                      << std::dec << '\n';
    }
}
