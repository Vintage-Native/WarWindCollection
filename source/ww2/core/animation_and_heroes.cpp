#include "world.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

// ===== Animation =====

int32_t MovementWorld::unit_animation_frame(int32_t e) {
    int32_t dir = entities.int32(e, 0xea);
    int32_t mode = entities.mode(e);
    int32_t anim = entities.int32(e, 8);
    auto mirror = [](int32_t d) { return d < 5 ? d : 8 - d; };

    if (mode == 6) return anim + 0x28;
    if (mode == 7) return 0x2b;

    int32_t f14e = entities.int32(e, 0x14e);
    if ((f14e & 0x40000) != 0) return 0x28;

    if ((f14e & 0x200) != 0) {
        if (mode == 0x64) return anim + 0x40;
        if (entities.type(e) == 0x1b && entities.int32(e, 0x4a) != local_player) return 0x3f;
        return 0x40;
    }
    if (mode == 0x64) return 0x44 - (anim == 5 ? 0x44 : anim);

    if ((f14e & 0x400) != 0) {
        if (anim >= 4) entities.set_int32(e, 8, 0);
        return entities.int32(e, 8) + 0x2c;
    }

    int32_t type = entities.type(e);
    if (type == 9) {
        int32_t md = mirror(dir);
        if (mode >= 1 && mode <= 5) {
            if (anim < 4) return anim + 4 * md;
            if (anim < 8) return anim + 4 * md + 0x10;
            return 4 * md - anim + 0xb;
        }
        if (mode == 0x7f) return 4 * md - anim + 3;
        return 4 * md;
    }

    if (type == 0x3d) {
        int32_t x = entities.x(e), y = entities.y(e);
        if (terrain_class(x, y) == 2 && occupant(4, x, y) == 0) {
            int32_t o5 = occupant(5, x, y);
            if (o5 == 0 || entities.int32(o5, 8) == 0) return 0x2c;
        }
    }

    int32_t flags = entities.flags(e);
    if (mode == 0xab || mode == 0xac) {
        if (type == 0x55 || type == 0x54) return anim + 0x2d;
        if (dir == 1 && entities.category(e) == 1) return anim + 0x36;
        if (dir == 3 && entities.category(e) == 2) return anim + 0x20;
    } else if (type == 0x55 || type == 0x54) {
        if (mode >= 1 && mode <= 5) return 0x14;
        if (mode == 0x66 || (flags & 0x200000) != 0) return anim % 2;
        if ((flags & 0x40) != 0 || status_index(e, 0) != 0) return 0x2c;
    } else {
        if ((flags & 0x40) != 0 || status_index(e, 0) != 0) return 4 * mirror(dir);
        bool is_action = (mode >= 1 && mode <= 5) || (mode >= 0xb0 && mode <= 0xd7) ||
                         (mode >= 0x50 && mode <= 0x62) || (mode >= 0xe6 && mode <= 0xef) ||
                         mode == 0x22 || mode == 0xb || mode == 0xf1 || mode == 0x11;
        if (is_action && (flags & 2) == 0 && (f14e & 0x2000) == 0) {
            bool show = true;
            if (mode >= 1 && mode <= 5 && (flags & 0x10) == 0) {
                int32_t t = entities.int32(e, 0xb6);
                Cell aim = (t != 0)
                    ? aim_cell(e, t)
                    : Cell(static_cast<int16_t>(entities.int32(e, 0x146)),
                           static_cast<int16_t>(entities.int32(e, 0x142)));
                show = range_result(e, t, aim) != 0;
            }
            if (show) {
                int32_t md = mirror(dir);
                if (type == 2) {
                    if (anim >= 5) return 4 * md;
                    return (anim % 2 == 0 ? 0 : 3) + 4 * md + 0x14;
                }
                if (type == 0x55 || type == 0x54) return 4 * md + 0x14;
                return anim + 4 * md + 0x14;
            }
        }
    }

    if (mode == 0x66 || (flags & 0x200000) != 0) {
        if (type == 0x1c || type == 0x1d) return anim + 0x2c;
        int32_t md = mirror(dir);
        if (mode >= 1 && mode <= 5 && status_index(e, 2) == 0 && tables.executable.int32(0x4bc548 + 184 * type) == 5) {
            return anim + 2 * md + 0x14;
        }
        return anim + 2 * md + 0x2c;
    }

    if ((flags & 2) != 0) {
        if (type == 0x55 || type == 0x54) {
            int32_t f = anim <= 2 ? anim : (8 - anim) % 2;
            return f + 4 * mirror(dir);
        }
        if (type == 0x1c || type == 0x1d) return anim + 0x2c;
        if (tables.executable.int32(0x4bc580 + 184 * type) != 0) return anim + 4 * mirror(dir);
        int32_t f = anim <= 2 ? anim : (8 - anim) % 4;
        return f + 4 * mirror(dir);
    }

    if (type == 2 && mode == 0xb) {
        int32_t md = mirror(dir);
        if (anim <= 4) return 4 * md;
        return (anim % 2 == 0 ? 3 : 0) + 4 * md + 0x14;
    }
    if (mode == 0x43 || mode == 0x44) return anim;
    if (type == 0x55 || type == 0x54) return 0x2c;
    if (type == 0x1c || type == 0x1d) {
        int32_t next = (anim + 1) % 4;
        entities.set_int32(e, 8, next);
        return next;
    }
    int32_t f = anim <= 2 ? anim : (8 - anim) % 4;
    return f + 4 * mirror(dir);
}

