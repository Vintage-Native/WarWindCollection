#include "core/cars.hpp"
#include "core/main_menu.hpp"
#include "core/boarding.hpp"
#include "core/walk_cost.hpp"
#include "core/unit_route.hpp"

#include <cstdlib>
#include <algorithm>

#include "core/cell_chains.hpp"
#include "core/pass_maps.hpp"
#include "core/things.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kCars = 0x4e9800, kCarTypes = 0x4b4804;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }

template <typename F>
Passage guarded(F f) {
    try {
        return {f(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

void check(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
}

void refresh_all(const Memory& memory, std::span<std::uint8_t> maps, std::int16_t x, std::int16_t y) {
    check(refresh_cell(memory, maps, x, y));                                   // 0x416098
    check(refresh_footprints(memory, maps, FootprintMap::mover_minus6, x, y));  // 0x416150
    check(refresh_footprints(memory, maps, FootprintMap::mover_minus2, x, y));  // 0x4165bc
    check(refresh_footprints(memory, maps, FootprintMap::mover_minus3, x, y));  // 0x416a28
}

}  // namespace

Passage free_car(const Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        std::uint16_t c = 1;  // 0x43c668: tests 1..100, stops with c = 101
        for (std::uint16_t previous = 0; previous < 100; previous = c, ++c)
            if (memory.u16(kCars + c * 0x28u, 0x43c679) == 0) break;
        return memory.u16(kCars + c * 0x28u, 0x43c691) == 0 ? c : 0;
    });
}

Passage free_unit(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        std::uint16_t u = 1;  // 0x42d9da: tests 1..255, stops with u = 256
        for (std::uint16_t previous = 0; previous < 0xff; previous = u, ++u)
            if (memory.u16(kUnits + u * 0x78u, 0x42d9eb) == 0) break;
        if (memory.u16(kUnits + u * 0x78u, 0x42da04) != 0) return 0;
        for (std::uint32_t k = 0; k < 0x78; ++k) memory.w8(kUnits + u * 0x78u + k, 0, 0x42da28);
        return u;
    });
}

// 0x43cd7c, EAX and EDX point to signed x and y, RET. On
// failure both inputs survive and 0x499efa ignores the result.
unsigned vehicle_goal(const Memory& m, unsigned origin) {
    for (auto delta : {0u, 0x10000u, 0x10001u, 1u}) {
        const auto pos = origin + delta;
        const auto x = static_cast<std::int16_t>(pos);
        const auto y = static_cast<std::int16_t>(pos >> 16);
        const auto terrain = m.u16(0x4f1f28 + 384 * y + 2 * x, 0x43cd9b) & 0xf800;
        if (terrain != 0xe000 && terrain != 0xf000) return pos;
    }
    return origin;
}

Passage thing_position(const Memory& memory, std::uint16_t t) {
    return guarded([&]() -> std::uint32_t {
        return memory.u16(thing(t) + 4, 0x424229) | static_cast<std::uint32_t>(memory.u16(thing(t) + 6, 0x424234)) << 16;
    });
}

Passage settle(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t) {
    return guarded([&] {
        if ((memory.u8(thing(t) + 0x10, 0x43fb20) & 2) == 0) {
            check(flag_op(memory, thing(t) + 0x10, 2, 1));
            memory.w8(thing(t) + 9, 0, 0x43fb44);
        }
        const Passage position = thing_position(memory, t);  // 0x43fb51
        check(position);
        const std::uint32_t at = position.value;
        auto x = static_cast<std::int16_t>(at), y = static_cast<std::int16_t>(at >> 16);
        refresh_all(memory, maps, x, y);
        x = static_cast<std::int16_t>(x + 1);  // 0x43fb76
        refresh_all(memory, maps, x, y);
        y = static_cast<std::int16_t>(y + 1);  // 0x43fb9a
        refresh_all(memory, maps, x, y);
        x = static_cast<std::int16_t>(x - 1);  // 0x43fbbf
        refresh_all(memory, maps, x, y);
        return 0U;
    });
}

Passage park_car(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t) {
    return guarded([&] {
        const std::uint32_t car = kCars + memory.u16(thing(t) + 2, 0x43c5a3) * 0x28u;
        memory.w8(car + 0x17, memory.u8(car + 0x15, 0x43c5b7) == 1 ? 2 : 0, 0x43c5c0);
        memory.w8(thing(t) + 8, 0, 0x43c5e0);
        check(settle(memory, maps, t));
        return 0U;
    });
}

