#include "core/world.hpp"

#include <cstdlib>

namespace ww2 {

void MovementWorld::deliver(int32_t e, const std::optional<std::vector<Cell>>& list, PathHandler handler) {
    auto& old = paths[e];
    switch (handler) {
        case PathHandler::Replace:
            old = list.value_or(std::vector<Cell>{});
            break;
        case PathHandler::Append:
            if (!list) return;
            old.insert(old.end(), list->begin(), list->end());
            break;
        case PathHandler::Prepend: {
            if (!list || list->empty()) return;
            Cell first = list->front();
            Cell last = list->back();
            if (!old.empty()) {
                Cell head = old.front();
                if (first == head) return;
                if (last == head) {
                    std::vector<Cell> merged = *list;
                    merged.insert(merged.end(), old.begin() + 1, old.end());
                    old = std::move(merged);
                    return;
                }
                Cell tail = old.back();
                if (last == tail || first == tail) return;
            }
            std::vector<Cell> merged = *list;
            merged.insert(merged.end(), old.begin(), old.end());
            old = std::move(merged);
            break;
        }
    }
}

Cell MovementWorld::ring_search(Cell p, int32_t d, int32_t e, int32_t tx, int32_t ty) const {
    const int32_t g_max_x = kWidth, g_max_y = kHeight;
    int32_t s_dir = (2 * (((d + 1) % 8) / 2) + 2) % 8;
    int32_t occ_p = occupant(3, p.x, p.y);
    int32_t min_x = p.x, max_x = p.x, min_y = p.y, max_y = p.y;
    auto clamp_x = [&](int32_t v) { return v < 0 ? 0 : (v > g_max_x ? g_max_x : v); };
    auto clamp_y = [&](int32_t v) { return v < 0 ? 0 : (v > g_max_y ? g_max_y : v); };
    int32_t x = clamp_x(p.x + kDirectionDeltas[static_cast<size_t>(d & 7)].first);
    int32_t y = clamp_y(p.y + kDirectionDeltas[static_cast<size_t>(d & 7)].second);
    int32_t rsx = x, rsy = y;
    while (true) {
        Cell cur(x, y);
        if (search_passable(e, cur) && (occ_p != 0 || occupant(3, cur.x, cur.y) == 0)
            && (can_reach(x, y, tx, ty) || (entities.flags(e) & 0x200000) != 0)) {
            return cur;
        }
        if (min_y == 0 && max_y - g_max_y == -1) return cur;
        x = clamp_x(x + kDirectionDeltas[static_cast<size_t>(s_dir & 7)].first);
        y = clamp_y(y + kDirectionDeltas[static_cast<size_t>(s_dir & 7)].second);
        bool turn = false;
        switch (s_dir) {
            case 0: turn = min_y > y || (y <= 0 && min_y <= 0); break;
            case 2: turn = x > max_x || (x >= g_max_x && g_max_x <= max_x); break;
            case 4: turn = y > max_y || (y >= g_max_y && g_max_y <= max_y); break;
            default: turn = min_x > x || (x <= 0 && min_x <= 0); break;
        }
        if (turn) s_dir = (s_dir + 2) % 8;
        if (rsx == x && rsy == y) {
            rsx += kDirectionDeltas[static_cast<size_t>(d & 7)].first;
            rsy += kDirectionDeltas[static_cast<size_t>(d & 7)].second;
            if (rsx < 0) rsx = 0; else if (rsx > g_max_x) rsx = g_max_y;
            if (rsy < 0) rsy = 0; else if (rsy > g_max_y) rsy = g_max_y;
            --min_x; ++max_x; --min_y; ++max_y;
            if (min_x < 0) min_x = 0;
            if (min_y < 0) min_y = 0;
            if (max_x > g_max_x) max_x = g_max_x;
            if (max_y > g_max_y) max_y = g_max_y;
        }
    }
}

std::optional<Cell> MovementWorld::near_building_cell(Cell p, int32_t d, int32_t e, int32_t ax, int32_t ay) const {
    int32_t o = occupant(3, p.x, p.y);
    if (o == 0) return std::nullopt;
    Cell anc = anchor(o);
    if (passable(e, anc.x, anc.y, true)) {
        Cell c = p;
        while (true) {
            if (c == anc) return c;
            if (passable(e, c.x, c.y, true) && line_cost(e, anc, c) != 0) return c;
            c = c.step(Direction::choose(c, anc));
        }
    }
    Cell below(anc.x, anc.y + 1);
    if (passable(e, below.x, below.y, true)) return below;
    return ring_search(below, d, e, ax, ay);
}

void MovementWorld::mark_large(int32_t e) {
    entities.set_i32(e, 0x56, entities.flags(e) | 2);
    int32_t x = entities.x(e), y = entities.y(e);
    refresh_cell(x, y);
    refresh_cell(x + 1, y);
    refresh_cell(x + 1, y + 1);
    refresh_cell(x, y + 1);
}

int32_t MovementWorld::search_and_deliver(int32_t e, Cell from, Cell to, PathHandler handler) {
    auto r = cell_search(e, from, to);
    if (r.delivered) deliver(e, r.path, handler);
    return r.code;
}

int32_t MovementWorld::route_entity(int32_t e, Cell from, Cell target, PathHandler handler) {
    Cell to = target;
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x40000);
    auto adjacent = [&]() { return std::abs(from.x - to.x) <= 1 && std::abs(from.y - to.y) <= 1; };
    if (tables.unit_class(entities.type(e)) == 2) {
        auto it = paths.find(e);
        if (it != paths.end() && !it->second.empty() && it->second.back() == to && handler != PathHandler::Prepend) return 1;
        if ((entities.flags(e) & 2) == 0) mark_large(e);
        if (!(to == from) && !fits(e, to.x, to.y, true)) {
            int32_t bdir = Direction::choose(to, from);
            if (adjacent()) return 1;
            int32_t o = occupant(3, to.x, to.y);
            if (o != 0) {
                Cell anc = anchor(o);
                auto r = near_building_cell(to, Direction::choose(to, anc), e, anc.x, anc.y);
                if (!r) return 1;
                to = *r;
            } else {
                Cell r = ring_search(to, bdir, e, from.x, from.y);
                if (Direction::distance(from, to) <= Direction::distance(r, to)) return 1;
                to = r;
            }
        }
        if (to == from) return 1;
        return search_and_deliver(e, from, to, handler);
    }
    if (!(to == from)) {
        if (!passable(e, to.x, to.y, true)) {
            int32_t bdir = Direction::choose(to, from);
            if (adjacent() && !(entities.category(e) == 1 && entities.mode(e) == 0x86)) return 1;
            int32_t o = occupant(3, to.x, to.y);
            if (o != 0) {
                Cell anc = anchor(o);
                auto r = near_building_cell(to, Direction::choose(to, anc), e, anc.x, anc.y);
                if (!r) return 1;
                to = *r;
            } else {
                Cell r = ring_search(to, bdir, e, from.x, from.y);
                if (Direction::distance(from, to) <= Direction::distance(r, to)) return 1;
                to = r;
            }
        }
        int32_t o = occupant(3, to.x, to.y);
        if (o != 0 && occupant(3, from.x, from.y) != o) {
            Cell anc = anchor(o);
            if (!(anc == to) && line_cost(e, anc, to) == 0) {
                if (auto r = near_building_cell(to, Direction::choose(to, anc), e, from.x, from.y)) {
                    to = *r;
                }
            }
        }
    }
    if (to == from) return 1;
    return search_and_deliver(e, from, to, handler);
}

