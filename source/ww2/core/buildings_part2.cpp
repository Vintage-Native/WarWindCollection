#include "world.hpp"

namespace ww2 {

// ===== WorldBuildings =====

void MovementWorld::building_frame(int32_t e) {
    const ExecutableImage& image = tables.executable;
    if (entities.type(e) == 0x1c && (entities.int32(e, 0x5a) & 0x1000) != 0 && entities.mode(e) == 0xf0) {
        int32_t owner = entities.int32(e, 0x4a);
        int32_t u = create_unit(0x3f, 1, entities.x(e), entities.y(e), 8, 4, owner).value_or(0);
        entities.set_int32(u, 0xca, image.int32(0x4bf21c));
        (void)place_passenger(entities.int32(e, 0x4a), e, u, entities.x(e), entities.y(e));
        set_order_mode(e, 0);
        set_flag(u, 0x56, 0x20, false);
        selection.refresh_flags |= 4;
        set_flag(u, 0x56, static_cast<int32_t>(0x80000000u),
                 (entities.flags(e) & static_cast<int32_t>(0x80000000u)) != 0);
        remove_status(e, 0xc);
        set_flag(e, 0x5a, 0x1000, false);
    }
    int32_t s = entities.int32(e, 0x5a);
    if ((s & 0x100) != 0) {
        remove_building(e);
        if (selection.portrait == e) selection.refresh_flags |= 4;
        return;
    }
    if ((s & 0x200) != 0) {
        int32_t k = wrap_sub(entities.int32(e, 0x1e4), 0x68);
        set_flag(e, 0x5a, 0x200, false);
        int32_t owner = entities.int32(e, 0x4a);
        if (k <= 0x14) {
            if (owner != 0) players.set_int32(owner, 0x32a, players.int32(owner, 0x32a) | (1 << (k & 31)));
        } else if (owner != 0) {
            k -= 0x14;
            if (k == 1) players.set_int32(owner, 0x34a, wrap_add(players.int32(owner, 0x34a), 1));
            else if (k == 2) players.set_int32(owner, 0x34e, wrap_add(players.int32(owner, 0x34e), 1));
        }
        selection.refresh_flags = 4;
        set_flag(e, 0x14e, 0x80000, false);
        if (owner > 0 && owner < PlayerTable::kCount) {
            players.set_int32(owner, 0x32e, players.int32(owner, 0x32e) & ~0x40);
        }
        selection.refresh_flags |= 4;
        if (owner > 0 && owner < static_cast<int32_t>(ai_slot_entities.size())) {
            for (int32_t slot = 0x67; slot <= 0x9f; ++slot) {
                if (ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(slot)] == e) {
                    ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(slot)] = 0;
                }
            }
        }
    }
    if (entities.int32(e, 0x4a) == 10) capture_scan(e, true);
}

void MovementWorld::queue_building_ghost(int32_t e) {
    int32_t type = entities.type(e);
    auto sz = tables.building_size(type);
    int32_t fp = tables.executable.int32(building_descriptor(type));
    pending_building_ghosts.push_back(PendingBuildingGhost{
        e, entities.x(e), entities.y(e), type, sz.width, sz.height,
        entities.int32(e, 0x52), entities.int32(e, 0x9a), fp
    });
    if (on_building_ghost) on_building_ghost(e);
}

void MovementWorld::remove_building(int32_t e) {
    if (e == 0) return;
    int32_t type = entities.type(e);
    if (e == selection.head) {
        selection.head = 0;
        selection.portrait = 0;
        selection.refresh_flags |= 4;
    }
    if (entities.int32(e, 0x9a) != 0) queue_building_ghost(e);
    int32_t o = entities.int32(e, 0x4a);
    if (o >= 1 && o <= 8 && entities.int32(e, 0xca) != 0) {
        int32_t off = 0x36 + 4 * entities.type(e);
        players.set_int32(o, off, wrap_sub(players.int32(o, off), 1));
    }
    int32_t d = 0x4ca5c8 + 110 * entities.type(e);
    for (int32_t r = 0; r < tables.executable.int32(d + 0xc); ++r) {
        for (int32_t c = 0; c < tables.executable.int32(d + 0x10); ++c) {
            remove_occupant(e, entities.x(e) + c, entities.y(e) + r);
        }
    }
    release_targeters_of(e);
    if (type == 0x1c && entities.mode(e) == 0xf0) cancel_order(e, 0xf0);
    int32_t owner = entities.int32(e, 0x4a);
    if (owner > 0 && owner < PlayerTable::kCount) {
        int32_t prev = entities.int32(e, 0x72), next = entities.int32(e, 0x76);
        if (players.int32(owner, 0x392) == e) players.set_int32(owner, 0x392, next);
        if (players.int32(owner, 0x396) == e) players.set_int32(owner, 0x396, prev);
        if (prev != 0) entities.set_int32(prev, 0x76, next);
        if (next != 0) entities.set_int32(next, 0x72, prev);
        entities.set_int32(e, 0x76, 0);
        entities.set_int32(e, 0x72, 0);
    }
    unlink_live(e);
    entities.clear_record(e);
}

