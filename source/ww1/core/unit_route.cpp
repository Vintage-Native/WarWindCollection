#include "core/unit_route.hpp"
#include "core/pass_maps.hpp"
#include "core/boarding.hpp"
#include "core/cars.hpp"
#include "core/region_map.hpp"
#include "core/things.hpp"
#include "core/walk_cost.hpp"
#include <algorithm>
#include <cstdlib>

namespace ww1 {
namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

int x(unsigned p) { return static_cast<std::int16_t>(p); }
int y(unsigned p) { return static_cast<std::int16_t>(p >> 16); }

// 0x47f980
unsigned label(const Memory& m, unsigned p) {
    if (x(p) < 0 || x(p) > 191 || y(p) < 0 || y(p) > 191) return 0;
    return m.u8(0x605dd0 + 192 * y(p) + x(p), 0x47f9a3);
}

// 0x440778 chooses the pass map using the current mover class.
bool open_cell(const Memory& m, unsigned p) {
    const int cell = 192 * y(p) + x(p);
    const auto mode = m.u8(0x57f1ae, 0x4407b4);
    const auto base = !mode ? 0x57cd90 : mode == 2 ? 0x57df90 : mode == 3 ? 0x57bb90 : 0x57a990;
    return m.u8(base + cell / 8, 0x440804) & m.u8(0x4b48b4 + cell % 8, 0x44080a);
}

// 0x443b64 and 0x443278 select the same footprint refresh on
// entry and restoration. The table index is movement class minus one.
void refresh_mover(Memory& m, std::span<std::uint8_t> maps, unsigned pos, unsigned sub) {
    if (sub > 4 || sub == 3) return;
    const auto map = sub == 2 ? FootprintMap::mover_minus3 :
                     sub == 1 ? FootprintMap::mover_minus2 : FootprintMap::mover_minus6;
    for (const auto delta : {0u, 1u, 0x10001u, 0x10000u})
        take(refresh_footprints(m, maps, map, x(pos) + x(delta), y(pos) + y(delta)));
}

}  // namespace

// 0x441ae8, EAX blocked goal, DL direction toward the mover, BX id,
// ECX source x and stack source y (RET 4).
static unsigned ring_search(Memory& m, unsigned id, unsigned from, unsigned to, unsigned direction,
                            std::vector<unsigned>* visits = nullptr) {
    const auto house = take(thing_at(m, 1, x(to), y(to)));
    const auto step = m.u32(0x4b3ac4 + 4 * direction, 0x441b8d);
    const auto clamp = [](int v) { return std::clamp(v, 0, 191); };
    int left = x(to), right = left, top = y(to), bottom = top;
    int col = clamp(left + x(step)), row = clamp(top + y(step));
    int start_col = col, start_row = row;
    unsigned heading = (((direction + 1) & 6) + 2) & 7;
    unsigned candidate;
    for (;;) {
        candidate = col | (row << 16);
        if (visits) visits->push_back(candidate);
        if (open_cell(m, candidate) && take(passable_for(m, id, candidate, 1)) &&
            (house || !take(thing_at(m, 1, col, row))) && take(cells_connected(m, col, row, x(from), y(from))))
            break;
        // 0x441c93 accepts the current point when the vertical span is exhausted.
        if (top == 0 && bottom == 191) break;
        const auto delta = m.u32(0x4b3ac4 + 4 * heading, 0x441cbc);
        col = clamp(col + x(delta));
        row = clamp(row + y(delta));
        // Turn after crossing a bound, or on reaching a clipped map edge.
        if ((heading == 0 && (row < top || row == 0)) ||
            (heading == 2 && (col > right || col == 191)) ||
            (heading == 4 && (row > bottom || row == 191)) ||
            (heading == 6 && (col < left || col == 0)))
            heading = (heading + 2) & 7;
        // 0x441dbc advances the start marker, leaving the cursor on the
        // repeated point for the next pass through the occupancy checks.
        if (col == start_col && row == start_row) {
            start_col = clamp(start_col + x(step));
            start_row = clamp(start_row + y(step));
            left = clamp(left - 1);
            right = clamp(right + 1);
            top = clamp(top - 1);
            bottom = clamp(bottom + 1);
        }
    }
    return candidate;
}

