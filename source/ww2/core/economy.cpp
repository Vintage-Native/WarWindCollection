#include "world.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ww2 {

// ===== Gathering =====

bool MovementWorld::is_gather_cell(int32_t x, int32_t y, int32_t mode) const {
    int32_t s = scenery(y * 128 + x);
    return (mode == 0xf1) ? (s >= 0xfc && s < 0xff) : (s >= 0 && s < 9);
}

int32_t MovementWorld::gather_arrival(int32_t e, Cell cur) {
    if (entities.int32(e, 0x17e) == 5) return 1;
    bool has_free = false;
    int32_t last = cargo_slot_count(e) - 1;
    if (last >= 0) {
        for (int32_t i = 0; i <= last; ++i) {
            if (entities.int32(e, 0xba + 4 * i) == 0) { has_free = true; break; }
        }
    }
    if (entities.type(e) == 2) has_free = true;
    if (!has_free) {
        set_order_mode(e, 0);
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
        return 1;
    }
    if (!find_adjacent_gather_cell(cur.x, cur.y, entities.int32(e, 0xea), e, 0x0b)) {
        research_gather_cell(cur.x, cur.y, e, entities.mode(e));
        return 1;
    }
    if (entities.int16(e, 0xe0) == 0x80) {
        entities.set_int16(e, 0xe0, cur.y);
        entities.set_int16(e, 0xde, cur.x);
        entities.set_int8(e, 0x17b, entities.int32(e, 0xea));
    }
    remove_status(e, 3);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~8);
    int32_t time = tables.executable.int32(0x4c60d0) - tables.executable.int32(0x4c60cc);
    int32_t owner = entities.int32(e, 0x4a);
    if (owner > 0 && owner < PlayerTable::kCount && (players.int32(owner, 0x32e) & 0x40000000) != 0) time /= 2;
    add_status(e, time, 3);
    return 1;
}

int32_t MovementWorld::gather_site_arrival(int32_t e, Cell cur) {
    if (entities.int32(e, 0x17e) == 5) return 1;
    if (!find_adjacent_gather_cell(cur.x, cur.y, entities.int32(e, 0xea), e, 0xf1)) {
        research_gather_cell(cur.x, cur.y, e, entities.mode(e));
        return 1;
    }
    if (entities.int16(e, 0xe0) == 0x80) {
        entities.set_int16(e, 0xe0, cur.y);
        entities.set_int16(e, 0xde, cur.x);
        entities.set_int8(e, 0x17b, entities.int32(e, 0xea));
    }
    int32_t owner = entities.int32(e, 0x4a);
    if (owner != 0) {
        if (owner >= 0 && owner < PlayerTable::kCount) {
            players.set_int32(owner, 0x316, wrap_add(players.int32(owner, 0x316), 7));
        } else {
            diagnostics.push_back({0x431025, e});
        }
    }
    remove_status(e, 3);
    return 1;
}

bool MovementWorld::find_adjacent_gather_cell(int32_t x, int32_t y, int32_t f, int32_t e, int32_t mode) {
    for (int32_t i = 0; i <= 4; ++i) {
        int32_t count = (i == 0) ? 1 : 2;
        int32_t ds[2] = { (i == 0) ? f : (f - i), f + i };
        for (int32_t k = 0; k < count; ++k) {
            int32_t dd = ds[k] & 7;
            int32_t nx = x + kDirectionDeltas[dd].first;
            int32_t ny = y + kDirectionDeltas[dd].second;
            if (nx >= 0 && nx < width && ny >= 0 && ny < height && is_gather_cell(nx, ny, mode)) {
                entities.set_int32(e, 0xea, dd);
                return true;
            }
        }
    }
    return false;
}