void MovementWorld::capture_scan(int32_t e, bool building) {
    int32_t x0 = entities.x(e) - 1, y0 = entities.y(e) - 1;
    int32_t x1 = 0, y1 = 0;
    if (building) {
        int32_t d = 0x4ca5c8 + 110 * entities.type(e);
        y1 = tables.executable.int32(d + 0xc) + y0 + 3;
        x1 = tables.executable.int32(d + 0x10) + x0 + 3;
    } else {
        int32_t s = (tables.unit_class(entities.type(e)) == 2) ? 3 : 2;
        x1 = x0 + s;
        y1 = y0 + s;
    }
    if (y0 > y1 || x0 > x1) return;
    for (int32_t yy = y0; yy <= y1; ++yy) {
        for (int32_t xx = x0; xx <= x1; ++xx) {
            int32_t a = occupant(1, xx, yy);
            if (a == 0) {
                a = occupant(2, xx, yy);
                if (a == 0 || entities.int32(a, 0x4a) == 0) continue;
            }
            int32_t c = entities.int32(a, 0x4a);
            if (entities.int32(e, 0x4a) == c) continue;
            if (local_player == c) {
                post(a, 0x83, e, 0, false);
                return;
            }
        }
    }
}

void MovementWorld::transfer_unit(int32_t a, int32_t from, int32_t to) {
    int32_t t = entities.type(a);
    if (from != to) {
        if (from >= 0 && from < 12) {
            int32_t p = from + 1;
            if (players.int32(p, 0x39a) == a) players.set_int32(p, 0x39a, entities.int32(a, 0x76));
            if (players.int32(p, 0x39e) == a) players.set_int32(p, 0x39e, entities.int32(a, 0x72));
            int32_t prev_a = entities.int32(a, 0x72), next_a = entities.int32(a, 0x76);
            if (prev_a != 0) entities.set_int32(prev_a, 0x76, next_a);
            if (next_a != 0) entities.set_int32(next_a, 0x72, prev_a);
            int32_t hb = 0x3a2 + 8 * t, tb = 0x3a6 + 8 * t;
            if (players.int32(p, hb) == a) players.set_int32(p, hb, entities.int32(a, 0x7e));
            if (players.int32(p, tb) == a) players.set_int32(p, tb, entities.int32(a, 0x7a));
            int32_t prev_b = entities.int32(a, 0x7a), next_b = entities.int32(a, 0x7e);
            if (prev_b != 0) entities.set_int32(prev_b, 0x7e, next_b);
            if (next_b != 0) entities.set_int32(next_b, 0x7a, prev_b);
            players.set_int32(p, 0x106 + 4 * t, wrap_sub(players.int32(p, 0x106 + 4 * t), 1));
            int32_t q = to + 1;
            players.set_int32(q, 0x106 + 4 * t, wrap_add(players.int32(q, 0x106 + 4 * t), 1));
        }
        if (to >= 0 && from < 12) {
            int32_t q = to + 1;
            if (players.int32(q, 0x39a) != 0) {
                int32_t tail = players.int32(q, 0x39e);
                players.set_int32(q, 0x39e, a);
                entities.set_int32(tail, 0x76, a);
                entities.set_int32(a, 0x72, tail);
                entities.set_int32(a, 0x76, 0);
            } else {
                players.set_int32(q, 0x39a, a);
                players.set_int32(q, 0x39e, a);
            }
            int32_t hb = 0x3a2 + 8 * t, tb = 0x3a6 + 8 * t;
            if (players.int32(q, hb) != 0) {
                int32_t tail = players.int32(q, tb);
                players.set_int32(q, tb, a);
                entities.set_int32(tail, 0x7e, a);
                entities.set_int32(a, 0x7a, tail);
                entities.set_int32(a, 0x7e, 0);
            } else {
                entities.set_int32(a, 0x7e, 0);
                entities.set_int32(a, 0x7a, 0);
                players.set_int32(q, hb, a);
                players.set_int32(q, tb, a);
            }
        }
        entities.set_int32(a, 0x4a, to + 1);
    }
    int32_t side = to + 1;
    int32_t flags = (side >= 0 && side < PlayerTable::kCount) ? players.int32(side, 0x32e) : 0;
    bool reveal = (local_player == side) || ((flags & 2) != 0 && network_game_active) || session_mode == 0;
    set_flag(a, 0x56, static_cast<int32_t>(0x80000000u), reveal);
    int32_t ai = (side >= 0 && side < static_cast<int32_t>(computer_player_flags.size())) ? computer_player_flags[static_cast<size_t>(side)] : 0;
    entities.set_int32(a, 0x17e, (t != 1 && (ai & 0x10) != 0) ? 5 : entities.int32(a, 0x186));
    set_flag(a, 0x14e, 8, (ai & 1) == 0);
}

