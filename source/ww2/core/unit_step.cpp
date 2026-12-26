#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <unordered_set>

namespace ww2 {

int32_t MovementWorld::step_frames(int32_t speed) const {
    return (speed >= 0 && speed < 24) ? tables.exe->i32(0x4b7b40u + 4u * static_cast<uint32_t>(speed)) : 0;
}

int32_t MovementWorld::change_phase(int32_t speed) const {
    return (speed >= 0 && speed < 24) ? tables.exe->i32(0x4b7ae0u + 4u * static_cast<uint32_t>(speed)) : 0;
}

void MovementWorld::add_status(int32_t e, int32_t time, int32_t kind) {
    int32_t j = status_index(e, kind);
    if (j != 0) {
        status_entries[static_cast<size_t>(j - 1)].timer = time;
        status_entries[static_cast<size_t>(j - 1)].copy = time;
        return;
    }
    if (status_entries.size() >= 0xf9) {
        diagnostics.emplace_back(0x448680, e);
        return;
    }
    status_entries.emplace_back(e, kind, time);
}

void MovementWorld::remove_status(int32_t e, int32_t kind) {
    size_t i = 0;
    while (i < status_entries.size()) {
        const auto& entry = status_entries[i];
        if (entry.entity == e && (entry.kind == kind || kind == 0xff)) {
            if (entry.kind == 0 || entry.kind == 2) {
                entities.set_i32(entry.entity, 0x5a, entities.i32(entry.entity, 0x5a) & ~(1 << entry.kind));
            }
            status_entries.erase(status_entries.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

void MovementWorld::status_tick() {
    local_working_flag = 0;
    size_t i = 0;
    while (i < status_entries.size()) {
        int32_t u0 = (status_entries[i].entity % 0x800) & 0xffff;
        int32_t k0 = status_entries[i].kind;
        if (local_working_flag == 0 && status_entries[i].timer != 0 && entities.category(u0) == 1
            && entities.i32(u0, 0x4a) == local_player && k0 >= 10 && k0 <= 12) {
            if (k0 != 12 || entities.i32(occupant(3, entities.x(u0), entities.y(u0)), 0xca) == 0) {
                local_working_flag = 1;
            }
        }
        --status_entries[i].timer;
        if (status_entries[i].timer != 0) { ++i; continue; }
        int32_t kind = status_entries[i].kind;
        int32_t u = (status_entries[i].entity % 0x800) & 0xffff;
        if (kind >= 0x1c) {
            post(u, kind + 0x76, 0, 0, !network_orders.has_value());
        } else if (kind >= 0x12) {
            clear_timed_effects(u, false);
        } else {
            if (kind == 2) entities.set_i32(u, 0x14e, entities.i32(u, 0x14e) & ~0x40000);
            entities.set_i32(u, 0x5a, entities.i32(u, 0x5a) ^ (1 << kind));
        }
        status_entries.erase(status_entries.begin() + static_cast<ptrdiff_t>(i));
    }
}

int32_t MovementWorld::link_slot(int32_t q, int32_t x, int32_t y) const {
    if (entities.category(q) == 0) return 0;
    int32_t dx = x - entities.x(q), dy = y - entities.y(q);
    if (dx < 0 || dx > 1 || dy < 0 || dy > 1) return 0;
    return dx + 2 * dy;
}

void MovementWorld::remove_occupant(int32_t e, int32_t x, int32_t y) {
    int32_t c = y * 128 + x;
    if (c < 0 || c >= 16384) { refresh_cell(x, y); return; }
    int32_t b = occupants[static_cast<size_t>(c)];
    if (e == b) {
        occupants[static_cast<size_t>(c)] = entities.next_occupant(e, x, y) & 0xffff;
    } else {
        bool found = false;
        while (b != 0) {
            if (entities.next_occupant(b, x, y) == e) { found = true; break; }
            b = entities.next_occupant(b, x, y);
        }
        if (!found) { refresh_cell(x, y); return; }
    }
    entities.set_i32(b, 0x1eeu + 4u * static_cast<size_t>(link_slot(b, x, y)), entities.next_occupant(e, x, y));
    entities.set_i32(e, 0x1eeu + 4u * static_cast<size_t>(link_slot(e, x, y)), 0);
    refresh_cell(x, y);
}

void MovementWorld::insert_occupant(int32_t e, int32_t x, int32_t y) {
    int32_t c = y * 128 + x;
    if (c < 0 || c >= 16384) return;
    if (entities.category(e) == 3) { insert_building(e, x, y); return; }
    int32_t h = occupants[static_cast<size_t>(c)];
    if (h != e) entities.set_i32(e, 0x1eeu + 4u * static_cast<size_t>(link_slot(e, x, y)), h);
    occupants[static_cast<size_t>(c)] = e & 0xffff;
    refresh_cell(x, y);
}

void MovementWorld::move_unit(int32_t e, Cell from, Cell to) {
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> kBlk = {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}};
    size_t n = (tables.unit_class(entities.type(e)) == 1) ? 1 : 4;
    for (size_t i = 0; i < n; ++i) remove_occupant(e, from.x + kBlk[i].first, from.y + kBlk[i].second);
    entities.set_i16(e, 0x4e, static_cast<int16_t>(to.x));
    entities.set_i16(e, 0x50, static_cast<int16_t>(to.y));
    for (size_t i = 0; i < n; ++i) insert_occupant(e, to.x + kBlk[i].first, to.y + kBlk[i].second);
}

void MovementWorld::set_order_mode(int32_t e, int32_t m) {
    int32_t owner = entities.i32(e, 0x4a);
    if (owner != 0 && entities.type(e) == 0x53 && entities.mode(e) == 0xf1) {
        if (owner > 0 && owner < 13) players.add_i32(owner, 0x316, -7);
        else diagnostics.emplace_back(0x426400, e);
    }
    int32_t f = entities.flags(e);
    entities.set_i32(e, 0x56, (m == 2 || m == 4) ? (f | 0x4000) : (f & ~0x4000));
    entities.set_i32(e, 0x13a, m);
}

void MovementWorld::stop_unit(int32_t e) {
    entities.set_i32(e, 0x56, entities.flags(e) & ~2 & ~0x80000);
    int32_t prev = entities.i32(e, 0x8a), next = entities.i32(e, 0x8e);
    if (prev != 0) entities.set_i32(prev, 0x8e, next);
    if (next != 0) entities.set_i32(next, 0x8a, prev);
    entities.set_i32(e, 0x8a, 0);
    entities.set_i32(e, 0x8e, 0);
    if (entities.mode(e) == 0x82) {
        entities.set_i32(e, 0x56, entities.flags(e) & ~8);
        set_order_mode(e, 0);
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
    }
    if (entities.mode(e) != 6 && entities.mode(e) != 7) entities.set_i32(e, 8, 0);
    int32_t x = entities.x(e), y = entities.y(e);
    refresh_cell(x, y);
    if (tables.unit_class(entities.type(e)) == 2) {
        refresh_cell(x + 1, y);
        refresh_cell(x, y + 1);
        refresh_cell(x + 1, y + 1);
    }
}

void MovementWorld::reserve_cell(int32_t x, int32_t y) {
    int32_t i = y * 128 + x;
    auto clear = [&](int32_t b, int32_t c) {
        if (c >= 0 && c < 16384) bitmaps[static_cast<size_t>(b)][static_cast<size_t>(c / 8)] &= static_cast<uint8_t>(~(0x80u >> (c & 7)));
    };
    for (int32_t b : {0, 7, 5, 3, 6, 4}) clear(b, i);
    for (int32_t b : {3, 6, 4}) {
        if (x != 0 && y != 0) clear(b, i - 129);
        if (x != 0) clear(b, i - 1);
        if (y != 0) clear(b, i - 128);
    }
}

std::pair<std::vector<int32_t>, std::vector<int32_t>> MovementWorld::group_members(int32_t e) const {
    std::vector<int32_t> before, after;
    for (int32_t q = entities.i32(e, 0x8a); q != 0 && before.size() < 1024; q = entities.i32(q, 0x8a)) before.push_back(q);
    for (int32_t q = entities.i32(e, 0x8e); q != 0 && after.size() < 1024; q = entities.i32(q, 0x8e)) after.push_back(q);
    return {before, after};
}

void MovementWorld::pop_head(int32_t e) {
    auto it = paths.find(e);
    if (it == paths.end() || it->second.empty()) return;
    Cell tail = it->second.back();
    Cell head = it->second.front();
    it->second.erase(it->second.begin());
    if (!(head == tail)) return;
    int32_t tx = entities.i16(e, 0xe2), ty = entities.i16(e, 0xe4);
    if (entities.mode(e) != 0xad && tx != 0xff && ty != 0xff && !(tx == tail.x && ty == tail.y)) {
        auto [before, after] = group_members(e);
        for (int32_t q : before) if (auto qit = paths.find(q); qit != paths.end() && !qit->second.empty()) reserve_cell(qit->second.back().x, qit->second.back().y);
        for (int32_t q : after) if (auto qit = paths.find(q); qit != paths.end() && !qit->second.empty()) reserve_cell(qit->second.back().x, qit->second.back().y);
        PathQueue queue = pending_requests;
        (void)route_or_queue(e, tail, Cell(tx, ty), PathHandler::Append, queue);
        pending_requests = std::move(queue);
        if (auto eit = paths.find(e); eit != paths.end() && !eit->second.empty()) refresh_cell(eit->second.back().x, eit->second.back().y);
        for (int32_t q : before) if (auto qit = paths.find(q); qit != paths.end() && !qit->second.empty()) refresh_cell(qit->second.back().x, qit->second.back().y);
        for (int32_t q : after) if (auto qit = paths.find(q); qit != paths.end() && !qit->second.empty()) refresh_cell(qit->second.back().x, qit->second.back().y);
    } else {
        entities.set_i16(e, 0xe2, 0xff);
        entities.set_i16(e, 0xe4, 0xff);
    }
}

bool MovementWorld::contains_target(int32_t target, Cell cell) const {
    if (!cell.in_bounds()) return false;
    int32_t id = occupants[static_cast<size_t>(cell.index())];
    while (entities.category(id) != 0) {
        if (id == target || target == -1) {
            int32_t dx = cell.x - entities.x(id), dy = cell.y - entities.y(id);
            int32_t w = 0, h = 0;
            switch (entities.category(id)) {
                case 1: case 2: if (tables.unit_class(entities.type(id)) == 2) { w = 2; h = 2; } else { w = 1; h = 1; } break;
                case 3: { auto sz = tables.building_size(entities.type(id)); w = sz.width; h = sz.height; break; }
                case 4: case 5: w = 2; h = 2; break;
                case 6: case 7: w = 1; h = 1; break;
                default: break;
            }
            if (dx >= 0 && dx < w && dy >= 0 && dy < h) return true;
            if (target != -1) return false;
        }
        id = entities.next_occupant(id, cell.x, cell.y);
    }
    return false;
}

bool MovementWorld::target_near(int32_t target, Cell cur) const {
    for (int32_t y = cur.y - 1; y <= cur.y + 1; ++y) {
        for (int32_t x = cur.x - 1; x <= cur.x + 1; ++x) {
            if (contains_target(target, Cell(x, y))) return true;
        }
    }
    return false;
}

bool MovementWorld::cast_window(int32_t e, Cell cur, Cell a) {
    int32_t d = Direction::choose(cur, a);
    static constexpr std::array<std::array<int32_t, 4>, 8> kWin = {{
        {0, 1, 0, 2}, {-1, 0, 0, 2}, {-1, 0, 0, 1}, {-1, 0, -1, 0},
        {0, 1, -1, 0}, {0, 2, -1, 0}, {0, 2, 0, 1}, {0, 2, 0, 2},
    }};
    const auto& w = kWin[static_cast<size_t>(d & 7)];
    int32_t dx = cur.x - a.x, dy = cur.y - a.y;
    if (dx < w[0] || dx > w[1] || dy < w[2] || dy > w[3]) return false;
    entities.set_i32(e, 0xea, d);
    return true;
}

bool MovementWorld::reached(Cell cur, int32_t e) {
    auto it = paths.find(e);
    if (it == paths.end() || it->second.empty()) return false;
    Cell head = it->second.front(), tail = it->second.back();
    int32_t mode = entities.mode(e);
    bool res = (head == cur);
    bool skips = (mode == 0 || mode == 0x81 || (mode >= 0x1e && mode <= 0x21)
        || (mode >= 0x50 && mode <= 0x62) || (mode >= 0xb0 && mode <= 0xd7) || (mode >= 0xe6 && mode <= 0xef));
    if (!skips && tail.in_bounds() && occupants[static_cast<size_t>(tail.index())] != 0) {
        int32_t target = entities.i32(e, 0xb6);
        if (target != 0) return target_near(target, cur) || res;
        int32_t extra = (tables.unit_class(entities.type(e)) == 2) ? 1 : 0;
        if (cur.y >= tail.y - extra && cur.y <= tail.y + 1 && cur.x >= tail.x - extra && cur.x <= tail.x + 1) return true;
        return (mode == 0x0c || mode == 0x22) ? false : res;
    }
    if (mode == 0x0b || mode == 0xf1) {
        int32_t ty = entities.i16(e, 0xe4), tx = entities.i16(e, 0xe2);
        if (ty - 1 > cur.y || ty + 1 < cur.y || tx - 1 > cur.x || tx + 1 < cur.x) return res;
        entities.set_i32(e, 0xea, Direction::choose(cur, tail));
        return true;
    }
    if (mode == 0x0e || (mode >= 0x52 && mode <= 0x59) || mode == 0x5b || mode == 0x5c || mode == 0x61 || mode == 0x62 || mode == 0xee) {
        if (std::abs(tail.y - cur.y) > 1 || std::abs(tail.x - cur.x) > 1) return res;
        entities.set_i32(e, 0xea, Direction::choose(cur, tail));
        return true;
    }
    if (mode == 0x50 || mode == 0x51) {
        int32_t t = entities.i32(e, 0x62);
        return cast_window(e, cur, Cell(t % 128, t / 128)) || res;
    }
    if (mode == 0x5a || (mode >= 0x5d && mode <= 0x5f)) return cast_window(e, cur, tail) || res;
    return tail == cur || res;
}

void MovementWorld::phase_advance(int32_t e) {
    if (status_index(e, 0) != 0) return;
    int32_t p = step_frames(entities.i8(e, 0x17c));
    if (p == 0) { diagnostics.emplace_back(0x428630, e); return; }
    entities.set_i32(e, 0xc, (entities.i32(e, 0xc) + 1) % p);
}

void MovementWorld::flight_animation(int32_t e, int32_t m) {
    bool large = tables.unit_class(entities.type(e)) == 2;
    auto refresh_cells = [&]() {
        int32_t x = entities.x(e), y = entities.y(e);
        refresh_cell(x, y);
        if (large) { refresh_cell(x, y + 1); refresh_cell(x + 1, y + 1); refresh_cell(x + 1, y); }
    };
    auto end_with_mode = [&]() {
        entities.set_i32(e, 8, 0);
        if ((entities.flags(e) & 0x80) != 0) {
            if (m == 0xac) { set_order_mode(e, 1); entities.set_i32(e, 0x56, entities.flags(e) & ~0x80); }
            else { entities.set_i32(e, 0x56, entities.flags(e) & ~0x80); set_order_mode(e, 1); }
        } else {
            set_order_mode(e, 0);
        }
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
    };
    switch (m) {
        case 0xab:
            if (entities.i32(e, 0x4a) == 0) diagnostics.emplace_back(0x448680, e);
            entities.set_i32(e, 8, entities.i32(e, 8) + 1);
            if (entities.i32(e, 8) == 5) {
                entities.set_i32(e, 0x56, entities.flags(e) | 0x200000);
                refresh_cells();
                if (entities.type(e) == 0x1d) {
                    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x20000);
                    add_status(e, 0xfa, 0x11);
                }
                set_order_mode(e, (entities.flags(e) & 0x80) != 0 ? 1 : 0);
                path_set(e);
            }
            break;
        case 0xac:
            entities.set_i32(e, 8, entities.i32(e, 8) - 1);
            if (entities.i32(e, 8) == 0) {
                entities.set_i32(e, 0x56, entities.flags(e) & ~0x200000);
                refresh_cells();
                end_with_mode();
            }
            break;
        case 0xae:
            entities.set_i32(e, 8, entities.i32(e, 8) + 1);
            if (entities.i32(e, 8) == 5) set_order_mode(e, 0xad);
            break;
        default:
            entities.set_i32(e, 8, entities.i32(e, 8) - 1);
            if (entities.i32(e, 8) == 0) end_with_mode();
            break;
    }
    entities.set_i32(e, 8, entities.i32(e, 8) % 5);
}

void MovementWorld::animate(int32_t e) {
    if (animated_this_frame) return;
    int32_t m = entities.mode(e), type = entities.type(e), fl = entities.flags(e);
    int32_t next = wrap_add(entities.i32(e, 8), 1);
    if (m == 6) { entities.set_i32(e, 8, next); return; }
    bool flying = (fl & 0x200000) != 0;
    if (status_index(e, 0) != 0 && !flying) return;
    int32_t period = 2;
    if (entities.i32(e, 0x4a) == 0 && type == 2 && static_cast<int16_t>(m) == 11) {
        period = 8;
    } else if (flying) {
        period = (type == 0x1c || type == 0x1d) ? 4 : 2;
    } else if (entities.category(e) == 1 && type == 9 && m >= 1 && m <= 5) {
        period = 8;
    } else if (m == 100) {
        period = 6;
    } else if (m == 0xab || m == 0xac || m == 0xae || m == 0xaf) {
        flight_animation(e, m);
        return;
    } else if (entities.category(e) == 1) {
        bool short_a = tables.exe->i32(0x4bc580u + 184u * static_cast<uint32_t>(type)) != 0 || (entities.i32(e, 0x14e) & 0x400) != 0;
        period = (short_a || (m != 0 && (fl & 2) == 0)) ? 4 : 6;
    } else {
        period = (entities.category(e) == 2 && m == 7) ? 4 : 2;
    }
    entities.set_i32(e, 8, next % period);
}

void MovementWorld::animate_and_advance(int32_t e) {
    animate(e);
    animated_this_frame = true;
    phase_advance(e);
}

bool MovementWorld::step_passable(int32_t e, Cell p) const {
    return tables.unit_class(entities.type(e)) == 2 ? fits(e, p.x, p.y, false) : passable(e, p.x, p.y, false);
}

int32_t MovementWorld::moving_blocker(Cell c) const {
    int32_t u = occupant(1, c.x, c.y);
    if (u != 0 && ((entities.flags(u) & 2) != 0 || (entities.i32(u, 0x14e) & 0x2000) != 0) && status_index(u, 0) == 0) return u;
    int32_t v = occupant(2, c.x, c.y);
    if (v != 0 && (entities.flags(v) & 2) != 0 && status_index(v, 0) == 0) return v;
    return 0;
}

int32_t MovementWorld::drop_path(int32_t e) {
    Cell cur(entities.x(e), entities.y(e));
    deliver(e, std::nullopt, PathHandler::Replace);
    return route_entity(e, cur, cur, PathHandler::Replace);
}

void MovementWorld::wait_blocked(int32_t e) {
    remove_status(e, 0);
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) | 1);
    add_status(e, 10, 0);
}

void MovementWorld::arrive_here(int32_t e) {
    stop_unit(e);
    entities.set_i32(e, 8, 0);
    set_order_mode(e, 0);
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
}

void MovementWorld::cancel_target_order(int32_t e, int32_t argument) {
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & 0x7fffff7f);
    entities.set_i32(e, 0xb6, 0);
    entities.set_i32(e, 8, 0);
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x90);
    if (entities.mode(e) != 6 && entities.mode(e) != 7) {
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x40);
        set_order_mode(e, 0);
        if (argument == 1) stop_unit(e);
        else if ((entities.flags(e) & 0x10000) != 0 || argument == 0) step_unit(e);
    }
    if (entities.i32(e, 0x186) == 5) {
        entities.set_i32(e, 0x17e, 5);
        entities.set_i32(e, 0x182, entities.i32(e, 0x18a));
        entities.set_i32(e, 0x186, 0);
        entities.set_i32(e, 0x18a, 0);
    }
}