int32_t MovementWorld::research_gather_cell(int32_t x, int32_t y, int32_t e, int32_t mode) {
    if (mode != 0x0b && mode != 0xf1) {
        diagnostics.push_back({0x409b70, e});
        return 0;
    }
    int32_t dir = (entities.int16(e, 0xde) == width) ? entities.int32(e, 0xea) : entities.int8(e, 0x17b);
    if (dir < 0 || dir > 7) {
        diagnostics.push_back({0x409b70, e});
        return 0;
    }
    auto clamp_v = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    for (int32_t pass = 0; pass < 2; ++pass) {
        for (int32_t half = 0; half < 2; ++half) {
            if (half == 1) dir = (dir + 4) & 7;
            int32_t off = (dir + 2) & 7;
            for (int32_t i = 0; i <= 6; i += 3) {
                int32_t cx = x + kDirectionDeltas[off].first * i;
                int32_t cy = y + kDirectionDeltas[off].second * i;
                if (clamp_v(cx) == cx && clamp_v(cy) == cy && can_reach(x, y, cx, cy) &&
                    scan_gather_line(e, dir, mode, cx, cy)) {
                    entities.set_int16(e, 0xde, cx);
                    entities.set_int16(e, 0xe0, cy);
                    entities.set_int8(e, 0x17b, dir);
                    return 1;
                }
            }
        }
    }
    bool all_empty = true;
    for (int32_t s : {0xba, 0xbe, 0xc2, 0xc6}) {
        if (entities.int32(e, s) != 0) { all_empty = false; break; }
    }
    if (all_empty) {
        stop_unit(e);
        entities.set_int32(e, 0xc, 0);
        set_order_mode(e, 0);
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
        return 0;
    }
    int32_t t = nearest_depot(x, y, entities.int32(e, 0x4a)) & 0xffff;
    if (t == 0) {
        stop_unit(e);
        entities.set_int32(e, 0xc, 0);
        set_order_mode(e, 0);
        return 0;
    }
    route_to_depot(e, t);
    entities.set_int32(e, 0xb6, t);
    entities.set_int16(e, 0xde, x);
    entities.set_int16(e, 0xe0, y);
    auto size = tables.building_size(entities.type(t));
    Cell center(entities.x(t) + size.width / 2, entities.y(t) + size.height / 2);
    remove_status(e, 3);
    remove_status(e, 0x1f);
    Cell cur(entities.x(e), entities.y(e));
    entities.set_int16(e, 0xe2, center.x);
    entities.set_int16(e, 0xe4, center.y);
    set_order_mode(e, 0x0c);
    PathQueue queue = pending_requests;
    int32_t routed = route_or_queue(e, cur, center, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (routed != 0) path_set(e);
    return 1;
}

bool MovementWorld::scan_gather_line(int32_t e, int32_t dir, int32_t mode, int32_t cx, int32_t cy) {
    auto clamp_v = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    if (clamp_v(cx) != cx || clamp_v(cy) != cy) return false;
    bool found = false;
    Cell fn, fs;
    for (int32_t j = 0; j <= 10 && !found; ++j) {
        int32_t sx = cx + kDirectionDeltas[dir].first * j;
        int32_t sy = cy + kDirectionDeltas[dir].second * j;
        if (sx < 0 || sx >= width || sy < 0 || sy >= height) continue;
        for (int32_t k = 0; k < 8; ++k) {
            int32_t d = (k + dir) & 7;
            Cell n(sx + kDirectionDeltas[d].first, sy + kDirectionDeltas[d].second);
            if (n.x < 0 || n.x >= width || n.y < 0 || n.y >= height) continue;
            if (is_gather_cell(n.x, n.y, mode)) {
                fn = n;
                fs = Cell(sx, sy);
                found = true;
                break;
            }
        }
    }
    if (!found) return false;
    Cell cur(entities.x(e), entities.y(e));
    PathQueue queue = pending_requests;
    if (cur == fn) {
        entities.set_int16(e, 0xe2, fs.x);
        entities.set_int16(e, 0xe4, fs.y);
        int32_t routed = route_or_queue(e, cur, fs, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (routed == 0) return true;
        auto it = paths.find(e);
        if (it == paths.end() || it->second.empty()) return true;
        Cell head = it->second.front();
        entities.set_int32(e, 0xea, Direction::choose(cur.x, cur.y, head.x, head.y));
        path_set(e);
        if (mode == 0x0b) set_order_mode(e, 0x86);
        else if (mode == 0xf1) set_order_mode(e, 0x87);
        return true;
    }
    entities.set_int16(e, 0xe2, fn.x);
    entities.set_int16(e, 0xe4, fn.y);
    int32_t routed = route_or_queue(e, cur, fn, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (routed == 0) return true;
    entities.set_int32(e, 0xea, Direction::choose(cur.x, cur.y, fn.x, fn.y));
    path_set(e);
    set_order_mode(e, mode);
    return true;
}

int32_t MovementWorld::damage_stage(int32_t id) const {
    if (entities.category(id) != 3) return entities.int32(id, 8);
    int32_t hp = entities.int32(id, 0xca);
    if (hp <= 0) return 0;
    return (tables.executable.int32(0x4ca5cc + 110 * entities.type(id)) / 2 < hp) ? 2 : 1;
}

int32_t MovementWorld::nearest_depot(int32_t x, int32_t y, int32_t owner) const {
    if (owner <= 0 || owner >= PlayerTable::kCount) return 0;
    int32_t best = 65000, id = 0, b = players.int32(owner, 0x392), steps = 0;
    while (b != 0 && steps < 2048) {
        steps += 1;
        int32_t k = entities.type(b);
        if (tables.executable.byte(0x4ca605 + 110 * k) != 0 && damage_stage(b) != 0 && entities.int32(b, 0xca) > 0 &&
            can_reach(entities.x(b), entities.y(b), x, y)) {
            auto size = tables.building_size(k);
            int32_t d = std::max(std::abs(x - size.width / 2 - entities.x(b)),
                                 std::abs(y - size.height / 2 - entities.y(b)));
            if (d < best) { best = d; id = b; }
        }
        b = entities.int32(b, 0x76);
    }
    return id;
}

void MovementWorld::route_to_depot(int32_t e, int32_t t) {
    entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x20000);
    auto size = tables.building_size(entities.type(t));
    int32_t tx = entities.x(t), ty = entities.y(t);
    Cell center(tx + size.width / 2, ty + size.height / 2);
    auto accepts = [&](Cell c) {
        int32_t o = occupant(3, c.x, c.y);
        return (o == 0 || o == t) && passable(-1, c.x, c.y);
    };
    auto scan = [&](bool row, int32_t step, int32_t side) -> std::optional<Cell> {
        int32_t line = row ? (center.y + (side != 0 ? 2 : -3)) : (center.x + (side != 0 ? 2 : -3));
        int32_t base = row ? center.x : center.y;
        if (step == 1) {
            for (int32_t v = base - 3; v <= base + 1; ++v) {
                Cell c = row ? Cell(v, line) : Cell(line, v);
                if (accepts(c)) return c;
            }
        } else if (step == -1) {
            for (int32_t v = base + 2; v >= base - 2; --v) {
                Cell c = row ? Cell(v, line) : Cell(line, v);
                if (accepts(c)) return c;
            }
        }
        return std::nullopt;
    };
    struct Try { bool row; int32_t step; int32_t side; };
    int32_t d = Direction::choose(center.x, center.y, entities.x(e), entities.y(e));
    Cell cand;
    Try tries[4];
    switch (d) {
    case 0: cand = Cell(tx, ty - 1); tries[0] = {true, 1, 0}; tries[1] = {false, 0, 1}; tries[2] = {false, 1, 1}; tries[3] = {true, 1, 1}; break;
    case 1: cand = Cell(tx + size.width, ty - 1); tries[0] = {true, -1, 0}; tries[1] = {false, 1, 1}; tries[2] = {false, 1, 0}; tries[3] = {true, -1, 1}; break;
    case 2: cand = Cell(tx + size.width, ty); tries[0] = {false, -1, 1}; tries[1] = {true, -1, 1}; tries[2] = {true, -1, 0}; tries[3] = {false, -1, 0}; break;
    case 3: cand = Cell(tx + size.width, ty + size.height); tries[0] = {true, -1, 1}; tries[1] = {false, -1, 1}; tries[2] = {false, -1, 0}; tries[3] = {true, -1, 0}; break;
    case 4: cand = Cell(tx, ty + size.height); tries[0] = {false, 1, 1}; tries[1] = {true, -1, 0}; tries[2] = {false, -1, 1}; tries[3] = {true, 1, 0}; break;
    case 5: cand = Cell(tx - 1, ty + size.height); tries[0] = {true, 1, 1}; tries[1] = {false, -1, 0}; tries[2] = {true, 1, 0}; tries[3] = {false, -1, 1}; break;
    case 6: cand = Cell(tx - 1, ty); tries[0] = {false, 1, 0}; tries[1] = {true, 1, 0}; tries[2] = {false, 1, 1}; tries[3] = {true, 1, 1}; break;
    default: cand = Cell(tx - 1, ty - 1); tries[0] = {true, 1, 0}; tries[1] = {false, 1, 0}; tries[2] = {false, 1, 1}; tries[3] = {true, 1, 1}; break;
    }
    if (!accepts(cand)) {
        for (const auto& attempt : tries) {
            if (auto c = scan(attempt.row, attempt.step, attempt.side)) { cand = *c; break; }
        }
    }
    entities.set_int32(e, 0xb6, t);
    Cell cur(entities.x(e), entities.y(e));
    entities.set_int16(e, 0xe2, cand.x);
    entities.set_int16(e, 0xe4, cand.y);
    set_order_mode(e, 0x0c);
    PathQueue queue = pending_requests;
    int32_t routed = route_or_queue(e, cur, cand, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (routed != 0) path_set(e);
}

std::optional<int32_t> MovementWorld::make_item(int32_t type, int32_t x, int32_t y, int32_t quantity) {
    auto id_opt = entities.allocate_slot(7);
    if (!id_opt) return std::nullopt;
    int32_t id = *id_opt;
    paths.erase(id);
    entities.set_int32(id, 0x96, live_entity_head);
    entities.set_int32(live_entity_head, 0x92, id);
    live_entity_head = id;
    entities.set_int32(id, 0, type);
    entities.set_int32(id, 0x62, quantity);
    entities.set_int32(id, 0xca, quantity);
    entities.set_int32(id, 8, type);
    entities.set_int32(id, 0x52, static_cast<int32_t>(0x8001034eu));
    entities.set_int16(id, 0x4e, x);
    entities.set_int16(id, 0x50, y);
    if (type == 1) entities.set_int32(id, 0x62, 3);
    return id;
}

void MovementWorld::gather_idle(int32_t e) {
    auto pit = paths.find(e);
    if (pit != paths.end() && !pit->second.empty()) return;
    animate(e);
    animated_this_frame = true;
    if (entities.int32(e, 8) != 3) return;
    bool site_mode = (entities.mode(e) == 0xf1);
    if (site_mode) {
        if (entities.type(e) != 0x53) { set_order_mode(e, 0); return; }
        if ((entities.int32(e, 0x5a) & 8) == 0) return;
    }
    int32_t f = entities.int32(e, 0xea);
    if (f < 0 || f > 7) { diagnostics.push_back({0x429b8b, e}); return; }
    Cell cur(entities.x(e), entities.y(e));
    int32_t tx = cur.x + kDirectionDeltas[f].first;
    int32_t ty = cur.y + kDirectionDeltas[f].second;
    if (tx < 0 || tx >= 128 || ty < 0 || ty >= 128) { diagnostics.push_back({0x429b8b, e}); return; }
    if (site_mode) {
        entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~8);
        update_coarse_resource_mask(tx, ty);
        keep_gathering(e, cur, 0xf1);
        return;
    }
    int32_t s = scenery(ty * 128 + tx);
    std::optional<int32_t> new_scenery;
    if (s < 9) {
        new_scenery = (entities.int32(e, 0x4a) == local_player) ? ((tx + ty) % 3 + 25) : (s + 1000);
    }
    emit_action_sound(e);
    int32_t amount = 0;
    if (s >= 0 && s < 3) amount = rand() % 101 + 100;
    else if (s >= 3 && s < 6) amount = rand() % 101 + 200;
    else amount = rand() % 501 + 750;
    auto clear_timer = [&]() { entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~8); };
    auto consume_20000 = [&]() {
        if ((entities.int32(e, 0x14e) & 0x20000) == 0) return false;
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x20000);
        return true;
    };
    if ((entities.int32(e, 0x5a) & 8) == 0) {
        if (status_index(e, 3) == 0) { gather_arrival(e, cur); return; }
        if (is_gather_cell(tx, ty, 0x0b)) return;
        remove_status(e, 3);
        clear_timer();
        if (consume_20000()) return;
        research_gather_cell(cur.x, cur.y, e, entities.mode(e));
        return;
    }
    clear_timer();
    int32_t free_slot = 0;
    for (int32_t slot : {0xba, 0xbe, 0xc2}) {
        if (entities.int32(e, slot) == 0) { free_slot = slot; break; }
    }
    if (free_slot != 0) {
        int32_t owner = entities.int32(e, 0x4a);
        entities.set_int32(e, 0xd2, 0);
        auto id = make_item(14, 0, 0, amount);
        entities.set_int32(e, free_slot, id.value_or(0));
        if (id) {
            entities.set_int32(*id, 0x56, entities.flags(*id) | 0x20);
            if (!new_scenery) { diagnostics.push_back({0x429b8b, e}); return; }
            scenery_changes[ty * 128 + tx] = *new_scenery;
        } else if (owner == local_player) {
            if (on_movement_notice) on_movement_notice(0x80000431, 0xa0);
        }
        if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    }
    update_coarse_resource_mask(tx, ty);
    if (entities.type(e) == 2) {
        int32_t cargo = entities.int32(e, 0xba);
        entities.set_int32(e, 0xba, 0);
        delete_entity(cargo);
    }
    if (entities.mode(e) == 0x0b && entities.int32(e, 0xba) != 0) {
        int32_t last = cargo_slot_count(e) - 1;
        bool full = (last < 0);
        if (!full) {
            full = true;
            for (int32_t i = 0; i <= last; ++i) {
                if (entities.int32(e, 0xba + 4 * i) == 0) { full = false; break; }
            }
        }
        if (!(can_resume_gathering(e) && !full)) {
            int32_t t = nearest_depot(cur.x, cur.y, entities.int32(e, 0x4a));
            remove_status(e, 3);
            if (t != 0) {
                clear_timer();
                route_to_depot(e, t);
                return;
            }
            set_order_mode(e, 0);
            entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
            return;
        }
    }
    keep_gathering(e, cur, 0x0b);
}

