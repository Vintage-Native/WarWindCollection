#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace ww2 {

namespace {

bool is_idle_standing_order(int32_t k) {
    if (k == 0x01 || k == 0x02 || k == 0x0a || k == 0x0c || k == 0x0d || k == 0x16 || k == 0x17 || k == 0x19) return true;
    return k >= 0x1a && k <= 0x27;
}

} // namespace

void MovementWorld::standing_order(int32_t e, int32_t frame) {
    int32_t c = entities.category(e);
    int32_t k = (c == 1 || c == 2) ? entities.i32(e, 0x17e) : 0;
    if (k < 1 || k > 0x30) {
        wander_hook(e);
        standing_tail(e, frame, false);
        return;
    }
    if (is_idle_standing_order(k)) return;
    switch (k) {
        case 0x03: standing_ai_move(e, frame, false); break;
        case 0x04: standing_raid(e, frame); break;
        case 0x05: standing_patrol(e, frame); break;
        case 0x06: standing_garrison(e, frame); break;
        case 0x07: standing_cast_at(e, frame, 0x53, 0x10, 0x4c4400u); break;
        case 0x08: case 0x09: case 0x2a: standing_tail(e, frame, false); break;
        case 0x0b: standing_wall(e, frame); break;
        case 0x0e: standing_move(e, frame); break;
        case 0x0f: standing_leader(e, frame); break;
        case 0x10: standing_drop(e, frame); break;
        case 0x11: standing_build_plan(e, frame); break;
        case 0x12: standing_build(e, frame); break;
        case 0x13: standing_train(e, frame); break;
        case 0x14: standing_tail(e, frame, true); break;
        case 0x15: standing_request(e, frame); break;
        case 0x18: standing_ai_move(e, frame, true); break;
        case 0x28: standing_ai_worker(e, frame); break;
        case 0x2b: standing_leave(e, frame); break;
        case 0x2c: standing_cast_at(e, frame, 0x57, 0x1e, 0x4c4478u); break;
        case 0x29: standing_repair_site(e, frame); break;
        case 0x2d: standing_cyber(e, frame); break;
        case 0x2e: standing_enhance(e, frame); break;
        case 0x2f: standing_convoy(e, frame); break;
        case 0x30: standing_land(e, frame); break;
        default: diagnostics.emplace_back(0x4063d0, e); break;
    }
}

void MovementWorld::standing_tail(int32_t e, int32_t frame, bool save_mode) {
    if ((entities.flags(e) & 2) != 0) {
        if ((entities.i32(e, 0x5a) & 4) != 0) return;
        if (save_mode) {
            int32_t m = entities.mode(e);
            set_order_mode(e, 0);
            step_unit(e);
            set_order_mode(e, m);
        } else {
            step_unit(e);
        }
    } else if (((e ^ frame) & 3) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        idle_unit(e);
    }
}

bool MovementWorld::route_and_set(int32_t e, Cell start, Cell goal) {
    PathQueue queue = pending_requests;
    int32_t r = route_or_queue(e, start, goal, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (r != 0) path_set(e);
    return r != 0;
}

void MovementWorld::standing_raid(int32_t e, int32_t frame) {
    Cell own(entities.x(e), entities.y(e));
    auto route_to_building = [&](int32_t b) {
        Cell off = tables.building_entry(entities.type(b));
        Cell goal(entities.x(b) + off.x, entities.y(b) + off.y);
        entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
        route_and_set(e, own, goal);
    };
    if (entities.type(e) == 8) {
        if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0 && (entities.i32(e, 0x5a) & 5) == 0) {
            if (entities.i32(e, 0xba) != 0) {
                return_home(e);
            } else {
                int32_t b = entities.i32(e, 0x182);
                if (b == 0) {
                    set_order_mode(e, 0);
                    entities.set_i32(e, 0x17e, 0);
                } else {
                    bool adj = false;
                    for (auto [dx, dy] : kDirectionDeltas) {
                        if (occupant(3, static_cast<int16_t>(own.x + dx), static_cast<int16_t>(own.y + dy)) == b) { adj = true; break; }
                    }
                    if (adj) raid_arrival(e);
                    else { entities.set_i32(e, 0xb6, b); route_to_building(b); }
                }
            }
        }
        standing_tail(e, frame, false);
        return;
    }
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        int32_t b = entities.i32(e, 0x182);
        int32_t occ = occupant(3, own.x, own.y);
        if (occ != 0 && occ == b) {
            int32_t eo = entities.i32(e, 0x4a), bo = entities.i32(b, 0x4a);
            if (bo != eo) {
                int32_t amt = rand_next() % 100 + 100;
                if (entities.i32(e, 0xba) == 0 && bo != 0) {
                    int32_t bal = players.i32(bo, 0x2f2);
                    if (amt >= bal) amt = bal;
                    players.set_i32(bo, 0x2f2, wrap_sub(bal, amt));
                    selection.refresh_flags |= 1;
                    if (auto item = make_item(0xe, amt, Cell(0, 0))) {
                        set_flag(*item, 0x56, 0x20, true);
                        entities.set_i32(e, 0xba, *item);
                    } else if (on_movement_notice) {
                        on_movement_notice(0x80000431u, 0xa0);
                    }
                    set_order_mode(e, 0xa4);
                    route_and_set(e, own, Cell(own.x, own.y + 1));
                } else {
                    entities.set_i32(e, 0x17e, 5);
                }
            } else {
                int32_t cargo = entities.i32(e, 0xba);
                if (cargo != 0 && eo != 0) {
                    int32_t qty = entities.i32(cargo, 0x62);
                    players.add_i32(eo, 0x2f2, qty);
                    players.add_i32(eo, 0x2f6, qty);
                    delete_entity(cargo);
                    entities.set_i32(e, 0xba, 0);
                }
                set_order_mode(e, 0);
                route_and_set(e, own, Cell(own.x, own.y + 1));
            }
        } else if (b == 0) { entities.set_i32(e, 0x17e, 5); }
        else if (entities.mode(e) == 0xa4) { entities.set_i32(e, 0x17e, 5); set_order_mode(e, 0); }
        else if (entities.mode(e) == 0) { route_to_building(b); }
        else { entities.set_i32(e, 0x17e, 5); }
    }
    standing_tail(e, frame, true);
}

bool MovementWorld::line_crosses_water(Cell from, Cell to) const {
    int32_t occ5_to = occupant(5, to.x, to.y);
    if (terrain_class(to.x, to.y) == 2 && occupant(2, to.x, to.y) == 0 && occupant(4, to.x, to.y) == 0
        && (occ5_to == 0 || entities.i32(occ5_to, 8) == 0)) {
        return true;
    }
    Cell p = from;
    while (!(p == to)) {
        int32_t occ5 = occupant(5, to.x, to.y);
        if (terrain_class(p.x, p.y) == 2 && occupant(4, p.x, p.y) == 0 && (occ5 == 0 || entities.i32(occ5, 8) == 0)) {
            return true;
        }
        p = p.step(Direction::choose(p, to));
    }
    return false;
}

bool MovementWorld::line_crosses_impassable(Cell from, Cell to) const {
    if (terrain_class(to.x, to.y) == 0) return true;
    Cell p = from;
    while (!(p == to)) {
        if (terrain_class(p.x, p.y) == 0) return true;
        p = p.step(Direction::choose(p, to));
    }
    return false;
}

