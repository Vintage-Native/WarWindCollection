// Level 64, camera (124,172) and vehicle 81 on exploration order 5.
Passage prepare_vehicle_search(MainMenu& screen, bool enabled) {
    auto& m = screen.memory;
    constexpr unsigned t = 0x5044a0 + 124 * 81;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0);
    m.w8(t + 24, 2, 0);
    m.w32(c + 32, 5, 0);
    m.w8(t + 19, enabled ? 128 : 0, 0);
    m.w8(t + 18, 16, 0);
    m.w8(t + 37, 7, 0);
    m.w8(0x5440e5, 124, 0);
    m.w8(0x5440e4, 172, 0);
    m.w8(0x5440e3, 62, 0);
    m.w8(0x5440e2, 86, 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = 88; row < 96; ++row) m.w32(0x545190 + 12 * row + 8, 0, 0);
    return result;
}

// checks/ww1/check-target-ranking.py. A zero HP in setup leaves the
// actor neutral. The installed vehicle at (138,187) runs order 5.
constexpr struct {
    struct {
        unsigned x1, y1, h1, x2, y2, h2, hp83, hp84, hp86;
        unsigned flags, tier83, bit83, tier86, bit86, subtype86;
    } setup;
    struct { unsigned target, cell, stored, rng, state, hit, pixels; } frames[12];
} target_rankings[]{
#include "target_ranking_refs.inc"
};

void target_ranking(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& sample = target_rankings[variant];
    const auto& setup = sample.setup;
    auto& m = screen.memory;
    constexpr auto thing = [](unsigned id) { return 0x5044a0 + 124 * id; };
    constexpr auto car = [](unsigned slot) { return 0x4e9800 + 40 * slot; };
    constexpr auto unit = [](unsigned slot) { return 0x4ea7a0 + 120 * slot; };
    constexpr unsigned t = thing(81), c = car(6);
    auto result = prepare_vehicle_search(screen, true);
    if (!result.unported) {
        screen.place_vehicle_command(2, setup.y1 * 192 + setup.x1);
        screen.place_vehicle_command(2, setup.y2 * 192 + setup.x2);
    }
    const unsigned actors[][3]{{72, 1, setup.h1}, {97, 2, setup.h2},
                               {83, 55, setup.hp83}, {84, 56, setup.hp84}, {86, 58, setup.hp86}};
    for (const auto& [id, slot, hp] : actors) {
        if (!hp) continue;
        m.w8(thing(id) + 24, 1, 0);
        if (slot < 3) m.w8(car(slot) + 21, hp, 0);
        else {
            const auto tier = id == 83 ? setup.tier83 : id == 86 ? setup.tier86 : 0;
            const auto bit = id == 83 ? setup.bit83 : id == 86 ? setup.bit86 : 16;
            m.w8(thing(id) + 17, bit, 0);
            m.w8(unit(slot) + 30, tier, 0);
            m.w16(unit(slot) + 16, hp, 0);
        }
    }
    m.w8(0x544194 + 257, setup.flags, 0);
    m.w8(thing(86), setup.subtype86, 0);
    if (!result.unported) result = screen.redraw_terrain();
    for (unsigned i = 0; i < std::size(sample.frames); ++i) {
        const auto& ref = sample.frames[i];
        MainMenu::AiTrace trace;
        auto* previous = screen.ai_trace;
        screen.ai_trace = &trace;
        if (!result.unported) result = screen.idle(80 * (i + 1));
        screen.ai_trace = previous;
        unsigned target = 0, cell = 0;
        for (const auto& order : trace.vehicle_orders) {
            if (order[0] != 81) continue;
            target = order[1];
            cell = order[2];
        }
        const auto label = "level 64 target ranking " + std::to_string(variant) +
                           " timer " + std::to_string(i + 1);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        append(t, 40);
        append(c, 4);
        append(c + 12, 28);
        append(0x4b3ae4, 4);
        append(0x57a990, 0x4800);
        for (const auto& actor : actors) {
            append(thing(actor[0]), 32);
            const auto slot = actor[1];
            if (slot < 3) append(car(slot) + 21, 1);
            else append(unit(slot) + 16, 2);
        }
        for (unsigned offset : {4, 8}) {
            const auto node = m.u32(c + offset, 0);
            if (node) append(node, 4);
            else bytes.insert(bytes.end(), 4, 0);
        }
        suite.report(label + " order, route and candidates", !result.unported && target == ref.target &&
                     cell == ref.cell && m.u32(0x587b13 + 0x7628 * 2 + 4, 0) == ref.stored &&
                     screen.rng.state() == ref.rng && crc32(bytes) == ref.state);
        bytes.clear();
        append(0x5425a8, 4);
        append(0x4b33ac, 12);
        append(0x4c2de8, 0x1400);
        suite.report(label + " sprite count, mouse targets and pixels", !result.unported &&
                     crc32(bytes) == ref.hit && crc32(screen.front().pixels) == ref.pixels);
    }
}
