#include "core/main_menu.hpp"
#include "core/ai_block.hpp"
#include "core/cars.hpp"
#include "core/carry_over.hpp"
#include "core/boarding.hpp"
#include "core/cell_chains.hpp"
#include "core/hud.hpp"
#include "core/integer_root.hpp"
#include "core/lists.hpp"
#include "core/mission_start.hpp"
#include "core/mission_startup.hpp"
#include "core/pass_maps.hpp"
#include "core/region_map.hpp"
#include "core/things.hpp"
#include "core/unit_route.hpp"
#include "core/walk_cost.hpp"
#include "core/world_draw.hpp"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <utility>

namespace ww1 {
namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

unsigned thing(unsigned id) { return 0x5044a0 + 124 * id; }
unsigned unit(const Memory& m, unsigned t) { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x477e7c); }
int low(unsigned p) { return static_cast<std::int16_t>(p); }
int high(unsigned p) { return low(p >> 16); }

// 0x44b30c, EAX source pointer, EDX in/out position, BX house (type resolved by caller), RET.
bool house_contact(Memory& m, unsigned actor, unsigned& origin, unsigned type) {
    int best = 255;
    unsigned point = 0x00ff00ff;
    for (int y = 0; y < m.u8(type + 7, 0x44b439); ++y) {
        const int dy = std::abs(high(origin) + y - high(actor));
        for (int x = 0; x < m.u8(type + 8, 0x44b40b); ++x) {
            const int dx = std::abs(low(origin) + x - low(actor));
            const unsigned cell = std::uint16_t(low(origin) + x) | (unsigned(high(origin) + y) << 16);
            if (dx + dy == 1) {
                origin = cell;
                return false;
            }
            if (std::max(dx, dy) < best) {
                best = std::max(dx, dy);
                point = cell;
            }
        }
    }
    origin = point;
    return best > 1;
}


}  // namespace

// 0x44ae44
unsigned house_type(const Memory& m, int x, int y) {
    const auto h = take(thing_at(m, 1, x, y));
    if (!h || take(house_health(m, h)) == 4) return 0;
    return 1 + m.u8(thing(h), 0x44ae44);
}

namespace {
// 0x492f58 takes packed endpoints in EAX and EDX. Check the destination
// first, then step from the source until both words match.
// 0x492e20 walks the same line for terrain 0xf000. Both occupancy
// lookups use the destination coordinates, including on intermediate cells.
bool blocked_line(const Memory& m, unsigned from, unsigned to, bool vehicle = false) {
    const auto blocked = [&](unsigned p) {
        const auto terrain = m.u16(0x4f1f28 + 384 * high(p) + 2 * low(p), 0x492f7c) & 0xf800;
        if (!vehicle) return terrain == 0xe000;
        return terrain == 0xf000 && !take(thing_at(m, 3, low(to), high(to))) &&
               !take(thing_at(m, 4, low(to), high(to)));
    };
    if (blocked(to)) return true;
    while (from != to) {
        if (blocked(from)) return true;
        const auto step = m.u32(0x4b3ac4 + 4 * direction_to(from, to), 0x492ff1);
        from = ((from + step) & 0xffff) | ((from & 0xffff0000) + (step & 0xffff0000));
    }
    return false;
}

struct SearchStack {
    enum Slot { unknown, outline, clip, tips } slot = unknown;
    unsigned esp = 0;
};

// 0x45d39c, EAX and EDX are thing pointers, BX = 1 during search and 0 during pursuit.
bool eligible(const Memory& m, unsigned t, unsigned other, bool visibility,
              SearchStack stack = {}, MainMenu::AiTrace* trace = nullptr) {
    for (auto a : {t, other})
        if ((m.u8(a + 16, 0x45d3b1) & 0x20) && (m.u8(a + 1, 0x45d3b7) != 2 || m.u8(a, 0x45d3bd) != 4))
            return false;
    const auto owner = m.u8(t + 24, 0x45d413), player = m.u8(other + 24, 0x45d420);
    if (m.u8(other + 27, 0x45d3ed) == 1 && m.u8(other + 38, 0x45d3f7) != owner &&
        m.u8(t + 27, 0x45d3ff) != 6) return false;
    if (owner && owner <= 8 && player && player <= 8 &&
        (m.u8(0x544198 + 257 * (owner - 1), 0x45d448) & (1u << (player - 1)))) return false;
    if (player > 8) return false;
    const auto index = m.u16(other + 2, 0x45d481);
    switch (m.u8(other + 1, 0x45d473)) {
    case 2: {
        const auto u = 0x4ea7a0 + 120 * index;
        const auto tier = m.u8(u + 30, 0x45d4d5);
        const auto half = [&](unsigned a) {
            return static_cast<std::uint16_t>(low(m.u16(a, 0x45d49a)) / 2);
        };
        if (visibility && !spell_mask(m, owner - 1, tier, half(other + 4), half(other + 6)) &&
            !(m.u8(other + 17, 0x45d4ec) & 16)) {
            // Five dwords at 0x459de0. The owner can enable tiers one and two.
            if (tier == 5 && stack.slot == SearchStack::outline) {
                // 0x478375 -> 0x47206d: [ESP+20] aliases the saved EBX
                // from 0x414888. The minimap destination rectangle pointer
                // is nonzero, so 0x45d551 continues at 0x45d55d.
                if (trace) trace->tier5_tests.push_back({t, other, 1});
            } else if (tier == 5 && stack.slot == SearchStack::clip) {
                // 0x4775d1 -> 0x499d0c -> 0x47206d. ESP+20 aliases
                // the unclipped minimap edge's zero X offset at 0x414844.
                if (trace) trace->tier5_tests.push_back({t, other, 0});
                return false;
            } else if (tier == 5 && stack.slot == SearchStack::tips) {
                // 0x48dad9 writes the final line's Y coordinate at the
                // location later read by the profile 2 search at ESP+20.
                const auto y = m.u16(0x556982, 0x45d54d);
                if (trace) trace->tier5_tests.push_back({t, other, unsigned(y != 0)});
                if (!y) return false;
            } else if (tier > 4) {
                if (!stack.esp) throw Unmapped{0x45d54d};
                if (!m.u32(stack.esp + 4 * tier, 0x45d54d)) return false;
            } else {
                const bool extra = !owner || (m.u8(0x544194 + 257 * (owner - 1), 0x45d531) & 8);
                if (tier > (extra ? 2 : 0)) return false;
            }
        }
        const auto state = m.u8(u + 21, 0x45d561);
        if (state == 2 || state == 3 || state == 0x55) return false;
        const auto house = [&](unsigned a) {
            return take(thing_at(m, 1, m.u8(a + 4, 0x45d588), m.u8(a + 6, 0x45d585)));
        };
        auto first = house(t), second = house(other);
        if (first && take(house_health(m, first)) == 4) first = 0;
        if (second && take(house_health(m, second)) == 4) second = 0;
        if (first == second) return true;
        if (first && second) return false;
        // 0x45d644..0x45d709. Only the unit inside a house must be at
        // its entrance. Both additions use sign-extended words.
        const auto building = thing(first ? first : second);
        const auto type = 0x4b5e4c + 24 * m.u8(building, 0x45d626);
        const auto inside = first ? t : other;
        const auto origin = m.u32(building + 4, 0x45d6e3);
        const auto position = m.u32(inside + 4, 0x45d6f8);
        return low(origin) + low(m.u16(type + 3, 0x45d6ca)) == low(position) &&
               high(origin) + low(m.u16(type + 5, 0x45d6ed)) == high(position);
    }
    case 3: return m.u8(0x4e9815 + 40 * index, 0x45d730) != 0;
    case 1: {
        const auto sub = m.u8(other, 0x45d749);
        return sub != 24 && sub != 26 && sub != 27 && m.u16(0x503f2a + 7 * index, 0x45d774);
    }
    default: return true;
    }
}

// 0x471f48 walks the full occupant chain, including the kind-zero sentinel.
unsigned candidate(const Memory& m, unsigned id, int x, int y, SearchStack stack,
                   MainMenu::AiTrace* trace) {
    const auto t = thing(id);
    const auto owner = m.u8(t + 24, 0x472026);
    const auto active = [&](unsigned k) {
        return (m.u8(0x544194 + 257 * (k - 1), 0x472083) & 4) || k == 9 || k == 11;
    };
    const auto category = [&](unsigned a) { return m.u8(0x4b3c38 + 32 * m.u8(a, 0x471fec), 0x471ff5); };
    unsigned n = m.u16(0x4f1f28 + 384 * y + 2 * x, 0x471f5f) & 0x7ff;
    for (;; n = m.u16(thing(n) + 14, 0x47215f)) {
        const auto a = thing(n);
        const auto kind = m.u8(a + 1, 0x471f91);
        if (!kind) return 0;
        if (n == id || kind > 3) continue;
        const auto k = m.u8(a + 24, 0x471fd5);
        if (kind == 2) {
            if (m.u8(t + 1, 0x471fd2) == 2 && m.u8(t, 0x471fde) == 1) continue;
            if (category(t) == 3 && category(a) != 1) continue;
            const auto state = m.u8(unit(m, a) + 21, 0x472043);
            if (state == 2 || state == 3) continue;
        } else if (kind == 3 && category(t) == 3) continue;
        if (!k || k == owner) continue;
        const bool accepted = eligible(m, t, a, true, stack, trace);
        if (trace) trace->candidate_tests.push_back({id, n, accepted});
        if (!accepted) continue;
        if (active(k)) return n;
        // 0x472146 re-tests DL (the candidate owner's flags) for non-units.
        if (owner && (kind == 2 ? active(owner) : owner == 9 || owner == 11)) return n;
    }
}

// 0x4921a0 and 0x492100 read the same two thing references.
bool has_subtype(const Memory& m, unsigned u, unsigned subtype) {
    for (unsigned offset : {22, 24})
        if (m.u8(thing(m.u16(u + offset, 0x49213f)), 0x492150) == subtype) return true;
    return false;
}

// 0x4921a0, EAX range flag and DX unit id. Plain RET.
unsigned unit_strength(const Memory& m, unsigned a, unsigned u, bool distant) {
    const auto type = 0x4b3c38 + 32 * m.u8(a, 0x4921c8);
    const auto row = type + (distant && m.u8(type + 8, 0x4921de) ? 7 : 4);
    unsigned sum = m.u8(row, 0x492225) + m.u8(row + 1, 0x492228) + m.u8(row + 2, 0x492234);
    if (!sum) return 0;
    if (m.u8(u + 35, 0x492244) & 1) sum += 5;
    if (has_subtype(m, u, 9)) sum += 7;
    const auto effect = m.u8(a + 27, 0x49228d);
    if (effect == 2) sum += 10;
    if (effect == 6) sum += 6;
    return sum / 2;
}

// 0x491f0c, AX contributor and DX opponent. The signed word is the
// upper half of the unaligned dword read at 0x491f47 or 0x491f57.
int unit_percent(const Memory& m, unsigned a, unsigned enemy) {
    int percent = 70;
    if (m.u32(0x4b66ec, 0x491f15) != 1) {
        const bool local = m.u8(a + 24, 0x491f31) == m.u8(0x4b342c, 0x491f38);
        const auto table = local ? 0x4b6d9c : 0x4b6d90;
        percent = high(m.u32(table + 2 * m.u8(0x4b76b6, 0x491f42), 0x491f47));
    }
    if (m.u8(enemy + 16, 0x491f6d) & 2) percent -= 10;
    if (m.u8(a + 27, 0x491f86) == 6) percent += 10;
    const auto p = m.u32(a + 4, 0x491fb1), q = m.u32(enemy + 4, 0x491fb7);
    if (std::abs(low(p) - low(q)) > 4 || std::abs(high(p) - high(q)) > 4) percent -= 10;
    percent += 10;
    const auto owner = m.u8(enemy + 24, 0x492005);
    if (owner && owner <= 8 && (m.u8(0x544194 + 257 * (owner - 1), 0x492027) & 2)) percent -= 10;
    const auto kind = m.u8(enemy + 1, 0x492047);
    if (kind == 1) percent += 10;  // 0x4920e7
    if (kind == 2 && m.u8(unit(m, enemy) + 30, 0x492080)) percent -= 10;
    if ((kind == 2 || kind == 3) && take(open_ground(m, low(q), high(q)))) percent -= 10;
    return std::min(percent, 100);
}

// 0x4926c0..0x49293c, also used by the unit scan at 0x45bec1.
bool contributes(const Memory& m, unsigned id, unsigned enemy, unsigned n) {
    const auto t = thing(id), a = thing(n), u = unit(m, a);
    const auto owner = m.u8(t + 24, 0x4926f9);
    const auto state = m.u8(u + 21, 0x4926d4);
    if (state == 2 || state == 3 || state == 4 || m.u8(a + 24, 0x4926f6) != owner) return false;
    const auto sub = m.u8(a, 0x492717);
    const auto target = thing(m.u16(u + 2, 0x492704));
    if (state >= 11 && state <= 16) {
        const auto h = take(thing_at(m, 1, m.u8(a + 4, 0x492754), m.u8(a + 6, 0x492751)));
        if (h && !m.u16(0x503f2a + 7 * m.u16(thing(h) + 2, 0x492766), 0x492775)) return false;
    } else if (state >= 70 && state <= 72) {
        if (!m.u8(0x4e9815 + 40 * m.u16(target + 2, 0x4927af), 0x4927be)) return false;
    }
    if (state == 1 || state == 0x72) {
        const auto kind = m.u8(target + 1, 0x4927da);
        if (kind == 2 || kind == 3) return false;
        const auto category = m.u8(0x4b3c38 + 32 * sub, 0x4927f9);
        if (category == 2 || category == 3) return false;
    }
    const auto flags = m.u8(a + 16, 0x492819);
    if ((flags & 0x84) != 0x80) return false;
    if (n != id && ((state >= 19 && state <= 48) || (state >= 11 && state <= 16) ||
                    (state >= 70 && state <= 80) || m.u8(enemy + 24, 0x492866) == owner)) return false;
    if (sub == 1 || sub == 2 || (sub >= 64 && sub <= 66)) return false;
    if (!owner && sub != m.u8(t, 0x4928b4)) return false;
    if (sub != 3 && (flags & 2) && !(m.u8(u + 36, 0x4928e3) & 4)) return false;
    return true;
}

struct GroupAssignment {
    MainMenu& menu;
    Heap& heap;
};

// Both 0x492320 and 0x45bac8 scan inclusive rows, cars before
// units. Dispatch may update units that the next cell will see.
template<class Visit>
void scan_units(Memory& m, unsigned id, unsigned opponent, GroupAssignment* group, unsigned mode, Visit visit) {
    const auto enemy = thing(opponent);
    const bool assigning = group != nullptr;
    const auto t = thing(id);
    const auto kind = m.u8(t + 1, 0x49237b);
    const auto p = m.u32(t + 4, 0x4923d2);
    int left, top, right, bottom;
    if (kind == 2) {
        const int width = std::max<int>(6, m.u8(0x4b3c47 + 32 * m.u8(t, 0x4923a0), 0x4923a5));
        left = low(p) - width / 2;
        top = high(p) - width / 2;
        right = left + width;
        bottom = top + width;
    } else if (kind == 3) {
        // 0x45bb7d and 0x4923f4 include two cells beyond each edge.
        left = low(p) - 2;
        top = high(p) - 2;
        right = low(p) + 3;
        bottom = high(p) + 3;
    } else if (kind == 1) {
        // 0x492420..0x492569. Four calls to 0x44c208 select the
        // perimeter for the current health of the house.
        const auto type = 0x4b5e4c + 24 * m.u8(t, 0x492426);
        const auto margin = [&](unsigned site) {
            return m.u8(type + 21 + (2 - take(house_health(m, id)) / 2), site);
        };
        top = high(p) - margin(0x492453);
        left = low(p) - margin(0x49249e);
        bottom = top + 2 * margin(0x4924de) + m.u8(type + 7, 0x492507);
        right = left + 2 * margin(0x492531) + m.u8(type + 8, 0x492555);
    } else throw Unmapped{assigning ? 0x45bb12u : 0x49237eu};
    for (int y = top; y <= bottom; ++y) {
        if (y < 0 || y >= 192) continue;
        for (int x = left; x <= right; ++x) {
            if (x < 0 || x >= 192) continue;
            if (const auto car = take(thing_at(m, 3, x, y))) {
                // Both scans skip the remaining occupants when a car fails its filters.
                const auto v = thing(car);
                if (assigning && ((mode == 1 && car == id) || (mode == 2 && car != id) || m.u8(v + 24, 0x45bd83) != m.u8(t + 24, 0x45bd86)))
                    continue;
                const auto action = m.u8(0x4e9814 + 40 * m.u16(v + 2, 0x45bd8f), 0x45bd9e);
                const auto sub = m.u8(v, 0x45bda5);
                if (sub == 4 || action == 4 || action == 1 || action == 0x72) continue;
                if (assigning && (sub == 3 || (action >= 50 && action < 70))) continue;
                if (sub != 5 && !m.u8(v + 24, 0x45bde5)) continue;
                if (m.u8(v + 16, 0x45bdef) & 6) continue;
                if (car != id && m.u8(t + 24, 0x45bdfd) == m.u8(enemy + 24, 0x45be00)) continue;
                if (!assigning) {
                    // 0x49265d counts each matching cell, including repeated car IDs.
                    visit(car, v, 0);
                    continue;
                }
                // 0x45be10 assigns the car directly, without unit event 0.
                take(cancel_events(m, car, 255));
                const auto c = 0x4e9800 + 40 * m.u16(v + 2, 0x45be26);
                m.w16(c + 2, opponent, 0x45be34);
                set_vehicle_action(m, v, c, 1);
                m.w8(v + 8, sub == 5 ? 2 : 0, 0x45be56);
                take(flag_op(m, v + 16, 64, 2));
                take(flag_op(m, v + 16, 16, 2));
                continue;
            }
            const auto n = take(thing_at(m, 2, x, y));
            if (!n || (mode == 1 && n == id) || (mode == 2 && n != id) || !contributes(m, id, enemy, n)) continue;
            const auto a = thing(n), u = unit(m, a);
            const auto sub = m.u8(a, 0x4928f0), state = m.u8(u + 21, 0x49290c);
            if (assigning) {
                const auto flags = m.u8(u + 37, 0x45c0fe);
                // 0x45c107 calls 0x47da64 once with AX = SI, plain RET.
                if (flags & 32) cancel_route_request(m, group->heap, n);
                // 0x45c170 and 0x45c1e6 skip the rest of this cell.
                if ((sub == 10 || sub == 7) && (flags & 1)) {
                    group->menu.reveal_hidden_unit(n);
                    continue;
                }
            }
            if ((sub == 10 && state == 0x52) || (sub == 7 && state == 0x54)) continue;
            visit(n, a, u);
        }
    }
}

void assign_target(MainMenu& menu, Heap& heap, unsigned id, unsigned target, unsigned mode);

// 0x4938d8, AX actor, DX opponent, plain RET. 0x47f97c always returns
// zero. Test three successive cells in the direction away from the opponent.
unsigned retreat_point(Memory& m, Heap& heap, unsigned id, unsigned opponent) {
    const auto from = m.u32(thing(id) + 4, 0x493933);
    const auto dir = direction_to(m.u32(thing(opponent) + 4, 0x49393d), from);
    const auto point = take(calloc_41056c(m, heap, 4));
    const auto delta = m.u32(0x4b3ac4 + 4 * dir, 0x493960);
    int x = low(from), y = high(from);
    for (unsigned step = 0; step < 3; ++step) {
        x = static_cast<std::int16_t>(x + low(delta));
        y = static_cast<std::int16_t>(y + high(delta));
        m.w16(point, x, 0x493990);
        m.w16(point + 2, y, 0x493979);
        if (x < 0 || x >= 192 || y < 0 || y >= 192 || !take(passable(m, id, x, y, 0))) {
            take(free_4105a8(heap, point));
            return 0;
        }
    }
    return point;
}

// 0x494830 dispatches category 1 to 0x494b22 and categories 2 and 3
// to 0x494bf0. Only the latter test the opponent kind and U+36.
void defensive_order(MainMenu& menu, Heap& heap, unsigned id, unsigned opponent,
                     unsigned category, bool self_only) {
    auto& m = menu.memory;
    const auto t = thing(id), u = unit(m, t);
    const bool leader = category == 1;
    if (!leader && (m.u8(thing(opponent) + 1, 0x494bfe) != 2 || !(m.u8(u + 36, 0x494c49) & 1)))
        return assign_target(menu, heap, id, opponent, self_only ? 2 : 0);

    const auto point = retreat_point(m, heap, id, opponent);
    if (!point) {
        if (!leader) return assign_target(menu, heap, id, opponent, self_only ? 2 : 0);
        if (self_only) return;
        assign_target(menu, heap, id, opponent, 0);
        if (!(m.u8(0x544194 + 257 * (m.u8(t + 24, 0x494b48) - 1), 0x494b56) & 2))
            menu.leader_action(id);
        return;
    }
    // Both success paths retain the allocation, record the destination
    // and issue command zero before assigning any other group members.
    m.w32(u + 97, 16, leader ? 0x494b8a : 0x494ca3);
    const auto dest = m.u32(point, leader ? 0x494b94 : 0x494cad);
    m.w32(u + 101, 192 * high(dest) + low(dest), leader ? 0x494baa : 0x494cc3);
    if (!m.u32(0x4ba4b4, leader ? 0x494bc5 : 0x494cde)) throw Unmapped{0x489144};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
    const auto state = m.u8(u + 21, 0x48a837);
    if (state != 2 && state != 3 && !(m.u8(t + 18, 0x48a847) & 32)) {
        m.w8(t + 37, 0, 0x48b494);
        menu.move_to_cell(id, 0, low(dest), high(dest));
    }
    if (!self_only) assign_target(menu, heap, id, opponent, 1);
}

// Both 0x45c3c4 and the search callers enter 0x494830 here.
bool accepts_order(const Memory& m, unsigned id) {
    const auto t = thing(id);
    return m.u8(unit(m, t) + 21, 0x49486c) != 1 && (m.u8(t + 16, 0x49487a) & 128);
}

unsigned order_category(MainMenu&, unsigned, unsigned, int, MainMenu::AiTrace*, Heap*);

// 0x45c314, AX respondent, DX opponent, EBX zero for the group.
void respond(MainMenu& menu, Heap& heap, unsigned id, unsigned target, bool self_only,
             MainMenu::UnitTrace* trace = nullptr, MainMenu::HitStack prior = {}) {
    auto& m = menu.memory;
    const auto owner = m.u8(thing(id) + 24, 0x45c324);
    const auto profile = m.u32(0x580a80 + 0x7628 * owner, 0x45c332);
    if ((profile == 2 || profile == 3) && m.u16(0x544192 + 257 * (owner - 1), 0x45c34a)) {
        const auto leader = m.u16(0x544192 + 257 * (owner - 1), 0x45c356);
        const auto state = m.u8(unit(m, thing(leader)) + 21, 0x45c378);
        if (state != 2 && state != 3 && m.u8(thing(id) + 1, 0x45c396) != 1) {
            if (trace) trace->responses.push_back({id, target, unsigned(self_only)});
            if (!accepts_order(m, id)) return;
            // 0x494861 initializes the decision to 1. EBX 1 skips both
            // score calls at 0x494887. The group path needs their stack slots.
            if (!self_only) return menu.ai_first_order(id, target, prior, menu.ai_trace);
            const auto category = order_category(menu, id, target, 1, nullptr, nullptr);
            if (!category || category > 13 || category == 9 || category == 10) return;
            if (category < 4) return defensive_order(menu, heap, id, target, category, true);
            // 0x494d0f -> 0x494c80 -> 0x494e10, EBX 2.
            assign_target(menu, heap, id, target, 2);
            return;
        }
    }
    assign_target(menu, heap, id, target, self_only ? 2 : 0);
}

// 0x45bac8, AX actor, DX target, BL 0 group, 1 others, 2 actor only.
void assign_target(MainMenu& menu, Heap& heap, unsigned id, unsigned target, unsigned mode) {
    auto& m = menu.memory;
    GroupAssignment group{menu, heap};
    scan_units(m, id, target, &group, mode, [&](unsigned n, unsigned a, unsigned u) {
        const auto owner = m.u8(a + 24, 0x45c1f8);
        if (owner >= 9 && owner <= 12) {
            // 0x45c205 uses the initiating unit's current owner. Owners
            // 9 and 11 keep their units when player flag 4 is clear.
            const auto side = m.u8(thing(id) + 24, 0x45c207);
            if ((owner != 9 && owner != 11) || (m.u8(0x544194 + 257 * (side - 1), 0x45c211) & 4)) {
                // 0x45c23f passes the raw owner in DX as a zero-based
                // index, BX = -1. transfer_unit takes one-based owners.
                menu.transfer_unit(n, owner + 1, 0);
                m.w8(a + 24, 0, 0x45c246);
            }
        }
        if (n != id) {
            // 0x45c314 receives EBX 1 and calls back with EBX 2.
            respond(menu, heap, n, target, true);
            return;
        }
        take(cancel_events(m, n, 255));
        m.w16(u + 2, target, 0x45c279);
        take(set_unit_state(m, n, 1));
        take(add_event(m, n, 2, 0, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        take(flag_op(m, a + 20, 1, 1));
        m.w8(a + 8, 0, 0x45c2bf);
        take(flag_op(m, a + 16, 16, 2));
    });
}

// 0x492320, AX center, DX opponent, EBX output dword. The zero
// return at 0x492a00 leaves the caller's output slot untouched.
int nearby_score(Memory& m, unsigned id, unsigned opponent, std::optional<unsigned>& output) {
    const auto enemy = thing(opponent), q = m.u32(enemy + 4, 0x492945);
    unsigned sum = 0, adjustment = 0, percent = 0;
    int count = 0;
    scan_units(m, id, opponent, nullptr, 0, [&](unsigned, unsigned a, unsigned u) {
        const auto pos = m.u32(a + 4, 0x492942);
        const bool distant = std::abs(low(pos) - low(q)) > 1 || std::abs(high(pos) - high(q)) > 1;
        ++count;
        if (m.u8(a + 1, 0x4921b7) == 2) {
            sum += unit_strength(m, a, u, distant);
            adjustment += m.u8(u + 27, 0x492143) + (has_subtype(m, u, 6) ? 2 : 0);
        } else {
            // 0x4922c1 selects the distant triplet even when it is empty.
            const auto type = 0x4b4804 + 28 * m.u8(a, 0x4922c7);
            const auto row = type + (distant ? 20 : 17);
            sum += (m.u8(row, 0x492306) + m.u8(row + 1, 0x492303) + m.u8(row + 2, 0x492308)) / 2;
            adjustment += m.u8(type + 27, 0x492191);
        }
        percent += unit_percent(m, a, enemy);
    });
    if (!percent || !count) return 0;  // Leave the caller's slot untouched.
    output = adjustment;
    const int mean = static_cast<std::int32_t>(percent) / count;
    return static_cast<std::int32_t>(sum * mean) / 100;
}

// 0x493a08 (AX actor, EDX 2 or 8) and 0x493e04 (AX actor), plain RET.
// Both clamp each edge via 0x47d890 and keep the first equal score.
unsigned support_target(Memory& m, unsigned id, unsigned ability) {
    const bool heal = ability != 0;
    const auto t = thing(id);
    const int radius = ability == 8 ? 1 : heal ? m.u8(unit(m, t) + 28, 0x493a45) : 3;
    const auto pos = m.u32(t + 4, 0x493a61);
    const int x = low(pos), y = high(pos);
    const auto priority = [&](unsigned actor) {
        const auto sub = m.u8(thing(actor), 0x493ec3);
        const auto category = m.u8(0x4b3c38 + 32 * sub, 0x493ed2);
        return m.u8(0x4ba524 + category, 0x493ef3);
    };
    int best = heal ? 0 : priority(id);
    unsigned chosen = 0;
    for (int row = std::clamp(y - radius, 0, 191); row <= std::clamp(y + radius, 0, 191); ++row) {
        for (int col = std::clamp(x - radius, 0, 191); col <= std::clamp(x + radius, 0, 191); ++col) {
            const auto n = take(thing_at(m, 2, col, row));
            if (!n || m.u8(thing(n) + 24, 0x493af6) != m.u8(t + 24, 0x493af0)) continue;
            const auto a = thing(n);
            const int score = heal ? int(m.u16(0x4b3c39 + 32 * m.u8(a, 0x493b00), 0x493b09))
                                       - m.u16(unit(m, a) + 16, 0x493b25)
                                   : priority(n);
            if (score > best) {
                best = score;
                chosen = n;
            }
        }
    }
    return chosen;
}

// 0x493c5c, AX house, EAX packed cell or -1, plain RET.
unsigned house_spell_cell(Memory& m, Heap& heap, unsigned target) {
    const auto t = thing(target);
    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x493c81);
    const int width = m.u8(type + 8, 0x493c94), height = m.u8(type + 7, 0x493ca3);
    const auto pos = m.u32(t + 4, 0x493caa);
    unsigned best = 0, cell = 0xffffffffu;
    for (int y = high(pos); y <= high(pos) + height; ++y) {
        for (int x = low(pos); x <= low(pos) + width; ++x) {
            unsigned list = 0, count = 0;
            const int top = std::clamp(y - 10, 0, 191);
            for (int col = std::clamp(x - 10, 0, 191); col <= x; ++col) {
                for (int row = top; row <= y; ++row) {
                    const auto hit = take(thing_at(m, 1, col, row));
                    if (!hit || take(find_value(m, hit, list))) continue;
                    // 0x45ea50 pushes onto a stack-local list head.
                    const auto node = take(calloc_41056c(m, heap, 8));
                    m.w32(node, hit, 0x45ea64);
                    m.w32(node + 4, list, 0x45ea68);
                    list = node;
                    ++count;
                }
            }
            take(free_list(m, heap, list));
            if (count > best) {
                // 0x493d81 uses both counters after their final increments.
                cell = (y + 1) * 192 + x + 1;
                best = count;
            }
        }
    }
    return cell;
}

}  // namespace

// 0x493f48, AX actor and DX target. Plain RET.
unsigned MainMenu::ai_special_order(unsigned id, unsigned target, AiTrace* trace) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto race = take(race_of(m, id));
    const auto player = 0x5440f8 + 257 * (m.u8(t + 24, 0x493f8d) - 1);
    const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x493fa7), 0x493fb3);
    const auto cast = [&](unsigned recipient, unsigned state) {
        const auto pos = m.u32(thing(recipient) + 4, 0x4943b9);
        ai_spell_command(id, state, static_cast<std::uint16_t>(high(pos) * 192 + low(pos)));
    };
    const auto mask = take(available_abilities(m, category, id, player));
    if (trace) {
        trace->ability_actor = id;
        trace->ability_mask = mask;
    }
    const auto state = m.u8(u + 21, 0x494016);
    if (state == 2 || state == 3) return 0;
    // 0x494030..0x4940cb applies all four overlapping sets, regardless of race.
    const auto flags = m.u8(u + 39, 0x493f81) | ((mask >> 6) & 31) | ((mask >> 3) & 63) |
                       ((mask >> 5) & 15) | ((mask >> 16) & 7) | ((mask >> 4) & 24);
    m.w8(u + 39, m.u8(u + 39, 0x4940f7) | flags, 0x494105);
    if (m.u8(u + 37, 0x4940ff) & 128) return 1;
    if (race == 1) {
        const auto mana = m.u8(u + 18, 0x4942c1);
        if ((flags & 2) && mana >= m.u8(0x4b645a, 0x4942bb) && m.u8(thing(target) + 1, 0x4942e5) == 1) {
            const auto cell = static_cast<std::uint16_t>(house_spell_cell(m, heap, target));
            if (trace) trace->spell_cell = cell;
            ai_spell_command(id, 56, cell);
            return 1;
        }
        if (m.u8(thing(target) + 1, 0x494665) != 2 || !(flags & 1) || mana < m.u8(0x4b6448, 0x49469e))
            return 0;
        cast(target, 55);
        return 1;
    }
    if (!race) {
        // 0x4944cd checks the target kind before the three ability bits.
        if (m.u8(thing(target) + 1, 0x4944d9) != 2) return 0;
        const auto mana = m.u8(u + 18, 0x49450f);
        if ((flags & 2) && mana >= m.u8(0x4b6400, 0x494515)) cast(target, 51);
        else if ((flags & 4) && mana >= m.u8(0x4b6412, 0x494584)) cast(target, 52);
        else if ((flags & 16) && mana >= m.u8(0x4b6436, 0x494602)) cast(target, 54);
        else return 0;
        return 1;
    }
    if (race == 3) {
        // 0x49434d and 0x4943f2 try friendly targets first. Entry
        // 0x493f44 then dispatches to the self check at 0x494772.
        const auto mana = m.u8(u + 18, 0x49435c);
        if ((flags & 2) && mana >= m.u8(0x4b650e, 0x494356)) {
            if (const auto ally = support_target(m, id, 2)) {
                cast(ally, 66);
                return 1;
            }
        }
        if ((flags & 8) && mana >= m.u8(0x4b6532, 0x494424)) {
            if (const auto ally = support_target(m, id, 0)) {
                cast(ally, 68);
                return 1;
            }
            // The self cast falls through to the zero return at 0x4947f0.
            if (m.u8(t + 27, 0x494781) != 6) cast(id, 68);
        }
        return 0;
    }
    if (race != 2) return 0;  // 0x4944bf
    const auto mana = m.u8(u + 18, 0x494148);
    if ((flags & 8) && mana >= m.u8(0x4b64c6, 0x49414e)) {
        if (const auto ally = support_target(m, id, 8)) {
            cast(ally, 62);
            return 1;
        }
    }
    if ((flags & 32) && mana >= m.u8(0x4b64ea, 0x494216)) {
        // 0x493b68, AX actor, plain RET. Both edges on each axis
        // are the same clamped coordinate. Only the first occupant counts.
        const auto pos = m.u32(t + 4, 0x493b9a);
        const auto n = take(thing_at(m, 2, std::clamp(low(pos), 0, 191), std::clamp(high(pos), 0, 191)));
        if (n && m.u8(0x4b3c38 + 32 * m.u8(thing(n), 0x493c03), 0x493c0e) == 11 &&
            m.u8(thing(n) + 24, 0x493c21) != m.u8(t + 24, 0x493c27) && !take(kind_list_skips(m, n))) {
            cast(n, 64);
            return 1;
        }
    }
    if ((flags & 16) && mana >= m.u8(0x4b64d8, 0x49471b)) {
        cast(target, 63);
        return 1;
    }
    return 0;
}

