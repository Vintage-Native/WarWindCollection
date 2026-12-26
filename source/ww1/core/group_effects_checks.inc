// checks/ww1/check-vehicle-click.py --effects. Drag, two timers, click and 32 timers.
struct GroupEffect {
    unsigned subtype, control, space, x, y, flags;
    struct {
        unsigned state, audio, maps, front, back, rng, pcm;
        std::vector<PreviewCall> calls;
    } frames[36];
};
const GroupEffect group_effects[] = {
#include "group_effects_refs.inc"
};

void group_effect(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = group_effects[index];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(260 | (252 << 16));
    for (unsigned now : {80, 160})
        if (!result.unported) result = screen.idle(now);
    PreviewDevice device(m);
    device.active_flags = test.flags;
    device.collect_all = true;
    auto* previous = screen.effects;
    screen.effects = &device;
    m.w32(0x4b2600, 0x388b00, 0);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 32, 0);
    if (!result.unported) screen.place_vehicle_command(test.subtype, 55 * 192 + 28);
    const auto gesture = [&](unsigned from, unsigned to, std::array<bool, 4> keys) {
        const auto sleep = [](unsigned) {};
        if (!result.unported) result = screen.pointer(from);
        if (!result.unported) result = screen.input(0x201, from, sleep, keys);
        if (!result.unported && from != to) result = screen.pointer(to);
        if (!result.unported) result = screen.input(0x202, to, sleep, keys);
    };
    const auto checksum = [&](std::initializer_list<std::pair<unsigned, unsigned>> ranges) {
        std::vector<std::uint8_t> bytes;
        for (auto [address, length] : ranges)
            for (unsigned j = 0; j < length; ++j) bytes.push_back(m.u8(address + j, 0));
        return crc32(bytes);
    };
    unsigned now = 160;
    for (unsigned step = 0; step < std::size(test.frames); ++step) {
        const auto label = "Level 1 group effects " + std::to_string(index) + " step " + std::to_string(step);
        device.calls.clear();
        device.samples.clear();
        if (step == 0) {
            gesture(254 | (231 << 16), 370 | (342 << 16), {});
        } else if (step == 3) {
            const auto point = test.x | (test.y << 16);
            gesture(point, point, {test.control != 0, false, false, test.space != 0});
        } else if (!result.unported) {
            now += 80;
            result = screen.idle(now);
        }
        if (result.unported) {
            suite.out << label << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " input", false);
            break;
        }
        const auto& ref = test.frames[step];
        const auto audio = checksum({{0x4c2960, 136}, {0x4c2c1c, 4}, {0x4b2704, 4}, {0x4b274c, 2}});
        const auto maps = checksum({{kPassMaps, kPassMapsSize}, {0x4f1f28, 0x12000}, {0x4b3ae4, 4}});
        suite.report(label + " calls and PCM", device.calls == ref.calls && crc32(device.samples) == ref.pcm);
        suite.report(label + " channels and RNG", audio == ref.audio && screen.rng.state() == ref.rng);
        suite.report(label + " orders and maps", vehicle_click_state(m, true) == ref.state && maps == ref.maps);
        suite.report(label + " front and back pages", crc32(screen.front().pixels) == ref.front &&
                     crc32(screen.back().pixels) == ref.back);
    }
    screen.effects = previous;
}
