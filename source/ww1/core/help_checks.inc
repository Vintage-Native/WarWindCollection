// checks/ww1/check-ingame-help.py. Each run starts after the same three
// Level 1 timers. Message 0xffff represents a complete Next click.
struct HelpSample {
    unsigned message, argument, topic, state, rng, front, back;
};
constexpr HelpSample help_samples[]{
#include "help_refs.inc"
};
constexpr unsigned help_runs = 2;

void help_volume_test(Suite& suite, MainMenu& screen, VolumeDevice& device) {
    auto& m = screen.memory;
    device.memory = &m;
    constexpr unsigned worker = 226 | (274 << 16), exit = 231 | (400 << 16);
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    for (unsigned now = 80; now <= 240 && !result.unported; now += 80) result = screen.idle(now);
    const auto input = [&](unsigned msg, unsigned arg) {
        if (!result.unported) result = screen.input(msg, arg, [](unsigned) {});
    };
    const auto check = [&](unsigned step, unsigned handler, int code, unsigned pixels,
                           const std::vector<VolumeCall>& calls) {
        suite.report("Level 1 help volume " + std::to_string(step),
                     !result.unported && m.u32(0x4b25a4, 0) == handler && device.calls == calls &&
                     static_cast<int>(m.u32(0x4c2c1c, 0)) == code && m.u16(0x4b6168, 0) == 1 &&
                     m.u16(0x4b60ee, 0) == 2 && crc32(screen.front().pixels) == pixels);
        device.calls.clear();
    };
    if (!result.unported) result = screen.pointer(worker);
    input(0x204, worker);
    input(0x205, worker);
    check(0, 0x41fd58, 0, 0x341ba737, {});
    input(0x100, 0x70);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 31, 0);
    for (unsigned slot = 0; slot <= 10; ++slot)
        m.w32(0x4c2964 + 12 * slot, (0x423u & (1u << slot)) ? 0x388c00 + 8 * slot : 0, 0);
    if (!result.unported) result = screen.idle(320);
    check(1, 0x47f240, -10, 0xa257741f,
          {{0x388c08, -10000, 0}, {0x388c28, -10000, -1}, {0x388c50, -10000, -5}});
    if (!result.unported) result = screen.pointer(exit);
    input(0x201, exit);
    input(0x202, exit);
    check(2, 0x41fd58, 0, 0x64080aca, {});
}

void help_test(Suite& suite, MainMenu& screen, unsigned variant) {
    auto& m = screen.memory;
    const auto wait = [](unsigned) {};
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned now = 0;
    for (int n = 0; n < 3 && !result.unported; ++n) result = screen.idle(now += 80);
    constexpr unsigned fields[][2]{
        {0x4b25a4,4}, {0x4b2638,4}, {0x4b6e84,8}, {0x4b265e,2}, {0x4b264c,1},
        {0x4ba434,1}, {0x4ba44c,20}, {0x4b2744,4}, {0x4c29ec,4}, {0x542530,4},
        {0x4c2c14,4}, {0x556980,9}, {0x4c2c25,4}, {0x4b60ec,6}, {0x4b6168,2}
    };
    unsigned run = 0, step = 0;
    for (const auto& ref : help_samples) {
        if (!ref.message) ++run;
        if (run != variant + 1) continue;
        const auto arg = ref.argument;
        if (!result.unported) {
            switch (ref.message) {
            case 0: break;
            case 0x1401: result = screen.idle(now += arg); break;
            case 0x1c: result = screen.window_focus(arg != 0, now); break;
            case 0x200: result = screen.pointer(arg); break;
            case 0xffff:
                result = screen.pointer(arg);
                if (!result.unported) result = screen.input(0x201, arg, wait);
                if (!result.unported) result = screen.input(0x202, arg, wait);
                break;
            default: result = screen.input(ref.message, arg, wait); break;
            }
        }
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned at, unsigned length) {
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
        };
        for (const auto& [at, n] : fields) append(at, n);
        unsigned topic = 0;
        if (!result.unported && m.u32(0x4b25a4, 0) == 0x47f240) {
            const auto node = m.u32(0x4ba440, 0);
            topic = m.u32(node, 0);
            append(node, 12);
            if (const auto previous = m.u32(node + 24, 0)) append(previous, 4);
            else bytes.resize(bytes.size() + 4);
            for (auto link = m.u32(node + 12, 0); link; link = m.u32(link + 93, 0)) append(link, 93);
        }
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && topic == ref.topic && state == ref.state && rng == ref.rng &&
                        front == ref.front && back == ref.back;
        suite.report("level 1 help " + std::to_string(variant) + " step " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " topic " << topic << "/" << ref.topic
                           << " state " << state << "/" << ref.state << " rng " << rng << "/" << ref.rng
                           << " pages " << front << "/" << ref.front << " " << back << "/" << ref.back
                           << std::dec << '\n';
        if (result.unported) break;
    }
}