void MovementWorld::remove_cargo_statuses(int32_t cargo, bool include_biased) {
    status_entries.erase(std::remove_if(status_entries.begin(), status_entries.end(), [&](const StatusEntry& entry) {
        int32_t owner = include_biased ? (entry.entity % 2048) : entry.entity;
        if (owner < 0 || owner >= 2048) return false;
        int32_t cat = entities.category(owner);
        if (!(owner == cargo || ((cat == 1 || cat == 2) && entities.i32(owner, 0xb6) == cargo))) return false;
        if (entry.kind == 0 || entry.kind == 2) {
            entities.set_i32(entry.entity, 0x5a, entities.i32(entry.entity, 0x5a) & ~(1 << entry.kind));
        }
        return true;
    }), status_entries.end());
}

void MovementWorld::cancel_order(int32_t e, int32_t mode) {
    auto clear = [&](int32_t kind) {
        remove_status(e, kind);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~(1 << kind));
    };
    if (mode >= 0x4d && mode <= 0x4f) {
        int32_t t = entities.i32(e, 0xb6) & 0xffff;
        bool hit = under_construction(t);
        clear(0xc);
        entities.set_i32(e, 0xb6, 0);
        if (!hit) return;
        int32_t s = entities.i32(e, 0x4a);
        players.add_i32(s, 0x2f2, tables.exe->i32(0x4bc51cu + 184u * static_cast<uint32_t>(entities.type(t))) / 2);
        remove_vehicle(t);
        selection.refresh_flags |= 1;
    } else if (mode >= 0x50 && mode <= 0x62) { clear(0xc); }
    else if (mode == 0xb || mode == 0xf1) { clear(3); }
    else if (mode == 0x11) { clear(9); }
    else if (mode >= 0x12 && mode <= 0x14) { clear(0xb); }
    else if (mode >= 0x1e && mode <= 0x21) { clear(0xa); }
    else if (mode == 0x22) { clear(0xe); }
    else if (mode == 0x73) { clear(0xd); }
    else if (mode >= 0xb0 && mode <= 0xd7) {
        int32_t t = entities.i32(e, 0xb6) & 0xffff;
        bool hit = under_construction(t);
        clear(0xc);
        entities.set_i32(e, 0xb6, 0);
        if (t == 0) return;
        remove_cargo_statuses(t, false);
        if (!hit) return;
        int32_t s = entities.i32(e, 0x4a);
        if (s != 0) players.add_i32(s, 0x2f2, tables.exe->i32(0x4ca5e0u + 110u * static_cast<uint32_t>(entities.type(t))) / 2);
        remove_building(t);
        selection.refresh_flags |= 1;
    } else if (mode == 0xf0) {
        set_order_mode(e, 0);
        clear(0xc);
    }
}