unsigned search_destination(Memory& m, unsigned id, unsigned from, unsigned to, std::vector<unsigned>* visits) {
    return ring_search(m, id, from, to, direction_to(to, from), visits);
}

unsigned house_entrance(const Memory& m, unsigned house) {
    const auto t = 0x5044a0 + 124 * house;
    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x441f12);
    const auto col = m.u16(t + 4, 0x441f2c) + m.u16(type + 3, 0x441f33);
    const auto row = m.u16(t + 6, 0x441f3e) + m.u16(type + 5, 0x441f45);
    return (col & 65535u) | (unsigned(row) << 16);
}

unsigned ring_point(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to, unsigned direction) {
    const auto candidate = ring_search(m, id, from, to, direction);
    const auto point = take(calloc_41056c(m, heap, 4));
    m.w32(point, candidate, 0x441e92);
    m.w32(0x57f1a4, route_distance(m, candidate, to), 0x441ea8);
    return point;
}

namespace {
// 0x441eb8, EAX requested cell, DL direction to entrance, BX mover,
// ECX reference x and stack reference y, RET 4. Returns an allocated point.
unsigned building_point(Memory& m, Heap& heap, unsigned id, unsigned to, unsigned door, unsigned reference) {
    const auto point = take(calloc_41056c(m, heap, 4));
    const auto open = [&](unsigned cell) {
        return open_cell(m, cell) && take(passable(m, id, x(cell), y(cell), 1));
    };
    if (open(door)) {
        m.w32(point, to, 0x441f84);
        while (to != door) {
            if (open(to) && take(walk_cost(m, id, door, to))) break;
            const auto step = m.u32(0x4b3ac4 + 4 * direction_to(to, door), 0x441ffa);
            to = ((to + step) & 65535) | ((to & 0xffff0000) + (step & 0xffff0000));
            m.w32(point, to, 0x442004);
        }
        return point;
    }
    const auto south = door + 0x10000u;
    m.w32(point, south, 0x442021);
    if (open(south)) return point;
    take(free_4105a8(heap, point));
    // 0x442089 keeps the original direction and reference coordinates.
    return ring_point(m, heap, id, reference, south, direction_to(to, door));
}

unsigned alternative(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to, bool queued) {
    if (const auto house = take(thing_at(m, 1, x(to), y(to)))) {
        const auto door = house_entrance(m, house);
        const auto point = building_point(m, heap, id, to, door, door);
        const auto candidate = m.u32(point, 0x444199);
        // 0x444199 retains the point. The consumer frees it via the CRT.
        if (queued) take(free_4105a8(heap, point));
        return candidate;
    }
    const auto point = ring_point(m, heap, id, from, to, direction_to(to, from));
    const auto candidate = m.u32(point, 0x444216);
    const auto original = route_distance(m, from, to);
    const auto proposed = route_distance(m, candidate, to);
    take(free_4105a8(heap, point));
    return original > proposed ? candidate : 0xffffffffu;
}

// 0x4420fc tests every step including the goal, excluding the source.
bool direct(const Memory& m, unsigned from, unsigned to) {
    while (from != to) {
        const auto step = m.u32(0x4b3ac4 + 4 * direction_to(from, to), 0x442135);
        from = ((from + step) & 0xffff) | ((from & 0xffff0000) + (step & 0xffff0000));
        if (!open_cell(m, from)) return false;
    }
    return true;
}

constexpr unsigned route_queue = 0x5e1dc0;

// 0x47db40, EAX request, plain RET. After insertion the scan
// continues at the successor of the node we just passed.
void insert_request(Memory& m, Heap& heap, unsigned request) {
    auto head = m.u32(route_queue, 0x47db45);
    unsigned prev = 0;
    bool inserted = false;
    for (auto cur = head; cur; prev = cur, cur = m.u32(cur + 26, 0x47dbca)) {
        if (!inserted && static_cast<std::int32_t>(m.u32(cur + 22, 0x47db65)) <
                         static_cast<std::int32_t>(m.u32(request + 22, 0x47db68))) {
            if (prev) m.w32(prev + 26, request, 0x47db71);
            else head = request;
            m.w32(request + 26, cur, 0x47db7d);
            inserted = true;
        } else if (m.u16(request, 0x47db82) == m.u16(cur, 0x47db85)) {
            m.w32(route_queue, head, 0x47db8a);
            if (inserted) {
                m.w32(prev + 26, m.u32(cur + 26, 0x47dbbb), 0x47dbbe);
                take(free_4105a8(heap, cur));
            } else {
                // Preserve the original node, accumulated priority and link.
                for (unsigned off = 2; off <= 18; off += 4)
                    m.w32(cur + off, m.u32(request + off, 0x47db94), 0x47db97);
                take(free_4105a8(heap, request));
            }
            return;
        }
    }
    m.w32(route_queue, head ? head : request, 0x47dbd1);
    if (prev && !inserted) m.w32(prev + 26, request, 0x47dbdb);
}

// 0x47dc00, AX id, EDX/EBX start, ECX goal x, stack goal y and mode,
// RET 8. Modes 0 and 1 select replacement and prepend respectively.
void queue_route(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to, unsigned u, unsigned mode) {
    const auto node = take(calloc_41056c(m, heap, 30));
    // 0x47dc39 checks goal x twice, leaving goal y without a lower bound.
    if (x(from) < 0 || x(from) > 191 || x(to) < 0 || x(to) > 191 ||
        y(from) < 0 || y(from) > 191 || y(to) > 191) throw Unmapped{0x47dc5d};
    m.w16(node, id, 0x47dc6e);
    m.w32(node + 2, x(from), 0x47dc71);
    m.w32(node + 14, y(to), 0x47dc74);
    m.w32(node + 18, mode, 0x47dc7b);
    m.w32(node + 6, y(from), 0x47dc80);
    m.w32(node + 10, x(to), 0x47dc86);
    // 0x47daa8, AX id, plain RET. The vehicle uses its action byte.
    const auto t = 0x5044a0 + 124 * id;
    unsigned priority;
    if (m.u8(t + 1, 0x47dab9) == 3) {
        priority = m.u8(u + 20, 0x47db24) == 1 ? 265 : 10;
    } else {
        const auto sub = m.u8(t, 0x47dad6);
        priority = m.u8(0x4b3c3b + 32 * sub, 0x47dadf);
        if (m.u8(u + 21, 0x47daf5) == 1) priority += 255;
    }
    m.w32(node + 22, priority, 0x47dc8e);
    m.w32(node + 26, 0, 0x47dc93);
    insert_request(m, heap, node);
}

}  // namespace