int32_t MovementWorld::vehicle_animation_frame(int32_t e) {
    int32_t dir = entities.int32(e, 0xea);
    if (entities.int32(e, 0xca) == 0) return 0x14;
    if (entities.int32(e, 0x4a) == 0) return 0x15;
    if (entities.type(e) == 0x1a) dir = 0;
    int32_t mode = entities.mode(e);
    int32_t anim = entities.int32(e, 8);
    int32_t md = dir < 5 ? dir : 8 - dir;
    if (mode == 0xab || mode == 0xac) {
        entities.set_int32(e, 0xea, 3);
        return wrap_add(anim, 0x20);
    }
    if (mode == 0xae || mode == 0xaf) return wrap_add(anim, 0x16);
    int32_t flags = entities.flags(e);
    if (mode >= 1 && mode <= 5 && (entities.int32(e, 0x5a) & 2) != 0 && (flags & 2) == 0 &&
        (entities.int32(e, 0x14e) & 0x2000) == 0 && (flags & 0x2000) == 0) {
        bool fire = true;
        if ((flags & 0x10) == 0) {
            int32_t t = entities.int32(e, 0xb6);
            Cell aim = (t != 0)
                ? aim_cell(e, t)
                : Cell(static_cast<int16_t>(entities.int32(e, 0x146)),
                       static_cast<int16_t>(entities.int32(e, 0x142)));
            fire = range_result(e, t, aim) != 0;
        }
        return fire ? wrap_add(wrap_add(anim, wrap_mul(2, md)), 0xa) : 0;
    }
    if (mode == 0x66 || (flags & 0x200000) != 0) return wrap_add(wrap_add(anim, wrap_mul(2, md)), 0x16);
    if ((flags & 2) != 0 && (entities.int32(e, 0x5a) & 1) == 0) return wrap_add(anim & 3, wrap_mul(2, md));
    if ((flags & 0x40) != 0) return wrap_mul(2, md);
    return wrap_add(anim & 3, wrap_mul(2, md));
}

std::optional<int32_t> MovementWorld::on_screen_unit_frame(int32_t e) {
    int32_t cat = entities.category(e);
    if (cat != 1 && cat != 2) return std::nullopt;
    int32_t x = entities.x(e), y = entities.y(e);
    if (y < camera_cell.y - 1 || y > camera_cell.y + 0x15 ||
        x < camera_cell.x - 1 || x > camera_cell.x + 0x19) return std::nullopt;
    int32_t cx = x >> 1, cy = y >> 1;
    bool fog = (cx >= 0 && cx < 64 && cy >= 0 && cy < 64) &&
               ((visibility.get(static_cast<size_t>(2 * cy + (cx >> 5))) & VisibilityMemory::bit(cx)) != 0);
    if (cat == 1 && fog) return std::nullopt;
    if (tables.unit_class(entities.type(e)) == 1 && fog) return std::nullopt;
    return unit_animation_frame(e);
}

// ===== HeroRoster =====

