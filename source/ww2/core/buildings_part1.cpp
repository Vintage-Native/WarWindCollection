#include "world.hpp"

#include <algorithm>
#include <cmath>

namespace ww2 {

// ===== Creation =====

int32_t MovementWorld::unit_sprite(int32_t id) {
    int32_t table = (boarding_sprite(id, entities.int32(id, 0x4a)) != 0) ? 0x4c5f90 : 0x4c5f80;
    return tables.executable.int32(table + 4 * wall_sprite_option) + entities.type(id);
}

void MovementWorld::append_to_side_list(int32_t id, int32_t side, int32_t head, int32_t previous) {
    if (players.int32(side, head) != 0) {
        int32_t tail = players.int32(side, head + 4);
        entities.set_int32(tail, previous + 4, id);
        entities.set_int32(id, previous, tail);
        entities.set_int32(id, previous + 4, 0);
    } else {
        players.set_int32(side, head, id);
    }
    players.set_int32(side, head + 4, id);
}

std::optional<int32_t> MovementWorld::create_unit(int32_t type, int32_t category, int32_t quantity,
                                                  int32_t x, int32_t y, int32_t facing, int32_t owner) {
    auto id_opt = spawn_entity(type, category, quantity);
    if (!id_opt) {
        if (local_player == owner && on_movement_notice) on_movement_notice(0x80000431, 160);
        return std::nullopt;
    }
    int32_t id = *id_opt;
    const ExecutableImage& image = tables.executable;
    int32_t d = 0x4bc4d0 + 0xb8 * type;
    entities.set_int32(id, 0xca, 1);
    last_created_unit = id;
    if (type >= 0x2d && type <= 0x2e) entities.set_int32(id, 0x4a, owner);
    entities.set_int32(id, 0x52, unit_sprite(id));
    entities.set_int16(id, 0x4e, x);
    entities.set_int16(id, 0x50, y);
    if (image.int32(d + 0xac) == 1) {
        insert_occupant(id, x, y);
    } else {
        insert_occupant(id, x, y);
        insert_occupant(id, x, y + 1);
        insert_occupant(id, x + 1, y);
        insert_occupant(id, x + 1, y + 1);
    }
    entities.set_int32(id, 0xea, facing);
    entities.set_int32(id, 0x4a, category == 1 ? owner : 0);
    set_order_mode(id, 0);
    entities.set_int32(id, 0x14e, 0);
    entities.set_int32(id, 0x1e4, 0);
    entities.set_int32(id, 0xb6, 0);
    entities.set_int32(id, 0x136, image.int32(d + 0xc));
    entities.set_int32(id, 0xf2, image.int32(d + 0x44));
    entities.set_int32(id, 0xf6, image.int32(d + 0x40));
    entities.set_int32(id, 0xfa, image.int32(d + 0x2c));
    entities.set_int32(id, 0x202, entity_capacity(id));
    entities.set_int32(id, 0x206, cargo_resource_value(id));
    for (int32_t i = 0; i < 0x30; ++i) entities.set_int8(id, 0x102 + i, image.byte(d + 0x7c + i));
    entities.set_int32(id, 0xfe, image.int32(d + 0x28));
    entities.set_int16(id, 0x1ec, image.int16(d + 0xb4));
    entities.set_int16(id, 0xde, width);
    entities.set_int16(id, 0xe0, height);
    if (alternate_resource_rules && owner > 0) {
        if (owner < PlayerTable::kCount) players.set_int32(owner, 0x2fe, wrap_add(players.int32(owner, 0x2fe), cargo_resource_value(id)));
    } else if (cargo_resource_value(id) > 0 && owner > 0) {
        if (owner < PlayerTable::kCount) players.set_int32(owner, 0x2fe, wrap_add(players.int32(owner, 0x2fe), 1));
    }
    if (entities.int32(id, 0x4a) != 0) {
        players.set_int32(owner, 0x312, wrap_add(players.int32(owner, 0x312), entity_capacity(id)));
    }
    entities.set_int32(id, 0xe6, image.int32(d + 0x48));
    int32_t flags = (owner > 0 && owner < PlayerTable::kCount) ? players.int32(owner, 0x32e) : 0;
    bool visible = (owner == local_player) || (owner > 0 && (flags & 2) != 0 && network_game_active) || session_mode == 0;
    entities.set_int32(id, 0x56, visible ? (entities.flags(id) | static_cast<int32_t>(0x80000000u)) : (entities.flags(id) & 0x7fffffff));
    if (owner != 0) {
        if ((flags & 8) != 0) entities.set_int32(id, 0x52, unit_sprite(id));
        if (owner > 0) {
            int32_t cnt = 0x106 + 4 * type;
            players.set_int32(owner, cnt, wrap_add(players.int32(owner, cnt), 1));
            int32_t tail = players.int32(owner, 0x386);
            players.set_int32(owner, 0x386, id);
            entities.set_int32(tail, 0x6e, id);
            entities.set_int32(id, 0x6a, tail);
        }
    }
    entities.set_int32(id, 0x6e, 0);
    if (owner > 0 && players.int32(owner, 0x382) == 0) players.set_int32(owner, 0x382, id);
    if (category == 1) {
        for (int32_t slot = 0; slot < 4; ++slot) entities.set_int32(id, 0xba + 4 * slot, 0);
        if (owner > 0) append_to_side_list(id, owner, 0x39a, 0x72);
        if (type < 0x68 && owner > 0) append_to_side_list(id, owner, 0x3a2 + 8 * type, 0x7a);
    } else if (owner > 0) {
        append_to_side_list(id, owner, 0x38a, 0x72);
    }
    return id;
}

int32_t MovementWorld::summon_type_for_mode(int32_t mode) {
    switch (mode) {
    case 0x59: return 0x2b; case 0x5a: return 0x2c; case 0x5b: return 0x2d; case 0x5c: return 0x2e;
    case 0x5d: return 0x3a; case 0x5e: return 0x3b; case 0x5f: return 0x3c; case 0x61: return 0x1d; case 0x62: return 0x1c;
    case 0xe6: return 0x4e; case 0xe7: return 0x4f; case 0xe8: return 0x50; case 0xe9: return 0x51;
    case 0xea: return 0x52; case 0xeb: return 0x53; case 0xec: return 0x54; case 0xed: return 0x55;
    case 0xee: return 0x1a; case 0xef: return 0x1b;
    default: return -1;
    }
}

void MovementWorld::end_summon(int32_t e, bool row) {
    set_order_mode(e, 0);
    entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    if (!row) return;
    remove_status(e, 0xc);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x1000);
}

void MovementWorld::summon_arrival(int32_t e, int32_t type) {
    int32_t target = entities.int32(e, 0x62);
    int32_t x = static_cast<int16_t>(target % 128);
    int32_t y = static_cast<int16_t>(target / 128);
    int32_t dx = std::abs(x - entities.x(e)), dy = std::abs(y - entities.y(e));
    int32_t rx = 1, ry = 1;
    switch (entities.int32(e, 0xea)) {
    case 6: rx = 2; ry = 1; break;
    case 7: rx = 2; ry = 2; break;
    case 0: rx = 1; ry = 2; break;
    default: rx = 1; ry = 1; break;
    }
    if (dx > rx || dy > ry) { end_summon(e, false); return; }
    const ExecutableImage& image = tables.executable;
    int32_t owner = entities.int32(e, 0x4a), cost = 0x4c3ce8 + 20 * type;
    if (!pay(owner, image.int32(cost), 0, image.int32(cost + 4), image.int32(cost + 8))) {
        end_summon(e, true);
        return;
    }
    auto unit_opt = create_unit(type, image.int32(0x4bc4d0 + 0xb8 * type), 0, x, y, 4, owner);
    if (!unit_opt) {
        if (owner == local_player && on_movement_notice) on_movement_notice(0x80000431, 160);
        end_summon(e, true);
        return;
    }
    int32_t unit = *unit_opt;
    entities.set_int32(unit, 8, 0);
    if (owner != 0) {
        int32_t cnt = 0x106 + 4 * type;
        players.set_int32(owner, cnt, wrap_add(players.int32(owner, cnt), 1));
    }
    entities.set_int32(unit, 0x52, unit_sprite(unit));
    remove_status(e, 0xc);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x1000);
    int32_t time = std::max<int32_t>(1, scaled_timer(1) / 2);
    if (owner > 0 && owner < PlayerTable::kCount && (players.int32(owner, 0x32e) & 0x40000000) != 0) time /= 2;
    add_status(e, time, 0xc);
    entities.set_int32(e, 0xb6, unit);
    entities.set_int32(e, 0xea, Direction::choose(entities.x(e), entities.y(e), entities.x(unit), entities.y(unit)));
}

bool MovementWorld::add_health(int32_t e, int32_t delta) {
    int32_t maximum = tables.executable.int32(0x4bc4d0 + 0xb8 * entities.type(e) + 4);
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    int32_t hp = entities.int32(e, 0xca) + delta;
    if (hp <= 0) hp = 0;
    if (hp >= maximum) hp = maximum;
    entities.set_int32(e, 0xca, hp);
    if (entities.int32(e, 0x4a) != 0) entities.set_int32(e, 8, 0);
    return maximum == hp;
}

