// checks/ww1/check-activity-panels.py. The inn in run 1 fills through the
// original 785 timers. Runs 3–6 prepare events for list and bar coverage.
constexpr unsigned activity_panel_cases = 9;

void activity_events(Memory& m, unsigned count) {
    m.w32(0x4b3ae4, count + 3, 0);
    for (unsigned k = 0; k < count; ++k) {
        const auto n = 1600 + k, slot = 180 + k;
        const auto t = 0x5044a0 + 124 * n, u = 0x4ea7a0 + 120 * slot;
        const auto entry = 0x5425b8 + 9 * (4 + k);
        const auto kind = k == 0 ? 15 : k == 2 || k == 3 ? 5 : 11 + k % 4;
        m.w32(t, 0x20c + (slot << 16), 0);
        m.w8(t + 24, k == 1 ? 4 : 1, 0);
        m.w32(t + 4, 28 | (55 << 16), 0);
        m.w8(u + 21, kind == 5 ? 11 : 21 + k % 8, 0);
        m.w32(u + 43, k % 2 ? 0x616441 : 0, 0);
        m.w16(entry, n + (k % 2 ? 2048 : 0), 0);
        m.w16(entry + 3, 480 - 13 * (k > 2 ? k - 2 : 0), 0);
        m.w16(entry + 5, 480, 0);
        m.w8(entry + 7, kind, 0);
    }
}

void activity_inn_rows(Memory& m) {
    m.w16(0x4b26d0, 1501, 0);
    for (unsigned k = 0; k < 35; ++k) {
        const auto t = 0x5044a0 + 124 * (1501 + k);
        m.w16(t, 0x200 + 12 + (k % 10), 0);
        m.w32(t + 4, (k == 0 ? 26 : 28) | (55 << 16), 0);
        m.w8(t + 24, k == 1 ? 4 : 1, 0);
        m.w8(t + 16, k == 2 ? 128 : 0, 0);
        m.w16(t + 77, k < 34 ? 1502 + k : 0, 0);
    }
}

void activity_panel_test(Suite& suite, MainMenu& screen, unsigned variant) {
    struct Sample { unsigned state, rng, front, back; };
    static constexpr Sample rows[]{
#include "activity_panel_refs.inc"
    };
    constexpr unsigned samples = 17;
    static_assert(std::size(rows) == samples * activity_panel_cases);
    constexpr unsigned fields[][2]{
        {0x4b2644, 4}, {0x4b66a0, 4}, {0x4b6560, 4}, {0x4b264c, 1},
        {0x4b33c4, 12}, {0x5568a0, 4}, {0x5440f0, 4}, {0x556980, 4},
        {0x4b3ae4, 4}, {0x4b26d0, 2}, {0x57f1f0, 48}, {0x4b33f8, 4},
        {0x4b271c, 12}, {0x4b2640, 2}, {0x4b274c, 2}, {0x4b60ee, 2},
        {0x4b6168, 2}, {0x57f220, 204 * 30}, {0x580a08, 4 * 30}
    };
    const auto label = "level 1 activity panel " + std::to_string(variant) + " step ";
    auto& m = screen.memory;
    unsigned step = 0, timer = 0;
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto snapshot = [&] {
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, n] : fields)
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        const auto& ref = rows[variant * samples + step];
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = state == ref.state && rng == ref.rng && front == ref.front && back == ref.back;
        suite.report(label + std::to_string(step++), ok);
        if (!ok) suite.out << "  state " << std::hex << state << "/" << ref.state << " rng "
                           << rng << "/" << ref.rng << " pages " << front << "/" << ref.front
                           << " " << back << "/" << ref.back << std::dec << '\n';
    };
    const auto inn = [&] {
        screen.place_foundation(1, 28, 55, 1);
        m.w16(0x503f28 + 7 * 5 + 2, 1000, 0);
    };
    const auto tick = [&] { check(screen.idle(80 * ++timer)); };
    const auto frame = [&] { tick(); snapshot(); };
    const auto input = [&](unsigned event, unsigned argument) {
        check(screen.input(event, argument, [](unsigned) {}));
        snapshot();
    };
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(300 | (240 << 16)));
        if (variant == 1) inn();
        while (timer < (variant == 1 ? 785u : 2u)) tick();
        snapshot();
        if (variant >= 3 && variant <= 6) activity_events(m, variant == 4 ? 34 : 10);
        if (variant == 5 || variant == 6) inn();
        const bool keyboard = variant == 2 || variant == 4 || variant == 6;
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned key = i ? 0xdd : 0xdb;
            const unsigned x = variant == 7 ? (i ? 626 : 531) : variant == 8 ? (i ? 588 : 569) : (i ? 605 : 550);
            const unsigned y = variant == 7 ? (i ? 275 : 237) : variant == 8 ? (i ? 237 : 275) : 256;
            const auto head = m.u16(0x4b26d0, 0);
            if (variant == 5 && i) activity_inn_rows(m);
            check(screen.pointer(x | (y << 16)));
            if (keyboard) input(0x100, key);
            else input(0x201, x | (y << 16));
            if (variant == 5 && i) m.w16(0x4b26d0, head, 0);
            frame();
            frame();
            for (auto row : {29, 451}) {
                check(screen.pointer(x | (row << 16)));
                frame();
            }
            if (keyboard) input(0x101, key);
            else input(0x202, x | (451 << 16));
            frame();
            frame();
        }
    } catch (const Unmapped& stop) {
        suite.report(label + std::to_string(step), false);
        suite.out << "  stopped at " << std::hex << stop.address << std::dec << '\n';
    }
}
