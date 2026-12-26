#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace ww2 {

int32_t MovementWorld::entity_value(int32_t e) const {
    int32_t cat = entities.category(e);
    int32_t val = e;
    if (cat == 1 || cat == 2) val = tables.exe->i32(0x4bc4d4u + 184u * static_cast<uint32_t>(entities.type(e)));
    else if (cat == 3) val = tables.exe->i32(0x4ca5ccu + 110u * static_cast<uint32_t>(entities.type(e)));
    if ((entities.i32(e, 0x14e) & 1) != 0) val = wrap_add(val, 10);
    return val;
}

int32_t MovementWorld::entity_capacity(int32_t e) const {
    int32_t fl = entities.i32(e, 0x14e);
    int32_t val = tables.exe->i32(0x4bc544u + 184u * static_cast<uint32_t>(entities.type(e)));
    if ((fl & 4) != 0) val = wrap_add(val, 1);
    if ((fl & 0x08000000) != 0) val = wrap_add(val, 1);
    if ((fl & 0x22400000) != 0) val = 0;
    return std::max<int32_t>(0, val);
}

int32_t MovementWorld::find_building_defender(int32_t source, int32_t b) const {
    if (source < 1 || source > 0x800 || b < 1 || b > 0x800 || entities.category(b) != 3) return 0;
    auto [w, h] = tables.building_size(entities.type(b));
    int32_t ex = entities.x(b), ey = entities.y(b);
    int32_t b_owner = entities.i32(b, 0x4a);
    int32_t max_x = ex + w, max_y = ey + h;
    for (int32_t x = ex; x <= max_x; ++x) {
        for (int32_t y = max_y; y >= ey; --y) {
            int32_t u = occupant(1, x, y);
            if (u != 0 && entities.i32(u, 0x4a) == b_owner) return u;
        }
    }
    return 0;
}

bool MovementWorld::damage(int32_t source, int32_t e, int32_t amount, bool armor, bool hit) {
    update_scenario_byte(source, e);
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
    if (amount < 0) return false;
    if ((entities.i16(e, 0x48) & 0x800) != 0) return false;
    if (entities.i32(e, 0x4a) == entities.i32(source, 0x4a) && friendly_fire_4bbd80 == 0) return false;
    if (tables.unit_flags(entities.type(e)) == 0x80 && (entities.flags(e) & 0x200000) == 0
        && (entities.category(e) != 2 || entities.i32(e, 0x4a) != 0)) {
        post(e, 0xab, 0, wrap_add(wrap_mul(entities.y(e), 128), entities.x(e)), true);
    }
    int32_t src_cat = entities.category(source);
    int32_t owner = entities.i32(e, 0x4a);
    int32_t src_owner = entities.i32(source, 0x4a);
    if (src_cat == 1 || src_cat == 2) {
        if (src_owner == local_player || owner == local_player) {
            int32_t hx = entities.x(source) / 2, hy = entities.y(source) / 2;
            int32_t slot = hx / 32 + 2 * hy;
            visibility.set(slot, visibility.get(slot) & ~VisibilityMemory::bit(hx));
        }
        mark_fighting(source);
    }
    if (src_cat == 8) {
        mark_fighting(e);
        if (owner > 0 && owner < 13 && (players.i32(owner, 0x32e) & 2) != 0) {
            ai_hit_reaction(e, entities.i32(source, 0x62), 0);
        }
    } else if (armor) {
        amount = std::max<int32_t>(0, wrap_sub(amount, entities.i32(e, 0xf2)));
    }

    int32_t target_cat = entities.category(e);
    switch (target_cat) {
        case 1: {
            int32_t mode = entities.mode(e);
            if (mode == 6 || mode == 7 || (entities.flags(e) & 0x20) != 0) break;
            if (players.i32(local_player, 0x37e) == e) selection.refresh_flags |= 1;
            if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
            int32_t rem = wrap_sub(entities.i32(e, 0xca), amount);
            if (rem > 0) {
                entities.set_i32(e, 0xca, rem);
                if ((entities.i32(e, 0x14e) & 0x200) != 0 && mode != 100) {
                    set_order_mode(e, 100);
                    entities.set_i32(e, 0x1e4, 0);
                }
                if (entities.i32(e, 0x4a) == local_player) hud_attack_countdown = 5;
                break;
            }
            if (entities.i32(source, 0xb6) == e) cancel_target_order(source, 0);
            int32_t src_type = entities.type(source);
            if (src_type == 0 || src_type == 2) kill_tally_4c5ea4 = (kill_tally_4c5ea4 + 1) & 0xff;
            if (src_type == 0x18) entities.set_i32(entities.i32(source, 0x1e8), 0xb6, source);
            clear_timed_effects(e, true);
            if (owner != src_owner) {
                if (src_owner >= 1 && src_owner <= 8) {
                    players.add_i32(src_owner, 0x362, 1);
                    int32_t sc = wrap_add(players.i32(src_owner, 0x326), entity_value(e));
                    players.set_i32(src_owner, 0x326, sc >= 5000 ? 5000 : sc);
                    if (src_owner == local_player) selection.refresh_flags |= 1;
                }
                if (owner >= 1 && owner <= 8) {
                    int32_t sc = wrap_sub(players.i32(owner, 0x326), entity_value(e));
                    players.set_i32(owner, 0x326, sc > 0 ? sc : 0);
                    if (src_owner == local_player) selection.refresh_flags |= 1;
                }
                if (owner != 0 && src_owner != 0) {
                    int32_t owner_leader = (owner > 0 && owner < 13)
                        ? players.i32(owner, 0x37e)
                        : tables.exe->i32(0x8ee45cu + 0x6e2u * static_cast<uint32_t>(owner));
                    if (owner_leader == e && src_owner > 0 && src_owner < 13) {
                        players.set_i32(src_owner, 0x326, 5000);
                    }
                }
            }
            entities.set_i32(e, 0xca, 0);
            kill_unit(e, true);
            if (entities.i32(source, 0x4a) == local_player) hud_kill_countdown = 50;
            if (entities.i32(e, 0x4a) == local_player) hud_attack_countdown = 5;
            break;
        }
        case 2: {
            int32_t hp = entities.i32(e, 0xca);
            int32_t rem = wrap_sub(hp, amount);
            entities.set_i32(e, 0xca, rem);
            if (rem <= 0) {
                entities.set_i32(e, 0xca, 0);
                if (hp > 0) destroy_vehicle(e, source);
                if (entities.i32(source, 0xb6) == e) cancel_target_order(source, 0);
            } else if (entities.i32(e, 0x4a) == local_player) {
                hud_attack_countdown = 5;
            }
            break;
        }
        case 3: {
            int32_t btype = entities.type(e);
            if (btype == 0x28) return false;
            int32_t hp = entities.i32(e, 0xca);
            if (hp <= 0) {
                if (entities.i32(e, 0x4a) == local_player) hud_attack_countdown = 5;
                if (entities.i32(source, 0xb6) == e) {
                    int32_t nt = find_building_defender(source, e);
                    if (nt != 0 && entities.i32(source, 0xb6) == e) entities.set_i32(source, 0xb6, nt);
                    else cancel_target_order(source, 0);
                }
                break;
            }
            int32_t rem = wrap_sub(hp, amount);
            entities.set_i32(e, 0xca, rem);
            if (rem > 0) {
                if (entities.i32(e, 0x4a) == local_player) hud_attack_countdown = 5;
                break;
            }
            entities.set_i32(e, 0xca, 0);
            if (entities.i32(source, 0xb6) == e) {
                int32_t nt = find_building_defender(source, e);
                if (nt != 0 && entities.i32(source, 0xb6) == e) entities.set_i32(source, 0xb6, nt);
                else cancel_target_order(source, 0);
            }
            if (owner != src_owner) {
                int32_t max_hp = tables.exe->i32(0x4ca5ccu + 110u * static_cast<uint32_t>(btype));
                if (src_owner >= 1 && src_owner <= 8) {
                    players.add_i32(src_owner, 0x366, 1);
                    int32_t sc = wrap_add(players.i32(src_owner, 0x326), max_hp);
                    players.set_i32(src_owner, 0x326, sc >= 5000 ? 5000 : sc);
                }
                if (owner >= 1 && owner <= 8) {
                    int32_t sc = wrap_sub(players.i32(owner, 0x326), max_hp);
                    players.set_i32(owner, 0x326, sc > 0 ? sc : 0);
                    players.add_i32(owner, 0x376, -1);
                    players.add_i32(owner, 0x36u + 4u * static_cast<size_t>(btype), -1);
                }
            }
            if (owner > 0 && owner < 13) {
                switch (btype) {
                    case 0x00: case 0x0a: case 0x15: case 0x1f:
                        players.add_i32(owner, 0x302, alternate_resource_rules ? -4 : -5);
                        break;
                    case 0x01: case 0x0b: case 0x16: case 0x20:
                        players.add_i32(owner, 0x31a, -0x32);
                        players.add_i32(owner, 0x306, -0x32);
                        players.add_i32(owner, 0x2fa, -0x4e20);
                        break;
                    case 0x02: case 0x0c: case 0x17: case 0x21:
                        players.add_i32(owner, 0x31a, -0x64);
                        players.add_i32(owner, 0x306, -0x64);
                        players.add_i32(owner, 0x2fa, -0x7530);
                        break;
                    case 0x09: case 0x14:
                        players.add_i32(owner, 0x31a, -0x32);
                        players.add_i32(owner, 0x306, -0x32);
                        players.add_i32(owner, 0x2fa, -0x2710);
                        break;
                    case 0x13: case 0x1e:
                        players.add_i32(owner, 0x316, -7);
                        players.add_i32(owner, 0x302, alternate_resource_rules ? -4 : -5);
                        break;
                    default: break;
                }
            }
            transfer_repaired_building(e, 0);
            entities.set_i32(e, 0x4a, 0);
            release_targeters_of(e);
            entities.set_i32(e, 0x10, 0);
            remove_status(e, 8);
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x100);
            add_status(e, btype == 0x2b ? 0x30 : 0x1e0, 8);
            if (entities.i32(e, 0x4a) == local_player) hud_attack_countdown = 5;
            break;
        }
        case 6: {
            int32_t t6 = entities.type(e);
            if (t6 != 0x1d && t6 != 0x1e && t6 != 0x12) { hit = false; break; }
            int32_t rem = wrap_sub(entities.i32(e, 0xca), amount);
            if (rem > 0) {
                entities.set_i32(e, 0xca, rem);
            } else {
                entities.set_i32(e, 0xca, 0);
                if (entities.i32(source, 0xb6) == e) cancel_target_order(source, 0);
                delete_entity(e);
            }
            break;
        }
        case 4:
        case 5: {
            int32_t rem = wrap_sub(entities.i32(e, 0xca), amount);
            if (rem > 0) {
                entities.set_i32(e, 0xca, rem);
            } else {
                entities.set_i32(e, 0xca, 0);
                if (entities.i32(source, 0xb6) == e) cancel_target_order(source, 0);
                int16_t x = entities.i16(e, 0x4e), y = entities.i16(e, 0x50);
                delete_entity(e);
                for (int32_t dx = 0; dx < 2; ++dx) {
                    for (int32_t dy = 0; dy < 2; ++dy) {
                        int32_t cx = static_cast<int16_t>(x + dx), cy = static_cast<int16_t>(y + dy);
                        refresh_cell(cx, cy);
                        int32_t idx = wrap_add(wrap_mul(cy, 128), cx);
                        int32_t head = (idx >= 0 && idx < 16384) ? (occupants[static_cast<size_t>(idx)] & 0xffff) : 0;
                        while (head != 0) {
                            int32_t o = tower_redirect(source, head);
                            if (o == 0) break;
                            int32_t oc = entities.category(o);
                            int32_t next = (oc == 3) ? 0 : (entities.next_occupant(o, cx, cy) & 0xffff);
                            if (oc < 1 || oc > 2) delete_entity(e);
                            head = next;
                        }
                    }
                }
            }
            break;
        }
        default: break;
    }

    if (source != 0 && (target_cat == 1 || target_cat == 2)) {
        bool src_flying = (entities.flags(source) & 0x200000) != 0;
        int32_t class548 = tables.exe->i32(0x4bc548u + 184u * static_cast<uint32_t>(entities.type(e)));
        if ((src_flying && class548 >= 8) || ((entities.flags(e) & 0x200000) != 0 && tables.unit_flags(entities.type(e)) != 0x80)) {
            (void)flee_instead(e, Cell(entities.x(source), entities.y(source)));
        }
    }
    if (amount != 0 && hit) {
        if (target_cat == 3) {
            entities.set_i32(e, 0x14, entities.i32(source, 0x146) * 1000 + entities.i32(source, 0x142));
        } else {
            entities.set_i32(e, 0x14, entities.x(e) * 1000 + entities.y(e));
        }
        int32_t src_class = tables.exe->i32(0x4bc548u + 184u * static_cast<uint32_t>(entities.type(source)));
        entities.set_i32(e, 0x10, (src_class == 6 || src_class == 7) ? 4 : 1);
    }
    return entities.i32(e, 0xca) == 0;
}