void MovementWorld::route_after_target_loss(int32_t e) {
    int32_t parity = rand_next() % 2;
    entities.set_i32(e, 0x186, entities.i32(e, 0x17e));
    entities.set_i32(e, 0x18a, entities.i32(e, 0x182));
    entities.set_i32(e, 0x17e, 5);
    entities.set_i32(e, 0x182, entities.i32(e, 0xea));
    entities.set_i32(e, 0x62, parity);
    entities.set_i32(e, 0x1e4, 0);
    Cell cur(entities.x(e), entities.y(e));
    entities.set_i32(e, 0xe2, (cur.x & 0xffff) | (cur.y << 16));
    int32_t terrain = terrain_class(cur.x, cur.y);
    if (terrain == 0) return;
    if (terrain == 2 && occupant(2, cur.x, cur.y) == 0 && occupant(4, cur.x, cur.y) == 0) {
        int32_t ov = occupant(5, cur.x, cur.y);
        if (ov == 0 || entities.i32(ov, 8) == 0) return;
    }
    PathQueue queue = pending_requests;
    int32_t res = route_or_queue(e, cur, cur, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (res != 0) path_set(e);
}

std::optional<std::vector<int32_t>> MovementWorld::targeters(int32_t cargo) {
    std::vector<int32_t> targets;
    for (int32_t id = live_entity_head; id != 0; id = entities.i32(id, 0x96)) {
        int32_t cat = entities.category(id);
        if ((cat == 1 || cat == 2) && entities.i32(id, 0xb6) == cargo) {
            targets.push_back(id);
        }
    }
    for (const auto& entry : status_entries) {
        if (entry.entity >= 2048 && (entry.kind == 0 || entry.kind == 2)) {
            int32_t owner = entry.entity % 2048;
            int32_t cat = entities.category(owner);
            bool keeps = (cat == 2 && entities.i32(owner, 0xca) == 0)
                      || ((cat == 1 || cat == 2) && std::find(targets.begin(), targets.end(), owner) == targets.end());
            if (owner == cargo || (keeps && entities.i32(owner, 0xb6) == cargo)) {
                diagnostics.emplace_back(0x40ac20, cargo);
                return std::nullopt;
            }
        }
    }
    return targets;
}

void MovementWorld::release_targeters_of(int32_t cargo) {
    auto targets = targeters(cargo);
    if (!targets) return;
    for (int32_t target : *targets) {
        if (entities.category(target) == 2) {
            entities.set_i32(target, 0x56, entities.flags(target) & ~0x10);
            if (entities.i32(target, 0xca) != 0) cancel_target_order(target, 1);
            continue;
        }
        cancel_order(target, entities.mode(target));
        entities.set_i32(target, 0x56, entities.flags(target) & ~0x10);
        entities.set_i32(target, 0xb6, 0);
        entities.set_i32(target, 0x14e, entities.i32(target, 0x14e) & 0x7fffffff);
        int32_t mode = entities.mode(target);
        if (mode != 6 && mode != 7 && (entities.flags(target) & 0x20) == 0) {
            set_order_mode(target, 0);
            if ((entities.i32(target, 0x14e) & 0x80) != 0
                && (!live_mission_mode || (Cell(entities.x(target), entities.y(target)).in_bounds() && entities.i32(target, 0xea) >= 0 && entities.i32(target, 0xea) < 8))) {
                route_after_target_loss(target);
            }
            entities.set_i32(target, 0x14e, entities.i32(target, 0x14e) & ~0x80);
            stop_unit(target);
            entities.set_i32(target, 0xe2, 0x00ff00ff);
            deliver(target, std::nullopt, PathHandler::Replace);
            entities.set_i32(target, 8, 0);
            if ((entities.flags(target) & 0x20000) != 0) continue_script(target);
            else entities.set_i32(target, 0x56, entities.flags(target) & ~0x30000);
        }
        entities.set_i32(target, 0x56, entities.flags(target) & ~0x40);
    }
    remove_cargo_statuses(cargo, true);
}

bool MovementWorld::remove_cargo_item(int32_t cargo) {
    if (!targeters(cargo)) return false;
    delete_entity(cargo);
    return true;
}

bool MovementWorld::script_at_end(int32_t e) const {
    int32_t cursor = entities.i32(e, 0x18);
    return cursor >= 0 && cursor <= 10 && entities.i32(e, 0x1cu + 4u * static_cast<size_t>(cursor)) == 0xff;
}

void MovementWorld::continue_script(int32_t e) {
    if (session_mode == 1 && (entities.flags(e) & 0x80000) != 0) return;
    if (script_at_end(e)) {
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x10000);
        stop_unit(e);
        return;
    }
    int32_t cursor = entities.i32(e, 0x18);
    if (cursor < 0 || cursor > 10) { entities.set_i32(e, 0x56, entities.flags(e) & ~0x30000); return; }
    if (entities.i32(e, 0x1cu + 4u * static_cast<size_t>(cursor)) == 0xfe) cursor = 0;
    if (cursor > 8) { entities.set_i32(e, 0x56, entities.flags(e) & ~0x30000); return; }
    int32_t x = entities.i32(e, 0x1cu + 4u * static_cast<size_t>(cursor));
    int32_t y = entities.i32(e, 0x20u + 4u * static_cast<size_t>(cursor));
    if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) { entities.set_i32(e, 0x56, entities.flags(e) & ~0x30000); return; }
    int32_t next_cur = cursor + 2;
    entities.set_i32(e, 0x18, next_cur);
    if (entities.i32(e, 0x1cu + 4u * static_cast<size_t>(next_cur)) == 0xff) {
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x10000);
    }
    int32_t head = selection.head, next = entities.i32(e, 0x86);
    selection.head = e;
    entities.set_i32(e, 0x86, 0);
    ground_click_core(x, y, 0);
    entities.set_i32(e, 0x86, next);
    selection.head = head;
    entities.set_i32(e, 0x56, entities.flags(e) | 0x80000);
}

