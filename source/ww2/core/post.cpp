#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace ww2 {

void MovementWorld::post(int32_t e, int32_t msg, int32_t a, int32_t b, bool immediate) {
    if ((entities.i32(e, 0x14e) & 0x40000) != 0) return;
    if (!immediate && network_orders.has_value()) {
        NetworkOrder order{
            network_orders->tick + 2u,
            static_cast<uint16_t>(e),
            static_cast<uint16_t>(msg),
            static_cast<uint16_t>(a),
            static_cast<uint16_t>(b),
        };
        if (!network_orders->enqueue(order, network_orders->local_slot)) diagnostics.emplace_back(0x448680, e);
        return;
    }
    int32_t x = b % 128, y = b / 128;
    if (msg >= 0xd8 && msg <= 0xdb) {
        int32_t m = entities.mode(e);
        if (m != 6 && m != 7 && entities.category(e) <= 2) {
            switch (msg) {
                case 0xd8:
                    set_flag(e, 0x14e, 0x10, false); set_flag(e, 0x14e, 0x08, false);
                    set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, static_cast<int32_t>(0x80000000u), false);
                    entities.set_i16(e, 0x1ec, 0);
                    break;
                case 0xd9:
                    set_flag(e, 0x14e, 0x10, true); set_flag(e, 0x14e, 0x08, false); set_flag(e, 0x14e, 0x20, false);
                    entities.set_i16(e, 0x1ec, 1);
                    break;
                case 0xda:
                    set_flag(e, 0x14e, 0x10, true); set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x20, true);
                    entities.set_i16(e, 0x1ec, 3);
                    break;
                default:
                    set_flag(e, 0x14e, 0x10, false); set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x20, false);
                    entities.set_i16(e, 0x1ec, 2);
                    break;
            }
        }
        return;
    }
    if (msg == 0x90) {
        hud_frame_4 = a;
        if (hud_frame_4 != local_player && on_movement_notice) on_movement_notice(0x8000041au, 160);
        return;
    }
    switch (msg) {
        case 0x79: {
            if (e != 0x3e7) return;
            int32_t n = spawn_entity(0x10, 6, a).value_or(0) & 0xffff;
            entities.set_i16(n, 0x50, static_cast<int16_t>(y));
            entities.set_i16(n, 0x4e, static_cast<int16_t>(x));
            entities.set_i32(n, 0x4a, entities.i32(a, 0x4a));
            insert_occupant(n, x, y);
            entities.set_i32(n, 8, 0);
            return;
        }
        case 0x7a: {
            int32_t n = place_vehicle(e, x, y, 0, 0);
            entities.set_i32(n, 8, 0);
            entities.set_i32(n, 0xca, 1);
            entities.set_i32(n, 0x52, wrap_add(tables.exe->i32(0x4c5f80u + 4u * wall_sprite_option), e));
            return;
        }
        case 0x8d:
            game_speed_setting = a;
            if (x != friendly_fire_4bbd80) {
                friendly_fire_4bbd80 = x;
                bool on = x != 0 && session_mode == 1 && wrap_sub(e, local_player) != -1;
                if (on_movement_formatted_notice) on_movement_formatted_notice(on ? 0x4c2968u : 0x4c2944u, e, 0xa0);
            }
            difficulty = y;
            speed_tables_465530 = game_speed_setting + 1;
            flags_579450 = (option_4bbd70 != 0) ? (flags_579450 | 0x2800) : (flags_579450 & ~0x2800);
            return;
        case 0x7b:
            talk_side_4c5f98 = a;
            if (local_player != a && on_movement_notice) on_movement_notice(0x80000419u, 0xa0);
            return;
        case 0x7c: dialog_4c5e68 = 1; mission_flag_5e6c = 1; return;
        case 0x7d: talk_side_4c5f98 = e; dword_4c6d3c = 10; return;
        case 0x8e: return;
        case 0x97: player_victory(session_mode == 1 ? e : entities.i32(e, 0x4a)); return;
        case 0x98: case 0x99: player_defeat(e, msg == 0x99); return;
        case 0xa3: counter_4b303c = wrap_add(counter_4b303c, 1); return;
        case 0xdc: barrel_explosion(e); break;
        case 0xdd: {
            int32_t cx = entities.i16(e, 0x4e), cy = entities.i16(e, 0x50);
            entities.set_i32(e, 8, entities.i32(e, 8) == 0 ? 1 : 0);
            refresh_cell(cx, cy); refresh_cell(cx + 1, cy);
            refresh_cell(cx, cy + 1); refresh_cell(cx + 1, cy + 1);
            break;
        }
        case 0xf6: entities.set_i32(e, 0x146, a); entities.set_i32(e, 0x142, b); return;
        default: break;
    }
    set_flag(e, 0x56, 0x80000, false);
    int32_t c = entities.category(e);
    if (c == 3) { building_post(e, msg, a, b); return; }
    if (c != 1 && c != 2) return;
    set_flag(e, 0x14e, 0x8000, false);
    if (entities.mode(e) == 0x22 && entities.i32(e, 0xb6) != 0) set_flag(entities.i32(e, 0xb6), 0x14e, 0x100000, false);
    if (unit_pre_switch(e, msg, a, b)) return;
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7 || (entities.flags(e) & 0x100000) != 0) { blocked_post(e, msg, a); return; }
    entities.set_i32(e, 0x17e, 0);
    main_post(e, msg, a, b, x, y);
}