bool MovementWorld::is_hero_type_45a810(int32_t type, int32_t faction) const {
    uint32_t i = static_cast<uint32_t>(wrap_sub(type, 0xc));
    if (i > 0x39u) return false;
    uint8_t k = tables.executable.byte(0x45a880 + static_cast<int32_t>(i));
    return k < 4 && faction == static_cast<int32_t>(k) + 1;
}

std::optional<std::pair<int32_t, int32_t>> MovementWorld::hero_range(int32_t faction) const {
    switch (faction) {
    case 1: return std::make_pair(0xc, 2);
    case 2: return std::make_pair(0x1f, 2);
    case 3: return std::make_pair(0x31, 3);
    case 4: return std::make_pair(0x42, 4);
    default: return std::nullopt;
    }
}

void MovementWorld::copy_into_roster(int32_t k, int32_t e) {
    const uint8_t* src = entities.raw_record(e);
    std::memcpy(hero_roster_8b0a30.data() + 640 * k, src, 640);
    for (int32_t s = 0; s < 3; ++s) {
        int32_t cid = entities.int32(e, 0xba + 4 * s);
        const uint8_t* csrc = entities.raw_record(cid);
        std::memcpy(hero_cargo_74d3e0.data() + 0x780 * k + 0x280 * s, csrc, 640);
    }
}

int32_t MovementWorld::roster_int32(int32_t k, int32_t off) const {
    return read_i32_le(hero_roster_8b0a30.data() + 640 * k + off);
}

int32_t MovementWorld::cargo_int32(int32_t k, int32_t s, int32_t off) const {
    return read_i32_le(hero_cargo_74d3e0.data() + 0x780 * k + 0x280 * s + off);
}

void MovementWorld::save_hero_roster_45afe0() {
    int32_t local = local_player;
    int32_t faction = players.int32(local, 0x2a);
    auto range = hero_range(faction);
    if (!range) {
        diagnostics.push_back({0x45b055, faction});
        return;
    }
    for (int32_t id = 1; id < 2048 && id < entities.count(); ++id) {
        int32_t type = entities.type(id);
        if (!is_hero_type_45a810(type, faction) || entities.category(id) != 1 ||
            entities.int32(id, 0x4a) != local_player) continue;
        int32_t k = type - range->first;
        copy_into_roster(k, id);
        if (type == static_cast<int32_t>(leader_type_4c5588) && players.int32(1, 0x37e) == 0) {
            players.set_int32(1, 0x37e, id);
            entities.set_int32(id, 0xca, tables.executable.int32(0x4bc4d4 + 0xb8 * type));
        }
    }
    if (mission_index != 0) return;
    for (int32_t k = 0; k < range->second; ++k) {
        if (roster_int32(k, 0) == static_cast<int32_t>(leader_type_4c5588)) continue;
        auto made = create_unit(range->first + k, 1, 0, 0, 0, 4, local_player);
        int32_t e = made.value_or(0);
        if (!made) diagnostics.push_back({0x45b20b, range->first + k});
        players.set_int32(local_player, 0x36e, wrap_add(players.int32(local_player, 0x36e), 1));
        entities.set_int32(e, 0xca, tables.executable.int32(0x4bc4d4 + 0xb8 * entities.type(e)));
        copy_into_roster(k, e);
        remove_entity(e);
    }
}