Cell MovementWorld::patrol_waypoint(int32_t e) {
    static constexpr std::array<std::pair<int32_t, int32_t>, 8> kDeltas = {{
        {0, 0}, {1, -1}, {0, 0}, {1, 1}, {0, 0}, {-1, 1}, {0, 0}, {-1, -1}
    }};
    int32_t d = entities.i32(e, 0x182) % 8;
    if (d < 0) d += 8;
    int32_t k = entities.i32(e, 0x62), tog = entities.i32(e, 0x1e4);
    int32_t ex = entities.x(e), ey = entities.y(e);
    int32_t nx = 0, ny = 0;
    if (d % 2 == 0) {
        size_t d2 = static_cast<size_t>((tog == k ? d + 1 : d + 7) % 8);
        nx = static_cast<int16_t>(ex + 7 * kDeltas[d2].first);
        ny = static_cast<int16_t>(ey + 7 * kDeltas[d2].second);
    } else {
        int32_t m1 = (tog == k) ? 7 : 1, m2 = (tog == k) ? 1 : 7;
        nx = static_cast<int16_t>(ex + m1 * kDeltas[static_cast<size_t>(d)].first);
        ny = static_cast<int16_t>(ey + m2 * kDeltas[static_cast<size_t>(d)].second);
    }
    nx = std::clamp<int32_t>(nx, 0, 0x7f);
    ny = std::clamp<int32_t>(ny, 0, 0x7f);
    entities.set_i32(e, 0x1e4, tog != 1 ? 1 : 0);
    return Cell(nx, ny);
}

std::optional<Cell> MovementWorld::explore_waypoint(int32_t e) {
    int32_t dir = entities.i32(e, 0x182);
    if (dir < 0 || dir > 7) return std::nullopt;
    auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(dir)];
    int32_t px = static_cast<int16_t>(entities.x(e) + dx);
    int32_t py = static_cast<int16_t>(entities.y(e) + dy);
    int32_t steps = 0;
    while (steps < 8 && px >= 0 && px <= 0x7f && py >= 0 && py <= 0x7f && step_passable(e, Cell(px, py))) {
        px = static_cast<int16_t>(px + dx);
        py = static_cast<int16_t>(py + dy);
        ++steps;
    }
    if (steps == 0) {
        entities.set_i32(e, 0x18a, dir);
        entities.set_i32(e, 0x182, rand_next() % 8);
        return std::nullopt;
    }
    int32_t rx = px, ry = py;
    if (steps < 8) { rx = static_cast<int16_t>(rx - dx); ry = static_cast<int16_t>(ry - dy); }
    if (!step_passable(e, Cell(rx, ry))) { rx = static_cast<int16_t>(px - dx); ry = static_cast<int16_t>(py - dy); }
    return Cell(rx, ry);
}

void MovementWorld::explore_step(int32_t e) {
    auto p = explore_waypoint(e);
    if (!p) return;
    if (auto sit = shared_unit_lists.find(e); sit != shared_unit_lists.end() && !sit->second.empty()) {
        int32_t lx = entities.x(e), ly = entities.y(e);
        int32_t tx = p->x, ty = p->y;
        auto squad = sit->second;
        for (int32_t member : squad) {
            int32_t mx = entities.x(member), my = entities.y(member);
            tx = std::clamp<int32_t>(static_cast<int16_t>(tx + (lx - mx)), 0, 127);
            ty = std::clamp<int32_t>(static_cast<int16_t>(ty + (ly - my)), 0, 127);
            Cell target(tx, ty), start(mx, my);
            int32_t mb = bitmap_index(member);
            bool can_water = (mb != 0 && mb != 3);
            if ((!line_crosses_water(start, target) || can_water)
                && (!line_crosses_impassable(start, target) || (entities.flags(member) & 0x200000) != 0)) {
                entities.set_i16(member, 0xe2, static_cast<int16_t>(target.x));
                entities.set_i16(member, 0xe4, static_cast<int16_t>(target.y));
                route_and_set(member, start, target);
            }
        }
        return;
    }
    if (entities.i32(e, 0xae) != 0) { diagnostics.emplace_back(0x445e10, e); return; }
    int32_t eb = bitmap_index(e);
    bool can_water = (eb != 0 && eb != 3);
    Cell cur(entities.x(e), entities.y(e));
    if ((!line_crosses_water(cur, *p) || can_water)
        && (!line_crosses_impassable(cur, *p) || (entities.flags(e) & 0x200000) != 0)) {
        entities.set_i16(e, 0xe2, static_cast<int16_t>(p->x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(p->y));
        route_and_set(e, cur, *p);
    }
}

void MovementWorld::standing_patrol(int32_t e, int32_t frame) {
    bool ok = (entities.i32(e, 0x5a) & 4) == 0 && (entities.i32(e, 0x14e) & 0x40200) == 0;
    if (ok && entities.i32(e, 0x17e) == 5) {
        int32_t team = entities.i32(e, 0xae);
        auto sit = shared_unit_lists.find(e);
        bool has_squad = (sit != shared_unit_lists.end() && !sit->second.empty());
        int32_t owner = entities.i32(e, 0x4a);
        int32_t fl = entities.flags(e);
        if ((fl & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0 && (has_squad || team != 0 || (fl & 0x40000) != 0)) {
            if (owner != 0 && (side_flags(owner) & 2) != 0) {
                if (!has_squad && team != 0) diagnostics.emplace_back(0x445e10, e);
                else explore_step(e);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) post(e, 0xd8, owner, 0, false);
            }
        } else {
            int32_t b = bitmap_index(e);
            bool can_water = (b != 0 && b != 3);
            int32_t m = entities.mode(e);
            auto pit = paths.find(e);
            bool path_empty = (pit == paths.end() || pit->second.empty());
            if (path_empty && (entities.i32(e, 0x14e) & 0x2000) == 0 && m != 0xad && m != 0xaf) {
                Cell p = patrol_waypoint(e);
                Cell cur(entities.x(e), entities.y(e));
                if (p.x == cur.x || p.y == cur.y) {
                    int32_t d = 0;
                    if (p.x == cur.x && (p.x == 0 || p.x >= kWidth - 1)) d = (entities.i32(e, 0x182) + 2) % 8;
                    else if (p.y == cur.y && (p.y == 0 || p.y >= kHeight - 1)) d = (entities.i32(e, 0x182) + 2) % 8;
                    else d = (entities.i32(e, 0x182) + 1) % 8;
                    entities.set_i32(e, 0x182, d);
                    p = patrol_waypoint(e);
                }
                entities.set_i16(e, 0xe2, static_cast<int16_t>(p.x));
                entities.set_i16(e, 0xe4, static_cast<int16_t>(p.y));
                bool routed = false;
                if ((!line_crosses_water(cur, p) || can_water)
                    && (!line_crosses_impassable(cur, p) || (entities.flags(e) & 0x200000) != 0)) {
                    routed = route_and_set(e, cur, p);
                }
                auto pit2 = paths.find(e);
                if (!routed && (pit2 == paths.end() || pit2->second.empty()) && (entities.i32(e, 0x14e) & 0x2000) == 0) {
                    entities.set_i32(e, 0x182, (entities.i32(e, 0x182) + 1) % 8);
                }
            }
        }
    }
    if ((entities.flags(e) & 2) != 0 && (entities.i32(e, 0x14e) & 0x40000) == 0) {
        if ((entities.i32(e, 0x5a) & 4) == 0) step_unit(e);
    } else if (((e ^ frame) & 3) == 0 && (entities.i32(e, 0x14e) & 0x42000) == 0) {
        idle_unit(e);
    }
}

void MovementWorld::standing_garrison(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0 && entities.mode(e) == 0) {
        int32_t b = entities.i32(e, 0x182);
        Cell own(entities.x(e), entities.y(e));
        int32_t occ = occupant(3, own.x, own.y);
        if ((occ != 0 && occ == b) || b == 0) {
            entities.set_i32(e, 0x17e, 5);
        } else {
            Cell off = tables.building_entry(entities.type(b));
            Cell goal(entities.x(b) + off.x, entities.y(b) + off.y);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
            route_and_set(e, own, goal);
        }
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_cast_at(int32_t e, int32_t frame, int32_t cast_mode, int32_t sub, uint32_t table) {
    int32_t packed = entities.i32(e, 0x182);
    Cell target(packed % 128, packed / 128);
    Cell own(entities.x(e), entities.y(e));
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0 && entities.mode(e) != cast_mode) {
        int32_t dx = std::abs(own.x - target.x), dy = std::abs(own.y - target.y);
        if (dx > 1 || dy > 1) {
            route_and_set(e, own, target);
        } else if (dx == 0 && dy == 0) {
            Cell dest = ring_search(target, entities.i32(e, 0xea), e, own.x, own.y);
            route_and_set(e, own, dest);
        } else {
            set_order_mode(e, cast_mode);
            entities.set_i32(e, 0xea, Direction::choose(own, target));
            start_cast(e, 6, sub, table);
            if (entities.mode(e) == 0) entities.set_i32(e, 0x17e, 0);
        }
    }
    if ((entities.flags(e) & 2) != 0) {
        if ((entities.i32(e, 0x5a) & 4) != 0) return;
        Cell cur(entities.x(e), entities.y(e));
        int32_t dx = std::abs(cur.x - target.x), dy = std::abs(cur.y - target.y);
        if (entities.mode(e) == cast_mode && dx <= 1 && dy <= 1 && (dx != 0 || dy != 0)) {
            deliver(e, std::nullopt, PathHandler::Replace);
            stop_unit(e);
        } else {
            step_unit(e);
        }
    } else if (((e ^ frame) & 3) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        idle_unit(e);
    }
}

void MovementWorld::standing_wall(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        int32_t packed = entities.i32(e, 0x182);
        Cell cell(packed % 128, packed / 128);
        int32_t w = wall_entity(0x1d, cell);
        if (w != 0) {
            if (entities.mode(e) != 1 && (entities.i32(e, 0x14e) & 0x8000) == 0) {
                set_flag(e, 0x14e, 0x8000, true);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) post(e, 1, w, packed, false);
            }
        } else {
            Cell own(entities.x(e), entities.y(e));
            entities.set_i32(e, 0x17e, entities.i32(e, 0x186));
            entities.set_i32(e, 0x182, entities.i32(e, 0x18a));
            set_order_mode(e, entities.i32(e, 0x14a));
            entities.set_i32(e, 0xb6, entities.i32(e, 0xce));
            int32_t saved = entities.i32(e, 0x18e);
            Cell goal(saved % 128, saved / 128);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
            route_and_set(e, own, goal);
        }
    }
    standing_tail(e, frame, false);
}

