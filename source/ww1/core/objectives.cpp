#include "core/objectives.hpp"
#include "core/things.hpp"
#include "core/carry_over.hpp"
#include <cstdlib>

namespace ww1 {
namespace {
unsigned take(Passage p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

unsigned thing(unsigned id) { return 0x5044a0 + 124 * id; }
unsigned unit(const Memory& m, unsigned t) { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x45883e); }
unsigned cargo(const Memory& m, unsigned t) { return 0x4e980c + 40 * m.u16(t + 2, 0x458757); }
int coord(const Memory& m, unsigned a) { return static_cast<std::int16_t>(m.u16(a, 0x458b4e)); }

// 0x458738, AX thing, plain RET. Search all four slots of each vehicle.
bool aboard(const Memory& m, unsigned id) {
    for (auto n = m.u16(0x4b26d0, 0x458740); n; n = m.u16(thing(n) + 77, 0x458791)) {
        const auto t = thing(n);
        if (m.u8(t + 1, 0x45874e) != 3) continue;
        const auto slots = cargo(m, t);
        for (unsigned i = 0; i < 4; ++i)
            if (m.u16(slots + 2 * i, 0x45876d) == id) return true;
    }
    return false;
}

// 0x4587a8, AX race, DX player, plain RET. The first qualifying
// opponent clears ECX and returns immediately.
bool eliminated(const Memory& m, unsigned race, unsigned player) {
    for (auto n = m.u16(0x4b26d0, 0x4587b7); n; n = m.u16(thing(n) + 77, 0x45886f)) {
        const auto t = thing(n);
        if (m.u8(t + 1, 0x4587d1) != 2 || take(race_of(m, n)) != race) continue;
        const auto owner = m.u8(t + 24, 0x4587f6);
        if (owner == player || owner < 1 || owner > 8) continue;
        const auto flags = m.u8(t + 16, 0x458818);
        if (!(flags & 128)) continue;
        if (flags & 32) {
            if (!aboard(m, n)) continue;
        } else if (m.u8(unit(m, t) + 30, 0x458848) == 4 && !(m.u8(t + 17, 0x458851) & 16)) {
            continue;
        }
        return false;
    }
    return true;
}

// 0x458d9d. Item types 5 and 6 share the same subtype test. Slot
// indices, including zero, are followed before comparing the subtype.
unsigned contribution(const Memory& m, unsigned t, unsigned type, unsigned sub) {
    const auto kind = m.u8(t + 1, 0x458dcf);
    if (type == 3) return kind == 3 && m.u8(t, 0x458ddc) == sub;
    const bool items = type == 5 || type == 6;
    if (type != 2 && !items) return 0;
    if ((items ? kind == 5 || kind == 6 : kind == 2) && m.u8(t, 0x458dfa) == sub) return 1;
    const auto held = [&](unsigned holder) {
        const auto u = unit(m, holder);
        unsigned count = m.u8(thing(m.u16(u + 22, 0x458e96)), 0x458ea0) == sub;
        return count + (m.u8(thing(m.u16(u + 24, 0x458ec5)), 0x458ed5) == sub);
    };
    if (items && kind == 2) return held(t);
    if (kind != 3) return 0;
    const auto slots = cargo(m, t);
    unsigned count = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const auto occupant = thing(m.u16(slots + 2 * i, 0x458e2f));
        count += items ? held(occupant) : m.u8(occupant, 0x458e39) == sub;
    }
    return count;
}

bool area_met(const Memory& m, unsigned record) {
    int x = -50, y = -50;
    if (m.u8(record + 37, 0x458c06)) {
        y = coord(m, 0x5440f6);
        x = coord(m, 0x5440f4);
    } else {
        for (auto n = m.u16(0x4b26d0, 0x458c2d); n; n = m.u16(thing(n) + 77, 0x458cdd)) {
            const auto t = thing(n);
            const auto kind = m.u8(t + 1, 0x458c51);
            if (kind != m.u16(record + 32, 0x458c4d)) continue;
            const auto sub = m.u8(t, 0x458c66);
            if (sub != m.u16(record + 34, 0x458c62)) continue;
            y = coord(m, t + 6);
            x = coord(m, t + 4);
            if (kind == 1) {
                y += m.u8(0x4b5e53 + 24 * sub, 0x458ca9) / 2;
                x += m.u8(0x4b5e54 + 24 * sub, 0x458cbe) / 2;
            }
            break;
        }
    }
    const int radius = m.u8(record + 38, 0x458cfb);
    unsigned count = 0;
    for (int row = y + radius; row > y - radius; --row) {
        if (row < 0 || row > 191) continue;
        for (int col = x + radius; col > x - radius; --col) {
            if (col < 0 || col > 191) continue;
            const auto cell = m.u16(0x4f1f28 + 2 * (192 * row + col), 0x458d7f);
            for (unsigned n = cell & 2047; n; n = m.u16(thing(n) + 14, 0x458f8a))
                count += contribution(m, thing(n), m.u8(record + 30, 0x458d96), m.u8(record + 31, 0x458e00));
        }
    }
    return count >= m.u8(record + 36, 0x458fbd);
}

// 0x45890c, AX zero-based player, plain RET.
bool evaluate(Memory& m, unsigned index, std::span<std::uint8_t> maps, ObjectiveTrace* trace,
              const ObjectiveActions& actions) {
    const auto mission = m.u32(0x4b66e8, 0x458939);
    const auto r = 0x4b66f4 + 42 * (10 * m.u8(0x4b342e, 0x45891b) + mission);
    const auto p = 0x544122 + 257 * index;
    const auto leader = m.u16(p + 112, 0x458963);
    const int race = static_cast<std::int16_t>(take(race_of(m, leader)));
    if (m.u32(p + 2, 0x458974) < m.u32(r, 0x45897a)) return false;
    for (unsigned i = 0; i < 6; ++i)
        if (m.u8(p + 18 + i, 0x458996) < m.u8(r + 4 + i, 0x45899d)) return false;
    for (unsigned i = 0; i < 3; ++i) {
        const auto target = m.u8(r + 10 + i, 0x4589be);
        if (target == 255) continue;
        const bool gone = eliminated(m, target, index + 1);
        if (trace) trace->races.push_back({target, index + 1, gone});
        if (!gone) return false;
    }
    for (unsigned i = 0; i < 10; ++i)
        if (m.u8(p + 43 + 10 * race + i, 0x4589ff) < m.u8(r + 13 + i, 0x458a06)) return false;
    for (auto n = m.u16(0x4b26d0, 0x458a20); n; n = m.u16(thing(n) + 77, 0x458b0a)) {
        const auto t = thing(n);
        for (unsigned off : {23, 25, 27}) {
            if (m.u8(t + 1, 0x458a35) != m.u8(r + off, 0x458a32) ||
                m.u8(t, 0x458a3d) != m.u8(r + off + 1, 0x458a43)) continue;
            if (!(m.u8(t + 16, 0x458a48) & 32) || aboard(m, n)) return false;
        }
    }
    if (m.u8(r + 29, 0x458b1d) &&
        (std::abs(coord(m, thing(leader) + 4) - coord(m, 0x5440f4)) > 2 ||
         std::abs(coord(m, thing(leader) + 6) - coord(m, 0x5440f6)) > 2)) return false;
    const bool local = index + 1 == m.u8(0x4b342c, 0x458ba2);
    if (local && m.u8(r + 39, 0x458bb1) != 255 &&
        coord(m, p + 108) - coord(m, p + 110) > m.u8(r + 39, 0x458bd6)) {
        // 0x458ba7 leaves the zero-based index in DX through 0x458beb.
        loss_command(m, index);
        return false;
    }
    if (m.u8(r + 30, 0x458bfc) != 255 && !area_met(m, r)) return false;
    const auto edge = m.u8(r + 40, 0x458fd0);
    if (edge != 255) {
        for (unsigned i = 0; i < 192; ++i) {
            const auto occupied = [&](unsigned x, unsigned y) {
                const auto id = take(thing_at(m, 2, x, y));
                return id && take(race_of(m, id)) == edge;
            };
            // 0x423ecd rejects flag 0x20 before returning the id. The race
            // lookup leaves it clear, so all four 0x20 tests (0x45905c,
            // 0x459180, 0x4592a1, 0x4593cb) exit before any penalty.
            if (occupied(i, 191) || occupied(i, 0) || occupied(0, i) || occupied(191, i))
                return false;
        }
    }
    if (m.u8(r + 41, 0x459491) != 255) {
        for (auto n = m.u16(0x4b26d0, 0x459499); n; n = m.u16(thing(n) + 77, 0x4594db)) {
            const auto t = thing(n);
            if (!m.u8(t + 1, 0x4594a7)) continue;
            const auto owner = m.u8(t + 24, 0x4594b0);
            if ((owner == 9 || owner == 10) && !(m.u8(t + 16, 0x4594c3) & 32)) return false;
        }
    }
    if (local) {
        const auto level = m.u32(0x4b2774 + 44 * m.u8(0x544122, 0x459503) + 4 * mission, 0x459520);
        if (level == 28) {
            // 0x45952e..0x45958e counts the first unit per cell, regardless of owner.
            unsigned count = 0;
            for (unsigned y = 29; y <= 37; ++y)
                for (unsigned x = 62; x <= 70; ++x) {
                    const auto id = take(thing_at(m, 2, x, y));
                    if (id && m.u8(thing(id), 0x459568) == 0x33) ++count;
                }
            if (count != 9) return false;
            if (!actions.sequence) throw Unmapped{0x41ae64};
            actions.sequence();
        }
        if (level == 7) {
            // 0x422fe0 scans the entire thing list, irrespective of owner.
            for (auto n = m.u16(0x4b26d0, 0x422fe3); n; n = m.u16(thing(n) + 77, 0x42300c))
                if (m.u8(thing(n) + 1, 0x422ff0) == 2 && m.u8(thing(n), 0x422ff9) == 54) return false;
            // 0x423040 compares a signed, rounded three-quarter count.
            const auto destroyed = coord(m, p + 14);
            const auto remaining = coord(m, p + 110);
            if ((75 * destroyed + 50) / 100 >= remaining) {
                // 0x42308d selects the low eleven bits at (131,123).
                // BX stays fixed. 0x423097 rechecks that slot, even on a stack.
                const auto occupant = m.u16(0x4fd8ae, 0x42308d) & 0x7ff;
                while (const auto kind = m.u8(thing(occupant) + 1, 0x42309f)) {
                    if (!actions.remove) throw Unmapped{0x4230b6};
                    actions.remove(occupant, kind);
                }
                // 0x42310c -> 0x42c75c, AL subtype, DL kind, BX word, CL X,
                // stack Y, state and owner. Callee pops the three dwords.
                const auto t = thing(take(create_thing(m, maps, 54, 2, 0, 131, 123, 0, 2)));
                m.w32(t + 16, m.u32(t + 16, 0x423127) | 0x80000080, 0x423133);
                m.w8(t + 8, 0, 0x423137);
                const auto u = unit(m, t);
                const auto player = m.u8(0x4b342c, 0x42315b);
                m.w32(u + 97, 3, 0x423154);
                m.w32(u + 101, player, 0x423161);
                const auto source = thing(m.u16(0x544192 + 257 * (player - 1), 0x423174));
                m.w32(0x596763 + 4 * player, 192 * coord(m, source + 6) + coord(m, source + 4), 0x4231a9);
                return false;
            }
        }
    }
    return true;
}
}  // namespace