void MovementWorld::transfer_ownership(int32_t e, int32_t a) {
    int32_t sa = entities.int32(a, 0x4a), se = entities.int32(e, 0x4a);
    if (sa == se) return;
    switch (entities.category(a)) {
    case 1: {
        auto add = [&](int32_t side, int32_t offset, int32_t v) {
            players.set_int32(side, offset, wrap_add(players.int32(side, offset), v));
        };
        if (sa != 0) add(sa, 0x36e, -1);
        if (se != 0) { add(se, 0x36e, 1); add(se, 0x36a, 1); add(se, 0x37a, 1); }
        transfer_unit(a, sa - 1, se - 1);
        if (tables.executable.int32(0x4bc544 + 184 * entities.type(a)) == 0) {
            if (alternate_resource_rules && se != 0) {
                players.set_int32(se, 0x2fe, wrap_add(players.int32(se, 0x2fe), cargo_resource_value(a)));
            } else if (cargo_resource_value(a) > 0) {
                if (se == 0) break;
                players.set_int32(se, 0x2fe, wrap_add(players.int32(se, 0x2fe), 1));
            }
        }
        if (se != 0) add(se, 0x312, entity_capacity(a));
        break;
    }
    case 3:
        if (se != 0) {
            int32_t t = entities.type(a);
            auto add = [&](int32_t offset, int32_t v) {
                players.set_int32(se, offset, wrap_add(players.int32(se, offset), v));
            };
            add(0x36 + 4 * t, 1);
            add(0x372, 1);
            add(0x376, 1);
            switch (t) {
            case 0x00: case 0x0a: case 0x15: case 0x1f: add(0x302, 5); break;
            case 0x01: case 0x0b: case 0x16: case 0x20: add(0x31a, 0x32); add(0x306, 0x32); add(0x2fa, 0x4e20); break;
            case 0x09: case 0x14: add(0x31a, 0x32); add(0x306, 0x32); add(0x2fa, 0x2710); break;
            case 0x13: case 0x1e: add(0x316, 7); break;
            default: break;
            }
        }
        transfer_repaired_building(a, se);
        break;
    default: break;
    }
    entities.set_int32(a, 0x4a, se);
    if (selection.portrait == e) selection.refresh_flags |= 4;
    if (se != 0) {
        int32_t v = wrap_add(players.int32(se, 0x326), 0x1f4);
        players.set_int32(se, 0x326, v >= 0x1388 ? 0x1388 : v);
    }
}

// ===== WorldItems =====

void MovementWorld::item_frame(int32_t e) {
    int32_t type = entities.type(e);
    if ((!alternate_resource_rules && type == 9) || type == 0xb) {
        if ((entities.flags(e) & 0x20) != 0) {
            auto [carrier, slot] = item_holder(e);
            if (carrier > 0) delete_held_item(e, carrier, slot);
            else delete_entity(e);
        } else {
            delete_entity(e);
        }
        return;
    }
    if ((entities.int32(e, 0x5a) & 4) != 0 && status_index(e, 2) == 0) set_flag(e, 0x5a, 4, false);
    if ((entities.flags(e) & 0x20) != 0) return;
    queue_world_draw(7, e);
    if (type >= 2 && type <= 7 && (entities.flags(e) & 0x40000000) != 0 && (entities.int32(e, 0x5a) & 4) == 0) {
        detonate_item(e, Cell(entities.x(e), entities.y(e)));
    }
}