void MovementWorld::standing_convoy(int32_t e, int32_t frame) {
    int32_t t = auto_engage_target(e).value_or(0);
    if (t != 0 && (entities.category(t) == 1 || entities.category(t) == 2)
        && entities.i32(t, 0x4a) == local_player && weapon_class(e) != 0xd) {
        entities.set_i32(e, 0x17e, 0);
        stop_unit(e);
        set_order_mode(e, 0);
    } else if (entities.i32(e, 0x182) != 0 || frame >= 0xbb8) {
        auto pit = paths.find(e);
        if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0
            && (entities.i32(e, 0x5a) & 4) == 0 && (pit == paths.end() || pit->second.empty())) {
            Cell own(entities.x(e), entities.y(e));
            int32_t gx = entities.i16(e, 0xe2), gy = entities.i16(e, 0xe4);
            if (gy == 0xff || (own.x == gx && own.y == gy)) {
                int32_t route = entities.i32(e, 0x182), idx = entities.i32(e, 0x62);
                uint32_t addr = 0x4b7070u + 4u * static_cast<uint32_t>(14 * route + idx);
                gx = tables.exe->i16(addr);
                gy = tables.exe->i16(addr + 2);
                entities.set_i16(e, 0xe2, static_cast<int16_t>(gx));
                entities.set_i16(e, 0xe4, static_cast<int16_t>(gy));
                if (gx == -1) {
                    if (route == 1) mission_flag_6180 = 1;
                    remove_entity(e);
                    return;
                }
                entities.set_i32(e, 0x62, idx + 1);
            }
            route_and_set(e, own, Cell(gx, gy));
        }
    }
    standing_tail(e, frame, false);
}

void MovementWorld::standing_land(int32_t e, int32_t frame) {
    auto pit = paths.find(e);
    if ((pit == paths.end() || pit->second.empty()) && (entities.i32(e, 0x5a) & 4) == 0) {
        if (can_land_here(e)) {
            stop_unit(e);
            deliver(e, std::nullopt, PathHandler::Replace);
            entities.set_i32(e, 8, 4);
            entities.set_i32(e, 0xea, entities.category(e) == 1 ? 1 : 3);
            set_flag(e, 0x56, 0x200000, false);
            clear_selection_mark();
            set_flag(e, 0x56, 4, false);
            set_order_mode(e, 0xac);
        }
        entities.set_i32(e, 0x17e, 0);
    }
    standing_tail(e, frame, false);
}

void MovementWorld::standing_move(int32_t e, int32_t frame) {
    int32_t fl = entities.flags(e);
    if ((fl & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        int32_t a = entities.i32(e, 0x182), gx = a % 128, gy = a / 128;
        if (entities.x(e) == gx && entities.y(e) == gy) {
            wander_hook(e);
        } else if ((fl & 0x40000) != 0) {
            entities.set_i32(e, 0x17e, 0);
            set_order_mode(e, 0);
        } else {
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(gx, gy));
        }
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_leader(int32_t e, int32_t frame) {
    int32_t side = entities.i32(e, 0x4a);
    if (side != 0 && players.i32(side, 0x37e) == e && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        int32_t m = entities.mode(e);
        if ((entities.flags(e) & 2) == 0 && !((m >= 1 && m <= 5) || (m >= 0x23 && m <= 0x41))) {
            set_order_mode(e, 0);
            entities.set_i32(e, 0x17e, 0);
        }
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_drop(int32_t e, int32_t frame) {
    int32_t c = entities.category(e);
    if (c != 2 && c != 1) entities.set_i32(e, 0x17e, 0);
    if ((entities.flags(e) & 2) == 0) {
        int32_t fl = entities.i32(e, 0x14e);
        if ((fl & 0x2000) == 0 && entities.mode(e) != 0x64) {
            int32_t a = entities.i32(e, 0x182);
            if ((fl & 0x200) != 0) {
                set_order_mode(e, 0x64);
                entities.set_i32(e, 0x1e4, 0);
                entities.set_i32(e, 8, 0);
                return;
            }
            int32_t gx = a % 128, gy = a / 128;
            if (entities.x(e) == gx && entities.y(e) == gy) entities.set_i32(e, 0x17e, 0);
            else route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(gx, gy));
        }
    }
    standing_tail(e, frame, false);
}

void MovementWorld::standing_build(int32_t e, int32_t frame) {
    int32_t m = entities.mode(e);
    if (m >= 0xb0 && m <= 0xd7) {
        int32_t t = entities.i32(e, 0xb6);
        if (entities.category(t) == 3 && damage_stage(t) == 2) {
            set_order_mode(e, 0);
            entities.set_i32(e, 0x17e, 0);
            leave_building(e);
        }
        standing_tail(e, frame, false);
    } else if (m == 0) {
        set_order_mode(e, 0);
        entities.set_i32(e, 0x17e, 0);
    } else {
        standing_tail(e, frame, false);
    }
}

void MovementWorld::standing_train(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) != 0 || (entities.i32(e, 0x14e) & 0x2000) != 0) { standing_tail(e, frame, true); return; }
    switch (entities.mode(e)) {
        case 0: case 0x1e: set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0); break;
        case 0x20: entities.set_i32(e, 0x17e, 0x2e); break;
        case 0x21: entities.set_i32(e, 0x17e, 0x2d); break;
        case 0x1f: case 0xe2: train_at_building(e, frame); break;
        default: entities.set_i32(e, 0x17e, 0); break;
    }
}

