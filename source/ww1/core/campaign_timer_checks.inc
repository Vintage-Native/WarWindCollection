// checks/ww1/check-campaign-timers.py. The normal run includes the first
// result on Level 8. WW1_LONG_TIMERS=1 continues the other missions.
struct TimerFrame {
    unsigned timer, result, transition, rng, things, units, vehicles, players,
             ai, event_count, events, pass, cells, spells, pixels, houses, tree_fog, explored,
             unit_routes, vehicle_routes;
};
struct CampaignTimer {
    unsigned campaign, level;
    std::span<const TimerFrame> frames;
    std::span<const CampaignInput> inputs = {};
    std::string_view label = "campaign";
    unsigned pointer = 320 | 240 << 16;
    bool retreat_control = false;
};
#include "campaign_timer_refs.inc"
#include "level10_siege_refs.inc"
#include "level10_order_refs.inc"
constexpr CampaignTimer ordered_timers[]{
    {12, 10, siege10_frames, siege10_orders, "house attack"},
    {12, 10, level10_response_frames, level10_response_orders, "worker response", 156 | 132 << 16},
    {12, 10, level10_retreat_frames, level10_response_orders, "worker retreat", 156 | 132 << 16, true},
    {12, 10, level10_early_frames, level10_early_orders, "early research", 156 | 132 << 16},
    {12, 10, level10_research_frames, level10_research_orders, "research and boarding", 156 | 132 << 16},
};

void campaign_timer_test(Suite& suite, MainMenu& screen, const CampaignTimer& test) {
    auto& m = screen.memory;
    const auto label = "Level " + std::to_string(test.level) + " " + std::string(test.label) + " timer ";
    const char* option = std::getenv("WW1_LONG_TIMERS");
    const bool extended = option && std::string_view(option) == "1";
    std::vector<std::uint8_t> bytes;
    // Ignore absolute heap addresses. Keep presence, and for routes
    // distinguish identical head and tail pointers from distinct ones.
    const auto records = [&](unsigned address, unsigned stride, unsigned count,
                             std::initializer_list<unsigned> pointers, unsigned skip = 0) {
        bytes.resize((stride - skip) * count);
        for (unsigned k = 0; k < count; ++k) {
            const unsigned base = address + stride * k;
            auto dest = bytes.begin() + k * (stride - skip);
            for (unsigned j = skip; j < stride; ++j) dest[j - skip] = m.u8(base + j, 0);
            for (const auto offset : pointers) {
                std::fill_n(dest + offset, 4, 0);
                dest[offset] = m.u32(base + offset, 0) != 0;
            }
            if ((stride == 120 || stride == 40) && dest[8] && m.u32(base + 4, 0) != m.u32(base + 8, 0))
                dest[8] = 2;
        }
        return crc32(bytes);
    };
    const auto region = [&](unsigned address, unsigned size) { return records(address, size, 1, {}); };

    const auto routes = [&](unsigned address, unsigned stride, unsigned count) {
        bytes.clear();
        for (unsigned i = 0; i < count; ++i) {
            const unsigned base = address + stride * i;
            unsigned length = 0, tail = 0;
            for (auto node = m.u32(base + 4, 0); node; node = m.u32(node + 8, 0)) {
                if (++length > 0x9000) break;
                for (unsigned j = 0; j < 8; ++j) bytes.push_back(m.u8(node + j, 0));
                tail = node;
            }
            if (length > 0x9000 || tail != m.u32(base + 8, 0)) length |= 0x80000000;
            for (unsigned j = 0; j < 4; ++j) bytes.push_back(length >> (j * 8));
        }
        return crc32(bytes);
    };

    m.w32(0x4b2744, 0, 0);
    CampaignReplay replay{screen, test.inputs, screen.pointer(test.pointer)};
    screen.apply_game_settings();
    for (const auto& frame : test.frames) {
        if (test.inputs.empty() && !extended && frame.timer > 1000 && test.level != 8) break;
        if (test.retreat_control && replay.timer == 11129) {
            const auto flags = 0x4ea7a0 + 120 * 13 + 36;
            m.w8(flags, m.u8(flags, 0) | 1, 0);
        }
        replay.advance(frame.timer);
        const auto name = label + std::to_string(frame.timer);
        if (replay.result.unported || replay.timer != frame.timer) {
            suite.report(name + " reached", false);
            suite.out << "  stopped at " << replay.timer << " unported " << std::hex
                      << replay.result.unported << std::dec << '\n';
            break;
        }
        const unsigned flags = m.u16(0x4b26ca, 0) | (unsigned(m.u16(0x4b274e, 0)) << 16);
        suite.report(name + " result and RNG", m.u32(0x542530, 0) == frame.timer && flags == frame.result &&
                     m.u32(0x4b2750, 0) == frame.transition && screen.rng.state() == frame.rng);
        suite.report(name + " objects", records(0x5044a0, 124, 2048, {45,49,81}) == frame.things &&
                     records(0x4ea7a0, 120, 255, {4,8}) == frame.units &&
                     records(0x4e9800, 40, 100, {4,8}) == frame.vehicles &&
                     region(0x503f28, 200 * 7) == frame.houses);
        suite.report(name + " waypoint chains", routes(0x4ea7a0, 120, 255) == frame.unit_routes &&
                     routes(0x4e9800, 40, 100) == frame.vehicle_routes);
        suite.report(name + " players and AI", records(0x5440f8, 257, 12, {}, 42) == frame.players &&
                     region(0x580a80, 13 * 0x7628) == frame.ai);
        suite.report(name + " event queue", region(0x4b3ae4, 4) == frame.event_count &&
                     region(0x5425b8, 0x1a5e) == frame.events);
        suite.report(name + " map and visibility", region(0x57a990, 0x4800) == frame.pass &&
                     region(0x4f1f28, 0x12000) == frame.cells && region(0x545610, 0x10e00) == frame.spells &&
                     region(0x544d10, 0x900) == frame.tree_fog && region(0x556410, 0x480) == frame.explored);
        suite.report(name + " pixels", crc32(screen.front().pixels) == frame.pixels);
    }
}
