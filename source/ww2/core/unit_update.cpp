#include "core/world.hpp"

#include <algorithm>
#include <array>

namespace ww2 {

namespace {

struct SearchTableEntry {
    int32_t radius;
    uint32_t table;
    int32_t count;
};

constexpr std::array<SearchTableEntry, 10> kSearchTables = {{
    {0, 0x4b71bcu, 1}, {1, 0x4b71c0u, 4}, {2, 0x4b71d0u, 0xd}, {3, 0x4b7208u, 0x25}, {4, 0x4b72a0u, 0x49},
    {5, 0x4b73c8u, 0x5d}, {6, 0x4b7540u, 0x6f}, {7, 0x4b7700u, 0xb5}, {0x32, 0x4b79d8u, 0x13}, {0x3c, 0x4b7a28u, 0x26},
}};

} // namespace

bool MovementWorld::search_accepts(int32_t o, int32_t filter, int32_t owner) const {
    bool any_mode = (filter & 0x1000) != 0;
    int32_t acc = any_mode ? 0 : 1;
    auto combine = [&](int32_t v) { acc = any_mode ? (acc | v) : (acc & v); };
    int32_t type = entities.type(o);
    uint32_t d = 0x4bc4d0u + 184u * static_cast<uint32_t>(type);
    const auto* img = tables.exe;
    if ((filter & 0x40) != 0) combine(type == 0x10 ? 1 : 0);
    if ((filter & 0x80) != 0) combine(type == 0x11 ? 1 : 0);
    if ((filter & 2) != 0) {
        int32_t other = entities.i32(o, 0x4a);
        acc &= (other != owner && other < 9) ? 1 : 0;
    }
    if ((filter & 1) != 0) acc &= (entities.i32(o, 0x4a) == owner) ? 1 : 0;
    if ((filter & 0x20) != 0) combine((img->byte(d + 0xb6) & 0x20) == 0 ? 1 : 0);
    if ((filter & 4) != 0) combine(img->i32(d + 8) & 7);
    if ((filter & 8) != 0) combine(entities.flags(o) & 0x200000);
    if ((filter & 0x10) != 0) combine(entities.i32(o, 0x14e) & 4);
    return acc != 0;
}

std::optional<std::vector<int32_t>> MovementWorld::area_search(int32_t x, int32_t y, int32_t radius, int32_t filter, int32_t category, int32_t owner, bool stop) const {
    uint32_t table = 0;
    int32_t count = -1;
    for (const auto& st : kSearchTables) {
        if (st.radius == radius) { table = st.table; count = st.count; break; }
    }
    if (count < 0) return std::nullopt;
    std::vector<int32_t> found;
    const auto* img = tables.exe;
    auto clamp = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    int32_t k = 0;
    while (k < count) {
        int32_t cx = clamp(x + img->i16(table + 4u * static_cast<uint32_t>(k)));
        int32_t cy = clamp(y + img->i16(table + 4u * static_cast<uint32_t>(k) + 2u));
        int32_t o = occupant(category, cx, cy);
        if (o != 0) {
            if (search_accepts(o, filter, owner)) {
                found.push_back(o);
                if (stop) k = count;
            }
            if (found.size() >= 0x32) return found;
        }
        ++k;
    }
    return found;
}

int32_t MovementWorld::stealth_level(int32_t e) const {
    int32_t v = entities.i32(e, 0x126);
    if (v == 5) return 5;
    int32_t f = entities.i32(e, 0x14e);
    if ((f & 5) != 0) v = wrap_add(v, 1);
    if ((f & 0x1000000) != 0) v = 1;
    if ((entities.i8(e, 0x48) & 4) != 0) v = 3;
    return std::min<int32_t>(v, 4);
}

bool MovementWorld::can_engage(int32_t e, int32_t c, bool check) const {
    int32_t ec = entities.category(e), cc = entities.category(c);
    if ((entities.flags(e) & 0x20) != 0 && !(ec == 1 && entities.type(e) == 9) && !(ec == 2 && entities.type(e) == 0x1a)) return false;
    if ((entities.flags(c) & 0x20) != 0 && !(cc == 1 && entities.type(c) == 9)) return false;
    int32_t cm = entities.mode(c);
    if (cm >= 0xad && cm <= 0xaf) return false;
    if (cc == 3 && entities.type(c) == 0x28) return false;
    int32_t eo = entities.i32(e, 0x4a), co = entities.i32(c, 0x4a);
    if (!alliances_ignored && eo >= 1 && eo <= 8 && co >= 1 && co <= 8
        && ((players.i32(eo, 0x2a6) >> (co - 1)) & 1) != 0) {
        return false;
    }
    if (co > 8 && co != 0xb) return false;
    switch (cc) {
        case 1:
            if (check && (entities.flags(c) & 0x800) == 0) {
                int32_t lvl = stealth_level(c);
                if (entities.i32(e, 0x116) > 0 && stealth_level(e) >= lvl) lvl = 0;
                if (lvl >= 5) return false;
            }
            return cm != 6 && cm != 7;
        case 2:
            return entities.i32(c, 0xca) != 0;
        case 3:
            return entities.type(c) == 0x2b || entities.i32(c, 0xca) != 0;
        default:
            return cc != 7;
    }
}

int32_t MovementWorld::engage_candidate(int32_t e, int32_t head, int32_t x, int32_t y) const {
    int32_t c = head, steps = 0;
    int32_t owner = entities.i32(e, 0x4a);
    while (c != 0 && steps < 2048) {
        ++steps;
        int32_t co = entities.i32(c, 0x4a);
        bool allied = owner != 0 && co >= 1 && ((players.i32(owner, 0x2a6) >> ((co - 1) & 31)) & 1) != 0;
        if (c != e && co <= 4 && co != 0 && co != owner && !allied) {
            int32_t cat = entities.category(c);
            bool alive = false;
            if (cat == 1) alive = (entities.mode(c) != 6 && entities.mode(c) != 7);
            else if (cat == 2) alive = true;
            else if (cat == 3) alive = entities.i32(c, 0xca) > 0;
            if (alive && can_engage(e, c, true)) {
                int32_t cf = side_flags(co);
                if ((cf & 1) != 0 || co == 10 || co == 9) return c;
                if (owner != 0) {
                    int32_t of = side_flags(owner);
                    if ((of & 1) != 0 || owner == 10 || owner == 9) return c;
                }
            }
        }
        c = entities.next_occupant(c, x, y);
    }
    return 0;
}

std::optional<int32_t> MovementWorld::auto_engage_target(int32_t e) {
    int32_t cat = entities.category(e);
    int32_t range = stat_f6(e);
    if (cat == 1 && entities.type(e) == 0x2e) range = tables.exe->i32(0x4be614);
    int32_t owner = entities.i32(e, 0x4a);
    if (cat == 2 && owner == 0) return 0;
    if (cat != 2 && owner == 0 && entities.i16(e, 0x1ec) == 2) return 0;
    if ((entities.u8(e, 0x48) & 0x80) != 0) return 0;
    auto clamp = [](int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); };
    int32_t x = entities.x(e) - 1, y = entities.y(e) - 1, side = 2;
    int32_t limit = 2 * std::min<int32_t>(range, 128);
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> kDirs = {{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
    while (side <= limit) {
        for (auto [dx, dy] : kDirs) {
            for (int32_t i = 0; i < side; ++i) {
                int32_t cx = clamp(x), cy = clamp(y);
                int32_t head = occupants[static_cast<size_t>(cy * 128 + cx)];
                if (head != 0 && entities.i32(head, 0x4a) != owner) {
                    int32_t t = engage_candidate(e, head, cx, cy);
                    if (t != 0) return t;
                }
                x += dx;
                y += dy;
            }
        }
        side += 2;
        --x;
        --y;
    }
    return 0;
}

void MovementWorld::steal_cargo(int32_t e) {
    int32_t last = cargo_slot_count(e) - 1;
    int32_t free_slot = 0;
    for (int32_t i = 0; i <= last; ++i) {
        if (entities.i32(e, 0xba + 4 * size_t(i)) == 0) { free_slot = i + 1; break; }
    }
    if (free_slot == 0) return;
    int32_t x = entities.x(e), y = entities.y(e);
    for (int32_t cx = x - 1; cx <= x + 1; ++cx) {
        for (int32_t cy = y - 1; cy <= y + 1; ++cy) {
            int32_t o = occupant(1, cx, cy);
            if (o == 0 || entities.i32(o, 0x4a) == entities.i32(e, 0x4a)) continue;
            int32_t m = cargo_slot_count(o) - 1;
            for (int32_t j = 0; j <= m; ++j) {
                int32_t s = entities.i32(o, 0xba + 4 * size_t(j));
                if (s == 0) continue;
                entities.set_i32(e, 0xb6 + 4 * size_t(free_slot), s);
                entities.set_i32(o, 0xba + 4 * size_t(j), 0);
                recalculate_carrier_stats(o);
                int32_t side = entities.i32(o, 0x4a);
                if (entities.type(s) == 0xa && side > 0 && side < 13) {
                    if (alternate_resource_rules) players.add_i32(side, 0x2fe, cargo_resource_value(o));
                    else if (cargo_resource_value(o) > 0) players.add_i32(side, 0x2fe, 1);
                }
                return;
            }
        }
    }
}

void MovementWorld::heal_refresh(int32_t e, bool selected) {
    if (selected) selection.refresh_flags |= 4;
    if (players.i32(local_player, 0x37e) == e) selection.refresh_flags |= 1;
}

void MovementWorld::regenerate(int32_t e) {
    if (entity_value(e) <= entities.i32(e, 0xca)) return;
    int32_t b = occupant(3, entities.x(e), entities.y(e));
    if (tables.exe->i32(0x4ca5c8u + 110u * static_cast<uint32_t>(entities.type(b)) + 0x5eu) == entities.category(e)) {
        heal_refresh(e, (entities.flags(e) & 1) != 0);
        entities.set_i32(e, 0xca, entities.i32(e, 0xca) + 1);
    } else if ((entities.u8(e, 0x48) & 0x20) != 0 || (entities.i32(e, 0x14e) & 0x800000) != 0) {
        if ((entities.i32(e, 0x5a) & 0x2000) != 0) {
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x2000);
            entities.set_i32(e, 0xca, entities.i32(e, 0xca) + 1);
            heal_refresh(e, (entities.flags(e) & 1) != 0);
        }
        if (status_index(e, 0xd) == 0) add_status(e + 0x800, reload_time(e, 2), 0xd);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x2000);
    }
}

