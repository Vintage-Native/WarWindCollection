// checks/ww1/check-route-overlay.py records the actual CreatePen, IntersectClipRect,
// MoveToEx and LineTo arguments. These tests do not assume native GDI rasterization.
void route_overlay_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Case {
        int x, y;
        unsigned alt, focus, group, kind, sub, flags, owner, phase, count, sx, sy, origin;
        std::vector<std::array<int, 5>> lines;
    };
    const Case cases[] = {
#include "route_overlay_refs.inc"
    };
    MainMenu screen(resources, exe, nullptr, &midi);
    if (screen.start_application().unported) {
        suite.report("route overlay initialization", false);
        return;
    }
    auto& m = screen.memory;
    m.w8(0x4b342c, 1, 0);
    m.w16(0x5440e4, 30 | (40 << 8), 0);
    m.w32(0x4c2120, 4, 0);
    m.w32(0x4c2124, 614, 0);
    m.w32(0x4c2128, 7, 0);
    m.w32(0x4c212c, 468, 0);
    unsigned sample = 0;
    for (const auto& c : cases) {
        m.w16(0x4c2c25, c.x, 0);
        m.w16(0x4c2c27, c.y, 0);
        m.w8(0x4b276d, c.alt, 0);
        m.w16(0x4b274c, c.focus, 0);
        m.w16(0x4b2640, c.group != 0, 0);
        m.w8(0x5440d9, c.phase, 0);
        m.w8(0x5440e0, c.count, 0);
        for (unsigned i = 0; i < c.group; ++i) {
            const auto t = 0x5044a0 + 124 * (i + 1);
            const bool last = i + 1 == c.group;
            m.w16(t, last ? c.sub | (c.kind << 8) : 0x200, 0);
            m.w16(t + 4, c.sx + 2 * i, 0);
            m.w16(t + 6, c.sy + i, 0);
            m.w8(t + 16, last ? c.flags : 0, 0);
            m.w8(t + 24, c.owner, 0);
            m.w16(t + 69, last ? 0 : i + 2, 0);
        }
        for (unsigned i = 0; i < 5; ++i) {
            const unsigned point = (43 + 3 * i) | ((32 + 2 * i) << 16);
            m.w32(0x4e97e8 + 4 * i, c.focus > 2048 && !i ? 0x00ff00ff : point, 0);
        }
        MainMenu::UnitTrace trace;
        screen.unit_trace = &trace;
        unsigned stop = 0;
        try { screen.draw_route_overlay(); } catch (const Unmapped& u) { stop = u.address; }
        screen.unit_trace = nullptr;
        const bool ok = !stop && trace.route_lines == c.lines && m.u32(0x4e97e8, 0) == c.origin
            && m.u32(0x4c2120, 0) == 4 && m.u32(0x4c2124, 0) == 614
            && m.u32(0x4c2128, 0) == 7 && m.u32(0x4c212c, 0) == 468;
        suite.report("waypoint overlay " + std::to_string(++sample), ok);
        if (!ok) suite.out << "  stop " << std::hex << stop << " origin " << m.u32(0x4e97e8, 0)
                           << " expected " << c.origin << std::dec << " lines " << trace.route_lines.size()
                           << " expected " << c.lines.size() << '\n';
    }
}

// checks/ww1/check-waypoint-input.py, through the Level 1 window and timer handlers.
struct WaypointStep {
    unsigned x, y, modifier, ticks, state, rng, pixels;
};
struct WaypointInput {
    unsigned first, count, flags;
    int vehicle;
    std::vector<WaypointStep> steps;
};
const WaypointInput waypoint_inputs[] = {
#include "waypoint_input_refs.inc"
};

void waypoint_input_test(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = waypoint_inputs[index];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned now = 0;
    const auto ticks = [&](unsigned count) {
        for (unsigned i = 0; i < count && !result.unported; ++i) result = screen.idle(now += 80);
    };
    const auto click = [&](unsigned x, unsigned y, unsigned modifier = 0) {
        const auto point = x | (y << 16);
        if (!result.unported) result = screen.pointer(point);
        const auto message = modifier == 2 ? 0x204u : 0x201u;
        for (unsigned offset = 0; offset < 2 && !result.unported; ++offset)
            result = screen.input(message + offset, point, [](unsigned) {}, {false, false, modifier == 1, false});
    };
    if (test.vehicle < 0) {
        // The original fixture has unit 1 selected when it draws the first lower panel.
        m.w16(0x4b2640, 1, 0);
        m.w16(0x4b274c, 1, 0);
        ticks(1);
        m.w16(0x4b2640, test.first, 0);
        m.w16(0x4b274c, test.count == 1 ? test.first : 2049, 0);
    } else {
        if (!result.unported) result = screen.pointer(260 | (252 << 16));
        if (test.vehicle == 3) m.w32(0x544124, 100, 0);
        ticks(2);
        if (!result.unported) screen.place_vehicle_command(test.vehicle, 55 * 192 + 28);
        click(276, 264);
        ticks(2);
        click(396, 192);
        ticks(24);
        click(396, 192);
        ticks(1);
    }
    for (unsigned i = 0; i < test.count; ++i) {
        const auto id = test.first + i, t = 0x5044a0 + 124 * id;
        m.w8(t + 16, m.u8(t + 16, 0) | 1 | test.flags, 0);
        m.w16(t + 69, i + 1 < test.count ? id + 1 : 0, 0);
    }
    unsigned step = 0;
    for (const auto& s : test.steps) {
        if (s.ticks) ticks(s.ticks);
        else click(s.x, s.y, s.modifier);
        std::vector<std::uint8_t> data;
        const auto add = [&](unsigned at, unsigned n) {
            for (unsigned i = 0; i < n; ++i) data.push_back(m.u8(at + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b60ee, 2); add(0x4b2659, 1);
        add(0x4b33c4, 12); add(0x4b33b8, 4); add(0x5424b8, 4);
        add(0x5440e0, 2); add(0x4e97e8, 20); add(0x4da378, 360); add(0x4da4e8, 8);
        if (test.vehicle >= 0) {
            constexpr unsigned t = 0x5044a0 + 124 * 671;
            add(t, 39); add(t + 85, 12); add(0x4e9828, 4); add(0x4e9834, 28);
            add(0x50451c, 29); add(0x4ea824, 108);
        }
        constexpr unsigned rows[]{1,23,24,25,26,28};
        for (unsigned i = 0; i < test.count; ++i) {
            const auto id = test.first + i, t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * rows[id - 1];
            add(t, 29); add(t + 37, 1); add(t + 69, 2); add(t + 85, 12);
            add(u, 4); add(u + 20, 20); add(u + 97, 4);
        }
        for (unsigned i = 0; i < test.count; ++i) {
            const auto u = 0x4ea7a0 + 120 * rows[test.first+i-1];
            unsigned last = 0;
            for (auto node = m.u32(u + 4, 0); node; node = m.u32(node + 8, 0)) {
                data.push_back(1);
                add(node, 8);
                last = node;
            }
            data.push_back(last == m.u32(u + 8, 0) ? 0 : 2);
        }
        const auto state = crc32(data), frame = s.ticks ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == s.state && frame == s.pixels && screen.rng.state() == s.rng;
        suite.report("Level 1 waypoint input " + std::to_string(index) + " step " + std::to_string(++step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/" << s.state
                           << " rng " << screen.rng.state() << "/" << s.rng << " frame " << frame
                           << "/" << s.pixels << std::dec << '\n';
    }
}
