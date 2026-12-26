// checks/ww1/check-unit-stationary.py. Two opening timers, then ten
// comparisons with thing 4 at (27,58) and the specified facing.
struct StationaryCase {
    unsigned state, direction, event;
    struct {
        unsigned records, rng, pixels, phase, flags, action, unit_flags, cell;
    } frames[10];
};
constexpr StationaryCase stationary_cases[]{
#include "unit_stationary_refs.inc"
};

Passage stationary_step(MainMenu& screen, const StationaryCase& test, unsigned step) {
    auto& m = screen.memory;
    if (!step) {
        m.w32(0x4b2744, 0, 0);
        auto result = screen.pointer(156 | (132 << 16));
        if (!result.unported) result = screen.idle(80);
        if (!result.unported) result = screen.idle(160);
        if (result.unported) return result;
        constexpr unsigned t = 0x5044a0 + 124 * 4, u = 0x4ea7a0 + 120 * 25;
        m.w8(u + 21, test.state, 0);
        m.w8(u + 20, test.direction, 0);
        m.w8(u + 36, m.u8(u + 36, 0) | 16, 0);
        if (test.event == 1) m.w8(t + 20, m.u8(t + 20, 0) | 16, 0);
        if (test.event > 1) {
            result = add_event(m, 4, test.event, 4, [](int, std::uint32_t) { return false; });
            if (result.unported) return result;
        }
    }
    return screen.idle(80 * (step + 3));
}

unsigned stationary_records(const Memory& m) {
    constexpr unsigned t = 0x5044a0 + 124 * 4, u = 0x4ea7a0 + 120 * 25;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    append(t, 40);
    append(u, 4);
    append(u + 12, 108);
    append(0x4b3ae4, 4);
    append(0x5425b8, 9 * 32);
    append(kPassMaps, kPassMapsSize);
    append(0x4f1f28, 0x12000);
    return crc32(bytes);
}

void stationary_unit(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = stationary_cases[variant];
    constexpr unsigned t = 0x5044a0 + 124 * 4, u = 0x4ea7a0 + 120 * 25;
    constexpr int offsets[] = {-192, -191, 1, 193, 192, 191, -1, -193};
    const auto cell = 0x4f1f28 + 2 * (58 * 192 + 27 + offsets[test.direction]);
    const auto& m = screen.memory;
    for (unsigned i = 0; i < std::size(test.frames); ++i) {
        const auto label = "Level 1 stationary case " + std::to_string(variant) + " timer " + std::to_string(i + 3);
        const auto result = stationary_step(screen, test, i);
        if (result.unported) {
            suite.out << label << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(label, false);
            return;
        }
        const auto& ref = test.frames[i];
        suite.report(label + " animation, flags and facing cell",
                     m.u8(t + 8, 0) == ref.phase && m.u8(t + 20, 0) == ref.flags &&
                     m.u8(u + 21, 0) == ref.action && m.u8(u + 36, 0) == ref.unit_flags &&
                     m.u16(cell, 0) == ref.cell);
        suite.report(label + " events, records and maps", stationary_records(m) == ref.records &&
                     screen.rng.state() == ref.rng);
        suite.report(label + " pixels", crc32(screen.front().pixels) == ref.pixels);
    }
}