void MovementWorld::train_at_building(int32_t e, int32_t frame) {
    const auto* img = tables.exe;
    int32_t owner = entities.i32(e, 0x4a);
    int32_t kind = img->i32(0x4cbd70u + 4u * static_cast<uint32_t>(entities.i32(e, 0x1e4)));
    int32_t b = nearest_building_of_kind(kind, entities.x(e), entities.y(e), owner);
    if (touches_building(e, b)) {
        if (status_index(e, 0xa) == 0 && (entities.i32(e, 0x5a) & 0x400) == 0 && (entities.i32(e, 0x14e) & 0x8000) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            int32_t m = entities.mode(e);
            if (m == 0x1f || m == 0xe2) {
                uint32_t c = 0x4c3ce8u + 20u * static_cast<uint32_t>(entities.i32(e, 0x1e4));
                bool ok = pay(owner, img->i32(c), 0, img->i32(c + 4), img->i32(c + 8));
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) {
                    if (ok) post(e, 0x76, m, 5, false); else post(e, 0x69, 0, 0, false);
                }
            }
        }
        standing_tail(e, frame, true);
        return;
    }
    Cell start(entities.x(e), entities.y(e));
    if (b == 0) {
        set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0);
        remove_status(e, 0xa); set_flag(e, 0x5a, 0x400, false);
        standing_tail(e, frame, true);
        return;
    }
    int32_t t = entities.type(b);
    uint32_t d = 0x4ca5c8u + 110u * static_cast<uint32_t>(t);
    int32_t gx = entities.x(b), gy = entities.y(b);
    int32_t cx = static_cast<int16_t>(gx + img->i16(d + 8));
    int32_t cy = static_cast<int16_t>(gy + img->i16(d + 0xa));
    if (passable(e, cx, cy, true)) {
        gx = static_cast<int16_t>(gx + 1); gy = static_cast<int16_t>(gy + 1);
    } else {
        int32_t left = gx - 1, top = gy - 1;
        int32_t right = img->i32(d + 0x10) + gx, bottom = img->i32(d + 0xc) + gy;
        cy = static_cast<int16_t>(bottom);
        int32_t count = 2 * (((right - top) - left) + bottom);
        int32_t dir = 2, i = 0;
        while (i < count) {
            if (passable(e, cx, cy, true)) break;
            ++i;
            auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(dir & 7)];
            cx = static_cast<int16_t>(cx + dx); cy = static_cast<int16_t>(cy + dy);
            if (dir == 0 && cx == top) dir = 6;
            else if (dir == 2 && cx == right) dir = 0;
            else if (dir == 4 && cx == bottom) dir = 2;
            else if (dir == 6 && cx == left) dir = 4;
        }
        if (i < count) { gx = cx; gy = cy; }
    }
    entities.set_i32(e, 0xb6, b);
    entities.set_i16(e, 0xe2, static_cast<int16_t>(gx));
    entities.set_i16(e, 0xe4, static_cast<int16_t>(gy));
    if (!route_and_set(e, start, Cell(gx, gy))) {
        if (on_movement_notice) on_movement_notice(0x4b7148u, 0xa0);
        post(e, 0x69, 0, 0, false);
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_request(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        set_flag(e, 0x14e, 0x8000, true);
        if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) post(e, 0x77, 0, 0, false);
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_leave(int32_t e, int32_t frame) {
    if (entities.mode(e) != 8) { set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0); }
    standing_tail(e, frame, false);
}

void MovementWorld::standing_enhance(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) != 0 || (entities.i32(e, 0x14e) & 0x2000) != 0) { standing_tail(e, frame, true); return; }
    switch (entities.mode(e)) {
        case 0: case 0x1e: set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0); break;
        case 0x1f: case 0xe2: entities.set_i32(e, 0x17e, 0x13); break;
        case 0x21: entities.set_i32(e, 0x17e, 0x2d); break;
        case 0x20: enhance_at_building(e, frame); break;
        default: entities.set_i32(e, 0x17e, 0); break;
    }
}

void MovementWorld::walk_to_building(int32_t e, int32_t b) {
    Cell start(entities.x(e), entities.y(e));
    Cell goal(entities.x(b) + 1, entities.y(b) + 1);
    entities.set_i32(e, 0xb6, b);
    entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
    entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
    if (route_and_set(e, start, goal)) return;
    if (on_movement_notice) on_movement_notice(0x4b7148u, 0xa0);
    post(e, 0x69, 0, 0, false);
}

void MovementWorld::enhance_at_building(int32_t e, int32_t frame) {
    int32_t side = entities.i32(e, 0x4a);
    int32_t code = -1;
    switch (caster_level(e)) {
        case 1: code = 1; break; case 2: code = 0xb; break; case 3: code = 0x16; break; case 4: code = 0x20; break;
        default: break;
    }
    int32_t r = nearest_building_of_kind(code, entities.x(e), entities.y(e), side);
    if (touches_building(e, r)) {
        if (status_index(e, 0xa) == 0 && (entities.i32(e, 0x5a) & 0x400) == 0 && (entities.i32(e, 0x14e) & 0x8000) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            if (entities.mode(e) == 0x20) {
                bool ok = pay(side, 0x1f4, 0, 0, 0);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) {
                    if (ok) post(e, 0x76, 0x20, 7, false); else post(e, 0x69, 0, 0, false);
                }
            }
        }
    } else if (r != 0) {
        walk_to_building(e, r);
    } else {
        set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0);
        remove_status(e, 0xa); set_flag(e, 0x5a, 0x400, false);
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_repair_site(int32_t e, int32_t frame) {
    int32_t side = entities.i32(e, 0x4a);
    if ((entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        int32_t x = entities.x(e), y = entities.y(e);
        int32_t found = reachable_building_of_kind(0x10, x, y, side);
        int32_t o = occupant(3, x, y);
        if (o != 0 && (o == found || tables.building_kind(entities.type(o)) == 0x10)) {
            if (status_index(e, 0xa) == 0 && (entities.i32(e, 0x5a) & 0xa) == 0 && (entities.i32(e, 0x14e) & 0x8000) == 0) {
                set_flag(e, 0x14e, 0x8000, true);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) {
                    post(e, 0x96, entities.i32(e, 0x182), 0, false);
                }
            }
        } else {
            Cell start(x, y);
            int32_t r = reachable_building_of_kind(0x10, start.x, start.y, side);
            if (r != 0) {
                Cell goal(entities.x(r) + 1, entities.y(r) + 1);
                entities.set_i32(e, 0xb6, r);
                entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
                entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
                route_and_set(e, start, goal);
            } else {
                set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0);
                remove_status(e, 0xa); set_flag(e, 0x5a, 0x400, false);
            }
        }
    }
    standing_tail(e, frame, true);
}

