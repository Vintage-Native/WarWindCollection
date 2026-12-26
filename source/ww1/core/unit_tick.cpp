#include "core/main_menu.hpp"
#include "core/region_map.hpp"
#include "core/script.hpp"
#include "core/world_draw.hpp"
#include "core/boarding.hpp"
#include "core/cars.hpp"
#include "core/carry_over.hpp"
#include "core/ai_block.hpp"
#include "core/pass_maps.hpp"
#include "core/cell_chains.hpp"
#include "core/mission_start.hpp"
#include "core/mission_startup.hpp"
#include "core/things.hpp"
#include "core/unit_route.hpp"
#include "core/walk_cost.hpp"
#include <algorithm>
#include <cstdlib>

namespace ww1 {
namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

// 0x4305d0, EAX thing ID, plain RET. The secondary resource is capped
// before the two signed price lookups for the primary counters.
void refund_research(Memory& m, unsigned id, unsigned t) {
    const auto house = take(thing_at(m, 1, m.u8(t + 4, 0x4305f4), m.u8(t + 6, 0x4305f1)));
    const auto type = m.u8(0x5044a0 + 124 * house, 0x43060a);
    const auto group = m.u8(0x4b5e4c + 24 * type, 0x43061a);
    const auto player = 257u * (m.u8(t + 24, 0x430625) - 1);
    const auto balance = m.u32(0x54412c + player, 0x430630) + 2500u;
    m.w32(0x54412c + player, std::min(balance, 5000u), 0x430657);
    const auto price = [&](unsigned site) {
        const auto address = 0x4b61aa + 10u * (group - 3) + 2 * take(race_of(m, id));
        return static_cast<std::int16_t>(m.u32(address, site) >> 16);
    };
    const auto amount = price(0x43068c);
    m.w32(0x544124 + player, m.u32(0x544124 + player, 0x430693) + amount, 0x43069e);
    const auto credit = price(0x4306b8);
    m.w32(0x544128 + player, m.u32(0x544128 + player, 0x4306c2) + credit, 0x4306c2);
}

// 0x47da40, AX id, plain RET. Both callers clear a stale request bit.
bool waiting_for_route(Memory& m, unsigned id, unsigned u, unsigned site) {
    if (!(m.u8(u + 37, site) & 32)) return false;
    for (auto node = m.u32(0x5e1dc0, 0x47da43); node; node = m.u32(node + 26, 0x47da58))
        if (m.u16(node, 0x47da4c) == id) return true;
    take(flag_op(m, u + 35, 0x200000, 2));
    return false;
}

unsigned walk_period(unsigned speed) {
    return speed < 6 ? 9 : speed < 8 ? 7 : speed < 10 ? 5 : speed < 20 ? 3 : 2;
}

// 0x423354, type 2. Each speed range has eight direction entries.
unsigned direction_frame(const Memory& m, unsigned unit) {
    const auto speed = m.u8(unit + 0x59, 0x423399);
    const auto table = speed < 6 ? 0x4b3a9c : speed < 8 ? 0x4b3aa4 :
                       speed < 10 ? 0x4b3aac : speed < 20 ? 0x4b3ab4 : 0x4b3abc;
    return m.u8(table + m.u8(unit + 0x14, 0x42d253), 0x423354);
}

// 0x42d23c. Preserve a direction boundary exactly, otherwise scale
// the old phase to the new period with half the old period added.
void change_speed(Memory& m, unsigned t, unsigned u) {
    const auto speed = m.u8(u + 0x59, 0x42d245);
    const auto old = m.u8(u + 0x5a, 0x42d24b);
    m.w8(u + 0x59, old, 0x42d24e);
    const auto boundary = direction_frame(m, u);
    m.w8(u + 0x59, speed, 0x42d270);
    auto period = [&](unsigned value) {
        return m.u8(0x4b47ec + static_cast<std::int8_t>(value), 0x42d28a);
    };
    unsigned frame = m.u8(t + 9, 0x42d263);
    if (frame == boundary) {
        frame = direction_frame(m, u);
    } else {
        const auto divisor = period(old);
        if (!divisor) throw Unmapped{0x42d2b5};
        frame = ((frame * period(speed) + divisor / 2) / divisor) & 255;
    }
    m.w8(t + 9, frame, 0x42d2b7);
    const auto divisor = period(speed);
    if (!divisor) throw Unmapped{0x42d2d3};
    m.w8(t + 9, frame % divisor, 0x42d2d5);
}

// 0x456094, AX house slot, DX subtype, BX owner, plain RET.
void release_unit(Memory& m, std::span<std::uint8_t> maps, unsigned slot, unsigned subtype, unsigned owner) {
    const auto record = 0x503f28 + 7 * slot;
    const auto house = m.u16(record, 0x4560b2);
    const auto h = 0x5044a0 + 124 * house;
    if (m.u8(h + 24, 0x4560ca) != owner) return;
    const auto type = 0x4b5e4c + 24 * m.u8(h, 0x4560d9);
    if (m.u8(type, 0x4560e9) != 1 || take(house_health(m, house)) == 4 || !m.u16(record + 2, 0x456106)) return;

    // 0x455fc4, AX slot, EDX output pair, RET. Only interior cells
    // participate. The test at 0x456048 looks for kind 2 alone.
    const auto x = m.u16(h + 4, 0x45600d), y = m.u16(h + 6, 0x456019);
    for (int row = 1; row < m.u8(type + 7, 0x45607e) - 1; ++row) {
        for (int col = 1; col < m.u8(type + 8, 0x456071) - 1; ++col) {
            const auto cx = static_cast<std::uint8_t>(x + col), cy = static_cast<std::uint8_t>(y + row);
            if (take(thing_at(m, 2, cx, cy))) continue;
            const auto id = take(create_thing(m, maps, subtype, 2, 0, cx, cy, 2, owner));
            if (!id) return;
            const auto t = 0x5044a0 + 124 * id;
            const auto ut = 0x4b3c38 + 32 * m.u8(t, 0x45615d);
            if (m.u8(ut, 0x456166) == 12 && m.u8(ut + 18, 0x45616f))
                m.w8(0x4ea7c7 + 120 * m.u16(t + 2, 0x45617a), 255, 0x456188);
            return;
        }
    }
}

// 0x4562e8, AX subtype, plain RET. Only the first matching script
// record participates. 0x456274 checks the live list for a duplicate.
bool available_recruit(const Memory& m, unsigned sub) {
    if (m.u32(0x4b66ec, 0x4562ed) == 1) return false;
    for (unsigned row = 0x4b6594; row < 0x4b6594 + 140; row += 10) {
        if (m.u16(row, 0x456375) != sub) continue;
        const auto level = m.u32(0x4b2774 + 44 * m.u8(0x544122, 0x45630a) +
                                 4 * m.u32(0x4b66e8, 0x456325), 0x45632b);
        if (!(m.u32(row + 2, 0x45633a) & (1u << ((level - 1) & 31))) ||
            m.u8(row + 6, 0x456342) || m.u8(row + 7, 0x45634b)) return false;
        for (auto id = m.u16(0x4b26d0, 0x45627a); id; id = m.u16(0x5044ed + 124 * id, 0x45629b))
            if (m.u8(0x5044a0 + 124 * id, 0x456289) == sub) return false;
        return true;
    }
    return false;
}

// 0x4563c7..0x4566cc.
// The shuffle uses all fourteen positions as the divisor on every draw.
unsigned recruit_choice(const Memory& m, WatcomRand& rng, unsigned race, unsigned player,
                        MainMenu::UnitTrace* trace) {
    std::array<std::uint16_t, 14> order{};
    for (unsigned i = 0; i < order.size(); ++i) order[i] = 52 + i;
    for (auto& item : order) std::swap(item, order[rng.next() % 14]);
    const auto p = 257 * player;
    const auto score = [&](unsigned offset, unsigned pc) {
        return static_cast<std::int16_t>(m.u16(0x544190 + offset, pc));
    };
    const auto funds = [&](unsigned pc) { return m.u32(0x544124 + p, pc); };
    for (unsigned i = 0; i < order.size(); ++i) {
        const auto sub = order[i];
        if (trace) trace->recruits.push_back(sub);
        if (!available_recruit(m, sub)) continue;
        switch (sub) {
        case 52: if (funds(0x4564ad) >= 1000) return sub; break;
        case 53:
            if (funds(0x456478) >= 1500 && static_cast<std::int16_t>(m.u16(0x544130 + p, 0x456488)) >= 10)
                return sub;
            break;
        case 54: if (funds(0x456451) >= 2000) return sub; break;
        case 55: if (funds(0x4565db) >= 900 && score(p, 0x4565eb) >= 30) return sub; break;
        case 56: if (score(p, 0x456610) < 20) return sub; break;
        case 57: if (funds(0x456635) >= 1200) return sub; break;
        case 58:
            if (funds(0x456658) >= 600 && m.u8(0x544151 + p + 10 * race, 0x456668) <= 2) return sub;
            break;
        case 59: if (score(p, 0x456681) < 10) return sub; break;
        case 61:
            if (score(p, 0x4564d4) <= 5 && static_cast<std::int16_t>(m.u16(0x54418e + p, 0x4564e2)) >= 25)
                return sub;
            break;
        case 62:
            if (funds(0x456507) >= 1750 && m.u32(0x544128 + p, 0x456517) >= 5000 &&
                m.u8(0x544139 + p, 0x456527)) return sub;
            break;
        case 63:
            if (m.u8(0x4b342e, 0x45654b) == 1 && m.u32(0x4b66e8, 0x456558) == 6 && funds(0x456565) >= 1500) {
                // 0x456589 reuses the outer index EBX for the ranking loop.
                const auto difference = [&](unsigned offset) {
                    return static_cast<std::int16_t>(m.u16(0x54418e + offset, 0x45659c)) - score(offset, 0x4565a2);
                };
                const int own = difference(p);
                for (i = 1; i <= 8; ++i)
                    if (i - 1 != player && difference(257 * (i - 1)) > own) break;
                if (i > 8) return sub;
            }
            break;
        }
    }
    return 0;
}

}  // namespace

// 0x4563b8, AX house slot, EDX race, EBX zero-based player, plain RET.
bool MainMenu::release_special(unsigned slot, unsigned race, unsigned player) {
    const auto choice = recruit_choice(memory, rng, race, player, unit_trace);
    if (!choice) return false;
    release_unit(memory, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), slot, choice, player + 1);
    return true;  // 0x4566e7 reports the choice even when the house refused it.
}

namespace {
// Local command 0x71 via 0x48a684, then 0x4566f8 (AX thing).
void release_roll(MainMenu& screen, std::span<std::uint8_t> maps, unsigned t, unsigned u, unsigned id) {
    auto& m = screen.memory;
    auto& rng = screen.rng;
    if (!m.u32(0x4ba4b4, 0x439b76)) throw Unmapped{0x489144};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~0x10, 0x48a7ad);
    m.w8(u + 0x25, m.u8(u + 0x25, 0x48a7d9) & 0x7f, 0x48a7df);
    const auto player = m.u8(t + 24, 0x456711) - 1u;
    const auto race = take(race_of(m, id));
    const auto roll = rng.next() % 100;
    const auto table = 0x4b6620 + 24 * m.u32(0x4b6564 + 4 * player, 0x456740);
    const auto counter = 0x57f1f0 + 4 * player;
    const auto index = m.u32(counter, 0x456757);
    if (roll >= static_cast<std::int32_t>(m.u32(table + 4 * index, 0x45675e))) {
        m.w32(counter, index + 1, 0x456791);
        if (m.u32(table + 4 * (index + 1), 0x45679e) == 0xffffffff)
            m.w32(counter, 0, 0x4567ae);
    } else {
        const auto head = m.u16(0x5441a1 + 257 * player, 0x4567c6);
        m.w32(counter, 0, 0x4567cd);
        for (auto n = head; n; n = m.u16(0x5044dd + 124 * n, 0x456903)) {
            // 0x4567f1 precedes both filters, even for unfinished houses.
            const auto draw = rng.next() % 100;
            const auto h = 0x5044a0 + 124 * n;
            if (m.u8(0x4b5e4c + 24 * m.u8(h, 0x45680e), 0x456817) != 1 ||
                m.u8(h + 24, 0x456826) - 1u != player) continue;
            const auto odds = 0x4b6680 + 8 * m.u32(0x4b6564 + 4 * player, 0x456840);
            unsigned subtype = race * 10 + 13;
            if (draw >= static_cast<std::int32_t>(m.u32(odds, 0x456850))) {
                if (draw >= static_cast<std::int32_t>(m.u32(odds + 4, 0x456872))) {
                    if (screen.release_special(m.u16(h + 2, 0x4568d1), race, player)) continue;
                } else if ((race == 2 && !m.u8(0x544137 + 257 * player, 0x456886)) ||
                    (race == 3 && !m.u8(0x544139 + 257 * player, 0x4568aa))) continue;
                else subtype += 2;
            }
            release_unit(m, maps, m.u16(h + 2, 0x456866), subtype, player + 1);
        }
    }
    take(flag_op(m, t + 20, 0x8000, 2));
}

void advance_walk(Memory& m, unsigned t, unsigned u) {
    take(advance_unit_frame(m, t));
    // 0x438879 checks the delay again before advancing the movement offset.
    if (take(find_event(m, m.u16(u, 0x43886a), 0))) return;
    const int speed = static_cast<std::int8_t>(m.u8(u + 0x59, 0x438898));
    const auto period = m.u8(0x4b47ec + speed, 0x4388a2);
    if (!period) throw Unmapped{0x438b2b};
    m.w8(t + 9, static_cast<std::uint8_t>(m.u8(t + 9, 0x438b1e) + 1) % period, 0x438b31);
}

// 0x438811. A moving caster can queue a replacement route at 0x43803d
// while the old head still gives a passable step. Wait for that request
// before advancing the sprite or walking phase.
void advance_first_phase(Memory& m, unsigned t, unsigned u) {
    if ((m.u8(t + 16, 0x438825) & 2) && !(m.u8(u + 37, 0x438842) & 32))
        advance_walk(m, t, u);
}

}  // namespace

// 0x427a38, EAX points at the packed next cell. AX returns the
// moving occupant unless it already has a kind-zero delay.
unsigned moving_occupant(const Memory& m, int x, int y) {
    const auto other = take(thing_at(m, 2, x, y));
    if (other) {
        const auto t = 0x5044a0 + 124 * other;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x427a71);
        if (((m.u8(t + 16, 0x427a66) & 2) || (m.u8(u + 0x25, 0x427a7f) & 32)) &&
            !take(find_event(m, other, 0))) return other;
    }
    const auto car = take(thing_at(m, 3, x, y));
    if (car && (m.u8(0x5044b0 + 124 * car, 0x427ac6) & 2) && !take(find_event(m, car, 0))) return car;
    return 0;
}

void delay_walk(Memory& m, unsigned id, unsigned ticks) {
    take(cancel_events(m, id, 0));
    take(flag_op(m, 0x5044a0 + 124 * id + 20, 1, 1));
    take(add_event(m, id, ticks, 0, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

namespace {
// 0x42de44, AX thing. Advance the head before comparing coordinates
// against the old tail, then free the old head.
void pop_waypoint(Memory& m, Heap& heap, std::span<std::uint8_t> maps, unsigned id, unsigned u,
                  unsigned step, unsigned target, unsigned goal, MainMenu::AiTrace* trace) {
    const auto next = m.u32(step + 8, 0x42de7d);
    m.w32(u + 4, next, 0x42de80);
    if (!next) m.w32(u + 8, 0, 0x42de8a);
    if (goal == target) {
        const auto dest = m.u32(u + 0x54, 0x42dec8);
        if ((dest & 65535) != 255 && (dest >> 16) != 255 && dest != goal) {
            // 0x42dcb4 and 0x42dd74 take AX id, plain RET. Walk the
            // previous chain before the next chain. Only refresh includes self.
            const auto tails = [&](bool include_self, auto visit) {
                for (unsigned link : {71, 73}) {
                    const auto neighbour = [&](unsigned n) {
                        return m.u16(0x5044a0 + 124 * n + link, 0x42dcc5);
                    };
                    for (unsigned n = include_self && link == 71 ? id : neighbour(id); n; n = neighbour(n)) {
                        const auto member = m.u16(0x5044a2 + 124 * n, 0x42dcda);
                        if (const auto tail = m.u32(0x4ea7a8 + 120 * member, 0x42dce9))
                            visit(m.u32(tail, 0x42dcf3));
                    }
                }
            };
            tails(false, [&](unsigned cell) {
                reserve_endpoint(m, maps, static_cast<std::int16_t>(cell), static_cast<std::int16_t>(cell >> 16));
            });
            if (trace) trace->routes.push_back({id, target, dest, 0x42df78});
            take(unit_route(m, heap, id, target, dest, 0x42df78, maps));
            // 0x42df33 -> 0x42dd74, AX thing, RET. A synchronous retry
            // may already have installed a new tail before the old head is freed.
            tails(true, [&](unsigned cell) {
                const auto x = static_cast<std::int16_t>(cell);
                const auto y = static_cast<std::int16_t>(cell >> 16);
                take(refresh_cell(m, maps, x, y));
                if (trace) trace->retry_refreshes.push_back({0x57cd90, cell});
                for (const auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2,
                                       FootprintMap::mover_minus3}) {
                    take(refresh_footprints(m, maps, map, x, y));
                    if (trace) trace->retry_refreshes.push_back({static_cast<unsigned>(map), cell});
                }
            });
        } else {
            m.w16(u + 0x54, 255, 0x42df5a);
            m.w16(u + 0x56, 255, 0x42df62);
        }
    }
    take(free_4105a8(heap, step));
}

// 0x438186, state zero and phase zero. Delay the mover while
// retaining its route. The idle check at 0x4308ed can restart it.
void blocked_step(Memory& m, Heap& heap, std::span<std::uint8_t> maps, unsigned t, unsigned u, unsigned id, int x, int y,
                  MainMenu::AiTrace* trace) {
    const auto other = moving_occupant(m, x, y);
    if (!other) {
        const auto step = m.u32(u + 4, 0x42e09e), target = m.u32(step, 0x42e0a8);
        pop_waypoint(m, heap, maps, id, u, step, target, m.u32(m.u32(u + 8, 0x423984), 0x423995), trace);
        // 0x4382d5 overwrites the popped point with the surviving head.
        if (const auto next = m.u32(u + 4, 0x42e09e)) {
            const auto here = m.u32(t + 4, 0x4382f1), goal = m.u32(next, 0x42e0a8);
            if (trace) trace->routes.push_back({id, here, goal, 0x42dacc});
            if (take(unit_route(m, heap, id, here, goal, 0x42dacc))) {
                if (const auto head = m.u32(u + 4, 0x42e09e))
                    m.w8(u + 20, direction_to(here, m.u32(head, 0x42e0a8)), 0x43833e);
            }
            advance_first_phase(m, t, u);
            return;
        }
        if ((target & 65535) != static_cast<std::uint16_t>(x) ||
            (target >> 16) != static_cast<std::uint16_t>(y)) {
            const auto h = take(thing_at(m, 1, m.u8(t + 4, 0x43836b), m.u8(t + 6, 0x438368)));
            const auto dest = take(thing_at(m, 1, target & 255, (target >> 16) & 255));
            if (!h || h != dest) {
                // 0x438418 retries the discarded waypoint from the actual cell.
                const auto here = m.u32(t + 4, 0x438412);
                if (trace) trace->routes.push_back({id, here, target, 0x42da38});
                if (take(unit_route(m, heap, id, here, target))) {
                    const auto head = m.u32(u + 4, 0x438433);
                    if (head) m.w8(u + 20, direction_to(here, m.u32(head, 0x438448)), 0x438467);
                }
                advance_first_phase(m, t, u);
                return;
            }
        }
        take(stow_unit(m, maps, id));
        m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x437bc3), 0x4383bb), 0x4383c3);
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 0x23, 0x1000, 2));
        return;
    }
    const auto a = 0x5044a0 + 124 * other;
    if (m.u8(a + 1, 0x438480) != 2) {
        delay_walk(m, id, 10);
        take(stow_unit(m, maps, id));
        return;
    }
    const auto b = 0x4ea7a0 + 120 * m.u16(a + 2, 0x438493);
    const auto house = [&](unsigned p) {
        return take(thing_at(m, 1, m.u8(p + 4, 0x4384cd), m.u8(p + 6, 0x4384c1)));
    };
    const auto first = house(t), second = house(a);
    if (first && second) {
        // 0x438574 compares opposite headings before checking both owners.
        const auto facing = m.u8(b + 20, 0x438533);
        const auto direction = m.u8(u + 20, 0x43856e);
        if ((facing + 4) % 8 != direction) {
            take(stow_unit(m, maps, id));
            return delay_walk(m, id, 10);
        }
        const auto computer = [&](unsigned actor) {
            return m.u8(0x544194 + 257 * (m.u8(actor + 24, 0x43857e) - 1), 0x438593) & 8;
        };
        const bool both_computer = computer(t) && computer(a);
        if (both_computer && (direction < 2 || direction > 6)) move_to_house_exit(m, maps, id);
        else if (both_computer && (facing < 2 || facing > 6)) move_to_house_exit(m, maps, other);
        else {
            // 0x438602 (east/west) and 0x438618 (human owner) stop
            // the mover first. Both pass the other id to 0x43880c.
            take(stow_unit(m, maps, id));
            take(stow_unit(m, maps, other));
        }
        // All three outcomes rejoin the mover's phase update at 0x438811.
        advance_first_phase(m, t, u);
        return;
    }
    if (m.u8(b + 29, 0x438695) < m.u8(u + 29, 0x43869b) &&
        std::abs(m.u8(u + 20, 0x4386c4) - m.u8(b + 20, 0x4386cd)) <= 2 && !second) {
        // 0x438737 delays the slower occupant before recomputing our route.
        const bool exempt = m.u8(b + 0x25, 0x4384b2) & 32;
        if (!exempt) {
            delay_walk(m, other, 20);
            take(stow_unit(m, maps, other));
        }
        if (take(retry_unit_route(m, heap, id, maps))) return advance_first_phase(m, t, u);
        if (!exempt) {
            take(cancel_events(m, other, 0));
            take(flag_op(m, a + 20, 1, 2));
            take(start_unit_move(m, maps, other));
        }
        delay_walk(m, id, 10);
        take(stow_unit(m, maps, id));
        return;
    }
    take(stow_unit(m, maps, id));
    delay_walk(m, id, 10);
}