void MovementWorld::restore_hero_roster_45abe0() {
    int32_t local = local_player;
    int32_t faction = players.int32(local, 0x2a);
    auto range = hero_range(faction);
    if (!range) {
        diagnostics.push_back({0x45ac2b, faction});
        return;
    }
    for (int32_t id = 1; id < 2048 && id < entities.count(); ++id) {
        if (!is_hero_type_45a810(entities.type(id), faction) || entities.category(id) != 1 ||
            entities.int32(id, 0x4a) != local_player) continue;
        int32_t mode = entities.int32(id, 0x13a);
        if (mode == 6 || mode == 7) {
            entities.clear_record(id);
            paths.erase(id);
            entities.held_cell.erase(id);
            diagnostics.push_back({0x45ac98, id});
            continue;
        }
        int32_t k = entities.type(id) - range->first;
        for (int32_t s = 0; s < 3; ++s) {
            if (roster_int32(k, 0xba + 4 * s) != 0) {
                int32_t item = make_item(cargo_int32(k, s, 0), 0, 0, cargo_int32(k, s, 0x62)).value_or(0);
                entities.set_int32(id, 0xba + 4 * s, item);
                set_flag(item, 0x56, 0x20, true);
            }
        }
        for (int32_t j = 0; j < 12; ++j) {
            entities.set_int32(id, 0x102 + 4 * j, roster_int32(k, 0x102 + 4 * j));
        }
        entities.set_int32(id, 0xc, 0);
        entities.set_int32(id, 8, 0);
        entities.set_int32(id, 0x18, 0);
        for (int32_t j = 0; j < 0xb; ++j) entities.set_int32(id, 0x1c + 4 * j, 0);
        entities.set_int32(id, 0x56, entities.flags(id) | static_cast<int32_t>(0x80000040u));
        set_flag(id, 0x56, 1, false);
        set_flag(id, 0x56, 1, false);
        entities.set_int32(id, 0x62, roster_int32(k, 0x62));
        entities.set_int32(id, 0x5a, 0);
        entities.set_int32(id, 0xb6, 0);
        entities.set_int32(id, 0xd6, 0);
        entities.set_int32(id, 0xda, 0);
        paths.erase(id);
        entities.held_cell.erase(id);
        entities.set_int32(id, 0x13a, 0);
        entities.set_int32(id, 0x13e, 0);
        entities.set_int32(id, 0xca, entity_value(id));
        static constexpr int32_t kOffs[10] = {0xe6, 0xee, 0xf2, 0xf6, 0xfa, 0xfe, 0x132, 0x136, 0xfa, 0x14e};
        for (int32_t off : kOffs) entities.set_int32(id, off, roster_int32(k, off));
        entities.set_int8(id, 0x17c, hero_roster_8b0a30[static_cast<size_t>(640 * k + 0x17c)]);
        entities.set_int8(id, 0x17d, hero_roster_8b0a30[static_cast<size_t>(640 * k + 0x17d)]);
    }
}

// ===== CampaignLeader =====

int32_t MovementWorld::leader_in_cargo(int32_t faction, int32_t v) const {
    for (int32_t i = 0; i < 4; ++i) {
        int32_t p = entities.int32(v, 0xba + 4 * i);
        int32_t t = entities.type(p);
        switch (faction) {
        case 1: if (t == 0xc || t == 0xd) return p; break;
        case 2: if (t == 0x1f || t == 0x20) return p; break;
        case 3: if (t >= 0x31 && t <= 0x33) return p; break;
        case 4: if (t >= 0x42 && t <= 0x45) return p; break;
        default: break;
        }
    }
    return 0;
}

void MovementWorld::place_mission_leader(int32_t mx, int32_t my, int32_t mission,
                                         bool flag4c5fb8, bool hero_roster) {
    if (players.int32(1, 0x37e) != 0) return;
    int32_t faction = players.int32(1, 0x2a);
    int32_t found = occupant(1, mx, my);
    if (found == 0) {
        int32_t v = occupant(2, mx, my);
        if (v != 0) found = leader_in_cargo(faction, v);
    }
    auto max_hp = [&](int32_t id) { return tables.executable.int32(0x4bc4d4 + 0xb8 * entities.type(id)); };
    auto create = [&](int32_t type) -> int32_t {
        if (mx < 0 || mx >= 128 || my < 0 || my >= 128) {
            diagnostics.push_back({0x427630, type});
            return 0;
        }
        return create_unit(type, 1, 0, mx, my, 4, local_player).value_or(0);
    };
    if ((mission == 0 || flag4c5fb8) && found == 0) {
        int32_t type = -1;
        if (faction == 1) type = 0xc;
        else if (faction == 2) type = 0x1f;
        else if (faction == 3) type = 0x31;
        else if (faction == 4) type = 0x42;
        if (type >= 0) {
            int32_t id = create(type);
            players.set_int32(1, 0x37e, id);
            leader_type_4c5588 = static_cast<uint8_t>(type);
            entities.set_int32(id, 0xca, max_hp(id));
        }
        if (hero_roster) save_hero_roster_45afe0();
    } else if (mission == 0) {
        if (found != 0) {
            players.set_int32(1, 0x37e, found);
            entities.set_int32(found, 0xca, max_hp(found));
            leader_type_4c5588 = static_cast<uint8_t>(entities.type(found));
            if (hero_roster) save_hero_roster_45afe0();
        }
    } else if (mission > 0) {
        if (found != 0) {
            players.set_int32(1, 0x37e, found);
            entities.set_int32(found, 0xca, max_hp(found));
            leader_type_4c5588 = static_cast<uint8_t>(entities.type(found));
        } else {
            int32_t id = create(leader_type_4c5588);
            players.set_int32(1, 0x37e, id);
            entities.set_int32(id, 0xca, max_hp(id));
        }
        if (hero_roster) restore_hero_roster_45abe0();
    }
    int32_t leader = players.int32(1, 0x37e);
    int32_t lx = entities.x(leader), ly = entities.y(leader);
    int32_t v = occupant(2, lx, ly);
    if (v == 0 || !board_vehicle_49b850(v, leader)) return;
    remove_occupant(leader, lx, ly);
    entities.set_int32(leader, 0x56, entities.flags(leader) | 0x20);
    entities.set_int32(v, 0xf6, stat_f6(v));
    transfer_ownership_49b320(v, entities.int32(v, 0x4a) - 1, entities.int32(leader, 0x4a) - 1);
    int32_t owner = entities.int32(leader, 0x4a);
    entities.set_int32(v, 0x4a, owner);
    if (owner != 0) {
        int32_t key = 0x106 + 4 * entities.type(v);
        players.set_int32(owner, key, wrap_add(players.int32(owner, key), 1));
    }
    set_order_mode(leader, 0);
    entities.set_int32(leader, 0x14e, entities.int32(leader, 0x14e) & ~0x80);
}