bool cancel_route_request(Memory& m, Heap& heap, unsigned id) {
    for (unsigned link = route_queue; auto node = m.u32(link, 0x47da68); link = node + 26) {
        if (m.u16(node, 0x47da73) != id) continue;
        m.w32(link, m.u32(node + 26, 0x47da7c), 0x47da7f);
        take(free_4105a8(heap, node));
        return true;
    }
    return false;
}

// 0x42da38 takes AX thing and EDX list. Waypoint links are at +8.
void replace_route(Memory& m, Heap& heap, unsigned u, unsigned head) {
    for (auto old = m.u32(u + 4, 0x42da5c); old;) {
        const auto next = m.u32(old + 8, 0x42da69);
        heap.free(old);
        old = next;
    }
    m.w32(u + 4, head, 0x42da90);
    while (head) {
        const auto next = m.u32(head + 8, 0x42da9b);
        if (!next) break;
        head = next;
    }
    m.w32(u + 8, head, 0x42dac1);
}

// 0x42dacc, AX thing and EDX incoming chain, plain RET. The caller
// already resolved the unit slot. Compare packed coordinates, not pointers.
void install_route(Memory& m, Heap& heap, unsigned u, unsigned head, unsigned callback) {
    if (callback == 0x42da38 || callback == 0x43c6a4) return replace_route(m, heap, u, head);
    // Vehicle callbacks take AX id and EDX list, plain RET. The slot is resolved above.
    if (callback == 0x43c740 || callback == 0x43c838) {
        if (!head) return;
        auto tail = head;
        while (const auto next = m.u32(tail + 8, 0x43c751)) tail = next;
        const auto last = m.u32(u + 8, 0x43c77c);
        if (callback == 0x43c740) {
            // The vehicle retains duplicate coordinates, including the old head.
            if (!last) m.w32(u + 8, tail, 0x43c785);
            m.w32(tail + 8, m.u32(u + 4, 0x43c7aa), 0x43c7b1);
            m.w32(u + 4, head, 0x43c7c6);
        } else {
            if (last) m.w32(last + 8, head, 0x43c870);
            else m.w32(u + 4, head, 0x43c875);
            m.w32(u + 8, tail, 0x43c8a3);
        }
        return;
    }
    if (callback != 0x42dacc && callback != 0x42df78) throw Unmapped{callback};
    if (!head) return;
    auto tail = head;
    while (const auto next = m.u32(tail + 8, 0x42dada)) tail = next;
    // 0x42df78, AX thing, EDX incoming chain, RET. Append at
    // the existing tail, or install the head when the route was empty.
    if (callback == 0x42df78) {
        const auto last = m.u32(u + 8, 0x42dfa4);
        if (last) m.w32(last + 8, head, 0x42dfae);
        else m.w32(u + 4, head, 0x42dfb3);
        m.w32(u + 8, tail, 0x42dfdf);
        return;
    }
    const auto old = m.u32(u + 4, 0x42db03);
    const auto last = m.u32(u + 8, 0x42dbfe);
    const auto discard = [&] {
        while (head) {
            const auto next = m.u32(head + 8, 0x42db29);
            take(free_4105a8(heap, head));
            head = next;
        }
    };
    if (old && m.u32(head, 0x42db13) == m.u32(old, 0x42db16)) return discard();
    if (old && m.u32(old, 0x42db5e) == m.u32(tail, 0x42db61)) {
        m.w32(tail + 8, m.u32(old + 8, 0x42db74), 0x42db79);
        if (old == last) m.w32(u + 8, tail, 0x42db9b);
        take(free_4105a8(heap, old));
    } else {
        if (!last) m.w32(u + 8, tail, 0x42dc08);
        else if (m.u32(last, 0x42dc12) == m.u32(tail, 0x42dc15) ||
                 m.u32(last, 0x42dc49) == m.u32(head, 0x42dc46)) return discard();
        m.w32(tail + 8, old, 0x42dc95);
    }
    m.w32(u + 4, head, 0x42dca8);
}