void MovementWorld::keep_gathering(int32_t e, Cell cur, int32_t mode) {
    if ((entities.int32(e, 0x14e) & 0x20000) != 0) {
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x20000);
        return;
    }
    if (find_adjacent_gather_cell(cur.x, cur.y, entities.int32(e, 0xea), e, mode)) {
        remove_status(e, 3);
        entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~8);
        int32_t time = fast_repair ? 1 : (tables.executable.int32(0x4c60d0) - tables.executable.int32(0x4c60cc));
        add_status(e, time, 3);
        return;
    }
    research_gather_cell(cur.x, cur.y, e, entities.mode(e));
}

// ===== Cargo =====

void MovementWorld::place_cargo(int32_t e, int32_t slot, Cell cell) {
    int32_t cargo = entities.int32(e, slot);
    entities.set_int32(e, slot, 0);
    entities.set_int16(cargo, 0x4e, cell.x);
    entities.set_int16(cargo, 0x50, cell.y);
    entities.set_int32(cargo, 0x56, entities.flags(cargo) & ~0x20);
    insert_occupant(cargo, cell.x, cell.y);
}

void MovementWorld::recalculate_carrier_stats(int32_t e) {
    entities.set_int32(e, 0x136, stat_speed(e));
    entities.set_int32(e, 0xf2, stat_armor(e));
    entities.set_int32(e, 0xf6, stat_f6(e));
    entities.set_int32(e, 0xfa, stat_fa(e));
    entities.set_int32(e, 0xfe, stat_fe(e));
}