void MovementWorld::mark_fighting(int32_t e) {
    remove_status(e + 0x800, 0x10);
    entities.set_i32(e, 0x56, entities.flags(e) | 0x800);
    add_status(e + 0x800, 0xa0, 0x10);
}

void MovementWorld::end_fighting(int32_t e) {
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x800);
    if ((entities.flags(e) & 1) != 0 && entities.i32(e, 0x4a) != local_player) deselect(e);
}

void MovementWorld::clear_timed_effects(int32_t e, bool all) {
    auto clear = [&](int32_t mask, int32_t kind, int16_t equip) -> bool {
        if ((entities.i32(e, 0x5a) & mask) == 0 && !all) return false;
        remove_status(e, kind);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~mask);
        entities.set_i16(e, 0x48, static_cast<int16_t>(entities.i16(e, 0x48) & ~equip));
        return true;
    };
    if (clear(0x20000, 0x11, 0x400)) {
        entities.set_i32(e, 0xfa, stat_fa(e));
        entities.set_i32(e, 0xf2, stat_armor(e));
    }
    (void)clear(0x800000, 0x17, 0x20);
    if (clear(0x100000, 0x14, 8)) {
        entities.set_i32(e, 0x136, stat_speed(e));
        entities.set_i32(e, 0xf2, stat_armor(e));
    }
    if (clear(0x400000, 0x16, 0x80)) entities.set_i32(e, 0xf6, stat_f6(e));
    (void)clear(0x40000, 0x12, 2);
    (void)clear(0x80, 7, 1);
    if (clear(0x80000, 0x13, 4)) {
        if ((entities.i32(e, 0x14e) & 0x200) != 0) set_order_mode(e, 100);
        if (all) {
            remove_status(e, 0x15);
            entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x200000);
            entities.set_i16(e, 0x48, static_cast<int16_t>(entities.i16(e, 0x48) & ~0x10));
        }
    }
    (void)clear(0x1000000, 0x18, 0x200);
    if (((entities.i32(e, 0x5a) & 0x2000000) != 0 || all) && (entities.i16(e, 0x48) & 0x100) != 0) {
        remove_status(e, 0x19);
        entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x2000000);
        entities.set_i32(e, 0x56, entities.flags(e) & 0x7fffffff);
        int32_t mode = entities.mode(e), owner = entities.i32(e, 0x4a);
        if (mode != 6 && mode != 7 && owner != 0) {
            if (owner > 0 && owner < 13) {
                players.add_i32(owner, 0x106u + 4u * static_cast<size_t>(entities.type(e)), -1);
                players.add_i32(owner, 0x36e, -1);
                players.add_i32(owner, 0x36a, -1);
            } else {
                diagnostics.emplace_back(0x48a050, e);
            }
        }
        entities.set_i32(e, 0x4a, 0);
        entities.set_i32(e, 0x56, entities.flags(e) & ~0x200);
        entities.set_i16(e, 0x48, static_cast<int16_t>(entities.i16(e, 0x48) & ~0x100));
    }
}