// 0x44ea00, AX leader, plain RET. Event 30 uses the high ID.
void MainMenu::leader_action(unsigned leader) {
    auto& m = memory;
    const auto t = thing(leader);
    const auto owner = m.u8(t + 24, 0x44ea13);
    const auto player = 257 * (owner - 1);
    if ((m.u8(0x544194 + player, 0x44ea27) & 8) && !m.u32(0x4b66ec, 0x44ea31) &&
        static_cast<std::int32_t>(m.u32(0x4b66e8, 0x44ea3a)) < 2) return;
    const auto high_id = static_cast<std::uint16_t>(leader + 0x800);
    take(cancel_events(m, high_id, 30));
    take(flag_op(m, t + 20, 0x40000000, 2));
    take(add_event(m, high_id, m.u16(0x4b26ba, 0x44ea8e), 30,
                   [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    if (owner == m.u8(0x4b342c, 0x44ea9e)) {
        display.sound(m, 0xffffffffu);
        display.leader_music(m, m.u8(0x4b342e, 0x44eac1));
    }
    m.w8(0x544194 + player, m.u8(0x544194 + player, 0x44eada) | 2, 0x44eada);
    if (m.u8(t, 0x44eaed) != 63) {
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44eaf7) | 1, 0x44eaf7);
        m.w32(0x54412c + player, 0, 0x44eb00);
    }
    for (auto n = m.u16(0x4b26d0, 0x44eb08); n; n = m.u16(thing(n) + 77, 0x44ebcb)) {
        const auto a = thing(n);
        if (m.u8(a + 24, 0x44eb21) != owner || m.u8(a + 1, 0x44eb2f) != 2 ||
            !(m.u8(a + 16, 0x44eb3c) & 128)) continue;
        const auto type = 0x4b3c38 + 32 * m.u8(a, 0x44eb4b);
        const auto category = m.u8(type, 0x44eb54);
        if (category == 1 || category == 4 || category == 13 || category == 12) continue;
        const auto hp = unit(m, a) + 16;
        m.w16(hp, std::min<int>(m.u16(hp, 0x44eb7e) + 10, m.u16(type + 1, 0x44eb8b)), 0x44ebb1);
        if (m.u8(a + 16, 0x44ebb8) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x44ebc1) | 4, 0x44ebc1);
    }
}

namespace {

struct SearchResult {
    unsigned target;
    int row;
    unsigned best;
};

// 0x4948dc, shared after the optional pair of strength comparisons.
unsigned order_category(MainMenu& menu, unsigned id, unsigned target, int decision, MainMenu::AiTrace* trace, Heap* group_heap) {
    auto& m = menu.memory;
    const auto t = thing(id), u = unit(m, t);
    const auto player = 257 * (m.u8(t + 24, 0x4948ec) - 1);
    if (m.u16(0x544192 + player, 0x4948fb) && !(m.u8(0x544194 + player, 0x494909) & 2)) {
        if ((m.u8(0x4b3c38 + 32 * m.u8(thing(target), 0x494924), 0x494933) == 1 &&
             m.u32(0x54412c + player, 0x49493c) >= 5000) ||
            m.u8(0x4b3c38 + 32 * m.u8(t, 0x494956), 0x494965) == 1)
            menu.leader_action(m.u16(0x544192 + player, 0x494990));
    }
    if (trace) trace->decision = decision;
    if (!decision) {
        if (m.u8(u + 36, 0x4949d0) & 1) throw Unmapped{0x4949ef};
        if (m.u16(0x544192 + player, 0x494a81) && !(m.u8(0x544194 + player, 0x494a8b) & 2) &&
            m.u32(0x54412c + player, 0x494a94) >= 5000)
            menu.leader_action(m.u16(0x544192 + player, 0x494aa0));
    }
    const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x494ad7), 0x494ae4);
    const auto special = menu.ai_special_order(id, target, trace);
    if (special) {
        // 0x494af5 skips the follow-up for an individual response.
        if (group_heap) assign_target(menu, *group_heap, id, target, 1);
        return 0;
    }
    return category;
}

}  // namespace

// 0x45b114/0x45b177 after a hit and 0x45c136/0x45c1ac during
// assignment. Only the hit path passes the saved stack words onward.
std::optional<unsigned> MainMenu::reveal_hidden_unit(unsigned id, HitStack* response) {
    const auto t = thing(id);
    const bool seven = memory.u8(t, 0x45c182) == 7;
    take(flag_op(memory, unit(memory, t) + 35, 0x10000, 2));
    take(set_unit_state(memory, id, seven ? 84 : 82));
    if (response) *response = HitStack{t, id};
    return unit_sound(t, false, seven ? 0x8002008c : 0x8002008d).ebx;
}

// 0x494830, AX actor, DX target, EBX zero at 0x4773cb and 0x495dd8.
void MainMenu::ai_first_order(unsigned id, unsigned target, HitStack slots, AiTrace* trace) {
    auto& m = memory;
    if (!accepts_order(m, id)) return;
    auto [at_4, at_0] = slots;
    if (trace && at_0 && at_4) trace->prior_adjustments = {*at_0, *at_4};
    const auto own = nearby_score(m, id, target, at_4);
    const auto other = nearby_score(m, target, id, at_0);
    // An empty scan leaves its caller's word intact. Surface an unknown
    // pre-existing word only when the comparison actually reads it.
    if (!at_0) throw Unmapped{0x4948af};
    if (!at_4) throw Unmapped{0x4948b2};
    const auto own_adjustment = *at_4, other_adjustment = *at_0;
    if (trace) trace->nearby_scores = {unsigned(own), own_adjustment, unsigned(other), other_adjustment};
    const auto a = static_cast<std::int32_t>(own - other_adjustment);
    const auto b = static_cast<std::int32_t>(other - own_adjustment);
    const int decision = a > static_cast<std::int32_t>(2u * b) ? 2 :
                         b > static_cast<std::int32_t>(2u * a) ? 0 : 1;
    const auto category = order_category(*this, id, target, decision, trace, &heap);
    if (!category || category > 13) return;
    if (category < 4) return defensive_order(*this, heap, id, target, category, false);
    // 0x4947fc[category - 1]: 4..8 and 11..13 enter 0x494d09.
    // 9 and 10 enter 0x494d30. With EBX zero both call 0x45bac8
    // with AX actor, DX target and EBX zero (group response).
    if (trace) trace->order = {id, target, 0, id, target, own_adjustment, unsigned(own),
                               target, id, other_adjustment, unsigned(other), id, target, category,
                               0, id, target, 0};
    assign_target(*this, heap, id, target, 0);
}

namespace {

void first_order(MainMenu& menu, unsigned id, SearchResult search, MainMenu::AiTrace* trace) {
    // Both call pairs (0x4772db/0x4773cb, 0x4959e5/0x495dd8) reuse ESP.
    // 0x472690 reserves 0xbc bytes, 0x494830 reserves 0x28. The
    // previous +0x94 and +0x98 become the two score outputs.
    menu.ai_first_order(id, search.target, MainMenu::HitStack{search.best, unsigned(search.row)}, trace);
}

// 0x432ea4, AX mover and DX target. The result is zero when the
// target overlaps the mover footprint or its one-cell border.
bool outside_reach(const Memory& m, unsigned t, unsigned target) {
    const auto pos = m.u32(t + 4, 0x432ee9);
    const int extent = m.u8(t + 1, 0x432ec7) == 3 ? 2 : 1;
    for (int y = high(pos) - 1; y <= high(pos) + extent; ++y)
        for (int x = low(pos) - 1; x <= low(pos) + extent; ++x)
            if (take(in_cell(m, target, x, y))) return false;
    return true;
}

// 0x44b7a8 (AX category, DX x, BX y, CL player, RET).
// Unlike 0x44b4ec this compares centers without testing entrances.
std::pair<unsigned, unsigned> nearest_base(Memory& m, unsigned k, unsigned from, unsigned category = 0) {
    unsigned best = 65000, center = from, house = 0;
    for (auto h = m.u16(0x5441a1 + 257 * (k - 1), 0x44b7d3); h;
         h = m.u16(thing(h) + 61, 0x44b8f2)) {
        const auto t = thing(h);
        const auto type = 0x4b5e4c + 24 * m.u8(t, 0x44b7f2);
        if (m.u8(type, 0x44b807) != category || take(house_health(m, h)) == 4 ||
            !m.u16(0x503f2a + 7 * m.u16(t + 2, 0x44b831), 0x44b83b)) continue;
        const auto pos = m.u32(t + 4, 0x44b851);
        if (!take(cells_connected(m, low(pos), high(pos), low(from), high(from)))) continue;
        const int x = low(pos) + m.u8(type + 8, 0x44b886) / 2;
        const int y = high(pos) + m.u8(type + 7, 0x44b8ae) / 2;
        const auto distance = std::max(static_cast<std::uint16_t>(std::abs(low(from) - x)),
                                       static_cast<std::uint16_t>(std::abs(high(from) - y)));
        if (distance >= best) continue;
        best = distance;
        house = h;
        center = (x & 0xffffu) | (static_cast<unsigned>(y) << 16);
    }
    return {house, center};
}

// 0x43afa0, AX worker, DX house, plain RET.
void route_to_base(Memory& m, Heap& heap, std::span<std::uint8_t> maps, MainMenu::AiTrace* trace,
                   unsigned id, unsigned from, unsigned house, unsigned center) {
    const auto u = unit(m, thing(id));
    take(flag_op(m, u + 35, 0x2000000, 2));
    const auto corner = m.u32(thing(house) + 4, 0x43b020);
    const auto dir = direction_to(center, from);
    // The switch at 0x43b0ac uses fixed offsets from the upper left.
    constexpr int dx[] = {0, 4, 4, 4, 0, -1, -1, -1};
    constexpr int dy[] = {-1, -1, 0, 4, 4, 4, 0, -1};
    auto x = static_cast<std::int16_t>(low(corner) + dx[dir]);
    auto y = static_cast<std::int16_t>(high(corner) + dy[dir]);
    const auto available = [&](std::int16_t col, std::int16_t row) {
        if (trace) trace->base_cells.push_back((col & 65535u) | (static_cast<unsigned>(row) << 16));
        const auto other = take(thing_at(m, 1, col & 255, row & 255));
        return (!other || other == house) && take(passable(m, -1, col, row, 0));
    };
    if (!available(x, y)) {
        // 0x43ae00 (horizontal), 0x43aebc (vertical). EAX center, EDX step,
        // EBX far edge, ECX output pair, stack house, RET 4.
        enum Edge { top, right, bottom, left };
        struct Scan { Edge edge; int step; };
        constexpr Scan scans[8][4] = {
            {{top, 1}, {right, 0}, {right, 1}, {bottom, 1}},
            {{top, -1}, {right, 1}, {left, 1}, {bottom, -1}},
            {{right, -1}, {bottom, -1}, {top, -1}, {left, -1}},
            {{bottom, -1}, {right, -1}, {left, -1}, {top, -1}},
            {{right, 1}, {top, -1}, {right, -1}, {top, 1}},
            {{bottom, 1}, {left, -1}, {top, 1}, {right, -1}},
            {{left, 1}, {top, 1}, {right, 1}, {bottom, 1}},
            {{top, 1}, {left, 1}, {right, 1}, {bottom, 1}},
        };
        const auto scan = [&](Edge edge, int step) {
            // 0x43b11d passes zero. Neither signed loop at 0x43af61 runs.
            if (!step) return false;
            const bool horizontal = edge == top || edge == bottom;
            const int fixed = edge == right || edge == bottom ? 2 : -3;
            const int end = step == 1 ? 2 : -3;
            for (int offset = step == 1 ? -3 : 2; offset != end; offset += step) {
                const auto col = static_cast<std::int16_t>(low(center) + (horizontal ? offset : fixed));
                const auto row = static_cast<std::int16_t>(high(center) + (horizontal ? fixed : offset));
                if (!available(col, row)) continue;
                x = col;
                y = row;
                return true;
            }
            return false;
        };
        // 0x43b6aa replaces the preferred cell only on success.
        for (const auto& [edge, step] : scans[dir])
            if (scan(edge, step)) break;
    }
    m.w16(u + 2, house, 0x43b6ca);
    const auto source = take(thing_position(m, id));
    m.w16(u + 84, x, 0x43b6f0);
    m.w16(u + 86, y, 0x43b713);
    take(set_unit_state(m, id, 9));
    const unsigned goal = (x & 65535u) | (static_cast<unsigned>(y) << 16);
    if (trace) trace->routes.push_back({id, source, goal, 0x42da38});
    const auto result = take(unit_route(m, heap, id, source, goal));
    if (trace) trace->base_edge_route = {id, source, goal, result};
    if (result) take(start_unit_move(m, maps, id));
}

struct Opening {
    MainMenu& menu;
    Memory& m;
    Heap& heap;
    WatcomRand& rng;
    std::span<std::uint8_t> maps;
    MainMenu::AiTrace* trace;
    bool minimap_clip = false;

    // 0x472690 scans columns first, including both endpoints.
    SearchResult search(unsigned id, SearchStack stack = {}) {
        if (m.u8(0x4b266b, 0x4726b8)) return {};
        const auto t = thing(id);
        const auto searcher = m.u8(t + 1, 0x4726e2);
        if (searcher != 2 && searcher != 3) throw Unmapped{0x472725};
        const bool vehicle = searcher == 3;
        const auto subtype = m.u8(t, vehicle ? 0x472725 : 0x472704);
        const int radius = 3 + (vehicle
            ? std::max(m.u8(0x4b4807 + 28 * subtype, 0x47273d), m.u8(0x4b481e + 28 * subtype, 0x472743))
            : std::max(m.u8(unit(m, t) + 0x1c, 0x47270d), m.u8(0x4b3c45 + 32 * subtype, 0x472713)));
        const auto p = take(thing_position(m, id));
        if (vehicle && !m.u8(t + 24, 0x472781)) return {};
        unsigned best = 0, health = 0, distance = 9999;  // ESI at 0x4726a7
        auto ranked_kind = searcher;  // [ESP+0xa0] at 0x472f3f
        for (int x = low(p) - radius; x <= low(p) + radius; ++x) {
            if (x < 0 || x > 191) continue;
            for (int y = high(p) - radius; y <= high(p) + radius; ++y) {
                if (y < 0 || y > 191) continue;
                if (trace) trace->cells.push_back(id | (unsigned(x) << 16) | (unsigned(y) << 24));
                const auto n = candidate(m, id, x, y, stack, trace);
                if (!n) continue;
                const auto a = thing(n);
                const auto owner = m.u8(t + 24, 0x472871);
                if (!owner) {
                    // 0x47292a..0x47299c ranks cells by distance alone.
                    const auto kind = m.u8(a + 1, 0x47292a);
                    if (kind != 2 && kind != 3 && m.u8(t, 0x47293a) != 1) continue;
                    const int dx = x - low(p), dy = y - high(p);
                    const auto d = integer_root(dx * dx + dy * dy);
                    if (d < distance) {
                        best = n;
                        distance = d;
                    }
                    continue;
                }
                if (m.u8(0x4b3c38 + 32 * m.u8(a, 0x472891), 0x47289a) != 1) {
                    bool promote = false;
                    if (best) {
                        const auto kind = m.u8(a + 1, 0x4729b0);
                        if (kind == 1) {
                            // 0x4729c6. Remember a house for this pair of owners
                            // even though it cannot displace a kind-2 target.
                            const auto other = m.u8(a + 24, 0x4729d4);
                            const auto slot = 0x588074u + 0x7628 * owner + 4 * other;
                            const auto cell = static_cast<std::int32_t>(m.u32(slot, 0x4729f1));
                            if (cell != -1) {
                                if (trace) trace->house_lookups.push_back({id, n, slot, static_cast<unsigned>(cell)});
                                const auto old = take(thing_at(m, 1, cell % 192, cell / 192));
                                if (old && m.u8(thing(old) + 24, 0x472a45) == other) continue;
                            }
                            const auto pos = m.u32(a + 4, cell == -1 ? 0x472a96 : 0x472a5b);
                            m.w32(slot, high(pos) * 192 + low(pos), cell == -1 ? 0x472ab0 : 0x472a8e);
                            continue;
                        }
                        // 0x472ab6..0x472c29. A unit replaces a vehicle
                        // unconditionally. Only units compete after that.
                        promote = ranked_kind == 3 && kind == 2;
                        if (promote) ranked_kind = 2;
                        else if (kind != ranked_kind) continue;
                    }
                    // 0x472f32 uses the searcher's kind even if the first
                    // candidate's slot belongs to a different table.
                    const unsigned hp = ranked_kind == 3
                        ? m.u8(0x4e9815 + 40 * m.u16(a + 2, best ? 0x472c0f : 0x472f78),
                               best ? 0x472c1e : 0x472f89)
                        : m.u16(unit(m, a) + 16, !best ? 0x472f6f : promote ? 0x472bce : 0x472ae6);
                    if (best && !promote && hp > health) continue;
                    const int dx = x - low(p), dy = y - high(p);
                    const auto d = integer_root(dx * dx + dy * dy);
                    if (best && !promote && hp == health && d >= distance) continue;
                    best = n;
                    health = hp;
                    distance = d;
                    continue;
                }
                const auto pos = m.u32(a + 4, 0x4728aa);
                m.w32(0x587b13 + 0x7628 * owner + 4 * m.u8(a + 24, 0x4728e8),
                      high(pos) * 192 + low(pos), 0x4728ee);
                return {n, y, best};
            }
        }
        return {best, high(p) + radius + 1, best};
    }

    // 0x473f64, mode and thing followed by an optional direction.
    void wander(unsigned head) {
        const auto tail = m.u32(head + 8, 0x473f6f);
        const auto id = m.u32(tail, 0x473f72);
        const auto t = thing(id), u = unit(m, t);
        const auto flags = m.u8(u + 0x25, 0x473f64);
        if ((flags & 128) || m.u8(t + 1, 0x473fa2) != 2 || m.u8(u + 0x15, 0x473ffb) ||
            (m.u8(t + 16, 0x473fdb) & 2)) return;
        const bool mode = m.u32(head, 0x473f89) != 0;
        int roll = 0;
        if (mode) {
            if ((flags & 64) && (m.u8(t + 20, 0x474289) & 64)) {
                // 0x474296 consumes event 6 before the usual wander rolls.
                take(flag_op(m, t + 20, 64, 2));
                if (find_ground(id, take(thing_position(m, id)))) {
                    take(flag_op(m, unit(m, t) + 35, 0x400000, 2));
                } else {
                    take(add_event(m, id, 10, 6, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                }
                return;
            }
            rng.next();
            if (rng.next() % 100 < 5) return;
            roll = rng.next() % 100;
        } else if (rng.next() % 100 != 5) return;

        int x = low(m.u16(t + 4, 0x474367)), y = low(m.u16(t + 6, 0x474373));
        if (house_type(m, x, y)) move_to_house_exit(m, maps, id);
        unsigned from = 0;
        if (mode) from = take(thing_position(m, id));
        const auto direction = mode ? m.u32(tail + 8, 0x4743c2) : 0;
        bool random_step = roll < 15;
        if (direction) {
            const auto step = m.u32(0x4b3ac4 + 4 * m.u32(direction, 0x4743cd), 0x4743d3);
            const int px = low(x + low(step)), py = low(y + high(step));
            random_step = !take(passable(m, id, px, py, 0)) || rng.next() % 4 == 0 ||
                          house_type(m, px, py) != house_type(m, low(from), high(from));
            if (!random_step) {
                x = px;
                y = py;
            }
        }
        if (random_step) {
            constexpr int delta[] = {0, -1, 1};
            x += delta[rng.next() % 3];
            y += delta[rng.next() % 3];
        } else if (!direction) {
            const auto step = m.u32(0x4b3ac4 + 4 * m.u8(u + 0x14, 0x47452d), 0x474538);
            x += low(step);
            y += high(step);
        }
        x = std::clamp(low(x), 1, 190);
        y = std::clamp(low(y), 1, 190);
        if (!mode) from = take(thing_position(m, id));
        if (!take(passable(m, id, x, y, 0))) return;
        if (house_type(m, x, y) != house_type(m, low(from), high(from))) return;
        const unsigned to = x | (y << 16);
        if (!mode && blocked_line(m, from, to)) return;
        m.w16(u + 0x54, x, 0x474642);
        m.w16(u + 0x56, y, 0x47464d);
        if (!mode) take(set_unit_state(m, id, 0));
        m.w8(u + 0x14, direction_to(from, to), 0x474673);
        if (mode) take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 0x23, 0x1000, 2));
        if (!mode && m.u8(t + 1, 0x47422d) == 2 && m.u8(t, 0x474236) == 4) {
            const auto node = take(calloc_41056c(m, heap, 12));
            m.w32(node, to, 0x4403eb);
            replace_route(m, heap, u, node);
            return;
        }
        if (trace) trace->routes.push_back({id, from, to, 0x42da38});
        if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
    }

    // 0x478288 and 0x4782c8 call 0x4746e4 with EAX thing and EDX
    // radius (3 for subtype 7, 1 for 10), plain RET. Unlike the
    // group assignment path this resets the frame and makes no sound.
    void neighbors(unsigned id, int radius) {
        const auto t = thing(id);
        const int cx = high(m.u32(t + 2, 0x4746fa)), cy = high(m.u32(t + 4, 0x4746f3));
        const auto u = unit(m, t);
        const auto state = m.u8(u + 21, 0x47472b);
        if (state == 2 || state == 3) return;
        for (int y = cy - radius; y <= cy + radius; ++y)
            for (int x = cx - radius; x <= cx + radius; ++x) {
                const auto other = take(thing_at(m, 2, x, y));
                if (!other || other == id) continue;
                const auto owner = m.u8(thing(other) + 24, 0x474787);
                if (!owner || !(m.u8(0x544194 + 257 * (owner - 1), 0x4747a3) & 4)) continue;
                const auto sub = m.u8(t, 0x4747ba);
                if (sub == 7 || sub == 10) {
                    take(flag_op(m, u + 35, 0x10000, 2));
                    take(set_unit_state(m, id, sub == 7 ? 84 : 82));
                    m.w8(t + 8, 0, sub == 7 ? 0x474850 : 0x47480d);
                }
                return;
            }
    }

    // 0x47841e/43 build a kind-3 argument. 0x47325c takes EAX
    // pointing to the node and returns without freeing it when busy.
    void neutral_order(unsigned id, unsigned target) {
        const auto pair = take(calloc_41056c(m, heap, 8));
        m.w32(pair, id, 0x478439);
        m.w32(pair + 4, target, 0x478440);
        const auto head = take(new_arg(m, heap, pair, 3));
        const auto t = thing(id), u = unit(m, t);
        if (m.u8(u + 37, 0x473288) & 128) return;
        const auto state = m.u8(u + 21, 0x4732a4);
        if (m.u8(t + 1, 0x473295) == 2 && state != 2 && state != 3) {
            take(flag_op(m, u + 35, 0x800000, 1));
            if (m.u8(t + 19, 0x473301) & 128) {
                const auto a = thing(target);
                const auto cell = (192 * m.u16(a + 6, 0x473315) + m.u16(a + 4, 0x47331f)) & 65535;
                take(unit_target_order(m, heap, maps, id, target, cell));
            }
        }
        take(free_args(m, heap, head));
    }

    // 0x473c08, AX id, plain RET. The quotient of thing +25 bounds
    // the column, the remainder bounds the row.
    void wander(unsigned id, unsigned t, unsigned u) {
        if (rng.next() % 100 > 20) return;
        const auto home = m.u16(t + 25, 0x473c39);
        const auto axis = [&](int value, int center) {
            const auto sign = rng.next() % 3;
            if (sign) {
                const int offset = rng.next() % 10;
                value += sign == 1 ? -offset : offset;
            }
            return static_cast<unsigned>(std::clamp(value, std::clamp(center - 10, 1, 191),
                                                   std::clamp(center + 10, 1, 191)));
        };
        const auto x = axis(static_cast<std::int16_t>(m.u16(t + 4, 0x473d47)), home / 192);
        const auto y = axis(static_cast<std::int16_t>(m.u16(t + 6, 0x473d54)), home % 192);
        const auto from = take(thing_position(m, id));
        const auto to = x | (y << 16);
        m.w32(u + 84, to, 0x473ea1);
        m.w8(u + 20, direction_to(from, to), 0x473ed8);
        const auto node = take(calloc_41056c(m, heap, 12));
        m.w32(node, to, 0x473eef);
        replace_route(m, heap, u, node);
        take(flag_op(m, t + 16, 2, 1));
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
    }

    // 0x477e7c walks the global list, including neutral units.
    void neutral(unsigned owner, bool minimap_outline) {
        for (auto id = m.u16(0x4b26d0, 0x477e7c); id; id = m.u16(thing(id) + 0x4d, 0x47833e)) {
            const auto t = thing(id);
            if (m.u8(t + 0x18, 0x477e7c) != owner) continue;
            const auto kind = m.u8(t + 1, 0x477e7c);
            if (kind != 8 && kind != 2) continue;
            const auto u = unit(m, t);
            const auto state = m.u8(u + 0x15, 0x477e7c), sub = m.u8(t, 0x477e7c);
            if (state == 2 || state == 3) continue;
            const bool busy = m.u8(t + 16, 0x477e7c) & 2;
            if (kind == 8) {
                if ((sub == 8 || sub == 9) && !busy && !state) wander(id, t, u);
                continue;
            }
            const auto flags = m.u8(u + 0x25, 0x477e7c);
            switch (sub) {
            case 1:
                if (flags & 2) continue;
                [[fallthrough]];
            case 0: case 4: case 5: case 11:
                if (!busy && !state) {
                    const bool mode = sub == 1 || (sub == 11 && !m.u32(t + 0x31, 0x477e7c));
                    const auto tail = take(new_arg(m, heap, id, 0));
                    const auto head = take(new_arg(m, heap, mode, 0));
                    m.w32(head + 8, tail, 0x45ebac);
                    wander(head);
                    take(free_args(m, heap, head));
                }
                break;
            case 2: continue;
            case 3:
                if (!m.u32(u + 97, 0x47809c)) {
                    // 0x47808d. Each owner supplies one reachable base by
                    // center distance. Compare their origins with 0x44a68c.
                    const auto from = m.u32(t + 4, 0x478100);
                    unsigned best = 99999, goal = 0;
                    for (unsigned i = 0; i < 8; ++i) {
                        if (m.u8(0x544194 + 257 * i, 0x4780c3) & 8) continue;
                        const auto house = nearest_base(m, i + 1, from).first;
                        if (!house) continue;
                        const auto pos = m.u32(thing(house) + 4, 0x478106);
                        const unsigned dx = low(from) - low(pos), dy = high(from) - high(pos);
                        const auto distance = integer_root(dx * dx + dy * dy);
                        if (distance >= best) continue;
                        best = distance;
                        goal = house;
                    }
                    if (goal) {
                        m.w32(u + 97, 4, 0x47818f);
                        m.w32(u + 101, goal, 0x478199);
                        m.w16(u + 12, low(from), 0x4781ad);
                        m.w16(u + 14, high(from), 0x4781b4);
                    }
                }
                break;
            case 7: case 10:
                if (flags & 1) {
                    neighbors(id, sub == 7 ? 3 : 1);
                    continue;
                }
                if (state == (sub == 7 ? 0x54 : 0x52)) continue;
                break;
            default: break;
            }
            if ((m.u8(u + 36, 0x47833e) & 1) || (m.u8(t + 16, 0x478366) & 2)) continue;
            const auto slot = minimap_outline ? SearchStack::outline : SearchStack::unknown;
            const auto target = search(id, {slot, 0}).target;
            if (!target || m.u16(u + 2, 0x478390)) continue;
            for (auto node = m.u32(t + 49, 0x47839e); node; node = m.u32(node + 4, 0x478428)) {
                const auto member = m.u32(node, 0x4783af);
                if (member == id) continue;
                const auto other = unit(m, thing(member));
                if (!m.u8(other + 21, 0x4783cb) && !(m.u8(other + 36, 0x4783f3) & 2))
                    neutral_order(member, target);
            }
            neutral_order(id, target);
        }
    }

    // 0x492c10 and 0x492bd0. EAX player, plain RET.
    bool has_location(unsigned table) const {
        for (unsigned i = 0; i < 12; ++i) {
            if ((m.u8(0x544194 + 257 * i, 0x492c1d) & 4) &&
                m.u32(table + 4 * i, 0x492c26) != 0xffffffff) return true;
        }
        return false;
    }