MovementWorld::StatInputs MovementWorld::stat_inputs(int32_t e) const {
    int32_t type = entities.type(e);
    int32_t side = entities.int32(type, 0x4a);
    int32_t tech = 0;
    if (side >= 0 && side < PlayerTable::kCount) {
        tech = players.int32(side, 0x32e);
    } else if (side >= 13) {
        tech = tables.executable.int32(wrap_add(0x8ee40c, wrap_mul(0x6e2, side)));
    }
    StatInputs out;
    out.table = 184 * type;
    out.flags = entities.int32(e, 0x14e);
    out.equipment = entities.int16(e, 0x48);
    out.tech = tech;
    for (int32_t i = 0; i < 4; ++i) out.cargo[i] = entities.int32(e, 0xba + 4 * i);
    return out;
}

int32_t MovementWorld::stat_speed(int32_t e) const {
    auto in = stat_inputs(e);
    int32_t speed = tables.unit_routing(entities.type(e));
    if ((in.flags & 1) != 0) speed -= 1;
    else if ((in.flags & 2) != 0) speed += 1;
    if ((in.flags & 0x200000) != 0) speed += 1;
    else if ((in.flags & 0x4000000) != 0) speed -= 1;
    else if ((in.flags & 0x8000000) != 0) speed += 2;
    else if ((in.flags & 0x10000000) != 0) speed -= 1;
    if ((in.tech & 0x10000000) != 0) speed += 2;
    if ((in.equipment & 8) != 0) speed += 1;
    if ((in.equipment & 0x800) != 0) speed += 1;
    return std::min<int32_t>(7, speed);
}

int32_t MovementWorld::stat_armor(int32_t e) const {
    if (entities.category(e) == 3) return 0;
    auto in = stat_inputs(e);
    int32_t stat_f2 = tables.executable.int32(0x4bc514 + in.table);
    for (int32_t id : in.cargo) {
        if (entities.type(id) == 8) stat_f2 += ((entities.flags(id) & 0x2000000) != 0) ? 2 : 1;
    }
    if ((in.flags & 5) != 0) stat_f2 += 1;
    else if ((in.flags & 0x10000000) != 0) stat_f2 += 2;
    else if ((in.flags & 0x400000) != 0) stat_f2 += 1;
    if ((in.equipment & 0x400) != 0) stat_f2 += 5;
    return stat_f2;
}

int32_t MovementWorld::stat_f6(int32_t e) const {
    auto in = stat_inputs(e);
    int32_t v = 2;
    if (entities.category(e) == 1) {
        if ((in.equipment & 0x80) != 0) {
            v = 1;
        } else {
            v = tables.executable.int32(0x4bc510 + in.table);
            if ((in.flags & 4) != 0) v += 2;
            int32_t building = occupant(3, entities.x(e), entities.y(e));
            int32_t t = entities.type(building);
            if (building != 0 && (t == 4 || t == 14 || t == 25 || (t == 35 && entities.int32(building, 0xca) > 0))) {
                v += 4;
            }
        }
    } else if (entities.category(e) == 2) {
        v = 0;
        for (int32_t id : in.cargo) v = std::max(v, entities.int32(id, 0xf6));
    }
    return v;
}