void MovementWorld::kill_unit(int32_t e, bool drop) {
    int32_t owner = entities.i32(e, 0x4a);
    if (owner == local_player && (entities.flags(e) & 1) != 0) {
        deselect(e);
        selection.refresh_flags |= 0xff;
    }
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x40000);
    pending_requests.remove_requests(e);
    if (owner != 0 && (owner < 0 || owner >= 13)) {
        diagnostics.emplace_back(0x44f000, e);
    } else if (alternate_resource_rules && owner != 0) {
        players.add_i32(owner, 0x2fe, -cargo_resource_value(e));
        players.add_i32(owner, 0x312, -entity_capacity(e));
    } else if (!alternate_resource_rules && (cargo_resource_value(e) <= 0 || owner != 0)) {
        if (cargo_resource_value(e) > 0) players.add_i32(owner, 0x2fe, -1);
        if (owner != 0) players.add_i32(owner, 0x312, -entity_capacity(e));
    }
    switch (death_script) {
        case 0x13: if (entities.type(e) == 0x42 && owner == 3) scenario_byte_4c5e9c = 0; break;
        case 0x1b: if (entities.type(e) == 0x5b && owner == 10) scenario_byte_4c5e9c = 0; break;
        case 0x12:
            if (players.i32(2, 0x37e) == e) {
                int32_t n = players.i32(2, 0x39a);
                while (n != 0) {
                    if (n != e) {
                        entities.set_i32(n, 0x17e, 5);
                        entities.set_i32(n, 0x182, rand_next() & 7);
                    }
                    n = entities.i32(n, 0x76);
                }
            }
            break;
        default: break;
    }
    if ((entities.i32(e, 0x14e) & 0x40000000) != 0) {
        if (owner == local_player || session_mode != 1) mission_flag_6180 = 1;
        mission_flag_5e6c = 1;
    }
    if ((entities.flags(e) & 0x10000000) != 0) {
        auto pass = [&](size_t link) -> int32_t {
            int32_t b = e;
            while (true) {
                b = entities.i32(b, link);
                if (b == 0) return 0;
                int32_t m = entities.mode(b);
                if (m == 6 || m == 7 || (entities.flags(b) & 0x20) != 0) continue;
                entities.set_i32(b, 0x56, entities.flags(b) | 0x10000000);
                return b;
            }
        };
        int32_t b = pass(0x86);
        if ((entities.flags(b) & 0x10000000) == 0) (void)pass(0x82);
    }
    if (selection.portrait == e) selection.portrait = 0;
    set_order_mode(e, 6);
    entities.set_i32(e, 0x17e, 0);
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x200000 & ~2);
    deliver(e, std::nullopt, PathHandler::Replace);
    refresh_cell(entities.x(e), entities.y(e));
    if (drop) {
        clear_timed_effects(e, true);
        if (entities.type(e) == 1) release_rally(e);
    }
    int32_t x = entities.x(e), y = entities.y(e);
    if (tables.unit_class(entities.type(e)) == 2) {
        refresh_cell(x, y + 1);
        refresh_cell(x + 1, y + 1);
        refresh_cell(x + 1, y);
    }
    if (owner > 0 && owner < 13 && (players.i32(owner, 0x32e) & 2) != 0 && players.i32(owner, 0x37e) == e) {
        reset_computer_player(owner);
        init_computer_player(owner, 0, 0, 0);
    }
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x200);
    if (auto it = shared_unit_lists.find(e); it != shared_unit_lists.end()) {
        auto list = std::move(it->second);
        shared_unit_lists.erase(it);
        if (list.size() > 1) {
            for (int32_t m : list) { if (m != e) prune_shared_unit_list(m); }
        }
    } else if (entities.i32(e, 0xae) != 0) {
        diagnostics.emplace_back(0x420ff0, e);
    }
    stop_unit(e);
    if (drop) emit_death_sound(e, x, y);
    entities.set_i32(e, 8, 0);
    entities.set_i32(e, 0x56, entities.flags(e) & ~0x40);
    if (drop && (entities.flags(e) & 0x20) == 0) drop_cargo(e, x, y);
    int32_t type = entities.type(e);
    if (type <= 0xb || type == 0x65) {
        int32_t other = entities.i32(e, 0x1fe);
        if (other != 0) entities.set_i32(other, 0x1fe, entities.i32(other, 0x1fe) - 1);
    }
    release_targeters_of(e);
}

void MovementWorld::drop_cargo(int32_t e, int32_t x, int32_t y) {
    static constexpr std::array<size_t, 3> kSlots = {0xba, 0xbe, 0xc2};
    for (size_t slot : kSlots) {
        if (terrain_class(x, y) == 1) {
            int32_t cargo = entities.i32(e, slot);
            if (cargo == 0) continue;
            insert_occupant(cargo, x, y);
            entities.set_i32(cargo, 0x56, entities.flags(cargo) & ~0x20);
            entities.set_i16(cargo, 0x4e, static_cast<int16_t>(x));
            entities.set_i16(cargo, 0x50, static_cast<int16_t>(y));
            recalculate_carrier_stats(e);
        } else {
            recalculate_carrier_stats(e);
            int32_t cargo = entities.i32(e, slot);
            if (cargo != 0 && !remove_cargo_item(cargo)) delete_entity(cargo);
        }
        entities.set_i32(e, slot, 0);
    }
    int32_t type = entities.type(e);
    auto drop_item = [&](int32_t itype, int32_t qty) {
        if (auto id = make_item(itype, qty, Cell(x, y))) insert_occupant(*id, x, y);
        else if (on_movement_notice) on_movement_notice(0x80000431u, 160);
    };
    if ((type == 0 || type == 2) && alternate_resource_rules) drop_item(9, rand_next() % 200 + 400);
    if (type == 0xa) drop_item(0xe, rand_next() % 400 + 600);
}

void MovementWorld::remove_entity(int32_t e) {
    if (e == 0) return;
    int32_t type = entities.type(e), cat = entities.category(e), owner = entities.i32(e, 0x4a);
    if (session_mode == 0) {
        if (type == 0x66) campaign_latch_8eea6a = 1;
        else if (type == 0x62) campaign_latch_8eea6e = 1;
    }
    if (entity_teams.contains(e)) remove_from_teams(e);
    else if (entities.i32(e, 0xb2) != 0) diagnostics.emplace_back(0x422650, e);
    remove_from_hotkey_groups(e);
    pending_requests.remove_requests(e);
    if (owner >= 1 && owner <= 8) {
        players.add_i32(owner, 0x36e, -1);
        players.add_i32(owner, 0x106u + 4u * static_cast<size_t>(type), -1);
    }
    deselect(e);
    if (selection.portrait == e) selection.portrait = 0;
    int32_t x = entities.x(e), y = entities.y(e);
    remove_occupant(e, x, y);
    if (tables.unit_class(type) == 2) {
        remove_occupant(e, x + 1, y);
        remove_occupant(e, x, y + 1);
        remove_occupant(e, x + 1, y + 1);
    }
    if (type == 0x0a) {
        entities.set_i32(e, 0, 0);
        int32_t previous = 0;
        ionic_brakus_head = 0;
        int32_t q = live_entity_head;
        while (q != 0) {
            if (entities.category(q) == 1 && entities.type(q) == 0x0a) {
                entities.set_i32(q, 0x66, static_cast<int16_t>(previous));
                previous = q;
            }
            ionic_brakus_head = previous & 0xffff;
            q = entities.i32(q, 0x96);
        }
        entities.set_i32(e, 0, 0x0a);
    }
    release_targeters_of(e);
    for (int32_t side = 1; side <= 4; ++side) {
        if (players.i32(side, 0x37e) == e) {
            players.set_i32(side, 0x2c6, type);
            for (size_t k = 0; k < 10; ++k) players.set_i32(side, 0x2ca + 4 * k, entities.i32(e, 0x152 + 4 * k));
            players.set_i32(side, 0x37e, 0);
            if (session_mode == 1 && local_player == side) post(side, 0x98, 0, 0, !network_orders.has_value());
        }
    }
    size_t head = (cat == 1) ? 0x39a : 0x38a;
    size_t tail = (cat == 1) ? 0x39e : 0x38e;
    if ((cat == 1) ? (owner >= 1 && owner <= 11) : (owner != 0)) {
        if (owner > 0 && owner < 13) {
            int32_t prev = entities.i32(e, 0x72), next = entities.i32(e, 0x76);
            if (players.i32(owner, head) == e) players.set_i32(owner, head, next);
            if (players.i32(owner, tail) == e) players.set_i32(owner, tail, prev);
            if (prev != 0) entities.set_i32(prev, 0x76, next);
            if (next != 0) entities.set_i32(next, 0x72, prev);
        } else {
            diagnostics.emplace_back(0x427040, e);
        }
        entities.set_i32(e, 0x76, 0);
        entities.set_i32(e, 0x72, 0);
    }
    if (cat == 1) {
        entities.set_i32(e, 0x7e, 0);
        entities.set_i32(e, 0x7a, 0);
    }
    int32_t next = entities.i32(e, 0x96), prev = entities.i32(e, 0x92);
    if (e == live_entity_head) {
        live_entity_head = next;
        if (next != 0) entities.set_i32(next, 0x92, 0);
    } else {
        if (prev != 0) entities.set_i32(prev, 0x96, next);
        if (next != 0) entities.set_i32(next, 0x92, prev);
        if (entities.i32(next, 0x96) == next) entities.set_i32(next, 0x96, 0);
        if (entities.i32(prev, 0x96) == prev) entities.set_i32(prev, 0x96, 0);
    }
    entities.set_i32(e, 0x96, 0);
    entities.set_i32(e, 0x92, 0);
    int32_t gp = entities.i32(e, 0x8a), gn = entities.i32(e, 0x8e);
    if (gp != 0) entities.set_i32(gp, 0x8e, gn);
    if (gn != 0) entities.set_i32(gn, 0x8a, gp);
    entities.set_i32(e, 0x8a, 0);
    entities.set_i32(e, 0x8e, 0);
    if (cat == 1) leave_vehicles(e);
    paths.erase(e);
    entities.clear_record(e);
}