void MovementWorld::heal_passengers(int32_t e) {
    int32_t last = cargo_slot_count(e) - 1;
    for (int32_t i = 0; i <= last; ++i) {
        int32_t p = entities.i32(e, 0xba + 4 * size_t(i));
        if (p == 0) continue;
        if (entities.category(p) == 1 && entity_value(p) > entities.i32(p, 0xca) && (entities.i32(p, 0x5a) & 0x2000) != 0) {
            entities.set_i32(p, 0xca, entities.i32(p, 0xca) + 1);
            if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
        }
        if (status_index(p, 0xd) == 0) add_status(p + 0x800, reload_time(p, 2), 0xd);
        entities.set_i32(p, 0x5a, entities.i32(p, 0x5a) & ~0x2000);
    }
}

void MovementWorld::rally(int32_t e) {
    int32_t r = 2 * tables.exe->i32(0x4bc5c8);
    int32_t target = entities.i32(e, 0xb6);
    int32_t x = entities.x(e), y = entities.y(e);
    if (y - r > y + r) return;
    for (int32_t cy = y - r; cy <= y + r; ++cy) {
        if (cy < 0 || cy >= kHeight) continue;
        for (int32_t cx = x - r; cx <= x + r; ++cx) {
            if (cx < 0 || cx >= kWidth) continue;
            int32_t u = occupant(1, cx, cy);
            if (u == 0 || entities.type(u) != 0 || entities.mode(u) != 0) continue;
            remove_status(u, -1);
            set_order_mode(u, 1);
            entities.set_i32(u, 0xb6, target);
        }
    }
}

