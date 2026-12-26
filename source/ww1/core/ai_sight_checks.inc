// checks/ww1/check-ai-sight.py enters 0x429ae0 and the scheduled pass
// at 0x4293ec. Compare all 9216 stamps, player masks and explored bits.
void ai_sight_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Step {
        unsigned owner, x, y, kind, step, counter, visits, occupants, explored, stamp, unchanged;
    };
    constexpr Step cases[] = {
#include "ai_sight_refs.inc"
    };
    std::unique_ptr<MainMenu> screen;
    for (const auto& c : cases) {
        if (!c.step) screen = std::make_unique<MainMenu>(resources, exe, nullptr, &midi);
        auto& m = screen->memory;
        const auto base = 0x580a80 + 0x7628 * c.owner;
        const auto point = c.x / 2 + 96 * (c.y / 2);
        const auto cell = [](unsigned x, unsigned y) { return 0x4f1f28 + 2 * (x + 192 * y); };
        if (!c.step) {
            if (const auto started = screen->start_application(); started.unported) {
                suite.report("AI sight storage", false);
                return;
            }
            m.w8(0x4b342c, 1, 0);
            m.w16(0x4b26d0, 1, 0);
            m.w8(0x544194 + 257 * (c.owner - 1), 8, 0);
            m.w16(0x4b5e4c + 7, 0x0202, 0);
            if (c.kind == 1) {
                m.w8(0x4b5e4c + 21, 4, 0);
                m.w16(0x503f28 + 7 + 2, 0, 0);
            }
            m.w8(0x4ea7a0 + 120 + 0x15, 1, 0);
            m.w8(0x4ea7a0 + 120 + 0x1c, 4, 0);
            const auto thing = [&](unsigned id, unsigned kind, unsigned owner, unsigned x, unsigned y,
                                   unsigned flags = 0, unsigned link = 0) {
                const auto t = 0x5044a0 + 124 * id;
                m.w8(t + 1, kind, 0);
                m.w16(t + 2, id, 0);
                m.w16(t + 4, x, 0);
                m.w16(t + 6, y, 0);
                m.w16(t + 14, link, 0);
                m.w8(t + 16, flags, 0);
                m.w8(t + 24, owner, 0);
                m.w16(cell(x,y), 0x2800 | id, 0);
            };
            thing(1, c.kind, c.owner, c.x, c.y);
            if (c.x == 65) {
                const auto a = c.x & ~1u, b = c.y & ~1u;
                thing(2, 1, 3, a, b);
                thing(3, 1, 4, a-2, b);
                thing(4, 2, 8, a-1, b+1);
                thing(5, 2, 5, a-1, b, 32, 4);
                thing(6, 2, 9, a-1, b, 0, 5);
                thing(7, 2, 6, a, b+1);
                thing(8, 2, 7, a+1, b);
                thing(9, 2, 1, a, b+1, 0, 7);
                thing(10, 2, 0, a+1, b, 0, 8);
                thing(11, 2, 5, a+3, b+1);
                m.w16(cell(c.x,c.y), 1, 0);
                m.w16(0x5044a0 + 124 + 14, 2, 0);
            }
        }
        const auto crc = [&](unsigned at, unsigned size) {
            std::vector<std::uint8_t> data(size);
            for (unsigned i = 0; i < size; ++i) data[i] = m.u8(at + i, 0);
            return crc32(data);
        };
        unsigned stop = 0;
        try {
            m.w32(0x61a1ec, c.counter, 0);
            screen->begin_game_frame();
            if (c.step == 2) {
                m.w16(base + 9 + 2 * point, 0x7788, 0);
                m.w8(base + 0x4809 + point, 0x95, 0);
                m.w8(0x5044a0 + 124 * 11 + 24, 6, 0);
            }
            if (c.step == 4) {
                const auto reach = c.kind == 3 ? 6 : c.kind == 1 ? 5 : 4;
                const auto edge = [&](unsigned n) { return std::min(95u, (n + reach) / 2); };
                m.w16(base + 9 + 2 * (edge(c.x) + 96 * edge(c.y)), 0x4321, 0);
                m.w8(base + 0x4809 + point, 0x95, 0);
            }
            screen->update_sight();
        } catch (const Unmapped& u) {
            stop = u.address;
        }
        const auto visits = crc(base + 9, 0x4800), occupants = crc(base + 0x4809, 0x2400);
        const auto explored = crc(base + 0x6c09, 0x480);
        const bool ok = !stop && visits == c.visits && occupants == c.occupants && explored == c.explored
                        && m.u16(0x556890, 0) == c.stamp && m.u8(0x4ba488, 0) == c.unchanged;
        suite.report("AI sight kind " + std::to_string(c.kind) + " owner " + std::to_string(c.owner)
                     + " step " + std::to_string(c.step), ok);
        if (!ok) suite.out << "  stop " << std::hex << stop << " visits " << visits << "/" << c.visits
                           << " occupants " << occupants << "/" << c.occupants << " explored "
                           << explored << "/" << c.explored << std::dec << '\n';
    }
}

// checks/ww1/check-ai-sight-live.py, Level 1 through the normal game timer.
// Only the clock samples are prepared. Include the front page in each comparison.
void ai_sight_live(Suite& suite, MainMenu& screen) {
    struct Sample { unsigned counter, epoch, same, visits, occupants, explored, rng, frame; };
    constexpr Sample cases[] = {
#include "ai_sight_live_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto tick = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    const auto tables = [&](unsigned offset, unsigned size) {
        std::vector<std::uint8_t> data;
        data.reserve(8 * size);
        for (unsigned owner = 1; owner <= 8; ++owner) {
            const auto base = 0x580a80 + owner * 0x7628 + offset;
            for (unsigned i = 0; i < size; ++i) data.push_back(m.u8(base + i, 0));
        }
        return crc32(data);
    };
    unsigned now = 0;
    for (const auto& c : cases) {
        m.w32(0x61a1ec, c.counter, 0);
        if (!tick.unported) tick = screen.idle(now += 80);
        const auto visits = tables(9, 0x4800), occupants = tables(0x4809, 0x2400);
        const auto explored = tables(0x6c09, 0x480), pixels = crc32(screen.front().pixels);
        const bool ok = !tick.unported && c.epoch == m.u16(0x556890, 0) && c.same == m.u8(0x4ba488, 0)
                     && visits == c.visits && occupants == c.occupants && explored == c.explored
                     && screen.rng.state() == c.rng && pixels == c.frame;
        suite.report("Level 1 AI sight counter " + std::to_string(c.counter), ok);
        if (!ok) suite.out << "  stop " << std::hex << tick.unported << " visits " << visits
                           << " occupants " << occupants << " explored " << explored << " rng "
                           << screen.rng.state() << " frame " << pixels << std::dec << '\n';
    }
}