bool MovementWorld::board_vehicle_49b850(int32_t v, int32_t e) {
    if ((entities.flags(v) & 2) != 0) return false;
    int32_t slot = 0;
    for (int32_t s : {0xba, 0xbe, 0xc2, 0xc6}) {
        if (entities.int32(v, s) == 0) { slot = s; break; }
    }
    if (slot == 0) return false;
    entities.set_int32(v, slot, e);
    stop_unit(e);
    entities.set_int32(v, 8, 1);
    if (boarding_sprite(e, entities.int32(e, 0x4a)) != 0) {
        int32_t base = tables.executable.int32(0x4c5f90 + 4 * wall_sprite_option);
        entities.set_int32(v, 0x52, base + entities.type(v));
    }
    return true;
}

void MovementWorld::transfer_ownership_49b320(int32_t e, int32_t from, int32_t to) {
    if (to == from || to >= 12) return;
    if (from >= 0 && from < 12) {
        int32_t p = from + 1;
        int32_t p72 = entities.int32(e, 0x72), p76 = entities.int32(e, 0x76);
        if (players.int32(p, 0x38a) == e) players.set_int32(p, 0x38a, p76);
        if (players.int32(p, 0x38e) == e) players.set_int32(p, 0x38e, p72);
        if (p72 != 0) entities.set_int32(p72, 0x76, p76);
        if (p76 != 0) entities.set_int32(p76, 0x72, entities.int32(e, 0x72));
        int32_t p6a = entities.int32(e, 0x6a), p6e = entities.int32(e, 0x6e);
        if (players.int32(p, 0x382) == e) players.set_int32(p, 0x382, p6e);
        if (players.int32(p, 0x386) == e) players.set_int32(p, 0x38e, p6a); // 0x49b3fe original quirk
        if (p6a != 0) entities.set_int32(p6a, 0x6e, p6e);
        if (p6e != 0) entities.set_int32(p6e, 0x6a, entities.int32(e, 0x6a));
    }
    for (int32_t offset : {0x76, 0x72, 0x6e, 0x6a}) entities.set_int32(e, offset, 0);
    if (to >= 0) {
        int32_t p = to + 1;
        bool set_bit = (local_player - to == 1) || ((players.int32(p, 0x32e) & 2) != 0 && network_game_active) || session_mode == 0;
        constexpr int32_t kFlag = static_cast<int32_t>(0x80000000u);
        entities.set_int32(e, 0x56, set_bit ? (entities.flags(e) | kFlag) : (entities.flags(e) & ~kFlag));
        if (players.int32(p, 0x38a) != 0) {
            int32_t tail = players.int32(p, 0x38e);
            entities.set_int32(tail, 0x76, e);
            entities.set_int32(e, 0x72, tail);
        } else {
            players.set_int32(p, 0x38a, e);
        }
        players.set_int32(p, 0x38e, e);
        if (players.int32(p, 0x382) != 0) {
            int32_t tail = players.int32(p, 0x386);
            entities.set_int32(tail, 0x6e, e);
            entities.set_int32(e, 0x6a, tail);
        } else {
            players.set_int32(p, 0x382, e);
        }
        players.set_int32(p, 0x386, e);
    }
    entities.set_int32(e, 0x4a, to + 1);
}