    // 0x4770e8, AX thing, EAX result, plain RET.
    bool active_fighter(unsigned t) const {
        const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x4770ff), 0x477108);
        return (m.u8(t + 16, 0x47710e) & 128) && category >= 5 && category <= 10;
    }

    // 0x47714c, EAX player, DL 1 counts all, DL 0 only unassigned.
    unsigned count_units(unsigned k, bool all = true) const {
        unsigned count = 0;
        for (auto id = m.u16(0x5441a5 + 257 * (k - 1), 0x477159); id;
             id = m.u16(thing(id) + 0x3d, 0x4771df)) {
            const auto t = thing(id);
            const bool active = active_fighter(t);
            // 0x47719b uses an absolute address even when the current id changes.
            if (!all) {
                if (active && !m.u32(unit(m, t) + 97, 0x4771c4) && !m.u8(unit(m, t) + 21, 0x4771cd)) ++count;
            } else if (active || m.u8(0x4b3c38 + 32 * m.u8(t, 0x4770ff), 0x477108) == 4 ||
                       m.u8(0x4b3c38 + 32 * m.u8(0x504aec, 0x47719b), 0x4771a3))
                ++count;
        }
        if (trace) trace->count = {k, all, count};
        return count;
    }

    // 0x4790cc, EAX player, DX category, AX thing, RET.
    unsigned house(unsigned k, unsigned category) const {
        for (auto id = m.u16(0x5441a1 + 257 * (k - 1), 0x4790d9); id;
             id = m.u16(thing(id) + 61, 0x479109))
            if (m.u8(0x4b5e4c + 24 * m.u8(thing(id), 0x4790ed), 0x4790f8) == category) return id;
        return 0;
    }

    // 0x47ac2c, EAX player, RET. The x87 division is stored as double,
    // then rounded to single before comparing. Ties use the signed score.
    unsigned best_action(unsigned k, unsigned side) const {
        float best = -1;
        int best_score = 0;
        unsigned chosen = ~0u;
        for (unsigned j = 11; j <= 17; ++j) {
            const auto row = 0x4b7acc + 16 * j;
            const int score = static_cast<int>(take(action_score(m, j, k)));
            const int cost = static_cast<int>(take(action_cost(m, m.u32(row, 0x47ac93),
                m.u32(row + 4, 0x47ac86), side, m.u32(row + 8, 0x47ac7c) - 1)));
            const float ratio = cost ? static_cast<float>(static_cast<double>(score) / cost) : 0;
            if (ratio > best || (ratio == best && score > best_score)) {
                best = ratio;
                best_score = score;
                chosen = j;
            }
        }
        return chosen;
    }

    // 0x490a1c, EAX player, plain RET. At least one category 1
    // house and all six interior cells of every such house occupied.
    bool staffed_houses(unsigned k) {
        bool found = false;
        for (auto h = m.u16(0x5441a1 + 257 * (k - 1), 0x490a2b); h;
             h = m.u16(thing(h) + 61, 0x490af7)) {
            const auto t = thing(h);
            if (m.u8(0x4b5e4c + 24 * m.u8(t, 0x490a4b), 0x490a54) != 1) continue;
            found = true;
            const auto pos = m.u32(t + 4, 0x490a67);
            for (int y = high(pos) + 1; y <= high(pos) + 2; ++y)
                for (int x = low(pos) + 1; x <= low(pos) + 3; ++x) {
                    if (trace) trace->staffing_cells.push_back({x, y});
                    const auto n = take(thing_at(m, 2, x, y));
                    if (!n || m.u8(0x4b3c38 + 32 * m.u8(thing(n), 0x490ac1), 0x490ad0) != 4)
                        return false;
                }
        }
        return found;
    }

    // 0x490b44, EAX player, RET. Accumulate the two request words.
    void requests(unsigned k, unsigned p, unsigned a, unsigned side) {
        constexpr unsigned bits[] = {128, 1024, 2048, 256, 512, 4096, 8192};
        const auto chosen = best_action(k, side);
        const auto add = [&](unsigned bits) { m.w32(a, m.u32(a, 0) | bits, 0x490c4a); };
        if (chosen != ~0u) add(bits[chosen - 11]);
        const auto workers = take(count_free_workers(m, k));
        if (workers >= 2 && m.u8(p + 0x544145, 0x490be8) <= 4 && !m.u8(a + 8, 0x490bf8)) add(32);
        if ((m.u8(a, 0x490c0e) & 64) && staffed_houses(k)) add(0x20000000);
        if (workers >= 2 && (m.u32(a, 0x490c34) & 0x4000001f)) {
            add(32);
            if (!take(first_off_map(m, k, 4))) add(64);
        } else add(64);
        // 0x490c97 tests two unit counts in faction-specific order.
        if (side < 4) {
            constexpr unsigned masks[] = {0x7c0, 0x1e0, 0x1f8, 0x70180};
            constexpr unsigned first[] = {0x544155, 0x544160, 0x544169, 0x544173};
            constexpr unsigned second[] = {0x544156, 0x54415f, 0x54416a, 0x544174};
            const unsigned missing = ~m.u32(p + 0x544188, 0x490c97) & masks[side];
            if (missing && (m.u8(p + first[side], 0x490c97) || m.u8(p + second[side], 0x490c97))) {
                // 0x48e434, EAX player, EDX missing tech, EAX result, RET.
                const auto request = side == 3 ? ((missing & 0x70000) << 5) | ((missing & 0x180) << 17)
                                               : missing << (6 * side);
                m.w32(a + 4, m.u32(a + 4, 0x490d4d) | request, 0x490d4d);
            }
        }
        if ((house(k, 0) && house(k, 1)) || house(k, 4)) add(0x98000);
    }

    // 0x490554, EAX player, RET. Pass local copies by address
    // in EDX and EBX to the selectors before committing them.
    unsigned choose_task(unsigned k, unsigned p, unsigned a) {
        auto low = m.u32(a, 0x490568), high = m.u32(a + 4, 0x490575);
        if (low & 0x20000000) throw Unmapped{0x490590};
        if ((low & 64) && take(first_off_map(m, k, 2))) {
            const auto side = m.u8(p + 0x544122, 0x49066d);
            const auto type = static_cast<std::uint32_t>(static_cast<std::int16_t>(
                m.u16(0x4b79f4 + 56 * side, 0x49067c)));
            if (trace) trace->task6 = {k, type, 0};
            if (!take(type_blocked(m, k, type))) {
                // The stack copy stays unchanged until the next selector
                // reloads the player's request word.
                m.w32(a, low & ~64u, 0x4906a3);
                build_task(k, 6);
            }
        }
        if ((low & 32) && take(first_off_map(m, k, 4))) {
            const auto side = m.u8(p + 0x544122, 0x4906dc);
            const auto type = static_cast<std::uint32_t>(static_cast<std::int16_t>(
                m.u16(0x4b79fc + 56 * side, 0x4906eb)));
            if (trace) trace->task7 = {k, type, 0};
            if (!take(type_blocked(m, k, type))) {
                m.w32(a, low & ~32u, 0x490712);
                build_task(k, 7);
            }
        }
        const auto record = [&](unsigned site) {
            if (trace) trace->selectors.push_back({site, low, high});
        };
        if (high & 15) {
            record(0x49073e);
            if (trace) trace->construction_checks.push_back({0x49073e, k, low, high});
            const auto task = take(select_research_task(m, k, low, high));
            if (task != 0xffffffffu) {
                m.w32(a, low, 0x490757);
                m.w32(a + 4, high, 0x490764);
                return task;
            }
        }
        const auto side = m.u8(p + 0x544122, 0x490779);
        constexpr unsigned side_mask[] = {0x7c0, 0x7800, 0x1f8000, 0x3e00000};
        constexpr unsigned sites[] = {0x4907b5, 0x490812, 0x490872, 0x4908cd};
        if (side < 4 && (high & side_mask[side])) {
            record(sites[side]);
            take(update_technology_requests(m, k, low, high));
        }
        record(0x490925);
        const auto apply_reasons = [&](unsigned reasons) {
            // 0x48e538 (EDX reasons, EBX and ECX point to the local words, RET).
            constexpr unsigned masks[] = {0x10000000, 2, 0x40000000, 1, 4, 8, 16, 64,
                                          128, 1024, 2048, 256, 512, 4096, 8192};
            for (unsigned i = 0; i < 15; ++i)
                if (reasons & (1u << i)) low |= masks[i];
            high |= (reasons >> 21) & 12;
            low |= (reasons >> 9) & 0x60000;
        };
        // 0x48eee4. The active task 2 record skips its evaluation.
        if ((low & 2) && !m.u16(a + 0x4a, 0x48ef0d)) {
            if (static_cast<int>(take(evaluate_action(m, k, 0))) > 0) {
                m.w32(a, low & ~2u, 0x49093e);
                m.w32(a + 4, high, 0x49094b);
                return 0;
            }
            const auto reasons = take(build_blocked(m, k, m.u16(0x4b7ad4, 0x48ef52),
                                                     m.u16(p + 0x5441ad, 0x48ef4b)));
            low = m.u32(a, 0x48ef6e);
            high = m.u32(a + 4, 0x48ef7e);
            apply_reasons(reasons);
            m.w32(a, low, 0x48efab);
            m.w32(a + 4, high, 0x48efb3);
        }
        if ((low & 0x40000000) && !m.u16(a + 0x55, 0x48efce)) {
            if (static_cast<int>(take(evaluate_action(m, k, 1))) > 0) {
                m.w32(a, low & ~0x40000000u, 0x49093e);
                m.w32(a + 4, high, 0x49094b);
                return 1;
            }
            const auto reasons = take(build_blocked(m, k, m.u16(0x4b7ae4, 0x48f01e),
                                                     m.u16(p + 0x5441ad, 0x48f017)));
            low = m.u32(a, 0x48f03a);
            high = m.u32(a + 4, 0x48f04a);
            apply_reasons(reasons);
            m.w32(a, low, 0x48f077);
            m.w32(a + 4, high, 0x48f07f);
        }
        if ((low & 1) && !m.u16(a + 0x60, 0x48f09a)) {
            if (static_cast<int>(take(evaluate_action(m, k, 2))) > 0) {
                m.w32(a, low & ~1u, 0x49093e);
                m.w32(a + 4, high, 0x49094b);
                return 2;
            }
            const auto reasons = take(build_blocked(m, k, m.u16(0x4b7af4, 0x48f0e7),
                                                     m.u16(p + 0x5441ad, 0x48f0e0)));
            low = m.u32(a, 0x48f103);
            high = m.u32(a + 4, 0x48f113);
            apply_reasons(reasons);
            m.w32(a, low, 0x48f140);
            m.w32(a + 4, high, 0x48f148);
        }
        // 0x48f14e and 0x48f217 try action 4 before 3.
        for (const unsigned action : {4u, 3u}) {
            const unsigned bit = 1u << (action - 1);
            if (!(low & bit) || m.u16(a + 0x4a + 11 * action, action == 4 ? 0x48f163 : 0x48f22c)) continue;
            if (static_cast<int>(take(evaluate_action(m, k, action))) > 0) {
                m.w32(a, low & ~bit, 0x49093e);
                m.w32(a + 4, high, 0x49094b);
                return action;
            }
            const auto reasons = take(build_blocked(m, k, m.u16(0x4b7ad4 + 16 * action, 0x48f1b0),
                                                     m.u16(p + 0x5441ad, 0x48f1a9)));
            low = m.u32(a, 0x48f1cc);
            high = m.u32(a + 4, 0x48f1dc);
            apply_reasons(reasons);
            m.w32(a, low, 0x48f209);
            m.w32(a + 4, high, 0x48f211);
        }
        if ((low & 16) && !m.u16(a + 0x81, 0x48f2f5)) {
            if (static_cast<int>(take(evaluate_action(m, k, 5))) > 0) {
                // 0x48f318 copies both request words back to the caller,
                // clearing just bit four. 0x49093e commits them before task 5.
                m.w32(a, low & ~16u, 0x49093e);
                m.w32(a + 4, high, 0x49094b);
                return 5;
            }
            const auto reasons = take(build_blocked(m, k, m.u16(0x4b7b24, 0x48f342),
                                                     m.u16(p + 0x5441ad, 0x48f33b)));
            low = m.u32(a, 0x48f35e);
            high = m.u32(a + 4, 0x48f36e);
            apply_reasons(reasons);
            m.w32(a, low, 0x48f39b);
            m.w32(a + 4, high, 0x48f3a3);
        }
        // 0x48e758, first training request.
        record(0x49097c);
        // 0x48e5e8: EAX player, EDX unmet requirements, EBX and ECX
        // point to the local request words, plain RET.
        const auto prerequisites = [&](unsigned type) {
            const auto reasons = take(type_requirements(m, p + 0x5440f8, type, 0));
            if (trace) trace->prerequisites.push_back({k, type, reasons});
            low = m.u32(a, 0x48ed6a);
            high = m.u32(a + 4, 0x48ed7a);
            constexpr unsigned masks[] = {0, 2, 0x40000000, 0, 4, 8, 16, 64,
                                          128, 1024, 2048, 256, 512, 4096, 8192};
            for (unsigned i = 0; i < 15; ++i)
                if (reasons & (1u << i)) low |= masks[i];
            // 0x48e5f6 shifts logically before the faction tests.
            const auto tech = reasons >> 16;
            switch (m.u8(p + 0x544122, 0x48e5f9)) {
            case 0:
                high |= tech & 3;
                if (tech & 4) high |= 8;
                break;
            case 1:
                if (tech & 2) high |= 1;
                if (tech & 4) high |= 8;
                if (tech & 0x4019) high |= 4;
                break;
            case 2:
                if (tech & 1) high |= 2;
                if (tech & 2) high |= 8;
                if (tech & 0x4004) high |= 4;
                break;
            default:
                if (tech & 1) high |= 1;
                if (tech & 2) high |= 32;
                if (tech & 4) high |= 2;
                if (tech & 0x4000) high |= 8;
                if (tech & 0x50) high |= 4;
                if (tech & 32) high |= 0x800000;
                break;
            }
            if (!low) low = 64;
            m.w32(a, low, 0x48eda7);
            m.w32(a + 4, high, 0x48edaf);
        };
        if ((low & 128) && !m.u16(a + 0xc3, 0x48e785)) {
            if (static_cast<int>(take(evaluate_action(m, k, 11))) > 0) {
                m.w32(a, low & ~128u, 0x490995);
                m.w32(a + 4, high, 0x4909a2);
                return 11;
            }
            // 0x48e7bf..0x48e851. The next test reads the updated request.
            const auto type = 11 + 10 * m.u8(p + 0x544122, 0x48e7cb) + m.u16(0x4b7b84, 0x48e7dc);
            prerequisites(static_cast<std::uint16_t>(type));
        }
        if ((low & 0x100) && !m.u16(a + 0xe4, 0x48e866)) {
            if (static_cast<int>(take(evaluate_action(m, k, 14))) > 0) {
                m.w32(a, low & ~0x100u, 0x490995);
                m.w32(a + 4, high, 0x4909a2);
                return 14;
            }
            // 0x48e8e3 passes the decremented type as a word to 0x42b958.
            const auto type = 11 + 10 * m.u8(p + 0x544122, 0x48e8b3) + m.u16(0x4b7bb4, 0x48e8c4);
            prerequisites(static_cast<std::uint16_t>(type));
        }
        // 0x48e939 and 0x48ea21. The caller commits both local
        // request words at 0x490995 and 0x4909a2 on success.
        for (unsigned task : {12, 16}) {
            const unsigned mask = task == 12 ? 0x400 : 0x1000;
            if (!(low & mask) || m.u16(a + 0x4a + 11 * task, task == 12 ? 0x48e94e : 0x48ea36)) continue;
            if (static_cast<int>(take(evaluate_action(m, k, task))) > 0) {
                m.w32(a, low & ~mask, 0x490995);
                m.w32(a + 4, high, 0x4909a2);
                return task;
            }
            const auto side = m.u8(p + 0x544122, task == 12 ? 0x48e99b : 0x48ea83);
            const auto type = 11 + 10 * side + m.u16(0x4b7ad4 + 16 * task, task == 12 ? 0x48e9ac : 0x48ea94);
            prerequisites(static_cast<std::uint16_t>(type));
        }
        // 0x48eb09 and 0x48ebed. Task 15 precedes 13, and a failed
        // prerequisite check can change the next request word.
        for (unsigned task : {15, 13}) {
            const unsigned mask = task == 15 ? 0x200 : 0x800;
            if (!(low & mask) || m.u16(a + 0x4a + 11 * task, task == 15 ? 0x48eb1e : 0x48ec02)) continue;
            if (static_cast<int>(take(evaluate_action(m, k, task))) > 0) {
                m.w32(a, low & ~mask, 0x490995);
                m.w32(a + 4, high, 0x4909a2);
                return task;
            }
            const auto type = 11 + 10 * m.u8(p + 0x544122, 0x48eb6b) + m.u16(0x4b7ad4 + 16 * task, 0x48eb7c);
            prerequisites(static_cast<std::uint16_t>(type));
        }
        if ((low & 0x2000) && !m.u16(a + 0x105, 0x48ece6)) {
            if (static_cast<int>(take(evaluate_action(m, k, 17))) > 0) {
                m.w32(a, low & ~0x2000u, 0x48ed12);
                m.w32(a + 4, high, 0x48ed17);
                return 17;
            }
            prerequisites(11 + 10 * m.u8(p + 0x544122, 0x48ed33) + m.u16(0x4b7be4, 0x48ed44));
        }
        if ((low & 0x10000) && !m.u16(a + 0x1e1, 0x48edc6)) {
            if (static_cast<int>(take(evaluate_action(m, k, 37))) > 0) throw Unmapped{0x48ede7};
            // 0x48ee21 selects 0x43..0x46, then 0x48ee55 decrements.
            const auto side = m.u8(p + 0x544122, 0x48ee11);
            if (side > 3) throw Unmapped{0x48ee4f};
            prerequisites(66 + side);
        }
        m.w32(a, low, 0x4909c4);
        m.w32(a + 4, high, 0x4909d1);
        return ~0u;
    }

    // 0x474888, EAX player, EDX worker class, EBX house category, RET.
    unsigned nearest_worker(unsigned k, unsigned category, unsigned worker_class = 2) {
        auto id = m.u16(0x5441a9 + 257 * (k - 1) + 4 * worker_class, 0x4748a6);
        if (!id) return 0;
        const auto h = house(k, category);
        if (!h) return 0;
        // Both 0x47490e and 0x47491c load T+6. The type table is
        // indexed by the requested category, not the found subtype.
        const auto base = m.u16(thing(h) + 6, 0x47490e);
        const int x = low(base + m.u16(0x4b5e4f + 24 * category, 0x474907));
        const int y = low(base + m.u16(0x4b5e51 + 24 * category, 0x474923));
        unsigned best = 99999, result = 0;
        for (; id; id = m.u16(thing(id) + 65, 0x474a39)) {
            const auto t = thing(id);
            const auto flags = m.u8(t + 16, 0x47493c);
            if (!(flags & 128)) continue;
            const auto u = unit(m, t);
            const auto state = m.u8(u + 21, 0x474958);
            if (state == 2 || state == 3 || take(thing_engaged(m, id))) continue;
            const auto order = m.u32(u + 97, 0x47499d);
            if (order && order != 40) continue;
            if (state && ((state != 7 && state != 8) || !(flags & 2))) continue;
            const auto pos = m.u32(t + 4, 0x4749e8);
            const unsigned dx = low(pos) - x, dy = high(pos) - y;
            const auto distance = integer_root(dx * dx + dy * dy);
            if (trace) trace->worker_distances.push_back({id, dx * dx + dy * dy});
            if (distance < best) {
                best = distance;
                result = id;
            }
        }
        return result;
    }

    // Common 0x48a684 entry for local commands 13, 89, 97 and 129–132, RET 4.
    bool begin_command(unsigned t, unsigned u, unsigned command = ~0u) {
        m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
        if (m.u8(t + 1, 0x48a7b1) == 3) {
            take(flag_op(m, t + 16, 4, 2));
            if (m.u8(t + 16, 0x41cb8a) & 1) throw Unmapped{0x41cb98};
            return true;
        }
        m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
        const auto state = m.u8(u + 21, 0x48a847);
        if (state == 2 || state == 3 || (m.u8(t + 18, 0x48a847) & 32)) {
            // Command 146 has the same flag operations at 0x48b05d and 0x48b49d.
            if (command == 146) return true;
            // 0x48b002 and 0x48b012 skip these orders at 0x48d9ae.
            if (command == 0 || command == 9 || (command >= 50 && command < 70) || (command >= 89 && command <= 91) ||
                (command >= 25 && command <= 28) || command == 93 || command == 94 ||
                command == 96 || command == 97 || command == 98 || command == 136 || command == 137)
                return false;
            throw Unmapped{0x48a851};
        }
        return true;
    }

    // 0x44eeba and 0x499e7e -> 0x48a684, DX thing, BX 89, CX and stack word zero.
    template <typename Cancel>
    void stop_unit_command(unsigned id, Cancel cancel) {
        const auto t = thing(id);
        if (m.u8(t + 1, 0x48a7b1) != 2) throw Unmapped{0x48d1b6};
        const auto u = unit(m, t);
        if (!begin_command(t, u, 89)) return;
        take(stow_unit(m, maps, id));
        cancel(m.u8(u + 21, 0x48bd3f));
        m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x48bd44), 0x48bd58), 0x48bd5e);
        m.w16(u + 2, 0, 0x48bd87);
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        replace_route(m, heap, u, 0);
        m.w8(t + 37, 0, 0x48bdee);
        take(flag_op(m, t + 16, 0x60010, 2));
        m.w32(u + 97, 0, 0x48be17);
        m.w32(u + 101, 0, 0x48be21);
    }

    // 0x474cb4, cases 11–17. Each case passes EDX class and EBX house
    // category to 0x474888. The allocated destination survives the command.
    void train_worker(unsigned k, unsigned task) {
        struct Training {
            unsigned entry, category, worker_class, command, point_pc, slot_pc, flag_pc;
        };
        constexpr Training jobs[]{
            {0x474e2b, 0x4b7984, 2, 129, 0x474ec9, 0x474ede, 0x474f19},
            {0x474f54, 0x4b798c, 2, 130, 0x474ff2, 0x475007, 0x475042},
            {0x47507d, 0x4b7990, 5, 129, 0x47511b, 0x47512e, 0x475167},
            {0x4751a2, 0x4b7994, 2, 131, 0x475240, 0x475255, 0x475290},
            {0x4752cb, 0x4b7998, 7, 129, 0x475369, 0x47537e, 0x4753b9},
            {0x4753f4, 0x4b799c, 2, 132, 0x475492, 0x4754a4, 0x4754dd},
            {0x475518, 0x4b79a0, 9, 129, 0x4755b6, 0x4755cb, 0x475606}
        };
        const auto& job = jobs[task - 11];
        const auto category = m.u32(job.category, job.entry + 9);
        const auto id = nearest_worker(k, category, job.worker_class);
        if (!id) return;
        const auto t = thing(id), u = unit(m, t);
        const auto state = m.u8(u + 21, job.entry + 0x36);
        if (state == 2 || state == 3) return;
        // 0x474a58, EAX player, EDX category, RET.
        const auto h = house(k, category);
        if (!h) throw Unmapped{job.point_pc};
        const auto point = take(calloc_41056c(m, heap, 4));
        m.w32(point, m.u32(thing(h) + 4, 0x474aba), 0x474ac2);
        const auto x = m.u16(point, job.point_pc) + 1, y = m.u16(point + 2, job.point_pc) + 1;
        if (job.command == 129) {
            m.w16(point, x, job.point_pc);
            m.w16(point + 2, y, job.point_pc);
        } else {
            m.w16(point + 2, y, job.point_pc);
            m.w16(point, x, job.point_pc);
        }
        m.w16(0x587b54 + 0x7628 * k + 11 * task, id, job.slot_pc);
        take(flag_op(m, u + 35, 0x800000, 1));
        if (!(m.u8(t + 19, job.flag_pc) & 128)) return;
        const unsigned cell = (m.u16(point + 2, job.flag_pc + 13) * 192 + m.u16(point, job.flag_pc + 19)) & 0xffff;
        const auto local = m.u32(0x4ba4b4, job.flag_pc + 40);
        if (trace) trace->build_command = {local, id, job.command, 0, cell};
        if (!local) throw Unmapped{0x489144};
        route_to_training(id, 25 + (job.command - 129), cell);
    }

    // 0x48b61b, 0x48b68c, 0x48b6fd and 0x48b1a4.
    void route_to_training(unsigned id, unsigned state, unsigned cell) {
        const auto t = thing(id), u = unit(m, t);
        if (!begin_command(t, u, state)) return;
        const auto to = (cell / 192 << 16) | (cell % 192);
        constexpr unsigned goals[] = {0x48b621, 0x48b692, 0x48b703, 0x48b1aa};
        constexpr unsigned orders[] = {0x48b679, 0x48b6ea, 0x48b75b, 0x48b202};
        m.w32(u + 84, to, goals[state - 25]);
        take(set_unit_state(m, id, state));
        const auto from = m.u32(t + 4, 0x48b648);
        if (trace) trace->routes.push_back({id, from, to, 0x42da38});
        if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
        m.w32(u + 97, 19, orders[state - 25]);
    }

    // 0x474cb4, EAX player, EDX task. Case 2 starts at 0x475a40.
    // 0x4757dd reads the centered point after 0x4105a8 releases it.
    void record_base_area(unsigned k, int x, int y, unsigned worker) {
        const unsigned offset = 0x7628 * k;
        const unsigned areas = 0x587ede + offset;
        // 0x491168, EAX player, EDX x, EBX y, plain RET. Scan all 20
        // rectangles even when the insertion index is still zero.
        for (unsigned i = 0; i < 20; ++i) {
            const unsigned r = areas + 20 * i;
            if (x >= static_cast<std::int16_t>(m.u16(r, 0x49117e)) &&
                x <= static_cast<std::int16_t>(m.u16(r + 4, 0x491185)) &&
                y >= static_cast<std::int16_t>(m.u16(r + 2, 0x49118f)) &&
                y <= static_cast<std::int16_t>(m.u16(r + 6, 0x491198))) return;
        }
        const auto count = m.u8(0x58806e + offset, 0x4757f4);
        const auto r = areas + 20 * count;
        const int width = m.u8(0x4b5e54, 0x475800);
        const int height = m.u8(0x4b5e53, 0x475816);
        m.w16(r, clamp_cell(x - 20), 0x475836);
        m.w16(r + 2, clamp_cell(y - 20), 0x475843);
        m.w16(r + 4, clamp_cell(x + width + 20), 0x475857);
        m.w16(r + 6, clamp_cell(y + height + 20), 0x475867);
        m.w16(r + 8, worker, 0x47586f);
        m.w8(0x58806e + offset, m.u8(0x58806e + offset, 0x475877) + 1, 0x475877);
    }

    // 0x474b10, EAX player, EAX thing or zero, plain RET. The command
    // dispatcher checks the seated flag only after this search returns.
    unsigned idle_caster(unsigned k) const {
        for (auto id = m.u16(0x5441cd + 257 * (k - 1), 0x474b19); id;
             id = m.u16(thing(id) + 65, 0x474b50)) {
            const auto u = unit(m, thing(id));
            if (!m.u8(u + 21, 0x474b3b) && m.u32(u + 97, 0x474b44) != 19) return id;
        }
        return 0;
    }

    void build_task(unsigned k, unsigned task) {
        if (task == 6 || task == 7) {
            // 0x474ce6 and 0x474d53 repeat the lookup and push the player
            // before the worker in the argument chain for 0x473068.
            const auto id = take(first_off_map(m, k, task == 7 ? 4 : 2));
            if (trace) (task == 6 ? trace->task6 : trace->task7)[2] = id;
            const auto tail = take(new_arg(m, heap, id, 0));
            const auto head = take(new_arg(m, heap, k, 0));
            m.w32(head + 8, tail, task == 7 ? 0x474d89 : 0x474d1c);
            // 0x473068, EAX argument chain, plain RET.
            const auto worker = m.u32(m.u32(head + 8, 0x47306f), 0x473072);
            const auto t = thing(worker), u = unit(m, t);
            if (!(m.u8(u + 37, 0x473093) & 128)) {
                take(flag_op(m, u + 35, 0x800000, 1));
                if (m.u8(t + 19, 0x4730b3) & 128) throw Unmapped{0x4730d9};
            }
            take(free_args(m, heap, head));
            m.w32(u + 97, 0, task == 7 ? 0x474db0 : 0x474d43);
            return;
        }
        if (task >= 32 && task <= 36) {
            const auto player = 0x5440f8 + 257 * (k - 1);
            if ((m.u8(player + 0x9c, 0x47610e) & 8) && m.u8(player + 0x2a, 0x47611b) == 3 &&
                m.u8(player + 0x7c, 0x476125) && m.u8(player + 0x7b, 0x47612f)) {
                if (const auto id = idle_caster(k)) {
                    const auto t = thing(id), u = unit(m, t);
                    m.w8(u + 39, m.u8(u + 39, 0x47616f) | 4, 0x47617d);
                    take(flag_op(m, u + 35, 0x800000, 1));
                    if (m.u8(t + 19, 0x476192) & 128) {
                        if (trace) trace->build_command = {m.u32(0x4ba4b4, 0x4761a6), id, 67, 0, 0};
                        menu.local_spell_command(id, 67, 0);
                    }
                    return;
                }
            }
            // 0x476925, 0x47674a, 0x4761b7, 0x47639f and 0x476567.
            struct WorkerChoice { unsigned category, first, retry, target_pc, task_pc, slot_pc, flag_pc; };
            constexpr WorkerChoice choices[]{
                {5, 2, 3, 0x4769c5, 0x4769f2, 0x4769f9, 0x476a23},
                {3, 3, 0, 0x4767de, 0x4767f7, 0x47680b, 0x476827},
                {4, 2, 3, 0x476257, 0x4762c3, 0x476285, 0x4762ca},
                {3, 7, 5, 0x476447, 0x47646c, 0x476484, 0x47649a},
                {5, 9, 0, 0x4765f6, 0x47660e, 0x476626, 0x47664c}
            };
            const auto& choice = choices[task - 32];
            auto id = nearest_worker(k, choice.category, choice.first);
            if (!id && choice.retry) id = nearest_worker(k, choice.category, choice.retry);
            if (!id) return;
            const auto from = take(thing_position(m, id));
            const auto h = static_cast<std::uint16_t>(take(reachable_house(m, choice.category, low(from), high(from), k, 1)));
            if (!h) return;
            const auto point = take(thing_position(m, h));
            const auto t = thing(id), u = unit(m, t);
            m.w16(u + 2, h, choice.target_pc);
            if (task != 34) m.w32(u + 101, task, choice.task_pc);
            m.w16(0x587b54 + 0x7628 * k + 11 * task, id, choice.slot_pc);
            take(flag_op(m, u + 35, 0x800000, 1));
            if (task == 34) m.w32(u + 101, task, choice.task_pc);
            if (!(m.u8(t + 19, choice.flag_pc) & 128)) return;
            const unsigned cell = (low(point) + 1 + 192 * (high(point) + 1)) & 0xffff;
            const auto local = m.u32(0x4ba4b4, 0x476b3b);
            if (trace) trace->build_command = {local, id, 135, 0, cell};
            if (!local) throw Unmapped{0x489144};
            begin_command(t, u);
            const auto to = (cell / 192 << 16) | (cell % 192);
            m.w32(u + 84, to, 0x48b5b6);
            take(set_unit_state(m, id, 0));
            const auto start = m.u32(t + 4, 0x48b5d6);
            if (trace) trace->routes.push_back({id, start, to, 0x42da38});
            if (take(unit_route(m, heap, id, start, to))) take(start_unit_move(m, maps, id));
            m.w32(u + 97, 21, 0x48b608);
            return;
        }
        if (task >= 11 && task <= 17) return train_worker(k, task);
        if (task > 5) throw Unmapped{0x474cde};
        if (task && !house(k, 0)) return;
        // 0x475641, 0x475886, 0x475be2, 0x475d9c and 0x475f58 try the cache first.
        // Only 0x475a40 calls the picker directly.
        const auto c = m.u32(0x4b7ad4 + 16 * task, task ? 0x47589f : 0x475650);
        const auto cache = 0x587cf8 + 0x7628 * k + 81 * c;
        unsigned id = task == 2 ? take(pick_worker(m, k, task)) & 0xffff : m.u16(cache, task ? 0x4758bf : 0x475664);
        if (!take(free_worker(m, id))) {
            m.w16(cache, 0, task == 0 ? 0x4756a3 : task == 1 ? 0x4758fa : 0x475a9a);
            id = take(pick_worker(m, k, task)) & 0xffff;
        }
        if (!id || !take(free_worker(m, id))) return;
        const auto t = thing(id);
        if (take(build_blocked(m, k, task, m.u8(t, 0x475ae1)))) return;
        const auto site = find_site(m, id, task);
        if (site.unported) throw Unmapped{site.unported};
        if (!site.found) return;
        const unsigned x = site.x + m.u8(0x4b5e54 + 24 * task, 0x475b1a) / 2;
        const unsigned y = site.y + m.u8(0x4b5e53 + 24 * task, 0x475b32) / 2;
        take(flag_op(m, unit(m, t) + 35, 0x800000, 1));
        if (m.u8(t + 19, 0x475b85) & 128) {
            const unsigned local = m.u32(0x4ba4b4, 0x475ba6), cell = (x + 192 * y) & 0xffff;
            if (trace) trace->build_command = {local, id, 11 + task, 0, cell};
            if (!local) throw Unmapped{0x489144};
            const auto u = unit(m, t);
            begin_command(t, u);
            if (m.u8(0x544194 + 257 * (m.u8(t + 24, 0x48d08d) - 1), 0x48d096) & 8)
                m.w32(u + 97, 18, 0x48d0be);
            take(flag_op(m, t + 16, 0x60000, 2));
            take(set_unit_state(m, id, 11 + task));
            m.w16(u + 2, 0, 0x48d130);
            m.w16(t + 25, cell, 0x48d140);
            take(flag_op(m, t + 16, 16, 2));
            const auto from = take(thing_position(m, id));
            const unsigned to = (cell / 192 << 16) | (cell % 192);
            m.w32(u + 84, to, 0x48d172);
            if (take(unit_route(m, heap, id, from, to, 0x42da38, maps)) && !(m.u8(t + 16, 0x48d19a) & 2))
                take(start_unit_move(m, maps, id));
        }
        m.w16(0x587b54 + 0x7628 * k + 11 * task, id, task ? 0x475bd1 : 0x4757d5);
        if (!task) record_base_area(k, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), id);
    }

    // 0x4793ac -> 0x479380 -> 0x479248, EAX player, plain RET.
    void plan_build(unsigned k, unsigned offset) {
        const auto a = 0x587b0a + offset, p = (k - 1) * 257;
        if (m.u8(a - 1, 0x479387) > 1) return;
        unsigned request = 1;
        if (!house(k, 0)) request = 2;
        else if (!house(k, 1)) {
            m.w8(a + 3, m.u8(a + 3, 0x47935c) | 64, 0x47935c);
            request = 0;
        } else if (house(k, 2)) {
            const auto side = m.u8(p + 0x544122, 0x47913f);
            const int cost = static_cast<std::int16_t>(m.u16(0x4b47e4 + 2 * side, 0x479147));
            const int funds = static_cast<std::int16_t>(m.u16(p + 0x544190, 0x479157));
            if ((m.u8(p + 0x544136, 0x47914e) - 1) * cost >= funds) {
                if (!m.u8(p + 0x544138, 0x4792ac)) request = 8;
                else if (!m.u8(p + 0x544137, 0x4792e5)) request = 4;
                else if (!m.u8(p + 0x544139, 0x47931e)) request = 16;
                else {
                    unsigned count = 0;
                    const auto needed = take(needs_another_house(m, k, &count));
                    if (trace) trace->house_request = {k, count, k, needed};
                    request = 0;
                    if (needed) m.w8(a + 3, m.u8(a + 3, 0x47935c) | 64, 0x47935c);
                }
            }
        }
        if (request) m.w8(a, m.u8(a, 0) | request, request == 2 ? 0x47925f : 0x47928b);
        requests(k, p, a, m.u8(p + 0x544122, 0x490c82));
        const auto task = choose_task(k, p, a);
        if (task != ~0u) build_task(k, task);
    }

    // 0x48e048, EAX player, EDX upgrade mask, EAX boolean, plain RET.
    bool training_available(unsigned k, unsigned mask) {
        if (!(house(k, 0) && house(k, 1)) && !house(k, 4)) return false;
        const unsigned p = 257 * (k - 1), requests = 0x587b0a + 0x7628 * k;
        const auto side = m.u8(0x544122 + p, 0x48e08f);
        if (side > 3) return false;
        if (side == 3 && !m.u8(0x544137 + p, 0x48e35b)) {
            m.w8(requests, m.u8(requests, 0x48e417) | 4, 0x48e417);
            return false;
        }
        if (!std::has_single_bit(mask) || mask > 16) return false;
        // 0x48e038 dispatches to one of four tests. The columns are
        // masks 1, 2, 4, 8 and 16. A zero bit selects a count below.
        struct Requirement { unsigned bit, pc; };
        constexpr Requirement tests[][5] = {
            {{64,0x48e13a}, {16,0x48e11d}, {32,0x48e174}, {8,0x48e0ed}, {128,0x48e157}},
            {{16,0x48e22c}, { 0,0x48e1fc}, { 8,0x48e26e}, {0,0x48e1cc}, { 32,0x48e24d}},
            {{ 0,0x48e32d}, { 4,0x48e2eb}, { 8,0x48e30c}, {2,0x48e2ca}, {  0,0x48e32d}},
            {{16,0x48e3cf}, { 4,0x48e3b7}, { 8,0x48e3ff}, {2,0x48e39f}, { 32,0x48e3e7}}
        };
        const auto [bit, pc] = tests[side][std::countr_zero(mask)];
        if (bit) {
            if (m.u8(0x544189 + p, pc) & bit) return true;
            m.w8(requests + 4, m.u8(requests + 4, 0x48e108) | 4, 0x48e108);
        } else if (side == 2) {
            if (m.u8(0x544138 + p, pc)) return true;
            m.w8(requests + 4, m.u8(requests + 4, 0x48e348) | 8, 0x48e348);
        } else if (mask == 8) {
            if (m.u8(0x544138 + p, pc)) return true;
            m.w8(requests, m.u8(requests, 0x48e1e7) | 8, 0x48e1e7);
        } else {
            if (m.u8(0x544159 + p, pc)) return true;
            m.w8(requests, m.u8(requests, 0x48e217) | 128, 0x48e217);
        }
        return false;
    }

    // 0x499838, AX thing, returns EAX with a plain RET.
    bool assign_order(unsigned id, unsigned k, unsigned category) {
        const unsigned p = 257 * (k - 1), a = 0x7628 * k;
        const auto u = unit(m, thing(id));
        if (take(race_of(m, id)) == 3 && category == 9 && m.u16(0x544188 + p, 0x49989b) != 0xffff)
            return false;
        const auto pos = take(thing_position(m, id));
        if (!take(reachable_house(m, 4, low(pos), high(pos), k, 1))) return false;
        const int capacity = 3 * m.u8(0x544138 + p, 0x4998f7);
        const int assigned = static_cast<int>(m.u32(0x588070 + a, 0x49990e));
        if (capacity <= assigned) return false;
        // Each rejected choice falls through to the next availability check.
        struct Choice { unsigned mask, parameter, price_pc, funds_pc, flag_pc, order_pc, param_pc, count_pc; };
        constexpr Choice choices[] = {
            { 8, 24, 0x499934, 0x49993b, 0x499963, 0x499976, 0x499982, 0x49998f},
            { 2, 21, 0x4999df, 0x4999e6, 0x499a13, 0x499a2e, 0x499a34, 0x499a3f},
            { 4, 22, 0x499a79, 0x499a80, 0x499aad, 0x499ac8, 0x499ace, 0x499ad9},
            {16, 23, 0x499b13, 0x499b1a, 0x499b47, 0x499b62, 0x499b68, 0x499b73},
            { 1, 20, 0x499bad, 0x499bb4, 0x499be1, 0x499bf3, 0x499bff, 0x499c0e},
        };
        for (const auto& choice : choices) {
            if (choice.mask == 2 && m.u8(u + 30, 0x4999a7) >= 4) continue;
            if (trace) trace->training_checks.push_back({id, k, choice.mask});
            if (!training_available(k, choice.mask)) continue;
            const auto side = m.u8(0x544122 + p, 0x48e08f);
            const auto row = 0x4b61c8 + 10 * (choice.parameter - 20);
            const auto cost = static_cast<unsigned>(high(m.u32(row + 2 * side, choice.price_pc)));
            if (cost > m.u32(0x544124 + p, choice.funds_pc) || (m.u8(u + 35, choice.flag_pc) & choice.mask))
                continue;
            m.w32(u + 97, 20, choice.order_pc);
            m.w32(u + 101, choice.parameter, choice.param_pc);
            m.w32(0x588070 + a, static_cast<unsigned>(assigned) + 1, choice.count_pc);
            return true;
        }
        return false;
    }

    // 0x4916e8, AX thing, RET. Scan columns first and use the cell
    // where the vehicle was found, even if it differs from its origin.
    unsigned vehicle_target(unsigned t, unsigned u) {
        const int radius = 3 + std::max(m.u8(u + 28, 0x49172a),
            m.u8(0x4b3c45 + 32 * m.u8(t, 0x491718), 0x491730));
        const auto from = m.u32(t + 4, 0x491759);
        for (int x = clamp_cell(low(from) - radius); x <= clamp_cell(low(from) + radius); ++x) {
            for (int y = clamp_cell(high(from) - radius); y <= clamp_cell(high(from) + radius); ++y) {
                const auto id = take(thing_at(m, 3, x, y));
                if (!id) continue;
                const auto other = thing(id);
                if (m.u8(other + 24, 0x491810) || !m.u8(0x4e9815 + 40 * m.u16(other + 2, 0x49181b), 0x491825))
                    continue;
                const auto sub = m.u8(other, 0x49182e);
                if (sub == 3 || sub == 5) continue;
                const unsigned to = x | (y << 16);
                if (!blocked_line(m, from, to, true) && !blocked_line(m, from, to)) return id;
            }
        }
        return 0;
    }

    // 0x499d16, profile 3. Dispatch before the common 0x4771f4 call.
    void profile_order(unsigned k, unsigned id, unsigned t, unsigned u) {
        if (m.u32(u + 97, 0x499d22)) return;
        const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x499d31), 0x499d3a);
        if (category == 1) {
            if (!assign_order(id, k, category)) m.w32(u + 97, 15, 0x499d6e);
            return;
        }
        if (category == 2 || category == 3) {
            if (category == 3 && m.u8(0x544122 + 257 * (k - 1), 0x499d90) == 2)
                throw Unmapped{0x499d99};
            m.w32(u + 97, 40, 0x499d7d);
            return;
        }
        if (category == 4) {
            m.w32(u + 97, 5, 0x499fbb);
            return;
        }
        if (category < 5 || category > 10 || assign_order(id, k, category)) return;
        auto state = m.u8(u + 21, 0x499ded);
        if (m.u8(u + 37, 0x499dfa) & 128) return;
        if (state == 6) {
            const auto other = thing(m.u16(u + 2, 0x499e07));
            if (m.u8(other + 24, 0x499e16) || m.u8(other + 1, 0x499e1f) != 3 ||
                !m.u8(0x4e9815 + 40 * m.u16(other + 2, 0x499e28), 0x499e37)) {
                // 0x499e7e -> 0x48a684, EAX local player, DX thing,
                // EBX command 89, CX 0, stack 0, RET 4.
                take(flag_op(m, u + 35, 0x800000, 1));
                if (m.u32(0x4ba4b4, 0x499e77) != 1) throw Unmapped{0x499e7e};
                stop_unit_command(id, [&](unsigned old) { take(cancel_action_event(m, id, old)); });
                state = m.u8(u + 21, 0x499e95);
                if (m.u8(u + 37, 0x499e9e) & 128) return;
            }
        }
        if (state) return;
        const auto target = vehicle_target(t, u);
        if (!target) return;
        const auto group = m.u32(t + 49, 0x499ec5);
        approach_vehicle(id, u, target, group, false);
    }

    // 0x499ecb and 0x495cb9 both set state 6, route to the selected
    // vehicle cell and leave the group even when the route is queued.
    void approach_vehicle(unsigned id, unsigned u, unsigned target, unsigned group, bool explorer) {
        const auto from = take(thing_position(m, id));
        const auto to = vehicle_goal(m, m.u32(thing(target) + 4, explorer ? 0x495cdd : 0x499ed8));
        take(set_unit_state(m, id, 6));
        m.w16(u + 2, target, explorer ? 0x495d22 : 0x499f17);
        if (trace) trace->routes.push_back({id, from, to, 0x42da38});
        if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
        take(leave_group(m, heap, id, group));
    }

    // 0x47f6cc, EAX player, DX thing, returns an allocated point in EAX, RET.
    unsigned exploration_point(unsigned k, unsigned id) {
        const auto point = take(calloc_41056c(m, heap, 4));
        const auto facing = m.u8(unit(m, thing(id)) + 20, 0x47f706);
        const auto epoch = (static_cast<int>(m.u32(0x61a1ec, 0x488bc0)) >> 8) + 2;
        const auto from = take(thing_position(m, id));
        rng.next(); // 0x47f721 is overwritten by the next draw.
        const auto start = static_cast<std::uint8_t>(facing + rng.next() % 7);
        const auto base = 0x7628 * k;
        auto oldest = static_cast<std::uint16_t>(epoch);
        unsigned fallback = from;
        m.w32(point, from, 0x47f763);
        for (unsigned i = 0; i < 8; ++i) {
            const auto step = m.u32(0x4b3ac4 + 4 * ((start + i) % 8), 0x47f798);
            const int x = low(from) + low(step) * 10, y = high(from) + high(step) * 10;
            if (clamp_cell(x) != x || clamp_cell(y) != y || take(thing_at(m, 1, x, y))) continue;
            const unsigned to = x | (y << 16);
            // 0x47f82b skips both terrain line tests for vehicles.
            if (m.u8(thing(id) + 1, 0x47f824) == 2 &&
                (blocked_line(m, from, to) || blocked_line(m, from, to, true))) {
                fallback = from;
                continue;
            }
            const auto connected = [&] { return take(cells_connected(m, low(from), high(from), x, y)); };
            const unsigned col = x / 2, row = y / 2;
            // 0x429b38 and 0x429b94 take AX player, DX column, BX row.
            if (connected() && !(m.u32(base + 0x587689 + 4 * (3 * row + col / 32), 0x429b85) &
                                 m.u32(0x4b3bac + 4 * (col % 32), 0x429b8b))) {
                m.w32(point, to, 0x47f8b4);
                return point;
            }
            if (connected()) {
                const auto visit = m.u16(base + 0x580a89 + 2 * (96 * row + col), 0x429bbd);
                if (visit < oldest) {
                    oldest = visit;
                    m.w32(point, to, 0x47f919);
                    continue;
                }
            }
            fallback = to;
        }
        if (oldest == static_cast<std::uint16_t>(epoch))
            m.w32(point, clamp_cell(low(fallback)) | (clamp_cell(high(fallback)) << 16), 0x47f96d);
        return point;
    }

    // 0x493164 and 0x49340a test water before impassable terrain.
    void explore_route(unsigned id, unsigned from, unsigned to) {
        if (blocked_line(m, from, to, true) || blocked_line(m, from, to)) return;
        m.w32(unit(m, thing(id)) + 84, to, 0x493191);
        if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
    }

    // 0x4932d8. EAX player, DX thing, plain RET. Each member modifies
    // the previous goal, subtracting its displacement from the caller.
    void move_explorers(unsigned k, unsigned id, unsigned group) {
        const auto point = exploration_point(k, id);
        const auto origin = take(thing_position(m, id));
        auto goal = m.u32(point, 0x49338a);
        if (!group) explore_route(id, origin, goal);
        for (auto node = group; node; node = m.u32(node + 4, 0x493461)) {
            const auto member = m.u16(node, 0x4933a3);
            const auto from = take(thing_position(m, member));
            const auto x = clamp_cell(low(goal) - low(from) + low(origin));
            const auto y = clamp_cell(high(goal) - high(from) + high(origin));
            goal = x | (y << 16);
            explore_route(member, from, goal);
        }
        take(free_4105a8(heap, point));
    }

    // 0x49301c. EAX player, DX first unit, BX leader, ECX requested count, plain RET.
    void send_explorers(unsigned k, unsigned first, unsigned leader, unsigned remaining) {
        const auto point = exploration_point(k, leader);
        unsigned list = 0;
        for (auto id = first; id && remaining; id = m.u16(thing(id) + 61, 0x49310a)) {
            const auto t = thing(id), u = unit(m, t);
            if (!active_fighter(t) || m.u32(t + 49, 0x49305b) ||
                m.u32(u + 97, 0x493072) || m.u8(u + 21, 0x49307f)) continue;
            if (list) {
                const auto last = m.u32(thing(m.u32(list, 0x49309a)) + 4, 0x4930b5);
                const auto pos = m.u32(t + 4, 0x4930be);
                if (std::abs(low(last) - low(pos)) > 5 || std::abs(high(last) - high(pos)) > 5) continue;
            }
            const auto node = take(calloc_41056c(m, heap, 8));
            m.w32(node, id, 0x45ea50);
            m.w32(node + 4, list, 0x45ea50);
            list = node;
            --remaining;
        }
        if (remaining < 3) {
            take(group_things(m, heap, take(copy_list(m, heap, list, 0))));
            for (auto n = list; n; n = m.u32(n + 4, 0x493229)) {
                const auto id = m.u16(n, 0x493149);
                const auto u = unit(m, thing(id));
                const auto from = take(thing_position(m, id)), to = m.u32(point, 0x493162);
                explore_route(id, from, to);
                take(flag_op(m, u + 35, 0x400, 2));
                take(flag_op(m, u + 35, 0x100, 2));
                m.w32(u + 97, 5, 0x49321c);
            }
        }
        take(free_list(m, heap, list));
        take(free_4105a8(heap, point));
    }

    // 0x4934b7. Check player slots 0..12, including the entry preceding player 1.
    void assign_explorers(unsigned k, unsigned offset, unsigned available) {
        const unsigned player = 257 * (k - 1);
        const auto leader = m.u16(0x544192 + player, 0x4934c7);
        const auto from = take(thing_position(m, leader));
        for (auto id = m.u16(0x54419d + player, 0x4934d3); id; id = m.u16(thing(id) + 61, 0x493513)) {
            const auto field = 0x4e9820 + 40 * m.u16(thing(id) + 2, 0x4934ec);
            if (!m.u32(field, 0x4934fb)) m.w32(field, 5, 0x493504);
        }
        const auto first = m.u16(0x5441a5 + player, 0x493533);
        for (unsigned table : {0x587b13, 0x588074}) {
            unsigned best = 999, selected = 0;
            for (unsigned i = 0; i < 13; ++i) {
                if (!(m.u8(0x544093 + 257 * i, 0x493540) & 4)) continue;
                const auto key = static_cast<int>(m.u32(table + offset + 4 * i, 0x493549));
                if (key == -1) continue;
                const unsigned dx = low(from) - key % 192, dy = high(from) - key / 192;
                const auto distance = integer_root(dx * dx + dy * dy);
                if (distance < best) {
                    best = distance;
                    selected = i;
                }
            }
            if (best != 999 && m.u8(0x587b09 + offset, 0x4935bf)) {
                // 0x4935e2 and 0x49378e prefer the first table. The
                // second also skips existing task 24 assignments.
                const bool primary = table == 0x587b13;
                const auto field = table + offset + 4 * selected;
                for (auto id = first; id; id = m.u16(thing(id) + 61, primary ? 0x4936c6 : 0x49387a)) {
                    const auto t = thing(id);
                    if (!active_fighter(t)) continue;
                    const auto u = unit(m, t), task = m.u32(u + 97, primary ? 0x49364b : 0x4937ed);
                    if (task == 3 || (!primary && task == 24) || m.u8(u + 21, primary ? 0x493642 : 0x4937fc)) continue;
                    const int cell = static_cast<std::int32_t>(m.u32(field, primary ? 0x4935ef : 0x49379b));
                    const auto pos = m.u32(t + 4, primary ? 0x493658 : 0x49380d);
                    if (!take(cells_connected(m, cell % 192, cell / 192, low(pos), high(pos)))) continue;
                    m.w32(u + 97, primary ? 3 : 24, primary ? 0x493688 : 0x493834);
                    // 0x4936a3 / 0x493857 -> 0x48a684, EAX mode, DX id,
                    // BX and CX zero, stacked cell (low word), RET 4.
                    const auto goal = m.u16(field, primary ? 0x493692 : 0x493846);
                    if (!m.u32(0x4ba4b4, primary ? 0x49369e : 0x493852)) throw Unmapped{0x489144};
                    if (begin_command(t, u, 0)) {
                        m.w8(t + 37, 0, 0x48b494);
                        menu.move_to_cell(id, 0, goal % 192, goal / 192);
                    }
                    m.w32(u + 101, selected, primary ? 0x4936b8 : 0x49386c);
                }
                return;
            }
        }
        if (available > 3) send_explorers(k, first, leader, 3);
    }

    // 0x495a63 -> 0x48a684, EAX mode, DX actor, BX 1, CX target,
    // stack cell (low word), RET 4. The vehicle branch starts at 0x48d1b6.
    void vehicle_target_order(unsigned id, unsigned c, unsigned target) {
        const auto t = thing(id), a = thing(target);
        const auto cell = static_cast<std::uint16_t>(m.u16(a + 6, 0x495a3b) * 192 + m.u16(a + 4, 0x495a45));
        if (!m.u32(0x4ba4b4, 0x495a5e)) throw Unmapped{0x489144};
        if (trace) trace->vehicle_orders.push_back({id, target, cell});
        m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
        if (!m.u8(c + 21, 0x48d288)) return;
        menu.vehicle_attack_order(id, 1, target, cell);
    }

    // 0x494ee8 (order 3) and 0x498d5c (order 24), AX actor, plain RET.
    // Both search before testing movement. Order 24 accepts any target.
    void reinforcement(unsigned id, unsigned order) {
        const bool secondary = order == 24;
        const auto t = thing(id), u = unit(m, t);
        const auto owner = m.u8(t + 24, secondary ? 0x498d7a : 0x494f04);
        const auto target = search(id);
        if (m.u8(u + 21, secondary ? 0x498da9 : 0x494f33) || (m.u8(t + 16, secondary ? 0x498db6 : 0x494f40) & 2) ||
            (m.u8(u + 37, secondary ? 0x498dc3 : 0x494f4d) & 32)) return;
        if (target.target && (secondary || m.u8(0x4b3c38 + 32 * m.u8(thing(target.target), 0x494f6c), 0x494f7b) == 1)) {
            first_order(menu, id, target, trace);
            return;
        }
        const auto table = secondary ? 0x588074u : 0x587b13u;
        const auto address = table + 0x7628u * owner + 4 * m.u32(u + 101, secondary ? 0x498de6 : 0x494f99);
        const auto cell = static_cast<std::int32_t>(m.u32(address, secondary ? 0x498e01 : 0x494faf));
        const int radius = m.u8(0x4b3c45 + 32 * m.u8(t, secondary ? 0x498dfc : 0x494fb7), secondary ? 0x498e07 : 0x494fbd);
        const auto from = take(thing_position(m, id));
        if (cell == -1 || (m.u8(t + 18, secondary ? 0x498e41 : 0x495008) & 8)) {
            m.w32(u + 97, 5, secondary ? 0x498e69 : 0x49502e);
            return;
        }
        if (std::abs(low(from) - cell % 192) <= radius &&
            std::abs(high(from) - static_cast<std::int16_t>(cell / 192)) <= radius) {
            if (secondary) m.w32(address, 0xffffffff, 0x498ed2);
            m.w32(u + 97, 5, secondary ? 0x498ed8 : 0x495089);
            if (!secondary) m.w32(address, 0xffffffff, 0x495098);
            return;
        }
        if (!(m.u8(t + 19, secondary ? 0x498ef0 : 0x4950bc) & 128) ||
            (m.u8(u + 37, secondary ? 0x498f09 : 0x4950d5) & 128)) return;
        if (!m.u32(0x4ba4b4, secondary ? 0x498f1f : 0x4950ef)) throw Unmapped{0x489144};
        // 0x4950f4 and 0x498f26 issue 146 with CX 2 and stacked 1. Command 0
        // immediately clears the first flag again at 0x48a7df.
        begin_command(t, u, 146);
        take(flag_op(m, u + 35, 0x800000, 1));
        take(flag_op(m, u + 35, 0x100, 2));
        if (!begin_command(t, u, 0)) return;
        m.w8(t + 37, 0, 0x48b494);
        const auto destination = static_cast<std::uint16_t>(cell);
        menu.move_to_cell(id, 0, destination % 192, destination / 192);
    }

    // 0x4959a8, AX thing, plain RET. The category-4 branch checks
    // the route head before allocating a destination.
    void explore(unsigned id) {
        const auto t = thing(id), u = unit(m, t);
        const auto k = m.u8(t + 24, 0x4959d2);
        const auto target = search(id);
        if (m.u8(t + 1, 0x4959f0) == 3) {
            const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x495a80);
            if (m.u8(c + 20, 0x495a90) == 1) return;
            if (target.target) {
                if (m.u8(t + 19, 0x495a21) & 0x80) vehicle_target_order(id, c, target.target);
                return;
            }
            if (m.u8(t + 16, 0x495a9e) & 2) return;
            // 0x493254, EAX player, DX vehicle, RET. 0x47f706 still
            // reads the unit facing at the vehicle's slot index.
            const auto point = exploration_point(k, id);
            const auto from = take(thing_position(m, id)), to = m.u32(point, 0x4932b1);
            m.w32(c + 28, to, 0x493293);
            if (take(unit_route(m, heap, id, from, to, 0x43c6a4, maps))) take(settle(m, maps, id));
            take(free_4105a8(heap, point));
            return;
        }
        const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x495ad1), 0x495ada);
        const auto group = m.u32(t + 49, 0x4959e2);
        if (category != 4) {
            // 0x492a3c and 0x492a6c, AX id, plain RET. The latter
            // tests the observer's player flag and passes full tile
            // coordinates plus one to the coarse visit table.
            if (category != 11 && m.u8(u + 30, 0x492a5a) > 1) {
                const auto from = m.u32(t + 4, 0x492a8a);
                const int radius = m.u8(0x4b3c45 + 32 * m.u8(t, 0x492a91), 0x492aa1);
                for (int x = clamp_cell(low(from) - radius); x <= clamp_cell(low(from) + radius); ++x) {
                    for (int y = clamp_cell(high(from) - radius); y <= clamp_cell(high(from) + radius); ++y) {
                        const auto h = take(thing_at(m, 1, x, y));
                        if (!h || m.u8(thing(h) + 24, 0x492b50) == k ||
                            !(m.u8(0x544194 + 257 * (k - 1), 0x492b63) & 4)) continue;
                        const int epoch = static_cast<int>(m.u32(0x61a1ec, 0x488bc0)) >> 8;
                        const auto visit = m.u16(0x580a89 + k * 0x7628 + 2 * (96 * (y + 1) + x + 1), 0x429bbd);
                        if (epoch - visit > 10) throw Unmapped{0x47f624};
                    }
                }
            }
            if (!m.u8(u + 21, 0x495c97)) {
                // 0x495db2 skips 0x495dd8 and resumes at the common movement tail.
                if (const auto car = vehicle_target(t, u)) return approach_vehicle(id, u, car, group, true);
            }
        }
        if (target.target) {
            // 0x495dd8, AX explorer, DX target, EBX zero, plain RET.
            first_order(menu, id, target, trace);
            return;
        }
        if (m.u32(u + 97, 0x495def) != 5) return;
        if (category != 4) {
            if ((m.u8(t + 16, 0x495f39) & 2) || (m.u8(u + 37, 0x495f56) & 32)) return;
            if (!group && !(m.u8(t + 18, 0x495f68) & 8)) return;
            bool ready = true;
            for (auto node = group; node && ready; node = m.u32(node + 4, 0x495fad)) {
                const auto member = thing(m.u16(node, 0x495f7f));
                ready = !(m.u8(member + 16, 0x495f8a) & 2) && !(m.u8(unit(m, member) + 37, 0x495fa2) & 32);
            }
            if (ready) move_explorers(k, id, group);
            take(flag_op(m, u + 35, 0x100, 2));
            return;
        }
        if (m.u32(u + 4, 0x42e09e) || (m.u8(u + 37, 0x495e4c) & 32)) return;
        const auto point = exploration_point(k, id);
        const auto from = take(thing_position(m, id)), to = m.u32(point, 0x495e8c);
        m.w32(u + 84, to, 0x495e8f);
        if (!blocked_line(m, from, to, true) && !blocked_line(m, from, to)) {
            if (trace) trace->routes.push_back({id, from, to, 0x42da38});
            if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
        }
        take(flag_op(m, u + 35, 0x100, 2));
        take(free_4105a8(heap, point));
    }

    // 0x426044: AX thing, DX heading, BX state, CX ground, stack x, y, RET 8.
    bool scan_ground(unsigned id, unsigned heading, unsigned ground, int x, int y) {
        const auto step = m.u32(0x4b3ac4 + 4 * heading, 0x426094);
        for (int n = 0; n <= 10; ++n) {
            const int cx = x + n * low(step), cy = y + n * high(step);
            if (clamp_cell(cx) != cx || clamp_cell(cy) != cy) continue;
            for (unsigned i = heading; i < heading + 8; ++i) {
                const auto d = m.u32(0x4b3ac4 + 4 * (i & 7), 0x4260ec);
                const int gx = cx + low(d), gy = cy + high(d);
                if (clamp_cell(gx) != gx || clamp_cell(gy) != gy) continue;
                if (!take(ground == 1 ? open_ground(m, gx, gy) : cliff_ground(m, gx, gy))) continue;
                const auto t = thing(id), u = unit(m, t);
                const auto from = m.u32(t + 4, 0x426186);
                const bool here = low(from) == gx && high(from) == gy;
                // 0x4261be routes back to the scan center when the
                // candidate is the actor's own cell.
                const unsigned to = here ? cx | (cy << 16) : gx | (gy << 16);
                m.w32(u + 84, to, here ? 0x4261e5 : 0x4262ad);
                if (trace) trace->routes.push_back({id, from, to, 0x42da38});
                if (take(unit_route(m, heap, id, from, to))) {
                    auto facing = to;
                    if (here) {
                        // 0x42e07c, AX id, EDX output pair, plain RET.
                        const auto head = m.u32(u + 4, 0x42e09e);
                        if (!head) return true;
                        facing = m.u32(head, 0x42e0a8);
                    }
                    m.w8(u + 20, direction_to(from, facing), here ? 0x426240 : 0x4262f0);
                    take(start_unit_move(m, maps, id));
                    take(set_unit_state(m, id, here ? (ground == 1 ? 0x6f : 0x70) : (ground == 1 ? 7 : 8)));
                }
                return true; // 0x42630a also accepts a deferred route
            }
        }
        return false;
    }

    // 0x426344: EAX x, EDX y, EBX thing, ECX 1, plain RET.
    bool find_ground(unsigned id, unsigned center, unsigned preferred = 1) {
        if (trace) trace->ground_searches.push_back({static_cast<unsigned>(low(center)),
                                                      static_cast<unsigned>(high(center)), id, preferred});
        const auto t = thing(id), u = unit(m, t);
        unsigned heading = m.u16(u + 12, 0x42637f) == 192 ? m.u8(u + 20, 0x42638a) : m.u8(u + 88, 0x426394);
        if (heading >= 8) throw Unmapped{0x426094};
        for (unsigned ground : {preferred, 3u - preferred}) {
            for (unsigned side = 0; side < 2; ++side) {
                if (side) heading = (heading + 4) & 7;
                const auto d = m.u32(0x4b3ac4 + 4 * ((heading + 2) & 7), 0x4263d2);
                for (int offset : {0, 3, 6}) {
                    const int x = low(center) + offset * low(d), y = high(center) + offset * high(d);
                    if (clamp_cell(x) != x || clamp_cell(y) != y) continue;
                    // Both sites add the same offset, including at zero.
                    for (unsigned repeat = 0; repeat < 2; ++repeat) {
                        if (!take(cells_connected(m, low(center), high(center), x, y)) ||
                            !scan_ground(id, heading, ground, x, y)) continue;
                        m.w16(u + 12, x, 0x426485);
                        m.w16(u + 14, y, 0x4264a2);
                        m.w8(u + 88, heading, 0x4264bb);
                        return true;
                    }
                }
            }
        }
        if (m.u16(u + 22, 0x426889) || m.u16(u + 24, 0x426893)) {
            const auto [house, goal] = nearest_base(m, m.u8(t + 24, 0x4268ad), center);
            if (!house) {
                take(stow_unit(m, maps, id));
                m.w8(t + 9, 0, 0x426a48);
                take(set_unit_state(m, id, 0));
                return false;
            }
            // 0x4268d0 first routes to the edge. The caller then replaces
            // that destination with the house center at 0x426a11.
            route_to_base(m, heap, maps, trace, id, m.u32(t + 4, 0x43b099), house, goal);
            m.w16(u + 2, house, 0x4268ef);
            m.w16(u + 12, low(center), 0x426908);
            m.w16(u + 14, high(center), 0x426947);
            take(cancel_events(m, id, 2));
            take(cancel_events(m, id, 3));
            const auto from = m.u32(t + 4, 0x4269a7);
            m.w16(u + 84, low(goal), 0x4269d1);
            m.w16(u + 86, high(goal), 0x4269f9);
            take(set_unit_state(m, id, 9));
            if (trace) trace->routes.push_back({id, from, goal, 0x42da38});
            const auto result = take(unit_route(m, heap, id, from, goal));
            if (trace) trace->base_center_route = {id, from, goal, result};
            if (result) take(start_unit_move(m, maps, id));
            return true;
        }
        take(stow_unit(m, maps, id));
        m.w8(t + 9, 0, 0x426a81);
        take(set_unit_state(m, id, 0));
        m.w8(u + 36, m.u8(u + 36, 0x426aa6) & ~16u, 0x426aaf);
        return false;
    }

    // 0x490da0 (AX thing): x-major scan of the unit's sight square.
    bool near_ground(unsigned t, unsigned pos) {
        const int r = m.u8(unit(m, t) + 28, 0x490dce);
        for (int x = clamp_cell(low(pos) - r); x <= clamp_cell(low(pos) + r); ++x)
            for (int y = clamp_cell(high(pos) - r); y <= clamp_cell(high(pos) + r); ++y)
                if ((take(open_ground(m, x, y)) || take(cliff_ground(m, x, y))) &&
                    take(cells_connected(m, x, y, low(pos), high(pos)))) return true;
        return false;
    }

    // 0x490ea4 (EAX owner, DX thing): first minimum by 0x472180.
    unsigned nearest_ground_unit(unsigned k, unsigned id) {
        const auto from = m.u32(thing(id) + 4, 0x490ee2);
        unsigned best = 9999999, result = 0;
        for (auto n = m.u16(0x5441a5 + 257 * (k - 1), 0x490eb8); n; n = m.u16(thing(n) + 61, 0x490f6d)) {
            if (n == id) continue;
            const auto pos = m.u32(thing(n) + 4, 0x490f15);
            if (!take(cells_connected(m, low(pos), high(pos), low(from), high(from))) ||
                !near_ground(thing(n), pos)) continue;
            const unsigned dx = low(from) - low(pos), dy = high(from) - high(pos);
            const auto distance = integer_root(dx * dx + dy * dy);
            if (distance < best) {
                best = distance;
                result = n;
            }
        }
        return result;
    }

    // 0x491980 and 0x491bdc, AX worker, plain RET. The second
    // search excludes the entrance tested by the first.
    unsigned house_edge(unsigned id, unsigned k, bool entrance) {
        const auto t = thing(id), u = unit(m, t);
        const int radius = m.u8(u + 28, 0x4919ab);
        const auto from = m.u32(t + 4, 0x4919b8);
        const auto p = 0x5440f8 + 257 * (k - 1);
        const auto worker = take(first_off_map(m, k, 2));
        if (worker) {
            const auto type = m.u8(thing(worker), 0x491a10);
            const auto cost = static_cast<unsigned>(high(m.u32(0x4b3c4d + 32 * type, 0x491a22)));
            if (cost >= m.u32(p + 44, 0x491a30)) return 0;
        }

        if (trace) trace->construction_checks.push_back({entrance ? 0x491a3fu : 0x491c97u, k, 0, 0});
        if (!take(edge_construction_available(m, k, entrance))) return 0;

        // Both upper bounds include the extra cell at radius + 1.
        for (int x = low(from) - radius; x <= low(from) + radius + 1; ++x) {
            for (int y = high(from) - radius; y <= high(from) + radius + 1; ++y) {
                const std::uint8_t subtype = entrance ? 2 : 0;
                if (trace) {
                    auto& cells = trace->house_edge_cells;
                    cells.insert(cells.end(), {subtype, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y)});
                }
                const auto item = take(typed_thing_at(m, 5, subtype, x, y));
                if (y <= 0) continue;
                const auto house = take(thing_at(m, 1, x, y - 1));
                const auto door = house ? house_entrance(m, house) : 0;
                const bool at_door = house && low(door) == x && high(door) == y - 1;
                if (item || (entrance && !at_door)) continue;
                if (!take(thing_at(m, 1, x, y - 1)) || take(thing_at(m, 1, x, y))) continue;
                if (at_door != entrance || !take(passable(m, id, x, y, 1))) continue;
                const auto point = take(calloc_41056c(m, heap, 4));
                m.w16(point, x, entrance ? 0x491b8d : 0x491dec);
                m.w16(point + 2, y, entrance ? 0x491b94 : 0x491df3);
                return point;
            }
        }
        return 0;
    }

    // 0x499038 (AX thing, RET), profile 3.
    void order40(unsigned id) {
        const auto t = thing(id), u = unit(m, t);
        const auto k = m.u8(t + 24, 0x499057);
        const auto profile = m.u32(0x580a80 + 0x7628 * k, 0x49906f);
        if (!profile || profile == 2) throw Unmapped{0x499395};
        const auto from = take(thing_position(m, id));
        if (!(m.u8(u + 36, 0x4990a9) & 4) && !(m.u8(u + 37, 0x4990b6) & 64)) {
            const auto state = m.u8(u + 21, 0x4990c3);
            if (state == 9 && !(m.u8(t + 16, 0x499356) & 2) && !(m.u8(u + 37, 0x49935f) & 32)) {
                const auto [house, center] = nearest_base(m, k, from);
                if (!house) throw Unmapped{0x499390};
                route_to_base(m, heap, maps, trace, id, from, house, center);
            }
            if (!state) {
                if (m.u16(u + 22, 0x4990d0) && m.u16(u + 24, 0x4990da)) {
                    const auto [house, center] = nearest_base(m, k, from);
                    if (house) {
                        take(set_unit_state(m, id, 9));
                        route_to_base(m, heap, maps, trace, id, from, house, center);
                    }
                } else {
                    const auto center = nearest_base(m, k, from).second;
                    take(set_unit_state(m, id, 7));
                    if (find_ground(id, center) || find_ground(id, from)) {
                        m.w32(u + 12, 0x00c000c0, 0x4992b6);
                    } else {
                        const auto other = nearest_ground_unit(k, id);
                        if (!other || !find_ground(id, m.u32(thing(other) + 4, 0x4991f2))) {
                            // 0x499245 sets U+37 bit 6. Event 6 later toggles T+20 bit 6.
                            take(flag_op(m, u + 35, 0x400000, 1));
                            take(add_event(m, id, 10, 6, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                            if (m.u8(0x4b267a, 0x49925b)) throw Unmapped{0x49927b};
                        }
                    }
                }
            }
        }
        if (m.u8(0x4b3c38 + 32 * m.u8(t, 0x4993a6), 0x4993af) == 3) {
            auto point = house_edge(id, k, true);
            const unsigned order = point ? 44 : 7;
            if (!point) point = house_edge(id, k, false);
            if (point) {
                take(set_unit_state(m, id, 0));
                replace_route(m, heap, u, 0);
                take(stow_unit(m, maps, id));
                m.w32(u + 97, order, order == 44 ? 0x4993f3 : 0x499454);
                const auto pos = m.u32(point, 0x49945f);
                m.w32(u + 101, low(pos) + 192 * high(pos), 0x499482);
            }
        }
        consider_target(id, t, u);
    }

    // 0x42b47c, AX thing, EDX new subtype, plain RET. Training keeps
    // damage and the five stat modifiers while changing category lists.
    void change_subtype(unsigned id, unsigned subtype) {
        const auto t = thing(id), u = unit(m, t);
        house_type(m, m.u8(t + 4, 0x42b4a3), m.u8(t + 6, 0x42b49d));
        const auto owner = m.u8(t + 24, 0x42b4b0);
        const auto p = 0x5440f8 + 257 * (owner - 1);
        const auto old = m.u8(t, 0x42b4e9);
        const auto src = 0x4b3c38 + 32 * old;
        const auto category = m.u8(src, 0x42b4fc);
        const auto list = p + 0xb1 + 4 * category;
        const auto prev = m.u16(t + 63, 0x42b57d), next = m.u16(t + 65, 0x42b54f);
        if (m.u16(list, 0x42b539) == id) m.w16(list, next, 0x42b553);
        if (m.u16(list + 2, 0x42b574) == id) m.w16(list + 2, prev, 0x42b581);
        if (prev) m.w16(thing(prev) + 65, next, 0x42b5a1);
        if (next) m.w16(thing(next) + 63, prev, 0x42b5c8);
        m.w16(t + 65, 0, 0x42b5cf);
        m.w16(t + 63, 0, 0x42b5e0);
        m.w8(p + 73 + old, m.u8(p + 73 + old, 0x42b5fc) - 1, 0x42b5fc);
        if (m.u8(t + 16, 0x42b602) & 1)
            m.w8(0x4b264c, m.u8(0x4b264c, 0x42b60c) | 4, 0x42b60c);
        if (take(special_ready(m, id, p))) {
            switch (old) {
            case 17: subtype = 67; break;
            case 29: subtype = 68; break;
            case 34: subtype = 69; break;
            case 51: subtype = 70; break;
            }
        }
        if (category == 2 && m.u16(u + 24, 0x42b69c)) menu.drop_items(id, 2);
        constexpr unsigned stats[][2] = {{19,10}, {27,16}, {28,15}, {29,3}, {30,14}};
        for (const auto& [field, base] : stats)
            m.w8(u + field, m.u8(u + field, 0x42b6af) - m.u8(src + base, 0x42b6af), 0x42b6b2);
        m.w8(t, subtype, 0x42b6d9);
        const auto dst = 0x4b3c38 + 32 * subtype;
        m.w8(p + 73 + subtype, m.u8(p + 73 + subtype, 0x42b6e7) + 1, 0x42b6f5);
        const auto sprite = m.u32(dst + 19, 0x42b6f8);
        m.w32(t + 10, sprite, 0x42b6fb);
        const auto target = m.u8(dst, 0x42b6fe);
        if ((target < 11 || target > 13) && owner && (m.u8(p + 0x9c, 0x42b71f) & 32))
            m.w32(t + 10, sprite + 42, 0x42b72f);
        if (subtype == 70) m.w8(u + 39, 0, 0x42b739);
        const int damage = m.u16(src + 1, 0x42b747) - m.u16(u + 16, 0x42b755);
        m.w16(u + 16, std::max(1, m.u16(dst + 1, 0x42b75f) - damage), 0x42b76f);
        for (const auto& [field, base] : stats)
            m.w8(u + field, m.u8(u + field, 0x42b773) + m.u8(dst + base, 0x42b773), 0x42b776);
        m.w8(u + 18, m.u8(dst + 18, 0x42b79d) / 2, 0x42b7ae);
        const auto dest = p + 0xb1 + 4 * target;
        if (m.u16(dest, 0x42b7f0)) {
            const auto tail = m.u16(dest + 2, 0x42b807);
            m.w16(dest + 2, id, 0x42b815);
            m.w16(thing(tail) + 65, id, 0x42b81c);
            m.w16(t + 63, tail, 0x42b826);
            m.w16(t + 65, 0, 0x42b82d);
        } else {
            m.w16(dest, id, 0x42b83b);
            m.w16(dest + 2, id, 0x42b843);
        }
        const auto flags = m.u8(0x580a88 + 0x7628 * owner, 0x42b880);
        take(flag_op(m, u + 35, 0x400, target != 2 && target != 3 && (flags & 16) ? 1 : 2));
        take(flag_op(m, u + 35, 0x100, flags & 1 ? 2 : 1));
    }

    // 0x4721c4, AX thing, plain RET. House exit after training.
    void leave_house(unsigned id) {
        const auto t = thing(id), u = unit(m, t);
        const auto x = m.u8(t + 4, 0x4721ef), y = m.u8(t + 6, 0x4721e9);
        const auto house_id = take(thing_at(m, 1, x, y));
        const auto owner = m.u8(t + 24, 0x472202);
        if (!house_id) return;
        take(unlink(m, maps, id, x, y));
        const auto h = thing(house_id);
        const auto type = 0x4b5e4c + 24 * m.u8(h, 0x472247);
        const auto ex = m.u16(h + 4, 0x472344) + m.u16(type + 3, 0x47234c);
        const auto ey = m.u16(h + 6, 0x472359) + m.u16(type + 5, 0x472365);
        if (!place_at_exit(m, maps, owner, id, ex & 255, (ey + 1) & 255))
            take(link(m, maps, id, x, y));  // 0x47229e
        const auto a = 0x7628 * owner;
        for (unsigned i = 0; i < 39; ++i) {
            const auto slot = 0x587b54 + a + 11 * i;
            if (m.u16(slot, 0x4722b1) != id) continue;
            const auto mask = m.u32(0x4b7ad8 + 16 * i, 0x4722bc);
            m.w16(slot, 0, 0x4722c2);
            m.w32(0x587b0a + a, m.u32(0x587b0a + a, 0x4722cb) & ~mask, 0x4722cb);
        }
        if (!(m.u8(0x544194 + 257 * (owner - 1), 0x4722e5) & 8)) {
            m.w32(u + 97, 0, 0x472597);
            return;
        }
        route_from_exit(m, heap, rng, maps, trace, id, house_id);
        m.w8(t + 8, 0, 0x4724d7);
        for (unsigned kind : {1, 0, 21}) take(cancel_events(m, id, kind));
        take(flag_op(m, t + 20, 0x200003, 2));
        take(add_event(m, id, house_id, 21, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        m.w32(u + 97, 43, 0x472542);
        take(set_unit_state(m, id, 4));
        m.w16(u + 2, house_id, 0x472564);
    }

    // 0x426abc, AX class, DX subtype, BX owner, plain RET. The class
    // test uses the live list, but 0x426aef indexes by subtype itself.
    bool training_bonus(unsigned owner) {
        for (auto n = m.u16(0x4b26d0, 0x426acb); n; n = m.u16(thing(n) + 77, 0x426b19)) {
            if (m.u8(thing(n) + 1, 0x426ada) == 2 && m.u8(thing(57), 0x426af4) == 57 &&
                m.u8(thing(57) + 24, 0x426b00) == owner) return true;
        }
        return false;
    }

    // 0x498217 -> 0x48a684, EAX local player, DX thing, EBX 98,
    // CX training state, stack row index + 1, RET 4.
    void training_command(unsigned id, unsigned state, unsigned argument,
                          const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        if (m.u32(0x4ba4b4, 0x4981e2) != 1) throw Unmapped{0x498217};
        if (trace) trace->build_command = {1, id, 98, state, argument};
        if (!begin_command(t, u, 98)) return;
        const auto owner = m.u8(t + 24, 0x48c764);
        const auto row = 0x4b61fc + 10 * (argument - 1);
        const auto index = low(m.u16(row + 8, 0x48c73f));
        auto delay = low(m.u16(0x4b26b2 + 2 * index, 0x48c74f));
        if (training_bonus(owner)) delay /= 2;
        if (!take(find_event(m, id, 12))) {
            const unsigned cost = low(m.u16(row + 2 * take(race_of(m, id)), 0x48c7ce));
            if (take(pay_cost(m, cost, 0, owner, notify))) {
                take(set_unit_state(m, id, state));
                take(flag_op(m, t + 20, 0x1000, 2));
                take(add_event(m, id, static_cast<std::uint16_t>(delay), 12,
                               [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            } else {
                take(set_unit_state(m, id, 0));
            }
            m.w32(u + 97, 0, 0x48c845);
        }
        m.w8(t + 37, 0, 0x48c870);
    }

    // 0x497df4, AX thing, plain RET. States 25 through 28 at a training house.
    void order19(unsigned id, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        const auto owner = m.u8(t + 24, 0x497f17);
        const auto pos = m.u32(t + 4, 0x497f1b);
        const auto here = take(thing_at(m, 1, pos & 255, (pos >> 16) & 255));
        const auto state = m.u8(u + 21, 0x497e7e);
        if (!state) {
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, 0x497ec3);
            return;
        }
        if (state < 25 || state > 28) throw Unmapped{0x497e8a};
        const unsigned category = state == 25 ? m.u8(0x4b3c38 + 32 * m.u8(t, 0x497ed1), 0x497ed7)
                                              : 5 + 2 * (state - 26);
        const auto required = m.u32(0x4b7978 + 4 * (category == 2 ? 3 : category), 0x497f31);
        const auto nearest = take(reachable_house(m, required, low(pos), high(pos), owner, 1));
        if (!here || (here != (nearest & 0xffff) &&
            m.u8(0x4b5e4c + 24 * m.u8(thing(here), 0x497f46), 0x497f6f) != required)) {
            // 0x497f87 repeats the house search from the resolved thing position.
            const auto from = take(thing_position(m, id));
            const auto house = static_cast<std::uint16_t>(
                take(reachable_house(m, required, low(from), high(from), owner, 1)));
            if (!house) {
                // 0x498042 scans every assignment, including repeated worker IDs.
                const auto a = 0x7628 * owner;
                for (unsigned i = 0; i < 39; ++i) {
                    const auto slot = 0x587b54 + a + 11 * i;
                    if (m.u16(slot, 0x49804e) != id) continue;
                    const auto mask = m.u32(0x4b7ad8 + 16 * i, 0x498059);
                    m.w16(slot, 0, 0x49805f);
                    m.w32(0x587b0a + a, m.u32(0x587b0a + a, 0x498068) & ~mask, 0x498068);
                }
                take(set_unit_state(m, id, 0));
                m.w32(u + 97, 0, 0x4980ac);
                take(cancel_events(m, id, 12));
                take(flag_op(m, t + 20, 0x1000, 2));
                return;
            }
            const auto point = take(thing_position(m, house));
            const auto x = static_cast<std::uint16_t>(low(point) + 1);
            const auto y = static_cast<std::uint16_t>(high(point) + 1);
            m.w16(u + 2, house, 0x498001);
            m.w16(u + 84, x, 0x49800d);
            m.w16(u + 86, y, 0x498016);
            const unsigned to = x | (unsigned(y) << 16);
            if (trace) trace->routes.push_back({id, from, to, 0x42da38});
            if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
            return;
        }
        if (take(find_event(m, id, 12)) || (m.u8(t + 21, 0x4980fc) & 16) ||
            (m.u8(u + 37, 0x49811c) & 128)) return;
        take(flag_op(m, u + 35, 0x800000, 1));
        if (!(m.u8(t + 19, 0x498157) & 128)) return;
        // 0x498192..0x498206 uses row 13 for advanced training after travel.
        const unsigned argument = state != 25 ? category :
            category == 2 || category == 5 || category == 7 || category == 9 ? category + 1 : 13;
        training_command(id, state, argument, notify);
    }

    // 0x499765 -> 0x498664, AX worker, plain RET.
    // 0x48b9ae. Command 125, DX actor, CX ability bit, stacked zero, RET 4.
    void train_ability(unsigned id, unsigned bit, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        if (!begin_command(t, u, 125)) return;
        const auto entry = 0x4b63e8 + 18 * bit;
        const auto tier = m.u8(entry + 4, 0x4516f7);
        const auto race = take(race_of(m, id));
        const auto price = m.u16(0x4b62fc + 10 * tier + 2 * race, 0x451713);
        if (!take(pay_cost(m, price, 0, m.u8(t + 24, 0x48b9bd), notify))) {
            m.w32(u + 97, 0, 0x48ba95);
            take(set_unit_state(m, id, 0));
            return;
        }
        take(set_unit_state(m, id, m.u16(entry, 0x45172f)));
        take(cancel_events(m, id, 14));
        take(flag_op(m, t + 20, 0x4000, 2));
        const std::uint16_t index = m.u16(0x4b6304 + 10 * tier, 0x45175d) - 1;
        const auto delay = m.u16(0x4b26a0 + 2 * index, 0x48ba5c);
        take(add_event(m, id, delay, 14, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    }

    // 0x498664 (research) and 0x498a00 (ability) share the house approach.
    void training_order(unsigned id, bool ability, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        const auto owner = m.u8(t + 24, 0x498680);
        const auto pos = m.u32(t + 4, 0x498756);
        const auto here = take(thing_at(m, 1, pos & 255, (pos >> 16) & 255));
        const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x4986e0), 0x4986e9);
        // 0x498640 is indexed by category minus two. Categories 2
        // and 3 consult the task, while 9 and 10 go straight to 5.
        unsigned destination;
        if (ability) destination = 5;
        else if (category == 2 || category == 3) {
            switch (m.u32(u + 101, 0x498713)) {
            case 32: destination = 5; break;
            case 33: destination = 3; break;
            case 34: destination = 4; break;
            default: throw Unmapped{0x498742};
            }
        } else if (category == 9 || category == 10) destination = 5;
        else if (category >= 5 && category <= 8) destination = 3;
        else throw Unmapped{0x498742};
        const auto nearest = take(reachable_house(m, destination, low(pos), high(pos), owner, 1));
        if (!here || (here != (nearest & 65535) &&
            m.u8(0x4b5e4c + 24 * m.u8(thing(here), 0x498786), 0x4987a6) != destination)) {
            const auto from = take(thing_position(m, id));
            const auto target = take(reachable_house(m, destination, low(from), high(from), owner, 1));
            if (target) {
                const auto origin = take(thing_position(m, target));
                const auto to = ((origin + 1) & 0xffff) | ((origin + 0x10000) & 0xffff0000);
                m.w16(u + 2, target, 0x49882f);
                m.w16(u + 84, low(to), 0x49883b);
                m.w16(u + 86, high(to), 0x498844);
                if (trace) trace->routes.push_back({id, from, to, 0x42da38});
                if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
                return;
            }
            // 0x49887e scans all slots. This path leaves the training count and event 13 alone.
            const auto a = 0x7628 * owner;
            for (unsigned i = 0; i < 39; ++i) {
                const auto slot = 0x587b54 + a + 11 * i;
                if (m.u16(slot, 0x49887e) != id) continue;
                const auto mask = m.u32(0x4b7ad8 + 16 * i, 0x498889);
                m.w16(slot, 0, 0x49888f);
                m.w32(0x587b0a + a, m.u32(0x587b0a + a, 0x498898) & ~mask, 0x498898);
            }
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, ability ? 0x498bfc : 0x4988d4);
            if (ability) {
                take(cancel_events(m, id, 14));
                take(flag_op(m, t + 20, 0x4000, 2));
            }
            return;
        }
        if (take(find_event(m, id, ability ? 14 : 11)) || (m.u8(t + 21, 0x498900) & (ability ? 64 : 8)) ||
            (m.u8(u + 37, 0x49891c) & 128)) return;
        take(flag_op(m, u + 35, 0x800000, 1));
        if (!(m.u8(t + 19, 0x49893c) & 128)) return;
        if (ability) {
            // 0x498cbb issues command 125 once the worker is inside.
            if (!m.u32(0x4ba4b4, 0x498cb6)) throw Unmapped{0x489144};
            return train_ability(id, m.u16(u + 101, 0x498cae), notify);
        }
        // 0x498955 -> 0x48a684, EAX local, DX worker, BX 99, CX and stack zero, RET 4.
        const auto local = m.u32(0x4ba4b4, 0x49894c);
        if (trace) trace->build_command = {local, id, 99, 0, 0};
        if (!local) throw Unmapped{0x489144};
        research_command(id, {});
    }

    void research_command(unsigned id, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        const auto owner = m.u8(t + 24, 0x48c0cb);
        const auto pos = m.u32(t + 4, 0x48c095);
        begin_command(t, u);
        if (!take(find_event(m, id, 11))) {
            take(flag_op(m, t + 16, 4, 2));
            const auto type = house_type(m, pos & 255, (pos >> 16) & 255);
            const auto group = m.u8(0x4b5e4c + 24 * (type - 1), 0x48c0ae);
            const auto row = 10u * (group - 3);
            const auto cost = high(m.u32(0x4b61aa + row + 2 * take(race_of(m, id)), 0x48c0e4));
            if (take(pay_cost(m, cost, 2500, owner, notify))) {
                take(flag_op(m, t + 20, 0x800, 2));
                const auto index = high(m.u32(0x4b61b2 + row, 0x48c138));
                const auto delay = m.u16(0x4b26b2 + 2 * index, 0x48c144);
                take(add_event(m, id, delay, 11, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                take(set_unit_state(m, id, 19));
                if (owner == m.u8(0x4b342c, 0x48c16c)) close_commands(m);
            } else {
                m.w32(u + 97, 0, 0x48c19e);
                leave_house(id);
            }
        }
        m.w8(t + 37, 0, 0x48c1b0);
    }

    // 0x48b29b, command 97, DX member, CX upgrade, stacked zero, RET 4.
    void train_upgrade(unsigned id, unsigned choice, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        if (!begin_command(t, u, 97)) return;
        const auto k = m.u8(t + 24, 0x48b2b4);
        const auto row = 0x4b61c8 + 10 * choice;
        const auto cost = high(m.u32(row + 2 * take(race_of(m, id)), 0x48b2bc));
        if (!take(pay_cost(m, cost, 0, k, notify))) {
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, 0x48c8c4);
        } else {
            take(flag_op(m, t + 16, 4, 2));
            if (!take(find_event(m, id, 13))) {
                take(flag_op(m, t + 20, 0x2000, 2));
                const auto index = high(m.u32(row + 8, 0x48b338));
                const auto delay = m.u16(0x4b269e + 2 * index, 0x48b347);
                take(add_event(m, id, delay, 13, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                take(set_unit_state(m, id, choice + 20));
            }
        }
        m.w8(t + 37, 0, 0x48b378);
    }

    // 0x4982cc, AX thing, plain RET. Both category-4 house searches
    // pass force 1 on the stack. The second uses the resolved position.
    void approach_house(unsigned id, const std::function<void(unsigned)>& notify) {
        const auto t = thing(id), u = unit(m, t);
        if ((m.u8(t + 16, 0x4982ff) & 2) || (m.u8(u + 37, 0x498318) & 32)) return;
        const auto k = m.u8(t + 24, 0x4982ed);
        const auto pos = m.u32(t + 4, 0x49832d);
        const auto first = take(reachable_house(m, 4, low(pos), high(pos), k, 1));
        const auto here = take(thing_at(m, 1, pos & 255, (pos >> 16) & 255));
        if (here && (here == first || m.u8(0x4b5e4c + 24 * m.u8(thing(here), 0), 0x498392) == 4)) {
            if (take(find_event(m, id, 13)) || (m.u8(t + 21, 0x49852d) & 32) ||
                (m.u8(u + 37, 0x498549) & 128)) return;
            take(flag_op(m, u + 35, 0x800000, 1));
            if (!(m.u8(t + 19, 0x498569) & 128)) return;

            // 0x4985a0 -> 0x48a684, DX worker, BX 97, CX state minus
            // 20, stack zero, RET 4. The state comes from the order argument.
            const auto choice = (m.u16(u + 101, 0x498589) - 20u) & 65535;
            const auto local = m.u32(0x4ba4b4, 0x49859b);
            if (trace) trace->build_command = {local, id, 97, choice, 0};
            if (!local) throw Unmapped{0x489144};
            train_upgrade(id, choice, notify);
            return;
        }
        const auto from = take(thing_position(m, id));
        const auto target = take(reachable_house(m, 4, low(from), high(from), k, 1));
        if (!target) {
            // 0x498466 matches every assignment, including repeated worker IDs.
            const auto a = 0x7628 * k;
            for (unsigned i = 0; i < 39; ++i) {
                const auto slot = 0x587b54 + a + 11 * i;
                if (m.u16(slot, 0x498466) != id) continue;
                m.w16(slot, 0, 0x498471);
                const auto mask = m.u32(0x4b7ad8 + 16 * i, 0x498478);
                m.w32(0x587b0a + a, m.u32(0x587b0a + a, 0x49847e) & ~mask, 0x498488);
            }
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, 0x4984cc);
            m.w32(a + 0x588070, m.u32(a + 0x588070, 0x4984d9) - 1, 0x4984d9);
            take(cancel_events(m, id, 13));
            take(flag_op(m, t + 20, 0x2000, 2));
            return;
        }
        const auto origin = take(thing_position(m, target));
        const auto to = ((origin + 1) & 0xffff) | ((origin + 0x10000) & 0xffff0000);
        m.w16(u + 2, target, 0x498414);
        m.w16(u + 86, high(to), 0x49841f);
        m.w16(u + 84, low(to), 0x498431);
        if (trace) trace->routes.push_back({id, from, to, 0x42da38});
        if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
    }

    // 0x4771f4, EAX thing, plain RET.
    void consider_target(unsigned id, unsigned t, unsigned u, SearchStack stack = {}) {
        const auto state = m.u8(u + 21, 0x47721a), flags = m.u8(t + 16, 0x47723d);
        if (!(flags & 128)) return;
        const auto f = m.u8(u + 0x24, 0x477261);
        const bool moving = state == 1 || state == 0x72;
        if (!(f & 1) && !(m.u8(u + 0x25, 0x47727b) & 0xc0) &&
            ((!moving && state != 4) || (flags & 2) || (moving && (f & 16)))) {
            const auto result = search(id, stack);
            if (result.target && result.target != m.u16(u + 2, 0x477308)) {
                minimap_clip = false;
                // 0x477335 tests the member state for zero before the
                // comparisons with 2 and 3. The unlink branch is unreachable.
                for (auto node = m.u32(t + 0x31, 0x47731d); node; node = m.u32(node + 4, 0x4773b4)) {
                    const auto member = m.u32(node, 0x477335);
                    if (member == id || m.u8(unit(m, thing(member)) + 21, 0x477351)) continue;
                    // 0x42e07c queries the leader's first waypoint.
                    if (!m.u32(u + 4, 0x42e09e) || (m.u8(u + 36, 0x47739a) & 4))
                        first_order(menu, member, result, trace);
                }
                first_order(menu, id, result, trace);
            }
        }
        const auto extra = m.u8(u + 0x25, 0x477419);
        if (!((m.u8(u + 36, 0x4773ed) & 4) && !m.u8(u + 21, 0x4773f6)) && !(extra & 64)) return;
        if (extra & 128) return;
        unsigned direction = 0;
        if (f & 32) {
            const unsigned player = m.u8(0x4b342c, 0x477466);
            const auto target = thing(m.u16(0x5441ad + 257 * (player - 1), 0x477477));
            const auto d = direction_to(m.u32(t + 4, 0x477497), m.u32(target + 4, 0x47748d));
            direction = take(new_arg(m, heap, d, 0));
        }
        const auto tail = take(new_arg(m, heap, id, 0));
        m.w32(tail + 8, direction, 0x45ebac);
        const auto head = take(new_arg(m, heap, 1, 0));
        m.w32(head + 8, tail, 0x45ebac);
        minimap_clip = false;
        wander(head);
        take(free_args(m, heap, head));
    }

    void computer(unsigned k, bool build = false) {
        const unsigned offset = 0x7628 * k;
        // 0x492c50, then the empty 0x4916e0.
        if (!m.u8(0x587b09 + offset, 0x492c5b)) {
            m.w32(0x4b6560 + 4 * k, 0, 0x492c68);
            if ((has_location(0x587b17 + offset) || has_location(0x588078 + offset)) && count_units(k) > 12) {
                m.w32(0x4b6560 + 4 * k, 2, 0x492ca1);
                m.w8(0x587b09 + offset, 1, 0x492ca8);
            }
        }
        if (build) {
            const auto available = count_units(k, false);
            if (m.u8(0x58806f + offset, 0x4934aa)) assign_explorers(k, offset, available);
            plan_build(k, offset);
        }
        // 0x499c70 uses the owner's list, not the global list.
        for (auto id = m.u16(0x5441a5 + 257 * (k - 1), 0x499c87); id;
             id = m.u16(thing(id) + 0x3d, 0x49a000)) {
            const auto t = thing(id), u = unit(m, t);
            auto state = m.u8(u + 0x15, 0x499cbe), flags = m.u8(t + 16, 0x499ce7);
            if (state == 2 || state == 3 || (flags & 0xa0) != 0x80) continue;
            if (build) {
                profile_order(k, id, t, u);
                if (m.u32(u + 97, 0x499fdd)) continue;
            }
            const auto slot = minimap_clip ? SearchStack::clip :
                              !build && m.u32(0x4b2648, 0x41a60e) ? SearchStack::tips : SearchStack::unknown;
            consider_target(id, t, u, {slot, build ? 0 : menu.profile2_search_esp});
        }
        // 0x49a048 skips the car body for profile 2.
        for (auto car = m.u16(0x54419d + 257 * (k - 1), 0x49a01a); car;
             car = m.u16(thing(car) + 0x3d, 0x49a318)) {
            if (m.u32(0x580a80 + offset, 0x49a041) == 2) continue;
            const auto seats = 0x4e980c + 40 * m.u16(thing(car) + 2, 0x49a058);
            unsigned passengers[4];
            bool assigned = false;
            for (unsigned i = 0; i < 4; ++i) {
                passengers[i] = m.u16(seats + 2 * i, 0x49a06e);
                // Even an empty seat indexes thing zero here.
                if (m.u32(unit(m, thing(passengers[i])) + 97, 0x49a09b) == 22) assigned = true;
            }
            if (assigned) continue;
            unsigned best = 0, priority = 0;
            for (auto passenger : passengers) {
                if (!passenger) continue;
                const auto t = thing(passenger);
                const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x49a148), 0x49a151);
                const auto rank = m.u8(0x4ba534 + category, 0x49a1f1);
                if (best && rank <= priority) continue;
                best = unit(m, t);
                priority = rank;
                m.w32(best + 97, 0, 0x49a1f7);
            }
            if (best) m.w32(best + 97, 22, 0x49a304);
        }
    }
};
// 0x432f80, AX actor, DX target (unused), EBX distance flag, plain RET.
unsigned pursuit_delay(const Memory& m, WatcomRand& rng, unsigned t, bool distant) {
    unsigned delay = 15;
    if (distant) {
        const auto sub = m.u8(t, 0x432fa1);
        if (m.u8(t + 1, 0x432f96) == 2) {
            delay = m.u8(0x4b3c42 + 32 * sub, 0x432fac);
            if (sub == 69) delay *= 2;
        } else {
            delay = m.u8(0x4b481b + 28 * sub, 0x432fd3);
        }
    }
    const auto owner = m.u8(t + 24, 0x432fff);
    if (m.u8(t + 27, 0x432ff6) == 2 ||
        (owner >= 1 && owner <= 8 && (m.u8(0x544194 + 257 * (owner - 1), 0x433019) & 2)))
        delay /= 2;
    const bool increase = rng.next() % 2;
    const unsigned change = rng.next() % 4;
    return increase ? delay + change : delay - change;
}

// 0x433074, AX actor, DX target. For units the divisor is always four.
void pursuit_offsets(Memory& m, unsigned t, unsigned a) {
    if (m.u8(t + 1, 0x43308e) == 3 && !m.u8(t, 0x433097)) return;
    const int x = unit_pixel(m, t, false), y = unit_pixel(m, t, true);
    const int tx = unit_pixel(m, a, false), ty = unit_pixel(m, a, true);
    m.w32(t + 29, (tx - x) / 4, 0x433153);
    m.w8(t + 37, 1, 0x43316e);
    m.w32(t + 33, (ty - y) / 4, 0x433175);
}

// 0x45cabc, AX x, DX y, plain RET.
bool clear_tile(const Memory& m, int x, int y) {
    const auto cell = m.u16(0x4f1f28 + 2 * (192 * y + x), 0x45cae2);
    const auto ground = cell & 0xf800;
    if (ground == 0x3000 || ground == 0x3800 || (ground >= 0x6000 && ground <= 0xd800))
        return false;
    for (unsigned h = cell & 0x7ff; h; h = m.u16(thing(h) + 14, 0x45cb55)) {
        const auto type = m.u8(thing(h) + 1, 0x45cb1f);
        if (type == 1 && take(house_health(m, h)) != 4) return false;
        if (type == 5 && m.u8(thing(h), 0x45cb3f) == 1) return false;
    }
    return true;
}
}  // namespace

// 0x451f05 and 0x451f50 use the same 0x28-byte stack frame.
// 0x43a842 previously saved ECX and EDX in the two score slots.
void MainMenu::spell_hit(unsigned caster, unsigned t, unsigned u) {
    auto& m = memory;
    HitStack stack{caster, m.u16(t + 4, 0x43a80e)};
    apply_hit(caster, m.u16(u + 2, 0x451efb), -12, false, &stack);
    const auto actor = m.u16(u + 2, 0x451f20);
    const auto owner = m.u8(thing(actor) + 24, 0x451f33);
    // 0x451f50, AX respondent, DX caster, EBX zero, plain RET.
    if (m.u8(0x544194 + 257 * (owner - 1), 0x451f40) & 8)
        ai_first_order(actor, caster, stack, ai_trace);
}

// 0x4725a8, AX thing, plain RET. This exit preserves the AI assignment.
void move_to_house_exit(Memory& m, std::span<std::uint8_t> maps, unsigned id) {
    const auto t = thing(id);
    const auto x = m.u8(t + 4, 0x4725cf), y = m.u8(t + 6, 0x4725c9);
    const auto house = take(thing_at(m, 1, x, y));
    if (!house) return;
    take(unlink(m, maps, id, x, y));
    const auto door = house_entrance(m, house);
    if (!place_at_exit(m, maps, m.u8(t + 24, 0x4725e0), id, door & 255, ((door >> 16) + 1) & 255))
        take(link(m, maps, id, x, y));  // 0x47267e
}

// 0x45cb6c, EAX and EDX point to positions, BX actor, CX target, plain RET.
static bool clear_line(const Memory& m, unsigned from, unsigned to, unsigned actor, unsigned target,
                       MainMenu::HitStack* prior) {
    int x = low(from), y = high(from);
    const int dx = low(to) - x, dy = high(to) - y;
    const auto type = m.u8(thing(actor) + 1, 0x45cb86);
    if (type == 2 && std::abs(dx) <= 1 && std::abs(dy) <= 1) return true;
    if (type == 3 && dx >= -1 && dx <= 2 && dy >= -1 && dy <= 2) return true;
    const bool vertical = std::abs(dx) < std::abs(dy);
    const int length = std::max(std::abs(dx), std::abs(dy));
    if (!length) throw Unmapped{0x45cc64};
    const int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    const int step = 100 * std::min(std::abs(dx), std::abs(dy)) / length;
    // 0x45ccc6 and 0x45cd7b store these locals in the future
    // 0x494830 output slots when called through 0x45ced0.
    if (prior && dx) {
        prior->at_0 = x + sx;
        if (vertical) prior->at_4 = step;
    }
    // Both diagonal loops start with half the truncated increment.
    int error = step / 2;
    for (int i = 1; i < length; ++i) {
        if (vertical) y += sy;
        else x += sx;
        error += step;
        if (error >= 100) {
            error -= 100;
            if (vertical) x += sx;
            else y += sy;
        }
        if (take(in_cell(m, target, x, y)) == 1) return true;
        if (!clear_tile(m, x, y)) return false;
    }
    return true;
}

bool clear_line(const Memory& m, unsigned from, unsigned to, unsigned actor, unsigned target) {
    return clear_line(m, from, to, actor, target, nullptr);
}

// 0x45ced0, AX actor, DX target, plain RET. A blocked line returns zero
// even when the pursuit is restarted at 0x45d13a.
static bool unit_sight(Memory& m, Heap& heap, std::span<std::uint8_t> maps, unsigned id, unsigned target,
                       MainMenu::HitStack* prior = nullptr) {
    const auto t = thing(id), a = thing(target);
    const auto from = m.u32(t + 4, 0x45cfeb), goal = m.u32(a + 4, 0x45cf0c);
    if (clear_line(m, from, goal, id, target, prior)) return true;
    if (m.u8(a + 1, 0x45cf1f) == 2) {
        const auto state = m.u8(unit(m, a) + 21, 0x45cf3b);
        if (state == 2 || state == 3) return false;
    }
    const auto u = unit(m, t);
    const auto sub = m.u8(t, 0x45cf8a);
    if (sub == 8 || sub == 9 || (m.u8(t + 20, 0x45cfa7) & 1) || (m.u8(u + 36, 0x45cfbb) & 2))
        return false;
    if (!take(cells_connected(m, low(goal), high(goal), low(from), high(from)))) {
        take(set_unit_state(m, id, 0));
        m.w16(u + 2, 0, 0x45d162);
        take(stow_unit(m, maps, id));
        return false;
    }
    const auto saved = m.u32(u + 84, 0x45d035);
    if (low(saved) != 255 && high(saved) != 255 && saved != goal) {
        const int dx = low(saved) - low(goal), dy = high(saved) - high(goal);
        if (integer_root(dx * dx + dy * dy) > m.u8(0x4b3c45 + 32 * sub, 0x45d093)) {
            m.w32(u + 84, goal, 0x45d0ce);
            take(unit_route(m, heap, id, from, goal, 0x42da38, maps));
        }
    }
    take(set_unit_state(m, id, 1));
    m.w16(u + 2, target, 0x45d12b);
    if (!(m.u8(u + 37, 0x45d133) & 32)) take(start_unit_move(m, maps, id));
    return false;
}

// 0x4236b8, AX thing, plain RET. The lookup accepts both ids,
// but cancellation and insertion use the high (id + 0x800) form.
void MainMenu::refresh_contact(unsigned id, HitStack* prior, unsigned attacker) {
    auto& m = memory;
    const auto t = thing(id);
    const auto existing = take(find_event(m, id, 31));
    if (!existing && m.u8(unit(m, t) + 30, 0x4236ee)) {
        // 0x423706 -> 0x47c2cd -> 0x47c206. The pushes at 0x4111fa/b
        // save EDI (row in DI) and EBP (attacker) over the future outputs.
        const auto path = unit_sound(t, false, 0x800201ee).path;
        if (prior && path == SoundPath::one_shot) *prior = HitStack{m.u16(t + 6, 0x47c292), attacker};
        if (prior && path == SoundPath::hidden) prior->at_4 = 0x800201ee;  // 0x42a495 saves ECX
    }
    // 0x427165/6 save ECX (event owner) and EDX (one-based event index).
    unsigned removed = 0;
    take(cancel_events(m, id + 0x800, 31, &removed));
    if (prior && removed) *prior = HitStack{id + 0x800, removed};
    m.w8(t + 17, m.u8(t + 17, 0x423735) | 16, 0x423743);
    take(add_event(m, id + 0x800, 160, 31, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

// 0x45b938, AX actor, DL distance, BX bonus. 0x429a28 draws
// from (EAX, EDX] and adds EBX. Both use plain RET.
static int pursuit_roll(const Memory& m, WatcomRand& rng, unsigned t, bool distant, int bonus) {
    const bool vehicle = m.u8(t + 1, 0x45b95c) == 3;
    const auto sub = m.u8(t, vehicle ? 0x45ba38 : 0x45b977);
    const auto row = vehicle ? 0x4b4804 + 28 * sub + (distant ? 20 : 17)
                             : 0x4b3c38 + 32 * sub + (distant ? 7 : 4);
    const int lo = m.u8(row, vehicle ? 0x45ba63 : 0x45b9b5);
    const int hi = m.u8(row + 1, vehicle ? 0x45ba60 : 0x45b9b2);
    if (hi == lo) throw Unmapped{0x429a3a};
    int result = static_cast<int>(rng.next()) % (hi - lo) + 1 + lo + m.u8(row + 2, vehicle ? 0x45ba5d : 0x45b9af);
    if (!vehicle) {
        const auto u = unit(m, t);
        if (m.u8(u + 26, 0x45b9ed)) result += 5;
        if (distant && has_subtype(m, u, 9)) result += 7;
    }
    result += bonus;
    const auto effect = m.u8(t + 27, 0x45ba95);
    if (effect == 2) result += 10;
    if (effect == 6) result += 6;
    return -result;
}

// 0x42bda0, AX id, plain RET. Only the top-left terrain is tested.
// Occupants are removed in row order, then links are added down the left side first.
void MainMenu::relocate_subtype_two(unsigned id) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto cell = [](unsigned x, unsigned y) { return 0x4f1f28 + 2 * (192 * y + x); };
    unsigned x, y;
    for (;;) {
        x = rng.next() % 191;
        y = rng.next() % 191;
        const auto terrain = m.u16(cell(x, y), 0x42bddc) & 0xf800;
        if (terrain < 0xe000 || terrain > 0xf000) break;
    }
    for (unsigned row = y; row < y + 2; ++row) {
        for (unsigned col = x; col < x + 2; ++col) {
            for (;;) {
                const auto occupant = m.u16(cell(col, row), 0x42be3d) & 0x7ff;
                const auto kind = m.u8(thing(occupant) + 1, 0x42be51);
                if (!kind) break;
                switch (kind) {
                case 1: remove_ruin(occupant); break;
                case 2: begin_death(occupant, false); remove_unit(occupant); break;
                case 3:
                    destroy_vehicle(occupant);  // 0x42be9b
                    remove_vehicle(occupant);   // 0x42bea2
                    break;
                case 4: case 5: case 6: case 8: remove_item(occupant); break;
                default: throw Unmapped{0x42bea7};
                }
            }
        }
    }
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    take(link(m, maps, id, x, y));
    take(link(m, maps, id, x, y + 1));
    take(link(m, maps, id, x + 1, y + 1));
    take(link(m, maps, id, x + 1, y));
    m.w16(t + 4, x, 0x42bf32);
    m.w16(t + 6, y, 0x42bf44);
    m.w8(u + 20, 0, 0x42bf5e);
    m.w8(t + 8, 0, 0x42bf67);
    take(set_unit_state(m, id, 0x51));
    unit_sound(t, false, 0x8002008a);
    m.w16(u + 16, m.u16(0x4b3c39 + 32 * m.u8(t, 0x42bf8b), 0x42bf9b), 0x42bfa2);
}

// 0x42bfb4, AX id, plain RET. Subtype 2 relocates before ordinary list removal.
void MainMenu::remove_unit(unsigned id) {
    if (!id) return;  // 0x42bfbc, including empty cells at 0x45624c
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    // 0x4600b0, AX thing, plain RET. Pop each membership before
    // removing the first matching member from the trigger's own list.
    for (auto n = m.u32(t + 81, 0x4600c4); n;) {
        const auto slot = 0x5e0ae0 + 4 * m.u32(n, 0x4600d8);
        const auto next = m.u32(n + 4, 0x4600d5);
        take(free_4105a8(heap, n));
        n = next;
        const auto record = m.u32(slot, 0x4600e6);
        if (!record) continue;
        for (auto link = record + 12; const auto member = m.u32(link, 0x4600f4); link = member + 4) {
            if (m.u32(member, 0x4600ff) != id) continue;
            m.w32(link, m.u32(member + 4, 0x460119), 0x46011c);
            take(free_4105a8(heap, member));
            break;
        }
        if (m.u32(record + 12, 0x460140)) continue;
        take(free_args(m, heap, m.u32(record + 8, 0x460146)));
        m.w32(record + 8, 0, 0x460150);
        m.w32(slot, 0, 0x460159);
        take(free_4105a8(heap, record));
    }
    // 0x47ad1c shifts only the first match per group, retaining the last word.
    for (unsigned group = 0; group < 10; ++group) {
        const auto base = 0x4b99e0 + 36 * group;
        for (unsigned j = 0; j < 36; j += 2) {
            if (m.u16(base + j, 0x47ad1c) != id) continue;
            for (; j < 34; j += 2)
                m.w16(base + j, m.u16(base + j + 2, 0x47ad1c), 0x47ad1c);
            break;
        }
    }
    // 0x47da64, repeated until no queued request remains.
    while (cancel_route_request(m, heap, id)) {}
    const unsigned owner = m.u8(t + 24, 0x42bff2), sub = m.u8(t, 0x42c02e);
    const auto stride = (owner - 1) * 257;
    if (owner && owner <= 8 && (m.u8(t + 16, 0x42c002) & 128) && !(m.u8(t + 17, 0x42c00b) & 4)) {
        m.w16(0x544190 + stride, m.u16(0x544190 + stride, 0x42c026) - 1, 0x42c034);
        const auto count = 0x544141 + stride + sub;
        m.w8(count, m.u8(count, 0x42c040) - 1, 0x42c040);
    }
    clear_unit_command(id);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    take(unlink(m, maps, id, m.u8(t + 4, 0x42c080), m.u8(t + 6, 0x42c07a)));
    if (sub == 5) {
        // 0x42c094..0x42c0f6. Exclude this thing while rebuilding
        // the list read by 0x43e7bc, then restore it for the removal tail.
        m.w8(t, 0, 0x42c096);
        m.w16(0x4b4800, 0, 0x42c09e);
        for (auto n = m.u16(0x4b26d0, 0x42c0a6); n; n = m.u16(thing(n) + 77, 0x42c0dc)) {
            const auto other = thing(n);
            if (m.u8(other + 1, 0x42c0b3) != 2 || m.u8(other, 0x42c0bc) != 5) continue;
            const auto head = m.u16(0x4b4800, 0x42c0c5);
            m.w16(0x4b4800, n, 0x42c0cc);
            m.w16(other + 53, head, 0x42c0d2);
        }
        m.w8(t, 5, 0x42c0f6);
    }
    if (sub == 2) {
        const auto x = m.u8(t + 4, 0x42c122), y = m.u8(t + 6, 0x42c116);
        take(unlink(m, maps, id, x, y + 1));
        take(unlink(m, maps, id, x + 1, y + 1));
        take(unlink(m, maps, id, x + 1, y));
        relocate_subtype_two(id);
        detach_pursuers(id);
        return;
    }
    detach_pursuers(id);
    for (unsigned i = 0; i < 8; ++i) {
        const auto leader = 0x544192 + 257 * i;
        if (m.u16(leader, 0x42c192) != id) continue;
        take(remove_release_events(m, id));
        m.w16(leader, 0, 0x42c1ad);
        if (m.u32(0x4b66ec, 0x42c1a7) == 1 && m.u8(0x4b342c, 0x42c1bb) == i + 1)
            throw Unmapped{0x42c1da};
    }
    campaign_casualty(m, sub);
    const auto splice = [&](unsigned offset, unsigned head, bool tail) {
        const auto prev = m.u16(t + offset, 0x42c393), next = m.u16(t + offset + 2, 0x42c393);
        if (head && m.u16(head, 0x42c3d8) == id) m.w16(head, next, 0x42c3e8);
        if (tail && m.u16(head + 2, 0x42c3ef) == id) m.w16(head + 2, prev, 0x42c3ef);
        if (prev) m.w16(thing(prev) + offset + 2, next, 0x42c393);
        if (next) m.w16(thing(next) + offset, prev, 0x42c393);
    };
    if (owner && owner <= 12) {
        splice(59, 0x5441a5 + stride, true);
        splice(63, 0x5441a9 + stride + 4 * m.u8(0x4b3c38 + 32 * sub, 0x42c3b5), true);
    }
    for (unsigned offset : {61, 59, 65, 63}) m.w16(t + offset, 0, 0x42c592);
    splice(75, 0x4b26d0, false);
    m.w16(t + 77, 0, 0x42c592);
    m.w16(t + 75, 0, 0x42c592);
    splice(71, 0, false);
    m.w16(t + 71, 0, 0x42c592);
    m.w16(t + 73, 0, 0x42c592);

    // 0x43bebc removes the passenger from every vehicle still in the world.
    for (unsigned n = m.u16(0x4b26d0, 0x43bebc); n; n = m.u16(thing(n) + 77, 0x43bf80)) {
        const auto a = thing(n);
        if (m.u8(a + 1, 0x43bebc) != 3) continue;
        const auto seats = 0x4e980c + 40 * m.u16(a + 2, 0x43bebc);
        bool occupied = false;
        for (unsigned j = 0; j < 8; j += 2) {
            const auto passenger = m.u16(seats + j, 0x43bf08);
            if (passenger == id) m.w16(seats + j, 0, 0x43bf16);
            else if (passenger) occupied = true;
        }
        if (occupied) continue;
        const auto player = m.u8(a + 24, 0x43bf2d);
        if (!player) continue;
        take(change_owner(m, n, player - 1, -1));
        m.w8(a + 24, 0, 0x43bf54);
        clear_unit_command(n);
        if (m.u8(a, 0x43bf5f) == 3) continue;
        stop_vehicle(n);
        m.w32(seats + 20, 0, 0x43bf72);
        detach_pursuers(n);
    }
    for (unsigned i = 0; i < 120; i += 4) m.w32(u + i, 0, 0x42c72d);
    for (unsigned i = 0; i < 124; i += 4) m.w32(t + i, 0, 0x42c749);
}

// 0x438cb8, AX actor, RET. Release subtype zero attackers sharing its target.
void MainMenu::release_attackers(unsigned id) {
    auto& m = memory;
    const auto u = unit(m, thing(id));
    const auto target = m.u16(u + 2, 0x438cb8);
    for (auto n = m.u16(0x4b26d0, 0x438cb8); n; n = m.u16(thing(n) + 77, 0x438da0)) {
        const auto a = thing(n);
        if (m.u8(a + 1, 0x438cb8) != 2 || m.u8(a, 0x438cb8)) continue;
        const auto v = unit(m, a);
        if (m.u8(v + 21, 0x438cb8) != 1 || m.u16(v + 2, 0x438cb8) != target) continue;
        take(set_unit_state(m, n, 0));
        m.w16(v + 2, 0, 0x438d87);
        take(flag_op(m, v + 35, 0x1000, 2));
    }
    m.w16(u + 2, 0, 0x438dd8);
}

// 0x45a1f4, AX victim, EDX 1 for death or 0 for script removal, plain RET.
void MainMenu::begin_death(unsigned id, bool killed) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto sub = m.u8(t, 0x45a22e);
    // 0x45a22c skips subtype callbacks (including 0x438cb8) on removal.
    if (killed && sub == 63) {
        // 0x459df4 allocates the visual before resolving the nine cells in row order.
        const int x = low(m.u32(t + 4, 0x459e3f)), y = high(m.u32(t + 4, 0x459e49));
        if (const auto made = take(new_thing(m, 7))) {
            const auto e = thing(made);
            m.w8(e, 4, 0x426b56);
            m.w16(e + 25, id, 0x426b5d);
            m.w16(e + 4, x, 0x459e3f);
            m.w16(e + 6, y, 0x459e49);
            m.w8(e + 8, 0, 0x459e51);
            m.w32(e + 10, 0x80010104, 0x459e58);
        } else resource_message(0x80000448, 160);
        for (int row = std::max(0, y - 1); row <= std::min(191, y + 1); ++row) {
            for (int col = std::max(0, x - 1); col <= std::min(191, x + 1); ++col) {
                const auto other = take(thing_at(m, 2, col, row));
                if (other && other != id) apply_hit(id, other, -int(10 + rng.next() % 11), true);
            }
        }
    }
    if (killed && m.u8(t, 0x45a24a) == 1) release_attackers(id);
    if ((m.u8(t + 16, 0x45a26a) & 5) == 5) close_commands(m);
    clear_unit_command(id);
    if (m.u16(0x4b274c, 0x45a289) == id) m.w16(0x4b274c, 0, 0x45a294);
    take(set_unit_state(m, id, 2));
    m.w32(u + 97, 0, 0x45a2cc);
    auto storage = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    const auto player = 0x5440f8 + 257 * (m.u8(t + 24, 0x45a2e5) - 1);
    if ((m.u8(player + 0x9c, 0x45a2e5) & 8) && m.u16(player + 0x9a, 0x45a2f5) == id) {
        auto successor = m.u16(player + 0xb5, 0x45a300);
        while (successor == id) successor = m.u16(t + 65, 0x45a313);
        m.w16(player + 0x9a, successor, 0x45a321);
        if (!successor) {
            // 0x45a345 clears this seat, then 0x45a356 enables profile zero.
            take(reset_ai_block(m, m.u8(t + 24, 0x45a33d)));
            take(setup_ai_block(m, storage, m.u8(t + 24, 0x45a34e), 0, 0, 0));
        }
    }
    // 0x45a37b and 0x45a3bb test the same bit. The first clear
    // leaves it zero for the second test.
    if (m.u8(u + 37, 0x45a37b) & 1) take(flag_op(m, u + 35, 0x10000, 2));
    // 0x45a3f2 walks the victim's copy of the group. For a multi-node
    // list, 0x45eb5c (EAX head in/out, RET) prunes states 2 and 3
    // from each other member's independent copy.
    auto group = m.u32(t + 49, 0x45a3e7);
    const bool multiple = group && m.u32(group + 4, 0x45a3f2);
    while (group) {
        const auto member = m.u32(group, 0x45a401);
        if (multiple && member != id) {
            auto link = thing(member) + 49;
            while (const auto n = m.u32(link, 0x45eb66)) {
                const auto other = thing(m.u32(n, 0x45eb6a));
                const auto state = m.u8(unit(m, other) + 21, 0x45eb7d);
                if (state == 2 || state == 3) {
                    m.w32(link, m.u32(n + 4, 0x45eb91), 0x45eae8);
                    take(free_4105a8(heap, n));
                } else link = n + 4;
            }
        }
        const auto next = m.u32(group + 4, 0x45a420);
        take(free_4105a8(heap, group));
        group = next;
    }
    m.w32(t + 49, 0, 0x45a436);
    m.w8(t + 37, 0, 0x45a47c);
    if (killed && sub >= 52) {
        // 0x45a491 -> 0x45694c, AX victim, plain RET. Only the first
        // matching recruit record is marked, before stowing the unit.
        for (unsigned row = 0x4b6594; row < 0x4b6594 + 140; row += 10) {
            if (m.u16(row, 0x456969) != sub) continue;
            const auto side = m.u8(0x544122, 0x456978);
            m.w8(row + 6, 1, 0x45697e);
            const auto mission = m.u32(0x4b66e8, 0x456999);
            const auto level = m.u8(0x4b2774 + 44 * side + 4 * mission, 0x45699f);
            m.w8(row + 9, static_cast<std::uint8_t>(level - 1), 0x4569a8);
            break;
        }
    }
    take(stow_unit(m, storage, id));
    if (killed && sub < 12) {
        // 0x47c2fc uses the subtype directly for the neutral sound bank.
        unit_sound(t, false, 0x8002007du + sub);
    } else if (killed && sub >= 52) {
        unit_sound(t, false, 0x8001fffcu + sub);  // 0x47c350..0x47c35e
    } else if (killed) {
        const auto category = m.u8(0x4b3c38 + 32 * sub, 0x47c324);
        unit_sound(t, false, 0x80020018u + 6 * take(race_of(m, id)) + m.u8(0x4b6d86 + category, 0x47c326));
    }
    if (sub == 2) unit_sound(t, false, 0x8002008b);
    else m.w8(t + 8, 0, 0x45a4c7);
    take(flag_op(m, t + 16, 64, 2));
    if (killed && !(m.u8(t + 16, 0x45a524) & 32)) {
        // 0x45a51d and 0x45a5b4. Link each carried item while it
        // still has its old coordinates, then reveal and position it.
        for (unsigned offset : {22u, 24u}) {
            const auto item = m.u16(u + offset, offset == 22 ? 0x45a51d : 0x45a5b4);
            if (!item) continue;
            take(link(m, storage, item, m.u8(t + 4, 0x45a534), m.u8(t + 6, 0x45a52e)));
            take(flag_op(m, thing(item) + 16, 32, 2));
            m.w16(thing(item) + 4, m.u16(t + 4, 0x45a57e), 0x45a585);
            m.w16(thing(item) + 6, m.u16(t + 6, 0x45a5a0), 0x45a5a7);
            m.w16(u + offset, 0, offset == 22 ? 0x45a5ae : 0x45a654);
        }
        // 0x45a664 counts shifts with a nonzero remainder, including
        // gaps between set bits. CX is the highest occupied bit plus one.
        if (const auto bits = m.u32(u + 35, 0x45a664) & 31u) {
            const auto x = m.u8(t + 4, 0x45a69e), y = m.u8(t + 6, 0x45a698);
            const auto item = take(new_item(m, 5, x, y, std::bit_width(bits)));
            if (item) take(link(m, storage, item, x, y));
            else resource_message(0x80000448, 160);
        }
        if (sub == 0 || sub == 5) {
            const auto amount = sub ? 600 + rng.next() % 400 : 400 + rng.next() % 200;
            const auto x = m.u8(t + 4, 0x45a721), y = m.u8(t + 6, 0x45a714);
            const auto item = take(new_item(m, 3, x, y, amount));
            if (item) take(link(m, storage, item, x, y));
            else resource_message(0x80000448, 160);
        }
    }

    detach_pursuers(id);
}

void MainMenu::command_87(unsigned id) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    // 0x41cb5c -> 0x48a684 (EAX 1, DX id, EBX 0x57, CX 0, stack 0, RET 4).
    if (m.u32(0x4ba4b4, 0x41cb77) != 1) throw Unmapped{0x41cb7e};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    // Kind 8 dispatches command 0x57 directly to 0x48b3e6 and
    // skips the state restore at 0x41cc12.
    const auto kind = m.u8(t + 1, 0x48a7b1);
    if (kind == 2) {
        m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
        // Even for a seated unit, command 0x57 goes via 0x48affe to 0x48b3e6.
    }
    take(flag_op(m, t + 16, 4, 2));
}

void MainMenu::clear_unit_command(unsigned id) {
    command_87(id);
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto kind = m.u8(t + 1, 0x41cc12);
    if (!(m.u8(t + 16, 0x41cb8a) & 1)) return;
    if (m.u16(0x4b274c, 0x41cb98) == id && m.u8(0x4b2658, 0x41cba4) == 1)
        m.w8(0x4b2658, 0, 0x41cbaf);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x41cbb7) | 4, 0x41cbc5);
    take(unlink_selection(m, id));
    take(flag_op(m, t + 16, 1, 2));
    if (kind == 3) {
        const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x41cc4c);
        set_vehicle_action(m, t, c, m.u8(c + 24, 0x41cc64));
    } else if (kind == 2) {
        const auto state = m.u8(u + 21, 0x41cc2b);
        if (state != 2 && state != 3) take(set_unit_state(m, id, m.u8(u + 40, 0x41cc3d)));
    }
    unsigned selection = 0;
    if (m.u16(0x4b274c, 0x41cc72) > 0x800)
        for (auto n = m.u16(0x4b2640, 0x41cc8f); n; n = m.u16(0x5044e5 + 124 * n, 0x41ccb8))
            selection = selection ? 0x801 : n;
    m.w16(0x4b274c, selection, 0x41cc82);
}

