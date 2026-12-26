#include "core/walk_cost.hpp"

#include <bit>
#include <cmath>

#include "core/mission_start.hpp"
#include "core/pass_maps.hpp"
#include "core/things.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kCars = 0x4e9800, kThingMap = 0x4f1f28;
constexpr std::uint32_t kSteps = 0x4b3ac4, kScale = 0x4b1944;

std::uint32_t value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

std::int16_t px(std::uint32_t p) { return static_cast<std::int16_t>(p); }
std::int16_t py(std::uint32_t p) { return static_cast<std::int16_t>(p >> 16); }
std::uint32_t pack(std::uint16_t x, std::uint16_t y) { return x | static_cast<std::uint32_t>(y) << 16; }

std::int32_t div(std::int32_t a, std::int32_t b) { return a / b; }  // cdq; idiv, and the sar/sbb idioms

std::int32_t scaled_distance(const Memory& m, std::uint32_t p0, std::uint32_t p1, unsigned address, unsigned pc) {
    const std::int32_t dx = px(p0) - px(p1), dy = py(p0) - py(p1);
    const std::int32_t d2 = static_cast<std::int32_t>(static_cast<std::uint32_t>(dx * dx) + static_cast<std::uint32_t>(dy * dy));
    const double scale = std::bit_cast<double>(static_cast<std::uint64_t>(m.u32(address, pc)) |
                                               static_cast<std::uint64_t>(m.u32(address + 4, pc)) << 32);
    const double v = std::trunc(std::fabs(std::sqrt(static_cast<double>(d2))) * scale);  // 0x49b764: chop
    return v >= -2147483648.0 && v < 2147483648.0 ? static_cast<std::int32_t>(v)
                                                 : static_cast<std::int32_t>(0x80000000u);
}

std::uint32_t cost(const Memory& m, std::uint32_t p0, std::uint32_t p1, std::uint32_t mover) {
    std::int32_t c = scaled_distance(m, p0, p1, kScale, 0x47d537);
    std::uint32_t unit = 0, car = 0;
    if (static_cast<std::int32_t>(mover) > 0) {
        const std::uint32_t T = kThings + 0x7cu * mover;
        const std::uint8_t kind = m.u8(T + 1, 0x47d568);
        if (kind == 2) unit = kUnits + 0x78u * m.u16(T + 2, 0x47d57c);
        else if (kind == 3) car = kCars + 0x28u * m.u16(T + 2, 0x47d59b);
        else return 0;
    }
    const auto x0 = static_cast<std::uint16_t>(p0), y0 = static_cast<std::uint16_t>(p0 >> 16);
    const auto race = [&](std::uint32_t at) {
        const Passage r = race_of(m, static_cast<std::uint16_t>(mover));
        if (r.unported) throw Unmapped{r.unported ? r.unported : at};
        return static_cast<std::int32_t>(r.value);
    };
    if (value(open_ground(m, x0, y0)) != 0) {  // 0x47d5e2
        if (unit != 0) {
            if (race(0x47d5fe) == 2) return static_cast<std::uint32_t>(c);
            const std::uint8_t move = m.u8(unit + 0x1d, 0x47d60c);
            if (move == 5 || move == 6) return static_cast<std::uint32_t>(div(3 * c, 2));
            if (move == 7 || move == 8) return static_cast<std::uint32_t>(2 * c);
            if (move < 9) return static_cast<std::uint32_t>(c);
            return static_cast<std::uint32_t>(div(5 * c, 3));
        }
        if (car == 0) return static_cast<std::uint32_t>(2 * c);
        return static_cast<std::uint32_t>(div(5 * c, 3));
    }
    if (value(middle_ground(m, x0, y0)) != 0) {  // 0x47d696
        const std::int32_t q = div(5 * c, 4);
        if (unit != 0) {
            if (race(0x47d6ca) == 2) return static_cast<std::uint32_t>(c);
            const std::uint8_t move = m.u8(unit + 0x1d, 0x47d6d8);
            if (move == 5 || move == 6) return static_cast<std::uint32_t>(div(3 * c, 2));
            if (move == 7 || move == 8) return static_cast<std::uint32_t>(div(4 * c, 3));
            if (move < 9) return static_cast<std::uint32_t>(c);
            return static_cast<std::uint32_t>(q);
        }
        if (car != 0) return static_cast<std::uint32_t>(q);
        return static_cast<std::uint32_t>(div(4 * c, 3));
    }
    const auto at = [&](std::uint32_t p) {
        return static_cast<std::uint16_t>(
            value(thing_at(m, 5, static_cast<std::uint8_t>(p), static_cast<std::uint8_t>(p >> 16))));
    };
    if (const std::uint16_t s = at(p1)) {  // 0x47d77c: the type-5 thing at p1
        const std::uint8_t sub = m.u8(kThings + 0x7cu * s, 0x47d79d);
        if (sub == 4) {
            if (unit != 0) {
                const std::uint8_t move = m.u8(unit + 0x1d, 0x47d7ba);
                if (move < 5) c = div(c, 2);
                else if (move < 7) c = div(3 * c, 5);
                else if (move < 9) c = div(4 * c, 5);
            } else if (car == 0) {
                c = div(3 * c, 5);
            }
        } else if (sub == 3 && unit == 0 && car == 0) {
            c = div(3 * c, 4);
        }
    }
    if (const std::uint16_t s = at(p0)) {  // 0x47d817: the type-5 thing at p0
        const std::uint32_t T = kThings + 0x7cu * s;
        const std::uint8_t sub = m.u8(T, 0x47d82d);
        if (sub == 2) return static_cast<std::uint32_t>(400 * c);
        if (sub == 0 && static_cast<std::int32_t>(mover) > 0 &&
            m.u8(T + 0x18, 0x47d863) == m.u8(kThings + 0x7cu * mover + 0x18, 0x47d869))
            return static_cast<std::uint32_t>(300 * c);
    }
    return static_cast<std::uint32_t>(c);
}

