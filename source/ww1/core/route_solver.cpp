#include "core/unit_route.hpp"
#include "core/region_map.hpp"
#include "core/walk_cost.hpp"

namespace ww1 {
namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

int x(unsigned p) { return static_cast<std::int16_t>(p); }
int y(unsigned p) { return static_cast<std::int16_t>(p >> 16); }
bool inside(unsigned p) { return x(p) >= 0 && x(p) <= 191 && y(p) >= 0 && y(p) <= 191; }

// 0x483cb4, AX mover, EDX start, EBX goal, ECX callback, plain RET.
// Search nodes are not waypoints. They have a running cost at +4,
// a forward link at +8 and a backward link at +12.
struct Search {
    Memory& m;
    Heap& heap;
    unsigned id;
    RouteTrace* trace;

    unsigned step(unsigned p, unsigned direction) const {
        const auto d = m.u32(0x4b3ac4 + 4 * direction, 0x483e87);
        return ((p + d) & 0xffff) | ((p & 0xffff0000) + (d & 0xffff0000));
    }

    unsigned occupant(unsigned kind, unsigned p) const {
        return take(thing_at(m, kind, x(p), y(p)));
    }

    unsigned node(unsigned p, unsigned cost) {
        const auto n = take(calloc_41056c(m, heap, 16));
        m.w32(n + 4, cost, 0x482602);
        m.w32(n, p, 0x482614);
        return n;
    }

    unsigned append(unsigned prev, unsigned p) {
        const auto n = node(p, 0xfffffff);
        m.w32(prev + 8, n, 0x48262a);
        m.w32(n + 12, prev, 0x48262f);
        const auto cost = take(step_cost(m, m.u32(prev, 0x482635), p, id));
        m.w32(n + 4, m.u32(prev + 4, 0x482644) + cost, 0x482650);
        return n;
    }

    struct Obstacles {
        bool moving = false;
        unsigned fixed = 0xffffffffu;
    };

    // 0x482184 and 0x4821cc, EAX packed cell, plain RET.
    void check_obstacle(unsigned p, Obstacles& seen) const {
        if (seen.fixed == 0xffffffffu) {
            const auto object = occupant(5, p);
            if (object && m.u8(0x5044a0 + 124 * object, 0x4821b1) == 1)
                seen.fixed = 192 * y(p) + x(p);
        }
        if (seen.moving) return;
        const auto unit = occupant(2, p);
        if (unit) {
            const auto t = 0x5044a0 + 124 * unit;
            if ((m.u8(t + 16, 0x4821fc) & 2) ||
                (m.u8(0x4ea7c5 + 120 * m.u16(t + 2, 0x482205), 0x482215) & 32))
                seen.moving = true;
        }
        const auto car = occupant(3, p);
        if (car && (m.u8(0x5044b0 + 124 * car, 0x48224b) & 2)) seen.moving = true;
    }

    // (-1,-1) is a real off-map step at the northwest corner.
    static constexpr unsigned no_turn = 0x80008000u;

    // 0x4823aa and 0x482747 rotate in opposite directions. A full
    // revolution enters the separate cleanup path.
    unsigned turn(unsigned p, unsigned& heading, unsigned side, unsigned stop, Obstacles& seen) {
        for (;;) {
            const auto next = step(p, heading);
            // 0x4825d0 / 0x482958 and 0x482dfe / 0x48312a disable
            // this side, leaving its off-map cursor separate from its tail.
            if (!inside(next)) return next;
            if (take(passable_for(m, id, next, 1))) return next;
            check_obstacle(next, seen);
            heading = (heading + (side ? 1 : 7)) % 8;
            if (heading == stop) return no_turn;
        }
    }

    struct Candidates {
        unsigned status, pair, first_turn;
        unsigned obstacle = 0xffffffffu;
    };

    // 0x482d56 / 0x483089 use only the side that ran out of turns.
    static Candidates blocked(const Obstacles& seen) {
        if (seen.moving) return {4, 0, 0};
        if (seen.fixed != 0xffffffffu) return {2, 0, 0, seen.fixed};
        return {1, 0, 0};
    }