Passage make_car(Memory& memory, std::span<std::uint8_t> maps, WatcomRand& rand, std::uint32_t whole,
                 std::uint16_t car) {
    return guarded([&]() -> std::uint32_t {
        const auto t = static_cast<std::uint16_t>(whole);
        const std::uint32_t type = kCarTypes + memory.u8(thing(t), 0x446dea) * 0x1cu;
        memory.w16(thing(t) + 2, car, 0x446e01);
        if (car >= 100) {  // 0x446e1c
            for (std::uint32_t k = 0; k < 0x7c; ++k) memory.w8(thing(t) + k, 0, 0x446e35);
            return 0;
        }
        const std::uint32_t c = kCars + car * 0x28u;
        const auto x = [&](int d, std::uint32_t at) { return static_cast<std::uint8_t>(memory.u8(thing(t) + 4, at) + d); };
        const auto y = [&](int d, std::uint32_t at) { return static_cast<std::uint8_t>(memory.u8(thing(t) + 6, at) + d); };
        check(unlink(memory, maps, t, x(0, 0x446e51), y(0, 0x446e4b)));
        check(unlink(memory, maps, t, x(0, 0x446e68), y(1, 0x446e5c)));
        check(unlink(memory, maps, t, x(1, 0x446e83), y(1, 0x446e77)));
        check(unlink(memory, maps, t, x(1, 0x446e96), y(0, 0x446ea2)));
        check(link(memory, maps, t, x(0, 0x446ebd), y(0, 0x446eb7)));
        check(link(memory, maps, t, x(0, 0x446ed4), y(1, 0x446ec8)));
        check(link(memory, maps, t, x(1, 0x446eef), y(1, 0x446ee3)));
        check(link(memory, maps, t, x(1, 0x446f02), y(0, 0x446f0e)));
        memory.w8(thing(t) + 9, 0, 0x446f1f);
        memory.w32(thing(t) + 0xa, memory.u32(type + 4, 0x446f25), 0x446f2a);
        memory.w32(thing(t) + 0x10, 0, 0x446f30);
        memory.w32(thing(t) + 0x14, 0, 0x446f36);
        memory.w8(thing(t) + 0x18, 0, 0x446f3e);
        memory.w16(thing(t) + 0x19, 0, 0x446f4c);
        if (memory.u8(thing(t), 0x446f46) == 3) check(park_car(memory, maps, t));  // reads the old C.+0x15
        for (std::uint32_t k = 0xc; k < 0x14; k += 2) memory.w16(c + k, 0, 0x446f5f);
        memory.w8(c + 0x14, 0, 0x446f7a);
        memory.w16(c, t, 0x446f7e);
        memory.w8(c + 0x15, memory.u8(type, 0x446f81), 0x446f84);
        if (memory.u8(thing(t), 0x446f94) != 3)
            memory.w8(c + 0x17, static_cast<std::uint8_t>(rand.next() % 7), 0x446faf);  // 0x446f9e
        memory.w32(c + 4, 0, 0x446fbd);
        memory.w32(c + 8, 0, 0x446fc6);
        memory.w8(thing(t) + 8, memory.u8(thing(t), 0x446fcd) == 4 ? 1 : 2, 0x446fda);
        return 1;
    });
}

