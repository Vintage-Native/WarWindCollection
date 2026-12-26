// checks/ww1/check-build-previews.py. Scope includes both pages on keydown,
// the delayed outline and the right-button release.
constexpr std::string_view preview_keys = "CIHWTALSORPKGUBDN";

void build_previews(Suite& suite, MainMenu& screen, unsigned variant) {
    struct Sample { unsigned state, rng, front, back; };
    static constexpr Sample rows[]{
#include "build_preview_refs.inc"
    };
    constexpr unsigned samples = 24;
    static_assert(std::size(rows) == samples * preview_keys.size());
    constexpr unsigned cell = 0x4f1f28 + 384 * 55 + 2 * 24;
    constexpr unsigned fields[][2]{
        {0x4b60ec, 36}, {0x4b6156, 2}, {0x4b6168, 12}, {0x4b2748, 4},
        {0x544070, 4}, {0x4c2db0, 16}, {0x4da378, 360}, {0x4da4e8, 8},
        {0x4b2640, 2}, {0x4b274c, 2}, {0x4b33c8, 4}, {0x544124, 4},
        {cell, 4}, {cell + 384, 4}
    };
    const auto key = preview_keys[variant];
    const auto label = std::string("level 1 build preview ") + key + " step ";
    auto& m = screen.memory;
    unsigned step = 0, timer = 0;
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto input = [&](unsigned message, unsigned value) {
        check(screen.input(message, value, [](unsigned) {}));
    };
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
    const auto tick = [&] {
        check(screen.idle(80 * ++timer));
        snapshot();
    };
    const auto hold = [&] { tick(); tick(); };
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(300 | (240 << 16)));
        check(screen.idle(80 * ++timer));
        check(screen.idle(80 * ++timer));
        snapshot();
        m.w16(0x4b2640, 1, 0);
        m.w16(0x4b274c, 1, 0);
        m.w8(0x50451c, 14, 0);
        m.w32(0x544124, 10000, 0);
        if (key == 'W' || key == 'T' || key == 'A') {
            m.w16(0x544134, 0x101, 0);
            m.w8(0x54414f, 1, 0);
            if (key == 'A') m.w32(0x4b66e8, 3, 0);
        } else {
            m.w32(0x544188, 0xffffffff, 0);
            m.w32(0x544137, 0x10101, 0);
        }
        input(0x100, 'B');
        if (key == 'A') m.w32(0x4b66e8, 0, 0);
        snapshot();
        tick();
        input(0x100, key);
        snapshot();
        for (auto point : {228 | (300 << 16), 12 | (12 << 16), 276 | (204 << 16)}) {
            check(screen.pointer(point));
            hold();
        }
        for (auto offset : {0, 2, 384, 386}) {
            m.w16(cell + offset, 0xf000, 0);
            hold();
        }
        constexpr unsigned site = 156 | (348 << 16);
        check(screen.pointer(site));
        hold();
        for (auto message : {0x204, 0x205}) {
            input(message, site);
            snapshot();
            tick();
        }
    } catch (const Unmapped& stop) {
        suite.report(label + std::to_string(step), false);
        suite.out << "  stopped at " << std::hex << stop.address << std::dec << '\n';
    }
}