void MovementWorld::cyber_at_building(int32_t e, int32_t frame) {
    const auto* img = tables.exe;
    int32_t side = entities.i32(e, 0x4a), a = entities.i32(e, 0x1e4);
    int32_t x = entities.x(e), y = entities.y(e);
    int32_t b = 0;
    if (a >= 0x12 && a <= 0x14) {
        b = nearest_building_of_kind(img->i32(0x4cc05cu + 4u * static_cast<uint32_t>(3 * caster_level(e) + a)), x, y, side);
    } else if (a >= 0x15 && a <= 0x1d) {
        b = nearest_building_of_kind(img->i32(0x4cc0dcu + 4u * static_cast<uint32_t>(caster_level(e))), x, y, side);
    } else {
        diagnostics.emplace_back(0x40520e, e);
        return;
    }
    if (touches_building(e, b)) {
        if (status_index(e, 0xb) == 0 && (entities.i32(e, 0x5a) & 0x800) == 0 && (entities.i32(e, 0x14e) & 0x8000) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            if (entities.mode(e) == 0x21) {
                bool ok = pay(side, img->i32(0x4b6ff0u + 4u * static_cast<uint32_t>(entities.i32(e, 0x1e4))), 0, 0, 0);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) {
                    if (ok) post(e, 0x76, 0x21, 9, false); else post(e, 0x69, 0, 0, false);
                }
            }
        }
    } else if (b != 0) {
        walk_to_building(e, b);
    } else {
        if (side >= 0 && side < 13) {
            for (size_t i = 0; i < 160; ++i) {
                if (ai_slot_entities[static_cast<size_t>(side)][i] == e) {
                    ai_slot_entities[static_cast<size_t>(side)][i] = 0;
                    ai_slot_mask[static_cast<size_t>(side)] &= ~img->i32(0x4cc7acu + 16u * static_cast<uint32_t>(i));
                }
            }
        }
        set_order_mode(e, entities.i32(e, 0x1e4));
        entities.set_i32(e, 0x17e, 0);
        remove_status(e, 0xb);
        add_status(e, 0x32, 0xb);
        set_flag(e, 0x5a, 0x800, false);
    }
    standing_tail(e, frame, true);
}

void MovementWorld::standing_cyber(int32_t e, int32_t frame) {
    if ((entities.flags(e) & 2) != 0 || (entities.i32(e, 0x14e) & 0x2000) != 0) { standing_tail(e, frame, true); return; }
    switch (entities.mode(e)) {
        case 0: case 0x1e: set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0); break;
        case 0x1f: case 0xe2: entities.set_i32(e, 0x17e, 0x13); break;
        case 0x20: entities.set_i32(e, 0x17e, 0x2e); break;
        case 0x12: case 0x13: case 0x14: case 0x21: cyber_at_building(e, frame); break;
        default: entities.set_i32(e, 0x17e, 0); break;
    }
}

bool MovementWorld::building_kind_matches(int32_t type, int32_t kind) {
    if (type == kind) return true;
    switch (kind) {
        case 1: return type == 0x02; case 5: return type == 0x06; case 7: return type == 0x08;
        case 11: return type == 0x0c; case 15: return type == 0x10; case 17: return type == 0x12;
        case 22: return type == 0x17; case 32: return type == 0x21;
        default: return false;
    }
}

int32_t MovementWorld::search_buildings(int32_t kind, int32_t x, int32_t y, int32_t owner, bool entry_test) const {
    if (owner <= 0 || owner >= 13) return 0;
    int32_t best = 65000, id = 0;
    int32_t b = players.i32(owner, 0x392), steps = 0;
    while (b != 0 && steps < 2048) {
        ++steps;
        int32_t t = entities.type(b);
        if (building_kind_matches(t, kind) && damage_stage(b) != 0 && can_reach(entities.x(b), entities.y(b), x, y)) {
            Cell entry = tables.building_entry(t);
            int32_t ex = static_cast<int16_t>(entry.x + entities.x(b));
            int32_t ey = static_cast<int16_t>(entry.y + entities.y(b));
            if (!entry_test || passable(-1, ex, ey, true)) {
                auto [w, h] = tables.building_size(t);
                int32_t d = std::max(std::abs(x - w / 2 - entities.x(b)), std::abs(y - h / 2 - entities.y(b)));
                if (d < best) { best = d; id = b; }
            }
        }
        b = entities.i32(b, 0x76);
    }
    return id;
}

int32_t MovementWorld::nearest_building_of_kind(int32_t kind, int32_t x, int32_t y, int32_t owner) const {
    int32_t o = occupant(3, x, y);
    if (o != 0 && building_kind_matches(entities.type(o), kind)) return o;
    return search_buildings(kind, x, y, owner, false);
}

int32_t MovementWorld::reachable_building_of_kind(int32_t kind, int32_t x, int32_t y, int32_t side) const {
    int32_t o = occupant(3, x, y);
    if (o != 0 && building_kind_matches(entities.type(o), kind)) return o;
    return search_buildings(kind, x, y, side, true);
}

bool MovementWorld::touches_building(int32_t e, int32_t b) const {
    int32_t sx = entities.x(e) - 1, sy = entities.y(e) - 1;
    int32_t n = tables.unit_class(entities.type(e)) + 2;
    int32_t by = sy + n - 1, rx = sx + n - 1;
    auto inside = [](int32_t v) { return v >= 0 && v <= 0x7f; };
    for (int32_t i = 0; i < n; ++i) {
        if (!inside(sx + i)) continue;
        if (inside(sy) && occupant(3, sx + i, sy) == b) return true;
        if (inside(by) && occupant(3, sx + i, by) == b) return true;
    }
    for (int32_t j = 1; j < n - 1; ++j) {
        if (!inside(sy + j)) continue;
        if (inside(sx) && occupant(3, sx, sy + j) == b) return true;
        if (inside(rx) && occupant(3, rx, sy + j) == b) return true;
    }
    return false;
}

void MovementWorld::move_off_building(int32_t e) { leave_building_cell(e); }

void MovementWorld::train_idle(int32_t e, bool enhance) {
    if (rand_next() % 20 < 5) entities.set_i32(e, 0xea, rand_next() % 8);
    animate(e);
    animated_this_frame = true;
    if ((entities.i32(e, 0x5a) & 0x400) == 0) return;
    int32_t side = entities.i32(e, 0x4a);
    set_flag(e, 0x5a, 0x400, false);
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    remove_status(e, 0xa);
    if (enhance) raise_stats(e); else promote(e);
    entities.set_i32(e, 0x17e, 0);
    if (side != 0 && (side_flags(side) & 2) != 0 && occupant(3, entities.x(e), entities.y(e)) != 0) leave_building(e);
}

void MovementWorld::cyber_idle(int32_t e) {
    if (rand_next() % 20 < 5) entities.set_i32(e, 0xea, rand_next() % 8);
    animate(e);
    animated_this_frame = true;
    set_order_mode(e, entities.i32(e, 0x1e4));
    add_status(e, 0x32, 0xb);
}

void MovementWorld::research_idle(int32_t e) {
    if (rand_next() % 20 < 5) entities.set_i32(e, 0xea, rand_next() % 8);
    animate(e);
    animated_this_frame = true;
    if ((entities.i32(e, 0x5a) & 0x200) == 0) return;
    set_flag(e, 0x5a, 0x200, false);
    entities.set_i32(e, 0x17e, 0);
    if (!draw_technology(e)) grant_research_resources(e);
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    remove_status(e, 9);
    int32_t side = entities.i32(e, 0x4a);
    if (side != 0 && (side_flags(side) & 2) != 0) leave_building(e);
}

bool MovementWorld::draw_technology(int32_t) {
    std::array<int32_t, 32> slots{};
    for (int32_t i = 0; i < 32; ++i) slots[static_cast<size_t>(i)] = i;
    for (int32_t i = 0; i < 32; ++i) {
        int32_t r = rand_next() % 32;
        std::swap(slots[static_cast<size_t>(i)], slots[static_cast<size_t>(r)]);
    }
    return false;
}

void MovementWorld::grant_research_resources(int32_t e) {
    int32_t s = entities.i32(e, 0x4a);
    if (s <= 0 || s >= 13) return;
    int32_t v = wrap_add(players.i32(s, 0x326), 5000);
    players.set_i32(s, 0x326, v < 5000 ? v : 5000);
    players.add_i32(s, 0x2f2, 5000);
    players.add_i32(s, 0x2f6, 5000);
}