int32_t MovementWorld::stat_fa(int32_t e) const {
    auto in = stat_inputs(e);
    int32_t v = tables.executable.int32(0x4bc4fc + in.table);
    if ((in.flags & 2) != 0) v -= 1;
    if ((in.flags & 0x200000) != 0) v -= 1;
    if ((in.tech & 0x10000000) != 0) v -= 2;
    return std::max<int32_t>(0, v);
}

int32_t MovementWorld::stat_fe(int32_t e) const {
    auto in = stat_inputs(e);
    int32_t v = tables.executable.int32(0x4bc4f8 + in.table);
    int32_t actives[4] = { in.flags & 2, in.tech & 0x20000000, in.equipment & 0x400, in.equipment & 0x800 };
    for (int32_t a : actives) {
        if (a != 0) v = static_cast<int32_t>(static_cast<double>(v) * (2.0 / 3.0));
    }
    return v;
}

int32_t MovementWorld::cargo_resource_value(int32_t e) const {
    int32_t table = 184 * entities.type(e);
    int32_t value = tables.executable.int32(0x4bc540 + table);
    if (!alternate_resource_rules && value == 0 && entities.category(e) == 1 &&
        (tables.executable.byte(0x4bc586 + table) & 2) != 0) {
        value = 1;
    }
    for (int32_t i = 0; i < 4; ++i) {
        int32_t id = entities.int32(e, 0xba + 4 * i);
        if (entities.type(id) == 10) value -= ((entities.flags(id) & 0x2000000) != 0) ? 2 : 1;
    }
    return (entities.int32(e, 0x14e) & 0x400000) == 0 ? std::max<int32_t>(0, value) : 0;
}

void MovementWorld::update_unload_counter(int32_t e) {
    int32_t side = entities.int32(e, 0x4a);
    if (side <= 0 || side >= PlayerTable::kCount) return;
    int32_t value = cargo_resource_value(e);
    if (value > 0) {
        players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), alternate_resource_rules ? value : 1));
    }
}

void MovementWorld::notify_cargo_unloaded(int32_t e) {
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    int32_t volume = (tables.executable.int32(0x4bbd50) == 0)
        ? -10000
        : 20 * (tables.executable.int32(0x4bbd58) - 64);
    if (on_movement_sound) on_movement_sound(0x800200f6, volume);
}