void MovementWorld::building_post(int32_t e, int32_t msg, int32_t a, int32_t b) {
    const auto* img = tables.exe;
    switch (msg) {
        case 0x68:
            if (local_player == a) deselect(e); else set_flag(e, 0x56, 4, false);
            break;
        case 0x77: {
            int32_t s = entities.i32(e, 0x4a);
            if (pay(s, 0x1388, 0x1388, 0, 0)) {
                set_flag(e, 0x14e, 0x80000, true);
                if (s > 0 && s < 13) players.set_i32(s, 0x32e, players.i32(s, 0x32e) | 0x40);
                entities.set_i32(e, 0x1e4, a);
                set_flag(e, 0x5a, 0x200, false);
                add_status(e, 0x64, 9);
                if (entities.i32(e, 0x4a) == local_player) selection.refresh_flags |= 0xf;
                return;
            }
            int32_t owner = entities.i32(e, 0x4a);
            if (owner >= 0 && owner < 13 && b >= 0 && b < 160 && ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(b)] == e) {
                ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(b)] = 0;
            }
            break;
        }
        case 0x78: {
            if (pay(entities.i32(e, 0x4a), 0x1388, 0, 0, 0)) {
                set_flag(e, 0x14e, 0x80000, true);
                entities.set_i32(e, 0x1e4, a);
                int32_t old_type = entities.type(e);
                int32_t new_max = img->i32(0x4ca5ccu + 110u * static_cast<uint32_t>(a));
                int32_t old_max = img->i32(0x4ca5ccu + 110u * static_cast<uint32_t>(old_type));
                if (old_max != 0) entities.set_i32(e, 0xca, wrap_mul(entities.i32(e, 0xca), new_max) / old_max);
                int32_t s = entities.i32(e, 0x4a);
                if (s > 0 && s < 13) {
                    players.add_i32(s, 0x36u + 4u * static_cast<size_t>(entities.type(e)), -1);
                    players.add_i32(s, 0x36u + 4u * static_cast<size_t>(entities.i32(e, 0x1e4)), 1);
                }
                upgrade_building(e);
                entities.set_i32(e, 8, damage_stage(e));
                if (entities.i32(e, 0x4a) == local_player) selection.refresh_flags |= 0xf;
                if (entities.i32(e, 0x4a) != local_player) queue_building_ghost(e);
                if (e == selection.head) selection.refresh_flags = 4;
            }
            int32_t slot = ai_slot_index(a, 3);
            int32_t owner = entities.i32(e, 0x4a);
            if (slot >= 0 && slot < 160 && owner >= 0 && owner < 13 && ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(slot)] == e) {
                ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(slot)] = 0;
            }
            break;
        }
        case 0xf0: {
            bool paid = pay(entities.i32(e, 0x4a), img->i32(0x4bf264), 0, img->i32(0x4bf268), img->i32(0x4bf26c));
            if (!paid && order_costs_enforced) return;
            set_order_mode(e, 0xf0);
            set_flag(e, 0x5a, 0x1000, false);
            add_status(e, 0x64, 0xc);
            break;
        }
        default: break;
    }
}