// 0x43d234, EAX id, EDX first slot, BL X, CL Y, plain RET.
bool MainMenu::release_passengers(unsigned t, unsigned c) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto player = 257u * (m.u8(t + 24, 0x43d256) - 1u);
    for (unsigned seat = c + 12; seat < c + 20; seat += 2) {
        const auto id = m.u16(seat, 0x43d293);
        if (!id) continue;
        // 0x43d2a8 uses the passenger's owner as a thing id for this test.
        const auto a = thing(id);
        const auto owner = m.u8(a + 24, 0x43d2a8);
        const auto state = m.u8(kUnits + 120 * m.u16(thing(owner) + 2, 0x43d2b6) + 21, 0x43d2c5);
        if (state == 2 || state == 3) {
            remove_unit(id);
        } else {
            if (!place_at_exit(m, maps, m.u8(t + 24, 0x43d2f7), id, m.u8(t + 4, 0x43d23e),
                               m.u8(t + 6, 0x43d242), m.u8(c + 23, 0x43cf1b))) break;
            check(flag_op(m, a + 16, 32, 2));
            check(flag_op(m, a + 16, 0x200000, 2));
            check(stow_unit(m, maps, id));
        }
        m.w16(seat, 0, 0x43d353);
    }
    if (m.u8(c + 21, 0x43d36a)) m.w8(t + 8, m.u8(t, 0x43d37a) == 4 ? 1 : 2, 0x43d38c);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x43d397) | 4, 0x43d3a9);
    for (unsigned seat = c + 12; seat < c + 20; seat += 2) {
        if (!m.u16(seat, 0x43d3d9)) continue;
        if (m.u8(c + 21, 0x43d3bc)) m.w8(t + 8, 1, 0x43d3c2);
        return false;
    }
    m.w8(t + 24, 0, 0x43d3e8);
    // Owner zero deliberately indexes the preceding 257-byte record.
    const auto count = player + 0x54413b + m.u8(t, 0x43d3f7);
    m.w8(count, m.u8(count, 0x43d3fd) - 1, 0x43d3fd);
    // Each back link is cleared before the next node or tail reads it.
    for (unsigned offset : {55u, 59u}) {
        const auto head = player + 0x544199 + offset - 55;
        const auto prev = m.u16(t + offset, 0x43d404);
        const auto next = m.u16(t + offset + 2, 0x43d41c);
        if (prev) {
            m.w16(thing(prev) + offset + 2, next, 0x43d423);
            m.w16(t + offset, 0, 0x43d42d);
        } else m.w16(head, next, 0x43d43d);
        const auto back = m.u16(t + offset, 0x43d471);
        if (next) {
            // 0x43d517 reloads +57 even when splicing the second list.
            const auto successor = offset == 55 ? next : m.u16(t + 57, 0x43d517);
            m.w16(thing(successor) + offset, back, 0x43d47a);
            m.w16(t + offset + 2, 0, 0x43d481);
        } else m.w16(head + 2, back, 0x43d49c);
    }
    return true;
}