bool MovementWorld::covers_neighborhood(int32_t target, int32_t x, int32_t y) const {
    for (int32_t cy = y - 1; cy <= y + 1; ++cy) {
        if (cy < 0 || cy >= height) continue;
        for (int32_t cx = x - 1; cx <= x + 1; ++cx) {
            if (cx < 0 || cx >= width) continue;
            if (contains_target(target, Cell(cx, cy))) return true;
        }
    }
    return false;
}

void MovementWorld::summon_idle(int32_t e) {
    mark_fighting(e);
    if ((entities.int32(e, 0x5a) & 0x1000) == 0) return;
    int32_t unit = entities.int32(e, 0xb6);
    if (unit == 0) return;
    if (!covers_neighborhood(unit, entities.x(e), entities.y(e))) { end_summon(e, true); return; }
    if (entities.int32(unit, 0xca) == 0) entities.set_int32(unit, 8, 2);
    if (add_health(unit, 2)) { end_summon(e, true); return; }
    if (entities.int32(unit, 0x4a) != local_player) entities.set_int32(unit, 8, 0);
    remove_status(e, 0xc);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x1000);
    int32_t maximum = tables.executable.int32(0x4bc4d0 + 0xb8 * entities.type(unit) + 4);
    add_status(e, fast_repair ? 1 : std::max<int32_t>(1, (scaled_timer(1) / 2) / maximum), 0xc);
}

// ===== Production =====

int32_t MovementWorld::entity_faction(int32_t e) const {
    int32_t t = entities.type(e);
    if (entities.category(e) == 3) {
        if (t >= 0x28) return 0;
        if (t >= 0x1f) return 4;
        if (t >= 0x15) return 3;
        return t >= 0xa ? 2 : 1;
    }
    if (t <= 0x55) {
        if (t <= 0xb) return 0;
        if (t <= 0x1e) return 1;
        if (t <= 0x30) return 2;
        if (t <= 0x41) return 3;
        return 4;
    }
    if (t <= 0x5f) {
        switch (t) {
        case 0x57: case 0x58: case 0x5c: case 0x5d: return 1;
        case 0x59: case 0x5a: case 0x5e: case 0x5f: return 2;
        case 0x56: case 0x5b: return 3;
        default: return 0;
        }
    }
    return 0;
}

bool MovementWorld::is_building_campaign_restricted(int32_t type) const {
    if (type < 0) return false;
    if (type <= 9) {
        static constexpr int32_t kIdx[10] = {0x0d,0x0e,0x11,0x14,0x10,0x12,0x13,0x15,0x16,0x0f};
        size_t idx = static_cast<size_t>(kIdx[type]);
        return idx < restricted_race1.size() && restricted_race1[idx] != 0;
    }
    if (type <= 0x14) {
        static constexpr int32_t kIdx[11] = {0x0c,0x0d,0x10,0x13,0x0e,0x11,0x12,0x14,0x15,0x0f,0x16};
        size_t idx = static_cast<size_t>(kIdx[type - 0x0a]);
        return idx < restricted_race2.size() && restricted_race2[idx] != 0;
    }
    if (type <= 0x1e) {
        static constexpr int32_t kIdx[10] = {0x0a,0x0b,0x0e,0x0f,0x0c,0x11,0x10,0x12,0x13,0x0d};
        size_t idx = static_cast<size_t>(kIdx[type - 0x15]);
        return idx < restricted_race3.size() && restricted_race3[idx] != 0;
    }
    if (type <= 0x27) {
        static constexpr int32_t kIdx[9] = {0x08,0x09,0x0b,0x0c,0x0a,0x0d,0x0e,0x0f,0x10};
        size_t idx = static_cast<size_t>(kIdx[type - 0x1f]);
        return idx < restricted_race4.size() && restricted_race4[idx] != 0;
    }
    return false;
}

bool MovementWorld::is_unit_campaign_restricted(int32_t type) const {
    if (type <= 0x0b || type > 0x55) return false;
    if (type <= 0x1e) {
        if (type < 0x0e) return false;
        static constexpr int32_t kIdx[17] = {0x00,0x01,0x09,0x0a,0x02,0x03,0x07,0x08,0x0b,0x0c,0x04,0x05,0x17,0x18,0x19,0x1a,0x06};
        size_t idx = static_cast<size_t>(kIdx[type - 0x0e]);
        return idx < restricted_race1.size() && restricted_race1[idx] != 0;
    }
    if (type <= 0x30) {
        if (type < 0x21) return false;
        static constexpr int32_t kIdx[16] = {0x00,0x01,0x07,0x08,0x02,0x03,0x09,0x0a,0x05,0x06,0x17,0x18,0x19,0x1a,0x04,0x0b};
        size_t idx = static_cast<size_t>(kIdx[type - 0x21]);
        return idx < restricted_race2.size() && restricted_race2[idx] != 0;
    }
    if (type <= 0x41) {
        if (type < 0x34) return false;
        static constexpr int32_t kIdx[14] = {0x00,0x01,0x02,0x03,0x05,0x06,0x14,0x15,0x16,0x04,0x08,0x17,0x09,0x07};
        size_t idx = static_cast<size_t>(kIdx[type - 0x34]);
        return idx < restricted_race3.size() && restricted_race3[idx] != 0;
    }
    if (type < 0x46) return false;
    static constexpr int32_t kIdx[16] = {0x00,0x01,0x02,0x03,0x06,0x07,0x04,0x05,0x13,0x12,0x11,0x14,0x15,0x16,0x17,0x18};
    size_t idx = static_cast<size_t>(kIdx[type - 0x46]);
    return idx < restricted_race4.size() && restricted_race4[idx] != 0;
}

int32_t MovementWorld::unit_build_skill(int32_t e) const {
    int32_t base = entities.int32(e, 0x10a);
    if (base == -1) return -1;
    int32_t bonus = 0;
    for (int32_t i = 0; i < 4; ++i) {
        int32_t item = entities.int32(e, 0xba + 4 * i);
        if (entities.type(item) == 0xd && (entities.flags(item) & 0x2000000) != 0) bonus += 1;
    }
    return wrap_add(base, bonus);
}

int32_t MovementWorld::unit_tech_skill(int32_t e) const {
    int32_t base = entities.int32(e, 0x10e);
    if (base == -1) return -1;
    int32_t bonus = 0;
    if (entities.category(e) == 1) {
        for (int32_t i = 0; i < 4; ++i) {
            int32_t item = entities.int32(e, 0xba + 4 * i);
            if (entities.type(item) == 0xd) bonus += 1;
        }
    }
    return wrap_add(base, bonus);
}