void MovementWorld::release_rally(int32_t e) {
    int32_t target = entities.i32(e, 0xb6);
    int32_t c = live_entity_head;
    while (c != 0) {
        if (entities.category(c) == 1 && entities.type(c) == 0 && entities.mode(c) == 1 && entities.i32(c, 0xb6) == target) {
            cancel_target_order(c, 2);
        }
        c = entities.i32(c, 0x96);
    }
    entities.set_i32(e, 0xb6, 0);
}

void MovementWorld::pick_up_item(int32_t e, int32_t item) {
    if ((entities.flags(item) & 0x20) != 0) return;
    entities.set_i32(item, 0, entities.i32(item, 8));
    int32_t type = entities.type(item);
    if (type == 0xe && entities.mode(e) == 0xb) return;
    int32_t qty = entities.i32(item, 0x62);
    if ((qty <= 0 || qty > 3) && type == 1) entities.set_i32(item, 0x62, 3);
    int32_t last = cargo_slot_count(e) - 1;
    int32_t slot = -1;
    for (int32_t i = 0; i <= last; ++i) {
        if (entities.i32(e, 0xba + 4 * size_t(i)) == 0) { slot = i; break; }
    }
    if (slot < 0) return;
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    if (on_sound_cue) on_sound_cue(SoundPlayCue{static_cast<int32_t>(0x800200fdu), false});
    int32_t owner = entities.i32(e, 0x4a);
    if (entities.i32(e, 0x106) <= 0 && type >= 4 && type <= 7 && owner == local_player) {
        if (on_movement_notice) on_movement_notice(0x800006bfu, 160);
    }
    bool clamp_cnt = true;
    if (type == 0xa) {
        if (alternate_resource_rules && owner != 0) {
            if (owner > 0 && owner < 13) players.add_i32(owner, 0x2fe, -cargo_resource_value(e));
        } else if (cargo_resource_value(e) > 0) {
            if (owner == 0) clamp_cnt = false;
            else if (owner > 0 && owner < 13) players.add_i32(owner, 0x2fe, -1);
        }
    }
    if (clamp_cnt && owner > 0 && owner < 13 && players.i32(owner, 0x2fe) < 0) {
        players.set_i32(owner, 0x2fe, 0);
    }
    entities.set_i32(e, 0xba + 4 * size_t(slot), item);
    remove_occupant(item, entities.x(item), entities.y(item));
    entities.set_i32(item, 0x56, entities.flags(item) | 0x20);
    recalculate_carrier_stats(e);
}

