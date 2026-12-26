// checks/ww1/check-vehicle-click.py --formation and --restricted. Two setup timers
// and two timers following selection. Step zero is the button release.
struct VehicleFormation {
    unsigned subtype, group, control, space, change;
    struct { unsigned state, paths, pixels, back, rng; } frames[33];
    unsigned x = 396, y = 192, restriction = ~0u;
};
constexpr VehicleFormation vehicle_formations[]{
#include "vehicle_formation_refs.inc"
#include "restricted_order_refs.inc"
};

Passage vehicle_formation_step(MainMenu& screen, const VehicleFormation& setup, unsigned step) {
    auto& m = screen.memory;
    if (step) return screen.idle((4 + step) * 80);
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(260 | (252 << 16));
    const auto gesture = [&](unsigned down, unsigned up, std::array<bool, 4> keys) {
        const auto sleep = [](unsigned) {};
        if (!result.unported) result = screen.pointer(down);
        if (!result.unported) result = screen.input(0x201, down, sleep, keys);
        if (!result.unported && up != down) result = screen.pointer(up);
        if (!result.unported) result = screen.input(0x202, up, sleep, keys);
    };
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    if (!result.unported) screen.place_vehicle_command(setup.subtype, 55 * 192 + 28);
    constexpr unsigned leader = 276 | (264 << 16);
    if (setup.group) gesture(254 | (231 << 16), 370 | (342 << 16), {});
    else gesture(leader, leader, {});
    if (!result.unported) result = screen.idle(240);
    if (!result.unported) result = screen.idle(320);
    if (setup.change == 1) m.w8(0x4e9828 + 21, 0, 0);
    if (setup.change == 2) m.w8(0x5044b0 + 124 * 671, 2, 0);
    if (setup.restriction != ~0u) {
        const auto t = 0x5044a0 + 124 * (setup.group ? 4 : 1);
        const auto u = 0x4ea7a0 + 120 * (setup.group ? 25 : 1);
        m.w8(t + 18, m.u8(t + 18, 0) | (setup.restriction == 32 ? 48 : 16), 0);
        m.w8(u + 37, m.u8(u + 37, 0) | 128, 0);
        if (setup.restriction == 2 || setup.restriction == 3) m.w8(u + 21, setup.restriction, 0);
    }
    const auto point = setup.x | (setup.y << 16);
    gesture(point, point, {setup.control != 0, false, false, setup.space != 0});
    return result;
}

unsigned vehicle_formation_paths(const Memory& m) {
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
    };
    append(kPassMaps, kPassMapsSize);
    append(0x4f1f28, 0x12000);
    append(0x4b3ae4, 4);
    for (unsigned slot : {1, 24, 25, 28}) {
        for (unsigned offset : {4, 8}) {
            const auto node = m.u32(0x4ea7a0 + 120 * slot + offset, 0);
            if (node) append(node, 4);
            else bytes.insert(bytes.end(), 4, 0);
        }
    }
    return crc32(bytes);
}

void vehicle_formation(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& sample = vehicle_formations[variant];
    for (unsigned step = 0; step < std::size(sample.frames); ++step) {
        const auto name = sample.restriction == ~0u ? "Level 1 vehicle formation " : "Level 1 local order ";
        const auto label = name + std::to_string(variant) + " step " + std::to_string(step);
        const auto result = vehicle_formation_step(screen, sample, step);
        if (result.unported) {
            suite.out << label << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " command", false);
            return;
        }
        const auto& ref = sample.frames[step];
        suite.report(label + " selection, orders and seats", vehicle_click_state(screen.memory, true) == ref.state);
        suite.report(label + " routes, maps and RNG", vehicle_formation_paths(screen.memory) == ref.paths &&
                     screen.rng.state() == ref.rng);
        suite.report(label + " front and back pages", crc32(screen.front().pixels) == ref.pixels &&
                     crc32(screen.back().pixels) == ref.back);
    }
}