// Local command 127, 0x48a9bb -> 0x415c98 (AX player, EDX zero, RET).
void loss_command(Memory& m, unsigned player) {
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    if (m.u32(0x4b66ec, 0x415c9c) == 1) throw Unmapped{0x415ca9};
    if (player == m.u8(0x4b342c, 0x415db8)) {
        m.w16(0x4b2750, 1, 0x415dc1);
    } else if (m.u8(0x544194u + 257u * (player - 1), 0x415dd5) & 8) {
        throw Unmapped{0x4578bc};
    }
}

void campaign_casualty(Memory& m, unsigned subtype) {
    if (m.u32(0x4b66ec, 0x42c1e6) == 1) return;
    if (subtype != 7 && subtype != 65 && subtype != 64 && subtype != 54) return;
    const auto mission = m.u32(0x4b66e8, 0x42c202);
    const auto level = m.u32(0x4b2774 + 44 * m.u8(0x544122, 0x42c218) + 4 * mission, 0x42c22c);
    // 0x42c211..0x42c393 uses the local seat regardless of the victim's owner.
    if ((subtype == 7 && level == 4) || (subtype == 65 && level == 25) ||
        (subtype == 64 && (level == 24 || level == 52 || level == 75)) ||
        (subtype == 54 && level == 66))
        loss_command(m, m.u8(0x4b342c, 0x42c24a));
    else if (subtype == 54 && level == 7)
        m.w16(0x4b2752, 2, 0x42c38a);
}

