// Isolate the two rating routines so each threshold and slot is tested
// independently of which equipment a campaign gives the selected unit.
void panel_rating_test(Suite& suite) {
    struct Case {
        unsigned kind, melee, ranged, armor, flags, effect, first, second;
        unsigned expected_melee, expected_ranged, expected_armor;
    };
    constexpr Case cases[]{
#include "panel_rating_refs.inc"
    };
    constexpr unsigned t = 0x5044a0 + 124, u = 0x4ea7a0 + 120;
    std::array<std::uint8_t, 3 * 124> things{};
    std::array<std::uint8_t, 120> unit{};
    std::array<std::uint8_t, 32> unit_type{};
    std::array<std::uint8_t, 28> car_type{};
    Memory m;
    m.map(t, std::span<std::uint8_t>(things));
    m.map(u, std::span<std::uint8_t>(unit));
    m.map(0x4b3c38, std::span<std::uint8_t>(unit_type));
    m.map(0x4b4804, std::span<std::uint8_t>(car_type));
    m.w16(t + 2, 1, 0);
    m.w16(u + 22, 2, 0);
    m.w16(u + 24, 3, 0);
    unsigned index = 0;
    for (const auto& test : cases) {
        const unsigned base = test.kind == 2 ? 0x4b3c38 + 4 : 0x4b4804 + 17;
        m.w8(t + 1, test.kind, 0);
        m.w32(base, test.melee, 0);
        m.w32(base + 3, test.ranged, 0);
        m.w8(test.kind == 2 ? u + 27 : 0x4b481f, test.armor, 0);
        m.w8(u + 35, test.flags, 0);
        m.w8(t + 27, test.effect, 0);
        m.w8(t + 124, test.first, 0);
        m.w8(t + 248, test.second, 0);
        const auto melee = panel_damage_rating(m, 1, false);
        const auto ranged = panel_damage_rating(m, 1, true);
        const auto armor = panel_armor_rating(m, 1);
        suite.report("portrait ratings " + std::to_string(index++),
                     melee == test.expected_melee && ranged == test.expected_ranged && armor == test.expected_armor);
    }
}

// checks/ww1/check-portrait-camera.py. Sample each key or mouse action
// and two timers to compare the rebuilt terrain and its presentation.
struct PortraitRun {
    struct Click { unsigned x, y; bool right, hold; unsigned key = 0; } clicks[6];
    struct Sample { unsigned state, rng, terrain, front, back; } samples[25];
};
constexpr PortraitRun portrait_runs[]{
#include "portrait_camera_refs.inc"
};

void portrait_camera_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& run = portrait_runs[variant];
    const auto label = "level 1 portrait " + std::to_string(variant) + " step ";
    constexpr unsigned fields[][2]{
        {0x4b3404, 2}, {0x544192, 2}, {0x5440e2, 4}, {0x4b2640, 2}, {0x4b274c, 2},
        {0x4b60ee, 2}, {0x4b342c, 1}, {0x4b33c4, 12}, {0x4b272a, 4}, {0x4b264c, 1},
        {0x4b2748, 4}, {0x4b2658, 1}, {0x4c2db0, 16}, {0x4b33f8, 4}, {0x556980, 4}, {0x4b2672, 1}
    };
    constexpr unsigned units[]{1, 23, 24, 25, 26, 28};
    auto& m = screen.memory;
    const bool prepare = variant == 2 || variant == 3 || variant == 13;
    const bool vehicle = variant >= 9 && variant <= 11;
    const auto moving = [&](bool active) {
        m.w8(0x5044a0 + 124 + 16, active ? 0x82 : 0x80, 0);
        m.w8(0x5044a0 + 248 + 24, active ? 4 : 1, 0);
        constexpr unsigned actions[]{1, 1, 0, 114, 1, 0};
        for (unsigned i = 0; i < std::size(units); ++i)
            m.w8(0x4ea7a0 + 120 * units[i] + 21, active ? actions[i] : 0, 0);
    };
    unsigned step = 0, timer = 0;
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto snapshot = [&] {
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, n] : fields)
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        for (auto u : units) bytes.push_back(m.u8(0x4ea7a0 + 120 * u + 21, 0));
        const auto& ref = run.samples[step];
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto terrain = crc32(screen.terrain().pixels);
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = state == ref.state && rng == ref.rng && terrain == ref.terrain &&
                        front == ref.front && back == ref.back;
        suite.report(label + std::to_string(step++), ok);
        if (!ok) suite.out << "  state " << std::hex << state << "/" << ref.state << " rng "
                           << rng << "/" << ref.rng << " terrain " << terrain << "/" << ref.terrain
                           << " pages " << front << "/" << ref.front << " " << back << "/"
                           << ref.back << std::dec << '\n';
    };
    const auto tick = [&] { check(screen.idle(80 * ++timer)); };
    const auto wait = [](unsigned) {};
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(300 | (240 << 16)));
        tick();
        tick();
        snapshot();
        if (prepare) m.w16(0x4b3404, 2047, 0);
        if (vehicle) screen.place_vehicle_command(variant - 9, 55 * 192 + 28);
        const auto frames = [&] {
            tick();
            snapshot();
            tick();
            snapshot();
        };
        for (unsigned i = 0; i < std::size(run.clicks); ++i) {
            if (vehicle && i == 2)
                for (int j = 0; j < 22; ++j) tick();
            const auto& [x, y, right, hold, key] = run.clicks[i];
            if (key) {
                snapshot();
                if (prepare) moving(true);
                check(screen.input(0x100, key, wait));
                snapshot();
                if (prepare) moving(false);
                frames();
                continue;
            }
            const unsigned point = x | (y << 16);
            check(screen.pointer(point));
            check(screen.input(right ? 0x204 : 0x201, point, wait));
            snapshot();
            if (hold) frames();
            if (prepare) moving(true);
            check(screen.input(right ? 0x205 : 0x202, point, wait));
            snapshot();
            if (prepare) moving(false);
            if (!hold) frames();
        }
    } catch (const Unmapped& stop) {
        suite.report(label + std::to_string(step), false);
        suite.out << "  stopped at " << std::hex << stop.address << std::dec << '\n';
    }
}