// 0x42972f -> 0x43e314. EAX thing address, DX id, plain RET.
// Subtype 3 moves on its own two-frame cycle, separate from 0x43e858.
Passage MainMenu::tick_car_three(unsigned id) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    return guarded([&]() -> unsigned {
        const auto t = thing(id), c = kCars + 40 * m.u16(t + 2, 0x43e325);
        const auto flags = m.u8(t + 16, 0x43e335);
        if ((flags & 4) || !m.u8(c + 21, 0x43e347)) return 0;
        const auto phase = m.u8(t + 9, 0x43e35a);
        const auto direction = m.u8(c + 23, 0x43e374);
        const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x424229));
        const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x424234));
        const int dx = static_cast<std::int16_t>(m.u16(0x4b3ac4 + 4 * direction, 0x43e392));
        const int dy = static_cast<std::int16_t>(m.u16(0x4b3ac6 + 4 * direction, 0x43e3a3));
        const auto open = [&] {
            const auto result = footprint_open(m, id, x + dx, y + dy, 0);
            check(result);
            return result.value;
        };
        if (!(flags & 2)) {
            m.w8(t + 8, (m.u8(t + 8, 0x43e62f) + 1) & 1, 0x43e63f);
            if ((m.u8(t + 20, 0x43e63c) & 2) && open()) {
                unit_sound(t, false, 0x800200b8);  // 0x43e685, EAX thing, EDX zero, EBX resource
                check(flag_op(m, t + 20, 2, 2));
                check(settle(m, maps, id));
                check(flag_op(m, t + 16, 64, 2));
                return 0;
            }
            if (m.u8(t + 20, 0x43e6c0) & 1) {
                // Kind 0 expiry. Try the reverse footprint only if forward is blocked.
                const auto reverse = (direction + 4) & 7;
                if (!open()) {
                    const auto back = footprint_open(m, id,
                        x + m.u8(0x4b3ac4 + 4 * reverse, 0x43e71f),
                        y + m.u8(0x4b3ac6 + 4 * reverse, 0x43e70f), 0);
                    check(back);
                    if (!back.value) return 0;
                }
                check(flag_op(m, t + 20, 1, 2));
                check(settle(m, maps, id));
                check(flag_op(m, t + 16, 64, 2));
                // 0x43e793 tests forward again after refreshing the moving footprint.
                if (!open()) {
                    m.w8(c + 23, reverse, 0x43e7a3);
                    m.w8(t + 9, 4 - m.u8(t + 9, 0x43e7a8), 0x43e7ad);
                }
            }
            return 0;
        }
        // 0x43e4b9 and 0x43e5d1 both stop without advancing phase or frame.
        const auto wait_for_path = [&] {
            stop_vehicle(id);
            check(cancel_events(m, id, 0));
            check(add_event(m, id, 112, 0, [](int, unsigned) -> bool { throw Unmapped{0x41094c}; }));
            return 0u;
        };
        if (!phase) {
            const int distance = direction == 2 || direction == 4 ? 2 : 1;
            const int tx = static_cast<std::int16_t>(x + distance * dx);
            const int ty = static_cast<std::int16_t>(y + distance * dy);
            const auto cell = 0x4f1f28 + 2 * (192 * ty + tx);
            for (auto i = m.u16(cell, 0x43e3e5) & 0x7ff; i; i = m.u16(thing(i) + 14, 0x43e482))
                if (m.u8(thing(i) + 1, 0x43e406) == 5 && m.u8(thing(i), 0x43e411) == 5) {
                    release_passengers(t, c);
                    m.w8(c + 23, (direction + 4) & 7, 0x43e442);
                    check(flag_op(m, t + 16, 64, 1));
                    stop_vehicle(id);
                    check(cancel_events(m, id, 1));
                    m.w8(t + 24, 0, 0x43e46c);
                    check(add_event(m, id, 112, 1, [](int, unsigned) -> bool { throw Unmapped{0x41094c}; }));
                    return 0;
                }
            if (!open()) return wait_for_path();
        }
        // 0x4233f0 returns (phase+1)%2. 0x423354 indexes the car period table.
        const auto next = (phase + 1) % 2;
        const bool advance = next == m.u8(0x4b3abc + direction, 0x4233da);
        if (advance && !open()) return wait_for_path();
        m.w8(t + 9, next, 0x43e579);
        m.w8(t + 8, (m.u8(t + 8, 0x43e57c) + 1) & 1, 0x43e58b);
        if (advance) {
            // 0x43b7e0 and 0x43b77c visit columns first, Y in the inner loop.
            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 2; ++row)
                    check(unlink(m, maps, id, x + col, y + row));
            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 2; ++row)
                    check(link(m, maps, id, x + dx + col, y + dy + row));
            m.w16(t + 4, x + dx, 0x43c98a);
            m.w16(t + 6, y + dy, 0x43c996);
        }
        return 0;
    });
}

// 0x43f964, AX vehicle, EDX signed change, plain RET.
bool change_vehicle_hp(Memory& m, unsigned t, unsigned c, unsigned type, int change) {
    if (m.u8(t + 16, 0x43f9b1) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x43f9ba) | 4, 0x43f9ba);
    const int limit = m.u16(type, 0x43f9d0);
    m.w8(c + 21, std::clamp(m.u8(c + 21, 0x43f9c3) + change, 0, limit), 0x43f9eb);
    const auto sub = m.u8(t, 0x43f9f8);
    if (sub == 5) m.w8(t + 8, 2, 0x43fa03);
    else if (sub != 3 && m.u8(t + 24, 0x43fa11)) m.w8(t + 8, 0, 0x43fa1c);
    return m.u8(c + 21, 0x43fa22) == limit;
}

// 0x43e7bc, AX id, plain RET. Signed word comparisons.
int nearest_effect_distance(const Memory& m, unsigned t) {
    int distance = 10;
    for (auto n = m.u16(0x4b4800, 0x43e7cd); n;) {
        const auto other = 0x5044a0 + 124 * n;
        auto delta = [&](unsigned offset) {
            const int a = static_cast<std::int16_t>(m.u16(t + offset, 0x43e7f2));
            const int b = static_cast<std::int16_t>(m.u16(other + offset, 0x43e7ec));
            return static_cast<int>(static_cast<std::int16_t>(std::abs(a - b)));
        };
        distance = std::min(distance, std::max(delta(4), delta(6)));
        n = m.u16(other + 0x35, 0x43e83e);
    }
    return distance;
}