bool MovementWorld::unit_pre_switch(int32_t e, int32_t msg, int32_t a, int32_t b) {
    const auto* img = tables.exe;
    switch (msg) {
        case 0x22: return (entities.flags(a) & 0x200000) != 0;
        case 0x60: {
            bool paid = pay(entities.i32(e, 0x4a), img->i32(0x4bf31c), 0, img->i32(0x4bf320), img->i32(0x4bf324));
            if (!paid && order_costs_enforced) return true;
            set_order_mode(e, 0x60);
            set_flag(e, 0x5a, 0x1000, false);
            add_status(e, 0x64, 0xc);
            return true;
        }
        case 0x67: {
            int32_t marked = entities.flags(e) & 4;
            select_message(e, b == 0, local_player == a, a);
            if (local_player != a && entities.i8(e, 0x192) == 0 && entities.i16(e, 0x1e2) == 0) return true;
            if (marked != 0) return true;
            int32_t m = entities.mode(e);
            if (m == 6 || m == 7) return true;
            if (open_command_ring_for_select(e)) {
                possession_marker = (possession_marker & ~0xffff) | 2;
                set_flag(e, 0x14e, 0x80, false);
                set_flag(e, 0x56, 4, true);
            }
            return true;
        }
        case 0x68:
            if (local_player == a) deselect(e); else set_flag(e, 0x56, 4, false);
            return true;
        case 0x89: release_cell(entities.x(e), entities.y(e)); return true;
        case 0x8a: reserve_cell(entities.x(e), entities.y(e)); return true;
        case 0x8b:
            if (auto it = paths.find(e); it != paths.end() && !it->second.empty()) refresh_cell(it->second.back().x, it->second.back().y);
            return true;
        case 0x8c:
            if (auto it = paths.find(e); it != paths.end() && !it->second.empty()) reserve_cell(it->second.back().x, it->second.back().y);
            return true;
        case 0x8f: entities.set_i32(e, 0x8a, a); entities.set_i32(e, 0x8e, b); return true;
        case 0xaa: entities.set_i32(e, 0x17e, 0); return true;
        case 0xe5:
            entities.set_i32(e, 0x186, entities.i32(e, 0x17e));
            entities.set_i32(e, 0x18a, entities.i32(e, 0x182));
            entities.set_i32(e, 0x17e, b);
            entities.set_i32(e, 0x182, a);
            if (b == 5) {
                (void)rand_next();
                entities.set_i32(e, 0x62, 0);
                entities.set_i32(e, 0x1e4, 0);
                int32_t d = (a + ((a % 2 == 0) ? 0 : 7)) % 8;
                if (d < 0) d += 8;
                int32_t dx = img->i16(0x4b8418u + 4u * static_cast<uint32_t>(d)) << 2;
                int32_t dy = img->i16(0x4b841au + 4u * static_cast<uint32_t>(d)) << 2;
                int32_t tx = std::clamp<int32_t>(static_cast<int16_t>(dx + entities.x(e)), 0, 127);
                int32_t ty = std::clamp<int32_t>(static_cast<int16_t>(dy + entities.y(e)), 0, 127);
                entities.set_i16(e, 0xe2, static_cast<int16_t>(tx));
                entities.set_i16(e, 0xe4, static_cast<int16_t>(ty));
                Cell from(entities.x(e), entities.y(e)), to(tx, ty);
                if (!line_crosses_water(from, to) && !line_crosses_impassable(from, to)) route_and_set(e, from, to);
            }
            return true;
        case 0xf2:
            set_flag(e, 0x56, 0x10000000, false);
            entities.set_i32(e, 0x215, b);
            entities.set_i32(e, 0x219, a);
            return true;
        case 0xf3:
            entities.set_i32(e, 0xb6, 0);
            set_flag(e, 0x56, 0x10000000, true);
            return true;
        default: return false;
    }
}

void MovementWorld::player_victory(int32_t side) {
    int32_t s = side & 0xffff;
    if (local_player == s) mission_flag_617c = 1;
    if (session_mode != 1 || s == 0 || local_player == s) return;
    int32_t bit = 1 << (((s - 1) & 0xff) & 31);
    if (s > 0 && s < 13 && (players.i32(s, 0x2a6) & bit) != 0) mission_flag_6180 = 1;
}

void MovementWorld::player_defeat(int32_t e, bool quit) {
    int32_t s = e & 0xffff;
    if (session_mode == 1) {
        if (local_player == s) mission_flag_6180 = 1;
        if (s > 0 && s < 13 && (players.i32(s, 0x32e) & 1) != 0) drop_network_slot(s - 1);
        if (!quit) return;
        int32_t p = 0;
        for (int32_t k = 1; k <= 4; ++k) if ((players.i32(k, 0x32e) & 1) != 0) { p = k; break; }
        if (p == 0) return;
        network_host_id_8d1db8 = network_player_ids_8d1dc1[static_cast<size_t>(p - 1)];
        if (p != local_player) return;
        network_game_active = true;
        for (int32_t cur = live_entity_head; cur != 0; cur = entities.i32(cur, 0x96)) {
            int32_t owner = entities.i32(cur, 0x4a);
            if (owner < 1 || owner > 8 || (side_flags(owner) & 2) != 0) {
                set_flag(cur, 0x56, static_cast<int32_t>(0x80000000u), true);
            }
        }
        return;
    }
    if (local_player == s) { mission_flag_6180 = 1; return; }
    if (s > 0 && s < 13 && (players.i32(s, 0x32e) & 2) != 0) reset_computer_player(s);
}

void MovementWorld::drop_network_slot(int32_t slot) {
    if (slot < 0 || slot >= 4) { diagnostics.emplace_back(0x43ab50, slot); return; }
    int32_t side = slot + 1;
    participant_ids[static_cast<size_t>(side)] = 0xff;
    players.set_i32(side, 0x32e, (players.i32(side, 0x32e) | 4) & ~1);
    int32_t seen = 0, count = network_slot_count_8d1dc0;
    for (int32_t i = 0; i < 4 && seen < count; ++i) {
        int32_t pid = participant_ids[static_cast<size_t>(i + 1)];
        if (pid == 0xff || pid == 0xfe || pid == 0xfd) continue;
        uint32_t t = network_slot_ticks_8ea665[static_cast<size_t>(i)];
        if (seen == 0 || t < network_min_tick_8ea6d4) network_min_tick_8ea6d4 = t;
        ++seen;
    }
}