// 0x41d4e4, AX actor, plain RET.
void MainMenu::resume_waypoints(unsigned id) {
    auto& m = memory;
    const auto t = thing(id);
    if (m.u32(0x4b66ec, 0x41d4ee) == 1 && (m.u8(t + 18, 0x41d503) & 16)) return;
    auto offset = m.u8(t + 85, 0x41d524);
    auto x = m.u8(t + 86 + offset, 0x41d52a);
    if (x == 0xfe) {
        offset = 0;
        m.w8(t + 85, offset, 0x41d53c);
        x = m.u8(t + 86, 0x41d54a);
    } else if (x == 0xff) {
        take(flag_op(m, t + 16, 0x20000, 2));
        take(stow_unit(m, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), id));
        return;
    }
    const auto y = m.u8(t + 87 + offset, 0x41d58e);
    offset += 2;
    m.w8(t + 85, offset, 0x41d5ac);
    if (m.u8(t + 86 + offset, 0x41d5b2) == 0xff)
        take(flag_op(m, t + 16, 0x20000, 2));
    // 0x41d5df temporarily selects only this actor for the map order.
    const auto head = m.u16(0x4b2640, 0x41d5df), next = m.u16(t + 69, 0x41d5ec);
    m.w16(t + 69, 0, 0x41d5f9);
    const auto px = std::uint16_t(24 * (x - m.u8(0x5440e5, 0x41d604)) + 12);
    const auto py = std::uint16_t(24 * (y - m.u8(0x5440e4, 0x41d61d)) + 12);
    m.w16(0x4b2640, id, 0x41d629);
    script_ground_order(id, x, y, px | (unsigned(py) << 16), std::nullopt);
    m.w16(t + 69, next, 0x41d652);
    m.w16(0x4b2640, head, 0x41d65d);
    take(flag_op(m, t + 16, 0x100000, 1));
}