void MovementWorld::effect_frame(int32_t e) {
    switch (entities.type(e)) {
    case 0xd:
        delete_entity(e);
        selection.refresh_flags = 0xff;
        break;
    case 0x1b:
        entities.set_int32(e, 8, entities.int32(e, 8) + 1);
        if (entities.int32(e, 8) >= 4) {
            delete_entity(e);
            selection.refresh_flags = 0xff;
        }
        break;
    default: break;
    }
}

std::pair<int32_t, int32_t> MovementWorld::item_holder(int32_t item) const {
    int32_t u = live_entity_head, steps = 0;
    while (u != 0 && steps < 4096) {
        steps += 1;
        if (entities.category(u) == 1) {
            for (int32_t slot = 0; slot < 3; ++slot) {
                if (entities.int32(u, 0xba + 4 * slot) == item) return {u, slot};
            }
        }
        u = entities.int32(u, 0x96);
    }
    return {0, -1};
}

void MovementWorld::unlink_live(int32_t e) {
    int32_t next = entities.int32(e, 0x96), prev = entities.int32(e, 0x92);
    if (e == live_entity_head) {
        live_entity_head = next;
        if (next != 0) entities.set_int32(next, 0x92, 0);
    } else {
        if (prev != 0) entities.set_int32(prev, 0x96, next);
        if (next != 0) entities.set_int32(next, 0x92, prev);
        if (entities.int32(next, 0x96) == next) entities.set_int32(next, 0x96, 0);
        if (entities.int32(prev, 0x96) == prev) entities.set_int32(prev, 0x96, 0);
    }
    entities.set_int32(e, 0x96, 0);
    entities.set_int32(e, 0x92, 0);
}

void MovementWorld::delete_entity(int32_t e) {
    if (e == 0) return;
    int32_t x = entities.x(e), y = entities.y(e), c = entities.category(e), t = entities.type(e);
    if (c == 7 && t >= 0x13 && t <= 0x1c) { mission_flag_6180 = 1; mission_flag_5e6c = 0; }
    if (c == 4 || c == 5) {
        remove_occupant(e, x, y);
        remove_occupant(e, x, y + 1);
        remove_occupant(e, x + 1, y);
        remove_occupant(e, x + 1, y + 1);
    } else if (t == 0x1d || t == 0x1e) {
        remove_wall(e, Cell(x, y));
    } else {
        remove_occupant(e, x, y);
    }
    release_targeters_of(e);
    unlink_live(e);
    paths.erase(e);
    entities.held_cell.erase(e);
    entities.clear_record(e);
}

void MovementWorld::remove_vehicle(int32_t v) {
    if (v == 0) return;
    int32_t x = entities.x(v), y = entities.y(v);
    remove_occupant(v, x, y);
    if (tables.executable.int32(0x4bc57c + 184 * entities.type(v)) == 2) {
        remove_occupant(v, x + 1, y);
        remove_occupant(v, x, y + 1);
        remove_occupant(v, x + 1, y + 1);
    }
    release_targeters_of(v);
    int32_t owner = entities.int32(v, 0x4a);
    if (owner > 0 && owner < PlayerTable::kCount) {
        int32_t prev = entities.int32(v, 0x72), next = entities.int32(v, 0x76);
        if (players.int32(owner, 0x38a) == v) players.set_int32(owner, 0x38a, next);
        if (players.int32(owner, 0x38e) == v) players.set_int32(owner, 0x38e, prev);
        if (prev != 0) entities.set_int32(prev, 0x76, next);
        if (next != 0) entities.set_int32(next, 0x72, prev);
        entities.set_int32(v, 0x76, 0);
        entities.set_int32(v, 0x72, 0);
    }
    unlink_live(v);
    int32_t group_prev = entities.int32(v, 0x8a), group_next = entities.int32(v, 0x8e);
    if (group_prev != 0) entities.set_int32(group_prev, 0x8e, group_next);
    if (group_next != 0) entities.set_int32(group_next, 0x8a, group_prev);
    entities.set_int32(v, 0x8a, 0);
    entities.set_int32(v, 0x8e, 0);
    paths.erase(v);
    entities.held_cell.erase(v);
    entities.clear_record(v);
}