int32_t MovementWorld::group_slowest_speed(int32_t e) const {
    int32_t v = stat_speed(e);
    for (size_t link : {0x8a, 0x8e}) {
        for (int32_t n = entities.i32(e, link); n != 0; n = entities.i32(n, link)) {
            int32_t s = stat_speed(n);
            if (v > s) v = s;
        }
    }
    return v;
}

void MovementWorld::roll_player_table(int32_t e) {
    int32_t owner = entities.i32(e, 0x4a), s = owner - 1;
    if (s < 0 || s >= 12) { diagnostics.emplace_back(0x482380, e); return; }
    (void)spell_school(e);
    int32_t r = rand_next() % 100;
    int32_t t = roll_row_4c8900[static_cast<size_t>(s)], i = roll_index_573850[static_cast<size_t>(s)];
    auto row = [&](int32_t k) { return tables.exe->i32(0x4c8a80u + 4u * static_cast<uint32_t>(k)); };
    if (row(6 * t + i) > r) {
        roll_index_573850[static_cast<size_t>(s)] = 0;
        for (int32_t u = players.i32(owner, 0x392) & 0xffff; u != 0; u = entities.u16(u, 0x76)) (void)rand_next();
    } else {
        roll_index_573850[static_cast<size_t>(s)] = wrap_add(i, 1);
        if (row(6 * t + i + 1) == -1) roll_index_573850[static_cast<size_t>(s)] = 0;
    }
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & 0x7fffffff);
}

int32_t MovementWorld::place_vehicle(int32_t type, int32_t x, int32_t y, int32_t hp, int32_t side) {
    int32_t n = 0;
    if (auto id = entities.allocate_slot(2)) {
        n = *id;
        paths.erase(n);
        entities.set_i32(n, 0x96, live_entity_head);
        entities.set_i32(live_entity_head, 0x92, n);
        live_entity_head = n;
    }
    entities.set_i32(n, 0, type);
    entities.set_i32(n, 8, 2);
    entities.set_i16(n, 0x4e, static_cast<int16_t>(x));
    entities.set_i16(n, 0x50, static_cast<int16_t>(y));
    if (tables.unit_class(type) == 1) insert_occupant(n, x, y);
    else for (int32_t cx = x; cx < x + 2; ++cx) for (int32_t cy = y; cy < y + 2; ++cy) insert_occupant(n, cx, cy);
    entities.set_i32(n, 0x4a, 0);
    entities.set_i32(n, 0xca, hp);
    if (side > 0 && side < 13) {
        int32_t tail = players.i32(side, 0x38e);
        if (players.i32(side, 0x38a) != 0) {
            entities.set_i32(tail, 0x76, n);
            entities.set_i32(n, 0x72, tail);
        } else {
            players.set_i32(side, 0x38a, n);
        }
        players.set_i32(side, 0x38e, n);
    }
    for (int32_t cx = x; cx < x + 2; ++cx) {
        for (int32_t cy = y; cy < y + 2; ++cy) {
            int32_t o = occupant(6, cx, cy);
            if (o != 0 && entities.type(o) == 0x10 && entities.i32(o, 0x4a) != side && entities.i32(o, 8) == 0) barrel_explosion(o);
        }
    }
    return n;
}

void MovementWorld::invulnerable(int32_t e) {
    entities.set_i32(e, 0x10, 5);
    entities.set_i16(e, 0x48, static_cast<int16_t>(entities.i16(e, 0x48) | 0x800));
    recalculate_carrier_stats(e);
    entities.set_i16(e, 0x1ec, 0);
    set_flag(e, 0x5a, 0x20000, false);
    add_status(e, 0xfa, 0x11);
    set_order_mode(e, 0);
    stop_unit(e);
}

void MovementWorld::blocked_post(int32_t e, int32_t msg, int32_t a) {
    if (msg == 0x68) { if (local_player == a) deselect(e); else set_flag(e, 0x56, 4, false); }
    else if (msg == 0x88) roll_player_table(e);
    else if (msg == 0xf4) apply_bits(e, 0x14e, 8, a);
}

void MovementWorld::apply_bits(int32_t e, size_t offset, int32_t bits, int32_t op) {
    int32_t v = entities.i32(e, offset);
    entities.set_i32(e, offset, op == 1 ? (v | bits) : (op == 2 ? (v & ~bits) : (v ^ bits)));
}