// 0x496bf0, stationary order 11 with no pending route.
Passage fixed_order(Memory& m, Heap& heap, std::span<std::uint8_t> maps,
                    unsigned t, unsigned u, unsigned id, unsigned state) {
    // 0x424024, AL type, DL subtype, BL x, CL y. Type 5
    // returns the first exact match unless it is hidden.
    const auto cell = static_cast<std::int32_t>(m.u32(u + 101, 0x496bfd));
    const auto x = static_cast<std::uint8_t>(cell % 192);
    const auto y = static_cast<std::uint8_t>(cell / 192);
    unsigned target = x < 192 && y < 192 ? m.u16(0x4f1f28 + 2 * (192 * y + x), 0x424059) & 2047 : 0;
    while (target) {
        const auto a = 0x5044a0 + 124 * target;
        const auto type = m.u8(a + 1, 0x424070);
        if (!type || (type == 5 && m.u8(a, 0x42407e) == 1)) break;
        target = m.u16(a + 14, 0x424092);
    }
    if (!target || (m.u8(0x5044b0 + 124 * target, 0x4240b7) & 32)) {
        // 0x496cbf restores the displaced order before retrying its route.
        const auto from = take(thing_position(m, id));
        m.w32(u + 97, m.u32(u + 108, 0x496cee), 0x496cf1);
        m.w32(u + 101, m.u32(u + 112, 0x496cfa), 0x496d00);
        take(set_unit_state(m, id, m.u8(u + 105, 0x496cfd)));
        m.w16(u + 2, m.u16(u + 106, 0x496d1a), 0x496d1e);
        const auto saved = static_cast<std::int32_t>(m.u32(u + 116, 0x496d26));
        m.w16(u + 84, saved % 192, 0x496d38);
        m.w16(u + 86, saved / 192, 0x496d43);
        if (take(unit_route(m, heap, id, from, m.u32(u + 84, 0x496d51), 0x42da38, maps)))
            take(start_unit_move(m, maps, id));
        return {};
    }
    if (state != 1 && !(m.u8(u + 37, 0x496c68) & 128)) {
        take(flag_op(m, u + 35, 0x800000, 1));
        if (m.u8(t + 19, 0x496c8e) & 128) {
            // Local command 1 at 0x496cb5, EAX mode, DX mover,
            // EBX command, CX target, cell on stack, RET 4.
            return unit_target_order(m, heap, maps, id, target, cell);
        }
    }
    return {};
}

// 0x44c280: AX builder, DX subtype, BL x, CL y, plain RET. The site
// includes a row above and below, but no extra columns.
bool construction_site(Memory& m, unsigned id, unsigned type, int x, int y) {
    const int width = m.u8(type + 8, 0x44c403), height = m.u8(type + 7, 0x44c3d7);
    for (int col = x; col < x + width; ++col) {
        for (int row = y - 1; row <= y + height; ++row) {
            if (!take(passable(m, id, col, row, 0))) return false;
            const auto occupant = take(thing_at(m, 2, col, row));
            if (occupant && occupant != id) return false;
            if (const auto house = take(thing_at(m, 1, col, row))) {
                const auto h = 0x5044a0 + 124 * house;
                if (take(house_health(m, house)) != 4 || m.u8(h, 0x44c323) != (type - 0x4b5e4c) / 24 ||
                    m.u16(h + 4, 0x44c341) != x || m.u16(h + 6, 0x44c353) != y ||
                    take(worker_on(m, house))) return false;
            }
            if ((m.u16(0x4f1f28 + 2 * (192 * row + col), 0x44c38f) & 0xf800) == 0xe800 ||
                take(open_ground(m, col, row))) return false;
        }
    }
    return true;
}

void refresh_house_cells(Memory& m, std::span<std::uint8_t> maps, int x, int y, int width, int height) {
    for (int col = x; col < x + width; ++col) {
        for (int row = y; row < y + height; ++row) {
            take(refresh_cell(m, maps, col, row));
            for (auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2, FootprintMap::mover_minus3})
                take(refresh_footprints(m, maps, map, col, row));
        }
    }
}

}  // namespace

// 0x44c028, AX house, EDX signed change, plain RET.
bool change_house_hp(Memory& m, std::span<std::uint8_t> maps, unsigned h, unsigned slot, unsigned type, int change) {
    if (m.u8(h + 16, 0x44c074) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x44c07d) | 4, 0x44c07d);
    const auto limit = m.u16(type + 1, 0x44c0ab);
    if (change < 0 && !m.u16(slot + 5, 0x44c088))
        m.w16(slot + 5, m.u16(slot + 2, 0x44c08f), 0x44c093);
    const auto hp = std::clamp<int>(m.u16(slot + 2, 0x44c099) + change, 0, limit);
    m.w16(slot + 2, hp, 0x44c0c5);
    const auto threshold = m.u16(slot + 5, 0x44c0c9);
    if (threshold && hp > threshold) m.w16(slot + 5, 0, 0x44c0da);
    refresh_house_cells(m, maps, static_cast<std::int16_t>(m.u16(h + 4, 0x44c0ec)),
                        static_cast<std::int16_t>(m.u16(h + 6, 0x44c0f3)),
                        m.u8(type + 8, 0x44c153), m.u8(type + 7, 0x44c141));
    return hp == limit;
}

namespace {
// 0x42e984, EDX house type, plain RET. Signed division truncates toward zero.
int construction_delay(const Memory& m, unsigned type) {
    int delay = 1;
    if (!m.u8(0x4b2660, 0x42e987)) {
        const auto time = static_cast<std::int16_t>(m.u16(0x4b269e + 2 * m.u8(type + 16, 0x42e992), 0x42e995));
        delay = std::max(1, time / 2 / m.u16(type + 1, 0x42e9a8));
    }
    return delay;
}

// 0x42eb00 and 0x42ef6e restore a zero-HP house. Repair keeps the original type for accounting.
unsigned restore_house(Memory& m, unsigned id, unsigned h, unsigned owner, unsigned type, bool repair) {
    const auto original = type;
    const auto subtype = (6 * take(race_of(m, id)) + m.u8(type, 0x42eb24)) & 255;
    m.w8(h, subtype, 0x42eb2e);
    type = 0x4b5e4c + 24 * subtype;
    const auto category = m.u8(type, 0x42eb58);
    const auto p = 257u * (owner - 1);
    const auto sprite = m.u32(type + 10, 0x42eb51);
    m.w32(h + 10, sprite, 0x42eb5e);
    if (category != 6 && (m.u8(0x544194 + p, 0x42eb76) & 32))
        m.w32(h + 10, sprite + 28, 0x42eb89);
    if (owner >= 1 && owner <= 8) {
        const auto count = 0x544134 + p + (repair ? m.u8(original, 0x42f03a) : category);
        m.w8(count, m.u8(count, 0x42ebd7) + 1, 0x42ebd7);
        m.w16(0x5441e1 + p, m.u16(0x5441e1 + p, 0x42ebde) + 1, 0x42ebee);
        m.w16(0x5441e3 + p, m.u16(0x5441e3 + p, 0x42ebe5) + 1, 0x42ebf5);
    }
    return type;
}

// 0x42ea3b, the construction event has set the worker's bit 5.
void construction_tick(Memory& m, std::span<std::uint8_t> maps, unsigned t, unsigned id,
                       auto leave, auto completed) {
    const auto house = take(thing_at(m, 1, m.u8(t + 4, 0x42ea47), m.u8(t + 6, 0x42ea44)));
    if (!house) return;
    const auto h = 0x5044a0 + 124 * house;
    const auto slot = 0x503f28 + 7 * m.u16(h + 2, 0x42ea71);
    const auto owner = m.u8(t + 24, 0x42ea95);
    auto type = 0x4b5e4c + 24 * m.u8(h, 0x42eb00);
    if (!m.u16(slot + 2, 0x42ea85)) {
        const auto old = m.u8(h + 24, 0x42eaa3);
        if (owner != old) take(transfer_house(m, house, old - 1, owner - 1));
        take(cancel_events(m, house, 10));
        take(flag_op(m, h + 20, 1024, 2));
        type = restore_house(m, id, h, owner, type, false);
    }
    if (change_house_hp(m, maps, h, slot, type, 2)) {
        // 0x42eca1. The completed building stays in the worker's target word.
        take(set_unit_state(m, id, 0));
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x42ecbd);
        take(flag_op(m, u + 35, 0x1000, 2));
        take(cancel_events(m, id, 5));
        take(flag_op(m, t + 20, 32, 2));
        if (m.u8(0x544194 + 257 * (owner - 1), 0x42ed19) & 8) leave(id);
        else m.w32(u + 97, 0, 0x42ed42);
        if (m.u8(t + 24, 0x42ed5b) == m.u8(0x4b342c, 0x42ed55))
            completed();
        const auto jobs = 0x587b54 + 0x7628 * m.u8(t + 24, 0x42ed9f);
        for (unsigned offset = 0; offset < 55; offset += 11)
            if (m.u16(jobs + offset, 0x42edaa) == id) m.w16(jobs + offset, 0, 0x42edb5);
        return;
    }
    m.w8(h + 24, owner, 0x42ec3f);
    take(cancel_events(m, id, 5));
    take(flag_op(m, t + 20, 32, 2));
    const auto delay = construction_delay(m, type);
    take(add_event(m, id, delay, 5, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

}  // namespace

// 0x426dc8, AX trap, DX direct target (zero for placement), plain RET.
void MainMenu::trigger_trap(unsigned object, unsigned target) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * object;
    const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x426de2));
    const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x426de9));
    m.w8(t + 8, 2, 0x426df0);
    for (int row = y - 2; row <= y + 2; ++row) {
        if (row < 0 || row >= 192) continue;
        for (int col = x - 2; col <= x + 2; ++col) {
            if (col < 0 || col >= 192) continue;
            if (const auto victim = take(thing_at(m, 2, col, row)))
                apply_hit(m.u16(t + 25, 0x426e68), victim, -30, true);
        }
    }
    apply_hit(m.u16(t + 25, 0x426ec4), target, -40, true);
    tile_sound(m.u16(t + 4, 0x426ee2), m.u16(t + 6, 0x426edb), false, 0x80020097);
}

// 0x44ba34: AL subtype, DL x, BL y, CL zero, stack owner, RET 4.
bool MainMenu::place_foundation(unsigned subtype, int x, int y, unsigned owner) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto id = take(new_thing(m, 1));
    if (!id) throw Unmapped{0x41094c};
    const auto t = 0x5044a0 + id * 124;
    const auto type = 0x4b5e4c + 24 * subtype;
    const auto p = 0x544122 + 257 * (owner - 1);
    m.w16(t + 4, x, 0x44ba89);
    m.w16(t + 6, y, 0x44baa5);
    const auto slot = 0x503f28 + 7 * m.u16(t + 2, 0x44ba9d);
    m.w16(slot + 2, 0, 0x44babd);
    m.w16(slot + 5, 0, 0x44bac9);
    const int width = m.u8(type + 8, 0x44bb5a), height = m.u8(type + 7, 0x44bb32);
    for (int col = x; col < x + width; ++col) {
        for (int row = y; row < y + height; ++row) {
            // 0x44badd..0x44bb2c. Removing the first hit changes the
            // cell chain for the second lookup. Never drain a stack.
            if (const auto object = take(thing_at(m, 5, col, row))) remove_item(object);
            if (const auto item = take(thing_at(m, 6, col, row))) remove_item(item);
            take(link(m, maps, id, col, row));
        }
    }
    m.w8(t + 24, owner, 0x44bb95);
    m.w8(t, subtype, 0x44bba5);
    const auto flags = m.u8(p + 0x72, 0x44bbc8);
    m.w32(t + 10, m.u32(type + 10, 0x44bb9f), 0x44bbb1);
    if (m.u8(type, 0x44bbab) != 6 && (flags & 32)) m.w32(t + 10, m.u32(t + 10, 0x44bbd2) + 28, 0x44bbd5);
    if (owner == m.u8(0x4b342c, 0x44bbdf) || ((flags & 8) && m.u32(0x61254c, 0x44bbfb)))
        take(flag_op(m, t + 16, 0x80000000, 1));
    if (m.u16(p + 0x7f, 0x44bc38)) {
        const auto tail = m.u16(p + 0x81, 0x44bc44);
        m.w16(0x5044dd + 124 * tail, id, 0x44bc57);
        m.w16(t + 59, tail, 0x44bc6d);
    } else m.w16(p + 0x7f, id, 0x44bc77);
    m.w16(p + 0x81, id, 0x44bc7e);
    for (int col = x; col < x + width; ++col) {
        for (int row = y; row < y + height; ++row) {
            const auto object = take(thing_at(m, 5, col, row));
            if (!object) continue;
            const auto a = 0x5044a0 + 124 * object;
            if (!m.u8(a, 0x44bcc5) && m.u8(a + 24, 0x44bcce) != owner && !m.u8(a + 8, 0x44bcda)) {
                trigger_trap(object, 0);
                if (!m.u16(slot + 2, 0x44bd02)) return false;
            }
        }
    }
    refresh_house_cells(m, maps, x, y, width, height);
    return true;
}