Passage campaign_objective(Memory& m, unsigned player, std::span<std::uint8_t> maps, ObjectiveTrace* trace,
                           const ObjectiveActions& actions) {
    try {
        if (player == m.u8(0x4b342c, 0x459d55) && !m.u16(0x544192 + 257 * (player - 1), 0x459d66)) {
            // 0x459d81 dispatches command 127 with the one-based seat.
            loss_command(m, player);
            return {0, 0};  // 0x459dd5
        }
        const bool won = evaluate(m, player - 1, maps, trace, actions);
        if (trace) trace->polls.push_back({player, won});
        return {won, 0};
    } catch (Unmapped u) { return {0, u.address}; }
}

Passage poll_objectives(Memory& m, bool scenario, std::span<std::uint8_t> maps, ObjectiveTrace* trace,
                        const ObjectiveActions& actions) {
    try {
        const auto local = m.u8(0x4b342c, scenario ? 0x41a738 : 0x41a79a);
        if (take(campaign_objective(m, local, maps, trace, actions))) {
            if (scenario) m.w16(0x4b2752, 1, 0x41a747);
            else if (m.u32(0x4b66e8, 0x41a7a9) == 6) m.w16(0x4b2752, 1, 0x41a7b2);
            else m.w16(0x4b274e, 1, 0x41a7bd);
        }
        // Both 0x41a769 and 0x41a7df ignore the return value for each flagged seat.
        for (unsigned i = 0; i < 8; ++i)
            if (m.u32(0x544194 + 257 * i, scenario ? 0x41a75c : 0x41a7d2) & 8)
                take(campaign_objective(m, i + 1, maps, trace, actions));
        return {};
    } catch (Unmapped u) { return {0, u.address}; }
}
}  // namespace ww1