void MainMenu::detach_pursuers(unsigned id) {
    auto& m = memory;
    auto storage = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    // 0x459f48, AX id. Detach pursuers before scanning the event queue.
    for (unsigned n = m.u16(0x4b26d0, 0x459f56); n; n = m.u16(thing(n) + 77, 0x45a1c1)) {
        const auto a = thing(n);
        const auto kind = m.u8(a + 1, 0x459f6f);
        if (kind == 3) {
            const auto c = 0x4e9800 + 40 * m.u16(a + 2, 0x45a126);
            if (m.u16(c + 2, 0x45a133) != id) continue;
            take(flag_op(m, a + 16, 16, 2));
            if (!m.u8(c + 21, 0x45a15d)) continue;
            m.w16(c + 2, 0, 0x45a168);
            m.w8(a + 37, 0, 0x45a171);
            set_vehicle_action(m, a, c, 0);
            stop_vehicle(n);
            if (m.u8(a + 18, 0x45a18c) & 4) {
                resume_waypoints(n);
                continue;
            }
            // 0x45a1a7 uses a 120-byte unit stride even for vehicles.
            take(flag_op(m, unit(m, a) + 35, 0x60000, 2));
            continue;
        }
        if (kind != 2) continue;
        const auto v = unit(m, a);
        if (m.u16(v + 2, 0x459f90) != id) continue;
        // 0x459fb0 -> 0x427280 (AX pursuer, DX state, plain RET).
        const auto state = m.u8(v + 21, 0x459f9d);
        cancel_unit_action(n, state);
        m.w16(v + 2, 0, 0x459fc8);
        take(flag_op(m, a + 16, 16, 2));
        // 0x459fed: dying pursuers lose the target but keep their animation.
        if (state == 2 || state == 3) {
            take(flag_op(m, a + 16, 64, 2));
            continue;
        }
        m.w8(a + 37, 0, 0x45a005);
        take(set_unit_state(m, n, 0));
        if (m.u8(v + 36, 0x45a01c) & 16) take(flag_op(m, v + 35, 0x400, 1));
        take(flag_op(m, v + 35, 0x1000, 2));
        take(stow_unit(m, storage, n));
        if (m.u8(0x544194 + 257 * (m.u8(a + 24, 0x45a07b) - 1), 0x45a07b) & 8) {
            m.w16(v + 84, 255, 0x45a095);
            m.w16(v + 86, 255, 0x45a09e);
            replace_route(m, heap, v, 0);
        }
        m.w8(a + 8, m.u8(0x4b3c49 + 32 * m.u8(a, 0x45a0b2), 0x45a0bb), 0x45a0c7);
        if (m.u8(a + 18, 0x45a0c1) & 4) resume_waypoints(n);
        else take(flag_op(m, v + 35, 0x60000, 2));
        take(flag_op(m, a + 16, 64, 2));
    }
    take(remove_unit_events(m, id));
}