// 0x436d4c states 11..16 -> 0x4372a1..0x437357 -> 0x436198.
// AX builder, EDX position, CX event 5, stack category, RET 4.
void MainMenu::start_construction(unsigned id, unsigned t, unsigned u, unsigned here, unsigned category) {
    auto& m = memory;
    const auto subtype = static_cast<std::uint16_t>(6 * take(race_of(m, id)) + category);
    const auto type = 0x4b5e4c + 24u * subtype;
    const auto owner = m.u8(t + 24, 0x436268);
    const auto p = 0x544122 + 257 * (owner - 1);
    const auto cx = static_cast<std::uint8_t>(here), cy = static_cast<std::uint8_t>(here >> 16);
    bool created = false;
    if (!take(thing_at(m, 1, cx, cy))) {
        const auto x = static_cast<std::uint8_t>(cx - m.u8(type + 8, 0x436225) / 2);
        const auto y = static_cast<std::uint8_t>(cy - m.u8(type + 7, 0x436206) / 2);
        if (construction_site(m, id, type, x, y)) {
            // 0x421844: EAX sign-extended cost, EDX zero, EBX owner, RET.
            const unsigned cost = static_cast<std::int16_t>(m.u16(type + 14, 0x436256));
            if (take(pay_cost(m, cost, 0, owner, [this](unsigned msg) { resource_message(msg, 160); }))) {
                created = place_foundation(subtype, x, y, owner);
                if (!created) resource_message(0x80000448, 160);
            }
        }
    }
    // 0x4362e2 repeats the center lookup after every placement attempt.
    const auto house = take(thing_at(m, 1, cx, cy));
    const auto h = 0x5044a0 + 124 * house;
    const auto player = house ? m.u8(h + 24, 0x436322) : 0;
    if (!house || (player && player != owner) || m.u8(h, 0x436355) != subtype) {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        take(cancel_events(m, id, 5));
        take(flag_op(m, t + 20, 32, 2));
        return;
    }
    if (m.u16(h + 79, 0x436363)) remember_image(house);
    m.w16(h + 79, 0, 0x43638b);
    m.w32(h + 10, m.u32(type + 10, 0x436392), 0x436395);
    // This second lookup uses the owner as the type index.
    if (m.u8(0x4b5e4c + 24 * player, 0x4363ac) != 6 && (m.u8(p + 0x72, 0x4363d8) & 32))
        m.w32(h + 10, m.u32(type + 10, 0x4363e2) + 28, 0x4363e8);
    take(cancel_events(m, id, 5));
    m.w16(u + 2, house, 0x436427);
    take(flag_op(m, t + 20, 32, 2));
    take(cancel_events(m, id, 10));
    take(flag_op(m, t + 20, 1024, 2));
    int delay = 1;
    if (!m.u8(0x4b2660, 0x436468)) {
        if (created) {
            const auto index = m.u8(type + 16, 0x43648e);
            delay = static_cast<std::int16_t>(m.u16(0x4b269e + 2 * index, 0x436491)) / 2;
        } else delay = construction_delay(m, type);
    }
    take(add_event(m, id, delay, 5, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

namespace {
bool face_ground(Memory& m, unsigned u, unsigned here, bool cliff = false) {
    // 0x425f1c, AX x, DX y, BL facing, ECX thing, stack predicate
    // 0x424e4c or 0x424f08, RET 4. Both passes visit the opposite direction.
    const auto facing = m.u8(u + 20, 0x4373bd);
    for (int offset : {0, -1, 1, -2, 2, -3, 3, -4, 4}) {
        const auto dir = (facing + offset) & 7;
        const auto d = 0x4b3ac4 + 4 * dir;
        const int x = int(here & 255) + static_cast<std::int16_t>(m.u16(d, 0x425f40));
        const int y = int((here >> 16) & 255) + static_cast<std::int16_t>(m.u16(d + 2, 0x425f4a));
        if (x < 0 || x >= 192 || y < 0 || y >= 192) continue;
        if (!take(cliff ? cliff_ground(m, x, y) : open_ground(m, x, y))) continue;
        m.w8(u + 20, dir, 0x425f96);
        return true;
    }
    return false;
}

void schedule_gathering(Memory& m, unsigned id, unsigned t, bool cliff = false) {
    const unsigned kind = cliff ? 3 : 2;
    take(cancel_events(m, id, kind));
    take(flag_op(m, t + 20, 1u << kind, 2));
    const auto delay = m.u8(0x4b2660, 0x437438) ? 1 :
        static_cast<std::uint16_t>(m.u16(0x4b26b8, 0x43745e) - m.u16(0x4b26b6, 0x437464));
    take(add_event(m, id, delay, kind, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

// 0x424b74, AX x, DX y, BX and CX subtypes, stack row, RET 4.
// Probe east, north, west, south twice. The second pass updates neighbors.
unsigned connected_frame(Memory& m, int x, int y, unsigned subtype) {
    const auto primary = subtype >= 3 ? 4u : subtype;
    const auto secondary = subtype >= 3 ? 3u : 0xffffu;
    const auto row = subtype >= 3 ? 0u : 1u;
    constexpr int dx[] = {1, 0, -1, 0};
    constexpr int dy[] = {0, -1, 0, 1};
    const auto neighbor = [&](int a, int b) -> unsigned {
        if (a < 0 || b < 0 || a >= 192 || b >= 192) return 0;
        const auto id = take(thing_at(m, 5, a, b));
        const auto t = 0x5044a0 + id * 124;
        if (!id) return 0;
        const auto sub = m.u8(t, 0x424a7c);
        return sub == primary || sub == secondary ? t : 0;
    };
    // 0x424a38, same registers, plain RET.
    const auto frame = [&](int a, int b) {
        unsigned mask = 0;
        for (int i = 0; i < 4; ++i)
            if (neighbor(a + dx[i], b + dy[i])) mask |= 1u << i;
        return m.u8(0x4b3ae8 + 16 * row + mask, 0x424bb0);
    };
    const auto result = frame(x, y);
    for (int i = 0; i < 4; ++i) {
        const int a = x + dx[i], b = y + dy[i];
        if (const auto t = neighbor(a, b)) m.w8(t + 8, frame(a, b), 0x424c5a);
    }
    return result;
}

bool bridge_in_reach(const Memory& m, unsigned id, unsigned t, int x, int y) {
    return take(bridge_site(m, x, y, id)) &&
           std::abs(static_cast<std::int16_t>(m.u16(t + 6, 0x436b80)) - y) <= 2 &&
           std::abs(static_cast<std::int16_t>(m.u16(t + 4, 0x436b9e)) - x) <= 2;
}

}  // namespace

// 0x42f1a0, AX worker, DX new tile, BX state, ECX packed position, RET.
void MainMenu::extend_cell_action(unsigned id, unsigned made, unsigned state, int x, int y) {
    auto& m = memory;
    unsigned approach = 0;
    if (state == 73) {
        // 0x42fc95 picks the next segment along the bridge axis. CX
        // names the last walkable cell on the segment just completed.
        const auto t = 0x5044a0 + 124 * id;
        const bool vertical = m.u8(0x5044a8 + 124 * made, 0x42fc95) < 3;
        const int dx = vertical ? 0 : (x < m.u16(t + 4, 0x42fd74) ? -2 : 2);
        const int dy = vertical ? (y < m.u16(t + 6, 0x42fcab) ? -2 : 2) : 0;
        if (!take(bridge_site(m, x + dx, y + dy, id))) return;
        approach = 192 * (y + (dy > 0)) + x + (dx > 0);
        x += dx;
        y += dy;
    } else if (state == 77 || state == 78) {
        // 0x42fe44 advances from the stored cell along the worker's facing.
        const auto unit = m.u16(0x5044a2 + 124 * id, 0x42fe52);
        const auto dir = m.u8(0x4ea7b4 + 120 * unit, 0x42fe63);
        x += static_cast<std::int16_t>(m.u16(0x4b3ac4 + 4 * dir, 0x42fe6d));
        y += static_cast<std::int16_t>(m.u16(0x4b3ac6 + 4 * dir, 0x42fe75));
        if (!take(passable(m, id, x, y, 1))) return;
    } else {
        const int index = m.u8(0x5044a8 + 124 * made, 0x42f1cb) - 6;
        if (index < 0) return;
        if (index >= 4) throw Unmapped{0x42f1e1};
        // Local copy of the four signed word pairs at 0x42afc0.
        constexpr int dx[] = {0, 0, -1, 1}, dy[] = {-1, 1, 0, 0};
        const auto neighbor = take(thing_at(m, 5, x + dx[index], y + dy[index]));
        const auto sub = neighbor ? m.u8(0x5044a0 + 124 * neighbor, 0x42f218) : 0;
        if (sub == 1 || sub == 2) {
            x -= dx[index];
            y -= dy[index];
        } else {
            if (index) return;
            const auto dir = direction_to(take(thing_position(m, id)), x | (y << 16)) & 0xfe;
            x += static_cast<std::int16_t>(m.u16(0x4b3ac4 + 4 * dir, 0x42f2be));
            y += static_cast<std::int16_t>(m.u16(0x4b3ac6 + 4 * dir, 0x42f2cf));
        }
        if (!take(passable(m, -4, x, y, 1))) return;
    }
    // 0x42f317 and the bridge continuations call 0x48a684 with EAX local,
    // DX worker, BX action, CX approach or zero, stacked site, RET 4.
    if (!m.u32(0x4ba4b4, 0x42f312)) throw Unmapped{0x489144};
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x48a7d9);
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
    // 0x48a851 -> 0x48affe: all extension orders are below 0x57.
    // The seated worker keeps the completed tile but skips the next order.
    if (m.u8(t + 18, 0x48a847) & 32) return;
    take(flag_op(m, t + 16, 0x60000, 2));
    if (state == 73) {
        m.w8(t + 37, 0, 0x48d01e);
        if (m.u8(u + 21, 0x48d024) != state) m.w8(t + 8, 0, 0x48d030);
    }
    move_to_cell(id, state, x, y, approach);
}

// 0x42f364, AX worker, EDX position, RET. States 73 through 80 after event 29.
void MainMenu::finish_cell_action(unsigned id, unsigned t, unsigned u, unsigned state) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    if (!(m.u8(t + 23, 0x42f39c) & 32)) return;
    take(flag_op(m, t + 20, 0x20000000, 2));
    constexpr unsigned types[] = {0, 0, 1, 2, 4, 3, 1, 0};
    constexpr unsigned sprites[] = {0x800100af, 0x800100b5, 0x800100b7, 0x800100b6,
                                    0x80010109, 0x80010108, 0x8001006b, 0x8001006a};
    const auto subtype = types[state - 73];
    const unsigned kind = state == 73 ? 4 : state >= 79 ? 8 : 5;
    unsigned x, y;
    if (state == 73 || state >= 77) {
        const auto cell = m.u16(t + 25, 0x42f4c1);
        x = cell % 192;
        y = cell / 192;
    } else {
        const auto direction = 0x4b3ac4 + 4 * m.u8(u + 20, 0x42f492);
        x = static_cast<std::uint16_t>(m.u16(t + 4, 0x42f499) + m.u16(direction, 0x42f4a0));
        y = static_cast<std::uint16_t>(m.u16(t + 6, 0x42f4ae) + m.u16(direction + 2, 0x42f4b5));
    }
    if (state == 73 && !bridge_in_reach(m, id, t, x, y)) {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        return;
    }
    if (state != 74) refresh_contact(id);
    auto previous = take(thing_at(m, 5, x, y));

    // 0x426b34, AL subtype, DL kind, BX initial word, plain RET.
    const auto made = take(new_thing(m, kind));
    const auto owner = m.u8(t + 24, 0x42f72d);
    if (!made) {
        // Both 0x42f74c and 0x42fbbf fall through to the previous
        // tile check with DI zero. Only the former also clears the order.
        resource_message(0x80000448, 160);
    } else {
        const auto record = 0x5044a0 + 124 * made;
        m.w8(record, subtype, 0x426b56);
        m.w16(record + 25, state == 73 ? 50 : state == 74 ? id : state <= 76 ? 60 : 0, 0x426b5d);
        m.w16(record + 6, y, 0x42f705);
        m.w16(record + 4, x, 0x42f70f);
        m.w32(record + 10, sprites[state - 73], 0x42f716);
        m.w8(record + 24, owner, 0x42f737);
        if (kind == 4) {
            m.w8(record + 8, take(bridge_frame(m, x, y)), 0x42f5fa);
            // 0x42f60b..0x42f655 link down each column before checking traps.
            for (unsigned i = 0; i < 4; ++i) take(link(m, maps, made, x + i / 2, y + i % 2));
            for (unsigned i = 1; i < 4 && !previous; ++i)
                previous = take(thing_at(m, 5, x + i / 2, y + i % 2));
        } else {
            if (kind == 8) {
                const auto slot = 0x4ea7a0 + 120 * m.u16(record + 2, 0x42faad);
                m.w8(slot + 28, subtype ? 15 : 5, 0x42facf);
                m.w16(slot + 16, 80, 0x42fad9);
            }
            take(link(m, maps, made, x, y));
        }
        if (kind == 5 && state != 74) {
            m.w8(record + 8, connected_frame(m, x, y, subtype), 0x42f8dc);
            if (state == 76 && (m.u8(0x544194 + 257 * (owner - 1), 0x42f8f0) & 8)) m.w32(u + 97, 0, 0x42f910);
        }
    }
    if (state == 74) m.w32(u + 97, 0, 0x42f77f);
    if (previous) {
        const auto old = 0x5044a0 + previous * 124;
        if (!m.u8(old, 0x42fbf3) && m.u8(old + 24, 0x42fc0b) != owner && !m.u8(old + 8, 0x42fc19)) {
            // DI holds the newly linked tile. SI is the worker checked after the call.
            trigger_trap(previous, made);
            const auto after = m.u8(u + 21, 0x42fc44);
            if (after == 2 || after == 3) return;
        }
    }
    take(set_unit_state(m, id, 0));
    // 0x42fc76, 0x42fe3b and 0x42fedb test DI only for 73, 78
    // and 76. States 77 and 75 can extend even after allocation fails.
    if ((state == 73 && made) || state == 77 || (state == 78 && made) ||
        ((state == 75 || (state == 76 && made)) && !(m.u8(0x544194 + 257 * (owner - 1), 0x42fefd) & 8)))
        extend_cell_action(id, made, state, x, y);
    take(flag_op(m, u + 35, 0x1000, 2));
}

namespace {
// 0x436acc, AX worker, DX kind, BX subtype, ECX price table, RET.
void start_cell_action(Memory& m, unsigned id, unsigned t, unsigned table) {
    // The occupancy test uses T+25 even when it differs from the order cell.
    const auto cell = m.u16(t + 25, 0x436aeb);
    const int x = cell % 192, y = cell / 192;
    bool valid = true;
    if (table == 0x4b629c) valid = bridge_in_reach(m, id, t, x, y);
    else if (table == 0x4b62e2 || table == 0x4b62d8) valid = take(passable(m, -4, x, y, 1));
    else if (table == 0x4b62c4 || table == 0x4b62ce) valid = take(tile_site(m, x, y));
    else if (const auto old = take(thing_at(m, 5, x, y)))
        valid = take(passable(m, -4, x, y, 1)) && m.u8(0x5044a0 + 124 * old, 0x436c3d);
    const auto owner = m.u8(t + 24, 0x436c68);
    if (valid) {
        const auto price = static_cast<std::int16_t>(m.u16(table + 2 * take(race_of(m, id)), 0x436c73));
        valid = take(pay_cost(m, price, 0, owner));
    }
    if (!valid) {
        take(set_unit_state(m, id, 0));
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x436d02);
        take(flag_op(m, u + 35, 0x1000, 2));
        m.w16(u + 2, 0, 0x436d3c);
        return;
    }
    take(cancel_events(m, id, 29));
    take(flag_op(m, t + 20, 0x20000000, 2));
    const auto delay = m.u8(0x4b2660, 0x436ca6) ? 1 :
        m.u16(0x4b269e + 2 * static_cast<std::int16_t>(m.u16(table + 8, 0x436caf)), 0x436cb5);
    take(add_event(m, id, delay, 29, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

// 0x437368, state 7 without a stored resource position.
bool start_gathering(Memory& m, unsigned id, unsigned t, unsigned u, unsigned here, bool cliff) {
    if (m.u8(u + 36, 0x437385) & 4) return true;  // 0x4379eb
    if (m.u16(u + 22, 0x437393) && m.u16(u + 24, 0x43739a)) {
        // 0x43749d and 0x437657 both stop a worker with two items.
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        return true;
    }
    if (!face_ground(m, u, here, cliff)) return false;
    if (m.u16(u + 14, 0x4373cd) == 192) {
        m.w16(u + 14, here >> 16, 0x4373d9);
        m.w16(u + 12, here, 0x4373e0);
        m.w8(u + 88, m.u8(u + 20, 0x4373fc), 0x437403);
    }
    // 0x4375af stores the cliff search center even when already initialized.
    if (cliff) {
        m.w16(u + 14, here >> 16, 0x4375b3);
        m.w16(u + 12, here, 0x4375c2);
    }
    schedule_gathering(m, id, t, cliff);
    return true;
}

// 0x431a44 also runs when both inventory slots are full or item creation failed.
enum class GatherStep { done, search, deliver };
GatherStep finish_gathering(Memory& m, unsigned id, unsigned t, unsigned u, unsigned here, int x, int y, bool cliff) {
    const auto cell = 192 * y + x;
    // 0x42a3a8, AX x, DX y, RET. Recheck the four fine cells.
    const auto coarse = 0x544d10 + 4 * (3 * (y / 2) + x / 64);
    const auto mask = m.u32(0x4b3bac + 4 * ((x / 2) & 31), 0x42a3f6);
    const auto word = m.u32(coarse, 0x42a3fd);
    m.w32(coarse, take(coarse_open(m, x / 2, y / 2)) ? word | mask : word & ~mask, 0x42a3fd);
    const auto map = 0x57cd90 + cell / 8;
    m.w8(map, m.u8(map, 0x431b14) | m.u8(0x4b48b4 + cell % 8, 0x431b0a), 0x431b14);

    if (m.u16(u + 22, 0x431b1e)) {
        const auto subtype = m.u8(t, 0x431b2b);
        const auto category = m.u8(0x4b3c38 + 32 * subtype, 0x431b34);
        if ((category != 2 && category != 3 && subtype != 57 && subtype != 32) ||
            m.u16(u + 24, 0x431b65)) return GatherStep::deliver;
    }
    if (m.u8(u + 38, 0x431c58) & 2) {
        take(flag_op(m, u + 35, 0x2000000, 2));
        return GatherStep::done;
    }
    if (!face_ground(m, u, here, cliff)) return GatherStep::search;
    schedule_gathering(m, id, t, cliff);
    return GatherStep::done;
}

// 0x4238d0, AX thing, DX x, BX y, RET. Scan rows before columns.
bool nearby_thing(const Memory& m, unsigned target, unsigned here) {
    const int x = here & 65535, y = here >> 16;
    for (int row = y - 1; row <= y + 1; ++row) {
        if (row < 0 || row >= 192) continue;
        for (int col = x - 1; col <= x + 1; ++col)
            if (col >= 0 && col < 192 && take(in_cell(m, target, col, row))) return true;
    }
    return false;
}

// 0x437b7c, EAX thing and DX id, plain RET.
template<class Arrive, class Cast>
void walk_tick(MainMenu& menu, Heap& heap, WatcomRand& rng, std::span<std::uint8_t> maps, unsigned t, unsigned u, unsigned id,
               MainMenu::AiTrace* trace, Arrive arrive, Cast cast) {
    auto& m = menu.memory;
    // A hit can reveal the unit between its update and this call.
    unsigned state = m.u8(u + 21, 0x437bf5);
    if (trace) trace->walks.push_back({t, id, state});
    if (state == 2 || state == 3) return;
    if (m.u8(u + 0x25, 0x437c0d) & 32) {
        const auto facing = m.u8(u + 20, 0x437c18);
        const auto turn = rng.next() % 100 <= 25 ? 7 : 1;
        m.w8(u + 20, (facing + turn) % 8, 0x437c74);
        take(stow_unit(m, maps, id));
        return;
    }
    m.w8(t + 0x25, 0, 0x437c8b);
    const bool exiting = state == 4;
    if (exiting && !m.u8(t + 9, 0x437c8e)) {
        if (m.u8(t + 22, 0x437cb1) & 32) {
            take(flag_op(m, t + 20, 0x200000, 2));
            take(flag_op(m, u + 35, 0x1000, 2));
            take(set_unit_state(m, id, 0));
            take(stow_unit(m, maps, id));
            m.w16(u + 2, 0, 0x437d1c);
        } else {
            route_from_exit(m, heap, rng, maps, trace, id, m.u16(u + 2, 0x437d45));
            take(cancel_events(m, id, 0));
            take(flag_op(m, t + 20, 1, 2));
        }
    }
    const auto phase = m.u8(t + 9, 0x437fcb);
    // 0x437ca2 only distinguishes state 4. Other states rejoin
    // the step at 0x437faf and dispatch after the route runs out.
    const auto here = m.u32(t + 4, 0x42421c);
    if (!exiting && !phase) {
        if (state >= 50 && state <= 69) {
            cast(state);  // 0x43803d runs before the waypoint read.
            state = m.u8(u + 21, 0x438066);
        }
        const auto step = m.u32(u + 4, 0x42e09e);
        if (!step) {
            // State 6 reaches 0x436ea0 -> 0x4379eb and returns 1 after the common stop.
            if (!state && (m.u8(t + 18, 0x438070) & 2)) return menu.resume_waypoints(id);
            take(stow_unit(m, maps, id));
            m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x437bc3), 0x4380b7), 0x4380be);
            // 0x4380cf -> 0x436d4c, states 1 and 0x72 call 0x43457c at 0x436eb8.
            state = m.u8(u + 21, 0x436d5b);
            if ((state == 7 || state == 8) && !start_gathering(m, id, t, u, here, state == 8)) arrive(state, here);
            if (state == 49 || state == 105 || state == 106) arrive(state, here);
            if (state == 1 || state == 0x72 || state == 9 || (state >= 11 && state <= 16) || (state >= 70 && state <= 80) || state == 0x6f || state == 0x70)
                arrive(state, here);
            return;
        }
        const auto target = m.u32(step, 0x42e0a8);
        const auto end = m.u32(u + 8, 0x423984);
        if (!end) throw Unmapped{0x42398e};
        const auto goal = m.u32(end, 0x423995);
        // 0x423950, EAX position pointer, DX thing, EBX state, RET.
        // An occupied adjacent goal returns at 0x423abc before the state 7/8 facing checks.
        const auto adjacent = [](unsigned a, unsigned b) {
            const int delta = static_cast<std::int16_t>(a) - static_cast<std::int16_t>(b);
            return delta >= -1 && delta <= 1;
        };
        bool reached = false;
        bool waypoint = here == target || here == goal;
        if (state >= 74 && state <= 80) {
            // 0x4239e4 bypasses the occupancy check for tile orders.
            reached = adjacent(here, goal) && adjacent(here >> 16, goal >> 16);
            if (reached) m.w8(u + 20, direction_to(here, goal), 0x423c22);
        } else if (state == 7 || state == 8 || state == 9 || state == 17 || state == 49) {
            const auto cell = (goal >> 16) * 192 + (goal & 65535);
            const bool close = adjacent(here, goal) && adjacent(here >> 16, goal >> 16);
            if (m.u16(0x4f1f28 + 2 * cell, 0x423a27) & 0x7ff) {
                const auto house = m.u16(u + 2, 0x423a57);
                reached = house ? nearby_thing(m, house, here) : close;
                if (!house && !close && (state == 9 || state == 49)) {
                    // 0x423ae2 keeps AX zero for the second proximity test.
                    // A miss returns zero at 0x42398e even on a head match.
                    waypoint = false;
                    reached = nearby_thing(m, house, here);
                    if (reached) m.w8(u + 20, direction_to(here, goal), 0x423b22);
                }
            } else if (((state == 7 || state == 17) && close) || (state == 8 && here == goal)) {
                reached = true;
                m.w8(u + 20, direction_to(here, goal), state == 8 ? 0x423c6f : 0x423c22);
            }
        }
        if (reached || waypoint) {
            pop_waypoint(m, heap, maps, id, u, step, target, goal, trace);
            return;
        }
        m.w8(u + 20, direction_to(here, target), 0x438146);
    }
    // 0x4233f0 uses fixed periods for the look-ahead, not the
    // signed speed index used by 0x438b14 to advance the phase.
    const auto speed = m.u8(u + 0x59, 0x423439);
    // Order 11 can enter with a vehicle. Both helpers dispatch on
    // thing kind, but 0x4388f4 still reads DL from the unit slot.
    const bool vehicle = m.u8(t + 1, 0x423404) == 3;
    const unsigned period = vehicle ? 2 : walk_period(speed);
    const bool cross = (exiting || phase) && (phase + 1u) % period ==
        (vehicle ? m.u8(0x4b3abc + m.u8(u + 20, 0x4388f4), 0x4233da) : direction_frame(m, u));
    if ((!exiting && !phase) || cross) {
        const auto dir = m.u8(u + 20, 0x438927);
        const auto x = static_cast<std::int16_t>(here + m.u16(0x4b3ac4 + 4 * dir, 0x438151));
        const auto y = static_cast<std::int16_t>((here >> 16) + m.u16(0x4b3ac6 + 4 * dir, 0x438159));
        if (!take(passable(m, id, x, y, 0))) {
            if (!cross && state == 6) {
                // 0x438237 -> 0x437b30, AX = U+2, plain RET. The target
                // word indexes the car array directly, without a thing lookup.
                const auto seats = 0x4e980c + 40 * m.u16(u + 2, 0x438233);
                unsigned offset = 0;
                while (offset < 8 && m.u16(seats + offset, 0x437b67)) offset += 2;
                if (offset == 8) {
                    take(stow_unit(m, maps, id));
                    m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x437bc3), 0x438261), 0x438269);
                    take(set_unit_state(m, id, 0));
                    take(flag_op(m, u + 35, 0x1000, 2));
                    return;
                }
            }
            if (!cross) return blocked_step(m, heap, maps, t, u, id, x, y, trace);
            // 0x438a06 copies 23 dwords from 0x42afd0 and indexes by speed - 4.
            if (speed < 4 || speed > 26) throw Unmapped{0x438a38};
            const unsigned row = speed < 6 ? 1 : speed < 8 ? 2 : speed < 10 ? 3 : 4;
            m.w8(t + 9, m.u8(0x4b39f4 + 32 * row + 4 * dir, 0x438a5b) + 1, 0x438a7e);
            m.w8(u + 20, (dir + 4) % 8, 0x438a8b);
            return;
        }
        if (!cross) return advance_first_phase(m, t, u);
        advance_walk(m, t, u);  // 0x438973
        menu.step_unit(id, here, x, y);
    } else if ((m.u8(t + 16, 0x438a9d) & 2) && !(m.u8(u + 37, 0x438ac0) & 32)) {
        advance_walk(m, t, u);
    }
}
}  // namespace

// 0x48ccdf, local commands 7 and 8. An adjacent worker enters
// 0x436d4c directly, bypassing both the route and resource reset.
void MainMenu::gather_order(unsigned id, unsigned t, unsigned u, unsigned command, int col, int row) {
    auto& m = memory;
    const auto state = m.u8(u + 21, 0x48ce03);
    const auto sub = m.u8(t, 0x48ccec);
    const auto category = m.u8(0x4b3c38 + 32 * sub, 0x48ccfb);
    if (category != 2 && category != 3 && sub != 57 && sub != 32) {
        command = 0;
    } else {
        const int dx = static_cast<std::int16_t>(m.u16(t + 4, 0x48cd5e)) - col;
        const int dy = static_cast<std::int16_t>(m.u16(t + 6, 0x48cd72)) - row;
        if ((dx || dy) && std::abs(dx) <= 1 && std::abs(dy) <= 1) {
            take(set_unit_state(m, id, command));
            const auto here = m.u32(t + 4, 0x48cdc4);
            m.w8(u + 20, direction_to(here, col | (row << 16)), 0x48cdbd);
            if (!start_gathering(m, id, t, u, here, command == 8))
                search_ground(id, here, command == 8 ? 2 : 1);
            if (m.u8(u + 21, 0x48cdd4) != command) m.w8(t + 8, 0, 0x48cddf);
            return;
        }
    }
    m.w32(u + 12, 0x00c000c0, 0x48cdee);
    m.w8(t + 37, 0, 0x48cdfd);
    if (state != command) m.w8(t + 8, 0, 0x48ce13);
    if (command) take(flag_op(m, t + 16, 0x60000, 2));
    move_to_cell(id, command, col, row);
}

// 0x430716, stationary states 2 and 3.
void MainMenu::tick_unit_death(unsigned t, unsigned id, unsigned state) {
    auto& m = memory;
    const auto subtype = m.u8(t, 0x430753);
    if (state == 2 && subtype == 2) {
        const auto phase = static_cast<std::uint8_t>(m.u8(t + 8, 0x43075a) - 1);
        m.w8(t + 8, phase, 0x43075f);
        if (!phase || phase > 250) remove_unit(id);
        return;
    }
    take(advance_unit_frame(m, t));
    if (m.u8(t + 8, 0x4307ba) != (state == 2 && subtype == 6 ? 2 : 3)) return;
    if (state == 3) remove_unit(id);
    else {
        take(set_unit_state(m, id, 3));
        m.w8(t + 8, 0, 0x4307d2);
    }
}

// 0x43f193 -> 0x4995ac -> 0x496ba0, AX id, plain RET. The dispatch
// reads the vehicle order but 0x496ba0 indexes the unit table.
void MainMenu::vehicle_fixed_order(unsigned t, unsigned id) {
    auto& m = memory;
    if (m.u8(t + 16, 0x4995c5) & 4) return;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x496bd4);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    if (!(m.u8(t + 16, 0x496bc9) & 2) && !(m.u8(u + 37, 0x496be2) & 32))
        take(fixed_order(m, heap, maps, t, u, id, m.u8(u + 21, 0x496c5b)));
    if (m.u8(t + 16, 0x496d75) & 2) {
        if (m.u8(t + 20, 0x496d7e) & 2) return;
        walk_tick(*this, heap, rng, maps, t, u, id, ai_trace,
                  [&](unsigned state, unsigned) {
                      // 0x436eb8 passes the vehicle pointer and ID, even
                      // though the dispatch state came from the unit slot.
                      if (state == 1 || state == 0x72) follow_target(t, id);
                      else throw Unmapped{0x436d4c};
                  },
                  [&](unsigned spell) { cast_unit_spell(id, t, u, spell); });
    } else if ((id & 3) == (m.u32(0x542530, 0x496d98) & 3) && !(m.u8(u + 37, 0x496db4) & 32)) {
        take(tick_stationary(t, id));
    }
}

// 0x43c0ac, AL subtype, DL column, BL row, CL initial HP, stack owner,
// RET 4. Both 0x4367ad and 0x48ae3f pass zero HP and owner.
unsigned MainMenu::place_vehicle(unsigned subtype, int x, int y) {
    auto& m = memory;
    const auto id = take(new_thing(m, 3));
    const auto t = 0x5044a0 + 124 * id;
    m.w8(t, subtype, 0x43c0dc);
    m.w8(t + 8, 2, 0x43c0e3);
    m.w16(t + 6, y, 0x43c107);
    m.w16(t + 4, x, 0x43c10f);
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    for (int col = x; col < x + 2; ++col)
        for (int row = y; row < y + 2; ++row)
            take(link(m, maps, id, col, row));
    m.w8(t + 24, 0, 0x43c16e);
    m.w8(0x4e9815 + 40 * m.u16(t + 2, 0x43c176), 0, 0x43c18e);
    for (int col = x; col < x + 2; ++col) {
        for (int row = y; row < y + 2; ++row) {
            const auto tile = take(thing_at(m, 5, col, row));
            if (!tile) continue;
            const auto a = 0x5044a0 + 124 * tile;
            if (!m.u8(a, 0x43c21d) && m.u8(a + 24, 0x43c226) && !m.u8(a + 8, 0x43c232))
                trigger_trap(tile, 0);
        }
    }
    return id;
}

// 0x48a684 local command 101, EAX nonzero, DX subtype, BX command,
// CX unused, one stack dword (low word is the cell), RET 4.
void MainMenu::place_vehicle_command(std::uint16_t subtype, std::uint16_t cell) {
    auto& m = memory;
    // The call at 0x48ae3f passes AL, but the sprite lookup uses all of DX.
    const auto id = place_vehicle(static_cast<std::uint8_t>(subtype),
                                  static_cast<std::uint8_t>(cell % 192),
                                  static_cast<std::uint8_t>(cell / 192));
    const auto t = 0x5044a0 + 124 * id;
    m.w8(t + 8, 0, 0x48ae54);
    const auto slot = m.u16(t + 2, 0x48ae69);
    m.w8(0x4e9815 + 40 * slot, 1, 0x48ae7a);
    m.w32(t + 10, m.u32(0x4b4808 + 28 * subtype, 0x48ae9e), 0x48aea5);
}