static Passage solve_unit_route(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to,
                                unsigned callback, RouteTrace* solver = nullptr,
                                std::span<std::uint8_t> maps = {}) {
    const unsigned t = 0x5044a0 + 124 * id;
    const unsigned u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x443fad);
    // 0x4433ac, AX id, EDX source, EBX goal, ECX callback.
    m.w16(0x57f1ac, id, 0x4433e7);
    take(flag_op(m, t + 16, 0x80000, 2));
    const auto kind = m.u8(t + 1, 0x4433f3);
    if (kind == 3 || (kind == 2 && m.u8(t, 0x443407) == 4)) {
        // 0x44343b selects class 2 for subtype 4. Even the unit checks
        // the car tail, but its callback writes to the unit route.
        const unsigned footprint = kind == 3 ? m.u8(t, 0x44342c) : 1;
        m.w8(0x57f1ae, footprint + 1, kind == 3 ? 0x443434 : 0x44343b);
        const unsigned c = 0x4e9800 + 40 * m.u16(t + 2, 0x443450);
        const auto tail = m.u32(c + 8, 0x443461);
        if (tail && m.u32(tail, 0x443470) == to && callback != 0x43c740) return {1, 0};
        if (!(m.u8(t + 16, 0x4434a1) & 2)) {
            if (maps.size() < kPassMapsSize) return {0, 0x4434ae};
            take(flag_op(m, t + 16, 2, 1));
            const auto pos = take(thing_position(m, id));
            refresh_mover(m, maps, pos, footprint);
        }
        if (from == to) return {1, 0};
        if (!open_cell(m, to) || !take(footprint_open(m, id, x(to), y(to), 1))) {
            if (std::abs(x(from) - x(to)) <= 1 && std::abs(y(from) - y(to)) <= 1)
                return {1, 0};  // 0x44363b, no replacement route
            // 0x443647..0x443795 repeat the entrance or ring search
            // at dequeue. Only the solver receives the replacement.
            to = alternative(m, heap, id, from, to, true);
            if (to == 0xffffffffu || to == from) return {1, 0};
        }
        if (solver) solver->args = {id, from, to, callback};
        return {solve_detour(m, heap, id, from, to, kind == 3 ? c : u, callback, solver), 0};
    }
    m.w8(0x57f1ae, 0, 0x4437c7);
    if (from == to) return {1, 0};
    if (!open_cell(m, to) || !take(passable_for(m, id, to, 1))) {
        if (std::abs(x(from) - x(to)) <= 1 && std::abs(y(from) - y(to)) <= 1) {
            const auto state = m.u8(u + 21, 0x443884);
            if (state != 7 && state != 8 && state != 0x6f && state != 0x70) return {1, 0};
        }
        // 0x443988 repeats the ring search at dequeue. Only the local
        // solver goal changes, and only for a strictly shorter distance.
        to = alternative(m, heap, id, from, to, true);
        if (to == 0xffffffffu || to == from) return {1, 0};
    }
    const auto house = take(thing_at(m, 1, x(to), y(to)));
    if (house && house != take(thing_at(m, 1, x(from), y(from)))) {
        const auto door = house_entrance(m, house);
        if (to != door && (!open_cell(m, door) || !take(walk_cost(m, id, door, to)))) {
            const auto point = building_point(m, heap, id, to, door, from);
            to = m.u32(point, 0x443b0e);
            take(free_4105a8(heap, point));
            if (to == from) return {1, 0};
        }
    }
    if (solver) solver->args = {id, from, to, callback};
    return {solve_detour(m, heap, id, from, to, u, callback, solver), 0};
}