// 0x43fa40, AX vehicle, plain RET. Clear motion before refreshing the four cells.
void stop_vehicle_motion(Memory& m, std::span<std::uint8_t> maps, unsigned id) {
    const auto t = thing(id);
    check(flag_op(m, t + 16, 2, 2));
    const int x = m.u16(t + 4, 0x424229), y = m.u16(t + 6, 0x424234);
    refresh_all(m, maps, x, y);
    refresh_all(m, maps, x + 1, y);
    refresh_all(m, maps, x + 1, y + 1);
    refresh_all(m, maps, x, y + 1);
}

void MainMenu::stop_vehicle(unsigned id) {
    stop_vehicle_motion(memory, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), id);
}

// Append via 0x43c838 (AX vehicle, EDX chain, RET), then 0x43fb08 once.
void MainMenu::start_vehicle_route(unsigned id, std::initializer_list<unsigned> destinations) {
    auto& m = memory;
    const auto c = kCars + 40 * m.u16(thing(id) + 2, 0x43c852);
    for (auto destination : destinations) {
        const auto point = calloc_41056c(m, heap, 12);
        check(point);
        m.w32(point.value, destination, 0);
        install_route(m, heap, c, point.value, 0x43c838);
    }
    check(settle(m, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), id));
}

// 0x43c278, AX vehicle, DX action, plain RET.
void set_vehicle_action(Memory& m, unsigned t, unsigned c, unsigned action) {
    const auto flags = m.u8(t + 17, 0x43c290);
    if (action == 0x72) m.w8(t + 17, flags | 128, 0x43c296);
    else m.w8(t + 17, flags & 127, 0x43c29c);
    m.w8(c + 20, action, 0x43c2c0);
    m.w8(c + 24, action, 0x43c2c7);
}

// 0x43bbe4, AX vehicle, plain RET. This routine also runs directly
// on the last destruction frame, without 0x45a7f4 clearing the owner.
void MainMenu::remove_vehicle(unsigned id) {
    if (!id) return;
    auto& m = memory;
    const auto t = thing(id);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    // 0x43bc17 -> 0x43b7e0, AX id, DL x, BL y, plain RET.
    const unsigned x = m.u8(t + 4, 0x43bc11), y = m.u8(t + 6, 0x43bc0b);
    for (unsigned col = x; col < x + 2; ++col)
        for (unsigned row = y; row < y + 2; ++row)
            check(unlink(m, maps, id, col, row));
    detach_pursuers(id);

    const auto splice = [&](unsigned offset, unsigned site) {
        const auto prev = m.u16(t + offset, site);
        if (prev) m.w16(thing(prev) + offset + 2, m.u16(t + offset + 2, site), site);
        const auto next = m.u16(t + offset + 2, site);
        if (next) m.w16(thing(next) + offset, m.u16(t + offset, site), site);
        m.w16(t + offset + 2, 0, site);
        m.w16(t + offset, 0, site);
    };
    if (const auto owner = m.u8(t + 24, 0x43bc25)) {
        const auto head = 0x54419d + 257 * (owner - 1);
        if (m.u16(head, 0x43bc3d) == id) m.w16(head, m.u16(t + 61, 0x43bc46), 0x43bc4d);
        if (m.u16(head + 2, 0x43bc5c) == id) m.w16(head + 2, m.u16(t + 59, 0x43bc71), 0x43bc79);
        splice(59, 0x43bc93);
    }
    if (m.u16(0x4b26d0, 0x43bd16) == id) m.w16(0x4b26d0, m.u16(t + 77, 0x43bd2e), 0x43bd36);
    splice(75, 0x43bd4f);
    splice(71, 0x43bdd0);
    const auto car = kCars + 40 * m.u16(t + 2, 0x43be59);
    for (unsigned i = 0; i < 40; i += 4) m.w32(car + i, 0, 0x43be8f);
    for (unsigned i = 0; i < 124; i += 4) m.w32(t + i, 0, 0x43beab);
}