void MovementWorld::cyber_level_idle(int32_t e) {
    int32_t mode = entities.mode(e);
    bool equipment = (mode >= 0x15 && mode <= 0x1d);
    if (!equipment && rand_next() % 20 < 5) entities.set_i32(e, 0xea, rand_next() % 8);
    animate(e);
    animated_this_frame = true;
    if ((entities.i32(e, 0x5a) & 0x800) == 0) return;
    int32_t s = entities.i32(e, 0x4a);
    if (s == 0) return;
    auto capacity = [&](int32_t sign) {
        players.add_i32(s, 0x312, sign * entity_capacity(e));
        adjust_resource_count(s, e, sign);
    };
    capacity(-1);
    set_flag(e, 0x5a, 0x800, false);
    if (equipment) {
        set_flag(e, 0x14e, 0x200000 << ((mode - 0x15) & 0x1f), true);
    } else {
        if (mode == 0x13) { int32_t v = entities.i32(e, 0xfa) - 2; entities.set_i32(e, 0xfa, v > 0 ? v : 0); }
        if (mode != 0x14 && (entities.i32(e, 0x14e) & 4) != 0) lower_stats(e);
        int32_t set_b = (mode == 0x12) ? 1 : (mode == 0x13 ? 2 : 4);
        int32_t clr_b = (mode == 0x12) ? 6 : (mode == 0x13 ? 5 : 3);
        set_flag(e, 0x14e, clr_b, false);
        set_flag(e, 0x14e, set_b, true);
    }
    if (mode == 0x14) entities.set_i32(e, 0xba + 4 * size_t(cargo_slot_count(e) - 1), 0);
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    remove_status(e, 0xb);
    if (mode == 0x14) raise_stats(e);
    recalculate_carrier_stats(e);
    capacity(1);
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    if ((side_flags(s) & 2) != 0) {
        leave_building(e);
        if (mode != 0x13) return;
    } else {
        entities.set_i32(e, 0x17e, 0);
    }
    if (mode == 0x13) {
        remove_status(e, 0xd);
        add_status(e + 0x800, half_scaled_timer(tables.exe->i32(0x4c43b0)), 0xd);
    }
}

void MovementWorld::lower_stats(int32_t e) {
    const auto* img = tables.exe;
    for (int32_t k = 0; k <= 9; ++k) {
        size_t slot = 0x102u + 4u * static_cast<size_t>(k);
        int32_t v = entities.i32(e, slot);
        if (k != 6 && k != 7) {
            if (v <= 1) continue;
            if (img->i32(0x4c6378u + 4u * static_cast<uint32_t>(19 * unit_race(e) + k)) > v) entities.set_i32(e, slot, v - 1);
            continue;
        }
        int32_t w = entities.i32(e, 0x11e);
        if (w < 2) continue;
        int32_t r = unit_race(e);
        if (r < 0 || r > 4) continue;
        int32_t owner = entities.i32(e, 0x4a);
        int32_t limit = players.i32(owner, (r == 0 || r == 3) ? 0x34e : 0x34a);
        if (limit > w && img->i32(0x4c6394u + 4u * 19u * static_cast<uint32_t>(r)) > w) {
            entities.set_i32(e, slot, entities.i32(e, slot) - 1);
        }
    }
}

void MovementWorld::owner_power_expired(int32_t e, int32_t bit) {
    int32_t s = entities.i32(e, 0x4a);
    if (s == local_player && on_music_cue) {
        on_music_cue(MusicStopCue{});
        on_music_cue(MusicPlayCue{background_music_track, true});
    }
    if (s > 0 && s < 13 && (players.i32(s, 0x32e) & 2) != 0) players.set_i32(s, 0x326, 0);
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~bit);
    if (s > 0 && s < 13) players.set_i32(s, 0x32e, players.i32(s, 0x32e) & ~bit);
}

void MovementWorld::timed_animation_idle(int32_t e) {
    animate(e);
    animated_this_frame = true;
    int32_t m = entities.mode(e), fr = entities.i32(e, 8);
    if (m == 0x63 ? (fr != 7) : (fr != 0)) return;
    if (m == 0x7f) set_flag(e, 0x56, 0x20, true);
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    entities.set_i32(e, 0xb6, 0);
}

int32_t MovementWorld::merge_partner(int32_t e) const {
    if (entities.type(e) != 0x2a) return 0;
    int32_t x = entities.x(e), y = entities.y(e), found = 0;
    for (int32_t cx = x - 1; cx <= x + 1; ++cx) {
        for (int32_t cy = y - 1; cy <= y + 1; ++cy) {
            if (cx == x && cy == y) continue;
            int32_t o = occupant(1, cx, cy);
            if (entities.type(o) == 0x28 || o == e) { if (o != 0) found = o; }
            else if (o != 0) return 0;
        }
    }
    return found;
}

void MovementWorld::merge_idle(int32_t e) {
    const auto* img = tables.exe;
    int32_t f = merge_partner(e);
    if (f == 0) return;
    if (!pay(entities.i32(e, 0x4a), img->i32(0x4c4198), img->i32(0x4c41a4), img->i32(0x4c419c), img->i32(0x4c41a0))) return;
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    promote(e);
    entities.set_i32(e, 0x17e, 0);
    unload_cargo(f, Cell(entities.x(f), entities.y(f)));
    remove_entity(f);
}

int32_t MovementWorld::unit_race(int32_t e) const {
    uint16_t w = tables.exe->u16(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(e)));
    if ((w & 0x80) != 0) return 0;
    if ((w & 0x100) != 0) return 2;
    if ((w & 0x200) != 0) return 3;
    return (w & 0x40) != 0 ? 1 : 4;
}

void MovementWorld::raise_stats(int32_t e) {
    const auto* img = tables.exe;
    for (int32_t k = 0; k <= 9; ++k) {
        size_t slot = 0x102u + 4u * static_cast<size_t>(k);
        int32_t v = entities.i32(e, slot);
        if (k != 6 && k != 7) {
            if (v < 0) continue;
            if (img->i32(0x4c6378u + 4u * static_cast<uint32_t>(19 * unit_race(e) + k)) > v) entities.set_i32(e, slot, v + 1);
            continue;
        }
        int32_t w = entities.i32(e, 0x11e), owner = entities.i32(e, 0x4a);
        if (w < 0 || owner == 0) continue;
        int32_t r = unit_race(e);
        if (r < 0 || r > 4) continue;
        int32_t limit = players.i32(owner, (r == 0 || r == 3) ? 0x34e : 0x34a);
        if (limit > w && img->i32(0x4c6394u + 4u * 19u * static_cast<uint32_t>(r)) > w) {
            entities.set_i32(e, slot, entities.i32(e, slot) + 1);
        }
    }
}

int32_t MovementWorld::building_type_plus_one(int32_t x, int32_t y) const {
    int32_t o = occupant(3, x, y);
    return (o != 0 && damage_stage(o) != 0 && entities.i32(o, 0xca) != 0) ? (entities.type(o) + 1) : 0;
}

void MovementWorld::wander_hook(int32_t e) {
    int32_t fl = entities.i32(e, 0x14e);
    if (!((entities.i32(e, 0x17e) == 5 && entities.mode(e) == 0) || (fl & 0x4000) != 0)) return;
    if ((fl & 0x8000) != 0) return;
    std::optional<int32_t> toward;
    if ((fl & 0x100) != 0 && session_mode == 0) {
        int32_t h = players.i32(local_player, 0x37e);
        toward = Direction::choose(Cell(entities.x(e), entities.y(e)), Cell(entities.x(h), entities.y(h)));
    }
    wander(e, true, toward);
}