// 0x47dd50, AX mover (unused), EDX source, EBX goal, plain RET.
// A blocked first step normally returns null. The remaining search
// at 0x47dee3 requires a scaled distance beyond the 192-cell map.
static unsigned fallback_point(Memory& m, Heap& heap, unsigned from, unsigned to) {
    const auto direction = direction_to(from, to);
    const auto point = take(calloc_41056c(m, heap, 4));
    const auto house = take(thing_at(m, 1, x(to) & 255, y(to) & 255));
    auto p = from;
    unsigned heading = direction;
    for (;;) {
        const auto step = m.u32(0x4b3ac4 + 4 * heading, 0x47dd9f);
        p = ((p + step) & 0xffff) | ((p & 0xffff0000) + (step & 0xffff0000));
        m.w32(point, p, 0x47dda9);
        const auto open = open_cell(m, p);
        const auto occupant = take(thing_at(m, 1, x(p) & 255, y(p) & 255));
        if (p == to || !open || (occupant && occupant != house)) break;
        heading = direction_to(p, to);
    }
    const auto first = m.u32(0x4b3ac4 + 4 * direction, 0x47de7b);
    if (x(p) == x(from) + x(first) && y(p) == y(from) + y(first)) {
        if (route_distance(m, from, to) / 400 > 200) throw Unmapped{0x47dee3};
        take(free_4105a8(heap, point));
        return 0;
    }
    const auto step = m.u32(0x4b3ac4 + 4 * heading, 0x47dfdc);
    m.w16(point, x(p) - x(step), 0x47dfe6);
    m.w16(point + 2, y(p) - y(step), 0x47dff7);
    return point;
}