void MovementWorld::leave_vehicles(int32_t e) {
    int32_t v = live_entity_head;
    while (v != 0) {
        if (entities.category(v) == 2) {
            int32_t others = 0;
            for (size_t slot = 0xba; slot <= 0xc6; slot += 4) {
                int32_t id = entities.i32(v, slot);
                if (id == 0) continue;
                if (id == e) entities.set_i32(v, slot, 0);
                else ++others;
            }
            int32_t owner = entities.i32(v, 0x4a);
            if (others == 0 && owner != 0) {
                disown_vehicle(v, owner);
                entities.set_i32(v, 0x4a, 0);
                deselect(v);
                stop_unit(v);
                entities.set_i32(v, 0x17e, 0);
                release_targeters_of(v);
            }
        }
        v = entities.i32(v, 0x96);
    }
}

void MovementWorld::disown_vehicle(int32_t v, int32_t owner) {
    if (owner == 0) return;
    if (owner >= 1 && owner <= 12) {
        int32_t p72 = entities.i32(v, 0x72), p76 = entities.i32(v, 0x76);
        if (players.i32(owner, 0x38a) == v) players.set_i32(owner, 0x38a, p76);
        if (players.i32(owner, 0x38e) == v) players.set_i32(owner, 0x38e, p72);
        if (p72 != 0) entities.set_i32(p72, 0x76, p76);
        if (p76 != 0) entities.set_i32(p76, 0x72, entities.i32(v, 0x72));
        int32_t p6a = entities.i32(v, 0x6a), p6e = entities.i32(v, 0x6e);
        if (players.i32(owner, 0x382) == v) players.set_i32(owner, 0x382, p6e);
        if (players.i32(owner, 0x386) == v) players.set_i32(owner, 0x38e, p6a);
        if (p6a != 0) entities.set_i32(p6a, 0x6e, p6e);
        if (p6e != 0) entities.set_i32(p6e, 0x6a, entities.i32(v, 0x6a));
    }
    entities.set_i32(v, 0x76, 0);
    entities.set_i32(v, 0x72, 0);
    entities.set_i32(v, 0x6e, 0);
    entities.set_i32(v, 0x6a, 0);
    entities.set_i32(v, 0x4a, 0);
}

int32_t MovementWorld::passenger_slots(int32_t v) const {
    return tables.exe->i32(0x4bc53cu + 184u * static_cast<uint32_t>(entities.type(v)))
         + ((entities.i32(v, 0x14e) & 4) != 0 ? 1 : 0);
}

void MovementWorld::destroy_vehicle(int32_t v, int32_t source) {
    bool crash = false;
    stop_unit(v);
    if ((entities.flags(v) & 0x200000) != 0) {
        entities.set_i32(v, 0x56, entities.flags(v) & ~0x200000);
        int32_t x = entities.x(v), y = entities.y(v);
        bool open = (tables.unit_class(entities.type(v)) == 2) ? fits(v, x, y, false) : passable(v, x, y, false);
        if (!open) crash = true;
    }
    if (selection.portrait == v) selection.portrait = 0;
    set_order_mode(v, 0);
    entities.set_i32(v, 0xb6, 0);
    deliver(v, std::nullopt, PathHandler::Replace);
    entities.set_i32(v, 0x17e, 0);
    int32_t x = entities.x(v), y = entities.y(v);
    refresh_cell(x, y);
    deselect(v);
    if (tables.unit_class(entities.type(v)) == 2) {
        refresh_cell(x, y + 1);
        refresh_cell(x + 1, y + 1);
        refresh_cell(x + 1, y);
    }
    entities.set_i32(v, 8, 0x14);
    pending_requests.remove_requests(v);
    int32_t nslots = passenger_slots(v);
    for (int32_t i = 0; i < nslots; ++i) {
        int32_t p = entities.i32(v, 0xba + 4 * size_t(i));
        if (p != 0 && entities.category(p) == 1 && entities.i32(p, 0x17e) == 0x16) entities.set_i32(p, 0x17e, 0);
    }
    if (source != 0) {
        for (int32_t i = 0; i < nslots; ++i) {
            int32_t p = entities.i32(v, 0xba + 4 * size_t(i));
            if (p != 0 && tables.exe->i32(0x4bc548u + 184u * static_cast<uint32_t>(p)) != 0xd) {
                entities.set_i32(p, 0x13a, 1);
                entities.set_i32(p, 0xb6, source);
            }
        }
    }
    unload_passengers(v, 0, x, y);
    emit_death_sound(v, x, y);
    if (entities.i16(v, 0x48) != 0) clear_timed_effects(v, true);
    int32_t owner = entities.i32(v, 0x4a);
    bool any_unit = false;
    for (int32_t i = 0; i < nslots; ++i) {
        int32_t p = entities.i32(v, 0xba + 4 * size_t(i));
        if (p != 0 && entities.category(p) == 1) { any_unit = true; break; }
    }
    if (any_unit) {
        if (owner != 0 && (owner < 0 || owner >= 13)) {
            diagnostics.emplace_back(0x44f720, v);
        } else if (alternate_resource_rules && owner != 0) {
            players.add_i32(owner, 0x2fe, -cargo_resource_value(v));
            players.add_i32(owner, 0x312, -entity_capacity(v));
        } else if (!alternate_resource_rules && (cargo_resource_value(v) <= 0 || owner != 0)) {
            if (cargo_resource_value(v) > 0) players.add_i32(owner, 0x2fe, -1);
            if (owner != 0) players.add_i32(owner, 0x312, -entity_capacity(v));
        }
    }
    for (int32_t i = 0; i < nslots; ++i) {
        size_t sl = 0xba + 4 * size_t(i);
        int32_t p = entities.i32(v, sl);
        if (p != 0 && entities.category(p) == 1) {
            kill_unit(p, true);
            remove_entity(entities.i32(v, sl));
            entities.set_i32(v, sl, 0);
        }
    }
    disown_vehicle(v, owner);
    entities.set_i32(v, 0x4a, 0);
    entities.set_i32(v, 0xca, 0);
    release_targeters_of(v);
    if (entities.type(v) == 0x19) set_order_mode(v, 6);
    if (crash) {
        int32_t n = spawn_entity(0x10, 6, 0x3c).value_or(0);
        area_damage(Cell(entities.x(v), entities.y(v)), n, 0);
    }
}

void MovementWorld::unload_order_arrival(int32_t v) {
    int32_t mode = entities.mode(v);
    entities.set_i32(v, 0x56, entities.flags(v) & ~4);
    bool empty = unload_passengers(v, 0, entities.x(v), entities.y(v));
    if (empty) {
        entities.set_i32(v, 0x4a, 0);
        entities.set_i32(v, 0x56, entities.flags(v) & 0x7fffffff);
    }
    if (mode == 0x0f && !empty) {
        set_order_mode(v, entities.i32(v, 0x13e));
        return;
    }
    set_order_mode(v, 0);
    entities.set_i32(v, 0xb6, 0);
    if (mode == 0x0f) entities.set_i32(v, 0xda, 0);
}