int32_t MovementWorld::building_build_restrictions(int32_t side, int32_t building_type, int32_t worker) const {
    if (!order_costs_enforced || side == 0) return 0;
    if (is_building_campaign_restricted(building_type)) return -1;
    int32_t faction = entity_faction(worker);
    switch (faction) {
    case 1: if (!((building_type >= 0 && building_type < 10) || (building_type >= 0x39 && building_type < 0x4c))) return -1; break;
    case 2: if (!((building_type >= 10 && building_type < 21) || (building_type >= 0x4c && building_type < 0x5e))) return -1; break;
    case 3: if (!((building_type >= 21 && building_type < 31) || (building_type >= 0x5e && building_type < 0x6f))) return -1; break;
    case 4: if (!((building_type >= 31 && building_type < 40) || (building_type >= 0x6f && building_type < 0x83))) return -1; break;
    default: break;
    }
    if (building_type >= 45) return unit_summon_restrictions(side, building_type - 45, worker);
    const ExecutableImage& image = tables.executable;
    int32_t d = building_descriptor(building_type);
    int32_t mask = 0;
    if (image.int32(d + 0x18) > players.int32(side, 0x2f2)) mask |= 0x20000000;
    int32_t food_cost = image.int32(d + 0x1c);
    if (alternate_resource_rules) {
        if (food_cost > players.int32(side, 0x30a)) mask |= 0x40000000;
    } else if (players.int32(side, 0x2fe) == players.int32(side, 0x302) && food_cost != 0) {
        mask |= 0x40000000;
    }
    auto has = [&](int32_t type) { return players.int32(side, 0x36 + 4 * type) != 0; };
    switch (faction) {
    case 1:
        switch (building_type) {
        case 0: case 1: case 4: if (unit_build_skill(worker) < 1) mask |= 0x400000; break;
        case 2:
            if (!has(5) && !has(6)) mask |= 0x10000;
            if (!has(7) && !has(8)) mask |= 0x20000;
            break;
        case 3:
            if (!has(2)) mask |= 0x100000;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            if (unit_tech_skill(worker) < 3) mask |= 0x4000000;
            break;
        case 5: case 7:
            if (!has(4)) mask |= 0x20;
            if (!has(0)) mask |= 0x80000;
            if (!has(1) && !has(2)) mask |= 0x40000;
            if (unit_build_skill(worker) < 1) mask |= 0x400000;
            break;
        case 6: case 8: if (!has(2)) mask |= 0x100000; break;
        case 9: if (unit_build_skill(worker) < 2) mask |= 0x800000; break;
        default: break;
        }
        break;
    case 2:
        switch (building_type) {
        case 10: case 11: case 14: if (unit_build_skill(worker) < 1) mask |= 0x400000; break;
        case 12:
            if (!has(15) && !has(16)) mask |= 0x800;
            if (!has(17) && !has(18)) mask |= 0x1000;
            break;
        case 13:
            if (!has(12)) mask |= 0x8000;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            if (unit_tech_skill(worker) < 2) mask |= 0x2000000;
            break;
        case 15: case 17:
            if (!has(11) && !has(12)) mask |= 0x2000;
            if (!has(10)) mask |= 0x4000;
            if (!has(14)) mask |= 0x20;
            if (unit_build_skill(worker) < 1) mask |= 0x400000;
            break;
        case 16: case 18: if (!has(12)) mask |= 0x8000; break;
        case 19: if (unit_build_skill(worker) < 2) mask |= 0x800000; break;
        case 20:
            if (!has(11) && !has(12)) mask |= 0x2000;
            if (unit_build_skill(worker) < 1) mask |= 0x400000;
            break;
        default: break;
        }
        break;
    case 3:
        switch (building_type) {
        case 21: case 22: case 25: if (unit_build_skill(worker) < 1) mask |= 0x400000; break;
        case 23:
            if (!has(29)) mask |= 0x40;
            if (!has(27)) mask |= 0x400;
            break;
        case 24:
            if (!has(23)) mask |= 0x80;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            if (unit_tech_skill(worker) < 1) mask |= 0x1000000;
            break;
        case 26: case 28:
            if (!has(23)) mask |= 0x80;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            break;
        case 27: case 29:
            if (!has(21)) mask |= 0x100;
            if (!has(22) && !has(23)) mask |= 0x200;
            if (!has(25)) mask |= 0x20;
            if (unit_build_skill(worker) < 1) mask |= 0x400000;
            break;
        case 30: if (unit_build_skill(worker) < 2) mask |= 0x800000; break;
        default: break;
        }
        break;
    case 4:
        switch (building_type) {
        case 31: case 32: case 35: if (unit_build_skill(worker) < 1) mask |= 0x400000; break;
        case 33:
            if (!has(37)) mask |= 4;
            if (!has(38)) mask |= 0x200000;
            break;
        case 34:
            if (!has(33)) mask |= 0x10;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            if (unit_tech_skill(worker) < 1) mask |= 0x1000000;
            break;
        case 36: case 39:
            if (!has(33)) mask |= 0x10;
            if (unit_build_skill(worker) < 2) mask |= 0x800000;
            break;
        case 37: case 38:
            if (!has(31)) mask |= 1;
            if (!has(32) && !has(33)) mask |= 2;
            if (!has(35)) mask |= 0x20;
            if (unit_build_skill(worker) < 1) mask |= 0x400000;
            break;
        default: break;
        }
        break;
    default: break;
    }
    return mask;
}

int32_t MovementWorld::unit_summon_restrictions(int32_t side, int32_t unit_type, int32_t worker) const {
    if (!order_costs_enforced || side == 0) return 0;
    if (is_unit_campaign_restricted(unit_type)) return 0x400000;
    int32_t mask = unit_train_restrictions(side, unit_type);
    int32_t req = tables.executable.int32(0x4bc538 + 184 * unit_type);
    int32_t build = unit_build_skill(worker);
    int32_t tech = unit_tech_skill(worker);
    if ((req & 0x1000) != 0 && build < 2) mask |= 0x1000;
    if ((req & 0x2000) != 0 && build < 3) mask |= 0x2000;
    if ((req & 0x4000) != 0 && tech < 1) mask |= 0x4000;
    if ((req & 0x8000) != 0 && tech < 2) mask |= 0x8000;
    if ((req & 0x10000) != 0 && tech < 3) mask |= 0x10000;
    if ((req & 0x20000) != 0 && entities.type(worker) != 0x3e) mask |= 0x20000;
    return mask;
}

int32_t MovementWorld::unit_train_restrictions(int32_t side, int32_t unit_type) const {
    if (!order_costs_enforced || side == 0) return 0;
    if (is_unit_campaign_restricted(unit_type)) return 0x400000;
    const ExecutableImage& image = tables.executable;
    int32_t u = 184 * unit_type;
    int32_t mask = 0;
    if (image.int32(0x4bc51c + u) > players.int32(side, 0x2f2)) mask |= 0x20000000;
    if (image.int32(0x4bc524 + u) > players.int32(side, 0x31e)) mask |= static_cast<int32_t>(0x80000000u);
    if (alternate_resource_rules && image.int32(0x4bc520 + u) > players.int32(side, 0x30a)) mask |= 0x40000000;
    int32_t req_b = image.int32(0x4bc538 + u);
    int32_t req_t = image.int32(0x4bc534 + u);
    auto has = [&](int32_t off) { return players.int32(side, off) != 0; };
    if ((req_b & 0x0001) != 0 && !has(0x4a) && !has(0x4e)) mask |= 0x0001;
    if ((req_b & 0x0002) != 0 && !has(0x52) && !has(0x56)) mask |= 0x0002;
    if ((req_b & 0x0004) != 0 && !has(0x72) && !has(0x76)) mask |= 0x0004;
    if ((req_b & 0x0008) != 0 && !has(0x76)) mask |= 0x0008;
    if ((req_b & 0x0010) != 0 && !has(0x8e) && !has(0x92)) mask |= 0x0010;
    if ((req_b & 0x0020) != 0 && !has(0xa2)) mask |= 0x0020;
    if ((req_b & 0x0040) != 0 && !has(0x92)) mask |= 0x0040;
    if ((req_b & 0x0080) != 0 && !has(0xca)) mask |= 0x0080;
    if ((req_b & 0x0100) != 0 && !has(0xb6) && !has(0xba)) mask |= 0x0100;
    if ((req_b & 0x0200) != 0 && !has(0xc6)) mask |= 0x0200;
    if ((req_b & 0x0400) != 0 && !has(0xd2)) mask |= 0x0400;
    if ((req_b & 0x0800) != 0 && !has(0xce)) mask |= 0x0800;
    if ((req_b & 0x40000) != 0 && !has(0x9e)) mask |= 0x40000;
    if ((req_b & 0x80000) != 0 && !has(0xa6)) mask |= 0x80000;
    if ((req_b & 0x100000) != 0 && !has(0x7e)) mask |= 0x100000;
    if ((req_t & ~players.int32(side, 0x32a)) != 0) mask |= 0x800000;
    return mask;
}

int32_t MovementWorld::trainable_result_type(int32_t target_type, int32_t trainee) const {
    if (target_type < 0x0e || target_type > 0x4c) return 0;
    static constexpr int32_t kIdxTable[63] = {
        0, 21, 1, 21, 2, 21, 3, 21, 4, 21, 21, 21, 21, 21, 21, 21,
        5, 21, 21, 6, 21, 7, 21, 8, 21, 9, 21, 10, 21, 21, 21, 21,
        21, 11, 12, 21, 21, 21, 13, 21, 14, 21, 15, 21, 21, 21, 21,
        16, 16, 16, 16, 16, 21, 21, 21, 21, 17, 21, 18, 21, 19, 21, 20
    };
    int32_t branch = kIdxTable[target_type - 0x0e];
    if (branch == 21) return 0;
    int32_t t = entities.type(trainee);
    const ExecutableImage& image = tables.executable;
    if (branch == 5 || branch == 11 || branch == 16) {
        return (t == image.int32(0x4bc530 + 184 * target_type)) ? target_type : 0;
    }
    if (branch == 12) return (t == 0x2a || t == 0x28) ? target_type : 0;
    if (t == image.int32(0x4bc530 + 184 * target_type)) return target_type;
    if (t == image.int32(0x4bc5e8 + 184 * target_type)) return target_type + 1;
    return 0;
}

bool MovementWorld::building_upgrade_prereqs_met(int32_t side, int32_t target_type) const {
    if (side == 0 || target_type < 0 || target_type >= 40) return false;
    auto has = [&](int32_t type) { return players.int32(side, 0x36 + 4 * type) != 0; };
    switch (target_type) {
    case 2: return (has(5) || has(6)) && (has(7) || has(8)) && has(1);
    case 6: return has(2) && has(5);
    case 8: return has(2) && has(7);
    case 12: return (has(15) || has(16)) && (has(17) || has(18)) && has(11);
    case 16: return has(12) && has(15);
    case 18: return has(12) && has(17);
    case 23: return has(29) && has(27) && has(22);
    case 33: return has(37) && has(38) && has(32);
    default: return true;
    }
}

bool MovementWorld::select_building(int32_t b, int32_t /*player*/) {
    if (b == 0 || entities.category(b) != 3 || entities.int32(b, 0xca) <= 0) return false;
    clear_selection();
    set_flag(b, 0x56, 1, true);
    link_selected(b);
    selection.portrait = b;
    selection.refresh_flags |= 4;
    return true;
}