int32_t MovementWorld::route_or_queue(int32_t e, Cell start, Cell original, PathHandler handler, PathQueue& queue) {
    int32_t type = entities.type(e);
    int32_t saved_mode = entities.mode(e);
    int32_t bitmap = bitmap_index(e);
    bool large = tables.unit_class(type) == 2;
    auto clamp = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    Cell target(clamp(original.x), clamp(original.y));
    if (large) {
        if (target.x == 0x7f) target.x = 0x7e;
        if (target.y == 0x7f) target.y = 0x7e;
    }
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x40000);
    if (tables.unit_routing(type) == 0) return 1;
    if (tables.unit_flags(type) == 0x80 && (entities.flags(e) & 0x200000) == 0) return 1;
    if (entities.category(e) == 2 && entities.i32(e, 0x4a) == 0) return 1;
    auto clear2000 = [&]() { entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2000); };
    if (saved_mode == 0xae || saved_mode == 0xad) {
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x4000);
        entities.set_i32(e, 0x13a, 0);
        if (!(large ? fits(e, target.x, target.y) : passable(e, target.x, target.y))) {
            target = clip_to_reachable(start, target);
        }
        entities.set_i32(e, 0x13a, saved_mode);
        deliver(e, std::vector<Cell>{target}, handler);
        clear2000();
        return 1;
    }
    if (bitmap == 0 || bitmap == 3 || bitmap == 7) {
        int32_t r1 = regions.region_at(start.x, start.y), r2 = regions.region_at(target.x, target.y);
        if ((r2 != r1 || terrain_class(start.x, start.y) == 2) && !can_reach(target.x, target.y, start.x, start.y)) {
            target = ring_search(target, Direction::choose(target, start), e, start.x, start.y);
        }
    }
    if (bitmap == 6) {
        int32_t sx = start.x, sy = start.y;
        Cell s = (terrain_class(sx, sy) == 2) ? Cell(sx, sy)
               : (terrain_class(sx + 1, sy) == 2) ? Cell(sx + 1, sy)
               : (terrain_class(sx, sy + 1) == 2) ? Cell(sx, sy + 1)
               : Cell(sx + 1, sy + 1);
        if (regions.region_at(s.x, s.y) != regions.region_at(target.x, target.y)
            && !can_reach(target.x, target.y, start.x, start.y)) {
            target = clip_to_reachable(start, target);
        }
    }
    int32_t marked = 0;
    bool bit_set = is_set(bitmaps[static_cast<size_t>(bitmap)], target.x, target.y);
    auto pit = paths.find(e);
    bool has_tail = pit != paths.end() && !pit->second.empty();
    if (large) {
        if (has_tail && pit->second.back() == target && handler != PathHandler::Prepend) return 1;
        if (handler == PathHandler::Append && !bit_set && std::abs(start.x - target.x) <= 2 && std::abs(start.y - target.y) <= 2) return 1;
        if ((entities.flags(e) & 2) == 0) { marked = 1; mark_large(e); }
    } else {
        if (has_tail && pit->second.back() == target && handler != PathHandler::Prepend) { clear2000(); return 1; }
        if (handler == PathHandler::Append && !bit_set && std::abs(start.x - target.x) <= 1 && std::abs(start.y - target.y) <= 1) {
            clear2000();
            return 1;
        }
    }
    if (target == start) {
        clear2000();
        deliver(e, std::nullopt, handler);
        return 1;
    }
    Cell dest = target;
    if (!search_passable(e, target)) {
        int32_t bdir = Direction::choose(target, start);
        int32_t o = occupant(3, target.x, target.y);
        int32_t reach = large ? 2 : 1;
        if (std::abs(start.x - target.x) <= reach && std::abs(start.y - target.y) <= reach
            && !(entities.category(e) == 1 && entities.mode(e) == 0x86)) {
            return 1;
        }
        if (o != 0 && building_admits(o, target.x, target.y)) {
            Cell anc = anchor(o);
            dest = near_building_cell(target, Direction::choose(target, anc), e, anc.x, anc.y).value_or(target);
        } else {
            Cell r = ring_search(target, bdir, e, start.x, start.y);
            if (Direction::distance(start, target) <= Direction::distance(r, target)) return 1;
            dest = r;
        }
    }
    if (dest == start) {
        deliver(e, std::nullopt, handler);
        clear2000();
        return 1;
    }
    if (clear_line(start, dest, bitmap)) {
        deliver(e, std::vector<Cell>{dest}, handler);
        if (large) release(e, marked); else clear2000();
        return 1;
    }
    queue.request(e, start, dest, static_cast<int32_t>(handler), *this);
    if (large) release(e, marked);
    else entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) | 0x2000);
    return 0;
}