    // 0x482268, AX mover, EDX approach, EBX exit, ECX first head
    // output, five more output pointers on the stack, RET 20.
    Candidates candidates(unsigned a, unsigned b) {
        const auto direction = direction_to(a, b);
        Obstacles seen[2];
        bool active[2]{true, true};
        unsigned cursor[2];
        unsigned heads[2], tails[2], heading[2], first[2], visits[2]{};
        for (unsigned side = 0; side < 2; ++side) {
            heads[side] = node(a, 0);
            check_obstacle(step(a, direction), seen[side]);
            heading[side] = (direction + (side ? 1 : 7)) % 8;
            first[side] = turn(a, heading[side], side, direction, seen[side]);
            if (first[side] == no_turn) {
                // 0x4824b6 and 0x4824cc see the same initial node. Watcom
                // free ignores an already clear allocation bit at 0x49c6fb.
                for (unsigned i = 0; i <= side; ++i) release(heads[i], 8);
                return blocked(seen[side]);
            }
            cursor[side] = first[side];
            active[side] = inside(cursor[side]);
            if (!active[side]) first[side] = no_turn;
            tails[side] = active[side] ? append(heads[side], first[side]) : heads[side];
        }
        int rotation = 0;
        for (;;) {
            const auto count = m.u32(0x612490, 0x4829dd) + 1;
            m.w32(0x612490, count, 0x4829dd);
            if (!active[0] && !active[1]) break;
            if (cursor[0] == b || cursor[1] == b) break;
            // 0x482a56 counts returns to either the approach or first turn.
            for (unsigned side = 0; side < 2; ++side) {
                const auto p = cursor[side];
                if ((p == a || p == first[side]) && ++visits[side] > 4)
                    active[side] = false;
            }
            if (count > 512) {
                release(heads[0], 8);
                release(heads[1], 8);
                return {seen[0].moving || seen[1].moving ? 4u : 1u, 0, 0};
            }
            for (unsigned side = 0; side < 2; ++side) {
                if (!active[side]) continue;
                const auto p = cursor[side];
                auto next = step(p, direction_to(p, b));
                if (next != b) {
                    // 0x482bc6 / 0x482efb start one octant inward on
                    // straight steps and two on diagonals.
                    auto& h = heading[side];
                    const int previous = h;
                    const auto inward = 1 + (h & 1);
                    h = (h + (side ? 8 - inward : inward)) % 8;
                    next = turn(p, h, side, h, seen[side]);
                    if (next == no_turn) {
                        // 0x482ce7 / 0x48301a release the left tail first,
                        // then walk both lists. Skip its second free as at
                        // 0x49c6fb in the original allocator.
                        take(free_4105a8(heap, tails[0]));
                        release(heads[0], 8, tails[0]);
                        release(heads[1], 8);
                        return blocked(seen[side]);
                    }
                    // 0x482e07 accumulates left turns in the range -4..3.
                    if (!side) rotation += (static_cast<int>(h) - previous + 12) % 8 - 4;
                }
                cursor[side] = next;
                if (!inside(next)) active[side] = false;
                else tails[side] = append(tails[side], next);
            }
        }
        // 0x4831ef / 0x48325a discard the unfinished side in forward order.
        for (unsigned side = 0; side < 2; ++side) {
            if (cursor[side] == b) continue;
            release(heads[side], 8);
            heads[side] = tails[side] = 0;
            if (seen[side].fixed != 0xffffffffu) active[side] = false;
        }
        const auto fixed = seen[0].fixed != 0xffffffffu ? seen[0].fixed : seen[1].fixed;
        if (!active[0] && visits[0] > 4 && rotation >= 0) {
            if (m.u8(0x6124a0, 0x48333e) == 3 && fixed != 0xffffffffu)
                return {2, 0, 0, fixed};
            return {3, 0, first[0]};
        }
        if (!active[0] && (visits[0] > 4 || !active[1])) {
            if (seen[0].moving || seen[1].moving) return {4, 0, 0};
            if (fixed != 0xffffffffu) return {2, 0, 0, fixed};
            if (visits[0] > 4) return {1, 0, 0};
        }
        return {0, make_pair(heads, tails), 0};
    }

