struct MovementFrame {
    unsigned status, visits, order, cell, rng, state, hit, pixels;
};

void check_movement_frame(Suite& suite, MainMenu& screen, const std::string& tick, const MovementFrame& ref) {
    const auto& m = screen.memory;
    constexpr unsigned u = 0x4ea7a0 + 120, other = 0x4ea7a0 + 120 * 23;
    suite.report(tick + " route", m.u8(0x6124a0, 0) == ref.status && m.u32(0x612490, 0) == ref.visits &&
                 m.u32(u + 97, 0) == ref.order && m.u32(u + 101, 0) == ref.cell &&
                 screen.rng.state() == ref.rng);
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
    };
    append(0x4b3ae4, 4);
    append(kPassMaps, kPassMapsSize);
    append(0x4f1f28, 0x12000);
    for (unsigned unit : {u, other}) {
        append(0x5044a0 + 124 * (unit == u ? 1 : 2), 38);
        append(unit, 4);
        append(unit + 12, 108);
    }
    for (unsigned link : {u + 4, u + 8, other + 4, other + 8}) {
        if (const auto node = m.u32(link, 0)) append(node, 4);
        else bytes.insert(bytes.end(), 4, 0);
    }
    suite.report(tick + " units, waypoints and occupancy", crc32(bytes) == ref.state);
    bytes.clear();
    append(0x5425a8, 4);
    append(0x4b33ac, 12);
    append(0x4c2de8, 0x1400);
    suite.report(tick + " sprites, mouse targets and pixels", crc32(bytes) == ref.hit &&
                 crc32(screen.front().pixels) == ref.pixels);
}

// checks/ww1/check-detour-turns.py. The queued Level 1 command is followed
// by a change around the left or right turn before the first game timer.
constexpr struct {
    int side;
    unsigned variant;
    MovementFrame frames[8];
} detour_turns[]{
#include "turn_refs.inc"
};

Passage prepare_detour_turn(MainMenu& screen, int side, unsigned variant) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    std::vector<std::uint8_t> maps(kPassMapsSize);
    const auto tile = [&](int x, int y, unsigned word) {
        const auto cell = y * 192 + x;
        m.w16(0x4f1f28 + 2 * cell, word, 0);
        const auto address = 0x57cd90 + cell / 8;
        maps[address - kPassMaps] = m.u8(address, 0);
        const auto change = refresh_cell(m, maps, x, y);
        if (change.unported) throw Unmapped{change.unported};
        m.w8(address, maps[address - kPassMaps], 0);
    };
    tile(24, 56, 0xe000);
    tile(24, 55, 0xe000);
    screen.move_to_cell(1, 0, 24, 54);
    for (int y = 55; y <= 57; ++y) {
        for (int x = 23 + side; x <= 25 + side; ++x) {
            if (x == 24 + side && y == 56) continue;
            unsigned word = 0xe000;
            if (x == 24 && y == 57) word = variant ? 0xe001 : 0xf801;
            if (x == 24 && y == 56 && (variant == 2 || variant == 4)) word = 0xe009;
            if (x == 24 + 2 * side && y == 55 &&
                (variant == 3 || variant == 4 || variant == 6 || variant == 9)) word = 0xe009;
            tile(x, y, word);
        }
    }
    if (variant == 5 || variant == 6 || variant == 8 || variant == 9) {
        const int x = variant < 8 ? 24 + 2 * side : 24 - side;
        const int y = variant < 8 ? 57 : 55;
        tile(22, 58, 0xf800);
        m.w32(0x5044a4 + 2 * 124, x | (y << 16), 0);
        tile(x, y, 0xf802);
        screen.move_to_cell(2, 0, x + (variant < 8 ? side : -side), y);
        tile(x, y, 0xe002);
    }
    if (variant == 7) tile(24 - side, 55, 0xe009);
    return result;
}

void detour_turn(Suite& suite, MainMenu& screen, unsigned replay) {
    const auto& sample = detour_turns[replay];
    auto& m = screen.memory;
    const auto label = "Level 1 detour " + std::to_string(replay);
    auto result = prepare_detour_turn(screen, sample.side, sample.variant);
    const auto head = m.u32(0x5e1dc0, 0);
    suite.report(label + " queued", !result.unported && head && m.u16(head, 0) == 1);
    for (unsigned i = 0; i < std::size(sample.frames); ++i) {
        const auto& ref = sample.frames[i];
        const auto tick = label + " timer " + std::to_string(i + 1);
        if (!result.unported) result = screen.idle(80 * (i + 1));
        if (result.unported) {
            suite.out << tick << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(tick + " route", false);
            return;
        }
        check_movement_frame(suite, screen, tick, ref);
    }
}
