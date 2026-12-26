#include "core/cell_chains.hpp"

#include <vector>

#include "core/pass_maps.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kThingMap = 0x4f1f28, kHouseTypes = 0x4b5e4c, kThingList = 0x4b26d0;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }
std::uint32_t cell(std::uint32_t x, std::uint32_t y) { return kThingMap + y * 0x180 + x * 2; }

struct Chains {
    Memory& m;
    std::span<std::uint8_t> maps;

    std::uint8_t subtype(std::uint32_t t, std::uint32_t at) const { return m.u8(thing(t), at); }
    std::uint8_t type(std::uint32_t t, std::uint32_t at) const { return m.u8(thing(t) + 1, at); }
    std::int16_t x(std::uint32_t t, std::uint32_t at) const { return static_cast<std::int16_t>(m.u16(thing(t) + 4, at)); }
    std::int16_t y(std::uint32_t t, std::uint32_t at) const { return static_cast<std::int16_t>(m.u16(thing(t) + 6, at)); }
    std::uint16_t next(std::uint32_t t, std::uint32_t at) const { return m.u16(thing(t) + 0xe, at); }
    void set_next(std::uint32_t t, std::uint16_t v, std::uint32_t at) { m.w16(thing(t) + 0xe, v, at); }

    // the four refreshes of the cell, in the original's order; `footprints` false skips the last three
    void refresh(std::uint8_t cx, std::uint8_t cy, bool footprints, bool cell_first = true) {
        const auto px = static_cast<std::int16_t>(cx), py = static_cast<std::int16_t>(cy);
        const auto check = [](const Passage& p) {
            if (p.unported) throw Unmapped{p.unported};
        };
        if (cell_first) check(refresh_cell(m, maps, px, py));
        if (!footprints) return;
        check(refresh_footprints(m, maps, FootprintMap::mover_minus6, px, py));
        check(refresh_footprints(m, maps, FootprintMap::mover_minus2, px, py));
        check(refresh_footprints(m, maps, FootprintMap::mover_minus3, px, py));
    }

    bool covers_2x2(std::uint32_t t, std::int32_t cx, std::int32_t cy, std::uint32_t at) const {
        return cx >= x(t, at) && cx < x(t, at) + 2 && cy >= y(t, at) && cy < y(t, at) + 2;
    }

    std::uint32_t in_cell(std::uint32_t t, std::uint8_t cx, std::uint8_t cy) const {
        std::uint16_t p = m.u16(cell(cx, cy), 0x423ced) & 0x7ff;
        for (;;) {  // 0x423cfb; the links after the head are not masked
            const std::uint8_t pt = type(p, 0x423d03);
            if (pt == 0) return 0;
            if (p == t || t == 0xffffffffU) {
                const std::int16_t px = x(p, 0x423d2b), py = y(p, 0x423d34);
                bool covers = false;
                switch (pt) {
                case 1: {  // 0x423da0: the house type's footprint (+8 wide, +7 high)
                    const std::uint32_t house = kHouseTypes + subtype(p, 0x423da9) * 0x18u;
                    covers = px <= cx && px + m.u8(house + 8, 0x423db5) > cx && static_cast<std::int16_t>(cy) >= py &&
                             static_cast<std::int32_t>(cy) < py + m.u8(house + 7, 0x423dd2);
                    break;
                }
                case 3:
                case 4:  // 0x423d56
                    covers = static_cast<std::int16_t>(cx) >= px && cx < px + 2 && static_cast<std::int16_t>(cy) >= py &&
                             cy < py + 2;
                    break;
                case 2:
                case 5:
                case 6:
                case 8:  // 0x423df1
                    covers = static_cast<std::int16_t>(cx) == px && static_cast<std::int16_t>(cy) == py;
                    break;
                default:  // 7
                    break;
                }
                if (covers) return 1;
                if (t != 0xffffffffU) return 0;  // 0x423e12
            }
            p = next(p, 0x423e1f);
        }
    }

    void unlink(std::uint16_t t, std::uint8_t cx, std::uint8_t cy) {
        const std::uint32_t word_at = cell(cx, cy);
        const std::uint16_t word = m.u16(word_at, 0x425418);
        std::uint16_t p = word & 0x7ff;
        if (p == t) {  // 0x425427: the head
            m.w16(word_at, static_cast<std::uint16_t>((word & 0xf800) | (next(t, 0x42543a) & 0x7ff)), 0x425456);
        } else {
            for (;;) {  // 0x42545f: the predecessor, or 0 at the end of the chain
                const std::uint16_t n = next(p, 0x425467);
                if (n == t || p == 0) break;
                p = n;
            }
        }
        set_next(p, next(t, 0x425497), 0x42549e);
        set_next(t, 0, 0x4254c0);
        refresh(cx, cy, true);
    }

