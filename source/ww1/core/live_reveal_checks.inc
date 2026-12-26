// Level 1 through the live sight pass at 0x41a92a. See checks/ww1/check-live-reveal.py.
void live_reveal(Suite& suite, MainMenu& screen, unsigned mode) {
    struct Sample {
        unsigned mode, tick;
        std::array<unsigned,4> cells;
        unsigned ground, trees, fog, explored, minimap, terrain, frame, rng;
    };
    constexpr Sample samples[]{
#include "live_reveal_refs.inc"
    };
    constexpr unsigned at = 0x4f1f28 + 2 * (192 * 56 + 23);
    constexpr unsigned cells[]{at, at+384, at+2, at+386};
    constexpr unsigned cover[]{0x1000,0x1800,0x4000,0x4800};
    auto& m = screen.memory;
    screen.apply_game_settings();
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned timer = 0;
    const auto advance = [&](unsigned to) {
        while (!result.unported && timer < to) result = screen.idle(++timer * 80);
    };
    const auto redraw = [&] {
        if (!result.unported) result = screen.redraw_terrain();
    };
    // Isolate the sight redraw in the first two cases. Others retain
    // the regular game entry's full redraw request at 0x41f39b.
    if (mode < 2) m.w8(0x4b33c0, 0, 0);
    if (mode < 3) {
        if (mode == 1) {
            redraw();
            advance(1);
        }
        for (unsigned i = 0; i < 4; ++i)
            m.w16(cells[i], (m.u16(cells[i], 0) & 0x7ff) | cover[i], 0);
        redraw();
    } else {
        const auto pointer = [&](unsigned x) {
            if (!result.unported) result = screen.pointer(x | (252 << 16));
        };
        const auto click = [&](unsigned x) {
            for (unsigned msg : {0x201,0x202})
                if (!result.unported) result = screen.input(msg, x | (252 << 16), [](unsigned) {});
        };
        m.w8(0x50451c, 14, 0);
        for (auto p : {cells[1],cells[2]}) m.w16(p, mode == 3 ? 0x800 : 0x3000, 0);
        redraw();
        pointer(276);
        advance(3);
        click(276);
        advance(4);
        pointer(252);
        advance(5);
        click(252);
    }
    const auto region = [&](unsigned start, unsigned count) {
        std::vector<std::uint8_t> bytes(count);
        for (unsigned i = 0; i < count; ++i) bytes[i] = m.u8(start + i, 0);
        return crc32(bytes);
    };
    unsigned index = 0;
    for (const auto& s : samples) {
        if (s.mode != mode) continue;
        if (index && timer == s.tick) redraw();
        advance(s.tick);
        std::array<unsigned,4> words{};
        for (unsigned i = 0; i < 4; ++i) words[i] = m.u16(cells[i], 0);
        const auto ground = region(0x4f1f28,0x12000), trees = region(0x544d10,0x480);
        const auto fog = region(0x545190,0x480), explored = region(0x556410,0x480);
        const auto minimap = crc32(screen.minimap().pixels), terrain = crc32(screen.terrain().pixels);
        // The original's capture buffer is blank until its first Flip.
        const auto frame = crc32(screen.front().pixels);
        const bool ok = !result.unported && words == s.cells && ground == s.ground && trees == s.trees &&
                        fog == s.fog && explored == s.explored && minimap == s.minimap &&
                        terrain == s.terrain && (!timer || frame == s.frame) && screen.rng.state() == s.rng;
        if (!ok)
            suite.out << "  stop " << std::hex << result.unported << " ground " << ground << " trees " << trees
                      << " fog " << fog << " explored " << explored << " minimap " << minimap
                      << " terrain " << terrain << " frame " << frame << " rng " << screen.rng.state()
                      << std::dec << '\n';
        suite.report("Level 1 live terrain " + std::to_string(mode) + " timer " + std::to_string(timer) +
                     " sample " + std::to_string(index), ok);
        if (!index && mode < 3) m.w16(0x4d5b78 + 2*(96*25+8), 0x8001, 0);
        ++index;
    }
}