void MovementWorld::unload_overflow(int32_t e, Cell cur, int32_t pile, uint32_t total) {
    int32_t first = entities.int32(e, 0xba);
    entities.set_int32(pile, 0x62, 0xffff);
    entities.set_int32(first, 0x62, static_cast<int32_t>(total - 0xffffu));
    int32_t result = unload_cargo(e, cur);
    entities.set_int32(e, 0xba, 0);
    Cell goal = cur.step(result);
    entities.set_int16(e, 0xe2, goal.x);
    entities.set_int16(e, 0xe4, goal.y);
    PathQueue queue = pending_requests;
    int32_t routed = route_or_queue(e, cur, goal, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (routed != 0) path_set(e);
}

int32_t MovementWorld::cargo_slot_count(int32_t e) const {
    return tables.executable.int32(0x4bc53c + 184 * entities.type(e)) + ((entities.int32(e, 0x14e) & 4) == 0 ? 0 : 1);
}

int32_t MovementWorld::unload_cargo(int32_t e, Cell cur) {
    int32_t capacity = cargo_slot_count(e);
    int32_t facing = entities.int32(e, 0xea);
    int32_t result = 1;
    for (int32_t i = 0; i < std::max<int32_t>(0, capacity); ++i) {
        int32_t slot = 0xba + 4 * i;
        int32_t item = entities.int32(e, slot);
        if (item == 0) continue;
        for (int32_t turn = 0; turn < 8; ++turn) {
            Cell cell = cur.step((facing + turn) & 7);
            if (!cell.in_bounds()) continue;
            if (!passable(-1, cell.x, cell.y) || occupants[static_cast<size_t>(cell.index())] != 0) {
                result = 0;
                continue;
            }
            place_cargo(e, slot, cell);
            if (entities.type(item) == 10) update_unload_counter(e);
            notify_cargo_unloaded(e);
            result = 1;
            break;
        }
    }
    if (result == 0 && entities.int32(e, 0xba) != 0) {
        place_cargo(e, 0xba, cur);
        notify_cargo_unloaded(e);
        result = 1;
    }
    recalculate_carrier_stats(e);
    return result;
}

void MovementWorld::arrive_for_deposit(int32_t e, Cell cur) {
    if (target_near(entities.int32(e, 0xb6), cur)) {
        deposit_cargo(e, cur);
        return;
    }
    Cell goal(entities.int16(e, 0xe2), entities.int16(e, 0xe4));
    if (goal.x != 255 && goal.y != 255) {
        route_after_deposit(e, goal);
    } else {
        if (entities.int32(e, 0x4a) == local_player && on_movement_notice) on_movement_notice(0x800003c4, 160);
        stop_unit(e);
        set_order_mode(e, 0);
        entities.set_int32(e, 0xb6, 0);
    }
}

void MovementWorld::route_after_deposit(int32_t e, Cell goal) {
    PathQueue queue = pending_requests;
    int32_t result = route_or_queue(e, Cell(entities.x(e), entities.y(e)), goal, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (result != 0) path_set(e);
}

bool MovementWorld::can_resume_gathering(int32_t e) const {
    int32_t skill_a = entities.int32(e, 0x10a);
    int32_t skill_b = entities.int32(e, 0x10e);
    int32_t tools = 0, enhanced = 0;
    for (int32_t offset = 0xba; offset <= 0xc6; offset += 4) {
        int32_t id = entities.int32(e, offset);
        if (entities.type(id) == 13) {
            tools += 1;
            if ((entities.flags(id) & 0x2000000) != 0) enhanced += 1;
        }
    }
    return (skill_a != -1 && wrap_add(skill_a, enhanced) >= 0) ||
           (skill_b != -1 && wrap_add(skill_b, entities.category(e) == 1 ? tools : 0) >= 0) ||
           entities.type(e) == 0x53;
}

void MovementWorld::deposit_cargo(int32_t e, Cell cur) {
    int32_t side = entities.int32(e, 0x4a);
    if (side == local_player) selection.refresh_flags |= 1;
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    for (int32_t index = 0; index < std::max<int32_t>(0, cargo_slot_count(e)); ++index) {
        int32_t slot = 0xba + 4 * index;
        int32_t item = entities.int32(e, slot);
        if (item == 0) continue;
        int32_t balance = 0, capacity = 0, default_amount = 0;
        switch (entities.type(item)) {
        case 0: case 15: balance = 0x31e; capacity = 0x31a; default_amount = 1; break;
        case 9: balance = 0x30a; capacity = 0x306; default_amount = 1; break;
        case 14: balance = 0x2f2; capacity = 0x2fa; default_amount = 500; break;
        default:
            set_order_mode(e, 0);
            entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
            continue;
        }
        std::optional<int32_t> credit;
        if (side != 0 && (entities.type(item) != 9 || alternate_resource_rules)) {
            int32_t quantity = entities.int32(item, 0x62);
            int32_t sum = wrap_add(players.int32(side, balance), (quantity == 0) ? default_amount : quantity);
            if (sum > players.int32(side, capacity) && (players.int32(side, 0x32e) & 2) == 0) {
                unload_cargo(e, Cell(entities.x(e), entities.y(e)));
            } else {
                credit = sum;
            }
        }
        int32_t remaining = entities.int32(e, slot);
        if (remaining != 0) {
            bool ok = remove_cargo(remaining, [&](MovementWorld& w) {
                if (credit) w.players.set_int32(side, balance, *credit);
            });
            if (!ok) return;
            entities.set_int32(e, slot, 0);
        }
    }
    entities.set_int32(e, 0xb6, 0);
    Cell saved(entities.int16(e, 0xde), entities.int16(e, 0xe0));
    bool has_destination = (saved.x < width && saved.y < height);
    if (entities.int32(e, 0x17e) != 17 && can_resume_gathering(e)) {
        set_order_mode(e, has_destination ? 11 : 0);
    } else {
        set_order_mode(e, 0);
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    }
    if (has_destination) {
        entities.set_int16(e, 0xe2, saved.x);
        entities.set_int16(e, 0xe4, saved.y);
        entities.set_int32(e, 0xea, Direction::choose(cur.x, cur.y, saved.x, saved.y));
        route_after_deposit(e, saved);
    }
}

// ===== Inventory =====

void MovementWorld::click_inventory_item(int32_t item, int32_t carrier, int32_t slot_in) {
    uint32_t slot = static_cast<uint32_t>(slot_in);
    if (slot <= 2u) {
        post(carrier, 0x45 + static_cast<int32_t>(slot), 0, 0, !network_orders.has_value());
    }
    int32_t type = entities.type(item);
    switch (type) {
    case 1:
        hud_order_mode = 0x49;
        post(carrier, 0x49, 0, 0, !network_orders.has_value());
        break;
    case 3:
        hud_order_mode = 0x4a;
        post(carrier, 0x4a, 0, 0, !network_orders.has_value());
        break;
    case 2: case 4: case 5: case 6: case 7:
        possession_marker = (possession_marker & ~0xffff) | (type == 7 ? 14 : 13);
        hud_order_mode = (tables.executable.int32(0x4bc548 + 184 * entities.type(carrier)) == 3) ? 3 : 4;
        break;
    case 12:
        hud_order_mode = 0xde;
        possession_marker = (possession_marker & ~0xffff) | 6;
        break;
    default:
        post(carrier, 0x42, local_player, 0, !network_orders.has_value());
        break;
    }
}

bool MovementWorld::click_inline_inventory(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    int32_t carrier = selection.head;
    if (entities.int32(carrier, 0x4a) != local_player || y < 254 || y > 274) return false;
    for (int32_t slot = 0; slot < 3; ++slot) {
        if (x >= 508 + 45 * slot && x <= 528 + 45 * slot) {
            click_inventory_item(entities.int32(carrier, 0xba + 4 * slot), carrier, slot);
            return true;
        }
    }
    return false;
}

std::optional<std::pair<int32_t, int32_t>> MovementWorld::marked_inventory_item(int32_t carrier) const {
    for (int32_t slot = 0; slot < std::max<int32_t>(0, cargo_slot_count(carrier)); ++slot) {
        int32_t item = entities.int32(carrier, 0xba + 4 * slot);
        if ((entities.flags(item) & 0x20000000) != 0) return std::make_pair(item, slot);
    }
    return std::nullopt;
}

void MovementWorld::use_equipment_item(int32_t carrier) {
    uint32_t low = static_cast<uint32_t>(entities.int16(carrier, 0x48) & 0xff);
    if (std::popcount(low) >= 2) return;
    auto selected = marked_inventory_item(carrier);
    if (!selected) return;
    entities.set_int32(carrier, 0x10, 9);
    entities.set_int16(carrier, 0x48, 0x400);
    remove_status(carrier + 0x800, 0x11);
    set_flag(carrier, 0x5a, 0x20000, false);
    add_status(carrier, 250, 0x11);
    entities.set_int32(carrier, 0xfa, stat_fa(carrier));
    entities.set_int32(carrier, 0xf2, stat_armor(carrier));
    emit_spatial_sound(carrier, false, 0x800203d8);
    entities.set_int16(carrier, 0x1ec, 0);
    delete_held_item(selected->first, carrier, selected->second);
}

void MovementWorld::use_healing_item(int32_t carrier) {
    auto selected = marked_inventory_item(carrier);
    if (!selected) return;
    int32_t maximum = entity_value(carrier);
    int32_t hp = entities.int32(carrier, 0xca);
    if (hp == maximum) return;
    if ((entities.flags(selected->first) & 0x2000000) != 0) {
        entities.set_int32(carrier, 0xca, maximum);
    } else {
        int32_t trial = wrap_add(hp, roll_range(10, 40));
        if (trial >= maximum) {
            entities.set_int32(carrier, 0xca, maximum);
        } else {
            int32_t healed = wrap_add(entities.int32(carrier, 0xca), roll_range(10, 40));
            entities.set_int32(carrier, 0xca, healed);
        }
    }
    int32_t charges = entities.int32(selected->first, 0x62);
    if (charges < 0 || charges > 3) charges = 3;
    charges -= 1;
    entities.set_int32(selected->first, 0x62, charges);
    if (charges == 0) delete_held_item(selected->first, carrier, selected->second);
    selection.refresh_flags = 4;
    for (int32_t slot = 0; slot < std::max<int32_t>(0, cargo_slot_count(carrier)); ++slot) {
        set_flag(entities.int32(carrier, 0xba + 4 * slot), 0x56, 0x20000000, false);
    }
}

void MovementWorld::use_teleport_item(int32_t carrier, Cell target_in) {
    auto selected = marked_inventory_item(carrier);
    if (!selected || tables.unit_class(entities.type(carrier)) > 1) return;
    Cell target(static_cast<int16_t>(target_in.x), static_cast<int16_t>(target_in.y));
    bool special = (entities.flags(selected->first) & 0x2000000) != 0;
    if (spell_range(carrier, target, special ? 8 : 6) == 0) return;
    int32_t head = occupants[static_cast<size_t>(target.y * width + target.x)] & 0xffff;
    if (!(entities.category(head) == 2 || search_passable(carrier, target))) return;
    int32_t hp = entities.int32(carrier, 0xca);
    if (!special) hp /= 2;
    entities.set_int32(carrier, 0xca, std::max<int32_t>(1, hp));
    entities.set_int16(carrier, 0xe2, target.x);
    entities.set_int16(carrier, 0xe4, target.y);
    set_order_mode(carrier, 0);
    set_flag(carrier, 0x14e, 0x80, false);
    jump_landing(carrier);
    delete_held_item(selected->first, carrier, selected->second);
}

// ===== ArmedItems =====

void MovementWorld::drop_armed_item(int32_t u, Cell cell) {
    int32_t last = cargo_slot_count(u) - 1;
    if (last < 0) return;
    int32_t item = 0, found_slot = -1;
    for (int32_t slot = 0; slot <= last; ++slot) {
        int32_t c = entities.int32(u, 0xba + 4 * slot);
        if ((entities.flags(c) & 0x20000000) != 0) { item = c; found_slot = slot; break; }
    }
    if (found_slot < 0) return;
    remove_status(u, 2);
    int32_t t = reload_time(u, 2) + 0x32;
    set_flag(item, 0x56, 0x40000000, true);
    set_flag(item, 0x5a, 4, true);
    add_status(item, t, 2);
    entities.set_int32(item, 0x62, t);
    entities.set_int32(u, 0xba + 4 * found_slot, 0);
    entities.set_int16(item, 0x4e, cell.x);
    entities.set_int16(item, 0x50, cell.y);
    entities.set_int32(item, 0x132, u);
    set_flag(item, 0x56, 0x20, false);
    insert_occupant(item, cell.x, cell.y);
}

void MovementWorld::use_special_item(int32_t e, Cell cell) {
    int32_t kind = -1, item = 0, slot = -1;
    if (entities.category(e) == 6) {
        kind = 4; item = e; slot = -2;
    } else {
        int32_t last = cargo_slot_count(e) - 1;
        if (last >= 0) {
            for (int32_t s = 0; s <= last; ++s) {
                int32_t c = entities.int32(e, 0xba + 4 * s);
                if ((entities.flags(c) & 0x20000000) != 0) {
                    kind = entities.type(c); item = c; slot = s; break;
                }
            }
        }
    }
    if (kind == -1) return;
    dispatch_item_effect(e, cell, item, slot, kind);
}

void MovementWorld::detonate_item(int32_t e, Cell cell) {
    int32_t kind = entities.type(e);
    if (kind == 0) return;
    dispatch_item_effect(e, cell, e, -1, kind);
}

void MovementWorld::dispatch_item_effect(int32_t a1, Cell cell, int32_t a3, int32_t a4, int32_t kind) {
    switch (kind) {
    case 2: case 4: case 5: item_blast(a1, cell, a3, a4, kind); break;
    case 6: item_freeze(a1, cell, a3, a4); break;
    case 7: item_ring_blast(a1, cell, a3, a4); break;
    default: break;
    }
}

void MovementWorld::item_center_effect(int32_t a1, int32_t x, int32_t y) {
    int32_t n = spawn_entity(0x1b, 8, a1).value_or(0);
    entities.set_int16(n, 0x4e, x);
    entities.set_int16(n, 0x50, y);
    entities.set_int32(n, 0x52, static_cast<int32_t>(0x80010353u));
    entities.set_int32(n, 8, 0);
    if (terrain_class(x, y) == 1) {
        int32_t t = scenery(y * width + x);
        if (t == 0x172) scenery_changes[y * width + x] = roll_range(0x3f, 0x43);
        else if (t >= 0x3f && t <= 0x44) scenery_changes[y * width + x] = roll_range(0x3c, 0x3e);
    }
}

void MovementWorld::item_stun_or_retaliate(int32_t o, int32_t a1, int32_t a3, int32_t a4) {
    if (entities.type(o) == 1) {
        remove_status(o, 6);
        set_flag(o, 0x14e, 0x400, true);
        set_flag(o, 0x5a, 4, true);
        add_status(o, 0x50, 6);
        entities.set_int32(o, 0xb6, a1);
        set_order_mode(o, 0);
    } else if (a4 > -1) {
        retaliate(o, a1, 0);
    } else {
        int32_t c = entities.int32(a3, 0x132);
        if ((entities.flags(c) & 0x800) != 0 || entities.int32(c, 0x126) <= 3) {
            retaliate(o, c, 0);
        }
    }
}

void MovementWorld::item_blast(int32_t a1, Cell cell, int32_t a3, int32_t a4, int32_t kind) {
    int32_t x = cell.x, y = cell.y;
    for (int32_t Y = y - 1; Y <= y + 1; ++Y) {
        if (Y < 0 || Y >= height) continue;
        for (int32_t X = x - 1; X <= x + 1; ++X) {
            if (X < 0 || X >= width) continue;
            int32_t o = occupants[static_cast<size_t>(Y * width + X)] & 0xffff;
            if (X == x && Y == y) item_center_effect(a1, X, Y);
            while (entities.category(o) != 0) {
                if (kind == 2 && entities.category(o) == 7) break;
                int32_t m = entities.mode(o);
                if (m != 6 && m != 7) {
                    bool ok = (kind != 2) || (tables.executable.int32(0x4bc540 + 184 * entities.type(a1)) > 0);
                    if (ok) {
                        mark_fighting(o);
                        int32_t div = (X == x && Y == y) ? 1 : 2;
                        int32_t d = 0;
                        if (kind == 2) d = roll_range(0xf, 0x4b) / div;
                        else if (kind == 4) d = roll_range(0xa, 0x64);
                        else d = roll_range(0x19, 0x32) / div;
                        if ((entities.flags(a3) & 0x2000000) != 0) d += d;
                        bool armor_and_hit = (kind != 2);
                        if (!damage(a1, o, d, armor_and_hit, armor_and_hit)) {
                            item_stun_or_retaliate(o, a1, a3, a4);
                        }
                    }
                }
                o = entities.next_occupant(o, X, Y) & 0xffff;
            }
        }
    }
    if (kind == 4 && entities.category(a3) == 6) delete_entity(a3);
    else delete_held_item(a3, a1, a4);
}

void MovementWorld::item_freeze(int32_t a1, Cell cell, int32_t a3, int32_t a4) {
    int32_t x = cell.x, y = cell.y;
    for (int32_t Y = y - 1; Y <= y + 1; ++Y) {
        if (Y < 0 || Y >= height) continue;
        for (int32_t X = x - 1; X <= x + 1; ++X) {
            if (X < 0 || X >= width) continue;
            int32_t o = occupants[static_cast<size_t>(Y * width + X)] & 0xffff;
            if (X == x && Y == y) item_center_effect(a1, X, Y);
            while (entities.category(o) != 0) {
                int32_t m = entities.mode(o);
                if (m != 6 && m != 7) {
                    mark_fighting(o);
                    int32_t d = roll_range(5, 0xa);
                    if ((entities.flags(a3) & 0x2000000) != 0) d += d;
                    if (!damage(a1, o, d, true, true) && entities.category(o) == 1) {
                        if (tables.unit_class(entities.type(o)) > 1) return;
                        int32_t t = static_cast<int32_t>(static_cast<double>(reload_time(o, 2)) * 3.0);
                        if ((entities.flags(a3) & 0x2000000) != 0) t += t;
                        entities.set_int32(o, 0x62, t);
                        set_flag(o, 0x5a, 4, true);
                        set_flag(o, 0x14e, 0x40000, true);
                        add_status(o, t, 2);
                        deselect(o);
                        if (a4 > -1) {
                            retaliate(o, a1, 0);
                        } else {
                            int32_t c = entities.int32(a3, 0x132);
                            if ((entities.flags(c) & 0x800) != 0 || entities.int32(c, 0x126) <= 3) {
                                retaliate(o, c, 0);
                            }
                        }
                    }
                    deselect(o);
                }
                o = entities.next_occupant(o, X, Y) & 0xffff;
            }
        }
    }
    delete_held_item(a3, a1, a4);
}

void MovementWorld::item_ring_blast(int32_t a1, Cell cell, int32_t a3, int32_t a4) {
    int32_t x = cell.x, y = cell.y;
    for (int32_t Y = y - 2; Y <= y + 2; ++Y) {
        if (Y < 0 || Y >= height) continue;
        for (int32_t X = x - 2; X <= x + 2; ++X) {
            if (X < 0 || X >= width) continue;
            int32_t o = occupants[static_cast<size_t>(Y * width + X)] & 0xffff;
            int32_t adx = std::abs(X - x);
            if (burnable_scenery(X, Y)) scenery_changes[Y * width + X] = 0x172;
            if (X == x && Y == y) item_center_effect(a1, X, Y);
            while (entities.category(o) != 0) {
                int32_t m = entities.mode(o);
                if (m != 6 && m != 7) {
                    bool killed = false;
                    bool dmg = true;
                    if (adx == 2 || std::abs(Y - y) == 2) {
                        (void)rand();
                        dmg = false;
                    }
                    if (dmg && entities.category(o) == 1 && (tables.executable.byte(0x4bc586 + 184 * entities.type(o)) & 8) != 0) {
                        mark_fighting(o);
                        int32_t d = roll_range(2, 0xa);
                        if ((entities.flags(a3) & 0x2000000) != 0) d += d;
                        killed = damage(a1, o, d, false, true);
                    }
                    if (!killed) item_stun_or_retaliate(o, a1, a3, a4);
                }
                o = entities.next_occupant(o, X, Y) & 0xffff;
            }
        }
    }
    delete_held_item(a3, a1, a4);
}

} // namespace ww2