void MovementWorld::finish_empty_path(int32_t e, Cell cur) {
    if (entities.mode(e) == 0 && (entities.flags(e) & 0x10000) != 0) { continue_script(e); return; }
    stop_unit(e);
    entities.set_i32(e, 8, 0);
    int32_t m = entities.mode(e);
    if (m >= 1 && m <= 5) { set_flag(e, 0x5a, 4, true); attack(e); return; }
    if (m == 12) { arrive_for_deposit(e, cur); return; }
    if (m == 0x0b) { gather_arrival(e, cur); return; }
    if (m == 0xf1) { gather_site_arrival(e, cur); return; }
    if (m == 0x86 || m == 0x87) { research_gather_cell(entities.x(e), entities.y(e), e, m == 0x86 ? 0x0b : 0xf1); return; }
    if (m == 0x22) { face_repair_target(e); repair_contact(e, cur); return; }
    if (m == 0x1e) { post(e, 0x76, 0x1e, wrap_add(entities.type(e), 1), !network_orders.has_value()); return; }
    if (m == 0x0e) { unload_cargo(e, cur); return; }
    if (m == 0x0f || m == 0x10) { unload_order_arrival(e); return; }
    if (m >= 0x50 && m <= 0x58) { cast_arrival(e); }
    else if (m >= 0xb0 && m <= 0xd7) { build_arrival(e, cur, m - 0xb0); return; }
    else if (m == 0x72) { recruit_arrival(e); return; }
    else if (m == 0x80) { raid_arrival(e); return; }
    else if (m == 0xad) { landing_arrival(e); return; }
    else if (m == 0xe0) { takeover_arrival(e); return; }
    else if (m == 0xe1) { release_arrival(e); return; }
    else if (m == 0xdf) {
        int32_t t = entities.i32(e, 0xb6);
        if (entities.i32(e, 0x102) > 1 && entities.category(t) == 1 && entities.type(t) <= 0xb) {
            cancel_target_order(t, 1);
            entities.set_i16(t, 0x1ec, 3);
            entities.set_i32(t, 0x10, 5);
        }
        set_order_mode(e, 0);
        possession_marker = 0;
        return;
    } else if (int32_t st = summon_type_for_mode(m); st >= 0) {
        summon_arrival(e, st);
        return;
    } else if (m == 0x66) {
        set_order_mode(e, 0);
        return;
    }
    if (entities.mode(e) != 0x81) return;
    Cell goal(entities.i16(e, 0xe2), entities.i16(e, 0xe4));
    if (goal.x != 255 && goal.y != 255 && cur.x != goal.x && cur.y != goal.y) {
        PathQueue queue = pending_requests;
        int32_t res = route_or_queue(e, cur, goal, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (res != 0) { path_set(e); return; }
    }
    int32_t cargo = entities.i32(e, 0xba);
    if (cargo != 0) {
        int32_t pile = occupant(6, cur.x, cur.y);
        if (pile != 0) {
            uint32_t total = static_cast<uint32_t>(entities.i32(pile, 0x62)) + static_cast<uint32_t>(entities.i32(cargo, 0x62));
            if (total > 0xffffu) {
                unload_overflow(e, cur, pile, total);
            } else {
                if (!targeters(cargo)) return;
                entities.set_i32(pile, 0x62, static_cast<int32_t>(total));
                delete_entity(cargo);
                entities.set_i32(e, 0xba, 0);
                stop_unit(e);
                if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
            }
        } else {
            place_cargo(e, 0xba, cur);
            stop_unit(e);
            if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
        }
    }
    set_order_mode(e, 0);
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
    entities.set_i32(e, 0xb6, 0);
    entities.set_i32(e, 0x17e, 0);
}

void MovementWorld::mode_eight(int32_t e, bool large, Cell cur) {
    if ((entities.i32(e, 0x5a) & 0x8000) != 0) {
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x8000);
        if (large) {
            entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
            set_order_mode(e, 0);
            stop_unit(e);
            entities.set_i32(e, 0xb6, 0);
        } else {
            cancel_target_order(e, 1);
        }
        return;
    }
    (void)rand_next();
    int32_t rot = rand_next() % 8;
    int32_t target = entities.i32(e, 0xb6);
    Cell aim = (entities.category(target) == 3) ? anchor(target) : Cell(entities.x(target), entities.y(target));
    int32_t away = Direction::choose(cur, aim) + 4;
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>((away + rot + attempt) & 7)];
        stop_unit(e);
        Cell cand(cur.x + 3 * dx, cur.y + 3 * dy);
        if (!cand.in_bounds() || cand == cur) continue;
        int32_t bld = occupant(3, cand.x, cand.y);
        if (bld != 0 && entities.i32(bld, 0xca) > 0 && entities.type(bld) != -1) continue;
        if (!can_reach(cand.x, cand.y, cur.x, cur.y) && (entities.flags(e) & 0x200000) == 0) continue;
        entities.set_i16(e, 0xe2, static_cast<int16_t>(cand.x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(cand.y));
        PathQueue queue = pending_requests;
        int32_t res = route_or_queue(e, cur, cand, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (res != 0) {
            path_set(e);
            entities.set_i32(e, 0x56, entities.flags(e) & ~0x40);
        }
        break;
    }
    remove_status(e, 0);
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~1);
}

void MovementWorld::step_unit(int32_t e) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) return;
    int32_t type = entities.type(e);
    if (tables.unit_routing(type) == 0) { entities.set_i32(e, 0xc, 0); stop_unit(e); return; }
    if (tables.unit_flags(type) == 0x80 && (entities.flags(e) & 0x200000) == 0) {
        post(e, 0xab, 0, wrap_add(wrap_mul(entities.i16(e, 0xe4), 128), entities.i16(e, 0xe2)), !network_orders.has_value());
        return;
    }
    if ((entities.i32(e, 0x14e) & 0x2000) != 0) {
        int32_t t = (rand_next() % 100 <= 25) ? 7 : 1;
        entities.set_i32(e, 0xea, (t + entities.i32(e, 0xea)) % 8);
        stop_unit(e);
        return;
    }
    Cell cur(entities.x(e), entities.y(e));
    bool search = (m == 8 && entities.i32(e, 0xc) == 0);
    if (search) mode_eight(e, false, cur);
    if (search || entities.i32(e, 0xc) != 0) {
        int32_t speed = entities.i8(e, 0x17c);
        if (entities.i32(e, 0xc) + 1 == change_phase(speed)) {
            Cell next = cur.step(entities.i32(e, 0xea) & 7);
            if (step_passable(e, next)) {
                animate_and_advance(e);
                move_unit(e, cur, next);
                return;
            }
            phase_advance(e);
            entities.set_i32(e, 0xea, (entities.i32(e, 0xea) + 4) % 8);
            return;
        }
        if ((entities.flags(e) & 2) != 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) animate_and_advance(e);
        return;
    }
    if (m >= 0x23 && m <= 0x41) {
        special_attack(e, m, entities.i32(e, 0x146), entities.i32(e, 0x142), 0);
        auto pit = paths.find(e);
        if ((pit == paths.end() || pit->second.empty()) && entities.mode(e) == 0) return;
    }
    auto pit = paths.find(e);
    if (pit == paths.end() || pit->second.empty()) { finish_empty_path(e, cur); return; }
    Cell head = pit->second.front();
    if (reached(cur, e)) { pop_head(e); return; }
    entities.set_i32(e, 0xea, Direction::choose(cur, head));
    Cell next = cur.step(entities.i32(e, 0xea));
    if (!step_passable(e, next)) {
        int32_t target = entities.i32(e, 0xb6);
        if (m == 12 && occupant(3, next.x, next.y) == target) {
            deposit_cargo(e, cur);
        } else if (m == 0x22 && contains_target(target, next)) {
            repair_contact(e, cur);
        } else if (m == 10 && entities.i32(target, 0xba) != 0 && entities.i32(target, 0xbe) != 0
                   && entities.i32(target, 0xc2) != 0 && entities.i32(target, 0xc6) != 0) {
            arrive_here(e);
        } else {
            blocked(e, cur, head, next);
        }
    }
    if ((entities.flags(e) & 2) != 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) animate_and_advance(e);
}

void MovementWorld::blocked(int32_t e, Cell cur, Cell head, Cell next) {
    int32_t o = moving_blocker(next);
    if (o == 0) {
        pop_head(e);
        if (auto it = paths.find(e); it != paths.end() && !it->second.empty()) {
            Cell h = it->second.front();
            PathQueue queue = pending_requests;
            int32_t r = route_or_queue(e, cur, h, PathHandler::Prepend, queue);
            pending_requests = std::move(queue);
            if (r != 0) {
                if (auto it2 = paths.find(e); it2 != paths.end() && !it2->second.empty()) {
                    entities.set_i32(e, 0xea, Direction::choose(cur, it2->second.front()));
                }
            }
            return;
        }
        if (head == next) { arrive_here(e); return; }
        int16_t b = static_cast<int16_t>(occupant(3, entities.x(e), entities.y(e)));
        int16_t a = static_cast<int16_t>(occupant(3, head.x, head.y));
        if (b != 0 && a == b) { arrive_here(e); return; }
        PathQueue queue = pending_requests;
        int32_t r = route_or_queue(e, cur, head, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (r != 0) {
            if (auto it2 = paths.find(e); it2 != paths.end() && !it2->second.empty()) {
                entities.set_i32(e, 0xea, Direction::choose(cur, it2->second.front()));
            }
        }
        return;
    }
    if (entities.category(o) != 1) { wait_blocked(e); stop_unit(e); return; }
    int32_t pending = entities.i32(o, 0x14e) & 0x2000;
    int16_t mine = static_cast<int16_t>(occupant(3, entities.x(e), entities.y(e)));
    int16_t theirs = static_cast<int16_t>(occupant(3, entities.x(o), entities.y(o)));
    if (mine != 0 && theirs != 0) {
        bool head_on = (wrap_add(entities.i32(o, 0xea), 4) % 8) == entities.i32(e, 0xea);
        if (!head_on) { stop_unit(e); wait_blocked(e); return; }
        auto is_ai = [&](int32_t side) { return side > 0 && side < 13 && (players.i32(side, 0x32e) & 2) != 0; };
        if (!is_ai(entities.i32(e, 0x4a)) || !is_ai(entities.i32(o, 0x4a))) { stop_unit(e); stop_unit(o); return; }
        int32_t ef = entities.i32(e, 0xea) & 0xff, of = entities.i32(o, 0xea) & 0xff;
        if (ef >= 2 && ef <= 6) {
            if (of >= 2 && of <= 6) { stop_unit(e); stop_unit(o); }
            else leave_building_cell(o);
        } else {
            leave_building_cell(e);
        }
        return;
    }
    if (entities.i32(o, 0xfa) < entities.i32(e, 0xfa) && std::abs(entities.i32(e, 0xea) - entities.i32(o, 0xea)) <= 2 && theirs == 0) {
        if (pending == 0) {
            remove_status(o, 0);
            entities.set_i32(o, 0x5a, entities.i32(o, 0x5a) | 1);
            add_status(o, 20, 0);
            stop_unit(o);
        }
        if (drop_path(e) != 0) return;
        if (pending == 0) {
            remove_status(o, 0);
            entities.set_i32(o, 0x5a, entities.i32(o, 0x5a) & ~1);
            path_set(o);
        }
        wait_blocked(e); stop_unit(e);
        return;
    }
    stop_unit(e);
    wait_blocked(e);
}

void MovementWorld::leave_building_cell(int32_t u) {
    int32_t x = entities.x(u), y = entities.y(u);
    int32_t b = occupant(3, x, y);
    int32_t owner = entities.i32(u, 0x4a);
    if (b == 0) return;
    uint32_t d = 0x4ca5c8u + 110u * static_cast<uint32_t>(entities.type(b));
    if (tables.exe->i32(d) == 2) return;
    bool large = tables.unit_class(entities.type(u)) == 2;
    remove_occupant(u, x, y);
    if (large) { remove_occupant(u, x + 1, y); remove_occupant(u, x, y + 1); remove_occupant(u, x + 1, y + 1); }
    int32_t tx = entities.x(b) + tables.exe->i16(d + 8), ty = entities.y(b) + tables.exe->i16(d + 0xa) + 1;
    if (place_passenger(owner, -1, u, tx, ty)) return;
    insert_occupant(u, x, y);
    if (large) { insert_occupant(u, x + 1, y); insert_occupant(u, x, y + 1); insert_occupant(u, x + 1, y + 1); }
}

int32_t MovementWorld::block_direction(Cell a, Cell b) {
    if ((b.x == a.x || b.x == a.x + 1) && b.y < a.y) return 0;
    if (b.x > a.x && (b.y == a.y || b.y == a.y + 1)) return 2;
    if ((b.x == a.x || b.x == a.x + 1) && b.y > a.y) return 4;
    if (b.x < a.x && (b.y == a.y || b.y == a.y + 1)) return 6;
    if (b.x > a.x && b.y < a.y) return 1;
    if (b.x > a.x && b.y > a.y) return 3;
    if (b.x < a.x && b.y > a.y) return 5;
    if (b.x < a.x && b.y < a.y) return 7;
    return 0;
}

void MovementWorld::step_large_unit(int32_t e) {
    int32_t m = entities.mode(e);
    if (entities.category(e) == 1 && (m == 6 || m == 7)) { stop_unit(e); return; }
    int32_t type = entities.type(e);
    if (tables.unit_routing(type) == 0) { entities.set_i32(e, 0xc, 0); stop_unit(e); return; }
    if (tables.unit_flags(type) == 0x80 && (entities.flags(e) & 0x200000) == 0) {
        post(e, 0xab, 0, wrap_add(wrap_mul(entities.y(e), 128), entities.x(e)), true);
        return;
    }
    Cell cur(entities.x(e), entities.y(e));
    bool search = (m == 8 && entities.i32(e, 0xc) == 0);
    if (search) mode_eight(e, true, cur);
    if (search || entities.i32(e, 0xc) != 0) {
        int32_t speed = entities.i8(e, 0x17c);
        if (entities.i32(e, 0xc) + 1 == change_phase(speed)) {
            Cell next = cur.step(entities.i32(e, 0xea) & 7);
            if (step_passable(e, next)) { animate_and_advance(e); move_unit(e, cur, next); return; }
            phase_advance(e);
            entities.set_i32(e, 0xea, (entities.i32(e, 0xea) + 4) % 8);
            return;
        }
        if ((entities.flags(e) & 2) != 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) animate_and_advance(e);
        return;
    }
    auto finish_anim = [&]() {
        if ((entities.flags(e) & 2) != 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) animate_and_advance(e);
    };
    if (m >= 0x23 && m <= 0x41) {
        special_attack(e, m, entities.i32(e, 0x146), entities.i32(e, 0x142), 0);
        auto pit = paths.find(e);
        if ((pit == paths.end() || pit->second.empty()) && entities.mode(e) == 0) { finish_anim(); return; }
    }
    auto pit = paths.find(e);
    if (pit == paths.end() || pit->second.empty()) { finish_empty_path(e, cur); finish_anim(); return; }
    Cell head = pit->second.front();
    if (reached(cur, e)) { pop_head(e); finish_anim(); return; }
    entities.set_i32(e, 0xea, Direction::choose(cur, head));
    Cell next = cur.step(entities.i32(e, 0xea));
    if (step_passable(e, next)) { finish_anim(); return; }
    if (m == 12 && occupant(3, next.x, next.y) == entities.i32(e, 0xb6)) { deposit_cargo(e, cur); finish_anim(); return; }
    std::array<int32_t, 4> blockers = {
        static_cast<int16_t>(moving_blocker(Cell(next.x, next.y))),
        static_cast<int16_t>(moving_blocker(Cell(next.x + 1, next.y))),
        static_cast<int16_t>(moving_blocker(Cell(next.x + 1, next.y + 1))),
        static_cast<int16_t>(moving_blocker(Cell(next.x, next.y + 1))),
    };
    bool all_zero = true;
    for (int32_t& b : blockers) { if (b == e) b = 0; if (b != 0) all_zero = false; }
    if (all_zero) {
        pop_head(e);
        if (auto it = paths.find(e); it != paths.end() && !it->second.empty()) {
            Cell h = it->second.front();
            PathQueue queue = pending_requests;
            int32_t r = route_or_queue(e, cur, h, PathHandler::Prepend, queue);
            pending_requests = std::move(queue);
            if (r != 0) if (auto it2 = paths.find(e); it2 != paths.end() && !it2->second.empty()) entities.set_i32(e, 0xea, block_direction(cur, it2->second.front()));
            finish_anim(); return;
        }
        if (head == next) { arrive_here(e); finish_anim(); return; }
        PathQueue queue = pending_requests;
        int32_t r = route_or_queue(e, cur, head, PathHandler::Prepend, queue);
        pending_requests = std::move(queue);
        if (r != 0) if (auto it2 = paths.find(e); it2 != paths.end() && !it2->second.empty()) entities.set_i32(e, 0xea, block_direction(cur, it2->second.front()));
        finish_anim(); return;
    }
    for (int32_t v : blockers) {
        if (v != 0 && v != e && (entities.category(v) == 1 || entities.category(v) == 2)) {
            stop_unit(e); remove_status(e, 0);
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) | 1);
            add_status(e, 6, 0);
            finish_anim(); return;
        }
    }
    if ((entities.i32(e, 0x5a) & 1) != 0) { finish_anim(); return; }
    if (drop_path(e) == 0) {
        stop_unit(e); remove_status(e, 0);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) | 1);
        add_status(e, 6, 0);
    }
    finish_anim();
}