namespace {
int vehicle_delay(const Memory& m, unsigned type, bool first) {
    int delay = 1;
    if (!m.u8(0x4b2660, first ? 0x43682f : 0x42e9cb)) {
        const auto index = m.u8(type + 16, first ? 0x43684b : 0x42e9d6);
        delay = static_cast<std::int16_t>(m.u16(0x4b269e + 2 * index, first ? 0x43684e : 0x42e9d9)) / 2;
        if (!first) delay /= m.u16(type, 0x42e9ec);
        delay = std::max(1, delay);
    }
    return delay;
}

void vehicle_event(Memory& m, unsigned id, unsigned t, unsigned type, bool first) {
    take(cancel_events(m, id, 16));
    take(flag_op(m, t + 20, 0x10000, 2));
    if (!type) return;
    const auto delay = vehicle_delay(m, type, first);
    take(add_event(m, id, delay, 16, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

void schedule_repair(Memory& m, unsigned id, unsigned t, bool car, unsigned type) {
    take(cancel_events(m, id, 20));
    take(flag_op(m, t + 20, 0x100000, 2));
    const auto delay = car ? vehicle_delay(m, type, false) : construction_delay(m, type);
    take(add_event(m, id, delay, 20, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
}

// 0x436950 on arrival and 0x42edd0 on stationary ticks.
void repair(Memory& m, std::span<std::uint8_t> maps, unsigned id, unsigned t, unsigned u,
            unsigned here, bool arriving, auto advance, auto message) {
    const auto target = m.u16(u + 2, 0x4377c1);
    const auto h = 0x5044a0 + 124 * target;
    const auto dir = direction_to(here, m.u32(h + 4, 0x4377c1));
    m.w8(u + 20, dir, arriving ? 0x4377c1 : 0x432e1e);
    const auto stop = [&] {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
    };
    const bool car = m.u8(h + 1, 0x436950) == 3;
    const auto subtype = m.u8(h, 0x436950);
    const auto type = car ? 0x4b4804 + 28 * subtype : 0x4b5e4c + 24 * subtype;
    if (arriving) {
        const auto d = 0x4b3ac4 + 4 * dir;
        const auto x = (here + m.u16(d, 0x436950)) & 255;
        const auto y = ((here >> 16) + m.u16(d + 2, 0x436950)) & 255;
        take(stow_unit(m, maps, id));
        if (!take(in_cell(m, target, x, y))) return stop();
    } else {
        advance();
        if (!(m.u32(t + 20, 0x42edf3) & 0x100000)) return;
        take(flag_op(m, t + 20, 0x100000, 2));
        stop();
        if (!nearby_thing(m, target, m.u32(t + 4, 0x42ee95))) return;
        const auto owner = m.u8(t + 24, 0x42eebc);
        const auto cost = static_cast<std::int16_t>(m.u16(0x4b6292 + 2 * take(race_of(m, id)), 0x42eebc));
        if (!take(pay_cost(m, cost, 0, owner, message))) return;
        const auto index = m.u16(h + 2, 0x42edd0);
        if (car) {
            const auto c = 0x4e9800 + 40 * index;
            if (!m.u8(c + 21, 0x42edd0)) m.w8(h + 8, 2, 0x42edd0);
            if (change_vehicle_hp(m, h, c, type, 2)) return;
        } else {
            const auto slot = 0x503f28 + 7 * index;
            if (!m.u16(slot + 2, 0x42edd0)) {
                take(cancel_events(m, target, 10));
                take(flag_op(m, h + 20, 0x400, 2));
                const auto old = m.u8(h + 24, 0x42ef47);
                if (owner != old) take(transfer_house(m, target, old - 1, owner - 1));
                m.w8(h + 24, owner, 0x42ef86);
                restore_house(m, id, h, owner, type, true);
            }
            if (change_house_hp(m, maps, h, slot, type, 2)) return;
        }
    }
    schedule_repair(m, id, t, car, type);
    if (!arriving) take(set_unit_state(m, id, 49));
}

}  // namespace

// 0x436568, AX worker, DX subtype, EBX position (replaced by thing +25), RET.
void MainMenu::start_vehicle(unsigned id, unsigned t, unsigned u, unsigned subtype) {
    auto& m = memory;
    const int cell = m.u16(t + 25, 0x436586), x = cell % 192, y = cell / 192;
    const auto reset = [&] {
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
    };
    const int dx = x - static_cast<std::int16_t>(m.u16(t + 4, 0x436643));
    const int dy = y - static_cast<std::int16_t>(m.u16(t + 6, 0x43665b));
    if (!take(footprint_open(m, subtype == 1 ? -5 : -1, x, y, 0)) ||
        (dx ? dy || std::abs(dx) > 2 : std::abs(dy) > 2)) {
        reset();
        return;
    }
    const auto type = 0x4b4804 + 28 * subtype;
    const auto price = m.u16(type + 8 + 2 * take(race_of(m, id)), 0x436771);
    const auto owner = m.u8(t + 24, 0x43675a);
    const bool paid = take(pay_cost(m, price, 0, owner, [this](unsigned msg) { resource_message(msg, 160); }));
    const auto vehicle = paid ? place_vehicle(subtype, x, y) : 0;
    if (!vehicle) {
        if (paid) resource_message(0x80000448, 160);
        reset();
        vehicle_event(m, id, t, 0, true);
        return;
    }
    const auto a = 0x5044a0 + 124 * vehicle;
    m.w8(a + 8, 20, 0x4367e9);
    const auto count = 0x54413b + 257 * (m.u8(t + 24, 0x4367ed) - 1) + subtype;
    m.w8(count, m.u8(count, 0x436801) + 1, 0x436801);
    m.w32(a + 10, m.u32(type + 4, 0x436807), 0x436812);
    vehicle_event(m, id, t, type, true);
    m.w16(u + 2, vehicle, 0x4368a7);
    m.w8(u + 20, direction_to(m.u32(t + 4, 0x4368cd), m.u32(a + 4, 0x4368cd)), 0x4368e4);
}

// 0x42ff60, AX worker, DX state, BX subtype, ECX worker pointer, RET.
void MainMenu::build_vehicle(unsigned id, unsigned t, unsigned u) {
    auto& m = memory;
    refresh_contact(id);
    if (!(m.u8(t + 22, 0x42ff85) & 1)) return;
    const auto vehicle = m.u16(u + 2, 0x42ffa2);
    if (!vehicle) return;
    if (nearby_thing(m, vehicle, m.u32(t + 4, 0x42ffea))) {
        const auto a = 0x5044a0 + 124 * vehicle;
        const auto c = 0x4e9800 + 40 * m.u16(a + 2, 0x430000);
        const auto type = 0x4b4804 + 28 * m.u8(a, 0x430057);
        if (!m.u8(c + 21, 0x430010)) m.w8(a + 8, 2, 0x43001a);
        if (!change_vehicle_hp(m, a, c, type, 2)) {
            if (m.u8(a + 24, 0x430044) != m.u8(0x4b342c, 0x43003e)) m.w8(a + 8, 0, 0x43004d);
            vehicle_event(m, id, t, type, false);
            return;
        }
    }
    take(set_unit_state(m, id, 0));
    take(flag_op(m, u + 35, 0x1000, 2));
    vehicle_event(m, id, t, 0, false);
}

// Both pass-map refreshes run before the word coordinates change.
void commit_step(Memory& m, std::span<std::uint8_t> maps, unsigned t, unsigned id,
                 unsigned here, int x, int y) {
    take(unlink(m, maps, id, here, here >> 16));
    take(link(m, maps, id, x, y));
    m.w16(t + 4, x, 0x426db2);
    m.w16(t + 6, y, 0x426dbe);
}

// 0x42e140, AX id, EDX source pair, EBX destination pair, plain RET.
void MainMenu::step_unit(unsigned id, unsigned here, int x, int y) {
    const auto t = 0x5044a0 + 124 * id;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    commit_step(memory, maps, t, id, here, x, y);
    if (!(memory.u8(t + 17, 0x42e183) & 4)) return;
    // 0x42ac04 skips AX. The caller passes 255, so all twelve slots
    // participate, including the four beyond the 0x42aa64 reset.
    const auto col = std::uint16_t(std::int16_t(x) / 2);
    const auto row = std::uint16_t(std::int16_t(y) / 2);
    for (int player = 0; player < 12; ++player) {
        if (!spell_mask(memory, player, 5, col, row)) continue;
        begin_death(id, false);
        remove_unit(id);
        return;
    }
}

// Install a single waypoint with 0x42da38, AX thing, EDX list, plain RET.
void MainMenu::start_unit_route(unsigned id, unsigned destination) {
    auto& m = memory;
    const auto unit = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * id, 0);
    m.w32(unit + 84, destination, 0);
    const auto point = take(calloc_41056c(m, heap, 12));
    m.w32(point, destination, 0);
    replace_route(m, heap, unit, point);
}

// 0x45dc20, EAX thing, DX id, plain RET.
void MainMenu::tick_type_eight(unsigned id, unsigned t) {
    auto& m = memory;
    const auto subtype = m.u8(t, 0x45dd07);
    if (m.u8(t + 21, 0x45dc28) & 1) {
        if (subtype != 8 && subtype != 9) throw Unmapped{0x45dc32};
        take(flag_op(m, t + 20, 0x100, 2));
        const unsigned delay = 16 * (1 + rng.next() % 10);
        take(add_event(m, id, delay, 8, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        const auto slot = m.u16(t + 2, 0x45dc7b);
        take(flag_op(m, 0x4ea7a0 + 120 * slot + 35, 0x40000, 3));
        unit_sound(t, false, subtype == 8 ? 0x8002008e : 0x8002008f);
    }
    const auto moving = m.u8(t + 16, 0x45dcbe) & 2;
    const auto unit = 0x4ea7a0 + 120 * m.u16(t + 2, 0x45dd44);
    if (subtype <= 1 && !moving) {
        const auto state = m.u8(unit + 21, 0x45ddfd);
        // 0x45de04, jump table at 0x45dcec. 0x45d7d4 takes EAX thing,
        // plain RET. The first increment wraps as a byte before comparison.
        if (state != 1 && state != 2 && state != 3 && state != 5) return;
        const auto next = static_cast<std::uint8_t>(m.u8(t + 8, 0x45d852) + 1);
        if (m.u8(t + 20, 0x45d7ff) & 2) {
            m.w8(t + 8, next % 2, 0x45d81d);
            return;
        }
        if (state == 5) {
            take(set_unit_state(m, id, 2));
            return;
        }
        const unsigned limit = state == 1 ? 9 : state == 2 ? (subtype ? 7 : 5) : 3;
        const unsigned frame = next >= limit ? limit : next + 1u;
        m.w8(t + 8, frame, 0x45d872);
        if (frame != limit) return;
        if (state == 1) {
            m.w8(t + 8, 0, 0x45de3a);
            m.w32(t + 10, 0x8001006c + subtype, 0x45de3f);
            take(set_unit_state(m, id, subtype ? 4 : 2));
            take(flag_op(m, t + 16, 2, 1));
            return;
        }
        if (state == 2) {
            m.w8(t + 8, 0, 0x45deb1);
            m.w32(t + 10, 0x8001006e + subtype, 0x45deb6);
            take(set_unit_state(m, id, 3));
            unit_sound(t, false, 0x8002006f + subtype);
            return;
        }

        // 0x45df5c, AX id, plain RET. Hit the center list, then visit it
        // again in the column-major square. Read each link after apply_hit.
        const auto pos = take(thing_position(m, id));
        const int x = static_cast<std::int16_t>(pos), y = static_cast<std::int16_t>(pos >> 16);
        const auto hit_cell = [&](int col, int row, bool center) {
            const unsigned cell = 0x4f1f28 + 384 * row + 2 * col;
            for (unsigned target = m.u16(cell, 0x45e091) & 0x7ff; target;
                 target = m.u16(0x5044ae + 124 * target, 0x45e0f7)) {
                if (target == id) continue;
                const int lo = subtype ? 1 : 10, hi = subtype ? (center ? 12 : 5) : 50;
                const int change = -(lo + 1 + static_cast<int>(rng.next()) % (hi - lo));
                apply_hit(id, target, center ? change : change / 2, true);
            }
        };
        hit_cell(x, y, true);
        for (int col = std::max(0, x - 2); col <= std::min(191, x + 2); ++col)
            for (int row = std::max(0, y - 2); row <= std::min(191, y + 2); ++row)
                hit_cell(col, row, false);
        remove_unit(id);
        return;
    }
    if (subtype > 1 && subtype != 8 && subtype != 9) throw Unmapped{moving ? 0x45d90cu : 0x45dd00u};
    const auto frame = static_cast<std::int32_t>(m.u32(0x542530, 0x45dd11));
    const auto animate = [&] {
        const unsigned frames = subtype <= 1 ? 2 : 4;
        m.w8(t + 8, (m.u8(t + 8, 0x45d7ed) + 1) % frames, 0x45d904);
    };
    if (moving) {
        // 0x45d90c, EAX thing, DX id, EBX frame. Only 8 and 9 draw a divisor.
        if (subtype >= 8 && frame % static_cast<int>(rng.next() % 4 + 1) == 0) return animate();
        const auto phase = m.u8(t + 9, 0x45d95e);
        const auto advance = [&] {
            animate();
            m.w8(t + 9, (phase + 1) & 1, 0x45db88);
        };
        if (phase) return advance();
        const auto here = take(thing_position(m, id));
        const auto step = m.u32(unit + 4, 0x42e09e);
        if (!step) {
            take(flag_op(m, t + 16, 2, 2));
            if (subtype <= 1) {
                unit_sound(t, false, 0x8002006d + subtype);
                if (m.u8(unit + 21, 0x45da39) == 2) {
                    m.w8(t + 8, 2, 0x45da45);
                    return;
                }
                take(flag_op(m, t + 20, 2, 1));
                take(add_event(m, id, m.u16(0x4b26b8, 0x45da6b), 1,
                               [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                take(set_unit_state(m, id, 5));
                return;
            }
            m.w8(t + 8, m.u8(0x4b3c49 + 32 * subtype, 0x45d9cc), 0x45d9d6);
            take(set_unit_state(m, id, 0));
            take(flag_op(m, unit + 35, 0x1000, 2));
            return;
        }
        auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
        const auto target = m.u32(step, 0x42e0a8);
        if (target == here) {
            const auto goal = m.u32(m.u32(unit + 8, 0x42de6f), 0x42de90);
            return pop_waypoint(m, heap, maps, id, unit, step, target, goal, ai_trace);
        }
        const auto dir = direction_to(here, target);
        m.w8(unit + 20, dir, 0x45daf2);
        const int x = static_cast<std::int16_t>(here + m.u16(0x4b3ac4 + 4 * dir, 0x45db06));
        const int y = static_cast<std::int16_t>((here >> 16) + m.u16(0x4b3ac6 + 4 * dir, 0x45db17));
        if (m.u8(0x4b3abc + dir, 0x4233da) != 1) return advance();
        if (!take(passable(m, id, x, y, 0))) {
            m.w8(unit + 20, (dir + 4) % 8, 0x45dbc6);
            m.w8(t + 9, 4 - phase, 0x45dbd4);
            return;
        }
        advance();
        return step_unit(id, here, x, y);
    }
    if (!(frame & 1)) animate();
    if (!(m.u8(unit + 37, 0x45dd53) & 4) && rng.next() % 100 < 10) {
        // 0x430380 and 0x4304d4, AX id, plain RET. Scan the inclusive -2 through +3 square in row order.
        const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x4303c7));
        const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x430399));
        for (int row = std::max(0, y - 2); row <= std::min(191, y + 3); ++row) {
            for (int col = std::max(0, x - 2); col <= std::min(191, x + 3); ++col) {
                auto target = thing_at(m, subtype == 9 ? 2 : 1, col, row);
                if (subtype == 8 && !target.unported && !target.value) target = thing_at(m, 3, col, row);
                if (target.unported) throw Unmapped{target.unported};
                if (!target.value) continue;
                const int lo = m.u8(0x4b3d3c, 0x430420), hi = m.u8(0x4b3d3d, 0x43041a);
                if (hi == lo) throw Unmapped{0x429a3a};
                const int hit = static_cast<int>(rng.next()) % (hi - lo) + 1 + lo + m.u8(0x4b3d3e, 0x430414);
                apply_hit(id, target.value, -hit, true);
            }
        }
    }
}

// 0x41c730. AX thing, EDX replace, EBX command flag, ECX one, owner and
// immediate sound flag on stack (RET 8). Scripts pass both flags clear.
void MainMenu::select_unit(unsigned id, unsigned owner, bool replace, bool play, bool command) {
    auto& m = memory;
    const unsigned t = 0x5044a0 + 124 * id;
    m.w8(0x4b264c, m.u8(0x4b264c, 0x41c74f) | 4, 0x41c761);
    const auto half = [&](unsigned addr) {
        return static_cast<std::uint16_t>(static_cast<std::int16_t>(m.u16(addr, 0x41c755)) / 2);
    };
    if (!spell_mask(m, owner, 0, half(t + 4), half(t + 6))) return;
    if (replace) {
        // 0x41c590, AX local player, plain RET.
        for (auto n = m.u16(0x4b2640, 0x41c5b1); n;) {
            const unsigned old = 0x5044a0 + 124 * n;
            take(flag_op(m, old + 16, 1, 2));
            if (m.u8(old + 24, 0x41c5ec) == owner && (m.u8(old + 16, 0x41c5fa) & 4))
                take(flag_op(m, old + 16, 4, 2));
            n = m.u16(old + 69, 0x41c628);
            m.w32(old + 67, 0, 0x41c62f);
        }
        m.w16(0x4b2640, 0, 0x41c648);
    }
    take(flag_op(m, t + 16, 1, 1));
    if (command) take(flag_op(m, t + 16, 4, 1));  // 0x41c846
    // 0x41c1bc, AX id, RET. Already linked entries are left alone.
    const auto head = m.u16(0x4b2640, 0x41c1ce);
    if (!m.u16(t + 69, 0x41c1e4) && !m.u16(t + 67, 0x41c1f9) && head != id) {
        unsigned prev = 0, count = 0;
        for (unsigned n = head; n; n = m.u16(0x5044e5 + 124 * n, 0x41c275)) {
            const auto kind = m.u8(0x5044a1 + 124 * n, 0x41c221);
            if (kind == 2 || kind == 3) ++count;
            if (n < id) prev = n;
        }
        if (count >= 16) throw Unmapped{0x41c376};
        if (prev) {
            const auto after = m.u16(0x5044e5 + 124 * prev, 0x41c2d1);
            m.w16(t + 69, after, 0x41c2d8);
            m.w16(t + 67, prev, 0x41c2df);
            m.w16(0x5044e5 + 124 * prev, id, 0x41c2e6);
            if (after) m.w16(0x5044e3 + 124 * after, id, 0x41c30b);
        } else {
            if (count) {
                m.w16(0x5044e3 + 124 * head, id, 0x41c331);
                m.w16(t + 69, head, 0x41c354);
            }
            m.w16(0x4b2640, id, 0x41c365);
        }
    }
    m.w16(0x4b274c, !replace && m.u16(0x4b274c, 0x41c881) ? 0x801 : id, 0x41c88f);
    const auto kind = m.u8(t + 1, 0x41c8b4);
    if (kind == 1) {
        // 0x41ca0a..0x41ca61. Rubble leaves the existing sound ID untouched.
        const auto h = 0x503f28 + 7 * m.u16(t + 2, 0x41ca0c);
        if (take(house_health(m, id)) != 4) {
            if (m.u16(h + 2, 0x41ca2e) < m.u16(h + 5, 0x41ca32)) {
                m.w32(0x4b2704, 0x800201e4, 0x41ca38);
            } else {
                const auto type = m.u8(t, 0x41ca44);
                m.w32(0x4b2704, 0x80020098u + (type < 24 ? type : 0), 0x41ca5c);
            }
        }
    } else if (kind == 2) {
        const auto race = take(race_of(m, id));
        unsigned resource;
        if (static_cast<std::int32_t>(race) < 0) {
            // 0x41c9a9 uses JL. Units without a race use the subtype directly.
            resource = 0x80020071u + m.u8(t, 0x41c9f8);
        } else {
            const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x41c9ab), 0x41c9b9);
            const auto sound = category == 1 ? 0 : category == 2 || category == 3 ? 2 : 1;
            resource = 0x80020191u + 3 * race + sound;
        }
        m.w32(0x4b2704, resource, 0x41ca5c);
    } else return;
    const auto resource = m.u32(0x4b2704, 0x41ca6c);
    if (!resource) return;
    if (unit_trace) unit_trace->selection_sounds.push_back({id, resource});
    if (play) {
        play_one_shot(resource);
        m.w32(0x4b2704, 0, 0x41cab5);
    }
}

// 0x45fad4, AX member and EDX argument chain, plain RET.
void MainMenu::script_move(unsigned id, unsigned args) {
    auto& m = memory;
    const unsigned t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x45fd8d);
    unsigned saved = 0;
    for (auto n = m.u16(0x4b2640, 0x45fae6); n;) {
        const auto next = m.u16(0x5044e5 + 124 * n, 0x45faf7);
        const auto node = take(calloc_41056c(m, heap, 8));
        m.w32(node, n, 0x45ea64);
        m.w32(node + 4, saved, 0x45ea68);
        saved = node;
        clear_unit_command(n);
        n = next;
    }
    select_unit(id, m.u8(t + 24, 0x45fb3b));
    m.w32(t + 67, 0, 0x45fb55);
    m.w16(0x4b2640, id, 0x45fb65);
    m.w32(0x4b2704, 0, 0x45fb6e);
    const auto first = m.u32(args, 0x45fb78);
    auto mode = m.u32(args + 8, 0x45fb7f);
    unsigned x, y;
    if (!m.u32(args + 4, 0x45fb6b)) {
        x = first;
        y = m.u32(mode, 0x45fb82);
        mode = m.u32(mode + 8, 0x45fb88);
    } else {
        x = static_cast<std::int16_t>(m.u16(first, 0x45fb90));
        y = static_cast<std::int16_t>(m.u16(first + 2, 0x45fb95));
    }
    const auto command = m.u32(mode, 0x45fba3);
    if (unit_trace) unit_trace->script_moves = {unit_trace->script_moves[0]+1, id, x, y, command};
    const auto px = 24 * (x - m.u8(0x5440e5, 0x45fbda)) + 12;
    const auto py = 24 * (y - m.u8(0x5440e4, 0x45fbc1)) + 12;
    const auto pixels = (py << 16) | (px & 0xffff);
    if (command) {
        // 0x45fd76 passes the script command in EBX and retains the group.
        script_ground_order(id, x, y, pixels, command);
    } else {
        const auto group = m.u32(t + 49, 0x45fbf0);
        if (m.u8(t + 1, 0x45fbfb) != 2) throw Unmapped{0x45fc53};
        if (m.u8(t, 0x45fc08) == 10) throw Unmapped{0x45fc11};
        if (m.u8(t, 0x45fc6d) == 7) throw Unmapped{0x45fc74};
        script_ground_order(id, x, y, pixels, std::nullopt);
        take(leave_group(m, heap, id, group));
    }
    take(flag_op(m, u + 35, 0x1000, 1));
    clear_unit_command(id);
    m.w16(0x4b2640, saved ? m.u16(saved, 0x45fdc4) : 0, 0x45fdc7);
    while (saved) {
        const auto n = saved;
        saved = m.u32(n + 4, 0x45fdf7);
        select_unit(m.u16(n, 0x45fdf0), m.u8(0x4b342c, 0x45fde8));
        m.w32(0x4b2704, 0, 0x45fe01);
        take(free_4105a8(heap, n));
    }
}

// 0x44c17c, AX house, EDX and EBX point to opposite corners, plain RET.
// 0x44c1c9..0x44c1f3 tests endpoints, including the upper limits.
bool house_in_range(const Memory& m, unsigned target, int left, int top, int right, int bottom) {
    const unsigned a = 0x5044a0 + 124 * target;
    const auto type = 0x4b5e4c + 24 * m.u8(a, 0x44c18e);
    const auto inside = [](std::int16_t start, unsigned size, std::int16_t lo, std::int16_t hi) {
        const auto end = static_cast<std::int16_t>(start + size - 1);
        return (end >= lo && end <= hi) || (start >= lo && start <= hi);
    };
    return inside(m.u16(a + 4, 0x44c1bb), m.u8(type + 8, 0x44c1b6), left, right) &&
           inside(m.u16(a + 6, 0x44c1a9), m.u8(type + 7, 0x44c1b1), top, bottom);
}

// 0x48ca80 and 0x48d6b3 -> 0x43a948, AX actor, DX target, plain RET.
Passage target_needs_route(const Memory& m, unsigned id, unsigned target) {
    const auto t = 0x5044a0 + 124 * id;
    const auto a = 0x5044a0 + 124 * target;
    const auto kind = m.u8(a + 1, 0x43a99d);
    if (kind != 1 && kind != 2) return {1, 0};
    int radius = m.u8(0x4b3c45 + 32 * m.u8(t, 0x43a961), 0x43a970);
    if (m.u8(t + 27, 0x43a975) == 6 && radius > 1) radius += 4;
    const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x43aa24));
    const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x43aa33));
    if (kind == 1) {
        // 0x43aa24..0x43aa67 passes unclipped word coordinates.
        if (!house_in_range(m, target, x - radius, y - radius, x + radius, y + radius)) return {1, 0};
    } else if (std::abs(static_cast<std::int16_t>(m.u16(a + 6, 0x43a9c9)) - y) > radius ||
               std::abs(static_cast<std::int16_t>(m.u16(a + 4, 0x43a9c9)) - x) > radius) {
        return {1, 0};
    }
    const bool route = !clear_line(m, m.u32(t + 4, 0x48ca89), m.u32(a + 4, 0x48ca89), id, target);
    return {route, 0};
}