// 0x45a7f4, AX vehicle, plain RET.
void MainMenu::destroy_vehicle(unsigned id) {
    auto& m = memory;
    const auto t = thing(id), c = kCars + 40 * m.u16(t + 2, 0x45a819);
    clear_unit_command(id);
    if (m.u16(0x4b274c, 0x45a837) == id) m.w16(0x4b274c, 0, 0x45a845);
    set_vehicle_action(m, t, c, 0);
    m.w8(t + 37, 0, 0x45a863);
    stop_vehicle(id);
    m.w32(c + 32, 0, 0x45a883);
    m.w16(c + 28, 255, 0x45a88f);
    m.w16(c + 30, 255, 0x45a897);
    replace_route(m, heap, c, 0);
    if (m.u8(t, 0x45a8a9) == 3) m.w8(t + 8, 9, 0x45a8b2);
    else m.w8(t + 8, 20, 0x45a8b8);
    cancel_route_request(m, heap, id);
    for (unsigned seat = c + 12; seat < c + 20; seat += 2) {
        const auto passenger = m.u16(seat, 0x45a8d4);
        if (!passenger) continue;
        const auto order = kUnits + 120 * m.u16(thing(passenger) + 2, 0x45a8db) + 97;
        if (m.u32(order, 0x45a8ea) == 22) m.w32(order, 0, 0x45a8f5);
    }
    release_passengers(t, c);
    const auto subtype = m.u8(t, 0x45a936);
    unit_sound(t, false, 0x800200b4u + (subtype == 5 ? 3 : subtype));
    if (m.u8(t + 27, 0x45a967)) remove_spell(id);
    for (unsigned seat = c + 12; seat < c + 20; seat += 2) {
        const auto passenger = m.u16(seat, 0x45a97d);
        if (!passenger) continue;
        begin_death(passenger, true);
        remove_unit(m.u16(seat, 0x45a997));
        m.w16(seat, 0, 0x45a9a0);
    }
    check(change_owner(m, id, int(m.u8(t + 24, 0x45a9b4)) - 1, -1));
    m.w8(t + 24, 0, 0x45a9c7);
    m.w8(c + 21, 0, 0x45a9cd);
    detach_pursuers(id);
    if (m.u8(t, 0x45a9d6) == 4) {
        const auto level = 0x4b2774 + 44 * m.u8(0x544122, 0x45a9dd) + 4 * m.u32(0x4b66e8, 0x45a9ec);
        if (m.u32(level, 0x45a9fa) == 19)
            loss_command(m, m.u8(0x4b342c, 0x45aa14));  // 0x45aa1a, local seat regardless of owner.
    }
}

