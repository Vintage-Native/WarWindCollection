// checks/ww1/check-collection-warning.py. The first sample is inside MessageBoxA.
struct CollectionWarning {
    unsigned answer, near, balance, selected, home, exclusive;
    struct { unsigned records, maps, rng, pixels, funds; } frames[17];
};
constexpr CollectionWarning collection_warnings[]{
#include "collection_warning_refs.inc"
};

Passage prepare_collection_warning(MainMenu& screen, const CollectionWarning& test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    if (result.unported) return result;
    constexpr unsigned things = 0x5044a0, t = things + 4 * 124, u = 0x4ea7a0 + 25 * 120;
    if (test.near) {
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        result = unlink(m, maps, 1, 24, 57);
        if (result.unported) return result;
        m.w32(things + 124 + 4, 28 | (58 << 16), 0);
        result = link(m, maps, 1, 28, 58);
        if (result.unported) return result;
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    }
    if (!test.exclusive) m.w32(0x4c2c08, 0, 0);
    m.w32(0x544124, test.balance, 0);
    m.w8(u + 21, 105, 0);
    m.w16(u + 2, 1, 0);
    m.w32(u + 12, test.home, 0);
    m.w8(t + 9, 0, 0);
    m.w8(t + 16, m.u8(t + 16, 0) | (test.selected ? 3 : 2), 0);
    return {};
}

void collection_warning_check(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = collection_warnings[index];
    auto& m = screen.memory;
    auto result = prepare_collection_warning(screen, test);
    const auto checksum = [&](std::initializer_list<std::pair<unsigned,unsigned>> fields) {
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, count] : fields)
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        return crc32(bytes);
    };
    const auto name = "Level 1 collection warning " + std::to_string(index);
    const auto compare = [&](unsigned step) {
        const auto label = name + (step ? " timer " + std::to_string(step + 2) : " dialog");
        constexpr unsigned things = 0x5044a0, t = things + 4 * 124, u = 0x4ea7a0 + 25 * 120;
        const auto records = checksum({{t,124}, {u,4}, {u+12,108}, {things+671*124,124},
                                       {0x4b264c,1}, {0x4b26d0,2}, {0x4c2b2c,4}});
        const auto maps = checksum({{kPassMaps,kPassMapsSize}, {0x4f1f28,0x12000}, {0x4b3ae4,4}, {0x5425b8,9*32}});
        const auto& ref = test.frames[step];
        suite.report(label + " unit, item and funds", records == ref.records && m.u32(0x544124, 0) == ref.funds);
        suite.report(label + " maps, events and RNG", maps == ref.maps && screen.rng.state() == ref.rng);
        suite.report(label + " pixels", crc32(screen.front().pixels) == ref.pixels);
    };
    unsigned dialogs = 0, exits = 0;
    auto message = std::move(screen.file_message);
    auto close = std::move(screen.post_close);
    screen.file_message = [&](unsigned style, const std::string& title, const std::string& text) {
        suite.report(name + " prompt", ++dialogs == 1 && !exits && style == 0x44 && title == "Warning message" &&
                     text == "Using old dinge vermin code\n\nContinue game?");
        compare(0);
        return test.answer;
    };
    screen.post_close = [&] { ++exits; };
    for (unsigned step = 1; step < std::size(test.frames); ++step) {
        if (!result.unported) result = screen.idle(80 * (step + 2));
        if (result.unported) {
            suite.out << name << " stop " << std::hex << result.unported << std::dec << '\n';
            break;
        }
        if (test.answer == 7 || exits) break;
        compare(step);
    }
    screen.file_message = std::move(message);
    screen.post_close = std::move(close);
    suite.report(name + " response", !result.unported && dialogs == 1 &&
                 (test.answer == 7 ? exits == 1 && !result.value : !exits));
}