bool passable_(const Memory& m, std::int16_t mover, std::uint32_t point, std::uint8_t flag) {
    const std::uint32_t T = kThings + static_cast<std::uint32_t>(0x7c * static_cast<std::int32_t>(mover));
    const std::uint8_t kind = m.u8(T + 1, 0x482039);
    if (kind == 3 || (kind == 2 && m.u8(T, 0x482069) == 4))
        return value(footprint_open(m, mover, static_cast<std::uint8_t>(point), static_cast<std::uint8_t>(point >> 16), flag)) != 0;
    return value(passable(m, mover, px(point), py(point), flag)) != 0;
}

}  // namespace

// 0x47d490 uses a different scale from the terrain-adjusted step cost.
std::int32_t route_distance(const Memory& m, std::uint32_t from, std::uint32_t to) {
    return scaled_distance(m, from, to, 0x4b193c, 0x47d4d2);
}

std::uint8_t direction_to(std::uint32_t a, std::uint32_t b) {
    const std::int16_t ax = px(a), ay = py(a), bx = px(b), by = py(b);
    if (ax == bx && ay > by) return 0;
    if (ax < bx && ay > by) return 1;
    if (ax < bx && ay == by) return 2;
    if (ax < bx && ay < by) return 3;
    if (ax == bx && ay < by) return 4;
    if (ax > bx && ay < by) return 5;
    if (ax > bx && ay == by) return 6;
    if (ax > bx && ay > by) return 7;
    return 0;
}

Passage middle_ground(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    try {
        const auto code = [&](std::uint32_t at) { return memory.u16(kThingMap + 0x180u * y + 2u * x, at) & 0xf800; };
        const std::uint32_t a = code(0x424eae);
        if (a >= 0x1000 && a <= 0x2800) return {1, 0};
        const std::uint32_t b = code(0x424ee0);
        return {b >= 0x4000 && b <= 0x5800 ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage passable_for(const Memory& memory, std::int16_t mover, std::uint32_t point, std::uint8_t flag) {
    try {
        return {passable_(memory, mover, point, flag) ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage step_cost(const Memory& memory, std::uint32_t p0, std::uint32_t p1, std::uint32_t mover) {
    try {
        return {cost(memory, p0, p1, mover), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage walk_cost(const Memory& memory, std::uint32_t mover, std::uint32_t from, std::uint32_t to) {
    try {
        const auto step = [&](std::uint32_t p, std::uint8_t d) {
            return pack(static_cast<std::uint16_t>(p + memory.u16(kSteps + 4u * d, 0x4820c9)),
                        static_cast<std::uint16_t>((p >> 16) + memory.u16(kSteps + 4u * d + 2, 0x4820d1)));
        };
        std::uint32_t cur = from, next = step(cur, direction_to(cur, to)), sum = 0;
        for (;;) {  // 0x4820eb
            if (!passable_(memory, static_cast<std::int16_t>(mover), next, 1)) return {0, 0};
            sum += cost(memory, cur, next, mover);
            if (static_cast<std::uint16_t>(next) == static_cast<std::uint16_t>(to) && (next >> 16) == (to >> 16))
                return {sum, 0};
            const std::uint8_t d = direction_to(next, to);
            cur = next;
            next = step(cur, d);
        }
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
