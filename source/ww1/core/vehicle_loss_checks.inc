// checks/ww1/check-vehicle-loss.py. The installed Level 19 vehicle has
// 150 HP. Compare the hit first, then cleanup and two result ticks.
constexpr unsigned vehicle_loss_damage[]{149, 150, 1000, 150, 150, 150};

void vehicle_loss(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr struct { unsigned variant, step, state, rng, pixels, palette; } refs[]{
#include "vehicle_loss_refs.inc"
    };
    static_assert(std::size(refs) == std::size(vehicle_loss_damage) * 5);
    constexpr unsigned t = 0x5044a0 + 124 * 41;
    constexpr unsigned fields[][2]{
        {0x4b274e,6}, {0x4b26ca,2}, {0x542530,4}, {t,41}, {t+55,24}, {0x4e9828,40},
        {0x4b274c,2}, {0x4b2640,2}, {0x4b342c,4}, {0x5440e2,4}, {0x4b66e8,8},
        {0x4b3ae4,4}, {0x4b60ee,2}, {0x4c2d57,1}, {0x5440dd,1}
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned now = 0;
    for (unsigned step = 0; step < 5; ++step) {
        const auto& ref = refs[5 * variant + step];
        if (!result.unported && step == 1) {
            if (variant == 3) m.w32(0x4b66e8, 5, 0);
            if (variant == 4) m.w8(t, 3, 0);
            if (variant == 5) m.w8(0x4b342c, 2, 0);
            try {
                screen.apply_hit(1, 41, -int(vehicle_loss_damage[variant]));
            } catch (Unmapped stop) {
                result.unported = stop.address;
            }
            if (variant == 5) m.w8(0x4b342c, 1, 0);
        } else if (!result.unported) result = screen.idle(now += 80);
        std::vector<std::uint8_t> bytes;
        for (auto [at, length] : fields)
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto pixels = crc32(screen.front().pixels), palette = crc32(screen.palette().entries());
        const bool ok = !result.unported && variant == ref.variant && step == ref.step && state == ref.state &&
                        rng == ref.rng && pixels == ref.pixels && palette == ref.palette;
        suite.report("Level 19 vehicle damage " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/" << ref.state
                           << " RNG " << rng << "/" << ref.rng << " pixels " << pixels << "/" << ref.pixels
                           << " palette " << palette << "/" << ref.palette << std::dec << '\n';
        if (result.unported) break;
    }
}