void MovementWorld::delete_held_item(int32_t item, int32_t carrier, int32_t slot) {
    if (item == 0) return;
    remove_occupant(item, entities.x(item), entities.y(item));
    release_targeters_of(item);
    unlink_live(item);
    if (slot > -1) {
        selection.refresh_flags = 4;
        entities.set_int32(carrier, 0xba + 4 * slot, 0);
    }
    paths.erase(item);
    entities.held_cell.erase(item);
    entities.clear_record(item);
}

// ===== WallRemoval =====

uint8_t MovementWorld::wall_bits(int32_t type, int32_t cell) const {
    switch (type) {
    case 0x1d: return wall_maps.defensive[static_cast<size_t>(cell)];
    case 0x1e: return wall_maps.offensive[static_cast<size_t>(cell)];
    case 0x1f: return wall_maps.type1f[static_cast<size_t>(cell)];
    default: return wall_maps.type20[static_cast<size_t>(cell)];
    }
}

void MovementWorld::set_wall_bits(int32_t type, int32_t cell, uint8_t value) {
    switch (type) {
    case 0x1d: wall_maps.defensive[static_cast<size_t>(cell)] = value; break;
    case 0x1e: wall_maps.offensive[static_cast<size_t>(cell)] = value; break;
    case 0x1f: wall_maps.type1f[static_cast<size_t>(cell)] = value; break;
    default: wall_maps.type20[static_cast<size_t>(cell)] = value; break;
    }
}

int32_t MovementWorld::wall_entity(int32_t type, Cell cell) const {
    int32_t id = occupants[static_cast<size_t>(cell.index())];
    while (entities.category(id) != 0) {
        if (entities.category(id) == 6 && entities.type(id) == type) break;
        id = entities.next_occupant(id, cell.x, cell.y);
    }
    return (entities.flags(id) & 0x20) == 0 ? id : 0;
}

std::optional<Cell> MovementWorld::wall_neighbor(int32_t x, int32_t y, int32_t entry) const {
    int32_t nx = x + tables.executable.int16(entry);
    int32_t ny = y + tables.executable.int16(entry + 2);
    if (nx < 0 || ny < 0 || nx >= width || ny >= height) return std::nullopt;
    return Cell(nx, ny);
}

void MovementWorld::new_wall_object(int32_t type, int32_t quantity, Cell cell, int32_t owner, int32_t frame, int32_t hp) {
    auto id_opt = spawn_entity(type, 6, quantity);
    if (!id_opt) {
        if (on_movement_notice) on_movement_notice(0x80000431, 160);
        return;
    }
    int32_t id = *id_opt;
    entities.set_int16(id, 0x50, cell.y);
    entities.set_int32(id, 0x52, 0x80080006 + wall_sprite_option);
    entities.set_int16(id, 0x4e, cell.x);
    entities.set_int32(id, 0x4a, owner);
    insert_occupant(id, cell.x, cell.y);
    entities.set_int32(id, 8, frame);
    entities.set_int32(id, 0xca, hp);
}

void MovementWorld::set_wall_frame(int32_t type, Cell cell, int32_t owner, int32_t frame, int32_t quantity, int32_t hp) {
    int32_t existing = wall_entity(type, cell);
    if (existing != 0) entities.set_int32(existing, 8, frame);
    else new_wall_object(type, quantity, cell, owner, frame, hp);
}

void MovementWorld::remove_wall(int32_t e, Cell center) {
    int32_t type = entities.type(e), owner = entities.int32(e, 0x4a);
    int32_t wt = (type == 0x1d) ? 0x1d : 0x1e;
    set_wall_bits(wt, center.index(), 0);
    for (int32_t i = 0; i < 4; ++i) {
        auto c = wall_neighbor(center.x, center.y, 0x4cf9d0 + i * 8);
        if (!c) continue;
        uint8_t mask = tables.executable.byte(0x4c4648 + i);
        set_wall_bits(wt, c->index(), static_cast<uint8_t>(wall_bits(wt, c->index()) & ~mask));
    }
    remove_occupant(e, center.x, center.y);
    redraw_walls(center.x, center.y, wt, owner);
}

void MovementWorld::redraw_walls(int32_t x, int32_t y, int32_t type, int32_t owner) {
    int32_t base = (type == 0x1d) ? 0x100 : 0x112;
    int32_t hp = (type == 0x1e) ? 50 : 75;
    std::vector<Cell> cells;
    for (int32_t i = 0; i < 4; ++i) {
        if (auto c = wall_neighbor(x, y, 0x4cf9d0 + i * 8)) cells.push_back(*c);
    }
    cells.push_back(Cell(x, y));
    for (const Cell& cell : cells) {
        int32_t frame = tables.executable.int32(0x4c4500 + 4 * wall_bits(type, cell.index()));
        if (frame == 13 || frame == (cell == Cell(x, y) ? 16 : 15)) frame += rand() % 2;
        if (frame == -1) continue;
        set_wall_frame(type, cell, owner, frame + base, 60, hp);
    }
}

