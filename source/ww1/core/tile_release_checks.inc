// Level 22, checks/ww1/check-tile-release.py. The obstacle is installed
// before the final preview (1), between press and release (2), or absent (0).
struct TileReleaseFrame { int step; unsigned state, pixels; };
struct TileRelease {
    char key;
    unsigned subtype, phase;
    bool marked;
    TileReleaseFrame frames[18];
};
constexpr TileRelease tile_releases[]{
#include "tile_release_refs.inc"
};

void tile_release_test(Suite& suite, MainMenu& screen, const TileRelease& test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    screen.apply_game_settings();
    constexpr unsigned worker = 0x5044a0 + 124 * 3, unit = 0x4ea7a0 + 120 * 2;
    constexpr unsigned first = 0x5044a0 + 124 * 87;
    constexpr unsigned cell = 0x4f1f28 + 2 * (91 + 192 * 133);
    constexpr unsigned builder = 228 | (300 << 16), target = 228 | (84 << 16);
    const auto sleep = [](unsigned){};
    auto result = screen.pointer(builder);
    const auto input = [&](unsigned msg, unsigned pos) {
        if (!result.unported) result = screen.input(msg, pos, sleep);
    };
    unsigned time = 0;
    const auto timer = [&] {
        if (!result.unported) result = screen.idle(80 * ++time);
    };
    const auto hover = [&](unsigned pos) {
        if (!result.unported) result = screen.pointer(pos);
        timer();
    };
    const auto obstacle = [&] {
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        place_test_tile(m, maps, test.subtype, 91, 133);
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    };
    timer();
    timer();
    input(0x201, builder);
    input(0x202, builder);
    if (test.key == 'P') m.w8(worker, 44, 0);
    for (char key : {'B', 'C'}) {
        input(0x100, key);
        timer();
    }
    input(0x100, test.key);
    hover(builder);
    hover(156 | (348 << 16));
    if (test.phase == 1) obstacle();
    hover(target);

    const std::string name = std::string("Level 22 tile ") + test.key + " obstacle " +
        std::to_string(test.subtype) + " phase " + std::to_string(test.phase);
    for (auto [step, expected, pixels] : test.frames) {
        if (step == -1) {
            input(0x201, target);
            if (test.phase == 2) obstacle();
            if (test.marked) {
                m.w8(worker + 16, m.u8(worker + 16, 0) | 4, 0);
                m.w8(worker + 18, m.u8(worker + 18, 0) | 16, 0);
                m.w8(unit + 37, m.u8(unit + 37, 0) | 128, 0);
            }
        } else if (!step) {
            input(0x202, target);
        } else if (step > 0) {
            while (!result.unported && time < 7 + unsigned(step)) timer();
        }
        std::vector<std::uint8_t> bytes;
        constexpr unsigned ranges[][2] = {
            {0x4b60ec,4}, {0x4b2748,4}, {0x544072,2}, {0x4b2640,2}, {0x544124,4},
            {worker+4,24}, {unit+20,22}, {unit+84,4}, {unit+97,8}, {cell,2},
            {first,28}, {first+124,28}, {0x4b3ae4,4}, {0x542530,4}
        };
        for (auto [address, count] : ranges)
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        const auto actual = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool match = !result.unported && actual == expected && frame == pixels;
        suite.report(name + " step " + std::to_string(step), match);
        if (!match)
            suite.out << "  stop " << std::hex << result.unported << " state " << actual << "/" << expected
                      << " pixels " << frame << "/" << pixels << std::dec << '\n';
        if (result.unported) break;
    }
}