// 0x47e004, no arguments, plain RET. Process one request after AI.
Passage consume_route(Memory& m, Heap& heap, std::span<std::uint8_t> maps, RouteTrace* solver) {
    try {
        const auto node = m.u32(route_queue, 0x47e00d);
        if (solver) {
            if (solver->watch_id)
                solver->flags_before_request = m.u8(0x5044a0 + 124 * solver->watch_id + 16, 0x47e004);
            solver->solver_result = solver->vehicle_fallback = ~0u;
            for (unsigned i = 0; i < solver->request.size(); ++i)
                solver->request[i] = node ? m.u8(node + i, 0x47e00d) : 0;
        }
        if (!node) return {0, 0};
        const auto next = m.u32(node + 26, 0x47e017);
        m.w32(route_queue, next, 0x47e01a);
        m.w32(node + 26, 0, 0x47e01f);
        for (auto cur = next; cur; cur = m.u32(cur + 26, 0x47e033))
            m.w32(cur + 22, m.u32(cur + 22, 0x47e02f) + 50, 0x47e02f);
        const unsigned from = m.u16(node + 2, 0x47e044) | (unsigned(m.u16(node + 6, 0x47e04d)) << 16);
        const unsigned to = m.u16(node + 10, 0x47e056) | (unsigned(m.u16(node + 14, 0x47e060)) << 16);
        const auto id = m.u16(node, 0x47e064);
        const unsigned t = 0x5044a0 + 124 * id;
        const auto kind = m.u8(t + 1, 0x47e076);
        if (kind == 3) {
            const auto mode = m.u32(node + 18, 0x47e11c);
            const auto callback = m.u32(0x4ba428 + 4 * mode, 0x47e128);
            if (callback != 0x43c6a4 && callback != 0x43c740 && callback != 0x43c838)
                return {0, 0x47e131};
            const auto solved = solve_unit_route(m, heap, id, from, to, callback, solver, maps);
            if (solved.unported) return solved;
            if (solver) solver->solver_result = solved.value;
            const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x47e37d);
            if (solved.value) {
                take(settle(m, maps, id));
            } else if (m.u32(c + 32, 0x47e27c) == 11) {
                // 0x47e284 jumps to the unit cleanup even for kind 3.
                const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x47e2e9);
                take(flag_op(m, u + 35, 0x200000, 2));
            } else {
                // 0x47e28f, AX vehicle, EDX start, EBX goal. A null point
                // marks failure even if a prepended route still has a tail.
                const auto point = fallback_point(m, heap, from, to);
                // 0x47e2c1 retries the packed coordinate with the original
                // mode callback. Keep the allocation address out of the trace.
                const auto retry = point ? m.u32(point, 0x47e2c1) : 0;
                if (solver) solver->vehicle_fallback = retry;
                if (!point) take(flag_op(m, t + 16, 0x80000, 1));
                else if (take(unit_route(m, heap, id, from, retry, callback, maps)))
                    take(settle(m, maps, id));
            }
            if (m.u32(c + 32, 0x47e390) != 11 && !m.u32(c + 8, 0x47e399)) {
                // 0x4379f8, AX vehicle, plain RET. This also runs after
                // a successful solve that installed no waypoints.
                take(flag_op(m, t + 16, 0x80000, 1));
                const auto action = m.u8(c + 20, 0x437adf);
                if (action == 1 || action == 0x72) {
                    set_vehicle_action(m, t, c, 0);
                    m.w16(c + 2, 0, 0x437b1c);
                    stop_vehicle_motion(m, maps, id);
                }
            }
            return free_4105a8(heap, node);
        }
        if (kind != 2) return {0, 0x47e0aa};
        const unsigned u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x47e081);
        const auto state = m.u8(u + 21, 0x47e092);
        if (state == 2 || state == 3) return free_4105a8(heap, node);
        take(flag_op(m, u + 35, 0x200000, 2));
        const auto mode = m.u32(node + 18, 0x47e11c);
        const auto callback = m.u32(0x4ba41c + 4 * mode, 0x47e128);
        if (callback != 0x42da38 && callback != 0x42dacc && callback != 0x42df78) return {0, 0x47e131};
        const auto solved = solve_unit_route(m, heap, id, from, to, callback, solver, maps);
        if (solved.unported) return solved;
        if (solver) solver->solver_result = solved.value;
        if (solved.value) {
            take(start_unit_move(m, maps, id));
        } else if (m.u32(u + 97, 0x47e181) == 11) {
            take(flag_op(m, u + 35, 0x200000, 2));
        } else {
            if (const auto point = fallback_point(m, heap, from, to)) {
                // WW.EXE retains the fallback point alongside the new waypoint.
                const auto ready = take(unit_route(m, heap, id, from, m.u32(point, 0x47e1ca), callback, maps));
                if (ready) take(start_unit_move(m, maps, id));
                take(flag_op(m, u + 35, 0x200000, ready ? 2 : 1));
            } else {
                take(flag_op(m, u + 35, 0x200000, 2));
                take(flag_op(m, t + 16, 0x80000, 1));
            }
        }
        if (m.u32(u + 97, 0x47e33f) != 11 && !m.u32(u + 8, 0x47e348) &&
            !(m.u8(u + 37, 0x47e351) & 32)) {
            // 0x4379f8, AX thing, plain RET. Only pursuing units stop.
            take(flag_op(m, t + 16, 0x80000, 1));
            const auto current = m.u8(u + 21, 0x437a45);
            if (current == 1 || current == 0x72) {
                take(set_unit_state(m, id, 0));
                take(flag_op(m, u + 35, 0x1000, 2));
                m.w16(u + 2, 0, 0x437ab4);
                take(stow_unit(m, maps, id));
            }
        }
        return free_4105a8(heap, node);
    } catch (Unmapped error) { return {0, error.address}; }
}