void MovementWorld::order_tail(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y, bool route) {
    int32_t side = entities.i32(e, 0x4a);
    if (msg >= 0xb0 && msg <= 0xd7 && side != 0 && (side_flags(side) & 2) != 0) entities.set_i32(e, 0x17e, 0x12);
    if (msg != 0 && !(msg >= 1 && msg <= 5)) set_flag(e, 0x56, 0x30000, false);
    set_order_mode(e, msg);
    entities.set_i32(e, 0xb6, a);
    entities.set_i32(e, 0x62, b);
    set_flag(e, 0x56, 0x10, false);
    if (!route) return;
    Cell start(entities.x(e), entities.y(e));
    Cell goal(x, y);
    entities.set_i16(e, 0xe2, static_cast<int16_t>(goal.x));
    entities.set_i16(e, 0xe4, static_cast<int16_t>(goal.y));
    PathQueue queue = pending_requests;
    int32_t r = route_or_queue(e, start, goal, PathHandler::Replace, queue);
    pending_requests = std::move(queue);
    if (r != 0 && (entities.flags(e) & 2) == 0) path_set(e);
}

void MovementWorld::default_post(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y) {
    if (msg >= 0x23 && msg <= 0x41) {
        set_flag(e, 0x56, 0x10000000, true);
        set_order_mode(e, msg);
        entities.set_i32(e, 0x146, x);
        entities.set_i32(e, 0x142, y);
        return;
    }
    order_tail(e, msg, a, b, x, y, true);
}