void MovementWorld::wander(int32_t e, bool follow, std::optional<int32_t> toward) {
    int32_t fl = entities.i32(e, 0x14e);
    if ((fl & 0x8000) != 0 || entities.category(e) != 1) return;
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7 || (entities.flags(e) & 2) != 0 || m != 0) return;
    int32_t x = entities.x(e), y = entities.y(e);
    auto clamp_c = [](Cell c) {
        auto one = [](int32_t v, int32_t sz) {
            int32_t w = static_cast<int16_t>(v);
            int32_t lo = w < sz - 2 ? w : sz - 2;
            return lo > 1 ? lo : 1;
        };
        return Cell(one(c.x, kWidth), one(c.y, kHeight));
    };
    auto jitter = [&](Cell& c) {
        int32_t r = rand_next() % 3;
        if (r == 1) c.x -= 1; else if (r == 2) c.x += 1;
        r = rand_next() % 3;
        if (r == 1) c.y -= 1; else if (r == 2) c.y += 1;
    };
    if (!follow) {
        if (rand_next() % 100 != 5) return;
        if (building_type_plus_one(x, y) != 0) move_off_building(e);
        Cell to(x, y);
        jitter(to);
        to = clamp_c(to);
        Cell from(entities.x(e), entities.y(e));
        if (!passable(e, to.x, to.y, false)) return;
        if (building_type_plus_one(from.x, from.y) != building_type_plus_one(to.x, to.y)) return;
        if (line_crosses_impassable(from, to)) return;
        entities.set_i16(e, 0xe2, static_cast<int16_t>(to.x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(to.y));
        set_order_mode(e, 0);
        entities.set_i32(e, 0xea, Direction::choose(from, to));
        set_flag(e, 0x14e, 0x80, false);
        if (entities.category(e) == 1 && entities.type(e) == 9) { deliver(e, std::vector<Cell>{to}, PathHandler::Replace); return; }
        route_and_set(e, from, to);
        return;
    }
    if ((fl & 0x4000) != 0 && (entities.i32(e, 0x5a) & 0x20) != 0) {
        set_flag(e, 0x5a, 0x20, false);
        if (research_gather_cell(x, y, e, 0xb) != 0) set_flag(e, 0x14e, 0x4000, false);
        else add_status(e, 0xa, 5);
        return;
    }
    (void)rand_next();
    if (rand_next() % 100 < 5) return;
    Cell to(x, y);
    int32_t p = rand_next() % 100;
    if (building_type_plus_one(x, y) != 0) move_off_building(e);
    Cell from(entities.x(e), entities.y(e));
    if (toward) {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(*toward & 7)];
        to.x += dx; to.y += dy;
        bool keep = passable(e, static_cast<int16_t>(to.x), static_cast<int16_t>(to.y), false) && rand_next() % 4 != 0
                 && building_type_plus_one(to.x, to.y) == building_type_plus_one(from.x, from.y);
        if (!keep) { to.x -= dx; to.y -= dy; jitter(to); }
    } else if (p < 15) {
        jitter(to);
    } else {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(entities.i32(e, 0xea) & 7)];
        to.x += dx; to.y += dy;
    }
    to = clamp_c(to);
    if (!passable(e, to.x, to.y, false)) return;
    if (building_type_plus_one(to.x, to.y) != building_type_plus_one(from.x, from.y)) return;
    entities.set_i16(e, 0xe2, static_cast<int16_t>(to.x));
    entities.set_i16(e, 0xe4, static_cast<int16_t>(to.y));
    entities.set_i32(e, 0xea, Direction::choose(from, to));
    set_order_mode(e, 0);
    set_flag(e, 0x14e, 0x80, false);
    route_and_set(e, from, to);
}

void MovementWorld::standing_ai_move(int32_t e, int32_t frame, bool is_order18) {
    int32_t side = entities.i32(e, 0x4a);
    auto target = auto_engage_target(e);
    if (entities.mode(e) == 0 && (entities.flags(e) & 2) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
        bool engaged = false;
        if (target && *target != 0) {
            if (is_order18) {
                ai_hit_reaction(e, *target, 0);
                engaged = true;
            } else {
                int32_t to = entities.i32(*target, 0x4a);
                if (to == 0 || (to > 0 && to < 13 && players.i32(to, 0x37e) == *target)) {
                    ai_hit_reaction(e, *target, 0);
                    engaged = true;
                }
            }
        }
        if (!engaged && side >= 0 && side < 13) {
            int32_t slot = entities.i32(e, 0x182);
            auto& tbl = is_order18 ? ai_target_18[static_cast<size_t>(side)] : ai_target_03[static_cast<size_t>(side)];
            int32_t packed = (slot >= 0 && slot < 12 && tbl[static_cast<size_t>(slot)] != -1) ? tbl[static_cast<size_t>(slot)] : 0;
            int32_t range = tables.exe->i32(0x4bc504u + 184u * static_cast<uint32_t>(entities.type(e)));
            int32_t gx = static_cast<int16_t>(packed % 128), gy = static_cast<int16_t>(packed / 128);
            if (packed == -1 || (entities.flags(e) & 0x40000) != 0) {
                entities.set_i32(e, 0x17e, 5);
            } else if (std::abs(gx - entities.x(e)) <= range && std::abs(gy - entities.y(e)) <= range) {
                entities.set_i32(e, 0x17e, 5);
                tbl[slot] = -1;
            } else if ((entities.i32(e, 0x14e) & 0x8000) == 0) {
                set_flag(e, 0x14e, 0x8000, true);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) {
                    post(e, 0xf4, 2, 1, false);
                    post(e, 0, 0, packed, false);
                }
            }
        }
    }
    standing_tail(e, frame, !is_order18);
}

bool MovementWorld::has_active_builder(int32_t id) const {
    int32_t c = entities.category(id);
    if (c == 2) {
        if (entities.i32(id, 0xca) != 0) return false;
        for (const auto& row : status_entries) {
            int32_t u = row.entity % 2048;
            int32_t m = entities.mode(u);
            if (entities.category(u) == 1 && entities.i32(u, 0xb6) == id && m >= 0x4d && m <= 0x4f) return true;
        }
    } else if (c == 3) {
        if (entities.i32(id, 0xca) != 0 || entities.i32(id, 0x1e8) != 0) return false;
        for (const auto& row : status_entries) {
            int32_t u = row.entity % 2048;
            int32_t m = entities.mode(u);
            if (entities.category(u) == 1 && entities.i32(u, 0xb6) == id && m >= 0xb0 && m <= 0xd7) return true;
        }
    }
    return false;
}

uint8_t MovementWorld::check_ai_build_site(int32_t e, int32_t k, int32_t X, int32_t Y) const {
    auto clamp = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    int32_t pad = (tables.building_kind(k) != 2) ? 1 : 0;
    auto [w, h] = tables.building_size(k);
    int32_t x_end = X + w;
    if (clamp(x_end) != x_end) return 0x80;
    uint8_t bl = 0;
    for (int16_t cx = static_cast<int16_t>(X); cx < x_end; ++cx) {
        int32_t y_end = Y + h + pad;
        if (clamp(y_end) != y_end || cx < 0 || cx >= kWidth || clamp(Y - pad) + pad != Y) return 0x80;
        for (int16_t cy = static_cast<int16_t>(Y - pad); cy < y_end; ++cy) {
            if (cy < 0 || cy >= kHeight) return 0x80;
            bool res = is_gather_cell(cx, cy, 0xb);
            if (res) bl |= 0x08;
            int32_t occ1 = occupant(1, cx, cy);
            if (occ1 != 0) {
                if (occ1 != e) return 0x80;
                bl |= 0x01;
            } else if (!res) {
                if (!passable(e, cx, cy, false)) return 0x80;
            }
            int32_t occ3 = occupant(3, cx, cy);
            if (occ3 != 0) {
                if (entities.i32(occ3, 0xca) > 0 || entities.type(occ3) != k
                    || entities.x(occ3) != X || entities.y(occ3) != Y || has_active_builder(occ3)) return 0x80;
            }
        }
    }
    return bl;
}