std::vector<ProductionAction> MovementWorld::available_production_actions(int32_t entity, int32_t side) const {
    if (entity == 0 || entities.int32(entity, 0x4a) != side) return {};
    const ExecutableImage& image = tables.executable;
    int32_t cat = entities.category(entity);
    std::vector<ProductionAction> actions;
    if (cat == 1) {
        int32_t faction = entity_faction(entity);
        int32_t start = 0, end = -1;
        switch (faction) {
        case 1: start = 0; end = 6; break;
        case 2: start = 11; end = 18; break;
        case 3: start = 23; end = 31; break;
        case 4: start = 36; end = 43; break;
        default: return {};
        }
        for (int32_t idx = start; idx <= end; ++idx) {
            int32_t btype = image.int32(0x4c6920 + 4 * idx);
            int32_t mask = building_build_restrictions(side, btype, entity);
            if (mask != 0 && (mask & 0x0fffffff) != 0) continue;
            int32_t cost = image.int32(building_descriptor(btype) + 0x18);
            actions.push_back({ProductionActionKind::BuildBuilding, btype, cost, 0, mask == 0, 0x270 + btype});
        }
        return actions;
    }
    if (cat == 3) {
        if (entities.int32(entity, 0xca) <= 0) return {};
        bool busy = (entities.int32(entity, 0x14e) & 0x80000) != 0 || entities.mode(entity) == 0xf0;
        int32_t btype = entities.type(entity);
        int32_t d = building_descriptor(btype);
        if (btype == 0x1c) {
            int32_t cost = image.int32(0x4bf264);
            bool can_afford = !busy && (!order_costs_enforced || players.int32(side, 0x2f2) >= cost);
            actions.push_back({ProductionActionKind::ProduceUnit, 0x3f, cost, 0, can_afford, 247 + 0x3f});
        }
        for (int32_t slot = 0; slot < 5; ++slot) {
            int32_t utype = image.int32(d + 0x4a + 4 * slot);
            if (utype == 0 || (utype == 0x3f && btype == 0x1c)) continue;
            int32_t req_tech = image.int32(0x4bc534 + 184 * utype);
            if ((req_tech & ~players.int32(side, 0x32a)) != 0) continue;
            int32_t mask = unit_train_restrictions(side, utype);
            if ((mask & 0x0fffffff) != 0) continue;
            int32_t cost = image.int32(0x4bc51c + 184 * utype);
            int32_t inf = image.int32(0x4bc524 + 184 * utype);
            actions.push_back({ProductionActionKind::TrainUnit, utype, cost, inf, !busy && mask == 0, 247 + utype});
        }
        int32_t upg_type = image.int32(d + 0x46);
        if (upg_type != 0 && !is_building_campaign_restricted(btype) && !is_building_campaign_restricted(upg_type) &&
            !upgrade_site_blocked(entity) && building_upgrade_prereqs_met(side, upg_type)) {
            int32_t ud = building_descriptor(upg_type);
            int32_t cost = image.int32(ud + 0x18);
            bool can_afford = !busy && players.int32(side, 0x2f2) >= std::max<int32_t>(cost, 0x1388);
            actions.push_back({ProductionActionKind::UpgradeBuilding, upg_type, 0x1388, 0, can_afford, 0x270 + upg_type});
        }
        int32_t research_mask = image.int32(d + 0x5e);
        int32_t researched = players.int32(side, 0x32a);
        for (int32_t bit = 0; bit < 21; ++bit) {
            if ((research_mask & (1 << bit)) != 0 && (researched & (1 << bit)) == 0) {
                bool can_afford = !busy && players.int32(side, 0x2f2) >= 0x1388 && players.int32(side, 0x326) >= 0x1388;
                actions.push_back({ProductionActionKind::Research, 0x68 + bit, 0x1388, 0x1388, can_afford, -(0x68 + bit)});
            }
        }
    }
    return actions;
}

std::optional<std::pair<int32_t, int32_t>> MovementWorld::find_trainee(int32_t unit_type, int32_t building, int32_t side) const {
    int32_t bx = entities.x(building), by = entities.y(building);
    bool has_best = false;
    int32_t best_u = 0, best_r = 0, best_d = 0;
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(e) == 1 && entities.int32(e, 0x4a) == side) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7 && (entities.flags(e) & 0x20) == 0) {
                int32_t result = trainable_result_type(unit_type, e);
                if (result != 0) {
                    int32_t d = std::abs(entities.x(e) - bx) + std::abs(entities.y(e) - by);
                    if (!has_best || d < best_d) { has_best = true; best_u = e; best_r = result; best_d = d; }
                }
            }
        }
        e = entities.int32(e, 0x96);
    }
    if (!has_best) return std::nullopt;
    return std::make_pair(best_u, best_r);
}

bool MovementWorld::issue_production_action(ProductionActionKind kind, int32_t param, int32_t entity,
                                            std::optional<Cell> anchor, std::optional<int32_t> trainee) {
    int32_t side = entities.int32(entity, 0x4a);
    switch (kind) {
    case ProductionActionKind::BuildBuilding: {
        if (!anchor || !building_site_clear(entity, param, anchor->x, anchor->y)) return false;
        int32_t tx = std::min<int32_t>(width - 1, std::max<int32_t>(0, anchor->x + 1));
        int32_t ty = std::min<int32_t>(height - 1, std::max<int32_t>(0, anchor->y + 1));
        post(entity, 0xb0 + param, 0, ty * 128 + tx);
        return true;
    }
    case ProductionActionKind::UpgradeBuilding:
        post(entity, 0x78, param, 0);
        return true;
    case ProductionActionKind::ProduceUnit:
        post(entity, 0xf0, param, 0);
        return true;
    case ProductionActionKind::TrainUnit: {
        std::optional<std::pair<int32_t, int32_t>> chosen;
        if (trainee) {
            int32_t r = trainable_result_type(param, *trainee);
            if (r != 0) chosen = std::make_pair(*trainee, r);
        } else {
            chosen = find_trainee(param, entity, side);
        }
        if (!chosen) return false;
        auto entry = tables.building_entry(entities.type(entity));
        int32_t gx = std::min<int32_t>(width - 1, std::max<int32_t>(0, entities.x(entity) + entry.x));
        int32_t gy = std::min<int32_t>(height - 1, std::max<int32_t>(0, entities.y(entity) + entry.y));
        int32_t msg = (param == 0x30) ? 0xe2 : 0x1f;
        post(chosen->first, msg, chosen->second, gy * 128 + gx);
        return true;
    }
    case ProductionActionKind::Research:
        post(entity, 0x77, param, 0);
        return true;
    }
    return false;
}

// ===== Construction =====

bool MovementWorld::covers_cell(int32_t id, int32_t x, int32_t y) const {
    int32_t bx = entities.x(id), by = entities.y(id);
    const ExecutableImage& image = tables.executable;
    switch (entities.category(id)) {
    case 1: case 2:
        if (tables.unit_class(entities.type(id)) == 2) return bx <= x && x < bx + 2 && by <= y && y < by + 2;
        return bx == x && by == y;
    case 3: {
        int32_t d = building_descriptor(entities.type(id));
        return bx <= x && x < bx + image.int32(d + 0x10) && by <= y && y < by + image.int32(d + 0xc);
    }
    case 4: case 5: return bx <= x && x < bx + 2 && by <= y && y < by + 2;
    case 6: case 7: case 8: return bx == x && by == y;
    default: return false;
    }
}

void MovementWorld::insert_building(int32_t e, int32_t x, int32_t y) {
    int32_t c = y * 128 + x;
    int32_t node = occupants[static_cast<size_t>(c)];
    if (node == 0) {
        occupants[static_cast<size_t>(c)] = e & 0xffff;
    } else {
        int32_t s = link_slot(node, x, y);
        while (entities.int32(node, 0x1ee + 4 * s) != 0 && entities.category(node) != 3) {
            int32_t next = entities.int32(node, 0x1ee + 4 * s);
            if (next == e) return;
            node = next;
            s = link_slot(node, x, y);
        }
        entities.set_int32(node, 0x1ee + 4 * s, e);
        if (node == e) rebuild_cell(e, entities.x(e), entities.y(e));
    }
    refresh_cell(x, y);
}

void MovementWorld::rebuild_cell(int32_t e, int32_t x, int32_t y) {
    std::vector<int32_t> collected;
    int32_t b = live_entity_head;
    while (b != 0) {
        if (b == e || covers_cell(b, x, y)) {
            collected.insert(collected.begin(), b);
            entities.set_int32(b, 0x1ee + 4 * link_slot(b, x, y), 0);
        }
        b = entities.int32(b, 0x96);
    }
    occupants[static_cast<size_t>(y * 128 + x)] = 0;
    for (int32_t id : collected) insert_occupant(id, x, y);
}