void MovementWorld::main_post(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y) {
    const auto* img = tables.exe;
    auto cell_order = [&](int32_t mode, int32_t standing, bool keep = false) {
        entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
        set_order_mode(e, mode);
        if (keep) entities.set_i32(e, 0x1e4, a);
        route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
        entities.set_i32(e, 0x17e, standing);
    };
    switch (msg) {
        case 1: case 2: case 3: case 4: {
            if ((msg == 3 || msg == 4) && entities.i32(e, 0x106) <= 0) {
                use_special_item(e, Cell(entities.x(e), entities.y(e)));
                if (entities.i32(e, 0x4a) == local_player && on_movement_notice) on_movement_notice(0x800006bfu, 0xa0);
                return;
            }
            bool route = true;
            Cell aim(x, y);
            int32_t r = range_result(e, a, aim);
            if (r > 1 && msg != 2 && msg != 4 && line_of_fire(Cell(entities.x(e), entities.y(e)), Cell(entities.x(a), entities.y(a)), e, a)) route = false;
            if (garrison_building(e) != 0 && (entities.flags(e) & 0x200000) == 0) route = false;
            entities.set_i32(e, 0x146, aim.x);
            entities.set_i32(e, 0x142, aim.y);
            if (entities.mode(e) == msg && entities.i32(e, 0xb6) == a) { entities.set_i32(e, 0x62, b); return; }
            if (entities.mode(e) != msg && (entities.i32(e, 0x5a) & 4) == 0) entities.set_i32(e, 8, 0);
            order_tail(e, msg, a, b, x, y, route);
            break;
        }
        case 8:
            entities.set_i32(e, 8, 0);
            remove_status(e, 2); remove_status(e, 0); remove_status(e, 0xf);
            set_flag(e, 0x5a, 0x8005, false);
            add_status(e, b, 0xf);
            order_tail(e, 8, a, b, x, y, true);
            break;
        case 0xa: {
            Cell goal = boarding_goal(Cell(entities.x(a), entities.y(a)));
            order_tail(e, 0xa, a, b, goal.x, goal.y, true);
            break;
        }
        case 0x0b: {
            int32_t m = (can_resume_gathering(e) || entities.type(e) == 2) ? 0x0b : 0;
            int32_t ex = entities.x(e), ey = entities.y(e);
            int32_t dx = std::abs(ex - x), dy = std::abs(ey - y);
            if (m == 0x0b && !(dx == 0 && dy == 0) && dx <= 1 && dy <= 1) {
                set_order_mode(e, 0x0b);
                entities.set_i32(e, 0xea, Direction::choose(Cell(ex, ey), Cell(x, y)));
                gather_arrival(e, Cell(ex, ey));
                if (entities.mode(e) != 0x0b) entities.set_i32(e, 8, 0);
            } else {
                entities.set_i16(e, 0xde, static_cast<int16_t>(kWidth));
                entities.set_i16(e, 0xe0, static_cast<int16_t>(kHeight));
                if (entities.mode(e) != m) entities.set_i32(e, 8, 0);
                order_tail(e, m, a, b, x, y, true);
            }
            break;
        }
        case 0x0c: {
            bool has_cargo = false;
            for (int32_t i = 0; i < 4; ++i) {
                int32_t id = entities.i32(e, 0xba + 4 * size_t(i));
                int32_t t = entities.type(id);
                if (entities.category(id) == 7 && (t == 0 || t == 9 || t == 0xe || t == 0xf)) { has_cargo = true; break; }
            }
            if (!has_cargo) { order_tail(e, 0, 0, b, x, y, true); return; }
            if (entities.i16(e, 0xde) == kWidth) {
                entities.set_i16(e, 0xde, static_cast<int16_t>(entities.x(e)));
                entities.set_i16(e, 0xe0, static_cast<int16_t>(entities.y(e)));
            }
            int32_t t = ((a == 0) ? nearest_depot(entities.x(e), entities.y(e), entities.i32(e, 0x4a)) : a) & 0xffff;
            if (t != 0) route_to_depot(e, t);
            else { set_order_mode(e, 0); set_flag(e, 0x14e, 0x80, false); }
            break;
        }
        case 0x0e: case 0x10: {
            int32_t ex = entities.x(e), ey = entities.y(e);
            int32_t dx = std::abs(ex - x), dy = std::abs(ey - y);
            if ((dx | dy) == 0 || dx > 1 || dy > 1) {
                entities.set_i16(e, 0xde, static_cast<int16_t>(kWidth));
                entities.set_i16(e, 0xe0, static_cast<int16_t>(kHeight));
                if (entities.mode(e) != msg) entities.set_i32(e, 8, 0);
                order_tail(e, msg, a, b, x, y, true);
            } else {
                set_order_mode(e, msg);
                entities.set_i32(e, 0xea, Direction::choose(Cell(ex, ey), Cell(x, y)));
                if (msg == 0x0e) unload_cargo(e, Cell(ex, ey)); else unload_order_arrival(e);
                if (entities.mode(e) != msg) entities.set_i32(e, 8, 0);
            }
            break;
        }
        case 0x0f:
            entities.set_i32(e, 0x13e, entities.mode(e));
            entities.set_i32(e, 0x13a, 0x0f);
            unload_order_arrival(e);
            break;
        case 0x12: case 0x9b: cell_order(0x12, 0x2d); break;
        case 0x13: case 0x9c: cell_order(0x13, 0x2d); break;
        case 0x14: case 0x9d: cell_order(0x14, 0x2d); break;
        case 0x1e: case 0x9a: case 0xa9: cell_order(0x1e, 0x13); break;
        case 0x1f: cell_order(0x1f, 0x13, true); break;
        case 0x20: cell_order(0x20, 0x2e); break;
        case 0x21: cell_order(0x21, 0x2d, true); break;
        case 0x42: {
            int32_t last = cargo_slot_count(e) - 1;
            for (int32_t i = 0; i <= last; ++i) set_flag(entities.i32(e, 0xba + 4 * size_t(i)), 0x56, 0x20000000, false);
            break;
        }
        case 0x43: entities.set_i32(e, 8, 0x28); set_order_mode(e, 0x43); set_flag(e, 0x56, 2, false); break;
        case 0x44: set_order_mode(e, 0x44); entities.set_i32(e, 8, 0x2b); break;
        case 0x45: case 0x46: case 0x47: case 0x48: {
            int32_t id = entities.i32(e, 0xba + 4 * size_t(msg - 0x45));
            entities.set_i32(id, 0x56, entities.flags(id) | 0x20000000);
            break;
        }
        case 0x4d: case 0x4f:
            if (entities.mode(e) != msg) entities.set_i32(e, 8, 0);
            order_tail(e, msg, a, b + 1, x, y, true);
            break;
        case 0x4e: {
            int32_t gx = x, gy = y;
            if (terrain_class(gx, gy) == 2) { if (terrain_class(gx, gy + 1) == 2) gx += 2; else gy += 2; }
            else { if (terrain_class(gx, gy + 1) == 2) gy -= 1; else gx -= 1; }
            if (entities.mode(e) != 0x4e) entities.set_i32(e, 8, 0);
            order_tail(e, 0x4e, a, b, gx, gy, true);
            break;
        }
        case 0x50: case 0x51: {
            int32_t gx = (a != 0) ? (a % 128) : x;
            int32_t gy = (a != 0) ? (a / 128) : y;
            if (entities.mode(e) != msg) entities.set_i32(e, 8, 0);
            order_tail(e, msg, a, b, gx, gy, true);
            break;
        }
        case 0x64: set_order_mode(e, 0x64); break;
        case 0x66:
            deliver(e, std::vector<Cell>{Cell(x, y)}, PathHandler::Replace);
            set_order_mode(e, 0x66);
            path_set(e);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            entities.set_i32(e, 8, 0);
            break;
        case 0x69: {
            int32_t m = entities.mode(e);
            if (m == 6 || m == 7) return;
            if (m == 0x22) set_flag(entities.i32(e, 0xb6), 0x14e, 0x100000, false);
            else if (m >= 0xb0 && m <= 0xd7) {
                int32_t t = entities.i32(e, 0xb6);
                if (entities.i32(t, 0xca) > 0 && tables.building_kind(entities.type(t)) == 1) leave_building(e);
            }
            entities.set_i32(e, 0x1e4, 0);
            stop_unit(e);
            cancel_order(e, entities.mode(e));
            entities.set_i32(e, 8, 0);
            entities.set_i32(e, 0xb6, 0);
            set_order_mode(e, 0);
            set_flag(e, 0x14e, 0x80, false);
            set_flag(e, 0x56, 0x80, false);
            set_flag(e, 0x56, 4, false);
            deliver(e, std::nullopt, PathHandler::Replace);
            set_flag(e, 0x56, 0x30010, false);
            entities.set_i32(e, 0x17e, 0);
            entities.set_i32(e, 0x186, 0);
            entities.set_i32(e, 0x182, 0);
            break;
        }
        case 0x6e: {
            int32_t s = entities.i32(e, 0x4a);
            if (s <= 0 || s >= 13) return;
            int32_t gold = players.i32(s, 0x326), money = players.i32(s, 0x2f2);
            if (gold >= 5000 || money < 2000) return;
            selection.refresh_flags |= 1;
            players.set_i32(s, 0x326, std::min<int32_t>(gold + 1000, 5000));
            players.set_i32(s, 0x2f2, money - 2000);
            if (s == local_player) hud_word_4c94bc = 6;
            break;
        }
        case 0x6f: {
            int32_t amt = rand_next() % 900 + 100;
            int32_t o = occupant(3, entities.x(e), entities.y(e)) & 0xffff;
            int32_t s2 = entities.i32(o, 0x4a);
            if (s2 > 0 && s2 < 13) {
                int32_t bal = players.i32(s2, 0x2f2);
                if (amt >= bal) amt = bal;
                players.set_i32(s2, 0x2f2, bal - amt);
            }
            if (local_player == s2) selection.refresh_flags |= 1;
            if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
            auto item = make_item(0xe, amt, Cell(0, 0));
            if (!item) { if (on_movement_notice) on_movement_notice(0x80000431u, 160); return; }
            entities.set_i32(*item, 0x56, entities.flags(*item) | 0x20);
            int32_t last = cargo_slot_count(e) - 1;
            for (int32_t i = 0; i <= last; ++i) {
                if (entities.i32(e, 0xba + 4 * size_t(i)) == 0) { entities.set_i32(e, 0xba + 4 * size_t(i), *item); break; }
            }
            break;
        }
        case 0x70: deselect(e); remove_entity(e); break;
        case 0x71: recruit_unit(e, a, b); break;
        case 0x72: {
            int32_t k = entities.type(a) - 0x56;
            int32_t race = players.i32(entities.i32(e, 0x4a), 0x2a);
            if (k == 0 || k == 5) { if (race == 3 || race == 4) order_tail(e, 0x72, a, b, x, y, true); }
            else if (k == 1 || k == 2 || k == 6 || k == 7) { if (race == 1) order_tail(e, 0x72, a, b, x, y, true); }
            else if (k == 3 || k == 4 || k == 8 || k == 9) { if (race == 2) order_tail(e, 0x72, a, b, x, y, true); }
            else order_tail(e, 0x72, a, b, x, y, true);
            break;
        }
        case 0x73:
            set_order_mode(e, 0x73);
            set_flag(e, 0x5a, 0x2000, false);
            remove_status(e, 0xd);
            set_flag(e, 0x5a, 0x2000, false);
            add_status(e, half_scaled_timer(img->i32(0x4c43b0)), 0xd);
            break;
        case 0x74: promote(e); break;
        case 0x75:
            if (!pay(entities.i32(e, 0x4a), 0, 0, 0, 0)) { set_order_mode(e, 0); entities.set_i32(e, 0x17e, 0); return; }
            set_flag(e, 0x56, 4, false);
            if (status_index(e, 0xb) != 0) return;
            set_flag(e, 0x5a, 0x800, false);
            add_status(e, scaled_timer(1), 0xb);
            set_order_mode(e, a + 0x12);
            break;
        case 0x76: {
            int32_t kind = (a == 0x21) ? 11 : 10;
            if (status_index(e, kind) == 0) {
                set_order_mode(e, a);
                set_flag(e, 0x5a, 1 << kind, false);
                add_status(e, 60, kind);
            }
            entities.set_i32(e, 0x17e, a == 0x21 ? 0x2d : (a == 0x20 ? 0x2e : 0x13));
            break;
        }
        case 0x83: transfer_ownership(e, a); break;
        case 0x85: pick_up_item(e, a); break;
        case 0x91: break;
        case 0x92: owner_power_expired(e, 0x10000000); break;
        case 0x93: owner_power_expired(e, 0x20000000); break;
        case 0x94: owner_power_expired(e, 0x40000000); break;
        case 0x95: owner_power_expired(e, static_cast<int32_t>(0x80000000u)); break;
        case 0x9e:
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
            break;
        case 0xa0: case 0xa1:
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            set_order_mode(e, msg == 0xa0 ? 0 : a);
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
            entities.set_i32(e, 0x17e, msg == 0xa0 ? 0x15 : 0x14);
            if (msg == 0xa1) entities.set_i32(e, 0x182, a);
            break;
        case 0xa2:
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
            entities.set_i32(e, 0x17e, 0x29);
            entities.set_i32(e, 0x182, a);
            break;
        case 0xa5: case 0xa6: {
            size_t base = (msg == 0xa5) ? 0x18 : 0x28;
            entities.set_i32(e, base, a >> 8); entities.set_i32(e, base + 4, a & 0xff);
            entities.set_i32(e, base + 8, b >> 8); entities.set_i32(e, base + 12, b & 0xff);
            break;
        }
        case 0xa7: case 0xa8:
            if (msg == 0xa8) set_flag(e, 0x56, 0x20000, true);
            entities.set_i32(e, 0x38, a >> 8); entities.set_i32(e, 0x3c, a & 0xff);
            entities.set_i32(e, 0x40, b >> 8); entities.set_i32(e, 0x44, b & 0xff);
            set_flag(e, 0x56, 0x10000, true);
            continue_script(e);
            break;
        case 0xab:
            deliver(e, std::vector<Cell>{Cell(x, y)}, PathHandler::Replace);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            set_order_mode(e, 0xab);
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            entities.set_i32(e, 8, 0);
            break;
        case 0xac:
            if (!can_land_here(e)) return;
            stop_unit(e);
            deliver(e, std::nullopt, PathHandler::Replace);
            set_order_mode(e, 0xac);
            entities.set_i32(e, 8, 4);
            entities.set_i32(e, 0xea, entities.category(e) == 1 ? 1 : 3);
            set_flag(e, 0x56, 0x200000, false);
            clear_selection_mark();
            set_flag(e, 0x56, 4, false);
            set_order_mode(e, 0xac);
            break;
        case 0xae: {
            int32_t gx = x, gy = y, ex = entities.x(e), ey = entities.y(e);
            while (!(terrain_class(gx, gy) == 1 && occupant(3, gx, gy) == 0) && !(gx == ex && gy == ey)) {
                int32_t d = Direction::choose(Cell(gx, gy), Cell(ex, ey));
                gx += kDirectionDeltas[static_cast<size_t>(d)].first;
                gy += kDirectionDeltas[static_cast<size_t>(d)].second;
            }
            deliver(e, std::vector<Cell>{Cell(gx, gy)}, PathHandler::Replace);
            set_order_mode(e, 0xae);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(gx));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(gy));
            entities.set_i32(e, 8, 0);
            break;
        }
        case 0xaf:
            deliver(e, std::nullopt, PathHandler::Replace);
            set_order_mode(e, 0xaf);
            stop_unit(e);
            entities.set_i32(e, 8, 4);
            break;
        case 0xe2:
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            set_order_mode(e, 0xe2);
            entities.set_i32(e, 0x1e4, a);
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
            entities.set_i32(e, 0x17e, 0x13);
            break;
        case 0xf1: {
            int32_t ex = entities.x(e), ey = entities.y(e);
            int32_t dx = std::abs(ex - x), dy = std::abs(ey - y);
            if (entities.type(e) == 0x53 && !(dx == 0 && dy == 0) && dx <= 1 && dy <= 1) {
                set_order_mode(e, 0xf1);
                entities.set_i32(e, 0xea, Direction::choose(Cell(ex, ey), Cell(x, y)));
                gather_site_arrival(e, Cell(ex, ey));
                if (entities.mode(e) != 0xf1) entities.set_i32(e, 8, 0);
            } else {
                int32_t m = (entities.type(e) == 0x53) ? 0xf1 : 0;
                entities.set_i16(e, 0xde, static_cast<int16_t>(kWidth));
                entities.set_i16(e, 0xe0, static_cast<int16_t>(kHeight));
                if (entities.mode(e) != m) entities.set_i32(e, 8, 0);
                order_tail(e, m, a, b, x, y, true);
            }
            break;
        }
        case 0xf4: apply_bits(e, 0x14e, 8, a); break;
        case 0x6a: case 0x6b: case 0x6c: case 0x6d:
            activate_leader_ability(e, msg);
            if (entities.i32(e, 0x4a) == local_player) possession_marker &= ~0xffff;
            break;
        case 0x49: use_healing_item(e); break;
        case 0x4a: use_equipment_item(e); break;
        case 0xde: set_order_mode(e, 0xde); use_teleport_item(e, Cell(x, y)); break;
        case 0x82:
            entities.set_i32(e, 0x20a, group_slowest_speed(e));
            default_post(e, msg, a, b, x, y);
            break;
        case 0xe3: invulnerable(e); break;
        case 0xf5: scenery_changes[wrap_add(wrap_mul(128, b), a)] = sight_hidden(a, b) ? 0x55a : 0x172; break;
        case 0x88: roll_player_table(e); break;
        default: default_post(e, msg, a, b, x, y); break;
    }
}

} // namespace ww2