    unsigned make_pair(const unsigned (&heads)[2], const unsigned (&tails)[2]) {
        // 0x483470, EAX/EDX and EBX/ECX are the two head/tail pairs.
        const auto pair = take(calloc_41056c(m, heap, 20));
        // 0x483482..0x48349b still allocate and free the empty pair.
        // A null return lets 0x484524 install a direct waypoint.
        if (!heads[0] && !tails[0] && !heads[1] && !tails[1]) {
            take(free_4105a8(heap, pair));
            return 0;
        }
        for (unsigned side = 0; side < 2; ++side) {
            m.w32(pair + 8 * side, heads[side], 0x4834a3);
            m.w32(pair + 8 * side + 4, tails[side], 0x4834a5);
            if (trace) {
                for (auto n = heads[side]; n; n = m.u32(n + 8, 0))
                    trace->chains[side].push_back({m.u32(n, 0), m.u32(n + 4, 0)});
            }
        }
        return pair;
    }

    void release(unsigned n, unsigned link, unsigned stop = 0) {
        while (n && n != stop) {
            const auto next = m.u32(n + link, 0x481fd3);
            take(free_4105a8(heap, n));
            n = next;
        }
    }

    // 0x481fbc, EAX left, EDX right, EBX direct cost, plain RET.
    void connect(unsigned left, unsigned right, unsigned cost) {
        const auto old = m.u32(right + 4, 0x481fc6);
        release(m.u32(left + 8, 0x481fc3), 8, right);
        m.w32(left + 8, right, 0x481fdf);
        release(m.u32(right + 12, 0x481fe2), 12, left);
        m.w32(right + 12, left, 0x481fff);
        const auto total = m.u32(left + 4, 0x482002) + cost;
        m.w32(right + 4, total, 0x482007);
        for (auto n = m.u32(right + 8, 0x48200a); n; n = m.u32(n + 8, 0x482016))
            m.w32(n + 4, m.u32(n + 4, 0x482013) + total - old, 0x482013);
    }

    unsigned direct_cost(unsigned left, unsigned right) {
        return take(walk_cost(m, id, m.u32(left, 0x48388d), m.u32(right, 0x483888)));
    }

    // 0x4834b4, EAX head, EDX tail output, plain RET.
    unsigned copy_chain(unsigned head, unsigned& tail) {
        unsigned first = 0;
        tail = 0;
        for (auto p = head; p; p = m.u32(p + 8, 0x48354d)) {
            const auto n = node(m.u32(p, 0x48350d), m.u32(p + 4, 0x483547));
            if (tail) {
                m.w32(tail + 8, n, 0x483541);
                m.w32(n + 12, tail, 0x483544);
            } else first = n;
            tail = n;
        }
        return first;
    }

