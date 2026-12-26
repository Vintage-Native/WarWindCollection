#include "core/main_menu.hpp"
#include "core/integer_root.hpp"
#include "core/passability.hpp"
#include "core/things.hpp"
#include <algorithm>

namespace ww1 {
namespace {
constexpr unsigned route = 0x4e97e8;
constexpr unsigned thing(unsigned id) { return 0x5044a0 + 124 * id; }
int low(unsigned pos) { return static_cast<std::int16_t>(pos); }
int high(unsigned pos) { return static_cast<std::int16_t>(pos >> 16); }
unsigned pack(int x, int y) { return (x & 65535u) | (unsigned(y) << 16); }

// 0x41d824, AX thing, plain RET.
bool allows_waypoints(const Memory& m, unsigned id) {
    const auto t = thing(id);
    const auto kind = m.u8(t + 1, 0x41d835);
    if (kind != 3) return kind == 2;
    const auto type = m.u8(t, 0x41d845);
    return type != 1 && type != 3;
}

// 0x41d948, EAX show messages, plain RET. Empty and foreign
// selections fail silently. The timer suppresses the click messages.
enum class RouteStatus : unsigned {
    allowed, unavailable, kind = 0x8000040d, busy = 0x8000040a, too_many = 0x8000040b
};

RouteStatus route_status(const Memory& m) {
    const auto focus = m.u16(0x4b274c, 0x41d94d);
    const auto check = [&](unsigned id) {
        if (!allows_waypoints(m, id)) return RouteStatus::kind;
        return m.u8(thing(id) + 16, 0x41d9a1) & 2 ? RouteStatus::busy : RouteStatus::allowed;
    };
    if (focus <= 0x800) {
        if (!focus || m.u8(thing(focus) + 24, 0x41da1f) != m.u8(0x4b342c, 0x41da26))
            return RouteStatus::unavailable;
        return check(focus);
    }
    unsigned count = 0;
    for (auto n = m.u16(0x4b2640, 0x41d961); n; n = m.u16(thing(n) + 69, 0x41d9ee)) {
        if (const auto result = check(n); result != RouteStatus::allowed) return result;
        if (++count > 4) return RouteStatus::too_many;
    }
    return RouteStatus::allowed;
}

// 0x41d894 (AX id) and 0x41d8f4 (no arguments), both plain RET.
unsigned route_capacity(const Memory& m, unsigned focus) {
    const auto capacity = [&](unsigned id) {
        if (!allows_waypoints(m, id)) return 0u;
        const auto t = thing(id);
        if (m.u8(t + 1, 0x41d8af) != 2) return 4u;
        switch (m.u8(0x4b3c38 + 32 * m.u8(t, 0x41d8b8), 0x41d8c6)) {
        case 1: case 5: case 6: return 5u;
        case 4: case 7: case 8: case 9: case 10: case 12: return 4u;
        default: return 3u;
        }
    };
    if (focus <= 0x800) return capacity(focus);
    unsigned size = 0;
    for (auto n = m.u16(0x4b2640, 0x41d906); n; n = m.u16(thing(n) + 69, 0x41d926))
        size = std::max(size, capacity(n));
    return size;
}

// 0x41da90, EAX packed destination, EDX index, plain RET. The first
// group entry is (255,255), so each selected thing is tested separately.
bool beyond_limit(const Memory& m, unsigned target, unsigned index) {
    const auto far = [&](unsigned origin) {
        // 0x472180, EAX/EDX packed positions. Compare the truncated root.
        const unsigned dx = low(target) - low(origin), dy = high(target) - high(origin);
        return integer_root(dx * dx + dy * dy) > 50;
    };
    const auto at = route + 4 * index;
    if (m.u16(at, 0x41da97) != 255) return far(m.u32(at, 0x41dadd));
    for (auto n = m.u16(0x4b2640, 0x41daa4); n; n = m.u16(thing(n) + 69, 0x41dacd))
        if (far(m.u32(thing(n) + 4, 0x41dab3))) return true;
    return false;
}

// 0x419f3c, EAX output point, plain RET. The minimap edges are inclusive.
unsigned pointer_cell(const Memory& m) {
    const auto pixel = m.u32(0x4c2c25, 0x413ea0);
    const int x = low(pixel), y = high(pixel);
    if (x >= 530 && x <= 626 && y >= 136 && y <= 232) return pack(2 * (x - 530), 2 * (y - 136));
    if (x > 517) return pack(255, 255);
    return pack(x / 24 + m.u8(0x5440e5, 0x419fb2), y / 24 + m.u8(0x5440e4, 0x419fca));
}
}  // namespace

// 0x419fe0, no arguments, plain RET. Called after fog and before the HUD.
void MainMenu::draw_route_overlay() {
    auto& m = memory;
    const auto count = m.u8(0x5440e0, 0x419fe8);
    const bool stored = count > 1;
    if (!stored && (!m.u8(0x4b276d, 0x41a24d) || route_status(m) != RouteStatus::allowed)) return;
    const bool group = m.u16(0x4b274c, 0x41a269) > 0x800;
    const auto target = stored ? 0u : pointer_cell(m);
    if (!stored && low(target) == 255) return;

    const auto limit = [&](unsigned at) { return static_cast<std::int32_t>(m.u32(at, 0x414a62)); };
    const ClipBounds previous{limit(0x4c2120), limit(0x4c2124), limit(0x4c2128), limit(0x4c212c)};
    set_clip({0, 517, 0, 453});
    const int phase = m.u8(0x5440d9, 0x41a00d);
    const int colour = 48 + (phase < 7 ? phase : 14 - phase);
    const auto project = [&](unsigned cell) {
        return pack(24 * (low(cell) - m.u8(0x5440e5, 0x41a107)) + 12,
                    24 * (high(cell) - m.u8(0x5440e4, 0x41a128)) + 12);
    };
    // 0x414720, EAX and EDX packed signed pixels, EBX palette entry,
    // plain RET. GDI receives the clip limits directly, with no +1.
    const auto line = [&](unsigned a, unsigned b, bool distant = false) {
        const auto from = project(a), to = project(b);
        const auto index = static_cast<std::uint8_t>(colour + (distant ? 8 : 0));
        const auto c = draw.clip;
        if (unit_trace) unit_trace->route_lines.push_back({low(from), high(from), low(to), high(to), index});
        blitter.line_to(display.back, {c.x_min, c.y_min, c.x_max, c.y_max},
                        low(from), high(from), low(to), high(to), index);
    };
    const auto selected = [&](const auto& visit) {
        if (!group) {
            visit(m.u32(thing(m.u16(0x4b274c, 0x41a3ef)) + 4, 0x41a3ff));
            return;
        }
        for (auto n = m.u16(0x4b2640, 0x41a2a6); n; n = m.u16(thing(n) + 69, 0x41a36f))
            visit(m.u32(thing(n) + 4, 0x41a2dd));
    };

    if (stored) {
        unsigned i = group ? 1 : 0;
        auto point = m.u32(route + 4 * i, 0x41a044);
        // 0x41a0d8 starts at the first waypoint, not at the thing.
        if (group) selected([&](unsigned member) { line(point, member); });
        while (++i < count) {
            const auto next = m.u32(route + 4 * i, 0x41a14e);
            line(point, next);
            point = next;
        }
        const auto end = pointer_cell(m);
        if (low(end) != 255) line(point, end, beyond_limit(m, end, count - 1));
    } else {
        selected([&](unsigned origin) {
            m.w32(route, origin, group ? 0x41a2e5 : 0x41a408);
            line(origin, target, beyond_limit(m, target, 0));
        });
    }
    set_clip(previous);
}

// 0x41e6ba, after the ordinary sprite lookup has been suppressed.
// With a pending route the click without Alt appends a point and dispatches.
void MainMenu::route_click(unsigned x, unsigned y) {
    auto& m = memory;
    if (const auto status = route_status(m); status != RouteStatus::allowed) {
        if (status != RouteStatus::unavailable) resource_message(static_cast<unsigned>(status), 160);
        m.w8(0x5440e0, 0, 0x41e6ed);
        return;
    }

    const auto focus = m.u16(0x4b274c, 0x41e70e);
    const auto point = pack(x, y);
    auto count = m.u8(0x5440e0, 0x41e6fb);
    if (!count) {
        m.w8(0x5440e1, route_capacity(m, focus), 0x41e715);
        m.w32(route, focus > 2048 ? pack(255, 255) : m.u32(thing(focus) + 4, 0x41e742), 0x41e752);
        m.w32(route + 4, point, 0x41e765);
        count = 2;
        m.w8(0x5440e0, count, 0x41e76f);
    } else if (count < m.u8(0x5440e1, 0x41e77d)) {
        m.w32(route + 4 * count, point, 0x41e78d);
        m.w8(0x5440e0, ++count, 0x41e7a3);
    }
    if (beyond_limit(m, point, count - 2)) {
        resource_message(0x8000040c, 160);
        if (--count == 1) count = 0;
        m.w8(0x5440e0, count, 0x41e7dd);
        return;
    }
    if (count != m.u8(0x5440e1, 0x41e7f7) && m.u8(0x4b276d, 0x41e6ba)) return;
    play_one_shot(order_voice(m, false));
    // 0x41d7c8, no arguments, plain RET. Re-read both the last
    // destination and the selection link after each actor's commands.
    const auto send = [&](unsigned id) {
        const auto t = thing(id);
        // 0x41d35c, AX actor, plain RET.
        const auto last = route + 4 * (count - 1);
        const auto col = m.u8(last, 0x41d379), row = m.u8(last + 2, 0x41d372);
        const auto take = [](Passage v) {
            if (v.unported) throw Unmapped{v.unported};
            return v.value;
        };
        auto target = take(thing_at(m, 2, col, row));
        if (!target) target = take(thing_at(m, 3, col, row));
        const bool loop = target && (m.u8(thing(target) + 16, 0x41d3d3) & 1);
        m.w8(t + 85, 0, 0x41d3f3);
        if (loop) m.w32(last, m.u32(t + 4, 0x41d401), 0x41d40f);
        for (unsigned i = 1; i < count; ++i) {
            m.w8(t + 84 + 2 * i, m.u8(route + 4 * i, 0x41d43b), 0x41d444);
            m.w8(t + 85 + 2 * i, m.u8(route + 4 * i + 2, 0x41d44b), 0x41d451);
        }
        m.w8(t + 84 + 2 * count, loop ? 0xfe : 0xff, 0x41d4a6);
        if (loop) take(flag_op(m, t + 16, 0x40000, 1));
        take(flag_op(m, t + 16, 0x20000, 1));
        // 0x41d688 takes EAX actor, plain RET. AND AL,0 at 0x41d6b0
        // always selects 142 for the third pair, including loop routes.
        take(flag_op(m, t + 16, 0x40000, 2));
        take(flag_op(m, t + 16, 0x20000, 2));
        const auto word = [&](unsigned offset) -> unsigned {
            return (m.u8(t + offset, 0x41d6d1) << 8) | m.u8(t + offset + 1, 0x41d6db);
        };
        const std::array<unsigned, 6> words{word(85), word(87), word(89), word(91), word(93), word(95)};
        for (unsigned i = 0; i < words.size(); i += 2)
            waypoint_command(id, 140 + i / 2, words[i], words[i + 1]);
    };
    if (focus <= 2048) send(focus);
    else for (auto n = m.u16(0x4b2640, 0x41d7d9); n; n = m.u16(thing(n) + 69, 0x41d7f8)) send(n);
    m.w8(0x5440e0, 0, 0x41ea65);
}

// 0x48a684, EAX local mode, DX thing, BX 140..142, CX first word,
// second word on the stack, RET 4. Both actor kinds share 140 and 141.
void MainMenu::waypoint_command(unsigned id, unsigned command, unsigned first, unsigned second) {
    auto& m = memory;
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    const auto t = thing(id);
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    const auto slot = m.u16(t + 2, 0x48a7bf);
    const bool unit = m.u8(t + 1, 0x48a7b1) == 2;
    if (unit) {
        const auto u = 0x4ea7a0 + 120 * slot;
        m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
        const auto state = m.u8(u + 21, 0x48a837);
        if (state == 2 || state == 3 || (m.u8(t + 18, 0x48a847) & 32)) return;
    } else if (!m.u8(0x4e9800 + 40 * slot + 21, 0x48d288)) return;
    const auto base = t + 85 + 4 * (command - 140);
    const auto pc = command == 140 ? 0x48b506 : command == 141 ? 0x48b532 : unit ? 0x48b570 : 0x48d381;
    m.w8(base, first >> 8, pc);
    m.w8(base + 1, first, pc);
    m.w8(base + 2, second >> 8, pc);
    m.w8(base + 3, second, pc);
    if (command != 142) return;
    if (const auto r = flag_op(m, t + 16, 0x20000, 1); r.unported) throw Unmapped{r.unported};
    resume_waypoints(id);
}
}  // namespace ww1