void MovementWorld::death_animation(int32_t e, bool idle) {
    int32_t cell = entities.y(e) * 128 + entities.x(e);
    animate(e);
    animated_this_frame = true;
    int32_t counter = entities.i32(e, 8);
    if (entities.mode(e) == 6) {
        if (counter >= 4) {
            if (!idle && entities.type(e) == 0x18) {
                set_order_mode(e, 0xe1);
                release_arrival(e);
                set_order_mode(e, 7);
            } else if (entities.i16(e, 0x1e2) == 666) {
                entities.set_i32(e, 0x56, entities.flags(e) | 0x20);
                if (cell >= 0 && cell < 16384 && scenery(cell) == 0x172) scenery_changes[cell] = 0xac;
            }
        }
        if (counter >= 200 || (idle && entities.type(e) == 0x52)) {
            set_order_mode(e, 7);
            entities.set_i32(e, 8, 0);
        }
    } else {
        if (counter == 3) {
            remove_entity(e);
            if (idle) return;
        }
        if (cell >= 0 && cell < 16384) {
            int32_t sc = scenery(cell);
            if (sc >= 0xac && sc <= 0xaf) scenery_changes[cell] = 0x172;
        }
    }
}

void MovementWorld::stance_idle(int32_t e) {
    animate(e);
    animated_this_frame = true;
    if (entities.i32(e, 8) < 4) return;
    entities.set_i32(e, 8, 0);
    set_order_mode(e, 0);
    if ((entities.i32(e, 0x14e) & 0x200) != 0) {
        if (entities.type(e) <= 0xb) {
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) | 0x80000);
            entities.set_i32(e, 0x1e4, 0);
            remove_status(e, 0x13);
        } else {
            entities.set_i32(e, 0x1e4, 0);
            clear_timed_effects(e, false);
        }
    }
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) ^ 0x200);
}

void MovementWorld::idle_unit(int32_t e) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) { death_animation(e, true); return; }
    if ((entities.i32(e, 0x14e) & 0x2000) != 0) {
        bool has_req = std::any_of(pending_requests.requests.begin(), pending_requests.requests.end(),
            [e](const PathRequest& r) { return r.entity == (e & 0xffff); });
        if (has_req) {
            int32_t t = (rand_next() % 100 <= 25) ? 7 : 1;
            entities.set_i32(e, 0xea, (entities.i32(e, 0xea) + t) % 8);
            return;
        }
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2000);
    }
    if (auto pit = paths.find(e); pit != paths.end() && !pit->second.empty() && m != 0xab && m != 0xae && (entities.i32(e, 0x5a) & 1) == 0) {
        remove_status(e, 0);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~1);
        path_set(e);
    }
    int32_t mode = entities.mode(e);
    bool stance_five = (entities.i32(e, 0x126) == 5);
    if (mode != 0) {
        if (stance_five && (entities.i32(e, 0x14e) & 0x200) != 0 && mode != 100) {
            set_order_mode(e, 100);
            entities.set_i32(e, 0x1e4, 0);
        } else if (mode == 0x43) {
            entities.set_i32(e, 8, entities.i32(e, 8) + 1);
            if (entities.i32(e, 8) >= 0x2b) {
                set_order_mode(e, 0);
                entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
                jump_landing(e);
            }
        } else if (mode == 0x44) {
            entities.set_i32(e, 8, entities.i32(e, 8) - 1);
            if (damage_stage(e) <= 0x28) {
                set_order_mode(e, 0);
                entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
                entities.set_i32(e, 8, 0);
            }
        } else if (mode >= 0x23 && mode <= 0x41) {
            if ((entities.flags(e) & 2) != 0) {
                special_attack(e, mode, entities.i32(e, 0x146), entities.i32(e, 0x142), 0);
            } else {
                animate(e);
                animated_this_frame = true;
                if (damage_stage(e) == 3) special_attack(e, mode, entities.i32(e, 0x146), entities.i32(e, 0x142), 0);
            }
        } else if (mode >= 1 && mode <= 5) {
            if ((entities.flags(e) & 0x200000) != 0) { animate(e); animated_this_frame = true; }
        } else if (mode == 0x0b || mode == 0xf1) { gather_idle(e); }
        else if (mode == 100) { stance_idle(e); }
        else if (mode == 0x0e) {
            unload_cargo(e, Cell(entities.x(e), entities.y(e)));
            set_order_mode(e, 0);
            entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
        } else if (mode >= 0x50 && mode <= 0x58) { cast_idle(e); }
        else if (mode == 0x11) { research_idle(e); }
        else if (mode >= 0x12 && mode <= 0x1d) { cyber_level_idle(e); }
        else if (mode == 0x21) { cyber_idle(e); }
        else if (mode >= 0x4d && mode <= 0x4f) { animate(e); animated_this_frame = true; }
        else if (mode == 0x63 || mode == 0x7f) { timed_animation_idle(e); }
        else if (mode == 0xe2) { merge_idle(e); }
        else if (mode == 0x1f || mode == 0x20) { train_idle(e, mode == 0x20); }
        else if (mode == 0x60) { transform_idle(e); }
        else if (mode >= 0xb0 && mode <= 0xd7) { build_idle(e); }
        else if (summon_type_for_mode(mode) >= 0) {
            animate(e); animated_this_frame = true;
            if (entities.i32(e, 8) == 3) emit_action_sound(e);
            summon_idle(e);
        } else if (mode == 0x22) {
            face_repair_target(e);
            animate(e); animated_this_frame = true;
            repair_on_idle(e);
        }
        return;
    }
    int32_t f14e = entities.i32(e, 0x14e);
    if ((f14e & 0x40000) == 0 && entities.category(e) == 1 && rand_next() % 100 < 5
        && (entities.flags(e) & 2) == 0 && (f14e & 0x200) == 0 && entities.i32(e, 0x17e) != 5) {
        entities.set_i32(e, 0xea, rand_next() % 8);
    }
    if ((entities.flags(e) & 0x200000) != 0) { animate(e); animated_this_frame = true; }
    if (stance_five && (f14e & 0x200) == 0) {
        int32_t timer = entities.i32(e, 0x1e4);
        if ((entities.flags(e) & 2) != 0) entities.set_i32(e, 0x1e4, 0);
        else if (timer == 200) set_order_mode(e, 100);
        else entities.set_i32(e, 0x1e4, timer + 1);
    }
}