    // 0x4835a0, AX mover, EDX and EBX pairs, plain RET. Each approach
    // needs its own copy of each exit because connect frees skipped nodes.
    unsigned merge(unsigned left, unsigned right) {
        const auto result = take(calloc_41056c(m, heap, 20));
        unsigned starts[4]{}, exits[4]{}, ends[4]{};
        for (unsigned side = 0; side < 2; ++side) {
            starts[2 * side] = m.u32(left + 8 * side, 0x4835b9);
            unsigned unused_tail;
            starts[2 * side + 1] = copy_chain(starts[2 * side], unused_tail);
        }
        for (unsigned side = 0; side < 2; ++side) {
            exits[side] = m.u32(right + 8 * side, 0x4835bb);
            ends[side] = m.u32(right + 8 * side + 4, 0x483611);
            exits[side + 2] = copy_chain(exits[side], ends[side + 2]);
        }
        for (unsigned i = 0; i < 4; ++i) {
            bool joined = false;
            for (auto a = starts[i]; a && !joined;) {
                for (auto b = ends[i]; b; b = m.u32(b + 12, 0x48363e)) {
                    if (const auto cost = direct_cost(a, b)) {
                        connect(a, b, cost);
                        exits[i] = 0;
                        joined = true;
                        break;
                    }
                }
                if (!joined) a = m.u32(a + 8, 0x483649);
            }
            if (!joined) ends[i] = 0;
        }
        // 0x483564, EAX/EDX and EBX/ECX head/tail pairs, two output
        // pointers on the stack, RET 8. Signed costs, first wins ties.
        unsigned losers[2];
        for (unsigned side = 0; side < 2; ++side) {
            const auto i = 2 * side;
            const auto a = ends[i], b = ends[i + 1];
            const bool second = !a || (b &&
                static_cast<std::int32_t>(m.u32(a + 4, 0x483587)) >
                static_cast<std::int32_t>(m.u32(b + 4, 0x48358a)));
            const auto chosen = i + second;
            const auto head = ends[chosen] ? starts[chosen] : 0;
            m.w32(result + 8 * side, head, 0x48358f);
            m.w32(result + 8 * side + 4, ends[chosen], 0x483591);
            losers[side] = head == starts[i] ? starts[i + 1] : starts[i];
        }
        for (auto n : exits) release(n, 8);
        for (auto n : losers) release(n, 8);
        if (trace) {
            for (unsigned side = 0; side < 2; ++side) {
                auto& chain = trace->merged[side];
                chain.clear();
                for (auto n = m.u32(result + 8 * side, 0); n; n = m.u32(n + 8, 0))
                    chain.push_back({m.u32(n, 0), m.u32(n + 4, 0)});
            }
        }
        return result;
    }

    // 0x483868, AX id, EDX optional source, EBX head, ECX destination.
    unsigned extend(unsigned start, unsigned head, unsigned end) {
        auto cur = head;
        if (m.u32(end + 12, 0x483877)) cur = end;
        else {
            while (cur) {
                if (const auto cost = direct_cost(cur, end)) {
                    connect(cur, end, cost);
                    break;
                }
                cur = m.u32(cur + 8, 0x4838a8);
            }
        }
        if (!start) return head;
        while (cur) {
            if (const auto cost = direct_cost(start, cur)) {
                connect(start, cur, cost);
                break;
            }
            cur = m.u32(cur + 12, 0x4838d4);
        }
        return start;
    }

    // 0x483b58, AX id, EDX head, EBX tail, plain RET.
    void shorten(unsigned head, unsigned tail) {
        unsigned count = 0;
        for (auto a = head; a; a = m.u32(a + 8, 0x483c20)) {
            auto b = tail;
            while (b && b != a && b != m.u32(a + 8, 0x483b99)) {
                if (++count == 512) {
                    m.w32(0x612494, count, 0x483c2b);
                    return;
                }
                m.w32(0x612494, count, 0x483bb1);
                if (const auto cost = direct_cost(a, b)) {
                    release(m.u32(a + 8, 0x483bcc), 8, b);
                    m.w32(a + 8, b, 0x483bcf);
                    m.w32(b + 12, a, 0x483bd2);
                    // 0x483bf3 subtracts the new cost from the old,
                    // then 0x483c03 ADDS that difference.
                    const auto delta = m.u32(b + 4, 0x483bee) - (m.u32(a + 4, 0x483beb) + cost);
                    for (auto n = b; n; n = m.u32(n + 8, 0x483c06))
                        m.w32(n + 4, m.u32(n + 4, 0x483c03) + delta, 0x483c03);
                } else b = m.u32(b + 12, 0x483c15);
            }
        }
        m.w32(0x612494, count, 0x483c2b);
    }

    // 0x4838e8, EAX tail -> EAX first waypoint. Exclude the source.
    unsigned convert(unsigned n) {
        unsigned head = 0;
        while (n && m.u32(n + 12, 0x4838f2)) {
            const auto point = take(calloc_41056c(m, heap, 12));
            m.w32(point, m.u32(n, 0x4838f8), 0x4403eb);
            m.w32(point + 8, head, 0x4838ff);
            head = point;
            const auto prev = m.u32(n + 12, 0x483906);
            take(free_4105a8(heap, n));
            n = prev;
        }
        take(free_4105a8(heap, n));
        return head;
    }