Passage unit_target_order(Memory& m, Heap& heap, std::span<std::uint8_t> maps,
                          unsigned id, unsigned target, unsigned cell, unsigned command) {
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x48a820);
    const auto state = m.u8(u + 21, 0x48a837);
    if (!m.u32(0x4ba4b4, 0x48a69d)) return {0, 0x489144};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & 127, 0x48a7df);
    // 0x48b002 rejects 1 and 0x48a865 rejects 0x72.
    if (restricted_unit(m, t, state)) return {};
    if (m.u8(t, 0x48ca5b) >= 64) return {0, 0x48ca62};
    const auto route = target_needs_route(m, id, target);
    if (route.unported) return route;
    if (state == command && m.u16(u + 2, 0x48cab9) == target) {
        m.w16(t + 25, cell, 0x48cac6);
        return {};
    }
    if (state != command && !(m.u8(t + 20, 0x48cad2) & 2)) {
        m.w8(t + 37, 0, 0x48cadc);
        m.w8(t + 8, 0, 0x48cae0);
    }
    take(set_unit_state(m, id, command));
    m.w16(u + 2, target, 0x48d130);
    m.w16(t + 25, cell, 0x48d140);
    take(flag_op(m, t + 16, 16, 2));
    const auto from = take(thing_position(m, id));
    if (!route.value) return {};
    const unsigned to = (cell & 65535) % 192 | (((cell & 65535) / 192) << 16);
    m.w32(u + 84, to, 0x48d172);
    if (take(unit_route(m, heap, id, from, to, 0x42da38, maps)) && !(m.u8(t + 16, 0x48d19a) & 2))
        take(start_unit_move(m, maps, id));
    return {};
}

// 0x4547dc, AX subtype, EDX player pointer, plain RET.
static unsigned research_union(Memory& m, int subtype, unsigned player) {
    unsigned mask = 0;
    for (int category : {2, 3, 7, 8, 5, 6, 9, 10})
        mask |= take(available_research(m, subtype, category, player));
    return mask;
}

// 0x439492 -> 0x48a684, local command 110 (RET 4). At 0x48bae2
// AX actor, EDX unit, EBX type record, CX item -> 0x438dec (RET).
void MainMenu::pickup_item(unsigned id, unsigned item) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x48babf);
    if (!m.u32(0x4ba4b4, 0x43948d)) throw Unmapped{0x489144};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
    const auto state = m.u8(u + 21, 0x48a837);
    if (restricted_unit(m, t, state)) return;  // 0x48b012 rejects 110
    const auto a = 0x5044a0 + 124 * item;
    if (m.u8(a + 16, 0x438e0e) & 32) return;  // 0x439182
    const auto type = m.u8(a, 0x438e22);
    const auto record = 0x4b3c38 + 32 * m.u8(t, 0x48bab8);
    bool consumed = false;
    if (type == 13) {
        const auto owner = m.u8(t + 24, 0x438e3d);
        const auto p = 0x5440f8 + 257 * (owner - 1);
        const auto race = m.u8(p + 42, 0x438e5c);
        unsigned mask = 0;
        // 0x438e76, 0x438e8f, 0x438ea8 stop at the first nonempty union.
        for (int offset : {5, 4, 3}) {
            mask = research_union(m, 6 * race + offset, p);
            if (mask) break;
        }
        if (race == 3) {
            const auto extra = m.u32(0x4b66ec, 0x438ec0) || m.u32(0x4b66e8, 0x438ec9);
            mask |= (extra ? 0xc020u : 0x20u) & ~m.u32(p + 144, 0x438eb5);
        }
        if (mask) {
            consumed = true;
            grant_research(owner, mask);
        }
    } else if (type == 12 && m.u8(record + 18, 0x438f1d)) {
        // 0x455b14, AX actor, EAX success, plain RET. The first six
        // words of 0x4516d6 are overwritten in place, without swapping.
        unsigned choices[] = {0, 1, 2, 3, 4, 5};
        for (auto& choice : choices) choice = choices[rng.next() % 6];
        const auto p = 0x5440f8 + 257 * (m.u8(t + 24, 0x455b5e) - 1);
        const auto race = m.u8(p + 42, 0x455b7f);
        for (auto choice : choices) {
            const auto entry = 0x4b6314 + 54 * race + 9 * choice;
            if (!m.u16(entry, 0x455b90)) continue;
            const auto bit = m.u8(entry + 2, 0x455bb9);
            m.w8(u + 39, m.u8(u + 39, 0x455bbf) | bit, 0x455bbf);
            consumed = true;
            break;
        }
    }
    unsigned slot = 1;
    if (consumed) {
        remove_item(item);
    } else {
        if (m.u16(u + 22, 0x438f3b)) {
            const auto actor = 0x5044a0 + 124 * m.u16(u, 0x438f56);
            const auto sub = m.u8(actor, 0x438f65);
            const bool eligible = m.u8(record, 0x438f4f) == 2 || m.u8(0x4b3c38 + 32 * sub, 0x438f6e) == 3 ||
                                  sub == 57 || sub == 32 || (m.u8(u + 35, 0x438fa4) & 1);
            if (!eligible || m.u16(u + 24, 0x438fae)) {
                take(flag_op(m, a + 16, 32, 2));
                return;
            }
            slot = 2;
        }
        if (m.u8(t + 16, 0x438fd1) & 1)
            m.w8(0x4b264c, m.u8(0x4b264c, 0x438fdb) | 4, 0x438fdb);
    }
    const auto category = m.u8(record, 0x438ffd);
    const unsigned voice = category == 1 ? 0 : category == 2 || category == 3 ? 2 : 1;
    const auto side = static_cast<int>(take(race_of(m, id))) > 0 ? take(race_of(m, id)) : m.u8(0x4b342e, 0x43903f);
    unit_sound(t, false, 0x800201c1 + 3 * side + voice);
    if (consumed) return;
    m.w16(u + 20 + 2 * slot, item, 0x439077);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    take(unlink(m, maps, item, m.u8(a + 4, 0x439094), m.u8(a + 6, 0x43908e)));
    take(flag_op(m, a + 16, 32, 1));
}