// 0x484930, AX unit. Save the old tail before callback 0x42da38
// frees the list. 0x4433ac can succeed without installing a new list.
Passage retry_unit_route(Memory& m, Heap& heap, unsigned id, std::span<std::uint8_t> maps) {
    try {
        const auto from = take(thing_position(m, id));
        const auto t = 0x5044a0 + 124 * id;
        const bool vehicle = m.u8(t + 1, 0x484951) == 3;
        const auto u = vehicle ? 0x4e9800 + 40 * m.u16(t + 2, 0x48495c)
                               : 0x4ea7a0 + 120 * m.u16(t + 2, 0x4849ad);
        const auto tail = m.u32(u + 8, 0x4849be);
        const auto to = tail ? m.u32(tail, 0x4849dd) : m.u32(t + 4, 0x4849c8);
        replace_route(m, heap, u, 0);

        return solve_unit_route(m, heap, id, from, to, vehicle ? 0x43c6a4 : 0x42da38, nullptr, maps);
    } catch (Unmapped error) { return {0, error.address}; }
}

// 0x4818ac, plain RET. Walk toward the goal even across disconnected
// cells. Only the last intermediate point connected to the start survives.
unsigned connected_destination(Memory& m, unsigned from, unsigned to) {
    unsigned last = from;
    for (auto point = from; point != to;) {
        const auto direction = direction_to(point, to);
        const auto delta = m.u32(0x4b3ac4 + 4 * direction, 0x481955);
        const auto col = static_cast<std::uint16_t>(x(point) + x(delta));
        const auto row = static_cast<std::uint16_t>(y(point) + y(delta));
        point = col | (static_cast<unsigned>(row) << 16);
        if (point != to && take(cells_connected(m, x(point), y(point), x(from), y(from))))
            last = point;
    }
    return last;
}