bool MovementWorld::under_construction(int32_t b) const {
    int32_t category = entities.category(b);
    if ((category != 2 && category != 3) || entities.int32(b, 0xca) != 0) return false;
    if (category == 3 && entities.int32(b, 0x1e8) != 0) return false;
    int32_t lo = (category == 2) ? 0x4d : 0xb0;
    int32_t hi = (category == 2) ? 0x4f : 0xd7;
    for (const auto& row : status_entries) {
        int32_t u = row.entity % 0x800;
        int32_t m = entities.mode(u);
        if (entities.category(u) == 1 && entities.int32(u, 0xb6) == b && m >= lo && m <= hi) return true;
    }
    return false;
}

bool MovementWorld::building_site_clear(int32_t e, int32_t type, int32_t x, int32_t y) const {
    int32_t d = building_descriptor(type);
    const ExecutableImage& image = tables.executable;
    int32_t extra = (image.int32(d) != 2) ? 1 : 0;
    int32_t w = image.int32(d + 0x10), h = image.int32(d + 0xc);
    for (int32_t cx = x; cx < x + w; ++cx) {
        for (int32_t cy = y - extra; cy < y + h + extra; ++cy) {
            int32_t cxs = static_cast<int16_t>(cx), cys = static_cast<int16_t>(cy);
            if (!passable(e, cxs, cys)) return false;
            int32_t u = occupant(1, cxs, cys);
            if (u != 0 && u != e) return false;
            int32_t b = occupant(3, cxs, cys);
            if (b != 0) {
                if (damage_stage(b) != 0 || entities.type(b) != type || entities.x(b) != x ||
                    entities.y(b) != y || under_construction(b)) return false;
            }
            if (is_gather_cell(cxs, cys, 0x0b)) return false;
            if (type == 0x13 || type == 0x1e) {
                int32_t s = scenery((y + 1) * 128 + x + 1);
                if (s < 0xfc || s >= 0x100) return false;
            }
        }
    }
    return true;
}

void MovementWorld::add_building_bonus(int32_t side, int32_t type) {
    auto inc = [&](int32_t offset, int32_t delta) {
        players.set_int32(side, offset, wrap_add(players.int32(side, offset), delta));
    };
    switch (type) {
    case 0: case 10: case 21: case 31: inc(0x302, 5); break;
    case 1: case 11: case 22: case 32: case 9: case 20:
        inc(0x31a, 50);
        inc(0x306, 50);
        inc(0x2fa, (type == 9 || type == 20) ? 10000 : 20000);
        break;
    case 19: case 30: inc(0x316, 7); break;
    default: break;
    }
}

std::optional<int32_t> MovementWorld::create_building(int32_t type, int32_t x, int32_t y, int32_t hp, int32_t owner) {
    auto id_opt = entities.allocate_slot(3);
    if (!id_opt) {
        diagnostics.push_back({0x448680, 0});
        return std::nullopt;
    }
    int32_t id = *id_opt;
    paths.erase(id);
    entities.set_int32(id, 0x96, live_entity_head);
    entities.set_int32(live_entity_head, 0x92, id);
    live_entity_head = id;
    const ExecutableImage& image = tables.executable;
    int32_t d = building_descriptor(type);
    int32_t w = image.int32(d + 0x10), h = image.int32(d + 0xc);
    entities.set_int16(id, 0x4e, x);
    entities.set_int16(id, 0x50, y);
    entities.set_int32(id, 0xca, hp);
    entities.set_int32(id, 0x1e8, 0);
    for (int32_t cx = x; cx < x + w; ++cx) {
        for (int32_t cy = y; cy < y + h; ++cy) {
            for (int32_t category : {6, 7}) {
                int32_t o = occupant(category, cx, cy);
                if (o != 0 && !remove_cargo(o, [](MovementWorld&) {})) diagnostics.push_back({0x40a1a0, o});
            }
            scenery_changes[cy * 128 + cx] = 0x172;
            insert_occupant(id, cx, cy);
        }
    }
    entities.set_int32(id, 0x4a, owner);
    int32_t table = (boarding_sprite(id, owner) != 0) ? 0x4c5f88 : 0x4c5f78;
    entities.set_int32(id, 0x52, image.int32(table + 4 * wall_sprite_option) + type);
    entities.set_int32(id, 0, type);
    bool mirror = image.byte(d + 0x3c) != 0 && (rand() % 10 < 5);
    int32_t flags = entities.int32(id, 0x14e);
    entities.set_int32(id, 0x14e, mirror ? (flags | 0x10000000) : (flags & ~0x10000000));
    if (owner != 0 && type >= 0 && type <= 0x20) add_building_bonus(owner, type);
    int32_t side_flags = (owner > 0 && owner < PlayerTable::kCount) ? players.int32(owner, 0x32e) : 0;
    if (owner == local_player || (owner != 0 && (side_flags & 2) != 0 && network_game_active) || session_mode == 0) {
        entities.set_int32(id, 0x56, entities.flags(id) | static_cast<int32_t>(0x80000000u));
    }
    if (owner != 0) {
        for (auto [head, prev] : std::initializer_list<std::pair<int32_t, int32_t>>{{0x382, 0x6a}, {0x392, 0x72}}) {
            if (players.int32(owner, head) != 0) {
                int32_t tail = players.int32(owner, head + 4);
                entities.set_int32(tail, prev + 4, id);
                entities.set_int32(id, prev, tail);
                players.set_int32(owner, head + 4, id);
            } else {
                players.set_int32(owner, head, id);
                players.set_int32(owner, head + 4, id);
            }
        }
    }
    for (int32_t cx = x; cx < x + w; ++cx) {
        for (int32_t cy = y; cy < y + h; ++cy) {
            int32_t o = occupant(6, cx, cy);
            if (o != 0 && entities.type(o) == 0x10 && entities.int32(o, 0x4a) != owner && entities.int32(o, 8) == 0) {
                barrel_explosion(o);
                if (entities.int32(id, 0xca) == 0) return std::nullopt;
            }
        }
    }
    for (int32_t cx = entities.x(id); cx < entities.x(id) + w; ++cx) {
        for (int32_t cy = entities.y(id); cy < entities.y(id) + h; ++cy) refresh_cell(cx, cy);
    }
    return id;
}

int32_t MovementWorld::build_step_time(int32_t type) const {
    int32_t d = building_descriptor(type);
    const ExecutableImage& image = tables.executable;
    return std::max<int32_t>(1, scaled_timer(image.int32(d + 0x28)) / 2 / image.int32(d + 4));
}

void MovementWorld::end_build(int32_t e, int32_t kind) {
    set_order_mode(e, 0);
    entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    remove_status(e, kind);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~(1 << kind));
}

void MovementWorld::build_arrival(int32_t e, Cell cell, int32_t type, int32_t kind) {
    int32_t x = cell.x, y = cell.y;
    const ExecutableImage& image = tables.executable;
    int32_t d = building_descriptor(type);
    int32_t owner = entities.int32(e, 0x4a);
    bool created = false;
    if (occupant(3, x, y) == 0) {
        if (!building_site_clear(e, type, x - 1, y - 1)) {
            if (owner == local_player && on_movement_notice) on_movement_notice(0x800003b9, 160);
            end_build(e, kind);
            return;
        }
        if (pay(owner, image.int32(d + 0x18), 0, 0, 0)) {
            if (create_building(type, x - 1, y - 1, 0, owner).has_value()) {
                created = true;
            } else if (entities.int32(e, 0x4a) == local_player && on_movement_notice) {
                on_movement_notice(0x80000431, 160);
            }
        }
    }
    int32_t b = occupant(3, x, y);
    if (b == 0 || (entities.int32(b, 0x4a) != owner && entities.int32(b, 0x4a) != 0) || entities.type(b) != type) {
        end_build(e, kind);
        return;
    }
    if (entities.int32(b, 0x9a) != 0) queue_building_ghost(b);
    entities.set_int32(b, 0x9a, 0);
    int32_t table = (boarding_sprite(type, entities.int32(type, 0x4a)) != 0) ? 0x4c5f88 : 0x4c5f78;
    entities.set_int32(b, 0x52, image.int32(table + 4 * wall_sprite_option) + type);
    remove_status(e, kind);
    entities.set_int32(e, 0xb6, b);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~(1 << kind));
    remove_status(e, 8);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x100);
    if (fast_repair) { add_status(e, 1, kind); return; }
    if (created) { add_status(e, scaled_timer(image.int32(d + 0x28)) / 2, kind); return; }
    int32_t flags = (owner > 0 && owner < PlayerTable::kCount) ? players.int32(owner, 0x32e) : 0;
    add_status(e, (flags & 0x40000000) != 0 ? (build_step_time(type) / 2) : build_step_time(type), kind);
}

