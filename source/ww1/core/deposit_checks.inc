// checks/ww1/check-deposit.py. State 106 arrival at (27,58) after two timers.
struct DepositCase {
    unsigned total, value, direction, mode;
    struct { unsigned records, maps, rng, pixels; } frames[16];
};
constexpr DepositCase deposits[]{
#include "deposit_refs.inc"
};

Passage prepare_deposit(MainMenu& screen, const DepositCase& test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    if (result.unported) return result;
    constexpr unsigned things = 0x5044a0, t = things + 4 * 124, u = 0x4ea7a0 + 25 * 120;
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    result = new_thing(m, 5);
    if (result.unported || result.value != 671) return {0, 0x424264};
    m.w8(things + 124 * 671, 3, 0);
    m.w32(things + 124 * 671 + 4, 27 | (58 << 16), 0);
    m.w16(things + 124 * 671 + 25, test.total, 0);
    result = link(m, maps, 671, 27, 58);
    if (result.unported) return result;
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    for (unsigned i = 0; i < (test.mode == 1 ? 2u : 1u); ++i) {
        result = new_item(m, 3, 0, 0, i ? 37 : test.value);
        if (result.unported || result.value != (i ? 679u : 672u)) return {0, 0x426cfc};
        m.w16(u + 22 + 2 * i, result.value, 0);
        const auto at = things + 124 * result.value + 16;
        m.w8(at, m.u8(at, 0) | 32, 0);
    }
    m.w8(u + 21, 106, 0);
    m.w8(u + 20, test.direction, 0);
    m.w32(u + 84, 27 | (58 << 16), 0);
    m.w8(t + 9, 0, 0);
    m.w8(t + 16, m.u8(t + 16, 0) | (test.mode == 2 ? 3 : 2), 0);
    if (test.mode >= 3) {
        for (unsigned y = 57; y <= 59; ++y) for (unsigned x = 26; x <= 28; ++x) {
            if (x == 27 && y == 58) continue;
            const auto cell = 0x4f1f28 + 2 * (192 * y + x);
            m.w16(cell, (m.u16(cell, 0) & 0x7ff) | 0xe000, 0);
        }
        if (test.mode == 4) m.w32(0x4f3ac0, 0, 0);
    }
    return {};
}

void deposit_check(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = deposits[index];
    auto& m = screen.memory;
    auto result = prepare_deposit(screen, test);
    const auto checksum = [&](std::initializer_list<std::pair<unsigned,unsigned>> fields) {
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, count] : fields)
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        return crc32(bytes);
    };
    for (unsigned step = 0; step < std::size(test.frames); ++step) {
        const auto label = "Level 1 deposit " + std::to_string(index) + " timer " + std::to_string(step + 3);
        if (!result.unported) result = screen.idle(80 * (step + 3));
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        constexpr unsigned things = 0x5044a0, t = things + 4 * 124, u = 0x4ea7a0 + 25 * 120;
        const auto records = checksum({{t,124}, {u,4}, {u+12,108}, {things+671*124,248},
                                       {things+679*124,124}, {0x4b264c,1}, {0x4b26d0,2}});
        const auto maps = checksum({{kPassMaps,kPassMapsSize}, {0x4f1f28,0x12000}, {0x4b3ae4,4}, {0x5425b8,9*32}});
        const auto& ref = test.frames[step];
        suite.report(label + " carrier, object and items", records == ref.records);
        suite.report(label + " maps, events and RNG", maps == ref.maps && screen.rng.state() == ref.rng);
        suite.report(label + " pixels", crc32(screen.front().pixels) == ref.pixels);
    }
}