Passage unit_route(Memory& m, Heap& heap, unsigned id, unsigned from, unsigned to, unsigned callback,
                   std::span<std::uint8_t> maps) {
    try {
        const unsigned t = 0x5044a0 + 124 * id;
        take(flag_op(m, t + 16, 0x80000, 2));
        const auto source = label(m, from), goal = label(m, to);
        const auto kind = m.u8(t + 1, 0x443bdb), sub = m.u8(t, 0x443be8);
        if ((kind != 3 || sub != 2) && source != goal &&
            !take(cells_connected(m, x(to), y(to), x(from), y(from)))) to = connected_destination(m, from, to);
        if (kind == 3 || (kind == 2 && sub == 4)) {
            // 0x443c89 uses footprint class 2 and reads the car table even for units.
            if (kind == 3) m.w8(0x57f1ae, sub + 1, 0x443c82);
            else m.w8(0x57f1ae, 2, 0x443c89);
            const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x443c9e);
            const auto tail = m.u32(c + 8, 0x443caf);
            if (tail && m.u32(tail, 0x443cbe) == to && callback != 0x43c740) return {1, 0};
            // 0x443ceb..0x443d35 checks the blocked append goal before
            // temporary motion refreshes the vehicle's footprint.
            if (callback == 0x43c838 && !open_cell(m, to) &&
                std::abs(x(from) - x(to)) <= 2 && std::abs(y(from) - y(to)) <= 2)
                return {1, 0};
            const bool temporary = !(m.u8(t + 16, 0x443d4f) & 2);
            const auto mark_motion = [&](unsigned op) {
                take(flag_op(m, t + 16, 2, op));
                const auto pos = take(thing_position(m, id));
                refresh_mover(m, maps, pos, kind == 3 ? sub : 1);
            };
            if (temporary) {
                if (maps.size() < kPassMapsSize) return {0, 0x443d6e};
                mark_motion(1);
            }
            // 0x44328c, AX id, EDX temporary motion flag, plain RET.
            const auto finish = [&](unsigned result) -> Passage {
                if (temporary) mark_motion(2);
                return {result, 0};
            };
            // The initial tail test uses C even for subtype 4. Callback
            // 0x42da38 and priority lookup 0x47daa8 use its unit slot.
            const auto slot = kind == 3 ? c : 0x4ea7a0 + 120 * m.u16(t + 2, 0x443f07);
            if (from != to && (!open_cell(m, to) || !take(passable_for(m, id, to, 1)))) {
                if (std::abs(x(from) - x(to)) <= 2 && std::abs(y(from) - y(to)) <= 2) {
                    if (kind == 3) return {1, 0};
                    const auto state = m.u8(slot + 21, 0x443f18);
                    if (state != 8 && state != 7 && state != 0x6f && state != 0x70) return {1, 0};
                }
                to = alternative(m, heap, id, from, to, false);
                if (to == 0xffffffffu) return {1, 0};
            }
            if (from == to) {
                install_route(m, heap, slot, 0, callback);
                return {1, 0};
            }
            if (!direct(m, from, to)) {
                queue_route(m, heap, id, from, to, slot, callback == 0x43c6a4 ? 0 : callback == 0x43c740 ? 1 : 2);
                return finish(0);  // 0x444383
            }
            const auto node = take(calloc_41056c(m, heap, 12));
            m.w32(node, to, 0x4403eb);
            install_route(m, heap, slot, node, callback);
            return finish(1);
        }

        const unsigned u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x443fad);
        m.w8(0x57f1ae, 0, 0x443fc5);
        const auto tail = m.u32(u + 8, 0x443fcb);
        if (tail && m.u32(tail, 0x443fd9) == to && callback != 0x42dacc) {
            take(flag_op(m, u + 0x23, 0x200000, 2));
            return {1, 0};
        }
        // 0x444017 checks the append callback before the ordinary route.
        // A blocked adjacent goal leaves the saved destination intact.
        if (callback == 0x42df78 && !open_cell(m, to) &&
            std::abs(x(from) - x(to)) <= 1 && std::abs(y(from) - y(to)) <= 1) {
            take(flag_op(m, u + 35, 0x200000, 2));
            return {1, 0};
        }
        if (from == to) {
            install_route(m, heap, u, 0, callback);
            return {1, 0};
        }
        if (!open_cell(m, to) || !take(passable_for(m, id, to, 1))) {
            const auto state = m.u8(u + 0x15, 0x443f18);
            if (std::abs(x(from) - x(to)) <= 1 && std::abs(y(from) - y(to)) <= 1 &&
                state != 8 && state != 7 && state != 0x6f && state != 0x70) return {1, 0};
            to = alternative(m, heap, id, from, to, false);
            if (to == 0xffffffffu) return {1, 0};
            if (to == from) {
                install_route(m, heap, u, 0, callback);
                return {1, 0};
            }
        }
        if (!direct(m, from, to)) {
            if (kind != 2) return {0, 0x47daa8};
            queue_route(m, heap, id, from, to, u, callback == 0x42da38 ? 0 : callback == 0x42dacc ? 1 : 2);
            take(flag_op(m, u + 35, 0x200000, 1));
            return {0, 0};
        }

        // 0x4403d0 allocates a zero-filled 12-byte node before the callback.
        const unsigned node = take(calloc_41056c(m, heap, 12));
        m.w32(node + 8, 0, 0x4403e4);
        m.w32(node, to, 0x4403eb);
        install_route(m, heap, u, node, callback);
        take(flag_op(m, u + 0x23, 0x200000, 2));
        return {1, 0};
    } catch (Unmapped error) { return {0, error.address}; }
}

Passage start_unit_move(Memory& m, std::span<std::uint8_t> maps, unsigned id) {
    try {
        const unsigned t = 0x5044a0 + 124 * id;
        take(flag_op(m, t + 16, 0x40, 2));
        const auto flags = m.u8(t + 20, 0x43a889);
        m.w8(t + 0x25, 0, 0x43a88f);
        if ((flags & 2) && !take(find_event(m, id, 1))) take(flag_op(m, t + 20, 2, 2));
        if (!(m.u8(t + 16, 0x43a8cd) & 2)) {
            take(flag_op(m, t + 16, 2, 1));
            m.w8(t + 9, 0, 0x43a8f1);
        }
        const auto p = m.u32(t + 4, 0x43a903);
        take(refresh_cell(m, maps, x(p), y(p)));
        for (auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2, FootprintMap::mover_minus3})
            take(refresh_footprints(m, maps, map, x(p), y(p)));
        return {1, 0};
    } catch (Unmapped error) { return {0, error.address}; }
}
}  // namespace ww1