void MovementWorld::rescale_phase(int32_t e) {
    int32_t new_s = entities.i8(e, 0x17c), old_s = entities.i8(e, 0x17d);
    int32_t m_old = change_phase(old_s), p_old = step_frames(old_s), p_new = step_frames(new_s);
    if (p_old == 0 || p_new == 0) { diagnostics.emplace_back(0x4285a0, e); return; }
    int32_t phase = entities.i32(e, 0xc);
    int32_t ph = (m_old == phase) ? change_phase(new_s) : ((p_new * phase + (p_old >> 1)) / p_old);
    entities.set_i32(e, 0xc, ph % p_new);
}

bool MovementWorld::object_affects_unit(int32_t object, int32_t e) const {
    int32_t owner = entities.i32(e, 0x4a), src = entities.i32(object, 0x4a);
    if (owner == 0) return true;
    if (owner == src) return false;
    auto flagged = [&](int32_t side) { return side > 0 && side < 13 && (players.i32(side, 0x32e) & 2) != 0; };
    return !flagged(owner) || (src != 0 && !flagged(src));
}

bool MovementWorld::object_contact(int32_t object, int32_t e, int32_t frame) {
    if (!object_affects_unit(object, e) || (frame & 3) != 0) return false;
    int32_t owner = entities.i32(e, 0x4a), mode = entities.mode(e);
    if ((entities.flags(e) & 2) == 0 && (owner == 0 || owner > 4) && mode != 6 && mode != 7) {
        Cell from(entities.x(e), entities.y(e));
        uint32_t facing = static_cast<uint8_t>(entities.i8(e, 0xea));
        uint32_t entry = 0x4b7d70u + 4u * facing;
        Cell to(from.x + tables.exe->i16(entry), from.y + tables.exe->i16(entry + 2));
        PathQueue queue = pending_requests;
        int32_t res = route_or_queue(e, from, to, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (res != 0) path_set(e);
    }
    return damage(object, e, rand_next() % 6 + 2, true, true);
}

int32_t MovementWorld::ionic_brakus_distance(int32_t e) const {
    int32_t nearest = 10;
    for (int32_t other = ionic_brakus_head; other != 0; other = entities.i32(other, 0x66)) {
        int32_t dx = std::abs(entities.x(e) - entities.x(other));
        int32_t dy = std::abs(entities.y(e) - entities.y(other));
        nearest = std::min(nearest, std::max(dx, dy));
    }
    return nearest;
}

void MovementWorld::append_owned_vehicle(int32_t id, int32_t side, size_t head, size_t previous) {
    if (players.i32(side, head) == 0) {
        players.set_i32(side, head, id);
        entities.set_i32(id, previous, 0);
        entities.set_i32(id, previous + 4, 0);
    } else {
        int32_t tail = players.i32(side, head + 4);
        entities.set_i32(tail, previous + 4, id);
        entities.set_i32(id, previous, tail);
    }
    players.set_i32(side, head + 4, id);
}

void MovementWorld::acquire_vehicle(int32_t target, int32_t side) {
    int32_t fl = entities.i32(target, 0x14e);
    if (side > 0 && side < 13) {
        int32_t res = cargo_resource_value(target);
        int32_t delta = alternate_resource_rules ? res : std::min<int32_t>(res, 1);
        players.add_i32(side, 0x2fe, delta);
        int32_t type = entities.type(target);
        int32_t cap = tables.exe->i32(0x4bc544u + 184u * static_cast<uint32_t>(type));
        if ((fl & 4) != 0) ++cap;
        if ((fl & 0x08000000) != 0) ++cap;
        int32_t inc = ((fl & 0x22400000) == 0) ? std::max<int32_t>(0, cap) : 0;
        players.add_i32(side, 0x312, inc);
        players.add_i32(side, 0x106u + 4u * static_cast<size_t>(type), 1);
        append_owned_vehicle(target, side, 0x382, 0x6a);
        append_owned_vehicle(target, side, 0x38a, 0x72);
    }
    entities.set_i32(target, 0x14e, (fl & ~0x30) | 8);
    entities.set_i16(target, 0x1ec, 2);
    entities.set_i32(target, 0x4a, side);
}

void MovementWorld::refresh_multiplayer_leaders() {
    std::unordered_set<int32_t> found;
    for (int32_t id = 0; id < 2048; ++id) {
        if (entities.category(id) != 1) continue;
        int32_t side = entities.i32(id, 0x4a);
        if (side < 1 || side > 4 || found.contains(side)) continue;
        int32_t t = entities.type(id);
        int32_t faction = 0;
        if (t == 12 || t == 13) faction = 1;
        else if (t == 31 || t == 32) faction = 2;
        else if (t >= 49 && t <= 51) faction = 3;
        else if (t >= 66 && t <= 69) faction = 4;
        else continue;
        players.set_i32(side, 0x37e, id);
        players.set_i32(side, 0x2a, faction);
        players.set_i32(side, 0x2e, faction);
        side_setup_factions[static_cast<size_t>(side)] = static_cast<uint8_t>(faction);
        session_factions[static_cast<size_t>(side)] = static_cast<uint8_t>(faction);
        found.insert(side);
        if (found.size() == 4) break;
    }
}

int32_t MovementWorld::boarding_sprite(int32_t e, int32_t side) {
    if (session_mode == 1) {
        refresh_multiplayer_leaders();
        if (side != local_player) return 0;
        int32_t faction = players.i32(side, 0x2a);
        for (int32_t other = 1; other <= 4; ++other) {
            if (other != side && players.i32(other, 0x2a) == faction && participant_ids[static_cast<size_t>(other)] != 255) return 1;
        }
        return 0;
    }
    std::vector<Cell> cells;
    if (campaign_faction == 2 && campaign_mission == 20) return (side == 2 || side == 3) ? 1 : 0;
    if (campaign_faction == 2 && campaign_mission == 21) return (entities.type(e) == 31 || side == local_player) ? 1 : 0;
    if (campaign_faction == 2 && campaign_mission == 24) return (side == local_player) ? 1 : 0;
    if (campaign_faction == 2 && campaign_mission == 23) {
        cells = {{64,23}, {66,25}, {64,32}, {66,32}};
    } else if (campaign_faction == 1 && campaign_mission == 9) {
        if (!loading_level || entities.category(e) == 2) return 0;
        cells = {{66,77},{62,81},{67,81},{71,84},{67,86},{72,81},{74,80},{70,87},{64,85},{71,89},{70,77},{60,84},{68,84}};
    } else if (campaign_faction == 1 && campaign_mission == 11) {
        if (save_kind == 0 && !loading_level) return 0;
        cells = {{6,126}};
    } else {
        return 0;
    }
    if (save_kind != 0) return entities.flags(e) & 8;
    for (Cell c : cells) {
        if (occupants[static_cast<size_t>(c.index())] == e) {
            entities.set_i32(e, 0x56, entities.flags(e) | 8);
            return 1;
        }
    }
    return 0;
}

void MovementWorld::recruit_arrival(int32_t e) {
    int32_t skill = entities.i32(e, 0x122), side = entities.i32(e, 0x4a);
    if (skill > 0 && side != 0) {
        int32_t p326 = players.i32(side, 0x326);
        int32_t base = (static_cast<uint32_t>(wrap_sub(p326, 5000)) < 1u) ? 1000 : 1500;
        int32_t cost = (85 - 10 * skill) * (base / 100);
        recruit_unit(entities.i32(e, 0xb6), side, cost);
    }
    set_order_mode(e, 0);
}

void MovementWorld::recruit_unit(int32_t target, int32_t side, int32_t cost) {
    if (side <= 0) return;
    int32_t old_owner = entities.i32(target, 0x4a);
    if (old_owner != 9 && old_owner != 0xb) return;
    const auto* img = tables.exe;
    int32_t extra = 0;
    if (entities.category(target) == 1) extra = img->i32(0x4bc524u + 184u * static_cast<uint32_t>(entities.type(target)));
    else if (entities.category(target) == 3) extra = img->i32(0x4ca5e8u + 110u * static_cast<uint32_t>(entities.type(target)));
    bool ok = true;
    if (!alternate_resource_rules) {
        if (players.i32(side, 0x302) - players.i32(side, 0x2fe) <= 0) {
            if (local_player == side && on_movement_notice) on_movement_notice(0x800003bcu, 0xa0);
            ok = false;
        }
    }
    if (ok && pay(side, cost, 0, 0, extra)) {
        int32_t t = entities.type(target);
        int32_t new_type = t;
        if (t >= 0x56 && t <= 0x5f) {
            int32_t race = players.i32(side, 0x2a);
            switch (t) {
                case 0x56: new_type = (race == 4) ? 0x46 : 0x34; break;
                case 0x57: new_type = 0x10; break;
                case 0x58: new_type = 0x0e; break;
                case 0x59: new_type = 0x21; break;
                case 0x5a: new_type = 0x23; break;
                case 0x5b: new_type = (race == 4) ? 0x47 : 0x35; break;
                case 0x5c: new_type = 0x11; break;
                case 0x5d: new_type = 0x0f; break;
                case 0x5e: new_type = 0x22; break;
                default: new_type = 0x24; break;
            }
        }
        entities.set_i32(target, 0x1e4, new_type);
        if (new_type != 0) {
            transfer_unit(target, old_owner - 1, side - 1);
            promote(target);
            entities.set_i32(target, 0x4a, side);
            set_flag(target, 0x14e, 0x40, true);
            set_flag(target, 0x56, 4, false);
            int32_t co = entities.i32(target, 0x4a);
            if (co > 0 && co < 13) {
                players.set_i32(co, 0x326, std::min<int32_t>(5000, players.i32(co, 0x326) + 500));
                players.add_i32(co, 0x36e, 1);
                players.add_i32(co, 0x36a, 1);
            }
            uint8_t idx = img->byte(0x4bb507u + static_cast<uint32_t>(side));
            if (idx <= 3) {
                static constexpr std::array<int32_t, 4> kMsgs = {0xd9, 0xdb, 0xda, 0xd8};
                post(target, kMsgs[idx], side, 0, false);
            }
        }
    } else if (local_player == side && on_movement_notice) {
        on_movement_notice(0x800003bfu, 0xa0);
    }
    int32_t co = entities.i32(target, 0x4a);
    if (co > 0 && co < 13) {
        if (alternate_resource_rules) players.add_i32(co, 0x2fe, cargo_resource_value(target));
        else if (cargo_resource_value(target) > 0) players.add_i32(co, 0x2fe, 1);
    }
}

void MovementWorld::jump_landing(int32_t e) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) return;
    int32_t tx = entities.i16(e, 0xe2), ty = entities.i16(e, 0xe4);
    int32_t occ = occupant(2, tx, ty) & 0xffff;
    int32_t ox = entities.x(e), oy = entities.y(e);
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> kOff = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
    size_t n = (tables.unit_class(entities.type(e)) == 2) ? 4 : 1;
    for (size_t i = 0; i < n; ++i) remove_occupant(e, ox + kOff[i].first, oy + kOff[i].second);
    entities.set_i16(e, 0x4e, static_cast<int16_t>(tx));
    entities.set_i16(e, 0x50, static_cast<int16_t>(ty));
    for (size_t i = 0; i < n; ++i) insert_occupant(e, tx + kOff[i].first, ty + kOff[i].second);
    entities.set_i32(e, 0x10, 5);
    set_order_mode(e, 0x44);
    while (occ != 0) {
        if (occ != e) {
            int32_t cat = entities.category(occ);
            if (cat == 1) {
                kill_unit(occ, false);
            } else if (cat == 2) {
                set_flag(occ, 0x56, 4, false);
                cancel_target_order(occ, 1);
                if (unload_passengers(occ, 0, entities.x(occ), entities.y(occ))) {
                    entities.set_i32(occ, 0x4a, 0);
                    set_flag(occ, 0x56, 4, false);
                    set_order_mode(occ, 0);
                    entities.set_i32(occ, 0xb6, 0);
                    entities.set_i32(e, 0xb6, occ);
                    set_flag(occ, 0x56, static_cast<int32_t>(0x80000000u), false);
                    (void)approach_vehicle(e);
                }
            }
        }
        occ = entities.next_occupant(occ, tx, ty) & 0xffff;
    }
}