// 0x426b6c, AX thing, plain RET. Remove the cell link before
// detaching pursuers, then splice the global thing list.
void MainMenu::remove_item(unsigned target) {
    auto& m = memory;
    const auto a = thing(target);
    remember_image(target);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    const unsigned side = m.u8(a + 1, 0x426b90) == 4 ? 2 : 1;
    for (unsigned dx = 0; dx < side; ++dx)
        for (unsigned dy = 0; dy < side; ++dy)
            take(unlink(m, maps, target, m.u8(a + 4, 0x426c14) + dx, m.u8(a + 6, 0x426c0e) + dy));
    detach_pursuers(target);
    const auto prev = m.u16(a + 75, 0x426c59), next = m.u16(a + 77, 0x426c91);
    if (m.u16(0x4b26d0, 0x426c2b) == target) m.w16(0x4b26d0, next, 0x426c43);
    if (prev) m.w16(thing(prev) + 77, next, 0x426c7a);
    if (next) m.w16(thing(next) + 75, prev, 0x426cb0);
    for (unsigned i = 0; i < 124; i += 4) m.w32(a + i, 0, 0x426cea);
}

// 0x45aa4c, AX source, DX target, BX signed HP change, CL armor flag.
bool MainMenu::apply_hit(unsigned id, unsigned target, int change, bool armor, HitStack* stack,
                         HitStack* response) {
    auto& m = memory;
    const auto t = thing(id), a = thing(target), u = unit(m, a);
    const auto player = m.u8(0x4b342c, 0x45aa9a), owner = m.u8(a + 24, 0x45aaa5);
    // 0x45aa90 skips both the reveal and the contact event for tiles.
    const auto kind = m.u8(t + 1, 0x45aa87);
    if (kind == 2 || kind == 3) {
        if (m.u8(t + 24, 0x45aaa0) == player || owner == player) {
            // 0x42a4dc takes the attacker's half-resolution cell in AX/DX.
            const auto p = m.u32(t + 4, 0x45aaaa);
            const unsigned x = low(p) / 2, y = high(p) / 2;
            const auto addr = 0x545190 + 12 * y + 4 * (x / 32);
            m.w32(addr, m.u32(addr, 0x42a514) & ~m.u32(0x4b3bac + 4 * (x & 31), 0x42a50d), 0x42a51f);
        }
        refresh_contact(id);
    } else if (kind == 7) {
        refresh_contact(target);
        if (m.u8(0x544194 + 257 * (owner - 1), 0x45ab0b) & 8)
            ai_first_order(target, m.u16(t + 25, 0x45ab1b), {}, ai_trace);
    }
    const auto state = m.u8(unit(m, t) + 21, 0x45ab46);
    if ((state == 2 || state == 3) && kind != 8) return false;
    const auto victim = m.u8(a + 1, 0x45ab60);
    if (!victim || victim > 8 || victim == 6 || victim == 7) return false;
    if (victim == 8) {
        if (m.u8(a, 0x45ab8f) > 1 || m.u8(u + 21, 0x45abbd)) return false;
        unit_sound(a, false, 0x800201e0);
        m.w16(u + 16, std::max(0, m.u16(u + 16, 0x45abe2) + change), 0x45abf5);
        if (m.u16(0x4b274c, 0x45abee) == target)
            m.w8(0x4b264c, m.u8(0x4b264c, 0x45abfe) | 4, 0x45abfe);
        if (m.u16(u + 16, 0x45ac05)) return false;
        begin_death(target, false);
        remove_unit(target);
        if (m.u8(t + 1, 0x45ac25) == 2) {
            const auto current = m.u8(unit(m, t) + 21, 0x45ac53);
            if (current != 2 && current != 3) {
                take(set_unit_state(m, id, 0));
                const auto actor = unit(m, t);
                take(flag_op(m, actor + 35, 0x1000, 2));
                m.w16(actor + 2, 0, 0x45acc4);
                m.w8(t + 37, 0, 0x45accc);
            }
        }
        return true;
    }
    // 0x45b329 and 0x45b841 share the local damage warning.
    const auto damage_alert = [&] {
        const auto p = m.u32(a + 4, 0x45b3e5);
        if (!m.u8(0x4b6d84, 0x45b329) &&
            !check_channels(0x80020092u + m.u8(0x4b342e, 0x45b338))) {
            const int left = m.u8(0x5440e5, 0x45b355), top = m.u8(0x5440e4, 0x45b379);
            if (low(p) < left || low(p) > left + 22 || high(p) < top || high(p) > top + 20) {
                const unsigned sound = 0x80020092u + m.u8(0x4b342e, 0x45b3cd);
                if (response) *response = HitStack{a, sound};  // 0x4111f8 saves ECX, ESI
                play_one_shot(sound);
            }
        }
        m.w16(0x5e0ad0, low(p), 0x45b3eb);
        m.w8(0x4b6d84, 5, 0x45b3f5);
        m.w16(0x5e0ad2, high(p), 0x45b3fb);
    };
    if (m.u8(a + 1, 0x45ab60) == 3) {
        const auto c = 0x4e9800 + 40 * m.u16(a + 2, 0x45b7c4);
        change_vehicle_hp(m, a, c, 0x4b4804 + 28 * m.u8(a, 0x43f995), change);
        if (!m.u8(c + 21, 0x45b7e9)) {
            m.w8(c + 21, 0, 0x45b7f1);
            destroy_vehicle(target);
            if (m.u8(a, 0x45b7fa) == 5) {
                set_vehicle_action(m, a, c, 2);
                m.w8(a + 8, 0, 0x45b818);
            }
            return true;
        }
        unit_sound(a, false, 0x800201e0);
        if (owner == player) damage_alert();
        return false;
    }
    if (m.u8(a + 1, 0x45ab60) == 1) {
        const auto sub = m.u8(a, 0x45b429);
        if (sub == 24 || sub == 26 || sub == 27) return false;
        const auto slot = 0x503f28 + 7 * m.u16(a + 2, 0x45b417);
        change_house_hp(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800),
                        a, slot, 0x4b5e4c + 24 * sub, change);
        take(flag_op(m, t + 16, 256, 1));
        if (!m.u16(slot + 2, 0x45b481)) {
            unit_sound(a, false, 0x800201e1);
            const auto attacker = m.u8(t + 24, 0x45b4ac);
            const unsigned value = m.u16(0x4b5e4d + 24 * sub, 0x45b4f3);
            const auto group = m.u8(0x4b5e4c + 24 * sub, 0x45b5f7);
            if (attacker >= 1 && attacker <= 8) {
                const auto score = 0x54412c + 257 * (attacker - 1);
                m.w16(score + 6, m.u16(score + 6, 0x45b4cd) + 1, 0x45b4cd);
                m.w32(score, std::min(5000u, m.u32(score, 0x45b504) + 7 * value), 0x45b55b);
            }
            if (owner >= 1 && owner <= 8) {
                const auto p = 257 * (owner - 1);
                m.w32(0x54412c + p, std::max(0, int(m.u32(0x54412c + p, 0x45b5a2) - 5 * value)), 0x45b5c3);
                m.w16(0x5441e3 + p, m.u16(0x5441e3 + p, 0x45b5d5) - 1, 0x45b5d5);
                const auto count = 0x544134 + p + group;
                m.w8(count, m.u8(count, 0x45b603) - 1, 0x45b603);
            }
            take(transfer_house(m, target, int(owner) - 1, -1));
            m.w8(a + 24, 0, 0x45b62d);
            detach_pursuers(target);
            m.w8(a + 28, 0, 0x45b648);
            if (group == 1) {
                // 0x456198, AX house, plain RET. Both upper bounds are inclusive.
                const auto row = 0x4b5e4c + 24 * m.u8(a, 0x4561ba);
                const auto x = m.u16(a + 4, 0x4561ac), y = m.u16(a + 6, 0x4561c1);
                const std::uint16_t right = x + m.u8(row + 8, 0x4561e2);
                const std::uint16_t bottom = y + m.u8(row + 7, 0x4561db);
                for (unsigned cy = y; cy <= bottom; ++cy) {
                    for (unsigned cx = x; cx <= right; ++cx) {
                        const auto n = take(thing_at(m, 2, cx, cy));
                        if (m.u8(thing(n) + 16, 0x456228) & 128) continue;
                        clear_unit_command(n);
                        if (m.u16(0x4b274c, 0x456236) == n) m.w16(0x4b274c, 0, 0x456241);
                        remove_unit(n);
                    }
                }
            }
            take(cancel_events(m, target, 10));
            take(flag_op(m, a + 20, 0x400, 2));
            take(add_event(m, target, 480, 10, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            return !m.u16(slot + 2, 0x45b69f);
        }
        unit_sound(a, false, 0x800201e0);
        if (owner == player) {
            const auto p = m.u32(a + 4, 0x45b78d);
            if (!m.u8(0x4b6d84, 0x45b6d0) &&
                !check_channels(0x80020092u + m.u8(0x4b342e, 0x45b6df))) {
                const int left = m.u8(0x5440e5, 0x45b6fc), top = m.u8(0x5440e4, 0x45b721);
                if (low(p) < left || low(p) > left + 22 || high(p) < top || high(p) > top + 20)
                    play_one_shot(0x80020092u + m.u8(0x4b342e, 0x45b775));
            }
            m.w16(0x5e0ad0, low(p), 0x45b793);
            m.w8(0x4b6d84, 5, 0x45b79d);
            m.w16(0x5e0ad2, high(p), 0x45b7a3);
        }
        return false;
    }
    if (victim == 4 || victim == 5) {
        const auto subtype = m.u8(a, 0x45acdc);
        if (victim == 5 && subtype != 1 && subtype != 2) return !m.u16(a + 25, 0x45addd);
        const int hp = m.u16(a + 25, 0x45acf3) + change;
        if (hp > 0) {
            m.w16(a + 25, hp, 0x45ad0b);
            unit_sound(a, false, 0x800201e0);
        } else {
            m.w16(a + 25, 0, 0x45ad39);
            unit_sound(a, false, 0x800201e3);
            take(set_unit_state(m, id, 0));
            const auto actor = unit(m, t);
            take(flag_op(m, actor + 35, 0x1000, 2));
            m.w16(actor + 2, 0, 0x45ada1);
            m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x45adb3), 0x45adc6), 0x45adcc);

            // 0x45aecc saves the bridge origin before removal clears the record.
            const auto origin = victim == 4 ? m.u32(a + 4, 0x45aecc) : 0;
            remove_item(target);
            if (victim == 4) {
                auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
                for (int dx = 0; dx < 2; ++dx) {
                    for (int dy = 0; dy < 2; ++dy) {
                        const auto x = low(origin) + dx, y = high(origin) + dy;
                        take(refresh_cell(m, maps, x, y));
                        for (auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2,
                                         FootprintMap::mover_minus3})
                            take(refresh_footprints(m, maps, map, x, y));
                    }
                }
            }
        }
        return !m.u16(a + 25, 0x45addd);
    }
    // 0x45af43 handles unit targets. Repeated hits on a dying unit
    // return its zero-HP test without restarting the death animation.
    if (m.u8(a + 1, 0x45ab60) == 2) {
        const auto target_state = m.u8(u + 21, 0x45af73);
        if (target_state == 2 || target_state == 3) return !m.u16(u + 16, 0x45b401);
    }
    m.w8(a + 28, 1, 0x45afb4);
    take(flag_op(m, t + 16, 0x100, 1));
    const auto flags = m.u8(a + 16, 0x45afe8);
    if (m.u16(0x544192 + 257 * (player - 1), 0x45afcb) == target)
        m.w8(0x4b264c, m.u8(0x4b264c, 0x45afd5) | 1, 0x45afd5);
    if (flags & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x45aff2) | 4, 0x45aff2);
    if (!(m.u8(t + 17, 0x45b007) & 4)) {
        if (armor) change += m.u8(u + 27, 0x45b01a);
        change = std::min(-1, change);
    }
    if (!(flags & 128) && owner >= 1 && owner <= 8) m.w16(u + 16, 0, 0x45b077);
    const unsigned old_hp = m.u16(u + 16, 0x45b086);
    const int hp = int(old_hp) + change;
    std::optional<unsigned> alert_ebx;
    const auto sub = m.u8(a, 0x45b0b7);
    if (hp <= 0) {
        const auto attacker = m.u8(t + 24, 0x45b1da);
        const unsigned value = m.u16(0x4b3c39 + 32 * sub, 0x45b21c);
        if (attacker != owner) {
            if (attacker >= 1 && attacker <= 8) {
                const auto score = 0x54412c + 257 * (attacker - 1);
                m.w16(score + 4, m.u16(score + 4, 0x45b200) + 1, 0x45b200);
                if (stack) stack->at_4 = value;  // 0x45b228
                m.w32(score, std::min(5000u, m.u32(score, 0x45b235) + 7 * value), 0x45b256);
                if (attacker == player) m.w8(0x4b264c, m.u8(0x4b264c, 0x45b268) | 1, 0x45b268);
            }
            if (owner >= 1 && owner <= 8) {
                const auto score = 0x54412c + 257 * (owner - 1);
                if (stack) stack->at_0 = value;  // 0x45b29d
                m.w32(score, std::max(0, int(m.u32(score, 0x45b2a6) - 5 * value)), 0x45b2c5);
                if (attacker == player) m.w8(0x4b264c, m.u8(0x4b264c, 0x45b2d7) | 1, 0x45b2d7);
            }
        }
        m.w16(u + 16, 0, 0x45b2e8);
        begin_death(target, true);
        if (attacker == player) {
            m.w16(0x5e0ad4, m.u16(t + 4, 0x45b2fe), 0x45b304);
            const auto y = m.u16(t + 6, 0x45b30a);
            m.w8(0x4b6d85, 50, 0x45b30e);
            m.w16(0x5e0ad6, y, 0x45b314);
        }
    } else {
        m.w16(u + 16, hp, 0x45b0a3);
        if (static_cast<int>(take(race_of(m, target))) >= 0) {
            const auto type = m.u8(0x4b3c38 + 32 * sub, 0x45b0c6);
            const unsigned variant = type == 1 ? 0 : type == 2 || type == 3 ? 2 : 1;
            const auto sound = 0x8002019du + variant + 3 * take(race_of(m, target));
            if (unit_trace) {
                unit_trace->pursuit[14] = a;
                unit_trace->pursuit[16] = sound;
            }
            // 0x45b10a -> 0x47c264 saves ECX and ESI. The word store
            // at 0x45aa58 leaves the high half of the 0x429a28 return
            // address intact in the dword added to HP at 0x45b09f.
            if (response) {
                const auto return_pc = kind == 3 ? 0x45ba7fu : 0x45b9ceu;
                response->at_4 = a;
                response->at_0 = (return_pc & 0xffff0000u) + std::uint16_t(change) + old_hp;
            }
            alert_ebx = unit_sound(a, false, sound).ebx;
        }
        // 0x45b114 and 0x45b177 reveal a hidden survivor just once.
        if ((sub == 7 || sub == 10) && (m.u8(u + 37, sub == 7 ? 0x45b134 : 0x45b197) & 1)) {
            alert_ebx = reveal_hidden_unit(target, response);
        }
    }
    if (owner != player) return hp <= 0;
    // 0x45b31a replaces BH with the player. 0x410f88 saves EBX and ECX.
    if (response && !m.u8(0x4b6d84, 0x45b329)) {
        response->at_0 = a;
        response->at_4.reset();
        if (alert_ebx) response->at_4 = (*alert_ebx & ~0xff00u) | (unsigned(player) << 8);
    }
    damage_alert();
    return hp <= 0;
}