bool MovementWorld::unload_passengers(int32_t v, int32_t first, int32_t x, int32_t y) {
    int32_t owner0 = entities.i32(v, 0x4a);
    auto slot = [&](int32_t i) { return entities.i32(v, 0xba + 4 * size_t(i)); };
    auto rel = [&](int32_t p) {
        entities.set_i32(p, 0x56, entities.flags(p) & ~0x20 & ~0x100000);
        stop_unit(p);
    };
    int32_t flagged_i = -1;
    for (int32_t i = 0; i < 4; ++i) {
        if ((entities.flags(slot(i)) & 0x20000000) != 0) { flagged_i = i; break; }
    }
    if (flagged_i >= 0) {
        int32_t p = slot(flagged_i);
        if (place_passenger(owner0, v, p, x, y)) {
            entities.set_i32(p, 0x56, entities.flags(p) & ~0x20000000);
            rel(p);
            entities.set_i32(v, 0xba + 4 * size_t(flagged_i), 0);
            for (int32_t k = flagged_i + 1; k <= 3; ++k) {
                entities.set_i32(v, 0xba + 4 * size_t(k - 1), slot(k));
                entities.set_i32(v, 0xba + 4 * size_t(k), 0);
            }
        }
    } else {
        if ((entities.flags(v) & 2) != 0) return false;
        for (int32_t i = first; i < 4; ++i) {
            int32_t p = slot(i);
            if (p != 0) {
                int32_t m = entities.mode(p);
                if (m == 6 || m == 7) {
                    remove_entity(p);
                } else {
                    if (!place_passenger(entities.i32(v, 0x4a), v, p, x, y)) break;
                    rel(p);
                }
                entities.set_i32(v, 0xba + 4 * size_t(i), 0);
            }
        }
    }
    if (entities.i32(v, 0xca) != 0) entities.set_i32(v, 8, 2);
    selection.refresh_flags |= 4;
    for (int32_t i = 0; i < 4; ++i) {
        if (slot(i) != 0) {
            if (entities.i32(v, 0xca) != 0) entities.set_i32(v, 8, 1);
            return false;
        }
    }
    entities.set_i32(v, 0x52, wrap_add(tables.exe->i32(0x4c5f80u + 4u * wall_sprite_option), entities.type(v)));
    int32_t owner = entities.i32(v, 0x4a);
    if (owner != 0 && (owner < 0 || owner >= 13)) {
        diagnostics.emplace_back(0x49c510, v);
    } else if (alternate_resource_rules && owner != 0) {
        players.add_i32(owner, 0x2fe, -cargo_resource_value(v));
        players.add_i32(owner, 0x312, -entity_capacity(v));
    } else if (!alternate_resource_rules && (cargo_resource_value(v) <= 0 || owner != 0)) {
        if (cargo_resource_value(v) > 0) players.add_i32(owner, 0x2fe, -1);
        if (owner != 0) players.add_i32(owner, 0x312, -entity_capacity(v));
    }
    entities.set_i32(v, 0x4a, 0);
    stop_unit(v);
    entities.set_i32(v, 0x56, entities.flags(v) & ~0x200000);
    int32_t vx = entities.x(v), vy = entities.y(v), type = entities.type(v);
    refresh_cell(vx, vy);
    if (tables.unit_class(type) == 2) {
        refresh_cell(vx, vy + 1);
        refresh_cell(vx + 1, vy + 1);
        refresh_cell(vx + 1, vy);
    }
    bool listed = owner0 > 0 && owner0 < 13;
    if (owner0 != 0) {
        if (listed) players.add_i32(owner0, 0x106u + 4u * static_cast<size_t>(type), -1);
        else diagnostics.emplace_back(0x49c510, v);
    }
    if (entities.i32(v, 0x6a) != 0) {
        entities.set_i32(entities.i32(v, 0x6a), 0x6e, entities.i32(v, 0x6e));
        entities.set_i32(v, 0x6a, 0);
    } else if (listed) {
        players.set_i32(owner0, 0x382, entities.i32(v, 0x6e));
    }
    if (entities.i32(v, 0x6e) != 0) {
        entities.set_i32(entities.i32(v, 0x6e), 0x6a, entities.i32(v, 0x6a));
        entities.set_i32(v, 0x6e, 0);
    } else if (listed) {
        players.set_i32(owner0, 0x386, entities.i32(v, 0x6a));
    }
    if (entities.i32(v, 0x72) != 0) {
        entities.set_i32(entities.i32(v, 0x72), 0x76, entities.i32(v, 0x76));
        entities.set_i32(v, 0x72, 0);
    } else if (listed) {
        players.set_i32(owner0, 0x38a, entities.i32(v, 0x76));
    }
    if (entities.i32(v, 0x76) != 0) {
        entities.set_i32(entities.i32(v, 0x6e), 0x72, entities.i32(v, 0x72));
        entities.set_i32(v, 0x76, 0);
    } else if (listed) {
        players.set_i32(owner0, 0x38e, entities.i32(v, 0x72));
    }
    entities.set_i32(v, 0xf6, stat_f6(v));
    if (entities.i32(v, 0x4a) == local_player) {
        deselect(v);
        selection.refresh_flags |= 0xff;
    }
    return true;
}

bool MovementWorld::place_passenger(int32_t owner, int32_t v, int32_t p, int32_t x, int32_t y) {
    std::vector<Cell> visited;
    auto put = [&](Cell c, std::optional<int32_t> facing) {
        entities.set_i16(p, 0x4e, static_cast<int16_t>(c.x));
        entities.set_i16(p, 0x50, static_cast<int16_t>(c.y));
        insert_occupant(p, c.x, c.y);
        if (tables.unit_class(entities.type(p)) == 2) {
            insert_occupant(p, c.x + 1, c.y);
            insert_occupant(p, c.x, c.y + 1);
            insert_occupant(p, c.x + 1, c.y + 1);
        }
        if (facing) entities.set_i32(p, 0xea, *facing);
        entities.set_i32(p, 0x56, entities.flags(p) & ~0x20);
        stop_unit(p);
    };
    std::function<bool(int32_t, int32_t)> search = [&](int32_t sx, int32_t sy) -> bool {
        Cell sc(sx, sy);
        if (visited.size() == 50 || std::find(visited.begin(), visited.end(), sc) != visited.end()) return false;
        visited.push_back(sc);
        int32_t cat = (v == -1) ? 0 : entities.category(v);
        int32_t dir = (v != -1 && (cat == 1 || cat == 2)) ? entities.i32(v, 0xea) : 2;
        bool fly = (v != -1 && (entities.flags(v) & 0x200000) != 0);
        auto accepts = [&](Cell c) {
            return passable(p, c.x, c.y, false) && occupant(3, c.x, c.y) == 0 && !(fly && occupant(cat, c.x, c.y) == v);
        };
        if (accepts(sc)) { put(sc, dir); return true; }
        auto neighbour = [&](int32_t j) {
            int32_t d = (dir + j) & 7;
            return Cell(sx + tables.exe->i16(0x4b7d70u + 4u * static_cast<uint32_t>(d)),
                        sy + tables.exe->i16(0x4b7d72u + 4u * static_cast<uint32_t>(d)));
        };
        for (int32_t j = 0; j < 8; ++j) {
            Cell nc = neighbour(j);
            if (accepts(nc)) { put(nc, std::nullopt); return true; }
        }
        int32_t holder = occupant(1, sx, sy);
        if (holder == 0) holder = occupant(2, sx, sy);
        if (holder == 0) holder = occupant(3, sx, sy);
        if (holder == 0 || entities.i32(holder, 0x4a) != owner) return false;
        for (int32_t j = 0; j < 8; ++j) {
            Cell nc = neighbour(j);
            if (search(nc.x, nc.y)) return true;
        }
        return false;
    };
    return search(x, y);
}