    // 0x48447c and 0x4841f6 use 0x483c3c for each forward chain.
    void release_pairs(unsigned pair) {
        while (pair) {
            const auto after = m.u32(pair + 16, 0x484484);
            release(m.u32(pair, 0x484482), 8);
            release(m.u32(pair + 8, 0x48448c), 8);
            take(free_4105a8(heap, pair));
            pair = after;
        }
    }

    // 0x483920, AX mover, EDX in/out cell, EBX goal, ECX component, RET.
    // Only the first blocked cell of each later run determines a match.
    unsigned component_exit(unsigned p, unsigned to, unsigned component, unsigned goal) const {
        auto saved = p;
        while (p != to && inside(p)) {
            if (!take(passable_for(m, id, p, 1))) {
                const bool same = m.u32(0x5e1dd0 + 4 * (192 * y(p) + x(p)), 0x4839c2) == component;
                for (;;) {
                    p = step(p, direction_to(p, to));
                    const auto house = occupant(1, p);
                    if (!inside(p)) return saved;
                    if (take(passable_for(m, id, p, 1)) && (!house || house == goal)) break;
                }
                if (same) saved = p;
            }
            if (p != to) p = step(p, direction_to(p, to));
        }
        return saved;
    }

    bool run(unsigned from, unsigned to, unsigned u, unsigned callback) {
        const auto goal = occupant(1, to), source = occupant(1, from);
        m.w32(0x61249c, from, 0x483d14);
        m.w32(0x612498, to, 0x483d2f);
        m.w32(0x612490, 0, 0x483d45);
        m.w8(0x6124a0, 0, 0x483d4b);
        const auto door = goal ? house_entrance(m, goal) : 0;
        // 0x483f29 and 0x484064 accept the destination building only
        // when the cell is its entrance or has a clear walk to it.
        const auto accessible = [&](unsigned cell, unsigned house) {
            return take(passable_for(m, id, cell, 1)) &&
                   (!house || (house == goal && (cell == door || take(walk_cost(m, id, cell, door)))));
        };
        // 0x483db6 starts the scan at the exit of a different source
        // building. A unit standing on the exit needs no extra waypoint.
        const auto origin = source && source != goal ? house_entrance(m, source) : from;
        const bool leaving = origin != from;
        if (leaving && !take(passable_for(m, id, origin, 1))) return false;
        unsigned pair = 0, last = 0;
        auto p = origin;
        while (p != to) {
            const auto before = p;
            p = step(p, direction_to(p, to));
            if (p == to) break;
            const auto house = occupant(1, p);
            if (!inside(p)) throw Unmapped{0x484225};
            if (accessible(p, house)) continue;
            const auto component = m.u32(0x5e1dd0 + 4 * (192 * y(p) + x(p)), 0x483f8b);
            do {
                p = step(p, direction_to(p, to));
                const auto h = occupant(1, p);
                if (!inside(p)) throw Unmapped{0x48409a};
                if (accessible(p, h) && take(cells_connected(m, x(from), y(from), x(p), y(p)))) break;
                if (p == to) {
                    release_pairs(pair);
                    return false;
                }
            } while (true);
            if (component) {
                const auto exit = component_exit(p, to, component, goal);
                if (trace) trace->component_exits.push_back({p, exit});
                p = exit;
            }
            const auto result = candidates(before, p);
            const auto previous = m.u8(0x6124a0, 0x48333e);
            m.w8(0x6124a0, result.status, 0x484193);
            if (result.status == 2) {
                // 0x4843ae saves the displaced order only on first entry.
                const auto u = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * id, 0x4843bb);
                const auto order = m.u32(u + 97, 0x4843d4);
                if (order != 11) {
                    m.w8(u + 105, m.u8(u + 21, 0x4843da), 0x4843dd);
                    m.w16(u + 106, m.u16(u + 2, 0x4843e0), 0x4843e4);
                    m.w32(u + 108, order, 0x4843eb);
                    m.w32(u + 112, m.u32(u + 101, 0x4843f1), 0x4843f7);
                    const auto old = m.u32(u + 84, 0x4843ee);
                    m.w32(u + 116, inside(old) ? 192 * y(old) + x(old) : 0xc03f, 0x484432);
                }
                m.w16(u + 84, x(to), 0x484441);
                m.w16(u + 86, y(to), 0x48444e);
                m.w32(u + 97, 11, 0x48446a);
                m.w32(u + 101, result.obstacle, 0x484479);
            }
            if (result.status == 1 || result.status == 2 || result.status == 4) {
                release_pairs(pair);
                return result.status == 4;
            }
            auto next = result.pair;
            if (result.status == 3) {
                if (previous == 3) {
                    // 0x4841b5 shortens the goal to the previous approach
                    // and removes the temporary pair from the list.
                    to = m.u32(m.u32(last, 0x4841b5), 0x4841b7);
                    if (pair == last) pair = 0;
                    else {
                        auto prev = pair;
                        while (m.u32(prev + 16, 0x4841e1) != last) prev = m.u32(prev + 16, 0x4841ef);
                        m.w32(prev + 16, 0, 0x4841e6);
                    }
                    release_pairs(last);
                    break;
                }
                // 0x4842ae resumes the scan at the first left turn.
                p = result.first_turn;
                const auto start = node(before, 0);
                const auto end = append(start, p);
                next = make_pair({start, 0}, {end, 0});
            }
            if (last) m.w32(last + 16, next, 0x48439b);
            else pair = next;
            last = next;
        }
        if (!pair) {
            // 0x4844e9 allocates the exit first, even when it equals the goal.
            const auto waypoint = [&](unsigned cell) {
                const auto point = take(calloc_41056c(m, heap, 12));
                m.w32(point, cell, 0x4403eb);
                return point;
            };
            unsigned head = 0;
            if (leaving) {
                head = waypoint(origin);
                m.w32(head + 8, waypoint(to), 0x484503);
            } else if (from != to) head = waypoint(to);
            install_route(m, heap, u, head, callback);
            return true;
        }
        while (const auto next = m.u32(pair + 16, 0x484552)) {
            const auto after = m.u32(next + 16, 0x484562);
            const auto combined = merge(pair, next);
            m.w32(combined + 16, after, 0x48456a);
            take(free_4105a8(heap, next));
            take(free_4105a8(heap, pair));
            pair = combined;
        }
        unsigned ends[2]{};
        for (unsigned side = 0; side < 2; ++side) {
            const auto head = m.u32(pair + 8 * side, 0x48459b);
            const auto tail = m.u32(pair + 8 * side + 4, 0x484636);
            if (!head) continue;
            const auto start = m.u32(head, 0x4845b4) == from ? 0 : node(origin, 0);
            ends[side] = m.u32(tail, 0x48463c) == to ? tail : node(to, 0xfffffff);
            const auto first = extend(start, head, ends[side]);
            shorten(first, ends[side]);
            // 0x48470b / 0x48486e prepend the actual source only after
            // shortening so the exit survives conversion to waypoints.
            if (leaving) connect(node(from, 0xfffffff), first, 0);
            if (trace) trace->costs[side] = m.u32(ends[side] + 4, 0);
        }
        const bool second = !ends[0] || (ends[1] &&
            static_cast<std::int32_t>(m.u32(ends[1] + 4, 0x484889)) <
            static_cast<std::int32_t>(m.u32(ends[0] + 4, 0x48488c)));
        install_route(m, heap, u, convert(ends[second]), callback);
        release(ends[!second], 12);
        take(free_4105a8(heap, pair));
        return true;
    }
};
}  // namespace

bool solve_detour(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to, unsigned u, unsigned callback, RouteTrace* trace) {
    return Search{m, heap, id, trace}.run(from, to, u, callback);
}
}  // namespace ww1