// ===== LeaderAbilities =====

bool MovementWorld::click_leader_ability(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    int32_t leader = players.int32(local_player, 0x37e);
    int32_t capabilities = tables.executable.int32(0x4bc564 + 184 * entities.type(leader));
    if (capabilities == -1) return false;
    int32_t message = 0;
    if (x >= 514 && x <= 534 && y >= 72 && y <= 88 && (capabilities & 0x10000000) != 0) message = 0x6a;
    else if (x >= 492 && x <= 512 && y >= 56 && y <= 72 && (capabilities & 0x20000000) != 0) message = 0x6b;
    else if (x >= 492 && x <= 512 && y >= 72 && y <= 88 && (capabilities & 0x40000000) != 0) message = 0x6c;
    else if (x >= 514 && x <= 534 && y >= 56 && y <= 72 && (static_cast<uint32_t>(capabilities) & 0x80000000u) != 0) message = 0x6d;
    else return false;
    post(leader, message, 0, 0, !network_orders.has_value());
    return true;
}

void MovementWorld::activate_leader_ability(int32_t entity, int32_t message) {
    int32_t e = entity & 0xffff;
    int32_t index = message - 0x6a;
    if (index < 0 || index >= 4) return;
    int32_t owner = entities.int32(e, 0x4a) & 0xffff;
    if (!pay(owner, 0, index == 2 ? 1250 : 2500, 0, 0)) return;
    int32_t full_owner = entities.int32(e, 0x4a);
    if (full_owner != 0 && (players.int32(full_owner, 0x32e) & 2) != 0 && session_mode == 0 && mission_index < 2) return;
    int32_t kind = 0x1c + index;
    remove_status(e + 0x800, kind);
    set_flag(e, 0x5a, index == 3 ? 0x20000000 : static_cast<int32_t>(0x10000000u << index), false);
    add_status(e + 0x800, half_scaled_timer(4), kind);
    if (owner == local_player) {
        if (on_music_cue) on_music_cue(MusicStopCue{});
        static constexpr int32_t kMusicKind[4] = {2, 3, 4, 1};
        int32_t music_kind = kMusicKind[index];
        int32_t leader = players.int32(local_player, 0x37e);
        if (auto voice = leader_event_voice(entities.type(leader), music_kind)) {
            if (on_sound_cue) on_sound_cue(SoundPlayCue{*voice, false});
        }
        static constexpr int32_t kBase[4] = {0x0e, 0x16, 0x0a, 0x12};
        if (on_music_cue) on_music_cue(MusicPlayCue{kBase[music_kind - 1] + entity_faction(e), true});
    }
    if (owner != 0) {
        players.set_int32(owner, 0x32e, players.int32(owner, 0x32e) | static_cast<int32_t>(0x10000000u << index));
    }
    selection.refresh_flags |= 1;
    if (index == 1 || index == 3) {
        int32_t u = live_entity_head;
        while (u != 0) {
            if (entities.int32(u, 0x4a) == owner && entities.category(u) == 1) {
                if (index == 1) {
                    int32_t hp = wrap_add(entities.int32(u, 0xca), 10);
                    entities.set_int32(u, 0xca, std::min(entity_value(u), hp));
                } else {
                    int32_t mana = wrap_add(entities.int32(u, 0xe6), 30);
                    int32_t maximum = tables.executable.int32(0x4bc518 + 184 * entities.type(u));
                    entities.set_int32(u, 0xe6, std::min(maximum, mana));
                }
                if ((entities.flags(u) & 1) != 0) selection.refresh_flags |= 4;
            }
            u = entities.int32(u, 0x96);
        }
    }
}

} // namespace ww2