// --- LineOfFire ---
int32_t MovementWorld::sign_facing(Cell a, Cell b) {
    int32_t sx = (b.x > a.x ? 1 : 0) - (b.x < a.x ? 1 : 0);
    int32_t sy = (b.y > a.y ? 1 : 0) - (b.y < a.y ? 1 : 0);
    if (sx == 0 && sy == -1) return 0;
    if (sx == 1 && sy == -1) return 1;
    if (sx == 1 && sy == 0) return 2;
    if (sx == 1 && sy == 1) return 3;
    if (sx == 0 && sy == 1) return 4;
    if (sx == -1 && sy == 1) return 5;
    if (sx == -1 && sy == 0) return 6;
    if (sx == -1 && sy == -1) return 7;
    return 0;
}

bool MovementWorld::can_land_here(int32_t e) {
    int32_t t = entities.type(e);
    if (t == 0x55 || t == 0x54) return false;
    if ((entities.flags(e) & 0x200000) == 0) return false;
    set_flag(e, 0x56, 0x200000, false);
    bool ok = step_passable_for_arrival(e, Cell(entities.x(e), entities.y(e)))
           && !building_under(tables.unit_class(t), entities.x(e), entities.y(e));
    set_flag(e, 0x56, 0x200000, true);
    return ok;
}

void MovementWorld::release_cell(int32_t x, int32_t y) {
    int32_t i = y * 128 + x;
    auto set_b = [&](int32_t b, int32_t c) {
        if (c >= 0 && c < 16384) bitmaps[static_cast<size_t>(b)][static_cast<size_t>(c / 8)] |= static_cast<uint8_t>(0x80u >> (c & 7));
    };
    for (int32_t b : {0, 7, 5, 3, 6, 4}) set_b(b, i);
    for (int32_t b : {3, 6, 4}) {
        if (x != 0 && y != 0) set_b(b, i - 129);
        if (x != 0) set_b(b, i - 1);
        if (y != 0) set_b(b, i - 128);
    }
}

bool MovementWorld::fire_passes(int32_t x, int32_t y, int32_t e) const {
    int32_t w = weapon_class(e);
    if (w == 3 || w == 0xc) return true;
    int32_t t = scenery(y * kWidth + x);
    if (t >= 0x100 && t <= 0x135) return false;
    int32_t idx = y * kWidth + x;
    int32_t o = (idx >= 0 && idx < 16384) ? (occupants[static_cast<size_t>(idx)] & 0xffff) : 0;
    int32_t steps = 0;
    while (o != 0 && steps < 64) {
        ++steps;
        if (entities.category(o) == 3) {
            if (tables.building_kind(entities.type(o)) != 2 && damage_stage(o) != 0) return false;
        } else if (entities.category(o) == 6 && entities.type(o) == 0x1d) {
            return false;
        }
        o = entities.next_occupant(o, x, y) & 0xffff;
    }
    return true;
}

bool MovementWorld::line_of_fire(Cell a, Cell b, int32_t e, int32_t t) const {
    if ((entities.flags(t) & 0x200000) != 0) return true;
    if ((entities.flags(e) & 0x200000) != 0) return true;
    if (garrison_building(e) != 0) return true;
    int32_t w = weapon_class(e);
    if (w == 3 || w == 0xc) return true;
    int32_t tx = (t != 0) ? b.x : static_cast<int16_t>(entities.i32(e, 0x146));
    int32_t ty = (t != 0) ? b.y : static_cast<int16_t>(entities.i32(e, 0x142));
    int32_t c = entities.category(e);
    if (c == 1 && std::abs(a.x - tx) <= 1 && std::abs(a.y - ty) <= 1) return true;
    if (c == 2 && a.x - 1 <= tx && tx <= a.x + 2 && a.y - 1 <= ty && ty <= a.y + 2) return true;
    int32_t x = a.x, y = a.y;
    int32_t dx = tx - x, dy = ty - y;
    int32_t sx = (dx > 0) ? 1 : (dx < 0 ? -1 : 0);
    int32_t sy = (dy > 0) ? 1 : (dy < 0 ? -1 : 0);
    auto check_cell = [&]() -> int32_t {
        if (contains_target(t, Cell(x, y))) return 1;
        if (!fire_passes(x, y, e)) return -1;
        return 0;
    };
    if (dx == 0) {
        y += sy;
        while (y != ty) { int32_t v = check_cell(); if (v != 0) return v > 0; y += sy; }
        return true;
    }
    if (dy == 0) {
        x += sx;
        while (x != tx) { int32_t v = check_cell(); if (v != 0) return v > 0; x += sx; }
        return true;
    }
    if (std::abs(dy) > std::abs(dx)) {
        int32_t step = (100 * std::abs(dx)) / std::abs(dy);
        y += sy;
        int32_t acc = (step >> 1) + step;
        if (acc >= 100) { acc -= 100; x += sx; }
        while (y != ty) {
            int32_t v = check_cell(); if (v != 0) return v > 0;
            y += sy; acc += step;
            if (acc >= 100) { acc -= 100; x += sx; }
        }
    } else {
        int32_t step = (100 * std::abs(dy)) / std::abs(dx);
        x += sx;
        int32_t acc = (step >> 1) + step;
        if (acc >= 100) { acc -= 100; y += sy; }
        while (x != tx) {
            int32_t v = check_cell(); if (v != 0) return v > 0;
            x += sx; acc += step;
            if (acc >= 100) { acc -= 100; y += sy; }
        }
    }
    return true;
}