void MovementWorld::build_wall(int32_t x, int32_t y, int32_t type, int32_t owner_in) {
    int32_t owner = owner_in & 0xff;
    int32_t base = (type == 0x1d) ? 0x100 : 0x112;
    int32_t hp = (type == 0x1e) ? 50 : 75;
    int32_t center = y * 128 + x;
    set_wall_bits(type, center, static_cast<uint8_t>(wall_bits(type, center) | 4));
    for (int32_t i = 0; i < 4; ++i) {
        auto n = wall_neighbor(x, y, 0x4cf9d0 + i * 8);
        if (!n || (wall_bits(type, n->index()) & 4) == 0) continue;
        set_wall_bits(type, n->index(), static_cast<uint8_t>(wall_bits(type, n->index()) | tables.executable.byte(0x4c4648 + i)));
        set_wall_bits(type, center, static_cast<uint8_t>(wall_bits(type, center) | tables.executable.byte(0x4c4640 + i)));
    }
    redraw_walls(x, y, type, owner);
    std::vector<Cell> cells;
    for (int32_t i = 0; i < 4; ++i) {
        if (auto c = wall_neighbor(x, y, 0x4cf9d0 + i * 8)) cells.push_back(*c);
    }
    cells.push_back(Cell(x, y));
    for (const Cell& cell : cells) {
        int32_t frame = tables.executable.int32(0x4c4500 + 4 * wall_bits(type, cell.index()));
        if (frame == -1) continue;
        set_wall_frame(type, cell, owner, frame + base, 60, hp);
    }
}

void MovementWorld::build_barrier(int32_t x, int32_t y, int32_t type, int32_t owner_in) {
    int32_t owner = owner_in & 0xff;
    int32_t base = (type == 0x1f) ? 0 : -0x15;
    int32_t center = y * 128 + x;
    set_wall_bits(type, center, 0xf);
    for (int32_t i = 0; i < 4; ++i) {
        auto n = wall_neighbor(x, y, 0x4b7d70 + i * 8);
        if (!n) continue;
        set_wall_bits(type, n->index(), static_cast<uint8_t>(wall_bits(type, n->index()) | tables.executable.byte(0x4c464c + i)));
    }
    redraw_barriers(x, y, type, owner);
    for (int32_t i = 0; i < 4; ++i) {
        auto n = wall_neighbor(x, y, 0x4b7d70 + i * 8);
        if (!n) continue;
        int32_t frame = tables.executable.int32(0x4c4580 + 4 * wall_bits(type, n->index())) + base;
        int32_t extra = 0;
        if (frame == 0x172) { extra = base + 0x16a; frame = base + 0x16c; }
        else if (frame == 0x173) { extra = base + 0x168; frame = base + 0x166; }
        if (base - frame == 1) continue;
        set_wall_frame(type, *n, owner, frame, 0, 30);
        if (extra != 0) new_wall_object(type, 0, *n, owner, extra, 30);
    }
    int32_t frame = tables.executable.int32(0x4c4580 + 4 * wall_bits(type, center)) + base;
    if (base - frame == 1) return;
    set_wall_frame(type, Cell(x, y), owner, frame, 0, 30);
}

void MovementWorld::redraw_barriers(int32_t x, int32_t y, int32_t type, int32_t owner) {
    int32_t base = (type == 0x1f) ? 0x15d : 0x148;
    std::vector<Cell> cells;
    for (int32_t i = 0; i < 4; ++i) {
        if (auto c = wall_neighbor(x, y, 0x4b7d70 + i * 8)) cells.push_back(*c);
    }
    cells.push_back(Cell(x, y));
    for (const Cell& cell : cells) {
        int32_t frame = tables.executable.int32(0x4c4580 + 4 * wall_bits(type, cell.index())) + base;
        if (base - frame == 1) continue;
        if (base + 1 <= frame && frame <= base + 0x10) frame += rand() % 2;
        if (base - frame == 1) continue;
        set_wall_frame(type, cell, owner, frame, 0, 30);
    }
}

} // namespace ww2