// 0x4391e8, EAX thing, DX index, EBX sampled time, plain RET.
Passage MainMenu::update_unit(unsigned t, unsigned id, unsigned now) {
    if (unit_trace && !unit_trace->first[0]) unit_trace->first = {t, id, now};
    auto& m = memory;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x4391f5);
    m.w8(u + 0x5a, m.u8(u + 0x59, 0x43921c), 0x439221);
    const int adjustment = (6 - m.u8(0x4b76b5, 0x439229)) / 2;
    m.w8(u + 0x59, m.u8(u + 0x1d, 0x43923c) - adjustment, 0x439241);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    const auto race = take(race_of(m, id));
    auto owner = m.u8(t + 24, 0x439275);
    auto flags = m.u8(t + 16, 0x439283);
    if (!m.u32(0x5568a0, 0x439250) && owner == m.u8(0x4b342c, 0x43927b) && !(flags & 128)) {
        // 0x43929f -> 0x44ae44, AL column, DL row, AX type + 1 or zero, plain RET.
        const auto type = house_type(m, m.u8(t + 4, 0x439294), m.u8(t + 6, 0x43928e));
        if (type && m.u8(0x4b5e4c + 24 * (type - 1), 0x4392b8) == 1)
            m.w32(0x5568a0, 1, 0x4392c2);
    }
    auto state = m.u8(u + 0x15, 0x4392f7);
    if (m.u16(u + 16, 0x4392cc) && state != 2 && state != 3) {
        waiting_for_route(m, id, u, 0x439339);
        if (m.u8(t + 17, 0x439378) & 8) {
            const auto action = m.u32(t + 41, 0x43937e);
            if (action) {
                const auto target = m.u32(0x4b6e44 + 4 * action, 0x439391);
                const auto args = m.u32(t + 45, 0x43938c);
                if (target == 0x45fad4) {
                    script_move(id, args);
                } else if (target == 0x45fe68) {
                    take(script_action4(m, heap, id));
                } else if (target == 0x45ff98) {
                    take(script_unit_flags(m, id, args));
                } else if (target == 0x45ff34) {
                    if (unit_trace && args) {
                        const auto x = m.u32(args + 8, 0);
                        const auto y = x ? m.u32(x + 8, 0) : 0;
                        unit_trace->exit_actions.push_back({id, m.u32(args, 0), x ? m.u32(x, 0) : 0, y ? m.u32(y, 0) : 0});
                    }
                    // 0x45ff34, AX member, EDX arguments, RET. Only the
                    // member named by the first argument leaves the map.
                    if (args && m.u32(args, 0x45ff3d) == id) {
                        take(unlink(m, maps, id, m.u8(t + 4, 0x45ff5e), m.u8(t + 6, 0x45ff58)));
                        take(flag_op(m, t + 16, 0x20, 1));
                        begin_death(id, false);
                        remove_unit(id);
                    }
                } else return {0, target ? target : 0x439391};
                // Removal clears the thing index. The state and flag
                // lookup reload it, but EBP still names the old unit.
                state = m.u8(0x4ea7b5 + 120 * m.u16(t + 2, 0x4393a1), 0x4393b3);
                if (state == 2 || state == 3) return {};
            }
            take(flag_op(m, t + 16, 0x800, 2));
            m.w32(t + 41, 0, 0x4393e0);
            take(free_args(m, heap, m.u32(t + 45, 0x4393dd)));
            m.w32(t + 45, 0, 0x4393ec);
            owner = m.u8(t + 24, 0x43942e);
            flags = m.u8(t + 16, 0x43949d);
        }
        take(flag_op(m, 0x4ea7c3 + 120 * m.u16(t + 2, 0x439405), 0x800, 2));
        const bool player = owner >= 1 && owner <= 8;
        const auto traits = player ? m.u8(0x544194 + 257 * (owner - 1), 0x439465) : 0;
        const auto item = player ? take(thing_at(m, 6, m.u8(t + 4, 0x439445), m.u8(t + 6, 0x439442))) : 0;
        if (item && state != 0x55 && !(traits & 8)) pickup_item(id, item);
        m.w8(t + 17, m.u8(t + 17, 0x439497) & ~0x40, 0x4394a0);
        const auto sub = m.u8(t, 0x4394d6);
        if ((flags & 128) && state != 0x55 && ((sub >= 67 && sub <= 69) || sub == 25 || sub == 15)) {
            const int distance = nearest_effect_distance(m, t);
            if (distance <= 5) {
                m.w8(t + 17, m.u8(t + 17, 0x439521) | 0x40, 0x439529);
                if (distance <= 2) {
                    m.w8(u + 0x59, m.u8(u + 0x5a, 0x439500), 0x439503);
                    take(stow_unit(m, maps, id));
                    return {};
                }
                m.w8(u + 0x59, -(m.u8(u + 0x1d, 0x43952f) / 2), 0x43953a);
            }
        }
        if (traits & 2) {
            const auto category = m.u8(0x4b3c38 + 32 * sub, 0x439560);
            if (category != 1 && category != 4 && category != 13 && category != 12)
                m.w8(u + 0x59, m.u8(u + 0x59, 0x439576) + 2, 0x439576);
        }
        if (m.u8(t + 23, 0x43957a) & 128) {
            take(flag_op(m, t + 20, 0x80000000u, 2));
            // 0x439597 -> 0x423758, AX id, plain RET. Expire contact.
            m.w8(t + 17, m.u8(t + 17, 0x423777) & ~16, 0x423777);
            if (m.u8(u + 30, 0x42378b)) unit_sound(t, false, 0x800201ee);
            if (m.u8(t + 1, 0x4237b2) == 2 && sub == 4 && state != 2 && state != 3) {
                take(set_unit_state(m, id, 0x68));
                m.w8(t + 8, 0, 0x4237f5);
                state = m.u8(u + 21, 0x43959c);
            }
            if ((m.u8(t + 16, 0x42380a) & 1) && owner != m.u8(0x4b342c, 0x423813)) {
                clear_unit_command(id);
                state = m.u8(u + 21, 0x43959c);
                flags = m.u8(t + 16, 0x42380a);
            }
        }
        if (state != 0x55) {
            const int x = m.u16(t + 4, 0x4395d5), y = m.u16(t + 6, 0x4395d1);
            if (m.u8(t + 0x1b, 0x4395a6) == 4)
                m.w8(u + 0x59, m.u8(u + 0x59, 0x4395ac) + 2, 0x4395ac);
            if (take(open_ground(m, x & 255, y & 255)) && race != 2)
                m.w8(u + 0x59, m.u8(u + 0x59, 0x4395cb) - 4, 0x4395cb);
            else if (take(middle_ground(m, x, y)) && race != 2)
                m.w8(u + 0x59, m.u8(u + 0x59, 0x4395ee) - 2, 0x4395ee);
            if (!(flags & 32)) {
                if (const auto tile_id = take(thing_at(m, 5, x, y))) {
                    const auto tile = 0x5044a0 + 124 * tile_id;
                    const auto sub = m.u8(tile, 0x43962e);
                    if (!sub && m.u8(tile + 24, 0x439637) != owner && !m.u8(tile + 8, 0x439642)) {
                        trigger_trap(tile_id, id);
                        const auto after = m.u8(u + 21, 0x43967e);
                        if (after == 2 || after == 3) return {};
                    }
                    if (sub == 2) {
                        // 0x43918c, EAX tile, EDX unit, plain RET.
                        const auto other = m.u8(tile + 24, 0x439197);
                        const auto computer = [&](unsigned k) {
                            return m.u8(0x544194 + 257 * (k - 1), 0x4391b3) & 8;
                        };
                        const bool exempt = owner && (owner == other ||
                            (computer(owner) && (!other || computer(other))));
                        if (!exempt && !(m.u8(0x542530, 0x4396cf) & 3)) {
                            if (!(m.u8(t + 16, 0x4396eb) & 2) && !m.u8(t + 24, 0x4396f8)) {
                                const auto current = m.u8(u + 21, 0x439718);
                                if (current != 2 && current != 3) {
                                    const auto delta = 0x4b3ac4 + 4 * m.u8(u + 20, 0x439760);
                                    const auto dx = m.u16(t + 4, 0x43976b) + m.u16(delta, 0x439772);
                                    const auto dy = m.u16(t + 6, 0x439788) + m.u16(delta + 2, 0x439780);
                                    const auto goal = (unsigned(dy) << 16) | (dx & 0xffff);
                                    if (take(unit_route(m, heap, id, m.u32(t + 4, 0x43979b), goal)))
                                        take(start_unit_move(m, maps, id));
                                }
                            }
                            // 0x4397e1, AX tile, DX unit, signed BX damage, ECX zero.
                            if (apply_hit(tile_id, id, -2 - int(rng.next() % 6))) return {};
                        }
                    }
                    if (sub == 4 || sub == 3) {
                        const auto pc = sub == 4 ? 0x4397f5 : 0x4397ff;
                        m.w8(u + 0x59, m.u8(u + 0x59, pc) + (sub == 4 ? 4 : 2), pc);
                    }
                }
            }
        }
        // Timed effects branch in this order before the speed clamp.
        const auto effects = m.u32(t + 20, 0x439803);
        if (effects & 0x80000) {
            const bool spell = m.u8(t + 27, 0x43980d) == 5;
            take(flag_op(m, t + 20, 0x80000, 2));
            // 0x43990a charges before checking HP, even when already full.
            bool paid = false;
            if (!spell) {
                const auto cost = static_cast<std::int16_t>(m.u16(0x4b6288 + 2 * std::uint16_t(race), 0x4398fe));
                paid = take(pay_cost(m, cost, 0, m.u8(t + 24, 0x4398f0),
                                     [this](unsigned msg) { resource_message(msg, 160); }));
            }
            const auto hp = m.u16(u + 16, 0x43982f);
            const auto limit = m.u16(0x4b3c39 + 32 * sub, 0x439833);
            if ((spell || paid) && hp < limit) {
                if (spell) m.w16(u + 16, hp + 1, 0x43983a);
                if (m.u8(t + 16, 0x43983e) & 1)
                    m.w8(0x4b264c, m.u8(0x4b264c, 0x439844) | 4, 0x439844);
                const auto local = m.u8(0x4b342c, 0x43984d);
                if (m.u16(0x544192 + 257 * (local - 1), 0x43985a) == id)
                    m.w8(0x4b264c, m.u8(0x4b264c, 0x439864) | 1, 0x439864);
                if (!spell) m.w16(u + 16, hp + 1, 0x43995f);
            }
            // Only spell regeneration adds 0x800 to the new event ID.
            const bool repeat = spell || (paid && hp + 1 < limit);
            if (repeat || m.u8(u + 21, 0x4399ca) == 95) {
                take(cancel_events(m, id, 19));
                take(flag_op(m, t + 20, 0x80000, 2));
                if (repeat) {
                    const auto index = static_cast<std::int16_t>(m.u16(0x4b6290, 0x43989d));
                    const auto delay = m.u16(0x4b26b2 + 2 * index, 0x4398a6);
                    take(add_event(m, spell ? id + 2048 : id, delay, 19,
                                   [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                } else {
                    take(set_unit_state(m, id, 0));
                    state = m.u8(u + 21, 0x439a06);
                }
            }
        }
        if (effects & 0x400000) {
            take(flag_op(m, t + 20, 0x400000, 2));
            remove_spell(id);
        }
        // 0x439a3b treats event 23 like summon expiry, even though
        // effect 2 also uses that timer.
        if (effects & 0x10800000) {
            take(flag_op(m, t + 20, 0x800000, 2));
            take(flag_op(m, t + 20, 0x10000000, 2));
            begin_death(id, true);
            return {0, 0};
        }
        for (unsigned event = 24; event <= 27; ++event) {
            if (!(m.u32(t + 20, 0x439a77) & (1u << event))) continue;
            take(flag_op(m, t + 20, 1u << event, 2));
            remove_spell(id);
        }
        if (effects & 0x40000000) {
            if (unit_trace) unit_trace->expired_leader = id;
            take(flag_op(m, t + 20, 0x40000000, 2));
            if (m.u8(0x4b342c, 0x439b16) == m.u8(t + 24, 0x439b1c) ||
                (m.u32(0x4b66ec, 0x439b21) == 1 && (m.u8(t + 19, 0x439b2a) & 128))) {
                // 0x439b43 -> 0x48a684 order 124 -> 0x44ebe4 (AX leader, RET).
                if (!m.u32(0x4ba4b4, 0x439b37)) return {0, 0x489144};
                m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
                m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
                const auto owner = m.u8(t + 24, 0x44ebf5);
                if (owner == m.u8(0x4b342c, 0x44ebfc)) {
                    display.leader_music(m, 0xffffffffu);
                    display.sound(m, m.u8(0x4b76b4, 0x44ec10));
                }
                const auto offset = 257 * (owner - 1);
                if (m.u8(0x544194 + offset, 0x44ec37) & 8) m.w32(0x54412c + offset, 0, 0x44ec42);
                take(flag_op(m, t + 20, 0x40000000, 2));
                m.w8(0x544194 + offset, m.u8(0x544194 + offset, 0x44ec7e) & ~2, 0x44ec7e);
            }
        }
        if (effects & 0x8000) {
            take(flag_op(m, t + 20, 0x8000, 2));
            if (m.u32(0x4b66ec, 0x439b60) != 1 || (m.u8(t + 19, 0x439b69) & 128))
                release_roll(*this, maps, t, u, id);
        }
        if (m.u8(t + 21, 0x439b87) & 1) {
            take(flag_op(m, t + 20, 0x100, 2));
            const auto delay = 160 * (1 + rng.next() % 10);
            take(add_event(m, id, delay, 8, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            take(flag_op(m, u + 35, 0x40000, 3));
        }
        if (m.u8(t + 21, 0x439c05) & 2) {
            take(flag_op(m, t + 20, 0x200, 2));
            take(flag_op(m, u + 35, 0x100000, 2));
        }
        if (m.u8(t + 20, 0x439c54) & 128) {
            take(flag_op(m, t + 20, 128, 2));
            take(flag_op(m, t + 20, 2, 2));
            take(flag_op(m, u + 35, 0x20000, 2));
            release_attackers(id);
        }
        if (m.u8(u + 37, 0x439cd9) & 2) {
            if (!m.u8(t + 8, 0x439ce3) && !check_channels(0x80020089))
                unit_sound(t, false, 0x80020089);
            take(advance_unit_frame(m, t));
            // 0x438b40, AX actor, RET. Give idle subtype-zero units
            // in the inclusive square the actor's saved target.
            const int radius = 2 * m.u8(0x4b3c67, 0x438b6a);
            const auto target = m.u16(u + 2, 0x438b7a);
            const int x = std::int16_t(m.u16(t + 4, 0x438b88));
            const int y = std::int16_t(m.u16(t + 6, 0x438b82));
            for (int row = std::max(0, y - radius); row <= std::min(191, y + radius); ++row) {
                for (int col = std::max(0, x - radius); col <= std::min(191, x + radius); ++col) {
                    const auto n = take(thing_at(m, 2, col, row));
                    const auto a = 0x5044a0 + 124 * n;
                    if (!n || m.u8(a, 0x438c0f)) continue;
                    const auto v = 0x4ea7a0 + 120 * m.u16(a + 2, 0x438c1e);
                    if (m.u8(v + 21, 0x438c59)) continue;
                    take(cancel_events(m, n, 255));
                    take(set_unit_state(m, n, 1));
                    m.w16(v + 2, target, 0x438c8a);
                }
            }
        }
    }
    if (static_cast<std::int8_t>(m.u8(u + 0x59, 0x439d16)) <= 4) m.w8(u + 0x59, 4, 0x439d29);
    if (m.u8(u + 0x59, 0x439d2f) != m.u8(u + 0x5a, 0x439d2c)) change_speed(m, t, u);
    state = m.u8(u + 21, 0x439d63);
    if (!(m.u8(t + 16, 0x439d6a) & 2) || !m.u8(t + 9, 0x439d70)) {
        if (state == 1 || state == 0x72) {
            if (ai_trace) ai_trace->consumer = {t, id};
            follow_target(t, id);
            // A lethal hit can return the actor to idle before 0x43093d.
            state = m.u8(u + 21, 0x439db2);
            if (state == 2 || state == 3) return {};
        }
        // 0x42e384, AX thing, RET. Scan from the current facing.
        if (state == 6) {
            const auto target = m.u16(u + 2, 0x42e3d1);
            const auto owner = m.u8(0x5044b8 + 124 * target, 0x42e3df);
            if (owner && owner != m.u8(t + 24, 0x42e3e6)) return {0, 0x42e417};
            const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x42e48c), 0x42e495);
            if (category == 4 || category == 13) return {0, 0x42e4a9};
            if (target) {
                const auto facing = m.u8(u + 20, 0x42e54d);
                m.w32(u + 97, 0, 0x42e558);
                for (unsigned i = 0; i < 8; ++i) {
                    const auto d = 0x4b3ac4 + 4 * ((facing + i) & 7);
                    const auto x = static_cast<std::uint8_t>(m.u16(t + 4, 0x42e563) + m.u16(d, 0x42e567));
                    const auto y = static_cast<std::uint8_t>(m.u16(t + 6, 0x42e579) + m.u16(d + 2, 0x42e56f));
                    if (ai_trace) ai_trace->vehicle_cells.push_back({id, target, x, y});
                    if (!take(in_cell(m, target, x, y))) continue;
                    const auto car = 0x5044a0 + 124 * target;
                    if (m.u8(car + 16, 0x42e5d7) & 2) continue;
                    take(stow_unit(m, maps, id));
                    m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x42e3ac), 0x42e5f2), 0x42e5fc);
                    // 0x42e637 charges each passenger before looking for a seat.
                    const bool paid = m.u8(car, 0x42e61a) != 3 ||
                        take(pay_cost(m, 100, 0, m.u8(t + 24, 0x42e631),
                                      [this](unsigned msg) { resource_message(msg, 160); }));
                    // 0x42e640 and 0x42e903 perform the same cleanup. A full
                    // vehicle keeps the fare even though the unit stays outside.
                    if (!paid || !take(board(m, maps, target, id))) {
                        take(set_unit_state(m, id, 0));
                        take(flag_op(m, u + 35, 0x201000, 2));
                        take(flag_op(m, t + 16, 64, 1));
                        take(stow_unit(m, maps, id));
                        replace_route(m, heap, u, 0);
                        cancel_route_request(m, heap, id);
                        state = m.u8(u + 21, 0x439ddc);
                        break;
                    }
                    clear_unit_command(id);
                    take(unlink(m, maps, id, m.u8(t + 4, 0x42e70f), m.u8(t + 6, 0x42e70c)));
                    take(flag_op(m, t + 16, 32, 1));
                    take(flag_op(m, t + 16, 0x200000, 1));
                    take(stow_unit(m, maps, id));
                    const auto player = m.u8(t + 24, 0x42e773);
                    if (!m.u8(car + 24, 0x42e763)) {
                        // The first passenger claims a neutral vehicle.
                        const auto p = 0x5440f8 + 257 * (player - 1);
                        const auto count = p + 67 + m.u8(car, 0x42e79e);
                        m.w8(count, m.u8(count, 0x42e7a4) + 1, 0x42e7a4);
                        for (unsigned offset : {0u, 4u}) {
                            const auto list = p + 0xa1 + offset;
                            if (m.u16(list, 0x42e7a8)) {
                                const auto tail = m.u16(list + 2, 0x42e7b6);
                                m.w16(0x5044d9 + 124 * tail + offset, target, 0x42e7c4);
                                m.w16(car + 55 + offset, tail, 0x42e7d3);
                            } else {
                                m.w16(list, target, 0x42e7e3);
                                m.w32(car + 55 + offset, 0, 0x42e7f1);
                            }
                            m.w16(list + 2, target, 0x42e7da);
                        }
                    }
                    m.w8(car + 24, player, 0x42e8a9);
                    take(set_unit_state(m, id, 0));
                    take(flag_op(m, u + 35, 0x201000, 2));
                    replace_route(m, heap, u, 0);
                    cancel_route_request(m, heap, id);
                    state = m.u8(u + 21, 0x439ddc);
                    break;
                }
            }
        }
    }
    auto current_flags = m.u8(t + 16, 0x439ddc);
    if (current_flags & 4) return {};
    const auto cast = [&](unsigned spell) { cast_unit_spell(id, t, u, spell); };
    const auto arrive = [&](unsigned movement_state, unsigned here) {
        if (movement_state == 1 || movement_state == 0x72) follow_target(t, id);
        else if (movement_state == 49)
            repair(m, maps, id, t, u, here, true, [] {}, [this](unsigned msg) { resource_message(msg, 160); });
        else if (movement_state == 105) {
            report_message(1, 0x4b0618);  // 0x437965, before proximity and RNG.
            collect_funds(id, t, u);
        } else if (movement_state == 106) deposit_collection(id, t, u, here);
        else if (movement_state >= 70 && movement_state <= 72)
            start_vehicle(id, t, u, movement_state - 70);
        else if (movement_state >= 73 && movement_state <= 80) {
            constexpr unsigned tables[] = {0x4b629c, 0x4b62a6, 0x4b62b0, 0x4b62ba,
                                           0x4b62c4, 0x4b62ce, 0x4b62e2, 0x4b62d8};
            start_cell_action(m, id, t, tables[movement_state - 73]);
        }
        else if (movement_state >= 11 && movement_state <= 16)
            start_construction(id, t, u, here, movement_state - 11);
        // Both 0x43748a and 0x4379a0 reach 0x4379e6 with ECX 1.
        else if (movement_state == 7 || movement_state == 0x6f) search_ground(id, here);
        else if (movement_state == 8 || movement_state == 0x70) search_ground(id, here, 2);
        else if (nearby_thing(m, m.u16(u + 2, 0x4376bd), here)) deliver_load(id, u, here);
        else {
            // 0x4376e4, state 9 arrived outside the delivery footprint.
            if (m.u16(u + 84, 0x4376e4) == 255 || m.u16(u + 86, 0x4376ec) == 255) {
                if (m.u8(t + 24, 0x437725) == m.u8(0x4b342c, 0x437728))
                    resource_message(0x800003b0, 160);
                take(stow_unit(m, maps, id));
                take(set_unit_state(m, id, 0));
                m.w16(u + 2, 0, 0x437774);
                return;
            }
            const auto goal = m.u32(u + 84, 0x4376fc);
            const auto from = m.u32(t + 4, 0x4376ff);
            if (ai_trace) ai_trace->routes.push_back({id, from, goal, 0x42da38});
            if (take(unit_route(m, heap, id, from, goal))) take(start_unit_move(m, maps, id));
        }
    };
    // 0x439e11 -> 0x4995ac -> 0x496ba0, AX id, plain RET.
    if (const auto order = m.u32(u + 0x61, 0x439e07)) {
        if (!(current_flags & 128)) {
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, 0x499601);
            return {};
        }
        // Passenger order 22 dispatches directly to RET (0x499550 -> 0x499831).
        if (order == 22) return {};
        if (order == 4) {
            neutral_collection(id, t, u);
            if (m.u8(t + 16, 0x495900) & 2) {
                if (!(m.u8(t + 20, 0x495909) & 2))
                    walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
                return {};
            }
            if ((id & 3) != (m.u32(0x542530, 0x49596b) & 3) || (m.u8(u + 37, 0x495988) & 32)) return {};
            return tick_stationary(t, id);
        }
        if (order == 3 || order == 5 || order == 19 || order == 20 || order == 21 || order == 24 || order == 41) {
            // 0x499558 -> 0x499774 calls 0x498d5c with AX id. Like
            // order 5, order 24 walks with the current state at 0x498f73.
            const bool keep_state = order == 5 || order == 24;
            if (order == 21 || order == 41) {
                // 0x499765 -> 0x498664. Moving units save state around 0x4989a8.
                if (!(current_flags & 2) && !(m.u8(u + 37, 0x4986b2) & 32)) {
                    ai_route_order(id, order);
                    state = m.u8(u + 21, 0x498992);
                }
            } else if (order == 19) {
                // 0x497df4, AX thing, RET. A moving worker temporarily
                // clears state for the walk at 0x49826a, as in order 20.
                if (!(current_flags & 2) && !(m.u8(u + 37, 0x497e42) & 32)) {
                    ai_route_order(id, order);
                    state = m.u8(u + 21, 0x49821c);
                }
            } else {
                ai_route_order(id, order);
                // 0x49601d and 0x49605d consume the state set by 0x495dd8.
                state = m.u8(u + 21, keep_state ? 0x430702 : 0x4985d5);
            }
            if (m.u8(t + 16, order == 24 ? 0x498f62 : 0x49600c) & 2) {
                if (m.u8(t + 20, order == 24 ? 0x498f6b : 0x496015) & 2) return {};
                if (!keep_state) take(set_unit_state(m, id, 0));
                walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
                if (!keep_state) take(set_unit_state(m, id, state));
                return {};
            }
            if ((order == 3 || order == 24) && (id & 3) != (m.u32(0x542530, order == 24 ? 0x498f80 : 0x495178) & 3))
                return {};
            if (m.u8(u + 37, order == 24 ? 0x498fa2 : 0x496051) & 32) return {};
        } else if (order == 16) {
            // 0x49971a -> 0x497334, AX actor, plain RET.
            if (!(current_flags & 2) && !(m.u8(u + 37, 0x497379) & 32)) {
                const auto cell = static_cast<std::int32_t>(m.u32(u + 101, 0x4973a4));
                const auto x = cell % 192, y = cell / 192;
                if (x == static_cast<std::int16_t>(m.u16(t + 4, 0x49738e)) &&
                    y == static_cast<std::int16_t>(m.u16(t + 6, 0x4973c1))) {
                    m.w32(u + 97, 0, 0x4973e6);
                    take(set_unit_state(m, id, 0));
                } else {
                    const auto from = take(thing_position(m, id));
                    const auto goal = static_cast<unsigned>(y) << 16 | static_cast<std::uint16_t>(x);
                    if (take(unit_route(m, heap, id, from, goal))) take(start_unit_move(m, maps, id));
                }
            }
            current_flags = m.u8(t + 16, 0x497456);
            state = m.u8(u + 21, 0x437c9b);
            if (!(current_flags & 2) && (m.u8(u + 37, 0x497496) & 32)) return {};
        } else if (order == 17) {
            if (!state) {
                worker_site_order(id);
                current_flags = m.u8(t + 16, 0x497bd6);
                state = m.u8(u + 21, 0x437c9b);
            }
            if (!(current_flags & 2) && (m.u8(u + 37, 0x497c19) & 32)) return {};
        } else if (order == 40 || order == 18) {
            if (order == 40) {
                ai_route_order(id, order);
                state = m.u8(u + 21, 0x499495);
                current_flags = m.u8(t + 16, 0x49949f);
            } else if (state >= 11 && state <= 16) {
                // 0x497c38, AX thing, plain RET.
                const auto house = m.u16(u + 2, 0x497c97);
                if (m.u8(0x5044a1 + 124 * house, 0x497cb1) == 1 && !take(house_health(m, house))) {
                    const auto owner = m.u8(t + 24, 0x497c58);
                    const auto type = m.u8(0x5044a0 + 124 * house, 0x497cd1);
                    const auto category = m.u8(0x4b5e4c + 24 * type, 0x497ce0);
                    // 0x4799c0, AX category, RET. The jump table maps 1..5 to themselves.
                    const auto slot = 0x587b54 + 0x7628 * owner + 11 * (category <= 5 ? category : 0);
                    take(set_unit_state(m, id, 0));
                    m.w32(u + 97, 0, 0x497d17);
                    if (m.u16(slot, 0x497d30) == id) m.w16(slot, 0, 0x497d39);
                    leave_house(id); // 0x497d47 -> 0x4721c4
                    current_flags = m.u8(t + 16, 0x497d89);
                    state = m.u8(u + 21, 0x437c9b);
                }
            } else if (!state) {
                m.w32(u + 97, 17, 0x497d6f);
            }
            if (!(current_flags & 2) && (m.u8(u + 37, 0x4994dc) & 32)) return {};
        } else if (order == 7 || order == 44) {
            // 0x4996b1 -> 0x496360 and 0x4996c0 -> 0x4966dc, AX id, plain RET.
            const bool order44 = order == 44;
            const int action = order44 ? 76 : 74;
            if (!(current_flags & 2) && !(m.u8(u + 37, order44 ? 0x496722 : 0x4963a6) & 32) && state != action) {
                const auto cell = static_cast<std::int32_t>(m.u32(u + 101, order44 ? 0x496749 : 0x4963cd));
                const int x = cell % 192, y = static_cast<std::int16_t>(cell / 192);
                const auto from = take(thing_position(m, id));
                const int dx = std::abs(static_cast<std::int16_t>(from) - x);
                const int dy = std::abs(static_cast<std::int16_t>(from >> 16) - y);
                auto goal = (x & 65535u) | (static_cast<unsigned>(y) << 16);
                if (dx <= 1 && dy <= 1 && (dx || dy)) {
                    take(set_unit_state(m, id, action));
                    m.w8(u + 20, direction_to(from, goal), order44 ? 0x4968e3 : 0x496564);
                    start_cell_action(m, id, t, order44 ? 0x4b62ba : 0x4b62a6);
                    state = m.u8(u + 21, order44 ? 0x49690d : 0x49658b);
                    if (!state) m.w32(u + 97, 0, order44 ? 0x496918 : 0x496596);
                } else {
                    if (!dx && !dy) {
                        // 0x4964ba and 0x496836 pass the worker's facing to 0x441ae8.
                        const auto point = ring_point(m, heap, id, from, from, m.u8(u + 20, order44 ? 0x496823 : 0x4964a7));
                        goal = m.u32(point, order44 ? 0x496841 : 0x4964cc);
                        take(free_4105a8(heap, point));
                    }
                    if (ai_trace) ai_trace->routes.push_back({id, from, goal, 0x42da38});
                    if (take(unit_route(m, heap, id, from, goal))) take(start_unit_move(m, maps, id));
                }
                current_flags = m.u8(t + 16, order44 ? 0x49692f : 0x4965ad);
            }
            if (current_flags & 2) {
                if (m.u8(t + 20, order44 ? 0x49693c : 0x4965ba) & 2) return {};
                const auto cell = static_cast<std::int32_t>(m.u32(u + 101, order44 ? 0x496953 : 0x4965d1));
                const auto from = take(thing_position(m, id));
                const int dx = std::abs(static_cast<std::int16_t>(from) - cell % 192);
                const int dy = std::abs(static_cast<std::int16_t>(from >> 16) - static_cast<std::int16_t>(cell / 192));
                state = m.u8(u + 21, order44 ? 0x4969be : 0x49663c);
                if (state == action && dx <= 1 && dy <= 1 && (dx || dy)) {
                    // 0x49666a and 0x4969ec discard the route before unlinking the moving unit.
                    replace_route(m, heap, u, 0);
                    take(stow_unit(m, maps, id));
                    return {};
                }
                walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
                return {};
            }
            if (m.u8(u + 37, order44 ? 0x496a3e : 0x4966bc) & 32) return {};
        } else if (order == 43) {
            // 0x4997b0 -> 0x494e20, AX id, plain RET.
            if (state != 4) {
                take(set_unit_state(m, id, 0));
                state = 0;
                m.w32(u + 97, 0, 0x494e76);
            }
            if (!(current_flags & 2) && (m.u8(u + 37, 0x494ecb) & 32)) return {};
        } else if (order == 15) {
            // 0x497094, AX id, RET. A stationary class-1 unit already
            // on a category-2 house clears the order before its idle tick.
            if (m.u8(0x4b3c38 + 32 * m.u8(t, 0x4970be), 0x4970cc) == 1 &&
                !(m.u8(u + 37, 0x4970ed) & 32) && !(current_flags & 2)) {
                const auto house = take(thing_at(m, 1, m.u8(t + 4, 0x497117), m.u8(t + 6, 0x497111)));
                const bool here = house && m.u8(0x4b5e4c + 24 * m.u8(0x5044a0 + 124 * house, 0x497135), 0x497145) == 2;
                // 0x49718e tests AX and 0x497197 zero-extends it before indexing.
                const auto target = here ? 0 : static_cast<std::uint16_t>(take(reachable_house(m, 2, m.u16(t + 4, 0x49717d),
                    m.u16(t + 6, 0x497177), m.u8(t + 24, 0x4970b2), 0)));
                if (target) {
                    const auto h = 0x5044a0 + 124 * target;
                    const auto type = 0x4b5e4c + 24 * m.u8(h, 0x4971a8);
                    const auto x = m.u16(h + 4, 0x4971c9) + m.u8(type + 8, 0x4971b9) / 2;
                    const auto y = m.u16(h + 6, 0x4971ea) + m.u8(type + 7, 0x4971d6) / 2;
                    const auto goal = (x & 65535u) | (static_cast<unsigned>(y) << 16);
                    const auto from = take(thing_position(m, id));
                    m.w16(u + 84, x, 0x497221);
                    m.w16(u + 86, y, 0x497231);
                    if (ai_trace) ai_trace->routes.push_back({id, from, goal, 0x42da38});
                    if (take(unit_route(m, heap, id, from, goal))) take(start_unit_move(m, maps, id));
                } else {
                    take(set_unit_state(m, id, 0));
                    m.w32(u + 97, 0, here ? 0x497293 : 0x49726f);
                }
                state = m.u8(u + 21, 0x4972ce);
                current_flags = m.u8(t + 16, 0x4972a9);
            }
            if (current_flags & 2) {
                if (m.u8(t + 20, 0x4972b2) & 2) return {};
                // 0x4972d5 and 0x4972ea bracket movement with state 0.
                take(set_unit_state(m, id, 0));
                walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
                take(set_unit_state(m, id, state));
                return {};
            }
            if (m.u8(u + 37, 0x497316) & 32) return {};
        } else {
            if (order != 11) return {0, 0x499668};
            if (!(current_flags & 2) && !(m.u8(u + 37, 0x496be2) & 32)) {
                const auto result = fixed_order(m, heap, maps, t, u, id, state);
                if (result.unported) return result;
            }
            state = m.u8(u + 21, 0x437c9b);
            if (m.u8(t + 16, 0x496d75) & 2) {
                if (m.u8(t + 20, 0x496d7e) & 2) return {};
                walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
                return {};
            }
            if (m.u8(u + 37, 0x496db4) & 32) return {};
        }
    }
    if (current_flags & 2) {
        if (state == 0x55) {
            // 0x43aa84, EAX thing, DX actor, RET. Only the landing cell
            // was checked at release. Intermediate steps ignore obstacles.
            const auto here = m.u32(t + 4, 0x424229);
            const auto phase = m.u8(t + 9, 0x43aade);
            if (!phase) {
                const auto step = m.u32(u + 4, 0x42e07c);
                if (!step) {
                    m.w8(t + 8, m.u8(0x4b3c49 + 32 * m.u8(t, 0x43aa99), 0x43ab0e), 0x43ab13);
                    take(set_unit_state(m, id, 0));
                    take(flag_op(m, u + 35, 0x1000, 2));
                    const auto cell = (here & 65535) + 192 * (here >> 16);
                    for (unsigned other = m.u16(0x4f1f28 + 2 * cell, 0x43ab59) & 0x7ff; other;
                         other = m.u16(0x5044ae + 124 * other, 0x43ab9f)) {
                        if (other != id && m.u8(0x5044a1 + 124 * other, 0x43ab7e) == 2)
                            begin_death(other, true);
                    }
                    return {};
                }
                const auto target = m.u32(step, 0x43abcc);
                if (target == here) {
                    pop_waypoint(m, heap, maps, id, u, step, target, m.u32(m.u32(u + 8, 0x43abb4), 0x43abdd), ai_trace);
                    return {};
                }
                m.w8(u + 20, direction_to(here, target), 0x43ac22);
                if (m.u8(t + 16, 0x43ac22) & 2) advance_walk(m, t, u);
            } else {
                const auto period = walk_period(m.u8(u + 89, 0x423439));
                const bool cross = (phase + 1u) % period == direction_frame(m, u);
                const auto dir = m.u8(u + 20, 0x438927);
                const auto x = static_cast<std::int16_t>(here + m.u16(0x4b3ac4 + 4 * dir, 0x438151));
                const auto y = static_cast<std::int16_t>((here >> 16) + m.u16(0x4b3ac6 + 4 * dir, 0x438159));
                advance_walk(m, t, u);
                if (cross) step_unit(id, here, x, y);
            }
            return {};
        }
        if (!(m.u8(t + 20, 0x439e3a) & 2)) walk_tick(*this, heap, rng, maps, t, u, id, ai_trace, arrive, cast);
        return {};
    }
    if ((id & 3) != (m.u32(0x542530, 0x439e56) & 3)) return {};

    return tick_stationary(t, id);
}