bool MovementWorld::line_of_fire_or_reroute(int32_t e, int32_t t) {
    Cell own(entities.x(e), entities.y(e));
    if (t == 0) return line_of_fire(own, own, e, 0);
    Cell tc(entities.x(t), entities.y(t));
    if (line_of_fire(own, tc, e, t)) return true;
    if (entities.category(t) == 1 && (entities.mode(t) == 6 || entities.mode(t) == 7 || (entities.flags(t) & 0x20) != 0)) return false;
    bool unit = (entities.category(e) == 1);
    if (unit && (entities.i32(e, 0x5a) & 1) != 0) return false;
    if ((entities.i32(e, 0x14e) & 0x10) != 0) return false;
    if (!can_reach(tc.x, tc.y, own.x, own.y)) {
        set_order_mode(e, 0);
        entities.set_i32(e, 0xb6, 0);
        stop_unit(e);
        return false;
    }
    int32_t gx = entities.i16(e, 0xe2), gy = entities.i16(e, 0xe4);
    uint32_t maxr = static_cast<uint32_t>(tables.exe->i32(0x4bc504u + 184u * static_cast<uint32_t>(entities.type(e))));
    if (gx != 0xff && gy != 0xff && !(tc.x == gx && tc.y == gy) && cell_distance(tc, Cell(gx, gy)) > maxr) {
        entities.set_i16(e, 0xe2, static_cast<int16_t>(tc.x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(tc.y));
        if (!unit) release_cell(own.x, own.y);
        PathQueue queue = pending_requests;
        (void)route_or_queue(e, own, tc, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
    }
    set_order_mode(e, 1);
    entities.set_i32(e, 0xb6, t);
    if (unit) {
        if ((entities.i32(e, 0x14e) & 0x2000) == 0) path_set(e);
    } else if (auto it = paths.find(e); it != paths.end() && !it->second.empty()) {
        path_set(e);
    }
    return false;
}

// --- Attack ---
int32_t MovementWorld::reload_time(int32_t e, int32_t kind) {
    int32_t v = (kind == 1) ? stat_fe(e) : (5 * stat_fa(e) + 5);
    if (rand_next() % 2 != 0) v += rand_next() % 4;
    else v -= rand_next() % 4;
    if (v < 0) { diagnostics.emplace_back(0x448680, e); v = 0; }
    return v;
}

void MovementWorld::reload_weapon(int32_t e) {
    int32_t s1 = reload_time(e, 1);
    remove_status(e, 1);
    set_flag(e, 0x5a, 2, false);
    add_status(e, s1, 1);
    int32_t s2 = reload_time(e, 2);
    remove_status(e, 2);
    set_flag(e, 0x5a, 4, true);
    add_status(e, s2, 2);
}

void MovementWorld::attack(int32_t e) {
    const auto* img = tables.exe;
    int32_t type = entities.type(e);
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(type);
    int32_t c = entities.category(e);
    int32_t hit_frame = (c == 1 && (type == 0x55 || type == 0x54)) ? 0
                      : (c == 1 && type == 9) ? 7 : (c == 1 ? 3 : 1);
    int32_t redirected = static_cast<int16_t>(tower_redirect(e, static_cast<int16_t>(entities.i32(e, 0xb6))));
    int32_t t = 0;
    if (entities.i32(redirected, 0x4a) != entities.i32(e, 0x4a)) {
        entities.set_i32(e, 0xb6, redirected);
        t = redirected;
    } else {
        t = static_cast<int16_t>(entities.i32(e, 0xb6));
    }
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) { cancel_target_order(e, 2); return; }
    if (t != 0 && (entities.mode(t) == 6 || entities.mode(t) == 7)) { cancel_target_order(e, 2); return; }
    if ((entities.i32(e, 0x14e) & 0x2000) != 0) return;
    int32_t owner = entities.i32(e, 0x4a);
    if (img->i32(d0 + 8) == 0x80 && (entities.flags(e) & 0x200000) == 0 && !(owner == 0 && c == 2)) {
        set_flag(e, 0x56, 0x80, true);
        post(e, 0xab, 0, entities.y(e) * 128 + entities.x(e), false);
        return;
    }
    if ((entities.i16(e, 0x48) & 0x14) != 0) { cancel_target_order(e, 2); return; }
    if (owner != 0 && (side_flags(owner) & static_cast<int32_t>(0x90000000u)) != 0) { cancel_target_order(e, 2); return; }
    if ((entities.i32(e, 0x14e) & 0x200) != 0) return;
    if (auto it = shared_unit_lists.find(e); it != shared_unit_lists.end() && !it->second.empty()) {
        if (t != 0) {
            auto squad = it->second;
            for (int32_t sm : squad) {
                if (entities.mode(sm) == 0 && (entities.flags(sm) & 0x40000) == 0 && (entities.i32(sm, 0x14e) & 0x2000) == 0) {
                    set_order_mode(sm, 1);
                    set_flag(sm, 0x56, 0x10, false);
                    entities.set_i32(sm, 0xb6, t);
                }
            }
        }
    } else if (entities.i32(e, 0xae) != 0) {
        diagnostics.emplace_back(0x42e2cb, e);
        return;
    }
    int32_t cost = img->i32(d0 + 0xa4);
    if (cost != -1 && wrap_sub(entities.i32(e, 0xe6), cost) < 0) return;
    int32_t w = weapon_class(e);
    if ((entities.flags(t) & 0x200000) != 0 && (w >= 8 || (entities.flags(e) & 0x4000) != 0)) { cancel_target_order(e, 2); return; }
    if (!can_engage(e, t, (entities.flags(e) & 0x10) != 0)) { cancel_target_order(e, 1); return; }
    Cell aim;
    if (t != 0) {
        aim = aim_cell(e, t);
        entities.set_i32(e, 0x146, aim.x);
        entities.set_i32(e, 0x142, aim.y);
    } else {
        aim = Cell(entities.i32(e, 0x146), entities.i32(e, 0x142));
    }
    int32_t r = range_result(e, t, aim);
    auto tail = [&]() {
        auto pit = paths.find(e);
        if ((entities.flags(e) & 2) != 0 && (pit == paths.end() || pit->second.empty())) cancel_target_order(e, 2);
    };
    if (r <= 0) {
        if (r < 0 && w == 0xc) { (void)flee_instead(e, aim); return; }
        if ((entities.i32(e, 0x14e) & 0x10) != 0 && (entities.i32(e, 0x14e) & static_cast<int32_t>(0x80000000u)) != 0) {
            cancel_target_order(e, 1);
        } else {
            chase_target(e, t);
        }
        tail();
        return;
    }
    set_flag(e, 0x14e, static_cast<int32_t>(0x80000000u), false);
    if (type == 0x1c) {
        area_damage(Cell(entities.i32(e, 0x146), entities.i32(e, 0x142)), e, 0);
        if (entities.mode(e) == 6 || entities.mode(e) == 7) return;
        kill_unit(e, true);
        return;
    }
    if ((entities.flags(e) & 0x80) != 0) {
        if ((entities.flags(e) & 0x200000) != 0 && (img->i32(d0 + 8) & 7) != 0) {
            set_flag(e, 0x56, 0x200000, false);
            bool ok = line_of_fire_or_reroute(e, t);
            set_flag(e, 0x56, 0x200000, true);
            if (!ok || !can_land_here(e)) { chase_target(e, t); return; }
            stop_unit(e);
            deliver(e, std::nullopt, PathHandler::Replace);
            entities.set_i32(e, 8, 4);
            entities.set_i32(e, 0xea, c == 1 ? 1 : 3);
            clear_selection_mark();
            set_flag(e, 0x56, 4, false);
            set_order_mode(e, 0xac);
            return;
        }
        if (entities.mode(e) == 0xad) {
            Cell own(entities.x(e), entities.y(e));
            if (!step_passable_for_arrival(e, own)) return;
            if (building_under(tables.unit_class(type), own.x, own.y)) return;
            stop_unit(e);
            deliver(e, std::nullopt, PathHandler::Replace);
            set_order_mode(e, 0xaf);
            entities.set_i32(e, 8, 4);
            clear_selection_mark();
            set_flag(e, 0x56, 4, false);
            return;
        }
    }
    Cell own(entities.x(e), entities.y(e));
    entities.set_i32(e, 0xea, tables.unit_class(type) == 2 ? block_direction(own, aim) : sign_facing(own, aim));
    if (!line_of_fire_or_reroute(e, t)) {
        if ((entities.i32(e, 0x14e) & 0x10) == 0) {
            chase_target(e, t);
            set_flag(e, 0x56, 0x40, false);
        } else {
            cancel_target_order(e, 2);
        }
        tail();
        return;
    }
    if ((entities.flags(e) & 2) != 0) {
        stop_unit(e);
        deliver(e, std::nullopt, PathHandler::Replace);
        entities.set_i32(e, 8, 0);
    } else if ((entities.flags(e) & 0x200000) != 0) {
        animate(e);
        animated_this_frame = true;
        if (entities.i32(e, 8) == hit_frame && (entities.i32(e, 0x5a) & 2) != 0) emit_action_sound(e);
    } else if (damage_stage(e) <= hit_frame && (entities.i32(e, 0x5a) & 2) != 0) {
        set_flag(e, 0x56, 0x40, false);
        if (type == 9) set_flag(e, 0x56, 0x20, false);
        animate(e);
        if (entities.i32(e, 8) == hit_frame) emit_action_sound(e);
    }
    if (img->i32(d0 + 8) != 0x80 && (entities.flags(e) & 0x200000) != 0) {
        if (!can_land_here(e)) return;
        stop_unit(e);
        deliver(e, std::nullopt, PathHandler::Replace);
        set_order_mode(e, 0xac);
        entities.set_i32(e, 8, 4);
        entities.set_i32(e, 0xea, c == 1 ? 1 : 3);
        set_flag(e, 0x56, 0x200000, false);
        clear_selection_mark();
        set_flag(e, 0x56, 4, false);
        set_order_mode(e, 0xac);
        return;
    }
    bool ready = (entities.i32(e, 0x5a) & 2) != 0;
    if (!ready) {
        if (status_index(e, 1) == 0) set_flag(e, 0x5a, 2, true);
        ready = (entities.i32(e, 0x5a) & 2) != 0;
    }
    if (!ready) {
        set_flag(e, 0x56, 0x40, true);
        set_flag(e, 0x56, 0x4000, false);
        tail();
        return;
    }
    entities.set_i32(e, 0x14, 0);
    set_flag(e, 0x56, 0x40, false);
    if (w == 5) {
        if (img->i32(d0 + 0x24) >= entities.i32(e, 0x1e4)) {
            entities.set_i32(e, 0x1e4, entities.i32(e, 0x1e4) + 1);
        } else {
            entities.set_i32(e, 0x1e4, 0);
            reload_weapon(e);
        }
    }
    if (w == 1) {
        spawn_shots(e, t);
    } else if (entities.i32(e, 8) == hit_frame) {
        if (fires_projectile(e, r)) spawn_shots(e, t);
        else direct_hit(e, t, r);
        if (entities.mode(e) == 6 || entities.mode(e) == 7) return;
    }
    if (entities.i32(e, 8) == hit_frame && w != 5 && (entities.flags(e) & 0x4000) == 0) {
        reload_weapon(e);
        set_flag(e, 0x56, 0x40, true);
    }
    set_flag(e, 0x56, 0x4000, false);
    tail();
}

// --- Shots ---
void MovementWorld::spawn_shots(int32_t e, int32_t t) {
    switch (weapon_class(e)) {
        case 0: create_shot(e, t, static_cast<int32_t>(0x80010350u), 0); break;
        case 1: {
            int32_t a = entities.i32(e, 8);
            if (a == 1) create_shot(e, t, static_cast<int32_t>(0x80010350u), -1);
            else if (a == 2) create_shot(e, t, static_cast<int32_t>(0x80010350u), 0);
            else if (a == 3) create_shot(e, t, static_cast<int32_t>(0x80010350u), 1);
            break;
        }
        case 2:
            for (int32_t s : {-1, 0, 1}) create_shot(e, t, static_cast<int32_t>(0x80010350u), s);
            break;
        case 3: create_shot(e, t, entities.i32(e, 0x52), 0); break;
        case 4: case 5: create_shot(e, t, static_cast<int32_t>(0x80010351u), 0); break;
        case 6: case 7: create_shot(e, t, static_cast<int32_t>(0x80010358u), 0); break;
        case 12: create_shot(e, t, static_cast<int32_t>(0x80010391u), 0); break;
        default: break;
    }
}

void MovementWorld::create_shot(int32_t e, int32_t t, int32_t kind, int32_t spread) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) { cancel_target_order(e, 2); return; }
    if (t != 0 && (entities.mode(t) == 6 || entities.mode(t) == 7)) { cancel_target_order(e, 2); return; }
    int32_t c = tables.exe->i32(0x4bc574u + 184u * static_cast<uint32_t>(entities.type(e)));
    if (c != -1) {
        if (wrap_sub(entities.i32(e, 0xe6), c) < 0) return;
        entities.set_i32(e, 0xe6, entities.i32(e, 0xe6) - c);
    }
    int32_t aim_x = entities.i32(e, 0x146), aim_y = entities.i32(e, 0x142);
    size_t idx = shots.size();
    for (size_t i = 0; i < shots.size(); ++i) {
        if (shots[i].shooter == 0) { idx = i; break; }
    }
    if (idx == shots.size()) return;
    int32_t w = weapon_class(e);
    if (spread > 1) { diagnostics.emplace_back(0x47a7e0, e); return; }
    int32_t sel = (w >= 0 && w <= 12) ? tables.exe->byte(0x47b080u + static_cast<uint32_t>(w)) : 6;
    static constexpr std::array<int32_t, 7> kCls = {0, 2, 1, 4, 3, 5, 0};
    int32_t cls = kCls[static_cast<size_t>(std::min<int32_t>(sel, 6))];
    int32_t sx = entities.x(e), sy = entities.y(e);
    if (sel >= 2) {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(entities.i32(e, 0xea) & 7)];
        sx += dx; sy += dy;
    }
    auto px = [](int32_t v) -> int32_t { return static_cast<int16_t>(24 * v + 12); };
    Shot s{};
    s.shooter = e;
    s.kind = kind;
    s.cls = cls;
    s.x = px(sx); s.y = px(sy);
    if (spread == 0) {
        if (w == 4 || w == 5 || w == 7) {
            Cell v = scatter_attack(e, t, 2);
            s.end_x = px(v.x); s.end_y = px(v.y);
        } else {
            s.end_x = px(aim_x); s.end_y = px(aim_y);
        }
        s.target = t;
        s.facing = entities.i32(e, 0xea);
    } else {
        s.target = 0;
        shots[idx] = s;
        auto [ex, ey, f] = side_shot_end(idx, spread, e, t, 0x18);
        s = shots[idx];
        s.end_x = ex; s.end_y = ey; s.facing = f;
    }
    s.anim = 0;
    shots[idx] = s;
    shot_step(idx);
}