// 0x45c3cc, AX actor, DX target, BX distance, plain RET.
void MainMenu::resolve_pursuit(unsigned id, unsigned target, bool distant, HitStack prior) {
    auto& m = memory;
    const auto t = thing(id), a = thing(target);
    const auto player = m.u8(0x4b342c, 0x45c40a);
    const bool network = m.u32(0x4b66ec, 0x45c3e3) == 1;
    const unsigned level = m.u8(0x4b76b6, 0x45c424);
    const auto table = m.u8(t + 24, 0x45c403) == player ? 0x4b6d9c : 0x4b6d90;
    int chance = network ? 70 : high(m.u32(table + 2 * level, 0x45c429));
    take(flag_op(m, t + 16, 16, 1));
    if (m.u8(a + 16, 0x45c465) & 2) chance -= 10;
    if (m.u8(t + 27, 0x45c47e) == 6) chance += 30;
    const auto p = m.u32(t + 4, 0x45c4b3), q = m.u32(a + 4, 0x45c4ad);
    if (std::abs(low(p) - low(q)) > 4 || std::abs(high(p) - high(q)) > 4) chance -= 10;
    if (!distant) chance += 10;
    const auto owner = m.u8(a + 24, 0x45c512);
    const bool trait = owner >= 1 && owner <= 8 && (m.u8(0x544194 + 257 * (owner - 1), 0x45c531) & 2);
    if (trait) chance -= 10;
    const auto victim_kind = m.u8(a + 1, 0x45c55c);
    int armor = 0;
    if (victim_kind == 1) chance += 10;  // 0x45c634
    else if (victim_kind == 3) {
        if (take(open_ground(m, low(q), high(q)))) chance -= 10;  // 0x45c627
    } else if (victim_kind == 2) {
        const auto u = unit(m, a);
        if (m.u8(u + 30, 0x45c599)) chance -= 10;
        if (take(open_ground(m, low(q), high(q)))) chance -= 10;
        armor = m.u8(u + 27, 0x45c5f1);
    }
    const auto type = 0x4b3c38 + 32 * m.u8(t, 0x45c675);
    chance += distant ? -int(m.u8(type + 12, 0x45c684)) : int(m.u8(type + 11, 0x45c65a));
    refresh_contact(id, &prior, id);
    refresh_contact(target, &prior, id);
    const int roll = rng.next();
    if (unit_trace) {
        unit_trace->hit_rolls.push_back({id, unsigned(chance), unsigned(roll)});
        unit_trace->pursuit[7] = chance;
        unit_trace->pursuit[8] = roll;
    }
    if (roll % 100 <= chance) {
        const int raw = pursuit_roll(m, rng, t, distant, trait ? 2 : 0);
        int value = -low(raw);
        // 0x45c6eb..0x45c703 tests actor and target kinds independently.
        if (m.u8(t + 1, 0x45c6e3) == 2 && m.u8(a + 1, 0x45c6fb) != 2) {
            const auto group = m.u8(type, 0x45c710);
            const auto subtype = m.u8(t, 0x45c720);
            if (group == 2) value *= 2;
            else if (group == 3 || subtype == 57 || subtype == 32)
                value *= subtype == 57 ? 8 : 4;
        }
        value -= armor;
        if (m.u8(t + 17, 0x45c75d) & 4) value = 0;
        if (!network) {
            const auto base = owner == player ? 0x4b6daa : 0x4b6db6;
            const int scale = low(m.u16(base + 2 * level, 0x45c798));
            const int offset = (std::abs(scale) * value + 50) / 100;
            value += scale < 0 ? -offset : offset;
        }
        const int change = low(-value);
        if (unit_trace) {
            unit_trace->pursuit[9] = raw;
            unit_trace->pursuit[10] = id;
            unit_trace->pursuit[11] = target;
            unit_trace->pursuit[12] = change;
        }
        prior = {};
        if (apply_hit(id, target, change, false, nullptr, &prior)) {
            if (id != target && m.u8(t + 1, 0x45c848) == 3) {
                const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x45c999);
                m.w8(t + 37, 0, 0x45c98c);
                set_vehicle_action(m, t, c, 0);
                m.w16(c + 2, 0, 0x45c9ab);
                return;
            }
            if (id != target && m.u8(t + 1, 0x45c848) == 2) {
                const auto u = unit(m, t);
                m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x45c867), 0x45c870), 0x45c878);
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                m.w16(u + 2, 0, 0x45c8c1);
                m.w8(t + 37, 0, 0x45c8cb);
                if (m.u8(t, 0x45c8d1) == 4) {
                    const unsigned limit = m.u16(0x4b3cb9, 0x45c8f0);
                    if (!limit) throw Unmapped{0x45c909};
                    const unsigned hp = m.u16(u + 16, 0x45c8f7);
                    // 0x45c916 takes equality to a fresh roll with no second cap.
                    const auto healed = hp + rng.next() % limit > limit ? limit : hp + rng.next() % limit;
                    m.w16(u + 16, healed, 0x45c970);
                    if (m.u8(t + 16, 0x45c96a) & 1)
                        m.w8(0x4b264c, m.u8(0x4b264c, 0x45c97d) | 4, 0x45c97d);
                }
            }
            m.w8(t + 37, 0, 0x45caac);
            return;
        }
    }
    const auto kind = m.u8(a + 1, 0x45c9cc);
    if (kind < 1 || kind > 3) return;
    if (kind == 2 && m.u8(a, 0x45c9f2) == 1) {
        // 0x45c9ff replaces only exact-ID kind 7 events, even on a miss.
        take(cancel_events(m, target, 7));
        const auto u = unit(m, a);
        take(flag_op(m, u + 35, 0x20000, 1));
        take(flag_op(m, a + 20, 2, 1));
        take(add_event(m, target, 80, 7, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        m.w16(u + 2, id, 0x45ca71);
        take(set_unit_state(m, target, 0));
        return;
    }
    // 0x45c314 with EBX zero requests a group response.
    respond(*this, heap, target, id, false, unit_trace, prior);
}

// 0x47c368, AX actor, plain RET. Race 1 has a separate sound
// outside state 1. Subtypes 12..51 use six entries per race.
void MainMenu::pursuit_sound(unsigned id) {
    const auto& m = memory;
    const auto t = thing(id);
    const auto state = m.u8(unit(m, t) + 21, 0x47c394);
    if (state >= 11 && state <= 16 && !(m.u8(t + 16, 0x47c3a4) & 1)) return;
    if (take(race_of(m, id)) == 1 && state != 1) return (void)unit_sound(t, false, 0x800201e5);
    const auto sub = m.u8(t, 0x47c40d);
    if (sub < 12) return (void)unit_sound(t, false, 0x80020071u + sub);
    if (sub >= 52) return (void)unit_sound(t, false, 0x8002000fu + sub);
    const auto type = m.u8(0x4b3c38 + 32 * sub, 0x47c437);
    const auto slot = m.u8(0x4b6d86 + type, 0x47c440);
    unit_sound(t, false, 0x80020000u + 6 * take(race_of(m, id)) + slot);
}

// 0x428e81 calls 0x45d39c with BX zero.
bool pursuit_eligible(const Memory& m, unsigned actor, unsigned target) {
    return eligible(m, actor, target, false);
}

// 0x48d682, commands 1 and 0x72 in the vehicle dispatcher.
void MainMenu::vehicle_attack_order(unsigned id, unsigned action, unsigned target, std::uint16_t cell) {
    auto& m = memory;
    const auto t = thing(id);
    const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x48d1c1);
    // The second eligibility test omits the search visibility filter.
    if (target && !eligible(m, t, thing(target), false)) action = target = 0;
    const bool route = take(target_needs_route(m, id, target));
    if (m.u8(c + 20, 0x48d6d8) == action) {
        if (m.u16(c + 2, 0x48d6ea) == target) {
            m.w16(t + 25, cell, 0x48d6f3);
            return;
        }
    } else if (!(m.u8(t + 20, 0x48d6ff) & 2)) {
        m.w8(t + 37, 0, 0x48d705);
        m.w8(t + 8, 0, 0x48d709);
    }
    vehicle_move_order(id, action, target, cell, route);
}

// 0x443b78, AX vehicle, EDX source, EBX goal, ECX callback, RET.
Passage MainMenu::request_vehicle_route(unsigned id, unsigned from, unsigned to, unsigned callback) {
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    return unit_route(memory, heap, id, from, to, callback, maps);
}

// 0x48d730, common movement tail of 0x48a684 for kind 3.
// 0x43c278 takes AX actor, DX action and returns with plain RET.
void MainMenu::vehicle_move_order(unsigned id, unsigned action, unsigned target, std::uint16_t cell, bool route) {
    auto& m = memory;
    const auto t = thing(id);
    const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x48d74b);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    set_vehicle_action(m, t, c, action);
    m.w16(c + 2, target, 0x48d75f);
    m.w16(t + 25, cell, 0x48d76d);
    const auto from = take(thing_position(m, id));
    if (!route) return;
    const unsigned to = cell % 192 | ((cell / 192) << 16);
    m.w32(c + 28, to, 0x48d794);
    if (take(request_vehicle_route(id, from, to, 0x43c6a4))) take(settle(m, maps, id));
}

bool MainMenu::reroute_vehicle(unsigned id, unsigned c, unsigned start, unsigned goal) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    m.w16(c + 28, low(goal), 0x4335ee);
    m.w16(c + 30, high(goal), 0x4335f6);
    const auto p = m.u32(thing(id) + 4, 0x4335fa);
    release_endpoint(m, maps, low(p), high(p));
    return take(request_vehicle_route(id, start, goal, 0x43c6a4));
}

// 0x433184, AX mover and DX target, plain RET. Dispatch by mover
// kind here even when the caller read its state from the unit table.
void MainMenu::follow_route(unsigned id, unsigned target) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto t = thing(id);
    const auto from = take(thing_position(m, id)), to = take(thing_position(m, target));
    const auto kind = m.u8(t + 1, 0x4331bd);
    if (kind == 3) {
        const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x433539);
        const auto type = 0x4b4804 + 28 * m.u8(t, 0x433577);
        const auto flags = m.u8(t + 16, 0x43355f);
        // 0x43df0b -> 0x433184, AX id, DX target. Unlike units,
        // vehicles compare both saved coordinates without checking links.
        bool beyond_limit = false;
        if (flags & 16) {
            const int dx = low(from) - low(to), dy = high(from) - high(to);
            beyond_limit = integer_root(dx * dx + dy * dy) > m.u8(type + 26, 0x433577) + 7u;
            // 0x433593 calls the unit route callback, AX id, EDX null.
            if (beyond_limit) replace_route(m, heap, unit(m, t), 0);
        }
        const auto connected = take(cells_connected(m, low(to), high(to), low(from), high(from)));
        if (beyond_limit || !connected) {
            // 0x4336f4 uses a 120-byte unit stride, leaving C+2 intact.
            m.w16(unit(m, t) + 2, 0, 0x4336f4);
            take(flag_op(m, t + 16, 16, 2));
            if (m.u8(c + 21, 0x43370d)) {
                set_vehicle_action(m, t, c, 0);
                m.w8(t + 37, 0, 0x43371e);
                stop_vehicle(id);
            }
        } else if (m.u32(c + 28, 0x4335cf) != to && reroute_vehicle(id, c, from, to)) {
            if (!m.u32(c + 4, 0x43363b)) {
                take(flag_op(m, t + 16, 0x80000, 1));
                m.w16(c + 2, 0, 0x43367c);
                stop_vehicle(id);
                set_vehicle_action(m, t, c, 0);
                m.w8(t + 37, 0, 0x433694);
            } else if (!(m.u8(t + 16, 0x4336a1) & 2)) {
                take(settle(m, maps, id));
                take(flag_op(m, t + 16, 64, 2));
            }
        }
        return;
    }
    if (kind != 2) return;
    const auto u = unit(m, t);
    if (m.u8(u + 37, 0x433205) & 32) return;
    bool pursue = true;
    if (m.u8(t + 16, 0x433213) & 16) {
        // 0x472180, packed positions in EAX and EDX, plain RET.
        const unsigned dx = low(from) - low(to), dy = high(from) - high(to);
        const auto radius = m.u8(0x4b3c45 + 32 * m.u8(t, 0x43321b), 0x433220);
        if (integer_root(dx * dx + dy * dy) > radius + 7u) {
            replace_route(m, heap, u, 0);
            take(set_unit_state(m, id, 0));
            m.w16(u + 2, 0, 0x43326d);
            pursue = false;
        }
    }
    // 0x433290 still runs after the out-of-range path clears EBP.
    if (!take(cells_connected(m, low(to), high(to), low(from), high(from))) ||
        !pursue || (m.u8(u + 36, 0x4332c0) & 2)) {
        m.w16(u + 2, 0, 0x433449);
        take(flag_op(m, t + 16, 16, 2));
        const auto state = m.u8(u + 21, 0x433471);
        if (state != 2 && state != 3) {
            take(set_unit_state(m, id, 0));
            m.w8(t + 37, 0, 0x433492);
            if (m.u8(u + 36, 0x4334a9) & 16) take(flag_op(m, u + 35, 0x400, 1));
            take(flag_op(m, u + 35, 0x1000, 2));
            take(stow_unit(m, maps, id));
            m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x43350d), 0x433512), 0x433518);
        }
        take(flag_op(m, t + 16, 64, 2));
        return;
    }
    if (m.u32(u + 0x54, 0x4332e1) == to && m.u32(u + 4, 0x4332f9) && m.u32(u + 8, 0x4332ff)) return;
    m.w16(u + 0x54, low(to), 0x433310);
    m.w16(u + 0x56, high(to), 0x433318);
    if (ai_trace) ai_trace->follow = {id, from, to, 0x42da38};
    if (!take(unit_route(m, heap, id, from, to, 0x42da38, maps))) return;
    if (!m.u32(u + 4, 0x43335e)) {
        // 0x43336b: a successful route with no waypoint ends pursuit.
        take(flag_op(m, t + 16, 0x80000, 1));
        m.w16(u + 2, 0, 0x43338e);
        take(stow_unit(m, maps, id));
        take(set_unit_state(m, id, 0));
        m.w8(t + 37, 0, 0x4333a6);
        if (m.u8(u + 36, 0x4333bd) & 16) take(flag_op(m, u + 35, 0x400, 1));
        return;
    }
    if (!(m.u8(t + 16, 0x4333e6) & 2) && !(m.u8(t + 20, 0x4333f3) & 2)) {
        take(start_unit_move(m, maps, id));
        take(flag_op(m, t + 16, 64, 2));
    }
}

// 0x43457c, EAX thing pointer and DX id, plain RET.
void MainMenu::follow_target(unsigned t, unsigned id) {
    auto& m = memory;
    const auto u = unit(m, t);
    const auto state = m.u8(u + 21, 0x4345ad);
    if (state == 2 || state == 3 || (m.u8(u + 37, 0x4345c5) & 32)) return;
    // 0x4345dd saves the current opponent before updating idle group members.
    const auto opponent = m.u16(u + 2, 0x4345dd);
    for (auto node = m.u32(t + 49, 0x4345d2); node; node = m.u32(node + 4, 0x43465c)) {
        const auto member = m.u16(node, 0x4345f0);
        const auto a = thing(member), other = unit(m, a);
        if (m.u8(other + 21, 0x434607) || (m.u8(a + 18, 0x434610) & 8) ||
            (m.u8(other + 37, 0x434619) & 32)) continue;
        take(set_unit_state(m, member, 1));
        take(flag_op(m, a + 16, 16, 2));
        m.w16(other + 2, opponent, 0x434655);
    }
    const auto sub = m.u8(t, 0x434663), flags = m.u8(t + 16, 0x4346b8);
    const auto counter = m.u8(t + 37, 0x434669);
    if (counter && counter < 8 && !(flags & 4)) m.w8(t + 37, counter + 1, 0x434685);
    const unsigned limit = sub == 4 ? 11 : sub == 5 ? 1 : 3;
    if (!(flags & 2)) {
        if (m.u8(t + 8, 0x4346c7) < limit && !(flags & 64)) {
            if (sub == 4) take(flag_op(m, t + 16, 32, 2));
            take(advance_unit_frame(m, t));
        } else {
            if (m.u8(t + 17, 0x43470e) & 1) take(flag_op(m, t + 16, 256, 2));
            take(flag_op(m, t + 16, 64, 1));
            m.w8(t + 8, m.u8(0x4b3c49 + 32 * sub, 0x434758), 0x43475b);
        }
    }
    const auto effect = m.u8(t + 27, 0x434761);
    auto radius = m.u8(0x4b3c45 + 32 * sub, 0x434764);
    if (effect == 6 && radius > 1) radius += 4;
    if (m.u8(t + 17, 0x434772) & 128) radius = 1;
    const auto p = m.u32(t + 4, 0x43477a);
    const auto target = m.u16(u + 2, 0x434807);
    const auto a = thing(target);
    if (!target || (m.u8(a + 16, 0x434821) & 32) || !eligible(m, t, a, false)) {
        m.w16(u + 2, 0, 0x434865);
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        return;
    }
    const auto q = take(thing_position(m, target));
    const bool distant = outside_reach(m, t, target);
    if (!(flags & 2) && (m.u8(t + 20, 0x4348cb) & 66) == 2 && m.u8(t + 8, 0x4348db) == 3)
        pursuit_sound(id);
    if (sub == 11 && !distant && !(m.u8(u + 37, 0x43491d) & 16)) {
        // 0x43494f preserves DL across the stow. Use the original
        // direction table and test the resulting signed words.
        const auto dir = (direction_to(p, m.u32(a + 4, 0x43493d)) + 5) & 7;
        auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
        take(stow_unit(m, maps, id));
        const auto step = m.u32(0x4b3ac4 + 4 * dir, 0x434964);
        const auto from = m.u32(t + 4, 0x4349a4);
        const int x = low(low(from) + 3 * low(step)), y = low(high(from) + 3 * high(step));
        if (x >= 0 && x < 192 && y >= 0 && y < 192) {
            const unsigned to = x | (y << 16);
            if (ai_trace) ai_trace->routes.push_back({id, from, to, 0x42da38});
            if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
            take(flag_op(m, t + 16, 64, 2));
        }
        take(flag_op(m, u + 35, 0x100000, 1));
        take(flag_op(m, t + 20, 0x200, 2));
        take(add_event(m, id, 160, 9, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        return;
    }
    if (sub == 69 && !distant) return;  // 0x434a54 -> 0x434f5a
    if (effect == 1) {
        take(flag_op(m, t + 20, 0x400000, 2));
        remove_spell(id);
    }
    const auto kind = m.u8(a + 1, 0x434aa7);
    const auto stop = [&] {
        take(stow_unit(m, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), id));
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        m.w16(u + 2, 0, 0x434f52);
    };
    const auto finish = [&] {
        if ((m.u8(t + 16, 0x434ee7) & 2) && !m.u32(u + 4, 0x434efd)) stop();
    };
    // Jump table 0x434558. A cleared slot cancels pursuit. Kinds 6, 7
    // and values above 8 go directly to the moving-unit check.
    if (!kind) return stop();
    if (kind == 6 || kind == 7 || kind > 8) return finish();
    const bool item = kind == 4 || kind == 5;
    const bool wide = kind == 3 || kind == 4;
    bool acquired = false;
    // 0x433fec and 0x434238 roll before checking range. 0x433730
    // and 0x433bd0 roll after the sight test. All four receive AX id, DX target,
    // EBX/ECX corners, stack distance flag and frame limit (RET 8).
    const auto early_delay = kind == 1 || item ? pursuit_delay(m, rng, t, distant) : 0;
    if (kind == 1) {
        const auto type = 0x4b5e4c + 24 * m.u8(a, 0x44c18e);
        if (!house_in_range(m, target, std::max(0, low(p) - radius), std::max(0, high(p) - radius),
                            std::min(192, low(p) + radius), std::min(192, high(p) + radius))) {
            follow_route(id, target);
        } else if (unit_sight(m, heap, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id, target)) {
            const auto origin = take(thing_position(m, target));
            const auto actor = take(thing_position(m, id));
            m.w8(u + 20, direction_to(actor, origin), 0x434084);
            auto contact = origin;
            const bool far = house_contact(m, actor, contact, type);
            const bool moving = flags & 2;
            if (!moving && (m.u8(t + 20, 0x434126) & 2)) {
                const auto count = m.u8(t + 37, 0x434131);
                if (count == 4 || (!count && m.u8(t + 8, 0x43414a) == limit)) resolve_pursuit(id, target, far);
                return;
            }
            if (moving) {
                take(stow_unit(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id));
                replace_route(m, heap, u, 0);
                m.w8(t + 8, 0, 0x4340d2);
            }
            // Both 0x4340df and 0x434190 replace event 1.
            take(cancel_events(m, id, 1));
            take(flag_op(m, t + 20, 2, 1));
            take(add_event(m, id, early_delay, 1, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            if (far) pursuit_offsets(m, t, a);  // 0x43410f and 0x4341bf
            else m.w8(t + 37, 0, moving ? 0x43411b : 0x4341c8);
            if (!moving) {
                if (unit_trace) unit_trace->house_restart = {id, unsigned(early_delay), 1};
                m.w8(t + 8, 0, 0x4341de);
                m.w8(t + 37, far, 0x4341f5);
                take(flag_op(m, t + 16, 64, 2));
            }
        }
    } else if (low(q) + wide >= std::max(0, low(p) - radius) && low(q) <= std::min(192, low(p) + radius) &&
        high(q) + wide >= std::max(0, high(p) - radius) && high(q) <= std::min(192, high(p) + radius)) {
        // Vehicles (0x43ccf4) and kind 4 (0x43427e..0x434374)
        // overlap the bounds if either tile of each axis is in range.
        // 0x45ced0 passes the stored positions, then returns 1 at 0x45d38e.
        HitStack prior;
        if (unit_sight(m, heap, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id, target, &prior)) {
            acquired = true;
            const auto delay = item ? early_delay : pursuit_delay(m, rng, t, distant);
            m.w8(u + 20, direction_to(p, q), 0x43382b);
            // 0x433cba and 0x4343e9 test motion before event 1.
            const bool approaching_vehicle = kind == 3 && (flags & 2);
            const bool approaching_item = item && (flags & 2);
            if (!approaching_vehicle && !approaching_item && (m.u8(t + 20, 0x433843) & 2)) {
                const auto phase = m.u8(t + 37, 0x4339bf);
                if (phase == 4 || (!phase && m.u8(t + 8, 0x4339d8) == limit)) {
                    if (unit_trace) {
                        unit_trace->pursuit[4] = id;
                        unit_trace->pursuit[5] = target;
                        unit_trace->pursuit[6] = distant;
                    }
                    resolve_pursuit(id, target, distant, prior);
                    const auto current = m.u8(u + 21, 0x434d35);
                    if (current == 2 || current == 3) return;
                }
                return finish();
            }
            if (flags & 2) {
                take(stow_unit(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id));
                replace_route(m, heap, u, 0);
                m.w8(t + 8, 0, 0x43386b);
                // 0x434406 goes directly to event replacement for items.
                if (!approaching_item && kind != 8) {
                    const auto threshold = approaching_vehicle
                        ? m.u8(0x4b4804 + 28 * m.u8(a, 0x433c54) + 23, 0x433ceb)
                        : m.u8(0x4b3c42 + 32 * m.u8(a, 0x4337d2), 0x433875);
                    if (threshold > m.u8(0x4b3c42 + 32 * sub, 0x433878)) m.w8(t + 8, limit, 0x433885);
                }
            }
            // 0x4338b0 and 0x433a36 both replace the kind-one timer.
            take(cancel_events(m, id, 1));
            take(flag_op(m, t + 20, 2, 1));
            take(add_event(m, id, delay, 1, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            if (distant) pursuit_offsets(m, t, a);
            else m.w8(t + 37, 0, 0x433912);
            if (!(flags & 2)) {
                m.w8(t + 8, 0, 0x433a9d);
                m.w8(t + 37, distant, 0x433aa9);
                take(flag_op(m, t + 16, 64, 2));
            } else if (!distant && approaching_vehicle) {
                const auto car = 0x4e9800 + 40 * m.u16(a + 2, 0x433d7e);
                if (m.u16(car + 2, 0x433d8e) == id || m.u8(a + 37, 0x433d98)) {
                    take(cancel_events(m, target, 1));
                    take(flag_op(m, a + 20, 2, 2));
                    if (m.u8(a + 37, 0x433dd8)) {
                        m.w16(car + 2, id, 0x433df7);
                        m.w8(a + 37, 0, 0x433e01);
                    }
                }
            } else if (!distant && kind == 2) {
                const auto other = m.u8(a, 0x433932);
                if (other != 1 && other != 11 && m.u8(a + 37, 0x43394a)) {
                    take(cancel_events(m, target, 1));
                    take(flag_op(m, a + 20, 2, 2));
                    if (m.u8(a + 37, 0x433977)) {
                        m.w8(a + 37, 0, 0x433996);
                        m.w16(unit(m, a) + 2, id, 0x43399c);
                    }
                }
            }
        }
    } else if (!item) {
        follow_route(id, target);
    }
    // 0x433759 / 0x433bfe initialize the flag to one. A successful
    // sight test clears it at 0x433819 / 0x433c9f.
    if (!acquired && (kind == 2 || kind == 3) && sub == 4) {
        const auto current = m.u8(u + 21, 0x433b14);
        if (current != 2 && current != 3 && !(m.u8(t + 16, 0x433b39) & 32)) {
            take(flag_op(m, t + 16, 32, 1));
            stop();
            if (m.u8(t + 16, 0x433bad) & 1) clear_unit_command(id);
        }
    }
    finish();
}

// 0x431b70: choose the base, then 0x43afa0 (AX worker, DX house, RET).
void return_load(Memory& m, Heap& heap, std::span<std::uint8_t> maps, MainMenu::AiTrace* trace,
                 unsigned id, unsigned from, bool cliff) {
    const auto t = thing(id);
    const auto [house, center] = nearest_base(m, m.u8(t + 24, 0x431b82), from);
    take(cancel_events(m, id, cliff ? 3 : 2));
    if (!house) {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, unit(m, t) + 35, 0x1000, 2));
        return;
    }
    take(flag_op(m, t + 20, cliff ? 8 : 4, 2));
    route_to_base(m, heap, maps, trace, id, from, house, center);
}

// 0x472301 and 0x437d29 both discard the first draw before choosing
// a direction three cells away from the exit.
void route_from_exit(Memory& m, Heap& heap, WatcomRand& rng, std::span<std::uint8_t> maps,
                     MainMenu::AiTrace* trace, unsigned id, unsigned target) {
    const auto t = thing(id), u = unit(m, t);
    rng.next();
    const auto start = rng.next() % 8;
    const auto from = m.u32(t + 4, 0x47247b);
    const auto h = thing(target);
    const auto entrance = m.u8(h + 1, 0x437d8e) == 1 ? house_entrance(m, target) : m.u32(h + 4, 0x437d93);
    for (unsigned i = 0; i < 8; ++i) {
        const auto dir = (direction_to(from, entrance) + 4 + i + start) & 7;
        take(stow_unit(m, maps, id));
        const auto d = m.u32(0x4b3ac4 + 4 * dir, 0x4723a4);
        const int tx = low(from) + 3 * low(d), ty = high(from) + 3 * high(d);
        if (tx < 0 || tx >= 192 || ty < 0 || ty >= 192 || (tx == low(from) && ty == high(from))) continue;
        if (house_type(m, tx, ty) || !take(cells_connected(m, tx, ty, low(from), high(from)))) continue;
        const unsigned goal = tx | (ty << 16);
        m.w16(u + 84, tx, 0x47244e);
        m.w16(u + 86, ty, 0x472472);
        if (trace) trace->routes.push_back({id, from, goal, 0x42da38});
        if (take(unit_route(m, heap, id, from, goal))) {
            take(start_unit_move(m, maps, id));
            take(flag_op(m, t + 16, 64, 2));
        }
        break;
    }
}

// 0x474cb4, EAX player and EDX task, plain RET.
void MainMenu::ai_build_task(unsigned player, unsigned task) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    ai.build_task(player, task);
}

bool MainMenu::ai_training_available(unsigned player, unsigned mask) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    return ai.training_available(player, mask);
}

void MainMenu::leave_house(unsigned id) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    ai.leave_house(id);
}

namespace {
// 0x4569fc, AX member, DX buyer (one-based), BX local inn, EAX success, RET.
// The zero-price path at 0x456c60 succeeds without calling 0x421844.
bool pay_recruit(Memory& m, unsigned sub, unsigned player, bool inn) {
    const auto p = 257 * (player - 1);
    const auto count = [&] { return low(m.u16(0x544190 + p, 0x456adc)); };
    unsigned price = 0;
    switch (sub) {
    case 52: case 66: price = 1000; break;
    case 53: price = 1500; break;
    case 54: price = 2000; break;
    case 55: price = 900; break;
    case 56: return !inn || count() < 20;
    case 57: price = 1200; break;
    case 58: price = 600; break;
    case 59: return !inn || count() < 10;
    case 61: return !inn || (count() <= 5 && low(m.u16(0x54418e + p, 0x456ae6)) >= 25);
    case 62: price = 1750; break;
    case 63: price = 1500; break;
    default: return true;
    }
    if (m.u32(0x544124 + p, 0x456a40) < price) return false;
    if (inn) {
        if (sub == 53 && low(m.u16(0x544130 + p, 0x456a87)) < 10) return false;
        if (sub == 55 && count() < 30) return false;
        if (sub == 58) {
            const auto race = take(race_of(m, m.u16(0x544192 + p, 0x456c09)));
            if (m.u8(0x544151 + p + 10 * race, 0x456c1c) > 2) return false;
        }
        if (sub == 62 && (m.u32(0x544128 + p, 0x456b1b) < 5000 || !m.u8(0x544139 + p, 0x456b27)))
            return false;
    }
    return take(pay_cost(m, price, 0, player, {}));
}

// 0x456c94, AX member, DX zero-based player, plain RET.
void record_recruit(Memory& m, unsigned t, unsigned player) {
    const auto sub = m.u8(t, 0x456ca9);
    for (unsigned row = 0x4b6594; row < 0x4b6594 + 140; row += 10) {
        if (m.u16(row, 0x456cb7) != sub) continue;
        m.w8(row + 7, 1, 0x456cc6);
        m.w8(row + 8, player, 0x456cd5);
        const auto level = 0x4b2774 + 44 * m.u8(0x544122, 0x456ccf) + 4 * m.u32(0x4b66e8, 0x456cf0);
        m.w8(row + 9, m.u8(level, 0x456cf6) - 1, 0x456cff);
        break;
    }
    const auto balance = 0x54412c + 257 * player;
    unsigned value;
    switch (sub) {
    case 53:
        value = m.u32(balance, 0x456d4c) - 1500;
        if (value & 0x80000000u) value = 0;
        break;
    case 54: m.w8(unit(m, t) + 39, 1, 0x456d92); return;
    case 56: value = std::min(5000u, m.u32(balance, 0x456e3a) + 2000); break;
    case 57: value = 5000; break;
    case 61: value = std::min(5000u, m.u32(balance, 0x456dac) + 750); break;
    case 63: value = std::min(5000u, m.u32(balance, 0x456df4) + 1000); break;
    default: return;
    }
    const auto dirty = [&] { m.w8(0x4b264c, m.u8(0x4b264c, 0x456d75) | 1, 0x456d75); };
    if (sub == 56) dirty();
    m.w32(balance, value, 0x456d6e);
    if (sub != 56) dirty();
}
}  // namespace