void MovementWorld::standing_build_plan(int32_t e, int32_t frame) {
    int32_t side = entities.i32(e, 0x4a);
    if (entities.mode(e) != 0 || side < 0 || side >= 13) { standing_tail(e, frame, false); return; }
    bool free_slot = false;
    int32_t last = cargo_slot_count(e) - 1;
    for (int32_t i = 0; i < last; ++i) if (entities.i32(e, 0xba + 4 * size_t(i)) == 0) free_slot = true;
    if (!free_slot) {
        int32_t x = entities.x(e), y = entities.y(e);
        int32_t d = nearest_depot(x, y, side);
        if (d == 0) { set_order_mode(e, 0xc); deposit_cargo(e, Cell(x, y)); }
        else {
            auto [w, h] = tables.building_size(entities.type(d));
            int32_t gx = static_cast<int16_t>(entities.x(d) + w / 2);
            int32_t gy = static_cast<int16_t>(entities.y(d) + h / 2);
            entities.set_i32(e, 0xb6, d);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(gx));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(gy));
            entities.set_i16(e, 0xde, static_cast<int16_t>(kWidth));
            entities.set_i16(e, 0xe0, static_cast<int16_t>(kHeight));
            set_order_mode(e, 0xc);
            route_and_set(e, Cell(x, y), Cell(gx, gy));
        }
        standing_tail(e, frame, false);
        return;
    }
    int32_t k = 0xff;
    for (size_t i = 0; i < 160; ++i) {
        if (ai_slot_entities[static_cast<size_t>(side)][i] == e) {
            k = tables.exe->i32(0x4cc7a8u + 16u * static_cast<uint32_t>(i));
            break;
        }
    }
    if (k == 0xff) { standing_tail(e, frame, false); return; }
    auto& plan = ai_build_plans[static_cast<size_t>(side)][k];
    uint8_t st = check_ai_build_site(e, k, plan.x, plan.y);
    plan.status = st;
    if ((st & 8) != 0) {
        int32_t x0 = plan.x, y0 = plan.y - 2;
        auto [w, h] = tables.building_size(k);
        bool done = false;
        for (int32_t y = y0; y < y0 + h + 4 && !done; ++y) {
            if (y < 0 || y >= kHeight) continue;
            for (int32_t x = x0; x < x0 + w && !done; ++x) {
                if (x < 0 || x >= kWidth) continue;
                if (is_gather_cell(x, y, 0xb)) {
                    if ((entities.i32(e, 0x14e) & 0x8000) == 0) {
                        set_flag(e, 0x14e, 0x8000, true);
                        if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) post(e, 0xb, 0, y * 128 + x, false);
                    }
                    set_flag(e, 0x14e, 0x20000, true);
                    entities.set_i32(e, 0xd2, k);
                    int32_t idx = 5 * (y - y0) + (x - x0);
                    if (idx >= 0 && idx < 36) plan.grid[static_cast<size_t>(idx)] = e;
                    done = true;
                }
            }
        }
    } else if ((st & 2) != 0) {
        int32_t x0 = plan.x, y1 = plan.y - 1;
        auto [w, h] = tables.building_size(k);
        for (int32_t y = y1; y < y1 + h + 2; ++y) {
            for (int32_t x = x0; x < x0 + w; ++x) {
                int32_t o = occupant(1, x, y);
                if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0 && o != 0 && o != e && entities.mode(o) != 8) {
                    post(o, 8, e, 0xa, false);
                }
            }
        }
    } else if ((st & 0x80) != 0) {
        entities.set_i32(e, 0x17e, 0);
        set_order_mode(e, 0);
        if (k >= 0 && k < 160) ai_slot_entities[static_cast<size_t>(side)][static_cast<size_t>(k)] = 0;
        plan.x = 0x80; plan.y = 0x80;
    } else {
        int32_t px = static_cast<int16_t>(plan.x + 1), py = static_cast<int16_t>(plan.y + 1);
        bool is_fb = (k == 2 || k == 6 || k == 8 || k == 0xc || k == 0x10 || k == 0x12 || k == 0x17 || k == 0x21);
        int32_t msg = (k >= 0 && k <= 0x27 && !is_fb) ? (0xb0 + k) : 1;
        if ((entities.i32(e, 0x14e) & 0x8000) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            if ((entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0) post(e, msg, 0, py * 128 + px, false);
        }
        entities.set_i32(e, 0x17e, 0x12);
    }
    standing_tail(e, frame, false);
}

bool MovementWorld::has_nearby_resource(int32_t u) const {
    auto clamp = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    int32_t ux = entities.x(u), uy = entities.y(u), r = entities.i32(u, 0xf6);
    int32_t x0 = clamp(ux - r), y0 = clamp(uy - r), x1 = clamp(ux + r), y1 = clamp(uy + r);
    for (int32_t cx = x0; cx <= x1; ++cx) {
        for (int32_t cy = y0; cy <= y1; ++cy) {
            if (is_gather_cell(cx, cy, 0xb) && can_reach(cx, cy, ux, uy)) return true;
        }
    }
    return false;
}

int32_t MovementWorld::nearest_resource_ally(int32_t side, int32_t e) const {
    if (side <= 0 || side >= 13) return 0;
    int32_t ex = entities.x(e), ey = entities.y(e);
    int32_t best = 0, best_dist = 0x98967f;
    int32_t u = players.i32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        ++steps;
        if (u != e && can_reach(entities.x(u), entities.y(u), ex, ey) && has_nearby_resource(u)) {
            int32_t dx = ex - entities.x(u), dy = ey - entities.y(u);
            uint32_t sq = static_cast<uint32_t>(wrap_add(wrap_mul(dx, dx), wrap_mul(dy, dy)));
            int32_t d = static_cast<int32_t>(std::trunc(std::sqrt(static_cast<double>(sq))));
            if (d < best_dist) { best_dist = d; best = u; }
        }
        u = entities.i32(u, 0x76);
    }
    return best;
}

void MovementWorld::standing_ai_worker(int32_t e, int32_t frame) {
    int32_t side = entities.i32(e, 0x4a);
    int32_t v = (side >= 0 && side < 13) ? computer_player_mode[static_cast<size_t>(side)] : 0;
    if (v != 0 && v != 2) {
        int32_t x = entities.x(e), y = entities.y(e);
        int32_t f14e = entities.i32(e, 0x14e);
        if ((f14e & 0x4000) == 0 && entities.mode(e) == 0) {
            int32_t count = 0, last = cargo_slot_count(e) - 1;
            for (int32_t i = 0; i < last; ++i) if (entities.i32(e, 0xba + 4 * size_t(i)) != 0) ++count;
            if (count != 0) {
                int32_t d = nearest_depot(x, y, side);
                if (d != 0) { set_order_mode(e, 0xc); route_to_depot(e, d); }
            } else {
                int32_t d = nearest_depot(x, y, side);
                int32_t gx = x, gy = y;
                if (d != 0) {
                    auto [w, h] = tables.building_size(entities.type(d));
                    gx = static_cast<int16_t>(entities.x(d) + w / 2);
                    gy = static_cast<int16_t>(entities.y(d) + h / 2);
                }
                set_order_mode(e, 0xb);
                if (research_gather_cell(gx, gy, e, 0xb) != 0 || research_gather_cell(x, y, e, 0xb) != 0) {
                    entities.set_i16(e, 0xde, static_cast<int16_t>(kWidth));
                    entities.set_i16(e, 0xe0, static_cast<int16_t>(kHeight));
                } else {
                    int32_t r = nearest_resource_ally(side, e);
                    if (r == 0 || research_gather_cell(entities.x(r), entities.y(r), e, 0xb) == 0) {
                        set_flag(e, 0x14e, 0x4000, true);
                        add_status(e, 0xa, 5);
                    }
                }
            }
        } else if ((f14e & 0x4000) == 0 && (entities.flags(e) & 2) == 0 && (f14e & 0x2000) == 0 && entities.mode(e) == 0xc) {
            route_to_depot(e, nearest_depot(x, y, side));
        }
    }
    wander_hook(e);
    standing_tail(e, frame, false);
}

} // namespace ww2