std::tuple<int32_t, int32_t, int32_t> MovementWorld::side_shot_end(size_t i, int32_t spread, int32_t e, int32_t t, int32_t k) const {
    int32_t cx = (t != 0 && entities.category(t) != 3) ? entities.x(t) : entities.i32(e, 0x146);
    int32_t cy = (t != 0 && entities.category(t) != 3) ? entities.y(t) : entities.i32(e, 0x142);
    int32_t tx = 24 * cx + 12, ty = 24 * cy + 12;
    double fdx = static_cast<double>(tx - shots[i].x);
    double fdy = static_cast<double>(ty - shots[i].y);
    int32_t facing = entities.i32(e, 0xea);
    if (fdy == 0.0 && fdx == 0.0) {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(facing & 7)];
        fdx = dx; fdy = dy;
    }
    if (fdy == 0.0) {
        int32_t ey = static_cast<int16_t>(static_cast<int16_t>(spread * k) + static_cast<int16_t>(ty));
        return {static_cast<int16_t>(tx), ey, facing};
    }
    if (fdx == 0.0) {
        int32_t ex = static_cast<int16_t>(static_cast<int16_t>(spread * k) + static_cast<int16_t>(tx));
        return {ex, static_cast<int16_t>(ty), facing};
    }
    double b = std::atan2(fdy, fdx) + static_cast<double>(spread) * 1.57079;
    int32_t ex = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(tx) + 24.0 * std::cos(b)));
    int32_t ey = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(ty) + 24.0 * std::sin(b)));
    int32_t f = (static_cast<int32_t>((b - 0.392699) * 1.2732398096251836 + 0.5) + 2) % 8;
    return {ex, ey, f};
}

void MovementWorld::shot_step(size_t i) {
    Shot& s = shots[i];
    int32_t c = (s.facing > 4 && s.cls != 0) ? 24 : 0;
    int32_t dx = s.end_x - s.x - c, dy = s.end_y - s.y;
    double dist = std::sqrt(static_cast<double>(wrap_add(wrap_mul(dx, dx), wrap_mul(dy, dy))));
    int32_t n = static_cast<int32_t>(dist + 0.5) / 18;
    if (n <= 1) n = 1;
    s.frames = n;
    s.step_x = static_cast<int16_t>(dx / n);
    s.step_y = static_cast<int16_t>(dy / n);
    if (s.cls == 5) s.anim = n;
}

void MovementWorld::move_shot(size_t i) {
    Shot& s = shots[i];
    switch (s.cls) {
        case 2: ++s.anim; return;
        case 3: case 4: s.anim = (s.anim + 1) % 4; break;
        case 5: break;
        default: s.anim = (s.anim + 1) % 2; break;
    }
    s.x = static_cast<int16_t>(s.x + s.step_x);
    s.y = static_cast<int16_t>(s.y + s.step_y);
    --s.frames;
}

void MovementWorld::release_shot(size_t i) {
    Shot& s = shots[i];
    s.shooter = 0; s.target = 0; s.kind = 0; s.facing = 0;
    s.x = 0; s.y = 0; s.end_x = 0; s.end_y = 0;
    s.anim = 0; s.cls = 0;
}

void MovementWorld::shot_frame() {
    drawn_shots.clear();
    std::optional<int32_t> last_r;
    for (size_t i = 0; i < shots.size(); ++i) {
        if (shots[i].shooter == 0) continue;
        drawn_shots.push_back(shots[i]);
        move_shot(i);
        Shot s = shots[i];
        if (!(s.cls == 2 && s.anim == 3) && s.frames > 0) continue;
        Cell cell(static_cast<int16_t>(s.end_x) / 24, static_cast<int16_t>(s.end_y) / 24);
        if (s.target != 0) {
            int32_t r = range_result(s.shooter, s.target, cell);
            last_r = r;
            if (s.cls == 1 || s.cls == 3 || s.cls == 5) {
                if (entities.type(s.shooter) != 0) area_damage(cell, s.shooter, 2);
            } else {
                direct_hit(s.shooter, s.target, r);
            }
        } else {
            int32_t cidx = cell.y * kWidth + cell.x;
            int32_t occ = (cidx >= 0 && cidx < 16384) ? (occupants[static_cast<size_t>(cidx)] & 0xffff) : 0;
            switch (s.cls) {
                case 0: if (occ != 0) hit_roll(s.shooter, occ, 2, 0); break;
                case 1: case 3: case 5: area_damage(cell, s.shooter, 2); break;
                case 2:
                    if (last_r) direct_hit(s.shooter, 0, *last_r);
                    else diagnostics.emplace_back(0x47aa60, s.shooter);
                    break;
                default: break;
            }
        }
        release_shot(i);
    }
}

} // namespace ww2