// 0x44f556 -> 0x48a684, EAX mode, DX id, BX 94, CX buyer, stacked zero, RET 4.
void MainMenu::hire_command(unsigned id, unsigned player) {
    auto& m = memory;
    if (m.u32(0x4ba4b4, 0x44f551) != 1) throw Unmapped{0x48a684};
    const auto t = thing(id);
    if (m.u8(t + 1, 0x48a7b1) != 2) throw Unmapped{0x48d1b6};
    const auto u = unit(m, t);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!ai.begin_command(t, u, 94)) return;
    const auto old = m.u8(t + 24, 0x48c20b);
    const bool neutral = old == 11 || old == 12;
    const auto hire = [&] {
        if (!neutral && (m.u8(t + 16, 0x48c1de) & 128)) return;
        const auto stride = 257 * (player - 1);
        const auto race = m.u8(0x544122 + stride, 0x48c204);
        const auto sub = m.u8(t, 0x48c22d);
        if (!neutral) {
            // 0x48c3bd tests AX only. 0x450070 reports the lowest set bit.
            const auto blocked = take(type_blocked(m, old, sub)) & 0xffffu;
            if (blocked) {
                if (player == m.u8(0x4b342c, 0x48c64a)) {
                    const auto side = m.u8(0x4b342e, 0x450086);
                    resource_message(m.u32(0x4b62ec + 4 * side, 0x45008c) + std::countr_zero(blocked), 160);
                }
                return;
            }
        }
        const auto category = m.u8(0x4b3c38 + 32 * sub, 0x48c23c);
        const auto pay = [&] {
            if (category == 12) return pay_recruit(m, sub, player, !neutral);
            const auto price = static_cast<std::int16_t>(
                m.u16(0x4ba4b8 + 10 * race + (category == 2 ? 0 : 2), 0x48c26d));
            return take(pay_cost(m, price, 0, neutral ? player : old,
                                 [this](unsigned msg) { resource_message(msg, 160); })) != 0;
        };
        if (!pay()) {
            if (neutral && player == m.u8(0x4b342c, 0x48c382)) resource_message(0x8000039c, 160);
            return;
        }
        if (!neutral) {
            const auto x = m.u8(t + 4, 0x48c449), y = m.u8(t + 6, 0x48c446);
            const auto house = thing(take(thing_at(m, 1, x, y)));
            take(unlink(m, maps, id, x, y));
            const auto offsets = 0x4b5e4f + 24 * m.u8(house, 0x48c48a);
            const auto col = (m.u8(house + 4, 0x48c4b2) + m.u8(offsets, 0x48c4bc)) & 255;
            const auto row = (m.u8(house + 6, 0x48c49a) + m.u8(offsets + 2, 0x48c4a1) + 1) & 255;
            if (!place_at_exit(m, maps, player, id, col, row)) {
                // 0x48c60a relinks at the old cell without refunding the payment.
                take(link(m, maps, id, x, y));
                if (player == m.u8(0x4b342c, 0x48c61c)) resource_message(0x8000039d, 160);
                return;
            }
        } else if (sub == 66) {
            m.w8(t, 52, 0x48c291);
            m.w8(u + 30, 4, 0x48c294);
        }
        // 0x48c2b4 and 0x48c4f0 share the transfer and counter sequence.
        transfer_unit(id, old, player);
        const auto count = 0x544141 + stride + m.u8(t, 0x48c2c6);
        m.w8(count, m.u8(count, 0x48c2c8) + 1, 0x48c2c8);
        m.w16(0x544190 + stride, m.u16(0x544190 + stride, 0x48c2cf) + 1, 0x48c2cf);
        m.w16(0x54418e + stride, m.u16(0x54418e + stride, 0x48c2d8) + 1, 0x48c2e5);
        m.w8(t + 24, player, 0x48c2ef);
        m.w16(0x5441e5 + stride, m.u16(0x5441e5 + stride, 0x48c300) + 1, 0x48c30d);
        take(flag_op(m, u + 35, 0x800, 1));
        take(flag_op(m, t + 16, 128, 1));
        take(flag_op(m, t + 16, 4, 2));
        m.w16(0x4b60f0, 16, 0x48c357);
        if (!neutral && (m.u8(0x544194 + stride, 0x48c5a8) & 8))
            take(flag_op(m, u + 35, 0x100, 1));
        if (m.u8(t, 0x48c360) >= 52) record_recruit(m, t, player - 1);
    };
    hire();
    m.w8(t + 37, 0, 0x48c65e);
}

// 0x44f64a -> 0x48a684, EAX mode, DX member, BX 96, CX subtype, stacked zero, RET 4.
void MainMenu::worker_command(unsigned id, std::uint16_t subtype) {
    auto& m = memory;
    if (m.u32(0x4ba4b4, 0x44f63f) != 1) throw Unmapped{0x48a684};
    const auto t = thing(id);
    if (m.u8(t + 1, 0x48a7b1) != 2) throw Unmapped{0x48d1b6};
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!ai.begin_command(t, unit(m, t), 96)) return;
    ai.change_subtype(id, subtype);
    m.w8(t + 37, 0, 0x48c88d);
}

// 0x44f4b4 -> 0x48a684, EAX mode, DX member, BX 93, CX and stack cell zero, RET 4.
void MainMenu::dismiss_command(unsigned id) {
    auto& m = memory;
    if (m.u32(0x4ba4b4, 0x44f4af) != 1) throw Unmapped{0x48a684};
    const auto t = thing(id);
    if (m.u8(t + 1, 0x48a7b1) != 2) throw Unmapped{0x48d1b6};
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!ai.begin_command(t, unit(m, t), 93)) return;
    m.w8(t + 37, 0, 0x48c1c2);
    clear_unit_command(id);
    remove_unit(id);
}

// 0x44fbfd and 0x42865c -> 0x48a684. EAX local mode, DX actor,
// BX 137, CX ability bit, stacked cell, RET 4. The Level 75
// perimeter script provides a zero bit and an ordinary map cell.
void MainMenu::ability_move_command(unsigned id, std::uint16_t bit, std::uint16_t cell) {
    auto& m = memory;
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    const auto t = thing(id), u = unit(m, t);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!ai.begin_command(t, u, 137)) return;
    const unsigned to = cell % 192 | (cell / 192 << 16);
    m.w32(u + 84, to, 0x48b8bd);
    const auto from = m.u32(t + 4, 0x48b8d3);
    if (take(unit_route(m, heap, id, from, to))) take(start_unit_move(m, maps, id));
    m.w32(u + 97, 41, 0x48b905);
    m.w32(u + 101, bit, 0x48b919);
}

// Group 5, 0x44fb60. EAX ability bit, EDX actor, plain RET.
void MainMenu::ability_command(unsigned id, unsigned bit) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto owner = m.u8(t + 24, 0x44fb7a);
    const auto from = m.u32(t + 4, 0x44fb81);
    const auto house = nearest_base(m, owner, from, 5).first;
    const auto origin = m.u32(thing(house) + 4, 0x44fbb1);
    const auto here = take(thing_at(m, 1, from & 255, (from >> 16) & 255));
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!m.u32(0x4ba4b4, 0x44fc24)) throw Unmapped{0x489144};
    if (here == house) {
        ai.train_ability(id, bit, [this](unsigned msg) { resource_message(msg, 160); });
    } else {
        // 0x44fbfd passes the cell one step inside the house.
        const std::uint16_t cell = (high(origin) + 1) * 192 + low(origin) + 1;
        ability_move_command(id, bit, cell);
    }
    // 0x44fc47 sends local command 88 before resetting the menu and hint.
    ai.begin_command(t, u, 88);
    clear_unit_command(id);
    m.w16(0x4b60ee, 1, 0x44fc4e);
    m.w16(0x4b60ec, 0, 0x44fc55);
    m.w16(0x4b6156, 0, 0x44fc5c);
    m.w16(0x4b6168, 0, 0x44fc63);
    m.w16(0x4b2720, 0, 0x440175);
    m.w32(0x4b271c, 0, 0x440181);
    m.w32(0x4b2724, 1, 0x440187);
    std::fill(status.begin(), status.end(), 0);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x44019b) | 8, 0x44019b);
    m.w16(0x4b60f0, 4, 0x44fc7d);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x44fc6f) | 15, 0x44fc84);
}

// 0x44f216..0x44f23f dispatches command 99 to each selected worker.
void MainMenu::research_command() {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    for (auto id = memory.u16(0x4b2640, 0x44f1e5); id;) {
        const auto next = memory.u16(thing(id) + 69, 0x44f222);
        if (!memory.u32(0x4ba4b4, 0x44f230)) throw Unmapped{0x489144};
        ai.research_command(id, [this](unsigned msg) { resource_message(msg, 160); });
        id = next;
    }
}

// 0x450758, AX worker, plain RET.
bool MainMenu::finish_research(unsigned id) {
    auto& m = memory;
    const auto t = thing(id);
    const auto subtype = m.u8(t, 0x45076f);
    const unsigned category = subtype == 57 || subtype == 32 ? 2 : m.u8(0x4b3c38 + 32 * subtype, 0x450778);
    const auto owner = m.u8(t + 24, 0x4507ab);
    const auto p = 0x5440f8 + 257 * (owner - 1);
    const auto house = house_type(m, m.u8(t + 4, 0x4507cf), m.u8(t + 6, 0x4507c9));
    const auto mask = take(available_research(m, static_cast<std::int16_t>(house - 1), category, p));
    if (ai_trace) ai_trace->research_mask = mask;
    return grant_research(owner, mask);
}

bool MainMenu::grant_research(unsigned owner, unsigned mask) {
    auto& m = memory;
    const auto p = 0x5440f8 + 257 * (owner - 1);
    // 0x4506a0, AX zero-based player, EDX mask, plain RET. Every
    // swap samples all 32 slots, including when the candidate set is empty.
    unsigned bits[32];
    for (unsigned i = 0; i < 32; ++i) bits[i] = i;
    for (auto& bit : bits) std::swap(bit, bits[rng.next() % 32]);
    for (auto bit : bits) {
        if (!(mask & (1u << bit))) continue;
        m.w32(p + 0x90, m.u32(p + 0x90, 0x4506fb) | (1u << bit), 0x450709);
        if (owner == m.u8(0x4b342c, 0x450701))
            resource_message(0x800002a2 + 18 * m.u8(p + 42, 0x450715) + bit, 160);
        return true;
    }
    return false;
}

void MainMenu::finish_training(unsigned id, unsigned state) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    // 0x432b42, 0x432dc2 and 0x432c84 form DX for 0x42b47c.
    const auto subtype = state == 25 ? memory.u8(thing(id), 0x43299c) + 1u
                                     : 10 * take(race_of(memory, id)) + 16 + 2 * (state - 26);
    ai.change_subtype(id, subtype);
    ai.leave_house(id);
}

void MainMenu::search_ground(unsigned id, unsigned here, unsigned ground) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    ai.find_ground(id, here, ground);
}

// 0x43df30, EAX thing pointer, DX id, plain RET.
void MainMenu::vehicle_pursuit(unsigned id, unsigned t, unsigned c, HitStack prior) {
    auto& m = memory;
    const auto sub = m.u8(t, 0x43df3e);
    const auto type = 0x4b4804 + 28 * sub;
    if (!m.u8(t + 24, 0x43df6c) && sub != 5) {
        m.w8(t + 37, 0, 0x43df78);
        return set_vehicle_action(m, t, c, 0);
    }
    const auto phase = m.u8(t + 37, 0x43df87);
    if (phase && phase < 8) m.w8(t + 37, phase + 1, 0x43df97);
    const auto flags = m.u8(t + 16, 0x43df9a);
    if (!(flags & 2)) {
        if (!(flags & 64)) {
            if (m.u8(t + 8, 0x43dfc7) != (sub == 5 ? 2 : 0)) return;
        } else {
            if (m.u8(t + 17, 0x43dfd3) & 1) take(flag_op(m, t + 16, 256, 2));
            take(flag_op(m, t + 16, 64, 1));
        }
    }
    auto radius = m.u8(type + 26, 0x43dffd);
    const auto effect = m.u8(t + 27, 0x43e000);
    if (effect == 6 && radius > 1) radius += 4;
    if (m.u8(t + 17, 0x43e00c) & 128) radius = 1;
    const auto p = m.u32(t + 4, 0x43e02b);
    const auto target = m.u16(c + 2, 0x43e0a4);
    const auto a = thing(target);
    if ((m.u8(a + 16, 0x43e0b9) & 32) || !eligible(m, t, a, false)) {
        m.w16(c + 2, 0, 0x43e0f5);
        return set_vehicle_action(m, t, c, 0);
    }
    bool distant = outside_reach(m, t, target);
    if (target && effect == 1) {
        remove_spell(id);
        take(flag_op(m, t + 20, 0x400000, 2));
    }
    const auto kind = m.u8(a + 1, 0x43e155);
    if (target && kind >= 1 && kind <= 5) {
        // 0x43d814 (house), 0x43dc68 (unit), 0x43d9d4 (vehicle) and
        // 0x43d56c (bridge/item) take EAX thing, EDX car, BX id, CX target,
        // stacked lower and upper corners and distance flag, RET 12.
        const bool face_on_start = kind == 1 || kind == 4 || kind == 5;
        auto q = take(thing_position(m, target));
        const auto from = take(thing_position(m, id));
        auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
        const int left = std::max(0, low(p) - radius), top = std::max(0, high(p) - radius);
        const int right = std::min(192, low(p) + radius + 1), bottom = std::min(192, high(p) + radius + 1);
        const int extent = kind == 3 || kind == 4 ? 1 : 0;
        const bool in_range = kind == 1 ? house_in_range(m, target, left, top, right, bottom)
            : low(q) + extent >= left && low(q) <= right && high(q) + extent >= top && high(q) <= bottom;
        if (!in_range) {
            follow_route(id, target);
        } else if (!clear_line(m, p, m.u32(a + 4, 0x45cf0c), id, target, &prior)) {
            // 0x45ced0 takes AX actor and DX target, RET. The blocked
            // vehicle path reads U+36 using the vehicle slot at 0x45d1a5.
            if (!(m.u8(unit(m, t) + 36, 0x45d1a5) & 2)) {
                if (take(cells_connected(m, low(q), high(q), low(p), high(p)))) {
                    const auto saved = m.u32(c + 28, 0x45d224);
                    const auto goal = m.u32(a + 4, 0x45d248);
                    if (low(saved) != 255 && high(saved) != 255 && saved != goal) {
                        const int dx = low(saved) - low(goal), dy = high(saved) - high(goal);
                        if (integer_root(dx * dx + dy * dy) > m.u8(type + 26, 0x45d286))
                            reroute_vehicle(id, c, p, goal);
                    }
                    set_vehicle_action(m, t, c, 1);
                    m.w16(c + 2, target, 0x45d33a);
                    if (m.u32(c + 8, 0x45d333))
                        take(settle(m, maps, id));
                } else {
                    set_vehicle_action(m, t, c, 0);
                    m.w16(c + 2, 0, 0x45d372);
                    stop_vehicle(id);
                }
            }
        } else {
            if (kind == 1) {
                const auto row = 0x4b5e4c + 24 * m.u8(a, 0x44b30c);
                distant = sub != 0 && sub != 5 && house_contact(m, from, q, row);
            }
            if (!face_on_start) m.w8(c + 23, direction_to(from, q), 0x43dd25);
            const bool moving = flags & 2;
            if (moving) {
                stop_vehicle(id);
                replace_route(m, heap, c, 0);
                take(flag_op(m, t + 16, 64, 1));
                if (face_on_start) return;  // 0x43d6f4 and 0x43d8b6
                const auto speed = kind == 3 ? m.u8(0x4b481b + 28 * m.u8(a, 0x43da53), 0x43dabb)
                                             : m.u8(0x4b3c42 + 32 * m.u8(a, 0x43dd00), 0x43dd64);
                if (m.u8(type + 23, 0x43dd61) < speed) return;
            } else if (m.u8(t + 20, 0x43de03) & 2) {
                if (m.u8(t + 37, 0x43de09) == 4) resolve_pursuit(id, target, distant, prior);
                return;
            }
            if (face_on_start) m.w8(c + 23, direction_to(from, q), 0x43d738);
            // Against another vehicle only the moving branch plays the
            // attack sound (0x43db14). Against units it is the reverse.
            if (distant) pursuit_offsets(m, t, a);
            else resolve_pursuit(id, target, false, moving ? HitStack{} : prior);
            take(flag_op(m, t + 16, 0x2000, 1));
            if (moving == (kind == 3)) unit_sound(t, false, 0x800200b0u + (sub == 5 ? 3 : sub));
            const auto delay = pursuit_delay(m, rng, t, distant);
            take(cancel_events(m, id, 1));
            take(flag_op(m, t + 20, 2, 1));
            take(add_event(m, id, delay, 1, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        }
    }
    if ((m.u8(t + 16, 0x43e20d) & 2) && !m.u32(c + 4, 0x43e213)) {
        stop_vehicle(id);
        set_vehicle_action(m, t, c, 0);
    }
}

// 0x427280, AX actor, DX state, plain RET. Test the site while the
// worker still has both its queued event and its target.
void MainMenu::cancel_unit_action(unsigned id, unsigned state) {
    auto& m = memory;
    const bool house = state >= 11 && state <= 16;
    if (!house && (state < 70 || state > 72)) {
        take(cancel_action_event(m, id, state));
        return;
    }
    const auto t = thing(id), u = unit(m, t);
    const auto target = m.u16(u + 2, house ? 0x4274fd : 0x427300);
    const bool active = take(worker_on(m, target)) != 0;
    take(cancel_action_event(m, id, state));
    m.w16(u + 2, 0, house ? 0x42753f : 0x427344);
    if (house) {
        if (!target) return;
        take(remove_unit_events(m, target, false));
    }
    if (!active) return;
    const auto player = 0x544122 + 257 * (m.u8(t + 24, house ? 0x427566 : 0x427356) - 1);
    const auto sub = m.u8(thing(target), house ? 0x427581 : 0x42737e);
    if (house) {
        const auto cost = static_cast<std::int16_t>(m.u32(0x4b5e58 + 24 * sub, 0x427591) >> 16);
        m.w32(player + 2, m.u32(player + 2, 0x4275a4) + cost / 2, 0x4275ae);
        remove_ruin(target);
    } else {
        const auto cost = m.u16(0x4b480c + 28 * sub + 2 * m.u8(player, 0x427366), 0x427390);
        m.w32(player + 2, m.u32(player + 2, 0x4273a1) + cost / 2, 0x4273ab);
        remove_vehicle(target);
    }
    const auto dirty = house ? 0x4275b9 : 0x4273b6;
    m.w8(0x4b264c, m.u8(0x4b264c, dirty) | 1, dirty);
}

// 0x44f022 and 0x44f072 -> 0x48a684, EAX local mode, DX member,
// BX 90 or 91, CX zero and stacked zero, RET 4.
void MainMenu::leader_command(unsigned id, unsigned command) {
    auto& m = memory;
    const auto t = thing(id);
    if (!m.u32(0x4ba4b4, 0x44f01a)) throw Unmapped{0x489144};
    Opening orders{*this, m, heap, rng, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), ai_trace};
    if (!orders.begin_command(t, unit(m, t), command)) return;
    if (command == 90) return leader_action(id);
    const auto owner = m.u8(t + 24, 0x48be41);
    const auto offset = 257 * (owner - 1);
    const auto balance = m.u32(0x54412c + offset, 0x48be4a);
    if (balance >= 5000) return;
    const auto funds = m.u32(0x544124 + offset, 0x48be68);
    if (funds < 1000) return;
    m.w8(0x4b264c, m.u8(0x4b264c, 0x48be86) | 1, 0x48be9b);
    m.w32(0x54412c + offset, std::min(balance + 1000, 5000u), 0x48bed4);
    m.w32(0x544124 + offset, funds - 1000, 0x48bee6);
    if (owner == m.u8(0x4b342c, 0x48bef1)) m.w16(0x4b60f0, 6, 0x48bf00);
}

// 0x454ef6 and 0x42865c -> 0x48a684, EAX local mode, DX caster,
// BX spell, CX zero, stacked cell, RET 4. Only the AI sets U+35 bit 23.
void MainMenu::local_spell_command(unsigned id, unsigned state, std::uint16_t cell) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    if (!m.u32(0x4ba4b4, 0x454ee4)) throw Unmapped{0x489144};
    Opening dispatch{*this, m, heap, rng, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), ai_trace};
    if (dispatch.begin_command(t, u, state)) cast_unit_spell(id, t, u, state, cell);
}

// 0x493f48 (including 0x49454a, 0x4945c4 and 0x494646) calls 0x48a684 with EAX mode,
// DX actor, BX spell, CX target and a packed cell on the stack, RET 4.
void MainMenu::ai_spell_command(unsigned id, unsigned state, std::uint16_t cell) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    take(flag_op(m, u + 35, 0x800000, 1));
    local_spell_command(id, state, cell);
}

// 0x44f5d3 -> 0x48a684, EAX local mode, DX member, BX 95,
// CX and stacked argument zero, RET 4.
void MainMenu::heal_unit_command(unsigned id) {
    auto& m = memory;
    if (!m.u32(0x4ba4b4, 0x44f5c7)) throw Unmapped{0x489144};
    const auto t = thing(id), u = unit(m, t);
    if (m.u8(t + 1, 0x48a7b1) != 2) throw Unmapped{0x48d1b6};
    Opening ai{*this, m, heap, rng, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), ai_trace};
    ai.begin_command(t, u);
    take(set_unit_state(m, id, 95));
    take(flag_op(m, t + 20, 0x80000, 2));
    take(cancel_events(m, id, 19));
    take(flag_op(m, t + 20, 0x80000, 2));
    const auto index = static_cast<std::int16_t>(m.u16(0x4b6290, 0x48c6db));
    const auto delay = m.u16(0x4b26b2 + 2 * index, 0x48c6e5);
    take(add_event(m, id, delay, 19, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    // 0x48c71c sends command 88 with CX equal to the local player.
    // 0x48c8ef then calls 0x41cb5c, which restores the saved state.
    ai.begin_command(t, u);
    clear_unit_command(id);
    m.w8(t + 37, 0, 0x48c721);
}

// 0x48a684, EAX local mode, DX member, BX 9, CX house (zero for N),
// stacked cell, RET 4. Both a house click and root N enter 0x48cae9.
void MainMenu::delivery_command(unsigned id, unsigned house, unsigned col, unsigned row) {
    auto& m = memory;
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    const auto t = thing(id), u = unit(m, t);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (!ai.begin_command(t, u, 9)) return;
    const auto first = m.u16(u + 22, 0x48caec), second = m.u16(u + 24, 0x48caf5);
    const auto accepts = [&](unsigned item) {
        const auto sub = m.u8(thing(item), 0x48cb1a);
        return (sub >= 1 && sub <= 5) || sub == 14;
    };
    if ((!first && !second) || (!accepts(first) && !accepts(second)))
        return move_to_cell(id, 0, col, row);

    if (m.u16(u + 12, 0x48cb8f) == 192)
        m.w32(u + 12, m.u32(t + 4, 0x48cb9a), 0x48cb9e);
    m.w8(t + 37, 0, 0x48cbad);
    if (!house) house = nearest_base(m, m.u8(t + 24, 0x48cbc6), m.u32(t + 4, 0x48cbb6)).first;
    if (!house) {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        return;
    }
    const auto goal = house_center(house);
    m.w16(u + 2, house, 0x48cc3a);
    const auto from = take(thing_position(m, id));
    m.w32(u + 84, goal, 0x48cc5e);
    take(set_unit_state(m, id, 9));
    if (take(unit_route(m, heap, id, from, goal, 0x42da38, maps)))
        take(start_unit_move(m, maps, id));
}

// 0x44e0a4, AX destination category, DX state, BX member, RET.
void MainMenu::transform_command(unsigned id, unsigned category, unsigned state) {
    auto& m = memory;
    const auto t = thing(id);
    const auto owner = m.u8(t + 24, 0x44e0ee);
    const auto from = m.u32(t + 4, 0x44e0f4);
    const unsigned site = category == 3 || category == 13 ? 4 : category <= 8 ? 3 : 5;
    const auto house = nearest_base(m, owner, from, site).first;
    const auto origin = m.u32(thing(house) + 4, 0x44e125);
    const auto here = take(thing_at(m, 1, from & 255, (from >> 16) & 255));
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    if (here == house) {
        // 0x44e182 recomputes the price row even for an advanced transformation.
        const unsigned argument = state == 25 ? m.u8(0x4b3c38 + 32 * m.u8(t, 0x44e179), 0x44e182) + 1 : category;
        ai.training_command(id, state, argument, [this](unsigned msg) { resource_message(msg, 160); });
    } else {
        if (!m.u32(0x4ba4b4, 0x44e22b)) throw Unmapped{0x489144};
        const std::uint16_t cell = (high(origin) + 1) * 192 + low(origin) + 1;
        ai.route_to_training(id, state, cell);
    }
}

// 0x44fc94, EAX choice, DX actor, RET. All members use the actor's nearest site.
void MainMenu::upgrade_command(unsigned id, unsigned bit) {
    auto& m = memory;
    const auto actor = thing(id);
    const auto house = nearest_base(m, m.u8(actor + 24, 0x44fca7), m.u32(actor + 4, 0x44fcae), 4).first;
    const auto origin = m.u32(thing(house) + 4, 0x44fce3);
    const std::uint16_t cell = (high(origin) + 1) * 192 + low(origin) + 1;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    Opening ai{*this, m, heap, rng, maps, ai_trace};
    for (auto member = m.u16(0x4b2640, 0x44fcdc); member;) {
        const auto t = thing(member), u = unit(m, t);
        const auto next = m.u16(t + 69, 0x44fd22);
        const auto from = m.u32(t + 4, 0x44fd29);
        const auto here = take(thing_at(m, 1, from & 255, (from >> 16) & 255));
        if (!m.u32(0x4ba4b4, 0x44fd4d)) throw Unmapped{0x489144};
        if (here == house) {
            ai.train_upgrade(member, bit, [this](unsigned msg) { resource_message(msg, 160); });
        } else if (ai.begin_command(t, u, 136)) {
            // 0x48b83c sets the training state before starting the route.
            const unsigned to = cell % 192 | (cell / 192 << 16);
            m.w32(u + 84, to, 0x48b842);
            take(set_unit_state(m, member, 20 + bit));
            if (take(unit_route(m, heap, member, from, to))) take(start_unit_move(m, maps, member));
            m.w32(u + 97, 20, 0x48b898);
            m.w32(u + 101, 20 + bit, 0x48b8ac);
        }
        member = next;
    }
    m.w16(0x4b60ec, 0, 0x44fd84);
    m.w16(0x4b6156, 0, 0x44fd8b);
    m.w16(0x4b6168, 0, 0x44fd92);
    take(reset_44_globals(m));
    m.w8(0x4b264c, m.u8(0x4b264c, 0x44fd9e) | 15, 0x44fdac);
    m.w16(0x4b60ee, 1, 0x44fdb7);
    m.w16(0x4b60f0, 13, 0x44fdbe);
}

void MainMenu::stop_unit_command(unsigned id) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize), ai_trace};
    ai.stop_unit_command(id, [&](unsigned state) { cancel_unit_action(id, state); });
}

// 0x499729 -> 0x4974cc, AX worker, plain RET. Called only for state zero.
void MainMenu::worker_site_order(unsigned id) {
    auto& m = memory;
    const auto t = thing(id), u = unit(m, t);
    const auto owner = m.u8(t + 24, 0x497507);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    if (m.u16(u + 22, 0x497536) && m.u16(u + 24, 0x497540)) {
        const auto here = take(thing_position(m, id));
        const auto [house, center] = nearest_base(m, owner, here);
        if (!house) {
            take(set_unit_state(m, id, 9));
            deliver_load(id, u, here);
            return;
        }
        m.w16(u + 2, house, 0x497ae8);
        const auto from = take(thing_position(m, id));
        m.w16(u + 84, center, 0x497b0b);
        m.w16(u + 86, center >> 16, 0x497b28);
        m.w16(u + 12, 192, 0x497b41);
        m.w16(u + 14, 192, 0x497b66);
        take(set_unit_state(m, id, 9));
        if (ai_trace) ai_trace->routes.push_back({id, from, center, 0x42da38});
        if (take(unit_route(m, heap, id, from, center, 0x42da38, maps)))
            take(start_unit_move(m, maps, id));
        return;
    }

    const auto player = 0x7628u * owner;
    unsigned type = 0xff;
    for (unsigned task = 0; task <= 5; ++task) {
        if (m.u16(0x587b54 + player + 11 * task, 0x497585) != id) continue;
        type = m.u16(0x4b7ad4 + 16 * task, 0x49756b);
        break;
    }
    if (type == 0xff) return;
    const auto site = 0x587cfa + player + 81 * type;
    const auto x = m.u32(site, 0x4975cc), y = m.u32(site + 4, 0x4975c6);
    const auto result = take(site_flags(m, id, type, x, y));
    m.w8(site + 8, result, 0x4975e0);
    const auto width = m.u8(0x4b5e54 + 24 * type, 0x49761c);
    const auto height = m.u8(0x4b5e53 + 24 * type, 0x497624);
    const auto issue = [&](unsigned command, unsigned col, unsigned row) {
        if (m.u8(u + 37, 0x4979c5) & 128) return;
        take(flag_op(m, u + 35, 0x800000, 1));
        if (!(m.u8(t + 19, 0x4979e5) & 128)) return;
        const auto local = m.u32(0x4ba4b4, 0x497a0b);
        const auto cell = (row * 192 + col) & 0xffff;
        if (!local) throw Unmapped{0x489144};
        Opening ai{*this, m, heap, rng, maps, ai_trace};
        ai.begin_command(t, u);
        if (command == 7 || command == 8) {
            gather_order(id, t, u, command, col, row);
        } else {
            if (ai_trace) ai_trace->build_command = {local, id, command, 0, cell};
            if (m.u8(0x544194 + 257 * (owner - 1), 0x48d096) & 8)
                m.w32(u + 97, 18, 0x48d0be);
            take(flag_op(m, t + 16, 0x60000, 2));
            move_to_cell(id, command, cell % 192, cell / 192);
        }
    };
    if (result & 8) {
        // 0x49764d scans rows first. The reservation table has a fixed stride of five.
        for (unsigned dy = 0; dy < height + 4u; ++dy) {
            const auto row = y - 2 + dy;
            for (unsigned dx = 0; dx < width; ++dx) {
                const auto col = x + dx;
                if (col >= 192 || row >= 192) continue;
                if (take(open_ground(m, col, row))) issue(7, col, row);
                else if (take(cliff_ground(m, col, row))) issue(8, col, row);
                else continue;
                take(flag_op(m, u + 35, 0x2000000, 1));
                m.w16(site + 9 + 2 * (dx + 5 * dy), id, 0x497746);
                m.w16(u + 95, type, 0x49782d);
                return;
            }
        }
    } else if (result & 2) {
        // 0x49789f discards each lookup result.
        for (unsigned dy = 0; dy < height + 2u; ++dy)
            for (unsigned dx = 0; dx < width; ++dx)
                take(thing_at(m, 2, x + dx, y - 1 + dy));
    } else if (result & 128) {
        m.w32(u + 97, 0, 0x4978d9);
        take(set_unit_state(m, id, 0));
        // 0x4978fd indexes by house type, not the matched task.
        m.w16(0x587b54 + player + 11 * type, 0, 0x4978fd);
        m.w32(site, 192, 0x497909);
        m.w32(site + 4, 192, 0x49790f);
        if (ai_trace) ai_trace->rejected_site = {
            m.u16(0x587b54 + player + 11 * type, 0), m.u32(site, 0), m.u32(site + 4, 0),
            m.u8(site + 8, 0), m.u32(u + 97, 0)};
    } else {
        constexpr unsigned commands[] = {11, 12, 13, 14, 15, 16}; // 0x4974b4
        if (type > 5) throw Unmapped{0x4979a1};
        issue(commands[type], x + width / 2, y + height / 2);
        m.w32(u + 97, 18, 0x497a34);
    }
}

void MainMenu::ai_route_order(unsigned id, unsigned order) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    if (order == 3 || order == 24) ai.reinforcement(id, order);
    else if (order == 5) ai.explore(id);
    else if (order == 19) ai.order19(id, [this](unsigned msg) { resource_message(msg, 160); });
    else if (order == 21) ai.training_order(id, false, {});
    else if (order == 41) ai.training_order(id, true, [this](unsigned msg) { resource_message(msg, 160); });
    else if (order == 40) ai.order40(id);
    else ai.approach_house(id, [this](unsigned msg) { resource_message(msg, 160); });
}

Passage MainMenu::opening_ai(bool minimap_outline) {
    Opening ai{*this, memory, heap, rng, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), ai_trace};
    // Preserve the profile 2 stack alias only after the unobscured
    // minimap draw and until another AI path can reuse that scratch.
    ai.minimap_clip = minimap_outline && memory.u16(0x4b60ee, 0x41ac1a) != 2;
    for (unsigned slot = 0; slot < 13; ++slot) {
        const unsigned k = memory.u32(0x580a84 + 0x7628 * slot, 0x41bcfb);
        if (static_cast<int>(k) > 13) continue;
        const auto profile = memory.u32(0x580a80 + 0x7628 * k, 0x4578a0);
        switch (memory.u32(0x4b66c4 + 4 * profile, 0x4578b2)) {
        case 0x4774f4: break;
        case 0x4774f8: ai.minimap_clip = false; ai.computer(k, true); break;
        case 0x477e7c: ai.neutral(k, minimap_outline); break;
        case 0x4775c0: ai.computer(k); break;
        default: throw Unmapped{memory.u32(0x4b66c4 + 4 * profile, 0x4578b2)};
        }
    }
    return {};
}
}  // namespace ww1