    void link(std::uint16_t t, std::uint8_t cx, std::uint8_t cy) {
        const std::uint8_t tt = type(t, 0x42522f);
        const std::uint32_t word_at = cell(cx, cy);
        if (tt == 1 || tt == 3 || tt == 4 || (tt == 5 && subtype(t, 0x42524d) == 5)) {
            const std::uint16_t word = m.u16(word_at, 0x425278);
            std::uint16_t p = word & 0x7ff;
            if (p == 0) {  // 0x425287
                m.w16(word_at, static_cast<std::uint16_t>((word & 0xf800) | (t & 0x7ff)), 0x4252a4);
            } else {
                for (;;) {  // 0x4252b0
                    const std::uint16_t s = next(p, 0x4252b8);
                    if (s == 0) break;
                    const std::uint8_t pt = type(p, 0x4252c4);
                    if (pt == 1 || pt == 3 || pt == 4) break;
                    if (t == s) return;  // 0x4252d9: already there, no refresh
                    p = s;
                }
                set_next(p, t, 0x4252f2);
                if (p == t) rebuild(p, static_cast<std::uint16_t>(x(t, 0x42531b)), static_cast<std::uint16_t>(y(t, 0x425313)));
            }
        } else {  // 0x42532c: first
            const std::uint16_t word = m.u16(word_at, 0x425352);
            set_next(t, word & 0x7ff, 0x425368);
            m.w16(word_at, static_cast<std::uint16_t>((word & 0xf800) | (t & 0x7ff)), 0x425386);
        }
        refresh(cx, cy, false);  // 0x4253aa
        if (type(t, 0x4253b9) == 3 && subtype(t, 0x4253c4) == 3) return;
        refresh(cx, cy, true, false);
    }

    void rebuild(std::uint16_t t, std::uint16_t cx, std::uint16_t cy) {
        std::vector<std::uint16_t> found;  // 0x45ea50 prepends; relinked from the front
        const std::int32_t ux = cx, uy = cy;
        for (std::uint16_t g = m.u16(kThingList, 0x424fbf); g != 0; g = m.u16(thing(g) + 0x4d, 0x425198)) {
            bool include = g == t;
            if (!include) {
                switch (type(g, 0x424fe9)) {
                case 1: {  // 0x4250e4
                    const std::uint32_t house = kHouseTypes + subtype(g, 0x4250fe) * 0x18u;
                    include = ux >= x(g, 0x4250e6) && ux < x(g, 0x4250e6) + m.u8(house + 8, 0x425107) &&
                              uy >= y(g, 0x425114) && uy < y(g, 0x425114) + m.u8(house + 7, 0x425128);
                    break;
                }
                case 2:  // 0x425008: subtype 2 is 2x2, the rest one cell
                    if (subtype(g, 0x425008) == 2) include = covers_2x2(g, ux, uy, 0x425013);
                    else include = ux == x(g, 0x42505e) && uy == y(g, 0x425076);
                    break;
                case 3:
                case 4:  // 0x425091
                    include = covers_2x2(g, ux, uy, 0x42509b);
                    break;
                case 5:
                case 6:
                case 7:
                case 8:  // 0x42513c
                    include = ux == x(g, 0x425146) && uy == y(g, 0x42515a);
                    break;
                default:
                    break;
                }
            }
            if (include) {
                found.insert(found.begin(), g);
                set_next(g, 0, 0x425188);
            }
        }
        const std::uint32_t word_at = kThingMap + static_cast<std::uint32_t>(uy) * 0x180 + static_cast<std::uint32_t>(ux) * 2;
        m.w16(word_at, m.u16(word_at, 0x4251c4) & 0xf800, 0x4251d5);
        for (const std::uint16_t g : found) link(g, static_cast<std::uint8_t>(cx), static_cast<std::uint8_t>(cy));
    }
};

template <typename F>
Passage guarded(F f) {
    try {
        return {f(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace

Passage in_cell(const Memory& memory, std::uint32_t t, std::uint8_t x, std::uint8_t y) {
    // in_cell only reads; Chains wants a mutable Memory for the writers
    return guarded([&] { return Chains{const_cast<Memory&>(memory), {}}.in_cell(t, x, y); });
}

Passage unlink(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    return guarded([&] {
        Chains{memory, maps}.unlink(t, x, y);
        return 0U;
    });
}

Passage link(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    return guarded([&] {
        Chains{memory, maps}.link(t, x, y);
        return 0U;
    });
}

Passage rebuild(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t, std::uint16_t x, std::uint16_t y) {
    return guarded([&] {
        Chains{memory, maps}.rebuild(t, x, y);
        return 0U;
    });
}

}  // namespace ww1