bool MovementWorld::add_building_health(int32_t b_in, int32_t delta) {
    int32_t b = b_in & 0xffff;
    int32_t d = building_descriptor(entities.type(b));
    const ExecutableImage& image = tables.executable;
    if ((entities.flags(b) & 1) != 0) selection.refresh_flags |= 4;
    if (delta < 0 && entities.int32(b, 0x1e8) == 0) entities.set_int32(b, 0x1e8, entities.int32(b, 0xca));
    int32_t hp = entities.int32(b, 0xca) + delta;
    if (hp <= 0) hp = 0;
    if (hp >= image.int32(d + 4)) hp = image.int32(d + 4);
    entities.set_int32(b, 0xca, hp);
    int32_t saved = entities.int32(b, 0x1e8);
    if (saved != 0 && hp > saved) entities.set_int32(b, 0x1e8, 0);
    int32_t bx = entities.x(b), by = entities.y(b);
    for (int32_t cx = bx; cx < bx + image.int32(d + 0x10); ++cx) {
        for (int32_t cy = by; cy < by + image.int32(d + 0xc); ++cy) refresh_cell(cx, cy);
    }
    return image.int32(d + 4) == entities.int32(b, 0xca);
}

void MovementWorld::build_idle(int32_t e) {
    if (rand() % 20 < 5) entities.set_int32(e, 0xea, rand() % 8);
    animate(e);
    animated_this_frame = true;
    if (entities.int32(e, 8) == 3) emit_action_sound(e);
    build_step(e, 0x1000, 0xc);
}

void MovementWorld::build_step(int32_t e, int32_t bit, int32_t kind) {
    mark_fighting(e);
    if ((entities.int32(e, 0x5a) & bit) == 0) return;
    int32_t b = occupant(3, entities.x(e), entities.y(e));
    if (b == 0) return;
    int32_t owner = entities.int32(e, 0x4a) & 0xffff;
    const ExecutableImage& image = tables.executable;
    if (entities.int32(b, 0xca) == 0) {
        if (entities.int32(b, 0x4a) != owner) transfer_repaired_building(b, owner);
        remove_status(b, 8);
        entities.set_int32(b, 0x5a, entities.int32(b, 0x5a) & ~0x100);
        int32_t table = (boarding_sprite(b, entities.int32(b, 0x4a)) != 0) ? 0x4c5f88 : 0x4c5f78;
        entities.set_int32(b, 0x52, image.int32(table + 4 * wall_sprite_option) + entities.type(b));
        if (owner >= 1 && owner <= 8) {
            for (int32_t offset : {0x36 + 4 * entities.type(b), 0x372, 0x376}) {
                players.set_int32(owner, offset, wrap_add(players.int32(owner, offset), 1));
            }
        }
    }
    if (!add_building_health(b, 2)) {
        entities.set_int32(b, 0x4a, entities.int32(e, 0x4a));
        remove_status(e, kind);
        entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~bit);
        add_status(e, build_step_time(entities.type(b)), kind);
        return;
    }
    set_order_mode(e, 0);
    entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    remove_status(e, kind);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~bit);
    int32_t side = entities.int32(e, 0x4a);
    int32_t flags = (side > 0 && side < PlayerTable::kCount) ? players.int32(side, 0x32e) : 0;
    if ((flags & 2) != 0) {
        leave_building(e);
    } else {
        if (image.int32(building_descriptor(entities.type(b))) == 1) leave_building(e);
        entities.set_int32(e, 0x17e, 0);
    }
}

void MovementWorld::leave_building(int32_t e) {
    int32_t ex = entities.x(e), ey = entities.y(e);
    int32_t b = occupant(3, ex, ey), owner = entities.int32(e, 0x4a);
    if (b == 0) return;
    const ExecutableImage& image = tables.executable;
    int32_t d = building_descriptor(entities.type(b));
    if (image.int32(d) == 2) return;
    bool large = (tables.unit_class(entities.type(e)) == 2);
    Cell cells[4] = { Cell(ex, ey), Cell(ex + 1, ey), Cell(ex, ey + 1), Cell(ex + 1, ey + 1) };
    int32_t ncells = large ? 4 : 1;
    for (int32_t i = 0; i < ncells; ++i) remove_occupant(e, cells[i].x, cells[i].y);
    int32_t exit_x = image.int16(d + 8) + entities.x(b);
    int32_t exit_y = image.int16(d + 0xa) + entities.y(b) + 1;
    if (!place_passenger(owner, -1, e, exit_x, exit_y)) {
        for (int32_t i = 0; i < ncells; ++i) insert_occupant(e, cells[i].x, cells[i].y);
    }
    int32_t flags = (owner > 0 && owner < PlayerTable::kCount) ? players.int32(owner, 0x32e) : 0;
    if (!(owner != 0 && (flags & 2) != 0)) {
        entities.set_int32(e, 0x17e, 0);
        return;
    }
    (void)rand();
    int32_t rotation = rand() % 8;
    int32_t ent_x = image.int16(d + 8) + entities.x(b);
    int32_t ent_y = image.int16(d + 0xa) + entities.y(b);
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        int32_t dir = (Direction::choose(entities.x(e), entities.y(e), ent_x, ent_y) + attempt + rotation + 4) & 7;
        stop_unit(e);
        int32_t cx = static_cast<int16_t>(entities.x(e) + 3 * image.int16(0x4b7d70 + 4 * dir));
        int32_t cy = static_cast<int16_t>(entities.y(e) + 3 * image.int16(0x4b7d72 + 4 * dir));
        if (cx < 0 || cx > 0x7f || cy < 0 || cy > 0x7f || (cx == entities.x(e) && cy == entities.y(e))) continue;
        int32_t site = occupant(3, cx, cy);
        if (site != 0 && entities.int32(site, 0xca) > 0 && entities.type(site) != -1) continue;
        if (!(can_reach(cx, cy, entities.x(e), entities.y(e)) || (entities.flags(e) & 0x200000) != 0)) continue;
        entities.set_int16(e, 0xe2, cx);
        entities.set_int16(e, 0xe4, cy);
        PathQueue queue = pending_requests;
        int32_t result = route_or_queue(e, Cell(entities.x(e), entities.y(e)), Cell(cx, cy), PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (result != 0) {
            path_set(e);
            entities.set_int32(e, 0x56, entities.flags(e) & ~0x40);
        }
        break;
    }
    entities.set_int32(e, 8, 0);
    for (int32_t kind : {2, 0, 0xf}) remove_status(e, kind);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x8005);
    add_status(e, b, 0xf);
    entities.set_int32(e, 0x17e, 0x2b);
    set_order_mode(e, 8);
    entities.set_int32(e, 0xb6, b);
}

bool MovementWorld::cell_clear_for_building(int32_t x, int32_t y) const {
    int32_t sx = static_cast<int16_t>(x), sy = static_cast<int16_t>(y);
    if (!passable(-1, sx, sy)) return false;
    if (occupant(3, sx, sy) != 0) return false;
    return !is_gather_cell(sx, sy, 0x0b);
}

bool MovementWorld::upgrade_site_blocked(int32_t e) const {
    const ExecutableImage& image = tables.executable;
    int32_t new_type = image.int32(building_descriptor(entities.type(e)) + 0x46);
    int32_t x = entities.x(e), y = entities.y(e);
    if (new_type == 0x10 || new_type == 8) x -= 2;
    int32_t d = building_descriptor(new_type);
    int32_t w = image.int32(d + 0x10), h = image.int32(d + 0xc);
    for (int32_t cx = x; cx < x + w; ++cx) {
        for (int32_t cy = y; cy < y + h; ++cy) {
            int32_t o = occupant(3, cx, cy);
            if (o != e) {
                if (o != 0) return true;
                if (!cell_clear_for_building(cx, cy)) return true;
            }
        }
    }
    return false;
}

void MovementWorld::unlink_building_footprint(int32_t e) {
    const ExecutableImage& image = tables.executable;
    for (int32_t r = 0; r < image.int32(building_descriptor(entities.type(e)) + 0xc); ++r) {
        for (int32_t c = 0; c < image.int32(building_descriptor(entities.type(e)) + 0x10); ++c) {
            remove_occupant(e, entities.x(e) + c, entities.y(e) + r);
        }
    }
}

void MovementWorld::link_building_footprint(int32_t e, int32_t x, int32_t y, int32_t type) {
    const ExecutableImage& image = tables.executable;
    int32_t d = building_descriptor(type);
    int32_t w = image.int32(d + 0x10), h = image.int32(d + 0xc);
    for (int32_t cx = x; cx < x + w; ++cx) {
        for (int32_t cy = y; cy < y + h; ++cy) insert_occupant(e, cx, cy);
    }
    int32_t rx = static_cast<int16_t>(x);
    while (rx < x + w) {
        int32_t ry = static_cast<int16_t>(y);
        while (ry < y + h) {
            refresh_cell(rx, ry);
            ry = static_cast<int16_t>(ry + 1);
        }
        rx = static_cast<int16_t>(rx + 1);
    }
}