bool MovementWorld::approach_vehicle(int32_t e) {
    int32_t target = entities.i32(e, 0xb6);
    if (campaign_mission == 33 && entities.type(target) == 0x67 && entities.i32(e, 0x4a) != local_player) {
        mission_flag_6180 = 1; mission_flag_5e6c = 1; return true;
    }
    if (campaign_mission == 26 && target == 21 && entities.i32(target, 0x4a) == 0) {
        bool has22 = false;
        for (size_t sl : {0xba, 0xbe, 0xc2, 0xc6}) if (entities.type(entities.i32(e, sl)) == 22) has22 = true;
        if (!has22) { cancel_target_order(e, 1); return true; }
    }
    int32_t cap = tables.exe->i32(0x4bc53cu + 184u * static_cast<uint32_t>(entities.type(target)))
                + ((entities.i32(target, 0x14e) & 4) == 0 ? 0 : 1);
    int32_t owner = entities.i32(target, 0x4a);
    bool has_empty = false;
    for (int32_t i = 0; i < cap; ++i) if (entities.i32(target, 0xba + 4 * size_t(i)) == 0) { has_empty = true; break; }
    if (cap == 0 || (cap > 0 && !has_empty) || (owner != 0 && owner != entities.i32(e, 0x4a))) {
        cancel_target_order(e, 2);
        return true;
    }
    if (entities.category(e) == 2 || tables.unit_class(entities.type(e)) == 2 || ((entities.flags(e) | entities.flags(target)) & 0x200000) != 0) {
        set_order_mode(e, 0);
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2080);
        entities.set_i32(e, 0x56, entities.flags(e) | 0x40);
        stop_unit(e);
        deliver(e, std::nullopt, PathHandler::Replace);
        pending_requests.remove_requests(e);
        return true;
    }
    if (target == 0) return true;
    Cell cur(entities.x(e), entities.y(e));
    bool adj = false;
    if ((entities.flags(target) & 2) == 0) {
        for (int32_t d = 0; d < 8; ++d) if (contains_target(target, cur.step(d))) { adj = true; break; }
    }
    if (adj) {
        int32_t side = entities.i32(e, 0x4a);
        if (side < 0 || side >= 13) return false;
        entities.set_i32(e, 0x17e, 0);
        stop_unit(e);
        size_t free_sl = 0;
        for (size_t sl : {0xba, 0xbe, 0xc2, 0xc6}) if (entities.i32(target, sl) == 0) { free_sl = sl; break; }
        if (free_sl == 0) {
            set_order_mode(e, 0);
            entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2080);
            entities.set_i32(e, 0x56, entities.flags(e) | 0x40);
            stop_unit(e);
            deliver(e, std::nullopt, PathHandler::Replace);
            pending_requests.remove_requests(e);
            entities.set_i32(target, 0xf6, stat_f6(target));
            return true;
        }
        entities.set_i32(target, free_sl, e);
        stop_unit(e);
        entities.set_i32(target, 8, 1);
        if (boarding_sprite(e, side) != 0) {
            entities.set_i32(target, 0x52, tables.exe->i32(0x4c5f90u + 4u * wall_sprite_option) + entities.type(target));
        }
        deselect(e);
        remove_occupant(e, cur.x, cur.y);
        entities.set_i32(e, 0x56, entities.flags(e) | 0x100020);
        stop_unit(e);
        if (entities.i32(target, 0x4a) == 0) acquire_vehicle(target, side);
        set_order_mode(e, 0);
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2080);
        deliver(e, std::nullopt, PathHandler::Replace);
        pending_requests.remove_requests(e);
    } else {
        entities.set_i32(e, 0x17e, 0);
    }
    entities.set_i32(target, 0xf6, stat_f6(target));
    return true;
}

