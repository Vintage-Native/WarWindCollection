// check-result-effects.py. Enter the result with several channels still occupied.
struct ResultEffect {
    unsigned campaign, loss, mask, pending;
    unsigned handler, mode, previous, mission, record, flags;
    std::string_view path;
    struct {
        unsigned state, pixels, palette;
        std::vector<PreviewCall> calls;
    } frames[5];
};
const ResultEffect result_effects[] = {
#include "result_effects_refs.inc"
};

void result_effect(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = result_effects[index];
    const auto label = "result effects " + std::to_string(index);
    auto& m = screen.memory;
    auto* previous = screen.effects;
    PreviewDevice device(m);
    screen.effects = &device;
    m.w32(0x4c2c1c, 0, 0);
    m.w8(0x5e1d02, test.pending, 0);
    unsigned allocated = 0;
    for (unsigned i = 0; i <= 10; ++i) {
        if (!(test.mask & (1u << i))) continue;
        const auto slot = 0x4c2960 + i * 12;
        m.w32(slot, 0x80020056 + i, 0);
        m.w32(slot + 4, 0x388d00 + i * 8, 0);
        m.w32(slot + 8, 100 + i, 0);
        allocated += 100 + i;
    }
    m.w32(0x4c29e4, allocated, 0);
    const auto observe = [&](unsigned step) {
        const auto& ref = test.frames[step];
        const auto name = label + " stage " + std::to_string(step);
        std::vector<std::uint8_t> bytes;
        for (auto [at, count] : {std::pair{0x4c2960,136}, {0x4c2c1c,4}, {0x4b26ca,2}, {0x4b274e,6},
                                  {0x4c29ec,4}, {0x4b2744,4}, {0x5e1d02,1}})
            for (int j = 0; j < count; ++j) bytes.push_back(m.u8(at + j, 0));
        suite.report(name + " stops", device.calls == ref.calls);
        suite.report(name + " channels, outcome and clock", crc32(bytes) == ref.state);
        device.calls.clear();
        if (step == 1 || step >= 3) {
            const auto pixels = crc32(screen.front().pixels), palette = crc32(screen.palette().entries());
            const bool ok = pixels == ref.pixels && palette == ref.palette;
            suite.report(name + " pixels and palette", ok);
            if (!ok) suite.out << "  pixels " << std::hex << pixels << "/" << ref.pixels
                               << " palette " << palette << "/" << ref.palette << std::dec << '\n';
        }
    };
    if (test.loss) {
        m.w32(0x4b2744, 0, 0);
        m.w32(0x4ba4b4, 1, 0);
        m.w16(0x544192, 0, 0);
        m.w32(0x542530, 159, 0);
        for (unsigned step = 0; step < 2; ++step) {
            const auto result = screen.idle((step + 1) * 80);
            if (result.unported) {
                suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
                suite.report(label + " timer", false);
                screen.effects = previous;
                return;
            }
            observe(step);
        }
    } else {
        campaign_result_test(suite, screen, test.campaign, observe);
    }
    unsigned reads = 0, writes = 0, record = 0, clips = 0, pauses = 0;
    screen.read_victories = [&] { ++reads; return 0xa5200020u; };
    screen.write_victories = [&](unsigned value) { ++writes; record = value; };
    constexpr unsigned point = 280 | (240 << 16);
    const auto sleep = [](unsigned) {};
    auto result = screen.pointer(point);
    if (!result.unported) result = screen.input(0x100, 13, sleep);
    if (!result.unported) result = screen.input(0x201, point, sleep);
    suite.report(label + " guard", !result.unported && !reads && !writes && !screen.movie_pending() &&
                 m.u16(0x4b26ca, 0) == 1 && device.calls.empty());
    if (!result.unported) result = screen.input(0x202, point, sleep);
    bool ok = !result.unported && screen.movie_pending() && device.calls.empty();
    if (ok) result = screen.play_mission_movie([&](std::string_view path, unsigned flags) {
        ++clips;
        ok &= path == test.path && flags == test.flags && pauses == 1;
        return MainMenu::MovieResult::finished;
    }, [&](unsigned delay) {
        if (!pauses) ok &= device.calls == test.frames[2].calls;
        ok &= delay == 20;
        ++pauses;
    });
    suite.report(label + " record and movie", ok && !result.unported && reads == 1 && writes == 1 &&
                 record == test.record && clips == 1 && pauses == 2);
    observe(2);
    if (!result.unported) result = screen.idle(m.u32(0x4c29ec, 0) + 160);
    suite.report(label + " destination", !result.unported && m.u32(0x4b25a4, 0) == test.handler &&
                 m.u32(0x4b6e84, 0) == test.mode && m.u32(0x4b6e88, 0) == test.previous &&
                 m.u32(0x4b66e8, 0) == test.mission);
    if (result.unported) suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
    observe(3);
    if (!result.unported) result = screen.idle(m.u32(0x4c29ec, 0) + 62);
    if (result.unported) suite.report(label + " second timer", false);
    observe(4);
    screen.effects = previous;
    screen.read_victories = {};
    screen.write_victories = {};
}