void MovementWorld::path_set(int32_t e) {
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x40);
    if ((entities.i32(e, 0x5a) & 4) != 0 && status_index(e, 2) == 0) {
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~4);
    }
    int32_t type = entities.type(e);
    if (tables.unit_flags(type) == 0x80 && (entities.flags(e) & 0x200000) == 0) {
        if (live_mission_mode) {
            post(e, 0xab, 0, wrap_add(wrap_mul(entities.i16(e, 0xe4), 128), entities.i16(e, 0xe2)), !network_orders.has_value());
        } else {
            unported_calls.emplace_back(0x43c030, e);
        }
        return;
    }
    if ((entities.flags(e) & 2) == 0) {
        entities.set_i32(e, 0x56, entities.flags(e) | 2);
        entities.set_i32(e, 0xc, 0);
    }
    int32_t x = entities.x(e), y = entities.y(e);
    refresh_cell(x, y);
    if (tables.unit_class(type) == 2) {
        refresh_cell(x + 1, y);
        refresh_cell(x, y + 1);
        refresh_cell(x + 1, y + 1);
    }
}

void MovementWorld::path_missing(int32_t e) {
    entities.set_i32(e, 0x56, entities.flags(e) | 0x40000);
    int32_t m = entities.mode(e);
    int32_t cat = entities.category(e);
    if (cat == 1 && m >= 1 && m <= 5) {
        if (live_mission_mode) cancel_target_order(e, 1);
        else unported_calls.emplace_back(0x453f40, e);
    } else if (cat == 2 && (m == 1 || m == 2 || m == 5)) {
        if (live_mission_mode) cancel_target_order(e, 1);
        else unported_calls.emplace_back(0x453f40, e);
    }
}

