// checks/ww1/check-escape-pause.py. Compare the key before the next timer
// consumes the request, then follow either the pause menu or gameplay.
struct EscapeCase {
    unsigned actor;
    struct Sample { unsigned state, rng, front, back; };
    std::array<Sample, 5> samples;
};
constexpr EscapeCase escape_cases[]{
#include "escape_pause_refs.inc"
};

void escape_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = escape_cases[variant];
    auto& m = screen.memory;
    const auto wait = [](unsigned) {};
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned now = 0;
    const auto tick = [&] { if (!result.unported) result = screen.idle(now += 80); };
    const auto input = [&](unsigned msg, unsigned arg) {
        if (!result.unported) result = screen.input(msg, arg, wait);
    };
    tick();
    tick();
    if (variant && !result.unported) {
        constexpr unsigned point = 226 | (274 << 16);
        result = screen.pointer(point);
        input(variant == 2 ? 0x204 : 0x201, point);
        input(variant == 2 ? 0x205 : 0x202, point);
        if (variant == 3) input(0x100, 'M');
    }
    tick();
    constexpr unsigned fields[][2]{
        {0x4b25a4,4},{0x4b60ee,2},{0x4b265e,1},{0x544192,2},{0x4b2640,2},
        {0x4b274c,2},{0x4b6168,2},{0x4b60ec,2},{0x4b60f0,2},{0x4b264c,1},
        {0x4b6e84,8},{0x542530,4},{0x4b33ac,4},{0x4b3404,2},{0x4b33c4,12}
    };
    const auto label = "level 1 Escape " + std::to_string(variant);
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (step == 1) {
            MainMenu::UnitTrace trace{};
            screen.unit_trace = &trace;
            input(0x100, 27);
            screen.unit_trace = nullptr;
            suite.report(label + " actor", !result.unported && result.value == 1 && trace.pause_actor == test.actor);
        } else if (step > 1) tick();
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, length] : fields)
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(address + i, 0));
        const auto& ref = test.samples[step];
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && state == ref.state && rng == ref.rng &&
                        front == ref.front && back == ref.back;
        suite.report(label + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/"
                           << ref.state << " rng " << rng << "/" << ref.rng << " pages " << front << "/"
                           << ref.front << " " << back << "/" << ref.back << std::dec << '\n';
    }
}