// 0x45200c, EAX actor, EDX x, EBX y, plain RET. Each larger square
// revisits the interior. The row coordinate shares storage with the
// escape destination at 0x452247 and survives until the next row.
void MainMenu::scatter_units(unsigned id, int x, int y) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    unsigned count = 0;
    for (int radius = 1; radius <= 4; ++radius) {
        for (int dy = -radius; dy <= radius; ++dy) {
            int line = y + dy;
            if (line < 0 || line >= 192) continue;
            for (int dx = -radius; dx <= radius; ++dx) {
                const int col = x + dx;
                if (col < 0 || col >= 192) continue;
                const auto hit = take(thing_at(m, 2, col, line));
                if (!hit || hit == id) continue;
                const auto t = 0x5044a0 + hit * 124;
                const auto u = 0x4ea7a0 + m.u16(t + 2, 0x45212d) * 120;
                const auto state = m.u8(u + 21, 0x452137);
                if (state == 4 || state == 2 || state == 3) continue;
                take(set_unit_state(m, hit, 4));
                take(cancel_events(m, hit, 255));
                m.w8(t + 8, 0, 0x45217e);
                m.w16(u + 2, id, 0x452188);
                for (unsigned kind : {1, 0, 21}) take(cancel_events(m, hit, kind));
                take(cancel_events(m, hit + 2048, 21));
                take(flag_op(m, t + 20, 0x200003, 2));
                const auto delay = static_cast<std::uint16_t>(m.u16(0x4b6414, 0x4521dd) << 4);
                take(add_event(m, hit + 2048, delay, 21, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                ++count;
                const auto facing = direction_to(m.u32(t + 4, 0x452218), m.u32(0x5044a4 + id * 124, 0x452218));
                for (int i = 0; i < 8; ++i) {
                    const auto delta = 0x4b3ac4 + 4 * ((facing + 4 + i) & 7);
                    line = static_cast<std::int16_t>(m.u16(t + 6, 0x45223c) + 3 * m.u16(delta + 2, 0x45222f));
                    const auto dest = static_cast<std::int16_t>(m.u16(t + 4, 0x452255) + 3 * m.u16(delta, 0x45224c));
                    if (line < 0 || line >= 192 || dest < 0 || dest >= 192) continue;
                    take(stow_unit(m, maps, hit));
                    if (take(unit_route(m, heap, hit, m.u32(t + 4, 0x45228c), dest | (line << 16), 0x42da38, maps))) {
                        take(start_unit_move(m, maps, hit));
                        take(flag_op(m, t + 16, 64, 2));
                    }
                    break;
                }
                if (count == 4) return;
            }
        }
    }
    // 0x47c228, AX column, DX row, EBX loop flag, ECX sound, plain RET.
    const int left = m.u8(0x5440e5, 0x47c232), top = m.u8(0x5440e4, 0x47c248);
    if (x >= left && x <= left + 22 && y >= top && y <= top + 20) tile_sound(x, y, false, 0x800201ce);
}

// 0x455184, EAX actor, EDX state, EBX x, ECX y, stack 1 from
// 0x48d072 or zero on a later unit tick, RET 4.
void MainMenu::cast_unit_spell(unsigned id, unsigned t, unsigned u, unsigned state, int command_cell) {
    auto& m = memory;
    // 0x48a6d2 zero-extends the stacked word before dividing by 192.
    const bool command = command_cell >= 0;
    const int x = command ? command_cell % 192 : m.u8(u + 42, 0x430c08);
    const int y = command ? command_cell / 192 : m.u8(u + 41, 0x430bf9);
    unsigned row = 0x4b63ea;
    while (row < 0x4b63ea + 20 * 18 && m.u16(row, 0x4551a1) != state) row += 18;
    refresh_contact(id);
    const auto handler = m.u32(row + 8, 0x4551ee);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    if (!m.u8(row + 3, 0x4551d8)) {
        const auto check = command ? m.u32(row + 12, 0x45520f) : 0;
        if (command && !check) {
            m.w16(u + 2, 0, 0x4553c0);
            take(flag_op(m, u + 35, 0x80000, 2));
        } else if (command) {
            // 0x45522d calls the row validator with EAX actor,
            // EDX x and EBX y, plain RET. Two try other kinds after units.
            const bool face = check == 0x451cb0 || check == 0x454434;
            const bool vehicles = check == 0x452330 || check == 0x453544;
            if (!face && !vehicles && check != 0x4530b0 && check != 0x452654 &&
                check != 0x4539b0 && check != 0x453e34 && check != 0x454964) throw Unmapped{0x45522d};
            auto candidate = take(thing_at(m, 2, x, y));
            if (!candidate && vehicles) candidate = take(thing_at(m, 3, x, y));
            if (!candidate && check == 0x452330) candidate = take(thing_at(m, 1, x, y));
            const auto a = 0x5044a0 + 124 * candidate;
            bool invalid = !candidate;
            if (candidate) {
                const auto kind = m.u8(a + 1, 0x452390);
                const auto slot = m.u16(a + 2, 0x4523a2);
                if (check == 0x453e34)
                    invalid = m.u8(0x4b3c38 + 32 * m.u8(a, 0x453e60), 0x453e6f) != 11;
                else if (kind == 1)
                    invalid = !m.u16(0x503f2a + 7 * slot, 0x4523b8);
                else if (kind == 2) {
                    const auto status = m.u8(0x4ea7a0 + 120 * slot + 21, 0x45447b);
                    invalid = status == 2 || status == 3 ||
                        (check == 0x452654 && take(kind_list_skips(m, candidate))) ||
                        (check == 0x4530b0 && m.u8(0x4b3c38 + 32 * m.u8(a, 0x4530e5), 0x4530ee) == 1);
                }
            }
            if (invalid) {
                m.w16(u + 2, 0, 0x45526a);
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                take(flag_op(m, u + 35, 0x80000, 2));
                if (m.u8(t + 24, 0x4552d3) == m.u8(0x4b342c, 0x4552ce))
                    resource_message(0x8000042c, 160);
                return;
            }
            if (face) take(set_unit_state(m, id, state));
            m.w16(u + 2, candidate, 0x4544c5);
            if (face) {
                m.w8(u + 20, direction_to(m.u32(t + 4, 0x4544dc), m.u32(a + 4, 0x4544dc)), 0x4544f9);
                m.w8(u + 42, x, 0x454500);
                m.w8(u + 41, y, 0x45450d);
            }
            if (spell_mask(m, m.u8(t + 24, 0x455370) - 1, unit_status(m, a, false), x / 2, y / 2))
                take(flag_op(m, u + 35, 0x80000, 1));
        }
        // 0x454f1c, EAX actor, EDX row index, EBX/ECX coordinate
        // pointers, plain RET. A failed test writes the last point back.
        const auto target = 0x5044a0 + 124 * m.u16(u + 2, 0x454f4d);
        const bool tracking = m.u8(u + 37, 0x454f63) & 8;
        const auto range = m.u8(row + 5, 0x454ffc);
        const auto limit = range == 255 ? m.u8(u + 28, 0x45501d) : range;
        const auto coord = [&](unsigned address) { return static_cast<std::int16_t>(m.u16(address, 0x454fa1)); };
        const auto near = [&](int col, int line) {
            return std::max(std::abs(col - coord(t + 4)), std::abs(line - coord(t + 6))) <= limit;
        };
        const auto target_near = [&] { return near(coord(target + 4), coord(target + 6)); };
        bool ready = tracking ? target_near() : near(x, y);
        const bool second = ready && !tracking && target != 0x5044a0;
        if (second) {
            take(flag_op(m, u + 35, 0x80000, 1));
            ready = target_near();
        }
        if (!ready) {
            // 0x455168 writes the failed point back to both arguments.
            const int col = tracking || second ? coord(target + 4) : x;
            const int line = tracking || second ? coord(target + 6) : y;
            if (coord(u + 84) == col && coord(u + 86) == line && m.u8(u + 21, 0x455572) == state) return;
            const auto from = take(thing_position(m, id));
            m.w16(u + 84, col, 0x45559f);
            m.w16(u + 86, line, 0x4555a7);
            m.w8(u + 42, col, 0x4555ae);
            m.w8(u + 41, line, 0x4555ba);
            if (take(unit_route(m, heap, id, from, m.u32(u + 84, 0x4555bd), 0x42da38, maps)))
                take(start_unit_move(m, maps, id));
            take(set_unit_state(m, id, state));
            return;
        }
        take(stow_unit(m, maps, id));
        replace_route(m, heap, u, 0);
        cancel_route_request(m, heap, id);
        m.w8(u + 42, x, 0x45543a);
        m.w8(u + 41, y, 0x455444);
        if (state == 63 || (state == 56 && !m.u8(u + 21, 0x455454)))
            take(set_unit_state(m, id, state));
        if (handler != 0x451da0 && handler != 0x4535e8 && handler != 0x451a88 && handler != 0x454208) {
            if (!cast_target_spell(id, t, u, row, handler, x, y)) {
                const auto status = m.u8(u + 21, 0x455497);
                if (status != 2 && status != 3) {
                    take(set_unit_state(m, id, 0));
                    take(flag_op(m, u + 35, 0x1000, 2));
                    take(flag_op(m, u + 35, 0x80000, 2));
                }
            }
            return;
        }
    }
    // 0x451da0 uses U+2, including the zero slot, even when the
    // range check was made against the requested map coordinates.
    if (handler == 0x451da0) {
        const auto type = 0x4b3c38 + 32 * m.u8(t, 0x451dd9);
        const auto victim = 0x5044a0 + 124 * m.u16(u + 2, 0x451df3);
        const auto slot = 0x4ea7a0 + 120 * m.u16(victim + 2, 0x451e09);
        take(stow_unit(m, maps, id));
        const auto current = 0x5044a0 + 124 * m.u16(u + 2, 0x451e45);
        const auto status = m.u8(0x4ea7a0 + 120 * m.u16(current + 2, 0x451e57) + 21, 0x451e72);
        if (status == 2 || status == 3) return;
        if (m.u16(slot + 16, 0x451e90) && m.u8(u + 18, 0x451e9b) >= m.u8(row + 4, 0x451e9e)) {
            m.w8(u + 18, m.u8(u + 18, 0x451eb7) - m.u8(row + 4, 0x451eac), 0x451eb7);
            if (m.u8(t + 16, 0x451ebd) & 1)
                m.w8(0x4b264c, m.u8(0x4b264c, 0x451ec6) | 4, 0x451ec6);
            spell_hit(id, t, u);
            m.w8(victim + 28, 5, 0x451f55);
            m.w8(u + 42, m.u8(victim + 4, 0x451f59), 0x451f5c);
            m.w8(u + 41, m.u8(victim + 6, 0x451f64), 0x451f69);
            unit_sound(victim, false, 0x800201cf);
        } else {
            m.w16(u + 2, 0, 0x451f9e);
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            m.w8(t + 8, m.u8(type + 17, 0x451fdc), 0x451fdf);
            take(flag_op(m, t + 16, 64, 2));
        }
        return;
    }
    // 0x4535e8, EAX caster, plain RET. The sound precedes the debit.
    if (handler == 0x4535e8) {
        const auto target_id = m.u16(u + 2, 0x453605);
        const auto target = 0x5044a0 + 124 * target_id;
        if (m.u8(target + 1, 0x45361c) == 2) {
            const auto status = m.u8(0x4ea7a0 + 120 * m.u16(target + 2, 0x453629) + 21, 0x45363a);
            if (status == 2 || status == 3) return;
        }
        unit_sound(target, false, 0x800201d9);
        m.w8(u + 18, m.u8(u + 18, 0x45369c) - m.u8(row + 4, 0x453673), 0x45369c);
        if (m.u8(t + 16, 0x4536a3) & 1)
            m.w8(0x4b264c, m.u8(0x4b264c, 0x4536ac) | 4, 0x4536ac);
        if (m.u8(target + 27, 0x4536bf)) remove_spell(target_id);
        m.w8(target + 28, 9, 0x4536e7);
        m.w8(target + 27, 4, 0x4536f0);
        take(cancel_events(m, target_id + 2048, 25));
        take(flag_op(m, target + 20, 0x2000000, 2));
        const auto delay = static_cast<std::uint16_t>(m.u16(row + 6, 0x453721) << 4);
        take(add_event(m, target_id + 2048, delay, 25, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        take(set_unit_state(m, id, 0));
        m.w16(u + 2, 0, 0x453769);
        take(flag_op(m, u + 35, 0x1000, 2));
        return;
    }
    // 0x45486c takes EAX caster and returns 1 even without a candidate.
    // This handler skips the mana charge.
    if (handler == 0x45486c) {
        const auto owner = m.u8(t + 24, 0x454878);
        const auto p = 0x5440f8 + 257 * (owner - 1);
        unsigned mask = 0;
        for (int subtype : {23, 22, 21}) {
            mask = research_union(m, subtype, p);
            if (mask) break;
        }
        const auto known = m.u16(p + 144, 0x4548ba);
        if ((known & 0x30) == 0x10) mask |= 0x20;
        if (m.u32(0x4b66ec, 0x4548cc) || m.u32(0x4b66e8, 0x4548d5)) mask |= ~known & 0xc000;
        if (mask) {
            grant_research(owner, mask);
            begin_death(id, false);
            if (m.u16(0x4b274c, 0x454929) == id)
                m.w8(0x4b264c, m.u8(0x4b264c, 0x454933) | 4, 0x454933);
            m.w8(t + 28, 9, 0x454948);
            unit_sound(t, false, 0x800201da);
        }
        return;
    }
    if (handler != 0x454bcc && handler != 0x451a88 && handler != 0x4532e0 && handler != 0x454208 &&
        handler != 0x45342c && handler != 0x45200c) throw Unmapped{handler};
    // The other handlers subtract the cost as a byte before applying the effect.
    m.w8(u + 18, m.u8(u + 18, 0x454c00) - m.u8(row + 4, 0x454be7), 0x454c00);
    if (m.u8(t + 16, 0x454c07) & 1)
        m.w8(0x4b264c, m.u8(0x4b264c, 0x454c10) | 4, 0x454c10);
    if (handler == 0x45200c) return scatter_units(id, x, y);
    if (handler == 0x45342c) {
        if (m.u8(t + 27, 0x45347c)) remove_spell(id);
        m.w8(t + 27, 3, 0x4534af);
        take(cancel_events(m, id + 2048, 24));
        take(flag_op(m, t + 20, 0x1000000, 2));
        const auto delay = static_cast<std::uint16_t>(m.u16(row + 6, 0x4534ce) << 4);
        take(add_event(m, id + 2048, delay, 24, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        take(set_unit_state(m, id, 0));
        m.w16(u + 2, 0, 0x453515);
        take(flag_op(m, u + 35, 0x1000, 2));
        unit_sound(t, false, 0x800201d5);
        return;
    }
    if (handler == 0x451a88 || handler == 0x454208) {
        // EAX caster, EDX x, EBX y. Plain RET with EAX 1.
        // 0x426b34, AL subtype, DL kind, BX word, returns AX.
        const auto created = take(new_thing(m, 7));
        if (!created) throw Unmapped{0x41094c};
        const auto effect = 0x5044a0 + 124 * created;
        m.w8(effect, handler == 0x454208 ? 2 : 0, 0x426b56);
        m.w16(effect + 25, 0, 0x426b5d);
        take(cancel_events(m, created + 2048, 0));
        take(flag_op(m, effect + 20, 1, 2));
        const auto delay = static_cast<std::uint16_t>(m.u16(row + 6, 0x451b2a) << 4);
        take(add_event(m, created + 2048, delay, 0, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        m.w16(effect + 6, y, 0x451b45);
        m.w16(effect + 4, x, 0x451b59);
        m.w8(effect + 24, m.u8(t + 24, 0x451b62), 0x451b6e);
        unit_sound(effect, false, handler == 0x454208 ? 0x800201db : 0x800201cd);
        // 0x451bce leaves 96 intact, only larger bounds become 95.
        const auto upper = [](int v) { return (v + 11) / 2 > 96 ? 95 : (v + 11) / 2; };
        for (int line = std::max(0, (y - 10) / 2); line <= upper(y); ++line)
            for (int col = std::max(0, (x - 10) / 2); col <= upper(x); ++col) {
                const auto hit = take(thing_at(m, 2, col, line));
                if (hit && (m.u8(0x5044a0 + 124 * hit + 17, 0x451c12) & 4)) remove_unit(hit);
            }
        take(set_unit_state(m, id, 0));
        m.w16(u + 2, 0, 0x451c88);
        take(flag_op(m, u + 35, 0x1000, 2));
        return;
    }

    // 0x4532e0 and 0x454bcc, EAX caster, DL x, BL y. Plain RET. The caller discards EAX.
    const auto count = m.u32(0x4b48c4, 0x454c17);
    const auto subtype = count ? m.u32(0x57f1b0 + 4 * (rng.next() % count), 0x454c33) : 0;
    const auto owner = m.u8(t + 24, 0x454c58);
    const auto created = take(create_thing(m, maps, subtype, 2, 0, x, y, rng.next() % 8, owner));
    const auto target = 0x5044a0 + 124 * created;
    m.w32(target + 16, handler == 0x4532e0 ? 0x480 : 0x280, 0x454cb4);
    take(unlink(m, maps, created, m.u8(target + 4, 0x454cc2), m.u8(target + 6, 0x454cbc)));
    place_at_exit(m, maps, m.u8(target + 24, 0x454cdc), created, x, y, m.u8(u + 20, 0x43cf42));
    if (handler == 0x4532e0) {
        m.w8(target + 8, m.u8(0x4b3c49 + 32 * m.u8(target, 0x4533f5), 0x4533fe), 0x453409);
        unit_sound(target, false, 0x800201d4);
        return;
    }
    const auto offset = 257 * (m.u8(t + 24, 0x454cef) - 1);
    const auto counter = 0x544141 + offset + m.u8(target, 0x454d01);
    m.w8(counter, m.u8(counter, 0x454d07) + 1, 0x454d07);
    m.w16(0x544190 + offset, m.u16(0x544190 + offset, 0x454d0e) + 1, 0x454d1e);
    m.w16(0x54418e + offset, m.u16(0x54418e + offset, 0x454d15) + 1, 0x454d25);
    take(cancel_events(m, created + 2048, 28));
    take(flag_op(m, target + 20, 28, 2));
    const auto delay = static_cast<std::uint16_t>(m.u16(0x4b6546, 0x454d5b) << 4);
    take(add_event(m, created + 2048, delay, 28, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    m.w8(target + 28, 9, 0x454d7b);
    unit_sound(target, false, 0x800201dc);
}

// 0x4951b8 via 0x499684, AX member, plain RET. Subtype 3 travels
// between the selected base and its saved starting cell.
void MainMenu::neutral_collection(unsigned id, unsigned t, unsigned u) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    if (m.u8(t, 0x4951db) != 3) throw Unmapped{0x4953dc};
    if ((m.u8(t + 16, 0x4951e4) & 2) || (m.u8(u + 37, 0x495204) & 32) ||
        (m.u8(t + 20, 0x495211) & 3)) return;
    const auto from = take(thing_position(m, id));
    if (!m.u16(u + 22, 0x495229)) {
        const auto base = m.u16(u + 101, 0x49524c);
        if (!base) {
            take(set_unit_state(m, id, 0));
            m.w32(u + 97, 0, 0x4953d0);
            return;
        }
        bool adjacent = false;
        for (unsigned d = 0; d < 8 && !adjacent; ++d) {
            const auto x = from + m.u16(0x4b3ac4 + 4*d, 0x495266);
            const auto y = (from >> 16) + m.u16(0x4b3ac6 + 4*d, 0x49526d);
            adjacent = take(thing_at(m, 1, x, y)) == base;
        }
        if (!adjacent) {
            m.w16(u + 2, base, 0x4952d6);
            const auto h = 0x5044a0 + 124 * base;
            const auto type = 0x4b5e4c + 24 * m.u8(h, 0x4952f9);
            m.w16(u + 84, m.u16(h + 4, 0x49531b) + m.u8(type + 8, 0x49530b) / 2, 0x495362);
            m.w16(u + 86, m.u16(h + 6, 0x495345) + m.u8(type + 7, 0x495331) / 2, 0x495385);
            if (take(unit_route(m, heap, id, from, m.u32(u + 84, 0x49538d))))
                take(start_unit_move(m, maps, id));
            return;
        }
        return collect_funds(id, t, u);
    }
    return_with_collection(id, u);
}

// 0x477cf0, AX member, plain RET. Roll even when the proximity test fails.
void MainMenu::collect_funds(unsigned id, unsigned t, unsigned u) {
    auto& m = memory;
    const auto target = m.u16(u + 2, 0x477d2b);
    const bool close = nearby_thing(m, target, take(thing_position(m, id)));
    const unsigned amount = 100 + rng.next() % 100;
    if (close) {
        const auto funds = 0x544124 + 257 * (m.u8(0x5044b8 + 124 * target, 0x477d6b) - 1);
        const auto balance = m.u32(funds, 0x477d7a);
        const auto taken = std::min(balance, amount);
        m.w32(funds, balance - taken, 0x477dac);
        m.w8(0x4b264c, m.u8(0x4b264c, 0x477db3) | 1, 0x477dc1);
        const auto item = take(new_item(m, 3, 0, 0, taken));
        take(flag_op(m, 0x5044b0 + 124 * item, 32, 1));
        m.w16(u + 22, item, 0x477e24);
        if (m.u8(t + 16, 0x477e1e) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x477e31) | 4, 0x477e31);
    }
    return_with_collection(id, u);
}

// 0x4775dc, AX member, plain RET.
void MainMenu::return_with_collection(unsigned id, unsigned u) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    const auto home = m.u32(u + 12, 0x477604);
    const auto from = take(thing_position(m, id));
    m.w32(u + 84, home, 0x47763b);
    m.w16(u + 2, 0, 0x477656);
    take(set_unit_state(m, id, 106));
    if (take(unit_route(m, heap, id, from, home))) take(start_unit_move(m, maps, id));
}

// 0x43798f -> 0x47796c, AX member, plain RET.
void MainMenu::deposit_collection(unsigned id, unsigned t, unsigned u, unsigned here) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    const auto x = m.u16(u + 84, 0x47799f), y = m.u16(u + 86, 0x4779ad);
    if (x != 255 && y != 255 && x != (here & 65535) && y != (here >> 16) &&
        take(unit_route(m, heap, id, here, m.u32(u + 84, 0x4779d4)))) {
        take(start_unit_move(m, maps, id));
        return;
    }
    if (const auto item = m.u16(u + 22, 0x477a18)) {
        const auto object = take(thing_at(m, 5, here, here >> 16));
        const auto a = 0x5044a0 + 124 * item;
        const auto total = 0x5044b9 + 124 * object;
        const auto sum = object ? m.u16(total, 0x477a7c) + m.u16(a + 25, 0x477a83) : 0;
        if (sum > 65535) {
            m.w16(total, 65535, 0x477b02);
            m.w16(a + 25, sum - 65535, 0x477b33);
            // 0x477b3d clears EBX before loading BX from AX. The DWORD
            // compare against -1 also falls through for direction 0xffff.
            const auto direction = static_cast<std::uint16_t>(drop_items(id, 3));
            m.w16(u + 22, 0, 0x477b62);
            const auto from = take(thing_position(m, id));
            const auto delta = 0x4b3ac4 + 4 * direction;
            const auto col = std::uint16_t(m.u16(t + 4, 0x477b75) + m.u16(delta, 0x477b7c));
            const auto row = std::uint16_t(m.u16(t + 6, 0x477b90) + m.u16(delta + 2, 0x477b84));
            m.w16(u + 84, col, 0x477bb4);
            m.w16(u + 86, row, 0x477bc5);
            if (take(unit_route(m, heap, id, from, col | (unsigned(row) << 16))))
                take(start_unit_move(m, maps, id));
        } else {
            if (object) {
                m.w16(total, sum, 0x477a9a);
                remove_item(item);
                m.w16(u + 22, 0, 0x477ad5);
            } else {
                m.w16(u + 22, 0, 0x477c10);
                m.w32(a + 4, here, 0x477c22);
                take(flag_op(m, a + 16, 32, 2));
                take(link(m, maps, item, here, here >> 16));
            }
            take(stow_unit(m, maps, id));
            if (m.u8(t + 16, 0x477c6e) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x477c77) | 4, 0x477c77);
        }
    }
    take(set_unit_state(m, id, 0));
    take(flag_op(m, u + 35, 0x1000, 2));
    m.w16(u + 2, 0, 0x477cd6);
    m.w32(u + 97, 0, 0x477cde);
}

// 0x430190, AX carrier, DL slot mask. AX returns the final direction
// or 0xffff after exhausting all eight neighbors, plain RET.
unsigned MainMenu::drop_items(unsigned id, unsigned mask) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto t = 0x5044a0 + id * 124;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x4301ac);
    const auto facing = m.u8(u + 20, 0x4301bb);
    for (unsigned i = 0; i < 8; ++i) {
        const auto dir = (facing + i) & 7;
        const auto d = 0x4b3ac4 + 4 * dir;
        const auto x = std::int16_t(m.u16(t + 4, 0x4301fa) + m.u16(d, 0x4301f2));
        const auto y = std::int16_t(m.u16(t + 6, 0x4301e4) + m.u16(d + 2, 0x4301dc));
        if (x < 0 || x >= 192 || y < 0 || y >= 192 || !take(passable(m, -1, x, y, 0))) continue;
        const bool first = (mask & 1) && m.u16(u + 22, 0x430257);
        const auto slot = u + (first ? 22 : 24);
        const auto item = m.u16(slot, 0x43028b);
        if (!first && (!(mask & 2) || !item)) return dir;
        m.w16(slot, 0, first ? 0x43026e : 0x4302b1);
        const auto a = 0x5044a0 + 124 * item;
        m.w16(a + 4, x, 0x4302c3);
        m.w16(a + 6, y, 0x4302ce);
        take(flag_op(m, a + 16, 32, 2));
        take(link(m, maps, item, x, y));
        if (m.u8(t + 16, 0x430308) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x430311) | 4, 0x430311);
        unit_sound(t, false, 0x80020096);
        if (!m.u16(u + 22, 0x43033f) && !m.u16(u + 24, 0x430349)) return dir;
    }
    return 0xffff;
}

// 0x4315ec, states 7 and 8 after events 2 and 3. U+22 and U+24 hold the carried items.
void MainMenu::gather_item(unsigned id, unsigned t, unsigned u, int x, int y, bool cliff) {
    auto& m = memory;
    take(flag_op(m, t + 20, cliff ? 8 : 4, 2));
    take(thing_position(m, id));
    const bool second = m.u16(u + 22, 0x431609) != 0;
    if (second && m.u16(u + 24, 0x431834)) return;  // 0x431839 jumps to 0x431a44.
    if (m.u8(u + 38, second ? 0x431890 : 0x43166d) & 2) {
        // 0x431680 and 0x4318a3 recompute the index from the facing cell.
        // The resulting entry can differ from the one reserved at dispatch.
        const auto type = m.u16(u + 95, second ? 0x4318a5 : 0x431682);
        const auto owner = m.u8(t + 24, second ? 0x431841 : 0x431616);
        const unsigned site = 0x587cfa + 0x7628 * owner + 81 * type;
        const auto width = m.u8(0x4b5e54 + 24 * type, second ? 0x4318cf : 0x4316ac);
        const auto height = m.u8(0x4b5e53 + 24 * type, second ? 0x4318ed : 0x4316ca);
        const unsigned dx = x - (m.u32(site, second ? 0x4318df : 0x4316bc) - width / 2);
        const unsigned dy = y - (m.u32(site + 4, second ? 0x4318fd : 0x4316da) - height / 2 - 1);
        m.w16(site + 9 + 2 * (dx + 5 * dy), 0, second ? 0x431925 : 0x431702);
    }
    m.w16(u + 95, 0, second ? 0x431956 : 0x431733);
    const auto item = take(new_item(m, cliff ? 2 : 1, 0, 0, 0));
    m.w16(u + (second ? 24 : 22), item, second ? 0x43196f : 0x43174c);
    if (item) {
        take(flag_op(m, 0x5044b0 + 124 * item, 32, 1));
        const auto terrain = 0x4f1f28 + 2 * (192 * y + x);
        const auto cell = m.u16(terrain, second ? 0x431a05 : 0x4317e6);
        m.w16(terrain, (cell & 0x7ff) | (cliff ? 0x4000 : 0x1000), second ? 0x431a13 : 0x4317f4);
        redraw_cell(x, y);
    } else {
        // 0x43181b and 0x431a2d still have the duration in EDX at 0x4183cc.
        resource_message(0x80000448, 160);
    }
    if (m.u8(t + 16, second ? 0x431a37 : 0x431802) & 1)
        m.w8(0x4b264c, m.u8(0x4b264c, 0x431a3d) | 4, 0x431a3d);
}

// 0x4306d0, EAX thing, DX id, plain RET. Order 11 also passes a
// vehicle here. The unit table is indexed by the vehicle's slot.
Passage MainMenu::tick_stationary(unsigned t, unsigned id) {
    auto& m = memory;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x4306f1);
    const auto state = m.u8(u + 21, 0x430702);
    auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
    if (state == 2 || state == 3) {
        tick_unit_death(t, id, state);
        return {};
    }
    if (waiting_for_route(m, id, u, 0x430802)) {
        const auto facing = m.u8(u + 20, 0x43082c);
        const auto turn = rng.next() % 100 <= 25 ? 7 : 1;
        m.w8(u + 20, (facing + turn) % 8, 0x430886);
        return {};
    }
    if (m.u32(u + 8, 0x4308cd) && !(m.u8(t + 20, 0x4308e4) & 1)) {
        take(cancel_events(m, id, 0));
        take(flag_op(m, t + 20, 1, 2));
        take(start_unit_move(m, maps, id));
    }
    if (state == 1 || state == 0x72) return {};
    if (state) {
        // 0x430a4d reads both points before dispatching on the state.
        m.w8(t + 37, 0, 0x430a4d);
        const auto position = take(thing_position(m, id));
        if (const auto head = m.u32(u + 4, 0x42e09e)) (void)m.u32(head, 0x42e0a8);
        if (m.u8(t, 0x430a5f) == 8 || m.u8(t, 0x430a5f) == 9) return {0, 0x430a61};
        // 0x430c91..0x430ca7 and 0x430d52..0x430da7 return after the lookups.
        if (state < 7 || state == 9 || state == 18 || state == 83 || (state > 84 && state != 104))
            return {};
        if (state == 10) {
            // 0x431e4c. Event 4 clears just the terrain bits in the
            // facing cell. Preserve the chain and the passability maps.
            take(advance_unit_frame(m, t));
            if (!(m.u8(t + 20, 0x431e5f) & 16)) return {};
            take(flag_op(m, t + 20, 16, 2));
            const auto here = take(thing_position(m, id));
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            const auto dir = 0x4b3ac4 + 4 * m.u8(u + 20, 0x431f08);
            const auto y = static_cast<std::int16_t>(here >> 16) + static_cast<std::int16_t>(m.u16(dir + 2, 0x431f13));
            const auto x = static_cast<std::int16_t>(here) + static_cast<std::int16_t>(m.u16(dir, 0x431f55));
            const auto cell = 0x4f1f29 + 2 * (192 * y + x);
            m.w8(cell, m.u8(cell, 0x431f67) & 7, 0x431f67);
            return {};
        }
        if (state == 81 || state == 82 || state == 84) {
            // State 81 stops on frame seven. Reveals finish on the wrap to zero.
            take(advance_unit_frame(m, t));
            const auto check = state == 81 ? 0x430f0b : state == 82 ? 0x430ea2 : 0x430e39;
            if (m.u8(t + 8, check) == (state == 81 ? 7 : 0)) {
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                m.w16(u + 2, 0, state == 81 ? 0x430f5c : state == 82 ? 0x430ef3 : 0x430e8a);
            }
            return {};
        }
        if (state == 49) {
            repair(m, maps, id, t, u, position, false, [&] { take(advance_unit_frame(m, t)); },
                   [this](unsigned msg) { resource_message(msg, 160); });
            return {};
        }
        if (state == 17) {
            drop_items(id, 3);
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            return {};
        }
        if (state >= 50 && state <= 69) {
            if (!(m.u8(t + 16, 0x430b8d) & 2)) {
                take(advance_unit_frame(m, t));
                if (m.u8(t + 8, 0x430bdb) != 3) return {};
            }
            cast_unit_spell(id, t, u, state);
            return {};
        }
        if (state >= 29 && state <= 48) {
            take(advance_unit_frame(m, t));
            if (!(m.u8(t + 21, 0x430b18) & 64)) return {};
            if (auto sound = owner_sound(t, 0x800201ef); sound.unported) return sound;
            const auto owner = m.u8(t + 24, 0x47c930);
            // 0x455a1c, AX training state, DX actor, plain RET.
            const auto race = m.u8(0x544122 + 257 * (owner - 1), 0x455a4b);
            for (unsigned i = 0; i < 6; ++i) {
                const auto entry = 0x4b6314 + 54 * race + 9 * i;
                if (m.u16(entry, 0x455a53) != state) continue;
                m.w8(u + 39, m.u8(u + 39, 0x455a7f) | m.u8(entry + 2, 0x455a79), 0x455a7f);
                break;
            }
            take(flag_op(m, t + 20, 0x4000, 2));
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            take(cancel_events(m, id, 14));
            m.w32(u + 97, 0, 0x455b09);
            return {};
        }
        if (state == 0x68) {
            take(advance_unit_frame(m, t));
            if (!m.u8(t + 8, 0x430db7)) {
                take(flag_op(m, t + 16, 0x20, 1));
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                m.w16(u + 2, 0, 0x430e21);
            }
            return {};
        }
        if (state >= 70 && state <= 72) {
            take(advance_unit_frame(m, t));
            if (m.u8(t + 8, 0x431292) == 3) pursuit_sound(id);
            build_vehicle(id, t, u);
            return {};
        }
        if (state >= 73 && state <= 80) {
            if (state == 73 && rng.next() % 20 < 5) m.w8(u + 20, rng.next() % 8, 0x43136e);
            take(advance_unit_frame(m, t));
            if (m.u8(t + 8, state == 76 ? 0x431403 : 0x4313a9) == 3) pursuit_sound(id);
            // 0x431394..0x4314c0 all call 0x42f364.
            finish_cell_action(id, t, u, state);
            return {};
        }
        if (state == 7 || state == 8) {
            if (m.u32(u + 8, 0x43152f)) return {};
            take(advance_unit_frame(m, t));
            if (m.u8(t + 8, 0x431540) == 3) pursuit_sound(id);
            const auto d = 0x4b3ac4 + 4 * m.u8(u + 20, 0x431d90);
            const int x = static_cast<std::int16_t>(position) + static_cast<std::int16_t>(m.u16(d, 0x431da8));
            const int y = static_cast<std::int16_t>(position >> 16) + static_cast<std::int16_t>(m.u16(d + 2, 0x431d9b));
            const bool cliff = state == 8;
            const unsigned kind = cliff ? 3 : 2;
            if (m.u32(t + 20, 0x4315da) & (1u << kind)) {
                gather_item(id, t, u, x, y, cliff);
                const auto step = finish_gathering(m, id, t, u, position, x, y, cliff);
                if (step == GatherStep::deliver) return_load(m, heap, maps, ai_trace, id, position, cliff);
                if (step == GatherStep::search) search_ground(id, position, cliff ? 2 : 1);
                // 0x431d19 reads the facing again after the search.
                if (cliff) {
                    const auto next = 0x4b3ac4 + 4 * m.u8(u + 20, 0x431d43);
                    take(remove_obstacle(m,
                        static_cast<std::int16_t>(position) + static_cast<std::int16_t>(m.u16(next, 0x431d5b)),
                        static_cast<std::int16_t>(position >> 16) + static_cast<std::int16_t>(m.u16(next + 2, 0x431d4e))));
                }
            } else if (!take(cliff ? cliff_ground(m, x, y) : open_ground(m, x, y))) {
                // 0x431dd8..0x431e3e, lost the facing cell before the event.
                take(cancel_events(m, id, kind));
                take(flag_op(m, t + 20, 1u << kind, 2));
                if (m.u8(u + 38, 0x431dff) & 2) take(flag_op(m, u + 35, 0x2000000, 2));
                else search_ground(id, position, cliff ? 2 : 1);
            }
            return {};
        }
        // The training states draw a direction before advancing the animation.
        if (rng.next() % 20 < 5) {
            constexpr unsigned facing_sites[] = {0x4320f3, 0x432293, 0x432439, 0x43278f, 0x4325ad};
            constexpr unsigned training_sites[] = {0x43290a, 0x432a9e, 0x432d22, 0x432be0};
            const auto site = state >= 20 && state <= 24 ? facing_sites[state - 20] :
                              state >= 25 ? training_sites[state - 25] :
                              state == 19 ? 0x431fbc : 0x430fb1 + 0x85 * (state - 11);
            m.w8(u + 20, rng.next() % 8, site);
        }
        take(advance_unit_frame(m, t));
        if (state == 19) {
            if (!(m.u8(t + 21, 0x431fd7) & 8)) return {};
            if (auto sound = owner_sound(t, 0x800201ef); sound.unported) return sound;
            take(flag_op(m, t + 20, 0x800, 2));
            m.w32(u + 97, 0, 0x43201b);
            if (!finish_research(id)) refund_research(m, id, t);
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            take(cancel_events(m, id, 11));
            const auto owner = m.u8(t + 24, 0x432086);
            if (m.u8(0x544194 + 257 * (owner - 1), 0x432091) & 8) leave_house(id);
            return {};
        }
        if (state >= 20 && state <= 24) {
            struct Sites {
                unsigned ready, selected, redraw, owner, computer, local, read_count, write_count;
            };
            constexpr Sites training[] = {
                {0x432110, 0x4321d8, 0x4321e1, 0x4321ea, 0x4321f5, 0x432220, 0x43220a, 0x43220a},
                {0x4322ae, 0x432379, 0x432382, 0x43238b, 0x432396, 0x4323c6, 0x4323a6, 0x4323b2},
                {0x432454, 0x43251f, 0x432528, 0x432531, 0x43253c, 0x432220, 0x432555, 0x432555},
                {0x4327aa, 0x432875, 0x43287e, 0x432887, 0x432892, 0x4323c6, 0x4328a6, 0x4328b2},
                {0x4325ca, 0x4326cd, 0x4326d6, 0x4326df, 0x4326ea, 0x43271c, 0x4326fa, 0x432706},
            };
            const auto& site = training[state - 20];
            if (!(m.u8(t + 21, site.ready) & 32)) return {};
            // Event 13. Apply the byte changes before releasing the AI slot.
            if (auto sound = owner_sound(t, 0x800201ef); sound.unported) return sound;
            take(flag_op(m, t + 20, 0x2000, 2));
            if (state == 20) {
                m.w8(u + 26, m.u8(u + 26, 0x43216c) + 1, 0x432177);
                take(flag_op(m, u + 35, 1, 1));
            } else if (state == 21) {
                m.w8(u + 30, m.u8(u + 30, 0x432306) + 1, 0x432311);
                take(flag_op(m, u + 35, 2, 1));
            } else if (state == 22) {
                m.w8(u + 28, m.u8(u + 28, 0x4324ac) + 4, 0x4324b7);
                take(flag_op(m, u + 35, 4, 1));
            } else if (state == 23) {
                m.w8(u + 29, m.u8(u + 29, 0x432802) + 2, 0x43280d);
                take(flag_op(m, u + 35, 16, 1));
            } else {
                m.w8(u + 27, m.u8(u + 27, 0x432609) + 1, 0x432609);
                m.w8(u + 29, std::max(0, m.u8(u + 29, 0x43261f) - 2), 0x432648);
                take(flag_op(m, u + 35, 8, 1));
            }
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            take(cancel_events(m, id, 13));
            if (m.u8(t + 16, site.selected) & 1)
                m.w8(0x4b264c, m.u8(0x4b264c, site.redraw) | 4, site.redraw);
            const auto owner = m.u8(t + 24, site.owner);
            if (!(m.u8(0x544194 + 257 * (owner - 1), site.computer) & 8))
                m.w32(u + 97, 0, site.local);
            else {
                const auto count = 0x588070 + 0x7628 * owner;
                m.w32(count, m.u32(count, site.read_count) - 1, site.write_count);
                leave_house(id);
            }
            return {};
        }
        if (state >= 25 && state <= 28) {
            constexpr unsigned ready[] = {0x432927, 0x432abb, 0x432d3f, 0x432bfd};
            if (m.u8(t + 21, ready[state - 25]) & 16) {
                if (auto sound = owner_sound(t, 0x800201ef); sound.unported) return sound;
                take(flag_op(m, t + 20, 0x1000, 2));
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                take(cancel_events(m, id, 12));
                finish_training(id, state);
                return {};
            }
            if (take(find_event(m, id, 12))) return {};
            // 0x4329cb, 0x432b6f, 0x432df1 and 0x432cb1 use the high
            // words of two dwords to recover a missing event 12.
            constexpr unsigned table[] = {0x4b627a, 0x4b622a, 0x4b623e, 0x4b6252};
            auto row = table[state - 25];
            if (state == 25) {
                const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x4329cd), 0x4329d6);
                if (category == 2 || category == 9 || category == 7 || category == 5) {
                    row = 0x4b6202 + 10 * category;
                    if (unit_trace) unit_trace->training_row = {(row - 0x4b6202) / 2, m.u32(row, 0x432a22), 0};
                }
            }
            const auto index = static_cast<std::int16_t>(m.u32(row, 0x432a30) >> 16);
            const auto delay = m.u32(0x4b26b0 + 2 * index, 0x432a33) >> 16;
            take(add_event(m, id, delay, 12, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
            return {};
        }
        if (m.u8(t + 8, 0x430fbf + 0x85 * (state - 11)) == 3) pursuit_sound(id);
        // 0x42ea08, AX id, EBX 32, CX 5, stack thing pointer, RET 4.
        refresh_contact(id);
        if (m.u32(t + 20, 0x42ea2e) & 32)
            construction_tick(m, maps, t, id, [this](unsigned worker) { leave_house(worker); },
                              [this] { play_one_shot(0x800201df); });
        return {};
    }
    // 0x4308ed may have restarted movement. Consume the idle roll before testing the new flags.
    if (rng.next() % 1000 < 25 && !(m.u8(t + 16, 0x43096b) & 2) &&
        m.u8(u + 21, 0x43098f) != 2 && m.u8(u + 21, 0x43098f) != 3 && m.u8(t, 0x4309aa) != 2 &&
        !(m.u8(u + 0x25, 0x4309d1) & 1) && !(m.u8(u + 0x24, 0x4309da) & 4))
        m.w8(u + 0x14, rng.next() % 8, 0x430a04);
    m.w8(t + 0x25, 0, 0x430a0b);
    return {};
}
// 0x4376d3 -> 0x434fd4, AX worker, EDX unit, EBX position pointer, RET.
void MainMenu::deliver_load(unsigned id, unsigned u, unsigned here) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    const auto from = take(thing_position(m, id));
    // 0x434fed and 0x435034 draw before either slot is tested.
    const auto payout = [&]() -> unsigned {
        const auto roll = rng.next() % 100;
        return roll < 50 ? 100 : roll < 70 ? 200 : roll < 80 ? 300 : roll < 90 ? 400 : 500;
    };
    const unsigned amounts[] = {payout(), payout()};
    if (m.u8(t + 24, 0x4350bc) == m.u8(0x4b342c, 0x4350c3))
        m.w8(0x4b264c, m.u8(0x4b264c, 0x4350cb) | 1, 0x4350cb);
    if (m.u8(t + 16, 0x4350de) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x4350e8) | 4, 0x4350e8);
    for (const auto offset : {22, 24}) {
        const auto item = m.u16(u + offset, 0x4350ef);
        if (!item) continue;
        const auto type = m.u8(0x5044a0 + 124 * item, 0x43510d);
        // 0x434f64 and 0x434f9c dispatch the two slots independently.
        // A rejected second item leaves the first item's gathering state intact.
        const auto reset = [&] {
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
        };
        if (type == 0 || (type > 5 && type != 14)) {
            if (offset == 22 || m.u8(u + 21, 0x4357ba) == 9) reset();
            continue;
        }
        if (type == 4 || type == 5 || type == 14)
            take(stow_unit(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id));
        unsigned amount;
        switch (type) {
        case 1: amount = 200; break;
        case 2: amount = amounts[offset == 24]; break;
        case 3: amount = m.u16(0x5044b9 + 124 * item, 0x435090); break;
        case 4: amount = 2 * amounts[offset == 24]; break;
        default: amount = 100u * m.u16(0x5044b9 + 124 * item, 0x4352d1); break;
        }
        const auto owner = m.u8(0x5044b8 + 124 * m.u16(u, 0x4354d5), 0x4354e1);
        const auto funds = 0x544124 + 257u * (owner - 1);
        m.w32(funds, m.u32(funds, 0x435146) + amount, 0x435146);
        m.w32(funds + 4, m.u32(funds + 4, 0x435514) + amount, 0x435526);
        if (type <= 2) take(set_unit_state(m, id, type == 1 ? 7 : 8));
        else reset();
        remove_item(item);
        m.w16(u + offset, 0, 0x435491);
    }
    m.w16(u + 2, 0, 0x43581b);
    const auto subtype = m.u8(t, 0x435826);
    const auto category = m.u8(0x4b3c38 + 32 * subtype, 0x43582f);
    if ((category != 2 && category != 3 && subtype != 57 && subtype != 32) ||
        m.u32(u + 97, 0x435879) == 17) {
        // 0x435883 resets the worker before testing the saved return cell.
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
    }
    const auto goal = m.u32(u + 12, 0x4358c3);
    if ((goal & 65535) == 192) return;
    m.w16(u + 84, goal, 0x4358ec);
    m.w16(u + 86, goal >> 16, 0x4358f8);
    m.w8(u + 20, direction_to(here, goal), 0x435923);
    if (ai_trace) ai_trace->routes.push_back({id, from, goal, 0x42da38});
    if (take(unit_route(m, heap, id, from, goal)))
        take(start_unit_move(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id));
}

}  // namespace ww1