void MovementWorld::update_unit(int32_t e, int32_t frame) {
    animated_this_frame = false;
    int32_t type = entities.type(e);
    entities.set_i8(e, 0x17d, entities.i8(e, 0x17c));
    entities.set_i8(e, 0x17c, static_cast<int8_t>(entities.mode(e) == 0x82 ? entities.i32(e, 0x20a) : entities.i32(e, 0x136)));
    if (entities.mode(e) == 6 || entities.mode(e) == 7) {
        stop_unit(e);
        death_animation(e, false);
        return;
    }
    int32_t owner0 = entities.i32(e, 0x4a);
    if (owner0 != 0 && (side_flags(owner0) & 2) != 0 && (type == 0x54 || type == 0x55)) {
        entities.set_i32(e, 0x56, entities.flags(e) | 0x200000);
    }
    int32_t flags14e = entities.i32(e, 0x14e);
    if ((flags14e & 0x40000) != 0) return;
    if (entities.category(e) == 2) {
        if (entities.i32(e, 0xca) == 0) {
            entities.set_i32(e, 8, 20);
            entities.set_i32(e, 0x4a, 0);
            return;
        }
        if (entities.i32(e, 0x4a) != 0 && entities.i32(e, 0xba) == 0 && entities.i32(e, 0xbe) == 0
            && entities.i32(e, 0xc2) == 0 && entities.i32(e, 0xc6) == 0) {
            entities.set_i32(e, 8, 21);
            entities.set_i32(e, 0x4a, 0);
            set_order_mode(e, 0);
        }
    }
    if (entities.i32(e, 0xca) != 0) {
        uint16_t st = entities.u16(e, 0x1ec);
        if (st < 4) {
            static constexpr std::array<int32_t, 4> kMasks = {0, 0x10, 0x08, 0x38};
            entities.set_i32(e, 0x14e, (flags14e & ~0x38) | kMasks[st]);
        }
        if (frame % 16 == e % 16) {
            int32_t c = entities.category(e), o = entities.i32(e, 0x4a), standing = entities.i32(e, 0x17e);
            if (!(c == 2 && o == 0) && !((entities.flags(e) & 0x20) != 0 && !(c == 1 && type == 9)) && o <= 4
                && (entities.i32(e, 0x14e) & 0xc008) == 0 && entities.mode(e) == 0 && (entities.u8(e, 0x48) & 0x14) == 0
                && (standing == 5 || standing == 0)) {
                auto t_opt = auto_engage_target(e);
                if (!t_opt) return;
                int32_t t = *t_opt;
                if (t != 0 && t != entities.i32(e, 0xb6)) {
                    if (auto sit = shared_unit_lists.find(e); sit != shared_unit_lists.end() && !sit->second.empty()) {
                        std::vector<int32_t> alive;
                        for (int32_t sm : sit->second) {
                            int32_t mm = entities.mode(sm);
                            if (mm != 6 && mm != 7) alive.push_back(sm);
                        }
                        if (alive.empty()) shared_unit_lists.erase(sit);
                        else sit->second = alive;
                        for (int32_t sm : alive) retaliate(sm, t, 0);
                    } else if (entities.i32(e, 0xae) != 0) {
                        diagnostics.emplace_back(0x420f60, e);
                        return;
                    }
                    retaliate(e, t, 0);
                }
            }
        }
        if ((type == 0x3b || type == 0x51) && (entities.flags(e) & 0x200000) == 0) entities.set_i32(e, 0xea, 3);
        if ((entities.i32(e, 0x14e) & 0x2000) != 0) {
            bool has_req = std::any_of(pending_requests.requests.begin(), pending_requests.requests.end(),
                [e](const PathRequest& r) { return r.entity == (e & 0xffff); });
            if (!has_req) entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x2000);
        }
        if ((entities.flags(e) & 0x400) != 0) {
            if (run_unit_callback(e)) return;
        }
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x40);
        int32_t o7 = entities.i32(e, 0x4a);
        if (o7 >= 1 && o7 <= 8 && (entities.flags(e) & 2) != 0 && entities.category(e) == 1) {
            int32_t item = occupant(7, entities.x(e), entities.y(e));
            if (item != 0 && (entities.flags(e) & 0x200000) == 0 && (entities.flags(item) & 0x40000000) == 0
                && (side_flags(o7) & 2) == 0) {
                pick_up_item(e, item);
            }
        }
        if (type == 5) steal_cargo(e);
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x2000);
        if ((entities.flags(e) & 0x200000) == 0 && tables.exe->i32(0x4bc544u + 184u * static_cast<uint32_t>(type)) != 0) {
            int32_t dist = ionic_brakus_distance(e);
            if (dist <= 5) {
                entities.set_i32(e, 0x56, entities.flags(e) | 0x2000);
                if (entities.i32(e, 0x10) == 0) entities.set_i32(e, 0x10, 9);
                if (dist <= 2) {
                    entities.set_i8(e, 0x17c, entities.i8(e, 0x17d));
                    stop_unit(e);
                    return;
                }
                entities.set_i8(e, 0x17c, static_cast<int8_t>(-(entities.i32(e, 0x136) / 2)));
            }
        }
        int32_t so = entities.i32(e, 0x4a), sf = side_flags(so);
        if (so >= 1 && so <= 8 && (sf & 0x10000000) != 0) entities.set_i8(e, 0x17c, static_cast<int8_t>(entities.i8(e, 0x17c) + 6));
        if (so != 0 && (sf & 0x80) != 0 && cargo_resource_value(e) > 0) entities.set_i8(e, 0x17c, static_cast<int8_t>(entities.i8(e, 0x17c) - 2));
        if (so != 0 && (sf & 0x100) != 0 && entity_capacity(e) > 0) entities.set_i8(e, 0x17c, static_cast<int8_t>(entities.i8(e, 0x17c) - 2));
        if ((entities.i32(e, 0x5a) & 0x10000) != 0) {
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x10000);
            end_fighting(e);
        }
        int32_t x = entities.x(e), y = entities.y(e);
        if ((entities.flags(e) & 0x200000) == 0 && entities.mode(e) != 0xad && (entities.i16(e, 0x48) & 1) == 0
            && (entities.i32(e, 0x14e) & 0x4000000) == 0) {
            int32_t s = scenery(y * 128 + x), tf = tables.unit_flags(type);
            int32_t speed = entities.i8(e, 0x17c);
            if (s >= 0 && s < 9) { if (tf == 1) speed -= 2; else if (tf == 4) speed += 1; }
            else if ((s >= 9 && s < 0x3c) || (s >= 0x5a && s <= 0x5c) || (s >= 0x3e8 && s != 0x55a)) { if (tf == 1) speed -= 1; else if (tf == 2) speed -= 2; }
            else { if (tf == 2) speed -= 1; else if (tf == 4) speed -= 2; }
            int32_t o6 = occupant(6, x, y), t6 = entities.type(o6);
            if (t6 == 0x10 && entities.i32(o6, 0x4a) != entities.i32(e, 0x4a)) {
                if (entities.i32(o6, 8) == 0x10) {
                    barrel_explosion(o6);
                    if (entities.mode(e) == 6 || entities.mode(e) == 7) return;
                }
            } else if (t6 == 0x1e) {
                entities.set_i8(e, 0x17c, static_cast<int8_t>(speed));
                if (object_contact(o6, e, frame)) return;
                speed = entities.i8(e, 0x17c);
            } else if (t6 == 0x20 || t6 == 0x1f) {
                if (tf == 1) speed += 1; else if (tf == 2) speed += 3; else if (tf == 4) speed -= 3;
            }
            entities.set_i8(e, 0x17c, static_cast<int8_t>(speed));
            regenerate(e);
            if (type == 0x50) heal_passengers(e);
        }
        if ((entities.flags(e) & 0x20) == 0) {
            if (terrain_class(x, y) == 2) {
                int32_t q = occupant(5, x, y);
                bool crossing = occupant(4, x, y) != 0 || (q != 0 && entities.i32(q, 8) != 0);
                if ((tables.unit_flags(type) & 0x28) == 0 && !crossing && (entities.flags(e) & 0x200000) == 0 && entities.mode(e) != 0xad) {
                    if (entities.category(e) == 1) kill_unit(e, true);
                    else if (entities.category(e) == 2) destroy_vehicle(e, 0);
                    set_order_mode(e, 6);
                    entities.set_i16(e, 0x1e2, 0x29a);
                }
            }
            if (entities.i32(e, 0x4a) == local_player) {
                int32_t a = entities.i16(e, 0x48) & 2;
                if (a != 0 || entities.i32(e, 0x116) >= 2) {
                    int32_t filter = (a == 0 && entities.i32(e, 0x116) < 3) ? 0x1082 : 0x10c2;
                    if (auto found = area_search(x, y, 6, filter, 6, entities.i32(e, 0x4a), false)) {
                        for (int32_t k : *found) {
                            if (entities.i32(k, 0x10) < 9 && (entities.i32(k, 8) == 0x10 || entities.i32(k, 8) == 0x11)) {
                                entities.set_i32(k, 0x10, 9);
                            }
                        }
                    }
                }
            }
        }
        for (int32_t bit : {0x10000000, 0x20000000, 0x40000000, static_cast<int32_t>(0x80000000u)}) {
            if ((entities.i32(e, 0x5a) & bit) != 0) {
                entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~bit);
                owner_power_expired(e, bit);
            }
        }
    }
    if ((entities.i16(e, 0x48) & 0x200) != 0) {
        entities.set_i32(e, 0xea, (entities.i32(e, 0xea) + 1) % 8);
        set_order_mode(e, 0);
    }
    if ((entities.i32(e, 0x5a) & 0x20000) != 0) {
        if (type == 0x1d && entities.category(e) == 1) area_damage(Cell(entities.x(e), entities.y(e)), e, 0);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x20000);
        entities.set_i16(e, 0x48, static_cast<int16_t>(entities.i16(e, 0x48) & 0xfbff));
        kill_unit(e, true);
        return;
    }
    if ((entities.i32(e, 0x5a) & 0x40) != 0) {
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x44);
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x400);
        release_rally(e);
    }
    if ((entities.i32(e, 0x14e) & 0x400) != 0) {
        animate(e); animated_this_frame = true; rally(e);
    }
    if (entities.i8(e, 0x17c) <= 2) entities.set_i8(e, 0x17c, 2);
    if (entities.i8(e, 0x17d) != entities.i8(e, 0x17c)) rescale_phase(e);
    int32_t m = entities.mode(e);
    if (m == 0xab || m == 0xac) {
        int32_t v = entities.i32(e, 0xea);
        if (v == (entities.category(e) == 2 ? 3 : 1)) { animate(e); animated_this_frame = true; return; }
        entities.set_i32(e, 0xea, (v != 0 && v <= 5) ? ((v + 7) % 8) : ((v + 1) % 8));
        return;
    }
    if (m == 0xae || m == 0xaf) { animate(e); animated_this_frame = true; return; }
    bool has = (entities.flags(e) & 2) != 0;
    if (!has || entities.i32(e, 0xc) == 0) {
        if ((m >= 1 && m <= 5) || (m == 0xad && (entities.flags(e) & 0x80) != 0)) {
            attack(e);
            if (entities.mode(e) == 6 || entities.mode(e) == 7) return;
        } else if (m == 10 && !approach_vehicle(e)) {
            diagnostics.emplace_back(0x434030, e);
            return;
        }
    }
    if (entities.i32(e, 0x17e) == 17 && m == 12) {
        if (has) {
            if ((entities.i32(e, 0x5a) & 4) == 0) step_unit(e);
        } else if (((e ^ frame) & 3) == 0 && (entities.i32(e, 0x14e) & 0x2000) == 0) {
            idle_unit(e);
        }
        return;
    }
    if (entities.i32(e, 0x17e) != 0) { standing_order(e, frame); return; }
    if ((entities.flags(e) & 2) != 0) {
        if ((entities.i32(e, 0x5a) & 4) == 0) {
            if (tables.unit_class(type) == 2) step_large_unit(e);
            else step_unit(e);
            return;
        }
        if ((entities.flags(e) & 0x200000) == 0) return;
        animate(e); animated_this_frame = true;
        return;
    }
    if (((e ^ frame) & 3) == 0) { idle_unit(e); return; }
    if ((entities.flags(e) & 0x200000) == 0) return;
    if (m >= 1 && m <= 5) return;
    animate(e); animated_this_frame = true;
}

void MovementWorld::movement_frame(int32_t frame) {
    if (records_world_draws) world_draws.clear();
    drawn_beams.clear();
    ambient_sound_mask = 0;
    status_tick();
    int32_t e = live_entity_head;
    while (e != 0) {
        int32_t next = entities.i32(e, 0x96);
        int32_t hit = entities.i32(e, 0x10);
        if (hit != 0) {
            int32_t nh = hit + 1;
            entities.set_i32(e, 0x10, (nh == 5 || nh == 9 || nh == 13) ? 0 : nh);
        }
        int32_t cat = entities.category(e);
        if (cat == 6) {
            if (entities.type(e) == 0x12) detector_frame(e);
            if (entities.category(e) == 6 && (entities.flags(e) & 0x20) == 0) queue_timed_object_draw(e);
        } else if (cat == 3) {
            building_frame(e);
            emit_ambient_sound(e);
            if (entities.category(e) == 3 && (entities.flags(e) & 0x20) == 0) queue_world_draw(3, e);
        } else if (cat == 7) {
            item_frame(e);
        } else if (cat == 8) {
            effect_frame(e);
            if (entities.category(e) == 8 && (entities.flags(e) & 0x20) == 0) queue_world_draw(8, e);
        } else if (cat == 4 || cat == 5) {
            if ((entities.flags(e) & 0x20) == 0) queue_world_draw(cat, e);
        } else if (cat == 1 || cat == 2) {
            static constexpr std::array<std::pair<size_t, int32_t>, 7> kRandFields = {{
                {0x20e, 2}, {0x20f, 2}, {0x210, 3}, {0x211, 3}, {0x212, 2}, {0x213, 2}, {0x214, 50}
            }};
            for (auto [off, div] : kRandFields) entities.set_i8(e, off, static_cast<int8_t>(rand_next() % div));
            if (entities.i32(e, 0x4a) == 10) capture_scan(e, false);
            if (death_script == 9 && entities.type(e) == 0x1f && entities.i32(e, 0x4a) == 2 && (entities.u8(e, 0x48) & 0x10) != 0) {
                mission_flag_5ea0 = 1;
            }
            update_unit(e, frame);
            emit_ambient_sound(e);
            int32_t post_cat = entities.category(e);
            if ((post_cat == 1 || post_cat == 2) && (entities.flags(e) & 0x20) == 0 &&
                !(post_cat == 1 && entities.mode(e) == 0xad)) {
                queue_world_draw(post_cat, e);
            }
        }
        e = next;
    }
    if (records_world_draws) flush_world_hits();
    flush_ambient_sounds();
    shot_frame();
    computer_players_frame();
    PathQueue queue = pending_requests;
    path_pass(queue);
    pending_requests = std::move(queue);
}

} // namespace ww2