void MovementWorld::upgrade_building(int32_t e) {
    const ExecutableImage& image = tables.executable;
    int32_t x = entities.x(e), y = entities.y(e);
    if (upgrade_site_blocked(e)) {
        set_flag(e, 0x5a, 0x800, false);
        set_flag(e, 0x14e, 0x80000, false);
        if (entities.int32(e, 0x4a) == local_player) selection.refresh_flags |= 4;
        return;
    }
    int32_t new_type = entities.int32(e, 0x1e4);
    if (new_type == 8 || new_type == 0x10) x -= 2;
    int32_t owner = entities.int32(e, 0x4a);
    entities.set_int32(e, 0, new_type);
    int32_t table = (boarding_sprite(e, owner) != 0) ? 0x4c5f88 : 0x4c5f78;
    entities.set_int32(e, 0x52, image.int32(table + 4 * wall_sprite_option) + entities.type(e));
    if (local_player != owner) entities.set_int32(e, 0x9a, 0);
    unlink_building_footprint(e);
    link_building_footprint(e, x, y, entities.type(e));
    entities.set_int16(e, 0x4e, x);
    selection.refresh_flags = 4;
    set_flag(e, 0x14e, 0x80000, false);
    selection.refresh_flags |= 4;
    int32_t nt = entities.int32(e, 0x1e4);
    if (owner != 0 && (nt == 2 || nt == 12 || nt == 23 || nt == 33)) {
        players.set_int32(owner, 0x31a, wrap_add(players.int32(owner, 0x31a), 50));
        players.set_int32(owner, 0x306, wrap_add(players.int32(owner, 0x306), 50));
        players.set_int32(owner, 0x2fa, wrap_add(players.int32(owner, 0x2fa), 10000));
    }
}

int32_t MovementWorld::ai_slot_index(int32_t type, int32_t category) const {
    if (category == 3) {
        if (type < 0 || type > 0x27) return -1;
        static constexpr int32_t kTable[40] = {
            0x0d,0x0e,0x11,0x14,0x10,0x12,0x13,0x15,0x16,0x0f,
            0x27,0x28,0x2b,0x2e,0x29,0x2c,0x2d,0x2f,0x30,0x2a,
            0x31,0x40,0x41,0x44,0x45,0x42,0x47,0x46,0x48,0x49,
            0x43,0x56,0x57,0x59,0x5a,0x58,0x5b,0x5c,0x5d,0x5e
        };
        return kTable[type];
    }
    if (category == 1) {
        if (type < 0x0e || type > 0x55) return -1;
        static constexpr int32_t kTable[72] = {
            0x00,0x01,0x09,0x0a,0x02,0x03,0x07,0x08,0x0b,0x0c,0x04,0x05,0x17,0x18,0x19,0x1a,
            0x06,-1,-1,0x1b,0x1c,0x22,0x23,0x1d,0x1e,0x24,0x25,0x20,0x21,0x32,0x33,0x34,
            0x35,0x1f,0x26,-1,-1,-1,0x36,0x37,0x38,0x39,0x3b,0x3c,0x4a,0x4b,0x4c,0x3a,
            0x3e,0x4d,0x3f,0x3d,-1,-1,-1,-1,0x4e,0x4f,0x50,0x51,0x54,0x55,0x52,0x53,
            0x61,0x60,0x5f,0x62,0x63,0x64,0x65,0x66
        };
        return kTable[type - 0x0e];
    }
    return -1;
}

// ===== Repair =====

int32_t MovementWorld::repair_interval(int32_t target) const {
    if (fast_repair) return 1;
    const ExecutableImage& image = tables.executable;
    int32_t type = entities.type(target);
    bool building = (entities.category(target) == 3);
    int32_t descriptor = building ? (0x4ca5c8 + 110 * type) : (0x4bc4d0 + 184 * type);
    int32_t index = building ? image.int32(descriptor + 0x28) : 1;
    return std::max<int32_t>(1, scaled_timer(index) / 2 / image.int32(descriptor + 4));
}

int32_t MovementWorld::scaled_timer(int32_t index) const {
    int32_t divisor = speed_tables_465530;
    return (index == 0)
        ? tables.executable.int32(0x4c609c)
        : (tables.executable.int32(0x4c6078 + (index - 1) * 4) + divisor / 2) / divisor;
}

int32_t MovementWorld::half_scaled_timer(int32_t index) const {
    int32_t c = speed_tables_465530, s = (c + 1) / 2;
    if (index == 0) return scaled_timer(10);
    if (index >= 1 && index <= 10) return (tables.executable.int32(0x4c6078 + (index - 1) * 4) + (s >> 1)) / s;
    return tables.executable.int32(0x4c60c4 + 4 * index);
}

void MovementWorld::refresh_repair_status(int32_t e, int32_t target) {
    remove_status(e, 14);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x4000);
    if (entities.category(target) == 2 || entities.category(target) == 3) {
        add_status(e, repair_interval(target), 14);
    }
}

void MovementWorld::repair_contact(int32_t e, Cell cur) {
    int32_t target = entities.int32(e, 0xb6);
    Cell next = cur.step(entities.int32(e, 0xea));
    stop_unit(e);
    if (contains_target(target, next)) {
        refresh_repair_status(e, target);
    } else {
        set_order_mode(e, 0);
        entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    }
}

void MovementWorld::face_repair_target(int32_t e) {
    int32_t target = entities.int32(e, 0xb6);
    entities.set_int32(e, 0xea, Direction::choose(entities.x(e), entities.y(e), entities.x(target), entities.y(target)));
}

void MovementWorld::transfer_repaired_building(int32_t id, int32_t side) {
    int32_t old = entities.int32(id, 0x4a);
    if (old >= 1 && old <= 12) {
        int32_t previous = entities.int32(id, 0x72), next = entities.int32(id, 0x76);
        if (players.int32(old, 0x392) == id) players.set_int32(old, 0x392, next);
        if (players.int32(old, 0x396) == id) players.set_int32(old, 0x396, previous);
        if (previous != 0) entities.set_int32(previous, 0x76, next);
        if (next != 0) entities.set_int32(next, 0x72, previous);
    }
    entities.set_int32(id, 0x72, 0);
    entities.set_int32(id, 0x76, 0);
    if (side >= 1 && side <= 12) {
        bool reveal = (side == local_player) || ((players.int32(side, 0x32e) & 2) != 0 && network_game_active) || session_mode == 0;
        int32_t flags = entities.flags(id);
        entities.set_int32(id, 0x56, reveal ? (flags | static_cast<int32_t>(0x80000000u)) : (flags & 0x7fffffff));
        append_owned_vehicle(id, side, 0x392, 0x72);
    }
    entities.set_int32(id, 0x4a, side);
}

void MovementWorld::revive_building(int32_t target, int32_t side) {
    remove_status(target, 8);
    entities.set_int32(target, 0x5a, entities.int32(target, 0x5a) & ~0x100);
    if (entities.int32(target, 0x4a) != side) transfer_repaired_building(target, side);
    int32_t type = entities.type(target);
    int32_t sprites = (boarding_sprite(target, side) == 0) ? 0x4c5f78 : 0x4c5f88;
    entities.set_int32(target, 0x52, type + tables.executable.int32(sprites + 4 * wall_sprite_option));
    if (side < 1 || side > 8) return;
    auto inc = [&](int32_t offset, int32_t delta) {
        players.set_int32(side, offset, wrap_add(players.int32(side, offset), delta));
    };
    inc(0x36 + 4 * type, 1);
    inc(0x372, 1);
    inc(0x376, 1);
    switch (type) {
    case 0: case 10: case 21: case 31: inc(0x302, 5); break;
    case 1: case 11: case 22: case 32: case 9: case 20:
        inc(0x31a, 50);
        inc(0x306, 50);
        inc(0x2fa, (type == 9 || type == 20) ? 10000 : 20000);
        break;
    case 19: case 30: inc(0x316, 7); break;
    default: break;
    }
}

void MovementWorld::repair_on_idle(int32_t e) {
    if ((entities.int32(e, 0x5a) & 0x4000) == 0) return;
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x4000);
    set_order_mode(e, 0);
    entities.set_int32(e, 0x14e, entities.int32(e, 0x14e) & ~0x80);
    int32_t target = entities.int32(e, 0xb6), side = entities.int32(e, 0x4a);
    if (!target_near(target, Cell(entities.x(e), entities.y(e))) ||
        !pay(side, tables.executable.int32(0x4c43b8), 0, 0, 0)) return;
    int32_t hp = entities.int32(target, 0xca), type = entities.type(target);
    int32_t next_hp = wrap_add(hp, 3);
    bool building = (entities.category(target) == 3);
    int32_t limit = 0;
    if (building) {
        if (hp == 0) revive_building(target, side);
        limit = tables.executable.int32(0x4ca5cc + 110 * type);
    } else {
        if ((tables.executable.byte(0x4bc586 + 184 * type) & 4) == 0) return;
        if (hp == 0) entities.set_int32(target, 8, 2);
        limit = wrap_add(tables.executable.int32(0x4bc4d4 + 184 * type),
                         (entities.int32(target, 0x14e) & 1) == 0 ? 0 : 10);
    }
    entities.set_int32(target, 0xca, next_hp);
    if (next_hp < limit) {
        remove_status(e, 14);
        entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x4000);
        add_status(e, repair_interval(target), 14);
        set_order_mode(e, 0x22);
    } else if (building) {
        if (entities.int32(target, 0x4a) == local_player && on_movement_sound) {
            int32_t volume = (tables.executable.int32(0x4bbd50) == 0)
                ? -10000
                : 20 * (tables.executable.int32(0x4bbd58) - 64);
            on_movement_sound(0x800203d9, volume);
        }
        entities.set_int32(target, 0xca, limit);
        remove_status(e, 14);
    }
}