void MovementWorld::path_pass(PathQueue& queue) {
    auto req = queue.pop();
    if (!req) return;
    int32_t e = req->entity;
    int32_t cat = entities.category(e);
    if (cat == 1 && (entities.mode(e) == 6 || entities.mode(e) == 7)) return;
    auto set14e = [&](bool on) {
        int32_t v = entities.i32(e, 0x14e);
        entities.set_i32(e, 0x14e, on ? (v | 0x2000) : (v & ~0x2000));
    };
    if (cat == 1) set14e(false);
    if ((cat != 1 && cat != 2) || req->parameter < 0 || req->parameter > 2) return;
    auto handler = static_cast<PathHandler>(req->parameter);
    if (route_entity(e, req->start, req->goal, handler) != 0) {
        path_set(e);
    } else if (entities.i32(e, 0x17e) != 0xb) {
        if (auto wp = waypoint(e, req->start, req->goal)) {
            bool done = route_or_queue(e, req->start, *wp, handler, queue) != 0;
            if (done) path_set(e);
            if (cat == 1) set14e(!done);
        } else {
            if (cat == 1) set14e(false);
            entities.set_i32(e, 0x56, entities.flags(e) | 0x40000);
        }
    } else {
        set14e(false);
    }
    auto pit = paths.find(e);
    bool empty = (pit == paths.end() || pit->second.empty());
    if (entities.i32(e, 0x17e) != 0xb && empty && (cat == 2 || (cat == 1 && (entities.i32(e, 0x14e) & 0x2000) == 0))) {
        path_missing(e);
    }
}

} // namespace ww2