// 0x43e9e5..0x43f0ef. A false result exits the whole tick after a lethal hit.
bool MainMenu::move_vehicle(unsigned id, unsigned t, unsigned c) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto phase = m.u8(t + 9, 0x43e9e5);
    const auto animate = [&] {
        if (m.u8(t, 0x43f0bf)) m.w8(t + 9, (phase + 1) & 1, 0x43f0dc);
        m.w8(t + 8, (m.u8(t + 8, 0x43f0df) + 1) & 1, 0x43f0ec);
    };
    if (phase) {
        animate();
        return true;
    }
    const int distance = nearest_effect_distance(m, t);
    bool advance = true;
    if (distance && distance <= 5) {
        m.w8(t + 17, m.u8(t + 17, 0x43ea0c) | 64, 0x43ea18);
        if (distance <= 2) stop_vehicle(id);
        advance = distance > 2 && static_cast<std::int32_t>(m.u32(0x542530, 0x43ea28)) % 6 == 0;
    }
    const auto x = m.u16(t + 4, 0x43ea56), y = m.u16(t + 6, 0x43ea53);
    const auto tile = thing_at(m, 5, x, y);
    check(tile);
    if (tile.value) {
        const auto a = thing(tile.value);
        const auto sub = m.u8(a, 0x43ea7a);
        if (m.u8(a + 24, 0x43ea83) != m.u8(t + 24, 0x43ea89)) {
            if (!sub && !m.u8(a + 8, 0x43ea8e)) {
                trigger_trap(tile.value, id);
                if (!m.u8(c + 21, 0x43eaae)) return false;
            } else if (sub == 2 && !(m.u8(0x542530, 0x43eadb) & 3)) {
                apply_hit(tile.value, id, -(static_cast<int>(rng.next()) % 6 + 2));
            }
        }
    }
    const unsigned here = m.u32(t + 4, 0x424229);
    const auto point = m.u32(c + 4, 0x43c8d4);
    if (!point) {
        const auto state = m.u8(c + 20, 0x43eb37);
        if (!state && (m.u8(t + 18, 0x43eb3d) & 2)) {
            resume_waypoints(id);
            return true;
        }
        if (state == 1 || state == 0x72) vehicle_pursuit(id, t, c);
        if (state == 18) {
            // 0x43e27a issues command 87 without the selection splice at
            // 0x41cb5c. Only an empty vehicle loses the visibility bit.
            command_87(id);
            if (release_passengers(t, c)) check(flag_op(m, t + 16, 0x80000000, 2));
            set_vehicle_action(m, t, c, 0);
            m.w16(c + 2, 0, 0x43e2fb);
            m.w8(t + 37, 0, 0x43e303);
        }
        stop_vehicle(id);
        return true;
    }
    if (!advance) return true;
    const auto goal = m.u32(point, 0x43c8de);
    const auto pop = [&] {
        // 0x43c7d4, EAX thing pointer, RET.
        const auto next = m.u32(point + 8, 0x43c800);
        m.w32(c + 4, next, 0x43c803);
        if (!next) m.w32(c + 8, 0, 0x43c80a);
        else if (m.u32(m.u32(c + 8, 0x43c7f0), 0x43c80f) == m.u32(next, 0x43c812)) {
            m.w16(c + 28, 255, 0x43c821);
            m.w16(c + 30, 255, 0x43c827);
        }
        check(free_4105a8(heap, point));
    };
    if (goal == here) {
        pop();
        return true;
    }
    const auto dir = direction_to(here, goal);
    m.w8(c + 23, dir, 0x43ebac);
    auto nx = static_cast<std::uint16_t>(x + m.u16(0x4b3ac4 + 4 * dir, 0x43ebbf));
    auto ny = static_cast<std::uint16_t>(y + m.u16(0x4b3ac6 + 4 * dir, 0x43ebdf));
    const auto open = footprint_open(m, id, nx, ny, 0);
    check(open);
    if (!open.value) {
        // 0x43ec47..0x43ec98 collects all four before masking out self.
        unsigned occupants[] = {moving_occupant(m, nx, ny), moving_occupant(m, nx + 1, ny),
                                moving_occupant(m, nx + 1, ny + 1), moving_occupant(m, nx, ny + 1)};
        bool occupied = false;
        for (auto other : occupants) {
            if (!other || other == id) continue;
            occupied = true;
            const auto a = thing(other);
            if (m.u8(a + 1, 0x43edfe) == 3) {
                // 0x43ee81 stops this vehicle and leaves its waypoint for the retry.
                stop_vehicle(id);
                delay_walk(m, id, 6);
                break;
            }
            const auto u = kUnits + 120 * m.u16(a + 2, 0x43ee09);
            if (!(m.u8(u + 37, 0x43ee18) & 32)) {
                delay_walk(m, other, 20);
                check(stow_unit(m, maps, other));
            }
        }
        if (!occupied) {
            pop();
            const auto next = m.u32(c + 4, 0x43c8d4);
            if (!next && goal == (unsigned(nx) | (unsigned(ny) << 16))) {
                stop_vehicle(id);
                return true;
            }
            // 0x43ecd9 retries the surviving head by prepending a route.
            // 0x43ed5b retries the discarded destination by replacing the list.
            const auto target = next ? m.u32(next, 0x43c8de) : goal;
            m.w16(c + 28, target, next ? 0x43ecea : 0x43ed71);
            m.w16(c + 30, target >> 16, next ? 0x43ecf2 : 0x43ed97);
            const auto route = unit_route(m, heap, id, here, target, next ? 0x43c740 : 0x43c6a4, maps);
            check(route);
            if (route.value) {
                if (const auto head = m.u32(c + 4, 0x43c8d4))
                    m.w8(c + 23, direction_to(here, m.u32(head, 0x43c8de)), next ? 0x43ed39 : 0x43edd9);
            }
        } else if (!(m.u8(t + 20, 0x43eee8) & 1)) {
            const auto retry = retry_unit_route(m, heap, id, maps);
            check(retry);
            if (!retry.value) {
                stop_vehicle(id);
                delay_walk(m, id, 6);
            }
        }
        if (!(m.u8(t + 16, 0x43ef5a) & 2)) return true;
    }
    // 0x43ef86 uses the unit table with the vehicle slot index.
    const auto facing = m.u8(kUnits + 120 * m.u16(t + 2, 0x43ef70) + 20, 0x43ef86);
    const bool commit = m.u8(0x4b3abc + facing, 0x4233da) == 1;
    if (commit) {
        // 0x43efa2 reloads position and heading after the route callback.
        const auto heading = m.u8(c + 23, 0x43efad);
        nx = m.u16(t + 4, 0x424229) + m.u16(0x4b3ac4 + 4 * heading, 0x43efb4);
        ny = m.u16(t + 6, 0x424234) + m.u16(0x4b3ac6 + 4 * heading, 0x43efd7);
        const auto again = footprint_open(m, id, nx, ny, 0);
        check(again);
        if (!again.value) {
            // 0x43fbec, AX id, DL x, BL y, plain RET. Moving occupants count as open.
            unsigned count = 4;
            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 2; ++row) {
                    const int cx = std::uint8_t(nx) + col, cy = std::uint8_t(ny) + row;
                    const auto cell = passable(m, id, cx, cy, 0);
                    check(cell);
                    if (!cell.value && !moving_occupant(m, cx, cy)) --count;
                }
            if (count < (m.u8(t, 0x43fca9) == 1 ? 2u : 4u)) stop_vehicle(id);
            return true;
        }
    }
    animate();
    if (commit) {
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 2; ++row) check(unlink(m, maps, id, x + col, y + row));
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 2; ++row) check(link(m, maps, id, nx + col, ny + row));
        m.w16(t + 4, nx, 0x43c98a);
        m.w16(t + 6, ny, 0x43c996);
    }
    return true;
}