void MovementWorld::raid_arrival(int32_t e) {
    int32_t target = entities.i32(e, 0xb6);
    bool near = covers_neighborhood(target, entities.x(e), entities.y(e));
    int32_t amount = rand_next() % 100 + 100;
    int32_t owner = entities.i32(target, 0x4a);
    if (near && owner != 0) {
        int32_t bal = players.i32(owner, 0x2f2);
        if (amount >= bal) amount = bal;
        players.set_i32(owner, 0x2f2, wrap_sub(bal, amount));
        selection.refresh_flags |= 1;
        int32_t item = make_item(0xe, amount, Cell(0, 0)).value_or(0);
        entities.set_i32(item, 0x56, entities.flags(item) | 0x20);
        entities.set_i32(e, 0xba, item);
        if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    }
    return_home(e);
}

void MovementWorld::return_home(int32_t e) {
    Cell home(entities.i16(e, 0xde), entities.i16(e, 0xe0));
    entities.set_i16(e, 0xe2, static_cast<int16_t>(home.x));
    entities.set_i16(e, 0xe4, static_cast<int16_t>(home.y));
    entities.set_i32(e, 0xb6, 0);
    set_order_mode(e, 0x81);
    PathQueue queue = pending_requests;
    int32_t res = route_or_queue(e, Cell(entities.x(e), entities.y(e)), home, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (res != 0) path_set(e);
}

bool MovementWorld::building_under(int32_t unit_class, int32_t x, int32_t y) const {
    const int32_t count = (unit_class == 2) ? 4 : 1;
    const std::array<std::pair<int32_t, int32_t>, 4> cells = {{{x, y}, {x + 1, y}, {x, y + 1}, {x + 1, y + 1}}};
    for (int32_t i = 0; i < count; ++i) {
        int32_t b = occupant(3, cells[static_cast<size_t>(i)].first, cells[static_cast<size_t>(i)].second);
        if (b != 0 && tables.building_kind(entities.type(b)) != 2) return true;
    }
    return false;
}

void MovementWorld::clear_selection_mark() {
    int32_t id = selection.head & 0xffff;
    int32_t found = 0;
    while (id != 0) {
        if ((entities.flags(id) & 4) != 0) { found = id; break; }
        id = entities.u16(id, 0x86);
    }
    if (found == 0 && selection.head != 0 && entities.i32(selection.head, 0x4a) == local_player) {
        found = selection.head & 0xffff;
    }
    if (found != 0) entities.set_i32(found, 0x56, entities.flags(found) & ~4);
    command_bar_reset_display();
    selection.refresh_flags |= 0xf;
}

void MovementWorld::landing_arrival(int32_t e) {
    int32_t x = entities.x(e), y = entities.y(e);
    if (!step_passable_for_arrival(e, Cell(x, y)) || building_under(tables.unit_class(entities.type(e)), x, y)) return;
    stop_unit(e);
    deliver(e, std::nullopt, PathHandler::Replace);
    set_order_mode(e, 0xaf);
    entities.set_i32(e, 8, 4);
    clear_selection_mark();
    entities.set_i32(e, 0x56, entities.flags(e) & ~4);
}

} // namespace ww2