// ===== Promotion =====

void MovementWorld::promote(int32_t e) {
    int32_t old_type = entities.type(e), side = entities.int32(e, 0x4a);
    int32_t new_type = entities.int32(e, 0x1e4);
    entities.set_int32(e, 0x1e4, 0);
    if (side - 1 >= 0) {
        if (players.int32(side, 0x3a2 + 8 * old_type) == e) players.set_int32(side, 0x3a2 + 8 * old_type, entities.int32(e, 0x7e));
        if (players.int32(side, 0x3a6 + 8 * old_type) == e) players.set_int32(side, 0x3a6 + 8 * old_type, entities.int32(e, 0x7a));
    }
    int32_t previous = entities.int32(e, 0x7a), next = entities.int32(e, 0x7e);
    if (previous != 0) entities.set_int32(previous, 0x7e, next);
    if (next != 0) entities.set_int32(next, 0x7a, previous);
    entities.set_int32(e, 0x7e, 0);
    entities.set_int32(e, 0x7a, 0);
    auto count = [&](int32_t type, int32_t delta) {
        int32_t offset = 0x106 + 4 * type;
        players.set_int32(side, offset, wrap_add(players.int32(side, offset), delta));
    };
    if (side - 1 >= 0) count(old_type, -1);
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    float share = static_cast<float>(static_cast<double>(entities.int32(e, 0xca)) / static_cast<double>(entity_value(e)));
    entities.set_int32(e, 0, new_type);
    if (side - 1 >= 0) count(new_type, 1);
    double scaled = static_cast<double>(entity_value(e)) * static_cast<double>(share) + 0.5;
    entities.set_int32(e, 0xca, static_cast<int32_t>(static_cast<int64_t>(std::trunc(scaled))));
    for (int32_t i = 0; i < 10; ++i) entities.set_int32(e, 0x102 + 4 * i, -1);
    apply_descriptor_stats(e);
    recalculate_carrier_stats(e);
    int32_t table = (boarding_sprite(e, side) != 0) ? 0x4c5f90 : 0x4c5f80;
    entities.set_int32(e, 0x52, tables.executable.int32(table + 4 * wall_sprite_option) + new_type);
    entities.set_int32(e, 0xe6, tables.executable.int32(0x4bc518 + 184 * new_type));
    if (side - 1 >= 0) {
        int32_t head = 0x3a2 + 8 * new_type;
        if (players.int32(side, head) != 0) {
            int32_t tail = players.int32(side, head + 4);
            players.set_int32(side, head + 4, e);
            entities.set_int32(tail, 0x7e, e);
            entities.set_int32(e, 0x7a, tail);
            entities.set_int32(e, 0x7e, 0);
        } else {
            players.set_int32(side, head, e);
            players.set_int32(side, head + 4, e);
        }
    }
    int32_t computer = (side >= 0 && side < static_cast<int32_t>(computer_player_flags.size())) ? computer_player_flags[static_cast<size_t>(side)] : 0;
    int32_t f14e = entities.int32(e, 0x14e);
    entities.set_int32(e, 0x14e, (computer & 1) != 0 ? (f14e & ~8) : (f14e | 8));
}

void MovementWorld::transform_idle(int32_t e) {
    animate(e);
    animated_this_frame = true;
    if (entities.int32(e, 8) == 3) emit_action_sound(e);
    if ((entities.int32(e, 0x5a) & 0x1000) == 0) return;
    entities.set_int32(e, 0x1e4, 0x40);
    promote(e);
    set_order_mode(e, 0);
    entities.set_int32(e, 0x56, entities.flags(e) & ~0x20);
    remove_status(e, 0xc);
    entities.set_int32(e, 0x5a, entities.int32(e, 0x5a) & ~0x1000);
    if (entities.int32(e, 0x4a) == local_player) {
        selection.refresh_flags |= 0xff | 4;
        if (on_hud_panel_reset) on_hud_panel_reset();
    }
}

void MovementWorld::apply_descriptor_stats(int32_t e) {
    int32_t type = entities.type(e);
    for (int32_t i = 0; i < 10; ++i) {
        int32_t value = tables.executable.int32(0x4bc54c + 184 * type + 4 * i);
        int32_t current = entities.int32(e, 0x102 + 4 * i);
        if (value > current || current == -1) entities.set_int32(e, 0x102 + 4 * i, value);
    }
}

void MovementWorld::adjust_resource_count(int32_t side, int32_t unit, int32_t sign) {
    if (side <= 0 || side >= PlayerTable::kCount) return;
    if (alternate_resource_rules) {
        players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), sign * cargo_resource_value(unit)));
    } else if (cargo_resource_value(unit) > 0) {
        players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), sign));
    }
}

void MovementWorld::takeover_arrival(int32_t e) {
    int32_t t = entities.int32(e, 0xb6);
    if (entities.category(t) == 1 && entities.type(t) == 0) {
        int32_t old_owner = entities.int32(t, 0x4a), owner = entities.int32(e, 0x4a);
        entities.set_int32(e, 0x56, entities.flags(e) | entities.flags(t) | 0x20);
        remove_occupant(e, entities.x(e), entities.y(e));
        adjust_resource_count(owner, e, -1);
        if (entities.int32(t, 0x4a) == owner) adjust_resource_count(owner, e, -1);
        entities.set_int32(t, 0x1e4, 0x18);
        entities.set_int32(t, 0x56, 0x200);
        entities.set_int32(t, 0x4a, owner);
        promote(t);
        entities.set_int32(t, 0x1e4, old_owner);
        entities.set_int32(t, 0x1e8, e);
        adjust_resource_count(owner, t, 1);
        int32_t last_t = cargo_slot_count(t) - 1, last_e = cargo_slot_count(e) - 1;
        if (last_e >= 0) {
            for (int32_t i = 0; i <= last_e; ++i) {
                if (entities.int32(e, 0xba + 4 * i) == 0) continue;
                if (last_t < 0) continue;
                for (int32_t j = 0; j <= last_t; ++j) {
                    if (entities.int32(t, 0xba + 4 * j) == 0) {
                        entities.set_int32(t, 0xba + 4 * j, entities.int32(e, 0xba + 4 * i));
                        entities.set_int32(e, 0xba + 4 * i, 0);
                    }
                }
            }
        }
        apply_descriptor_stats(e); recalculate_carrier_stats(e);
        apply_descriptor_stats(t); recalculate_carrier_stats(t);
        if (e == selection.head) {
            deselect(e);
            select_add(t, true, false, local_player);
        }
    }
    set_order_mode(e, 0);
    possession_marker = 0;
    entities.set_int32(e, 0xb6, 0);
}

void MovementWorld::release_arrival(int32_t e) {
    int32_t old_owner = entities.int32(e, 0x1e4), r = entities.int32(e, 0x1e8);
    entities.set_int32(r, 0xea, 3);
    if ((entities.mode(e) == 6 || entities.mode(e) == 7) && entities.int32(r, 0xb6) != 0) set_order_mode(r, 1);
    if (!place_passenger(entities.int32(e, 0x4a), e, r, entities.x(e), entities.y(e))) return;
    int32_t owner = entities.int32(e, 0x4a);
    if (entities.int32(e, 0xca) > 0) adjust_resource_count(owner, e, -1);
    entities.set_int32(e, 0x1e4, 0);
    unload_cargo(e, Cell(entities.x(e), entities.y(e)));
    deselect(e);
    promote(e);
    int32_t side = entities.int32(e, 0x4a);
    if (side > 0 && side < PlayerTable::kCount) {
        if (alternate_resource_rules) players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), cargo_resource_value(r)));
        else if (cargo_resource_value(e) > 0) players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), 1));
    }
    if (entities.int32(r, 0x4a) == old_owner && side > 0 && side < PlayerTable::kCount) {
        int32_t carried = entities.int32(e, 0x206);
        if (alternate_resource_rules) players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), carried));
        else if (carried > 0) players.set_int32(side, 0x2fe, wrap_add(players.int32(side, 0x2fe), 1));
    }
    entities.set_int32(entities.int32(e, 0xb6), 0x1e8, 0);
    entities.set_int32(e, 0x4a, old_owner);
    int32_t type = entities.type(e);
    for (int32_t i = 0; i < 10; ++i) entities.set_int32(e, 0x102 + 4 * i, tables.executable.int32(0x4bc54c + 184 * type + 4 * i));
    recalculate_carrier_stats(e);
    entities.set_int32(r, 0x206, 0);
    apply_descriptor_stats(r); recalculate_carrier_stats(r);
    set_order_mode(e, 0);
    possession_marker = 0;
}

} // namespace ww2