// 0x43e858, EAX thing address, DX id, RET.
Passage MainMenu::tick_car(unsigned id) {
    auto& m = memory;
    return guarded([&]() -> unsigned {
        const auto t = thing(id), c = kCars + 40 * m.u16(t + 2, 0x43e866);
        check(flag_op(m, t + 16, 0x2000, 2));
        const auto state = m.u8(c + 20, 0x43e8d2);
        const bool tenth = static_cast<int>(m.u32(0x542530, 0x43e8bb)) % 10 == 0;
        if (state == 2) {
            if (m.u8(t + 8, 0x43e8dd)) set_vehicle_action(m, t, c, 3);
            else if (tenth) m.w8(t + 8, 1, 0x43e8f0);
        } else if (state == 3 && tenth) {
            remove_vehicle(id);  // 0x43e911
            return 0;
        }
        if ((m.u8(t + 16, 0x43e91b) & 4) || (m.u8(t + 20, 0x43e934) & 1)) return 0;
        m.w8(t + 17, m.u8(t + 17, 0x43e941) & ~64, 0x43e941);
        if (!m.u8(c + 21, 0x43e949)) {
            const auto subtype = m.u8(t, 0x43e975);
            if (subtype == 3) {
                m.w8(t + 8, 9, 0x43e97c);
            } else if (subtype == 5) {
                if (state != 2 && state != 3) remove_vehicle(id);  // 0x43e9cd
            } else {
                m.w8(t + 8, 20, 0x43e98e);
                m.w8(t + 24, 0, 0x43e992);
            }
            return 0;
        }
        if (m.u8(t + 22, 0x43e950) & 64) {
            check(flag_op(m, t + 20, 0x400000, 2));
            remove_spell(id);
        }
        if ((m.u8(t + 16, 0x43e9db) & 2) && !move_vehicle(id, t, c)) return 0;
        if (!(m.u8(t + 16, 0x43f0ef) & 2) || !m.u8(t + 9, 0x43f0f5)) {
            const auto action = m.u8(c + 20, 0x43f109);
            if (action == 1 || action == 0x72) {
                vehicle_pursuit(id, t, c);
                if (!m.u8(c + 21, 0x43f126)) return 0;
            } else if (m.u32(c + 8, 0x43f12e) && !(m.u8(t + 20, 0x43f143) & 1)) {
                check(cancel_events(m, id, 0));
                check(flag_op(m, t + 20, 1, 2));
                check(settle(m, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), id));
            }
        }
        if (const auto order = m.u32(c + 32, 0x43f184)) {
            if (order == 5) {
                if (!(m.u8(t + 16, 0x4995c5) & 4)) ai_route_order(id, order);
            } else if (order == 11) vehicle_fixed_order(t, id);
            else throw Unmapped{0x4995ac};
        }
        return 0;
    });
}

}  // namespace ww1
