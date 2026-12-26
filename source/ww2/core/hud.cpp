#include "world.hpp"
#include "graphics.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ww2 {

// ===== CommandBar =====

void MovementWorld::execute_command_bar(int32_t bit_in, int32_t entity) {
    uint32_t ubit = static_cast<uint32_t>(bit_in);
    command_bar.submenu = 0;
    if (ubit > 27u) return;
    switch (ubit) {
    case 0:
        hud_order_mode = 0; possession_marker = 12; hud_word_4c94bc = 2;
        break;
    case 1:
        hud_order_mode = 1; possession_marker = 11; hud_word_4c94bc = 1;
        break;
    case 2: {
        hud_order_mode = 0; possession_marker = 0; hud_word_4c94bc = 19;
        command_bar.patrol = 0;
        int32_t owner = entities.int32(static_cast<int16_t>(selection.head), 0x4a);
        if (owner == 9 || owner == 11) {
            if (on_sound_cue) on_sound_cue(SoundPlayCue{static_cast<int32_t>(0x80020001u), false});
        }
        command_bar_post_selection(0x69);
        break;
    }
    case 3:
    case 11:
        possession_marker = 3;
        reset_command_panel();
        command_bar.previous_panel = 3;
        command_bar.submenu = (ubit == 3) ? 3 : 11;
        hud_word_4c94bc = 19;
        if (ubit == 11 && command_bar.spell_entity == 0) {
            command_bar.spell_entity = static_cast<int16_t>(selection.head);
        }
        break;
    case 4:
        hud_order_mode = (entities.type(entity) == 0x53) ? 0xf1 : 0xb;
        possession_marker = 8; hud_word_4c94bc = 7;
        break;
    case 5:
        hud_order_mode = 0; possession_marker = 0; hud_word_4c94bc = 11;
        command_bar_post_selection(0xc);
        clear_selection_mark();
        break;
    case 6:
        hud_order_mode = (entities.category(entity) == 1) ? 0xe : 0x10;
        possession_marker = 6; hud_word_4c94bc = 3;
        break;
    case 7:
        command_bar_post_selection(0xab, true);
        possession_marker = 0; hud_word_4c94bc = 3;
        break;
    case 8: {
        if ((entities.flags(entity) & 0x200000) == 0) return;
        hud_order_mode = 0xac; possession_marker = 0; hud_word_4c94bc = 3;
        int32_t current = selection.head;
        while (current != 0) {
            post(current, 0xac, 0, 0, !network_orders.has_value());
            current = entities.int32(current, 0x86);
        }
        break;
    }
    case 9:
        hud_order_mode = 0xae; possession_marker = 12; hud_word_4c94bc = 3;
        break;
    case 10:
        break;
    case 12:
        clear_selection_mark();
        possession_marker = 0; hud_order_mode = 0;
        command_bar_post_selection(0x71);
        break;
    case 13:
        hud_order_mode = 0x22; possession_marker = 9; hud_word_4c94bc = 9;
        break;
    case 14:
        hud_order_mode = 0;
        command_bar_post_selection(0x6f, true);
        clear_selection_mark();
        possession_marker = 0; hud_word_4c94bc = 10;
        break;
    case 15:
    case 16:
    case 20:
    case 21:
        clear_selection_mark();
        switch (ubit) {
        case 15: possession_marker = 28; hud_order_mode = 0x72; break;
        case 16: possession_marker = 30; hud_order_mode = 5; break;
        case 20: possession_marker = 31; hud_order_mode = 0xe0; break;
        default: possession_marker = 29; hud_order_mode = 0xdf; break;
        }
        hud_word_4c94bc = 19;
        break;
    case 17:
        hud_order_mode = 0x82; possession_marker = 12; hud_word_4c94bc = 2;
        break;
    case 18:
        clear_selection_mark();
        hud_word_4c94bc = 19; possession_marker = 0; hud_order_mode = 0;
        post(entity, 0x6e, 0, 0, !network_orders.has_value());
        break;
    case 19:
        hud_order_mode = (entities.type(entity) == 0x18) ? 0xe1 : 0x10;
        possession_marker = 6; hud_word_4c94bc = 3;
        break;
    case 22:
        hud_order_mode = 0; possession_marker = 7; hud_word_4c94bc = 2;
        break;
    case 23:
        clear_selection_mark();
        hud_order_mode = 0; possession_marker = 0;
        command_bar.patrol = 1; hud_word_4c94bc = 2;
        break;
    case 24:
        hud_order_mode = 0; hud_word_4c94bc = 19; possession_marker = 0;
        command_bar_post_selection(0x64);
        break;
    case 25:
        if (entities.int8(selection.head, 0x192) == 0 || session_mode == 1) return;
        clear_selection_mark();
        possession_marker = 0;
        post(entity, 0x7c, local_player, 0, !network_orders.has_value());
        command_bar.talk_pending = 0; hud_word_4c94bc = 19;
        break;
    case 26:
        possession_marker = 1;
        post(entity, 0x7d, local_player, 0, !network_orders.has_value());
        clear_selection_mark();
        break;
    case 27:
        command_bar_post_selection(0xe3, true);
        possession_marker = 0; hud_word_4c94bc = 3;
        break;
    default:
        break;
    }
}

void MovementWorld::cancel_command_targeting() {
    command_bar.submenu = 0;
    command_bar.patrol = 0;
    command_bar.waypoint_count = 0;
    command_bar.display_count = 0;
    command_bar.display_offset = 0;
    command_bar.display_dirty = 1;
    command_bar.display_entries.fill(0);
    selection.refresh_flags |= 1;
    int32_t cursor = static_cast<int16_t>(possession_marker);
    if (cursor == 5) {
        possession_marker &= ~0xffff;
        command_bar.panel_counters.fill(0);
        selection.refresh_flags |= 4;
    } else if (cursor > 2) {
        possession_marker &= ~0xffff;
        reset_command_panel();
    }
}

void MovementWorld::reset_command_panel() {
    command_bar.previous_panel = command_bar.panel;
    command_bar.panel = 7;
    command_bar.page = 0;
    command_bar.panel_counters.fill(0);
    for (auto& rec : command_bar.panel_records) rec.kind = 0;
    selection.refresh_flags |= 0xff;
    if (on_hud_panel_reset) on_hud_panel_reset();
}

void MovementWorld::command_bar_post_selection(int32_t message, bool clear_mark) {
    int32_t current = static_cast<int16_t>(selection.head);
    while (current != 0) {
        if (clear_mark) set_flag(current, 0x56, 4, false);
        int32_t next = entities.int16(current, 0x86);
        switch (message) {
        case 0xab: {
            int32_t packed = static_cast<int32_t>(
                static_cast<uint32_t>(entities.y(current)) * 128u +
                static_cast<uint32_t>(entities.x(current)));
            post(current, message, 0, packed, !network_orders.has_value());
            break;
        }
        case 0x71: {
            int32_t cost = (player_i32(local_player, 0x326) == 5000) ? 1000 : 1500;
            post(current, message, local_player, cost, !network_orders.has_value());
            break;
        }
        case 0x64:
            post(current, 0x69, 0, 0, !network_orders.has_value());
            post(current, message, 0, 0, !network_orders.has_value());
            break;
        default:
            post(current, message, 0, 0, !network_orders.has_value());
            break;
        }
        current = next;
    }
}

// ===== CommandRing =====

void MovementWorld::command_ring_entity_mask(int32_t e, uint32_t caller_mask) {
    auto unit_desc = [&](int32_t t, int32_t off) -> int32_t {
        return tables.executable.int32(0x4bc4d8 + 184 * t + off);
    };
    auto valid_entity = [&](int32_t id) -> bool {
        return id >= 0 && id < static_cast<int32_t>(entities.count());
    };
    uint16_t si = 0;
    auto set_bit = [&](int32_t bit) {
        command_bar.ring_mask |= (1u << static_cast<uint32_t>(bit));
    };
    auto write_count = [&]() {
        command_bar.ring_count = static_cast<int32_t>(((caller_mask & 0xffff0000u) | static_cast<uint32_t>(si)) & 0xffffu);
    };
    int32_t cargo_last = cargo_slot_count(e) - 1;
    int32_t w = entities.int16(e, 0x13a) & 0xffff;
    if (entities.int32(e, 0x4a) == 0 || w == 0xad || w == 0xaf || w == 0xae) {
        command_bar.ring_count = 0;
        return;
    }
    command_bar.ring_count = 0;
    command_bar.ring_mask = 0;
    if (entities.int32(e, 0x13a) == 0x66) { command_bar.ring_count = 0; return; }
    int32_t owner = entities.int32(e, 0x4a);
    int32_t local_faction = player_i32(local_player, 0x2a);
    if (owner == 9 || (owner == 0xb && (entity_faction(e) == local_faction ||
                                        (entity_faction(e) == 3 && local_faction == 4)))) {
        si = 1;
        set_bit(12);
    }
    constexpr std::array<std::pair<int32_t, int32_t>, 2> kSpecialBits{{{0x192, 25}, {0x1e2, 26}}};
    for (auto [offset, bit] : kSpecialBits) {
        int32_t h = selection.head;
        bool marked = (offset == 0x192) ? (entities.int8(h, offset) != 0) : (entities.int16(h, offset) != 0);
        if (marked) {
            int32_t hm = entities.int32(h, 0x13a);
            if (!(hm >= 1 && hm <= 5)) { si = static_cast<uint16_t>(si + 1u); set_bit(bit); }
        }
    }
    owner = entities.int32(e, 0x4a);
    if (owner != local_player) return;
    int32_t f = entities.int32(e, 0x14e);
    if ((f & 0x200) != 0 && entities.int32(e, 0x13a) != 0x64) {
        si = static_cast<uint16_t>(si + 1u); set_bit(24); write_count(); return;
    }
    int32_t cat = entities.int32(e, 4);
    if (!(cat == 1 || (cat == 2 && entities.int32(e, 0xca) != 0 && (f & 0x100000) == 0))) {
        write_count(); return;
    }
    int32_t bp = entities.int16(e, 0x13a) & 0xffff;
    int32_t t = entities.int32(e, 0);
    int32_t byte48 = entities.int8(e, 0x48) & 0xff;
    auto get_side_flags = [&]() -> int32_t {
        int32_t o = entities.int32(e, 0x4a);
        return (o >= 0 && o < PlayerTable::kCount) ? player_flags(o) : 0;
    };
    if (bp == 1 && (byte48 & 0x10) == 0 && (get_side_flags() & static_cast<int32_t>(0x90000000u)) == 0 && t != 0x54) {
        si = static_cast<uint16_t>(si + 1u); set_bit(1);
    }
    if (t == 0x1e && (entities.int8(e, 0x49) & 8) == 0) {
        si = static_cast<uint16_t>(si + 1u); set_bit(27);
    }
    if ((byte48 & 0x10) == 0) {
        int32_t pf = get_side_flags();
        if ((pf & 0x30000000) == 0 && ((pf & 0x80) == 0 || cargo_resource_value(e) <= 0) &&
            entities.int32(e, 0xe6) > 0 && entities.int32(e, 0x11e) > 0) {
            si = static_cast<uint16_t>(si + 1u); set_bit(11);
        }
    }
    if (bp != 0 && bp != 0xb && bp != 0xf1) {
        set_bit(2);
    } else {
        t = entities.int32(e, 0);
        int32_t d0 = unit_desc(t, 0);
        if ((d0 != 0x80 || (entities.flags(e) & 0x200000) != 0) && t != 0x1c && t != 0x1d && unit_desc(t, 4) != 0) {
            set_bit(0);
            si = 2;
            set_bit(17);
            if (command_waypoints_allowed(false)) { si = 3; set_bit(23); }
            si = static_cast<uint16_t>(si + 1u);
            set_bit(22);
        }
        if ((entities.int8(e, 0x48) & 0x10) == 0 && (get_side_flags() & static_cast<int32_t>(0x90000000u)) == 0 &&
            unit_desc(t, 0x70) != 0xd) {
            si = static_cast<uint16_t>(si + 1u); set_bit(1);
        }
        int32_t g = entities.flags(e);
        int32_t mode = entities.int32(e, 0x13a);
        if ((g & 0x200000) == 0 && mode != 0xad && mode != 0xae && (g & 0x20) == 0) {
            int32_t b = occupant(3, entities.int16(e, 0x4e), entities.int16(e, 0x50));
            if (b != 0 && tables.executable.byte(0x4ca605 + 110 * entities.int32(b, 0)) != 0) {
                si = static_cast<uint16_t>(si + 1u); set_bit(14);
            }
        }
        t = entities.int32(e, 0);
        if ((unit_desc(t, 0) & 0x80) != 0 && t != 0x1c && t != 0x1d) {
            if ((entities.flags(e) & 0x200000) != 0) {
                if (can_land_here(e)) set_bit(8);
                si = static_cast<uint16_t>(si + 1u);
            } else {
                set_bit(7);
                si = static_cast<uint16_t>(si + 1u);
            }
        }
        if (entities.int32(e, 0) == 0x1a) { si = static_cast<uint16_t>(si + 1u); set_bit(9); }
        if (unit_build_skill(e) >= 0 || unit_tech_skill(e) >= 0 || entities.int32(e, 0) == 0x53) {
            si = static_cast<uint16_t>(si + 1u); set_bit(4);
        }
        t = entities.int32(e, 0);
        if (unit_desc(t, 0x7c) != -1 || unit_desc(t, 0x80) != -1) {
            if (unit_build_skill(e) > 0 || unit_tech_skill(e) > 0) { si = static_cast<uint16_t>(si + 1u); set_bit(3); }
            si = static_cast<uint16_t>(si + 1u); set_bit(13);
        }
        if (entities.int32(e, 0x122) > 0) { si = static_cast<uint16_t>(si + 1u); set_bit(15); }
        if (entities.int32(e, 0x102) > 1) { si = static_cast<uint16_t>(si + 1u); set_bit(21); }
        int32_t v = entities.int32(e, 0x102);
        if (v > 2 && entities.int32(e, 0x1fe) < v - 2) { si = static_cast<uint16_t>(si + 1u); set_bit(16); }
        if (entities.int32(e, 0) == 0x13) { si = static_cast<uint16_t>(si + 1u); set_bit(20); }
        else if (entities.int32(e, 0) == 0x18) { si = static_cast<uint16_t>(si + 1u); set_bit(19); }
        if ((entities.flags(e) & 2) != 0 || bp != 0) { si = static_cast<uint16_t>(si + 1u); set_bit(2); }
        if (cargo_last >= 0) {
            for (int32_t k = 0; k <= cargo_last; ++k) {
                int32_t c = entities.int32(e, 0xba + 4 * k);
                if (c == 0) continue;
                if (entities.int32(e, 4) == 2) {
                    if ((command_bar.ring_mask & 0x80000u) == 0) { si = static_cast<uint16_t>(si + 1u); set_bit(19); }
                } else if ((command_bar.ring_mask & 0x40u) == 0) {
                    si = static_cast<uint16_t>(si + 1u); set_bit(6);
                }
                if (valid_entity(c) && entities.int32(c, 4) == 7) {
                    int32_t ct = entities.int32(c, 0);
                    if (ct == 0xe || ct == 9 || ct == 0xf || ct == 0) {
                        si = static_cast<uint16_t>(si + 1u); set_bit(5);
                    }
                }
            }
        }
        int32_t o = entities.int32(e, 0x4a);
        if (o >= 0 && o < PlayerTable::kCount && player_i32(o, 0x37e) == e) {
            si = static_cast<uint16_t>(si + 1u); set_bit(18);
        }
    }
    if (stealth_level(e) == 5) { si = static_cast<uint16_t>(si + 1u); set_bit(24); }
    write_count();
}

bool MovementWorld::open_command_ring() {
    command_bar.ring_mask = 0;
    int32_t e = selection.head;
    if (e == 0) return false;
    bool own_busy = false;
    uint32_t mask = 0xffffffffu;
    int32_t n = 0;
    while (e != 0) {
        if (entities.int32(e, 0x4a) == local_player) {
            int32_t m = entities.int32(e, 0x13a);
            if (m != 0 && m != 0xad && m != 0xae && m != 0xaf) own_busy = true;
        }
        n += 1;
        command_ring_entity_mask(e, mask);
        mask &= command_bar.ring_mask;
        e = entities.int32(e, 0x86);
    }
    if (n > 1) mask &= 0xffeffff7u;
    if (own_busy) mask |= 4u;
    if (mask == 0) return false;
    command_bar.ring_count = std::popcount(mask);
    command_bar.ring_mask = mask;
    command_bar.ring_4c94d4 = 0;
    command_bar.ring_4c94d0 = 0;
    command_bar.ring_bit = 0;
    command_bar.ring_kind = 0;
    int32_t s = command_bar.spell_entity & 0xffff;
    int32_t x = entities.int16(s, 0x4e);
    int32_t cam_x = camera_cell.x;
    int32_t dir = (static_cast<uint8_t>(x - cam_x) < 12) ? 1 : -1;
    command_bar.ring_x = static_cast<int32_t>(24u * static_cast<uint32_t>(dir - cam_x + x) + 8u);
    command_bar.ring_y = static_cast<int32_t>(24u * static_cast<uint32_t>(entities.int16(s, 0x50) - camera_cell.y) + 0x19u);
    return true;
}

// ===== CommandWaypoints =====

void MovementWorld::submit_command_waypoints() {
    if (selection.portrait > 0x800) {
        int32_t current = selection.head;
        while (current != 0) {
            prepare_command_waypoints(current);
            post_command_waypoints(current);
            current = entities.int32(current, 0x86);
        }
    } else {
        prepare_command_waypoints(selection.portrait);
        post_command_waypoints(selection.portrait);
    }
    command_bar.patrol = 0;
}

void MovementWorld::prepare_command_waypoints(int32_t entity) {
    int32_t count = static_cast<int32_t>(command_bar.waypoint_count);
    Cell last = command_bar.waypoints[static_cast<size_t>(count - 1)];
    int32_t occupant_id = occupant(1, last.x, last.y);
    if (occupant_id == 0) occupant_id = occupant(2, last.x, last.y);
    bool loop = (occupant_id != 0 && (entities.flags(occupant_id) & 1) != 0);
    entities.set_int32(entity, 0x18, 0);
    if (loop) {
        command_bar.waypoints[static_cast<size_t>(count - 1)] = Cell{entities.x(entity), entities.y(entity)};
    }
    for (int32_t index = 1; index < count; ++index) {
        Cell pt = command_bar.waypoints[static_cast<size_t>(index)];
        entities.set_int32(entity, 0x1c + 8 * (index - 1), pt.x);
        entities.set_int32(entity, 0x20 + 8 * (index - 1), pt.y);
    }
    entities.set_int32(entity, 0x14 + 8 * count, loop ? 0xfe : 0xff);
    if (loop) set_flag(entity, 0x56, 0x20000, true);
    set_flag(entity, 0x56, 0x10000, true);
}

void MovementWorld::post_command_waypoints(int32_t entity) {
    set_flag(entity, 0x56, 0x20000, false);
    set_flag(entity, 0x56, 0x10000, false);
    std::array<int32_t, 6> packed{};
    for (int32_t i = 0; i < 6; ++i) {
        int32_t offset = 0x18 + 8 * i;
        uint32_t high = static_cast<uint32_t>(entities.int32(entity, offset));
        uint32_t low = static_cast<uint32_t>(entities.int32(entity, offset + 4));
        packed[static_cast<size_t>(i)] = static_cast<int32_t>((high << 8) + low);
    }
    post(entity, 0xa5, packed[0], packed[1]);
    post(entity, 0xa6, packed[2], packed[3]);
    post(entity, 0xa7, packed[4], packed[5]);
}

bool MovementWorld::command_waypoints_allowed(bool notify) {
    bool group = selection.portrait > 0x800;
    std::vector<int32_t> ids;
    if (group) {
        ids = selected_entities();
    } else {
        if (selection.portrait == 0 || entities.int32(selection.portrait, 0x4a) != local_player) return false;
        ids.push_back(selection.portrait);
    }
    int32_t count = 0;
    for (int32_t id : ids) {
        int32_t category = entities.category(id);
        if (category != 1 && category != 2) {
            if (notify && on_movement_notice) on_movement_notice(0x800003f1u, 160);
            return false;
        }
        if ((entities.flags(id) & 2) != 0) {
            if (notify && on_movement_notice) on_movement_notice(0x800003eeu, 160);
            return false;
        }
        count += 1;
        if (group && count > 16) {
            if (notify && on_movement_notice) on_movement_notice(0x800003efu, 160);
            return false;
        }
    }
    return true;
}

bool MovementWorld::append_command_waypoint(Cell input) {
    if (!command_waypoints_allowed(true)) {
        command_bar.waypoint_count = 0;
        return false;
    }
    Cell cell{static_cast<int16_t>(input.x), static_cast<int16_t>(input.y)};
    if (command_bar.waypoint_count == 0) {
        command_bar.waypoint_limit = (selection.portrait > 0x800 && selection.head == 0) ? 0 : 5;
        command_bar.waypoint_limit_reached = false;
        if (selection.portrait > 0x800) {
            command_bar.waypoints[0] = Cell{255, 255};
        } else {
            command_bar.waypoints[0] = Cell{entities.x(selection.portrait), entities.y(selection.portrait)};
        }
        command_bar.waypoints[1] = cell;
        command_bar.waypoint_count = 2;
    } else if (command_bar.waypoint_count < command_bar.waypoint_limit) {
        command_bar.waypoints[command_bar.waypoint_count] = cell;
        command_bar.waypoint_count = static_cast<uint8_t>(command_bar.waypoint_count + 1u);
    }
    Cell previous = command_bar.waypoints[static_cast<size_t>(command_bar.waypoint_count - 2)];
    bool too_far = false;
    if (previous.x == 255) {
        for (int32_t id : selected_entities()) {
            if (cell_distance(cell, Cell{entities.x(id), entities.y(id)}) > 50u) { too_far = true; break; }
        }
    } else {
        too_far = cell_distance(cell, previous) > 50u;
    }
    if (too_far) {
        if (on_movement_notice) on_movement_notice(0x800003f0u, 160);
        command_bar.waypoint_count = static_cast<uint8_t>(command_bar.waypoint_count - 1u);
        if (command_bar.waypoint_count == 1) command_bar.waypoint_count = 0;
        return false;
    }
    int32_t count = static_cast<int32_t>(command_bar.waypoint_count);
    if (command_bar.waypoints[static_cast<size_t>(count - 2)] == command_bar.waypoints[static_cast<size_t>(count - 1)]) {
        command_bar.waypoint_count = static_cast<uint8_t>(command_bar.waypoint_count - 1u);
        if (command_bar.waypoint_count == 1) {
            command_bar.waypoint_count = 0;
            command_bar.patrol = 0;
            return false;
        }
        return true;
    }
    if (command_bar.waypoint_count == command_bar.waypoint_limit) {
        if (command_bar.waypoint_limit_reached) return true;
        command_bar.waypoint_limit_reached = true;
    }
    return false;
}

// ===== TopHUD =====

std::vector<TopHUDDraw> MovementWorld::top_hud_draws(bool visible, int32_t frame4, const std::string& network_name) {
    int32_t side = local_player;
    auto field = [&](size_t off) -> int32_t { return player_i32(side, off); };
    uint32_t bank_u = static_cast<uint32_t>(field(0x2a)) - 0x7ffefc82u;
    int32_t bank = static_cast<int32_t>(bank_u);
    std::vector<TopHUDDraw> draws;
    std::array<int32_t, 4> clip{0, 0, 640, 480};
    auto sprite = [&](int32_t resource, int32_t frame, int32_t x = 0, int32_t y = 0) {
        draws.push_back(TopHUDDraw{0, {resource, frame, x, y, 0}, clip, ""});
    };
    auto text = [&](const std::string& value, int32_t x, bool limit = false) {
        draws.push_back(TopHUDDraw{2, {x, 7, 98, static_cast<int32_t>(limit ? 0x8001036du : 0x8001036cu)}, clip, value});
    };
    clip = {0, 0, 640, 25}; sprite(bank, 0);
    clip = {0, 0, 640, 480};
    if (alternate_resource_rules) sprite(bank, 3);
    sprite(bank, 42);
    if (visible) {
        clip = {478, 0, 640, 90}; sprite(bank, 1);
        clip = {488, 325, 640, 480}; sprite(bank, 1);
        clip = {0, 0, 640, 480};
    } else {
        sprite(bank, 43);
    }
    sprite(bank, 2);
    if (frame4 != 0) sprite(bank, 4);
    if (local_working_flag != 0 && visible) sprite(bank, 5);
    int32_t leader = field(0x37e);
    int32_t type = (leader == 0) ? field(0x2c6) : entities.type(leader);
    if (visible) {
        sprite(static_cast<int32_t>(static_cast<uint32_t>(type) - 0x7ffefd1au), 0, 539, 27);
        const auto& raw = entities.raw_bytes();
        size_t start = static_cast<size_t>(leader) * EntityTable::kStride + 0x152u;
        std::string name;
        for (size_t idx = start; idx < raw.size() && raw[idx] != 0; ++idx) {
            name.push_back(static_cast<char>(raw[idx]));
        }
        if (session_mode == 1) {
            draws.push_back(TopHUDDraw{2, {506, 7, 108, static_cast<int32_t>(0x8001036cu)}, clip, network_name});
        } else if (!name.empty()) {
            if (leader == 0) {
                name.clear();
                for (size_t offset = 0x2ca; offset < 1762; offset += 4) {
                    uint32_t word = static_cast<uint32_t>(field(offset));
                    bool done = false;
                    for (int b = 0; b < 4; ++b) {
                        uint8_t ch = static_cast<uint8_t>((word >> (b * 8)) & 0xffu);
                        if (ch == 0) { done = true; break; }
                        name.push_back(static_cast<char>(ch));
                    }
                    if (done) break;
                }
            }
            draws.push_back(TopHUDDraw{2, {506, 7, 108, static_cast<int32_t>(0x8001036cu)}, clip, name});
        } else {
            draws.push_back(TopHUDDraw{3, {506, 7, 108, static_cast<int32_t>(static_cast<uint32_t>(type) - 0x7fffff09u), static_cast<int32_t>(0x8001036cu)}, clip, ""});
        }
    }
    int32_t gauge = std::min<int32_t>(field(0x326), 5000);
    set_player_i32(side, 0x326, gauge);
    if (visible) {
        int32_t neg = static_cast<int32_t>(0u - (static_cast<uint32_t>(gauge) * 41u));
        sprite(bank, 6, 0, neg / 5000);
        if (gauge == 5000) sprite(bank, 41);
    }
    int32_t hp = entities.int32(leader, 0xca);
    int32_t w = original_hud_bar_width(hp, entity_value(leader));
    if (hp != 0 && w <= 1) w = 1;
    if (w != 0 && visible) {
        draws.push_back(TopHUDDraw{1, {540, 83, w, 4, 77}, clip, ""});
    }
    if (leader != 0 && visible) {
        int32_t abilities = tables.executable.int32(0x4bc564 + 184 * type);
        if (abilities != -1) {
            constexpr std::array<std::pair<int32_t, int32_t>, 4> kAbil{{{29, 7}, {30, 11}, {31, 9}, {28, 13}}};
            for (auto [bit, frame] : kAbil) {
                uint32_t mask = 1u << static_cast<uint32_t>(bit);
                if ((static_cast<uint32_t>(abilities) & mask) != 0) {
                    sprite(bank, frame + (((static_cast<uint32_t>(player_flags(side)) & mask) != 0) ? 1 : 0));
                }
            }
        }
    }
    text(std::to_string(field(0x2f2)), 37);
    if (alternate_resource_rules) text(std::to_string(field(0x30a)), 379, field(0x306) <= field(0x30a));
    text(std::to_string(field(0x31e)), 208, field(0x31a) <= field(0x31e));
    selection.refresh_flags &= ~1;
    return draws;
}

// ===== UnitHUD =====

int32_t MovementWorld::unit_hud_attack(int32_t e) {
    int32_t base = 0x4bc4d0 + 184 * entities.type(e);
    auto d = [&](int32_t off) -> int32_t { return tables.executable.int32(base + off); };
    uint32_t scale_bits = static_cast<uint32_t>(tables.executable.int32(0x4b2010));
    double scale = static_cast<double>(std::bit_cast<float>(scale_bits));
    int32_t s1 = static_cast<int32_t>(static_cast<uint32_t>(d(0x10)) + static_cast<uint32_t>(d(0x14)));
    int32_t s2 = static_cast<int32_t>(static_cast<uint32_t>(d(0x1c)) + static_cast<uint32_t>(d(0x20)));
    float first = static_cast<float>(static_cast<double>(s1) * scale * static_cast<double>(d(0x18)));
    float second = static_cast<float>(static_cast<double>(s2) * scale * static_cast<double>(d(0x24)));
    double value = 0.0;
    if (std::bit_cast<int32_t>(first) > 0) {
        value = (std::bit_cast<int32_t>(second) > 0) ? (static_cast<double>(first) + static_cast<double>(second))
                                                     : static_cast<double>(first);
    } else {
        value = static_cast<double>(second);
    }
    int64_t integer = (std::isfinite(value) && value >= -9223372036854775808.0 && value < 9223372036854775808.0)
        ? static_cast<int64_t>(value)
        : std::numeric_limits<int64_t>::min();
    int32_t truncated = static_cast<int32_t>(integer);
    return damage_bonus(truncated / 2, e, 0);
}

std::vector<std::pair<int32_t, int32_t>> MovementWorld::unit_hud_skills(int32_t e) const {
    std::vector<std::pair<int32_t, int32_t>> result;
    for (int32_t kind = 0; kind < 12; ++kind) {
        if (kind == 6 || kind == 7 || kind == 10) continue;
        int32_t raw = entities.int32(e, 0x102 + 4 * kind);
        if (raw < 0 || result.size() == 5) continue;
        int32_t value = raw;
        switch (kind) {
        case 2: value = unit_build_skill(e); break;
        case 3: value = unit_tech_skill(e); break;
        case 4: value = weapon_level(e); break;
        case 9: value = stealth_level(e); break;
        default: break;
        }
        result.emplace_back(kind, value);
    }
    return result;
}

int32_t MovementWorld::unit_hud_skill_frame(int32_t kind, int32_t value) const {
    int32_t frame = tables.executable.int32(0x4c6790 + 4 * kind);
    if (frame == 0x32) frame = tables.executable.int32(0x4c6760 + 4 * value);
    else if (frame == 0x36) frame = tables.executable.int32(0x4c6778 + 4 * value);
    return std::max<int32_t>(0, frame);
}

std::vector<TopHUDDraw> MovementWorld::unit_hud_draws(int32_t e, bool skills_page, uint8_t phase, int32_t supply_stack_residue) {
    std::vector<TopHUDDraw> draws;
    for (auto& r : command_bar.panel_records) r.kind = 0;
    std::array<int32_t, 4> clip{488, 90, 640, 325};
    int32_t bank = static_cast<int32_t>(static_cast<uint32_t>(player_i32(local_player, 0x2a)) - 0x7ffefc82u);
    auto sprite = [&](int32_t frame, int32_t x = 0, int32_t y = 0, std::optional<int32_t> resource = std::nullopt) {
        draws.push_back(TopHUDDraw{0, {resource.value_or(bank), frame, x, y, 0}, clip, ""});
    };
    auto text = [&](int32_t value, int32_t x, int32_t y, int32_t w) {
        draws.push_back(TopHUDDraw{2, {x, y, w, static_cast<int32_t>(0x8001036cu)}, clip, std::to_string(value)});
    };
    auto fill = [&](int32_t x, int32_t y, int32_t w, int32_t color) {
        draws.push_back(TopHUDDraw{1, {x, y, w, 4, color}, clip, ""});
    };
    auto stance = [&](int32_t flags) {
        for (int32_t frame : {24, 26, 28, 30}) sprite(frame);
        int32_t index = ((flags & 8) != 0 ? 2 : 0) + ((flags & 16) != 0 ? 1 : 0);
        int32_t x = 505 + 30 * index;
        command_bar.stance_rectangle = {x, 223, x + 27, 250};
        draws.push_back(TopHUDDraw{4, {x, 223, x + 27, 250, 2, HUDTickState::border_color(phase)}, clip, ""});
    };
    int32_t category = entities.category(e), type = entities.type(e), owner = entities.int32(e, 0x4a);
    int32_t flags = entities.int32(e, 0x14e);
    bool owned = (owner == local_player);
    sprite(16);
    if (category != 1 && category != 2) return draws;
    if (category == 1) command_bar.stance_rectangle.fill(0);
    int32_t foreign = (category == 1 && !owned && owner >= 1 && owner <= 4) ? entity_faction(selection.head) : 0;
    const auto& raw = entities.raw_bytes();
    std::string name;
    for (size_t off = static_cast<size_t>(e) * EntityTable::kStride + 0x152u; off < raw.size() && raw[off] != 0; ++off) {
        name.push_back(static_cast<char>(raw[off]));
    }
    if (foreign != 0 || name.empty()) {
        int32_t resource = (foreign != 0)
            ? static_cast<int32_t>(0x800001cbu + static_cast<uint32_t>(foreign))
            : static_cast<int32_t>(0x800000f7u + static_cast<uint32_t>(type));
        draws.push_back(TopHUDDraw{3, {506, 101, 115, resource, static_cast<int32_t>(0x8001036cu)}, clip, ""});
    } else {
        draws.push_back(TopHUDDraw{2, {506, 101, 115, static_cast<int32_t>(0x8001036cu)}, clip, name});
    }
    int32_t port_res = (foreign != 0)
        ? static_cast<int32_t>(0x80010388u + static_cast<uint32_t>(foreign))
        : static_cast<int32_t>(0x800102e6u + static_cast<uint32_t>(type));
    sprite(0, (category == 1) ? 539 : 538, 120, port_res);
    int32_t hp = entities.int32(e, 0xca);
    int32_t health = original_hud_bar_width(hp, entity_value(e));
    if (category == 1 || hp != 0) health = std::max<int32_t>(1, health);
    if (health > 0) fill(540, 176, health, 77);
    int32_t slots = cargo_slot_count(e);
    if (category == 1 && owned) {
        int32_t maximum = tables.executable.int32(0x4bc518 + 184 * type);
        if (maximum != 0) {
            sprite(17);
            int32_t mana = original_hud_bar_width(entities.int32(e, 0xe6), maximum);
            if (mana > 0) fill(540, 187, mana, 15);
        }
    }
    if (category == 2 && owned && slots > 0) {
        int32_t pip_x = 512;
        for (int32_t slot = 0; slot < slots; ++slot) {
            sprite(35, 20 * slot);
            if (entities.int32(e, 0xba + 4 * slot) != 0) { fill(pip_x, 286, 4, 10); pip_x += 20; }
        }
    }
    int32_t consumption = cargo_resource_value(e);
    int32_t fallback = (category == 1) ? supply_stack_residue : ((owned && slots > 0) ? 0 : slots - 1);
    int32_t supply = alternate_resource_rules ? consumption : ((consumption > 0) ? 1 : fallback);
    sprite(18); sprite(19);
    text(supply, 507, 161, 23); text(entity_capacity(e), 507, 125, 23);
    int32_t armor = stat_armor(e);
    sprite(21); text(armor, 517, 202, 23);
    int32_t magic = entities.int32(e, 0x11e);
    if (magic > 0) { sprite(22); text(magic, 552, 203, (category == 1) ? 26 : 23); }
    int32_t atk = unit_hud_attack(e);
    sprite(23); text(atk, 588, 203, (category == 1) ? 24 : 23);
    if (!owned) return draws;
    bool cyber = (category == 2) || ((tables.executable.byte(0x4bc587 + 184 * type) & 16) != 0);
    if (category == 2) sprite(33);
    if (cyber) {
        for (int32_t y : {0, 23, 46}) sprite(20, 0, y);
        int32_t y = 124;
        for (int32_t bit = 21; bit <= 29; ++bit) {
            if ((flags & (1 << bit)) != 0) {
                sprite(bit - 18, 600, y, static_cast<int32_t>(0x8001037du));
                y += 23;
            }
        }
    } else if ((flags & 7) != 0) {
        sprite(20);
        sprite(((flags & 1) != 0) ? 1 : (((flags & 2) != 0) ? 0 : 2), 600, 124, static_cast<int32_t>(0x8001037du));
    }
    if (category == 2) { stance(entities.int32(selection.head, 0x14e)); return draws; }
    if (!skills_page) {
        if (slots > 0) {
            for (int32_t slot = 0; slot < slots; ++slot) {
                sprite(32, slot * 46);
                int32_t item = entities.int32(e, 0xba + 4 * slot);
                if (item != 0) {
                    sprite(entities.int32(item, 8), 509 + slot * 46, 256, entities.int32(item, 0x52));
                }
            }
        }
        stance(flags);
    } else {
        for (int32_t row = 0; row < 5; ++row) {
            for (int32_t col = 0; col < 6; ++col) {
                if (row != 4 || col != 5) sprite(44, col * 18, row * 18);
            }
        }
        auto skills = unit_hud_skills(e);
        command_bar.skill_rows.fill(-1);
        for (size_t row = 0; row < skills.size(); ++row) {
            auto [sk_kind, sk_val] = skills[row];
            command_bar.skill_rows[2 * row] = sk_kind;
            command_bar.skill_rows[2 * row + 1] = sk_val;
            int32_t r = static_cast<int32_t>(row);
            if (sk_kind == 5 || sk_kind == 9) {
                if (sk_val > 0 && sk_val < 256) {
                    for (int32_t col = 0; col < sk_val; ++col) {
                        sprite(((sk_kind == 5) ? 50 : 54) + col, col * 18, r * 18);
                    }
                }
            } else if (sk_val == 0) {
                sprite(unit_hud_skill_frame(sk_kind, 0), 0, r * 18);
                sprite(60, 0, r * 18);
            } else if (sk_val > 0 && sk_val < 256) {
                for (int32_t col = 0; col < sk_val; ++col) {
                    sprite(unit_hud_skill_frame(sk_kind, sk_val), col * 18, r * 18);
                }
            }
        }
    }
    sprite(33);
    return draws;
}

// ===== BuildingHUD =====

int32_t MovementWorld::original_hud_bar_width(int32_t value, int32_t maximum) {
    if (value == 0 || maximum == 0) return 0;
    if (maximum < value) return std::min<int32_t>(maximum, 48);
    int32_t num = static_cast<int32_t>(static_cast<uint32_t>(value) * 48u + static_cast<uint32_t>(maximum >> 1));
    return num / maximum;
}

int32_t MovementWorld::building_hud_health_width(int32_t entity) const {
    int32_t hp = entities.int32(entity, 0xca);
    int32_t maximum = tables.executable.int32(0x4ca5cc + 110 * entities.type(entity));
    int32_t w = original_hud_bar_width(hp, maximum);
    if (hp != 0 && w <= 0) return 1;
    return std::max<int32_t>(0, w);
}

std::vector<TopHUDDraw> MovementWorld::building_card_hud_draws(int32_t e, const std::function<std::string(int32_t)>& resource_text) {
    for (auto& r : command_bar.panel_records) r.kind = 0;
    std::array<int32_t, 4> clip{488, 90, 640, 325};
    int32_t type = entities.type(e);
    int32_t bank = static_cast<int32_t>(static_cast<uint32_t>(player_i32(local_player, 0x2a)) - 0x7ffefc82u);
    std::vector<TopHUDDraw> draws;
    draws.push_back(TopHUDDraw{0, {bank, 16, 0, 0, 0}, clip, ""});
    draws.push_back(TopHUDDraw{3, {509, 101, 115, static_cast<int32_t>(static_cast<uint32_t>(type) - 0x7ffffd9bu), static_cast<int32_t>(0x8001036cu)}, clip, ""});
    draws.push_back(TopHUDDraw{0, {static_cast<int32_t>(static_cast<uint32_t>(type) - 0x7ffefd47u), 0, 539, 120, 0}, clip, ""});
    int32_t w = building_hud_health_width(e);
    if (w > 0) draws.push_back(TopHUDDraw{1, {540, 176, w, 4, 77}, clip, ""});
    if (entities.int32(e, 0x4a) != local_player) return draws;
    for (const auto& action : refresh_building_action_records(e)) {
        draws.push_back(TopHUDDraw{5, {action.resource, action.frame, action.x, action.y, action.opaque ? 1 : 0}, clip, ""});
    }
    if (!alternate_resource_rules && (type == 0 || type == 10 || type == 21 || type == 31)) {
        for (int32_t y : {100, 124, 158, 182}) {
            draws.push_back(TopHUDDraw{0, {bank, 36, 0, y, 0}, clip, ""});
        }
        int32_t users = player_i32(local_player, 0x2fe);
        int32_t supporting = player_i32(local_player, 0x302);
        struct Row { int32_t y; int32_t id; int32_t val; };
        std::array<Row, 4> rows{{
            {201, 0x7dd, 0},
            {225, (users == 1) ? 0x7de : 0x7df, users},
            {259, 0x7e0, 0},
            {283, (supporting == 1) ? 0x7e1 : 0x7e2, supporting},
        }};
        for (const auto& row : rows) {
            std::string fmt = resource_text ? resource_text(row.id) : "";
            std::string txt = fmt;
            if (row.id == 0x7df || row.id == 0x7e2) {
                char buf[256];
                std::snprintf(buf, sizeof(buf), fmt.c_str(), row.val);
                txt = buf;
            }
            draws.push_back(TopHUDDraw{2, {509, row.y, 115, static_cast<int32_t>(0x8001036cu)}, clip, txt});
        }
    }
    return draws;
}

// ===== BuildingActionPanel =====

std::vector<BuildingActionDraw> MovementWorld::building_action_press_draws(int32_t x_in, int32_t y_in) const {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    if (x < 505 || x > 652 || y < 121 || y > 315) return {};
    int32_t dx = x - 505, column = dx / 44, top = (column == 1) ? 190 : 121;
    int32_t dy = y - top, row = dy / 28;
    if (dx % 30 > 27 || dy % 32 > 27) return {};
    int32_t slot = (column == 2) ? (11 + row) : (7 * column + row);
    auto fields = submenu_click_fields(slot);
    if (!fields.has_value() || fields->kind == 0) return {};
    int32_t frame = command_bar.panel_records[static_cast<size_t>(slot)].frame + 56;
    int32_t px = 508 + 44 * column, py = top + 28 * row;
    int32_t faction = player_i32(local_player, 0x2a);
    int32_t resource = static_cast<int32_t>(static_cast<uint32_t>(faction) - 0x7ffefc82u);
    return {
        BuildingActionDraw{false, resource, 61, px - 2, py - 2},
        BuildingActionDraw{true, static_cast<int32_t>(0x800102b5u), frame, px, py},
    };
}

std::vector<BuildingActionDraw> MovementWorld::refresh_building_action_records(int32_t entity) {
    int32_t owner = entities.int32(entity, 0x4a);
    if (owner != local_player) return {};
    const Executable& image = tables.executable;
    int32_t type = entities.type(entity);
    int32_t descriptor = 0x4ca5c8 + 110 * type;
    int32_t faction = player_i32(local_player, 0x2a);
    int32_t researched = player_i32(local_player, 0x32a);
    bool busy = ((entities.int32(entity, 0x14e) & 0x80000) != 0) ||
                (entities.category(entity) == 3 && type == 0x1c && entities.int32(entity, 0x13a) == 0xf0);
    bool active = entities.int32(entity, 0xca) > 0;
    int32_t research = image.int32(descriptor + 0x42);
    std::vector<BuildingActionDraw> draws;
    auto draw = [&](bool opaque, int32_t res, int32_t frame, int32_t x, int32_t y) {
        draws.push_back(BuildingActionDraw{opaque, res, frame, x, y});
    };
    auto icon = [&](int32_t frame, int32_t x, int32_t y, int32_t mask) {
        draw(false, static_cast<int32_t>(0x8001037eu + static_cast<uint32_t>(faction)), 61, x - 2, y - 2);
        draw(true, static_cast<int32_t>(0x800102b5u), frame, x, y);
        if (mask != 0) draw(false, static_cast<int32_t>(0x800102b5u), 112, x, y);
    };
    auto with_busy = [&](int32_t mask) -> int32_t { return mask | (busy ? 0x200000 : 0); };
    auto visible = [](int32_t mask) -> bool { return (mask & 0x0fffffff) == 0; };
    auto make_rec = [](uint8_t kind, int32_t cmd, int32_t mask, int32_t frame) -> SubmenuRecord {
        return SubmenuRecord{kind, (mask == 0) ? cmd : 0, mask, frame};
    };
    if (active) {
        int32_t slot = 0, y = 121;
        for (int32_t bit = 0; bit < 21; ++bit) {
            if ((research & (1 << bit)) == 0 || (researched & (1 << bit)) != 0) continue;
            if (bit < 16 && is_unit_campaign_restricted(image.int32(0x4c6570 + bit * 4))) continue;
            int32_t command = 0x68 + bit;
            int32_t gate = (bit >= 16 && bit <= 18) ? (0x5f + bit - 16) : 0x63;
            int32_t mask = building_action_restrictions(owner, gate);
            if (!visible(mask)) continue;
            int32_t restricted = with_busy(mask), frame = building_action_icon_frame(command);
            command_bar.panel_records[static_cast<size_t>(slot)] = make_rec(4, command, restricted, frame);
            icon(frame, 508, y, restricted);
            slot += 1; y += 28;
        }
    }
    int32_t attribute_slot = 4, attribute_y = 233;
    for (int32_t bit = 21; bit <= 27; ++bit) {
        if ((research & (1 << bit)) == 0) continue;
        bool first = (bit == 21 || bit == 22 || bit == 23 || bit == 26);
        int32_t cap = (bit == 22 || bit == 24 || bit == 27) ? 4 : 6;
        int32_t level = player_i32(local_player, first ? 0x34a : 0x34e);
        int32_t effective = (level >= cap) ? -1 : level;
        int32_t mask = building_action_restrictions(owner, 0x63);
        if (visible(mask) && effective >= 1) {
            int32_t restricted = with_busy(mask), frame = building_action_icon_frame(effective + 125);
            command_bar.panel_records[static_cast<size_t>(attribute_slot)] = make_rec(4, first ? 125 : 126, restricted, frame);
            if (bit == 22 || bit == 23 || bit == 26) {
                draw(false, static_cast<int32_t>(0x8001037eu + static_cast<uint32_t>(faction)), 38, 0, 0);
            }
            if (bit == 24 || bit == 25 || bit == 27) {
                draw(false, static_cast<int32_t>(0x8001037eu + static_cast<uint32_t>(faction)), 39, 0, 0);
            }
            icon(frame, 508, attribute_y, restricted);
        }
        attribute_slot += 2; attribute_y += 56;
    }
    if (active) {
        int32_t slot = 7, y = 190;
        for (int32_t i = 0; i < 5; ++i) {
            int32_t unit = image.int32(descriptor + 0x4a + i * 4);
            if (unit == 0 || (image.int32(0x4bc534 + unit * 184) & ~researched) != 0) continue;
            int32_t mask = unit_train_restrictions(local_player, unit);
            if (!visible(mask)) continue;
            int32_t restricted = with_busy(mask), frame = building_action_icon_frame(unit);
            command_bar.panel_records[static_cast<size_t>(slot)] = make_rec(6, unit, restricted, frame);
            icon(frame, 552, y, restricted);
            slot += 1; y += 28;
        }
    }
    int32_t slot = 11, y = 121;
    if (active && (image.int32(descriptor + 0x3e) & 0x800) != 0) {
        int32_t mask = with_busy(building_action_restrictions(owner, 0x62));
        command_bar.panel_records[static_cast<size_t>(slot)] = make_rec(4, 148, mask, 45);
        icon(45, 596, y, mask);
        slot += 1; y += 28;
    }
    int32_t equipment = image.int32(descriptor + 0x5e);
    int32_t bit = 0x10000;
    for (int32_t i = 0; i < 3; ++i) {
        if ((equipment & bit) != 0 && (researched & bit) != 0) {
            int32_t mask = building_action_restrictions(owner, 0x5c + i);
            if (!visible(mask)) continue;
            int32_t restricted = with_busy(mask), command = 149 + i;
            int32_t frame = building_action_icon_frame(command);
            command_bar.panel_records[static_cast<size_t>(slot)] = make_rec(6, command, restricted, frame);
            icon(frame, 596, y, restricted);
            slot += 1; y += 28;
        }
        bit <<= 1;
    }
    int32_t command_offset = 4;
    for (int32_t eb : {0x80000, 0x100000}) {
        if ((equipment & eb) != 0 && (researched & eb) != 0) {
            if (faction == 4) command_offset += 3;
            for (int32_t i = 0; i < 3; ++i) {
                int32_t cur_offset = command_offset++;
                if (owner == 0) continue;
                int32_t mask = building_action_restrictions(owner, 3 * faction + i);
                if (!visible(mask)) continue;
                int32_t restricted = with_busy(mask), command = 148 + cur_offset;
                int32_t frame = building_action_icon_frame(command);
                command_bar.panel_records[static_cast<size_t>(slot)] = make_rec(6, command, restricted, frame);
                icon(frame, 596, y, restricted);
                slot += 1; y += 28;
            }
        } else {
            command_offset += 3;
        }
    }
    int32_t target = image.int32(descriptor + 0x46);
    if (active && target != 0 && !is_building_campaign_restricted(type) && !upgrade_site_blocked(entity) &&
        !is_building_campaign_restricted(target) &&
        building_prereq_mask(local_player, target, busy) == 0) {
        int32_t target_desc = 0x4ca5c8 + 110 * target;
        bool affordable = player_i32(local_player, 0x2f2) >= image.int32(target_desc + 0x18) &&
                          player_i32(local_player, 0x31e) >= image.int32(target_desc + 0x20) &&
                          (!alternate_resource_rules || player_i32(local_player, 0x30a) >= image.int32(target_desc + 0x1c));
        draw(false, static_cast<int32_t>(0x8001037eu + static_cast<uint32_t>(faction)), 61, 594, y - 2);
        draw(true, static_cast<int32_t>(0x800102b5u), 55, 596, 289);
        command_bar.panel_records[17].kind = 4;
        command_bar.panel_records[17].frame = 55;
        command_bar.panel_records[17].index = (affordable && !busy) ? 161 : 0;
        if (!affordable || busy) draw(false, static_cast<int32_t>(0x800102b5u), 112, 596, 289);
    }
    return draws;
}

std::optional<SubmenuHit> MovementWorld::building_action_hit(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    int32_t column = (x - 505) / 44;
    int32_t top = (column == 1) ? 190 : 121;
    int32_t row = (y - top) / 28;
    if (!(x >= 505 && x <= 652 && y >= top && y <= 315 && (x - 505) % 44 <= 27)) return std::nullopt;
    return SubmenuHit{(column == 2) ? (11 + row) : (7 * column + row), column, row};
}

void MovementWorld::click_building_action_record(const SubmenuRecord& record, int32_t column, int32_t row) {
    if (record.kind == 0) return;
    command_bar.building_command = record.index;
    int32_t command = command_bar.building_command;
    int32_t head = selection.head;
    if (command == 0) {
        if (entities.int32(head, 0x4a) == local_player) {
            for (int32_t bit = 0; bit < 4; ++bit) {
                if ((static_cast<uint32_t>(record.restrictions) & (0x10000000u << static_cast<uint32_t>(bit))) != 0) {
                    if (on_movement_notice) on_movement_notice(0x800003bau + static_cast<uint32_t>(bit), 160);
                }
            }
            if ((record.restrictions & 0x200000) != 0) {
                if (on_movement_notice) on_movement_notice(0x800003beu, 160);
            }
        }
        return;
    }
    if (command >= 0x68 && command < 0x94) {
        post(head, 0x77, command, 0, !network_orders.has_value());
    } else if (command == 0xa1) {
        selection.refresh_flags |= 4;
        int32_t target = tables.executable.int32(0x4ca60e + 110 * entities.type(head));
        post(head, 0x78, target, 0, !network_orders.has_value());
    } else if (command == 0x3f) {
        post(head, 0xf0, command, 0, !network_orders.has_value());
    } else {
        possession_marker = (possession_marker & ~0xffff) | 5;
    }
    if (command_bar.building_command == 0xa1) return;
    int32_t x = 507 + 44 * column, y = ((column == 1) ? 190 : 121) + 28 * row;
    command_bar.panel_counters = {x, y, x + 24, y + 24};
}

// ===== BuildingActionTarget =====

int32_t MovementWorld::building_action_target_payload(int32_t /*building*/, int32_t& command, int32_t target) const {
    const Executable& image = tables.executable;
    int32_t type = entities.type(target), owner = entities.int32(target, 0x4a);
    uint32_t flags = static_cast<uint32_t>(entities.int32(target, 0x14e));
    int32_t original = command;
    auto aug_bit = [](int32_t val) -> uint32_t {
        return 0x200000u << static_cast<uint32_t>((val + 0x6e) & 31);
    };
    if (original >= 0x98 && original < 0x9b) {
        if (owner == local_player && (flags & aug_bit(original)) == 0) {
            command = 0x21;
            return (type == 0x19 || type == 0x18 || type <= 0xb) ? 1 : 0;
        }
    } else if (entity_faction(target) != player_i32(local_player, 0x2a) || owner != local_player) {
        return 0;
    }
    if (original <= 0x68) {
        command = (original == 0x30) ? 0xe2 : 0x1f;
        return trainable_result_type(command_bar.building_command, target);
    }
    if (original < 0x94) { command = 0x11; return 1; }
    if (original == 0x94) {
        command = 0x20;
        int32_t campaign = image.int32(0x4c617c + 4 * (13 * player_i32(1, 0x2a) + mission_index));
        int32_t role = unit_race(target);
        for (int32_t skill = 0; skill < 12; ++skill) {
            int32_t value = entities.int32(target, 0x102 + 4 * skill);
            if (value <= -1) continue;
            int32_t player_skill = (campaign != 15 && skill == 7) ? ((role == 0 || role == 3) ? 7 : 6) : skill;
            if (player_i32(local_player, static_cast<size_t>(0x332 + 4 * player_skill)) <= value) continue;
            if (image.int32(0x4c6378 + 76 * role + 4 * skill) <= value) continue;
            if (campaign == 15 && static_cast<int32_t>(static_cast<uint32_t>(image.int32(0x4bc54c + 184 * type + 4 * skill)) + 2u) <= value) continue;
            return image.int32(0x4ca606 + 110 * entities.type(selection.head)) &
                   static_cast<int32_t>(static_cast<uint16_t>(image.int16(0x4bc586 + 184 * type)));
        }
        return 0;
    }
    if (original <= 0x97) {
        if (owner != local_player || (flags & (1u << static_cast<uint32_t>((0x97 - original) & 31))) != 0) return 0;
        command = 0x21;
        return image.int16(0x4bc586 + 184 * type) & 2;
    }
    if (original <= 0xa1) {
        if (owner != local_player || entity_faction(target) != player_i32(local_player, 0x2a) ||
            (flags & aug_bit(original)) != 0) return 0;
        command = 0x21;
        return image.int16(0x4bc586 + 184 * type) & 1;
    }
    return 0;
}

void MovementWorld::target_building_action(int32_t building, int32_t target) {
    int32_t message = command_bar.building_command;
    int32_t payload = building_action_target_payload(building, message, target);
    if (payload == 0) return;
    int32_t destination = nearest_building_of_kind(entities.type(building), entities.x(target), entities.y(target),
                                                   entities.int32(target, 0x4a));
    int32_t x = static_cast<int16_t>(entities.x(destination) + 1);
    int32_t y = static_cast<int16_t>(entities.y(destination) + 1);
    int32_t packed = static_cast<int32_t>(static_cast<uint32_t>(y) * 128u + static_cast<uint32_t>(x));
    uint32_t index = static_cast<uint32_t>(message) - 0x1fu;
    if (index > 0xc3u) return;
    const Executable& image = tables.executable;
    int32_t branch = image.int32(0x487c28 + 4 * static_cast<int32_t>(image.byte(0x487c3c + static_cast<int32_t>(index))));
    switch (branch) {
    case 0x487b80:
    case 0x487c00:
        post(target, message, payload, packed, !network_orders.has_value());
        break;
    case 0x487ba5:
        post(target, message, command_bar.building_command, packed, !network_orders.has_value());
        break;
    case 0x487bd0:
        post(target, message, static_cast<int32_t>(static_cast<uint32_t>(command_bar.building_command) - 0x83u),
             packed, !network_orders.has_value());
        break;
    default:
        break;
    }
}

// ===== ProjectsHUD =====

std::vector<TopHUDDraw> MovementWorld::projects_hud_draws() {
    std::vector<TopHUDDraw> draws;
    std::array<int32_t, 4> clip{488, 90, 640, 325};
    int32_t bank = static_cast<int32_t>(static_cast<uint32_t>(player_i32(local_player, 0x2a)) - 0x7ffefc82u);
    auto sprite = [&](int32_t frame, int32_t y = 0) {
        draws.push_back(TopHUDDraw{0, {bank, frame, 0, y, 0}, clip, ""});
    };
    auto label = [&](int32_t resource, int32_t y) {
        draws.push_back(TopHUDDraw{3, {509, 100 + y, 115, resource, static_cast<int32_t>(0x8001036cu)}, clip, ""});
    };
    sprite(1);
    int32_t page = command_bar.projects_page;
    if (selection.count > 6 && (static_cast<int32_t>(static_cast<uint32_t>(page) * 5u - static_cast<uint32_t>(selection.count))) != -1) {
        sprite(33);
    }
    int32_t clamped_page = std::clamp<int32_t>(page, 0, 2);
    constexpr std::array<int32_t, 3> kLow{0, 5, 10};
    constexpr std::array<int32_t, 3> kHigh{5, 10, 16};
    int32_t lower = kLow[static_cast<size_t>(clamped_page)];
    int32_t upper = kHigh[static_cast<size_t>(clamped_page)];
    int32_t ordinal = 0, y = 0;
    const auto& raw = entities.raw_bytes();
    for (const auto& entry : status_entries) {
        if (entry.timer == 0) continue;
        int32_t e = entry.entity % 2048;
        if (entities.int32(e, 0x4a) != local_player) continue;
        if (!((entry.kind >= 9 && entry.kind <= 12) || entry.kind >= 28)) continue;
        int32_t target = entities.int32(e, 0xb6);
        if (target != 0 && entities.int32(target, 0xca) > 0) continue;
        ordinal += 1;
        if (ordinal < lower || ordinal > upper) continue;
        sprite(37, y); sprite(36, y);
        if (entry.kind == 9) {
            label(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(e, 0x1e4)) - 0x7ffff8f5u), y);
        } else if (entry.kind == 10) {
            std::string name;
            for (size_t off = static_cast<size_t>(e) * EntityTable::kStride + 0x152u; off < raw.size() && raw[off] != 0; ++off) {
                name.push_back(static_cast<char>(raw[off]));
            }
            if (name.empty()) {
                label(static_cast<int32_t>(static_cast<uint32_t>(entities.type(e)) - 0x7fffff09u), y);
            } else {
                draws.push_back(TopHUDDraw{2, {509, 100 + y, 115, static_cast<int32_t>(0x8001036cu)}, clip, name});
            }
        } else if (entry.kind == 11) {
            label(static_cast<int32_t>(0x80000788u), y);
        } else if (entry.kind == 12) {
            int32_t tcat = entities.category(target);
            if (tcat == 3) {
                label(static_cast<int32_t>(static_cast<uint32_t>(entities.type(target)) - 0x7ffffd9bu), y);
            } else if (tcat == 1 || tcat == 2) {
                label(static_cast<int32_t>(static_cast<uint32_t>(entities.type(target)) - 0x7fffff09u), y);
            } else {
                int32_t mode = entities.mode(e);
                if (mode >= 0x50 && mode <= 0x62) {
                    label(static_cast<int32_t>(static_cast<uint32_t>(mode) - 0x7ffff8fbu), y);
                } else if (mode >= 0xe6 && mode <= 0xf0) {
                    label(static_cast<int32_t>(static_cast<uint32_t>(mode) - 0x7ffff97eu), y);
                }
            }
        } else if (entry.kind >= 28 && entry.kind <= 31) {
            label(static_cast<int32_t>(0x80000789u + static_cast<uint32_t>(entry.kind - 28)), y);
        }
        int32_t copy = entry.copy;
        int32_t w = std::max<int32_t>(1, original_hud_bar_width(static_cast<int32_t>(static_cast<uint32_t>(copy) - static_cast<uint32_t>(entry.timer)), copy));
        draws.push_back(TopHUDDraw{1, {539, 122 + y, w, 4, 10}, clip, ""});
        y += 36;
    }
    if (ordinal > 6) sprite(33);
    selection.refresh_flags &= ~4;
    return draws;
}

// ===== HUDNavigation =====

std::pair<bool, std::optional<int32_t>> MovementWorld::click_top_right_hud(int32_t x_in, int32_t y_in, bool right) {
    if (command_bar.inspected_entity != 0) {
        reset_command_panel();
        command_bar.inspected_entity = 0;
        command_bar.previous_panel = (selection.portrait == 0x801) ? 5 : 4;
        selection.refresh_flags |= 4;
        return {true, std::nullopt};
    }
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    if (x >= 537 && x <= 590 && y >= 25 && y <= 78) {
        if (!right) return {true, next_hud_combat_unit()};
        int32_t l = leader_hud_carrier(player_i32(local_player, 0x37e));
        return {true, (l == 0) ? std::nullopt : std::optional<int32_t>(l)};
    }
    bool ability = click_leader_ability(x, y);
    if (x >= 496 && x <= 532 && y >= 28 && y <= 51) {
        open_projects_hud();
        return {true, std::nullopt};
    }
    return {ability, std::nullopt};
}

std::optional<std::vector<TopHUDDraw>> MovementWorld::inspection_hud_draws(
    bool skills_page, uint8_t phase, const std::function<std::string(int32_t)>& resource_text) {
    int32_t e = command_bar.inspected_entity;
    if (command_bar.previous_panel == 3 || e == 0) return std::nullopt;
    std::array<int32_t, 4> clip{488, 90, 640, 325};
    int32_t bank = static_cast<int32_t>(static_cast<uint32_t>(player_i32(local_player, 0x2a)) - 0x7ffefc82u);
    std::vector<TopHUDDraw> draws;
    draws.push_back(TopHUDDraw{0, {bank, 1, 0, 0, 0}, clip, ""});
    if (command_bar.previous_panel == 7) {
        draws.push_back(TopHUDDraw{0, {bank, 40, 0, 0, 0}, clip, ""});
    }
    auto sub = (entities.category(e) == 3)
        ? building_card_hud_draws(e, resource_text)
        : unit_hud_draws(e, skills_page, phase, 0);
    draws.insert(draws.end(), sub.begin(), sub.end());
    selection.refresh_flags &= ~4;
    return draws;
}

std::optional<int32_t> MovementWorld::press_projects_hud(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    if (command_bar.previous_panel != 9 || x < 488 || y > 628 || y < 87 || y > 327) return std::nullopt;
    selection.refresh_flags |= 4;
    int32_t hit = project_hud_hit(x, y);
    if (hit == 0) return std::nullopt;
    int32_t request = static_cast<int32_t>(static_cast<uint32_t>(hit) + static_cast<uint32_t>(command_bar.projects_page) * 6u - 1u);
    int32_t e = project_hud_lookup(request);
    command_bar.inspected_entity = e;
    return e;
}

Cell MovementWorld::original_hud_camera_cell(int32_t x_in, int32_t y_in, int32_t w, int32_t h) {
    int32_t x = std::max<int32_t>(static_cast<int32_t>(static_cast<int16_t>(x_in)) - 12, 0);
    int32_t y = std::max<int32_t>(static_cast<int32_t>(static_cast<int16_t>(y_in)) - 10, 0);
    return Cell{
        std::min<int32_t>(x, static_cast<int32_t>(static_cast<uint32_t>(w) - 20u)),
        std::min<int32_t>(y, static_cast<int32_t>(static_cast<uint32_t>(h) - 18u)),
    };
}

int32_t MovementWorld::leader_hud_carrier(int32_t e) const {
    if ((entities.flags(e) & 0x20) == 0) return e;
    int32_t vehicle = player_i32(local_player, 0x38a);
    while (vehicle != 0) {
        for (int32_t slot = 0; slot < 4; ++slot) {
            if (entities.int32(vehicle, 0xba + 4 * slot) == e) return vehicle;
        }
        vehicle = entities.int32(vehicle, 0x76);
    }
    return 0;
}

std::optional<int32_t> MovementWorld::next_hud_combat_unit() {
    int32_t start = static_cast<int32_t>(command_bar.portrait_cycle_cursor);
    for (int32_t step = 0; step < 2048; ++step) {
        int32_t e = (start + step) % 2048;
        if (e < 0) e += 2048;
        int32_t m = entities.mode(e);
        if (entities.category(e) == 1 && m >= 1 && m <= 5 &&
            entities.int32(e, 0x4a) == local_player && (entities.flags(e) & 2) == 0) {
            command_bar.portrait_cycle_cursor = static_cast<int16_t>(e + 1);
            return e;
        }
    }
    return std::nullopt;
}

int32_t MovementWorld::project_hud_hit(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    int32_t remainder = (y - 98) % 36;
    return (remainder <= 21 && x >= 506 && x <= 621) ? (remainder + 1) : 0;
}

int32_t MovementWorld::project_hud_lookup(int32_t requested) const {
    int32_t ordinal = 0;
    for (const auto& entry : status_entries) {
        if (entry.timer == 0) continue;
        if (entities.int32(entry.entity, 0x4a) != local_player) continue;
        if (!((entry.kind >= 9 && entry.kind <= 12) || entry.kind >= 28)) continue;
        ordinal = static_cast<int32_t>(static_cast<uint32_t>(ordinal) + 1u);
        if (ordinal == requested) return ordinal;
    }
    return 0;
}

void MovementWorld::open_projects_hud() {
    reset_command_panel();
    command_bar.previous_panel = 9;
    command_bar.projects_page = 0;
    selection.refresh_flags |= 4;
}

void MovementWorld::next_projects_hud_page() {
    command_bar.projects_page = static_cast<int32_t>(static_cast<uint32_t>(command_bar.projects_page) + 1u) % 3;
    selection.refresh_flags |= 4;
}

bool MovementWorld::release_hud_inspection() {
    command_bar.line_preview_ready = 0;
    if (command_bar.inspected_entity == 0) return false;
    command_bar.inspected_entity = 0;
    reset_command_panel();
    command_bar.previous_panel = (selection.portrait == 0x801) ? 5 : 4;
    selection.refresh_flags |= 4;
    if ((possession_marker & 0xffff) != 0x1b) {
        int32_t e = command_bar.spell_entity & 0xffff;
        int32_t count = cargo_slot_count(e);
        if (count > 0) {
            for (int32_t slot = 0; slot < count; ++slot) {
                set_flag(entities.int32(e, 0xba + 4 * slot), 0x56, 0x20000000, false);
            }
        }
        possession_marker &= ~0xffff;
    }
    return true;
}

// ===== HUDText =====

std::vector<std::array<int32_t, 3>> original_hud_text_glyphs(
    const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t width) {
    auto bank = D3GRBank::parse(font);
    if (!bank.has_value() || font.size() < 5) return {};
    int32_t spacing = static_cast<int32_t>(font[4] >> 4);
    std::vector<uint8_t> codes;
    for (char ch : text) {
        uint8_t b = static_cast<uint8_t>(ch);
        if (b == 0) break;
        codes.push_back(b);
    }
    auto advance = [&](uint8_t code) -> int32_t {
        auto f = bank->frame(code);
        if (!f.has_value()) return 0;
        return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(f->x)) - static_cast<uint32_t>(spacing) + static_cast<uint32_t>(f->width));
    };
    int32_t length = 0;
    for (uint8_t c : codes) length = static_cast<int32_t>(static_cast<uint32_t>(length) + static_cast<uint32_t>(advance(c)));
    int32_t origin = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>((static_cast<int32_t>(static_cast<uint32_t>(width) - static_cast<uint32_t>(length))) >> 1));
    int16_t pen = static_cast<int16_t>(origin);
    int32_t top = static_cast<int16_t>(y);
    std::vector<std::array<int32_t, 3>> out;
    out.reserve(codes.size());
    for (uint8_t code : codes) {
        out.push_back({static_cast<int32_t>(code), static_cast<int32_t>(pen), top});
        pen = static_cast<int16_t>(static_cast<uint16_t>(pen) + static_cast<uint16_t>(advance(code)));
    }
    return out;
}

std::vector<std::array<int32_t, 3>> original_text_glyphs(
    const std::vector<uint8_t>& codes, const std::vector<uint8_t>& font, int32_t x, int32_t y) {
    auto bank = D3GRBank::parse(font);
    if (!bank.has_value() || font.size() < 5) return {};
    int32_t spacing = static_cast<int32_t>(font[4] >> 4);
    int16_t pen = static_cast<int16_t>(x);
    int32_t top = static_cast<int16_t>(y);
    std::vector<std::array<int32_t, 3>> out;
    for (uint8_t code : codes) {
        if (code == 0) break;
        out.push_back({static_cast<int32_t>(code), static_cast<int32_t>(pen), top});
        auto f = bank->frame(code);
        if (f.has_value()) {
            int32_t adv = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(f->x)) - static_cast<uint32_t>(spacing) + static_cast<uint32_t>(f->width));
            pen = static_cast<int16_t>(static_cast<uint16_t>(pen) + static_cast<uint16_t>(adv));
        }
    }
    return out;
}

// ===== HUDTick =====

bool HUDTickState::advance(int32_t random700, int32_t random7, int32_t mode, uint16_t gate, uint32_t& refresh) {
    if (portrait_countdown <= 0 && mode == 5 && gate == 0) {
        if (random700 < 5) {
            portrait_countdown = random7;
            if (random7 != 0) refresh |= 1u;
        }
    } else {
        portrait_countdown = static_cast<int32_t>(static_cast<uint32_t>(portrait_countdown) - 1u);
        refresh |= 1u;
    }
    if (kill_countdown != 0) { kill_countdown = static_cast<uint8_t>(kill_countdown - 1u); refresh |= 1u; }
    if (attack_countdown != 0) { attack_countdown = static_cast<uint8_t>(attack_countdown - 1u); refresh |= 1u; }
    if ((refresh & 1u) != 0) top_refresh = static_cast<uint8_t>(top_refresh + 2u);
    if ((refresh & 4u) != 0) selection_refresh = static_cast<uint8_t>(selection_refresh + 2u);
    if ((refresh & 2u) != 0) secondary_refresh = static_cast<uint8_t>(secondary_refresh + 2u);
    if (top_refresh == 0) return false;
    top_refresh = static_cast<uint8_t>(top_refresh - 1u);
    return true;
}

int32_t HUDTickState::border_color(uint8_t phase) {
    int32_t base = (phase < 7) ? static_cast<int32_t>(phase) : (14 - static_cast<int32_t>(phase));
    return (base & ~255) | static_cast<int32_t>(static_cast<uint8_t>(static_cast<uint8_t>(base) + 8u));
}

// ===== ListOverlay =====

std::vector<uint8_t> list_overlay_format(const std::vector<uint8_t>& format, const std::vector<uint8_t>& arg) {
    std::vector<uint8_t> f;
    for (uint8_t b : format) { if (b == 0) break; f.push_back(b); }
    std::vector<uint8_t> out;
    bool used = false;
    size_t i = 0;
    while (i < f.size()) {
        if (f[i] == 0x25 && i + 1 < f.size()) {
            if (f[i + 1] == 0x73 && !used) {
                for (uint8_t b : arg) { if (b == 0) break; out.push_back(b); }
                used = true;
                i += 2;
                continue;
            }
            if (f[i + 1] == 0x25) { out.push_back(0x25); i += 2; continue; }
        }
        out.push_back(f[i]);
        i += 1;
    }
    return out;
}

int32_t MovementWorld::build_projects_list(int32_t p, const std::function<std::vector<uint8_t>(uint32_t)>& resource) {
    list_overlay_records.clear();
    int32_t flag = 0;
    const auto& raw = entities.raw_bytes();
    for (const auto& row : status_entries) {
        if (row.timer == 0) continue;
        int32_t e = row.entity;
        if (e > 0x800) e -= 0x800;
        if (entities.int32(e, 0x4a) != p) continue;
        int32_t kind = row.kind;
        if (kind < 10 || kind > 12 || list_overlay_records.size() >= 0x1d) continue;
        if (kind == 12) {
            int32_t b = occupant(3, entities.int16(e, 0x4e), entities.int16(e, 0x50));
            if (entities.int32(b, 0xca) != 0) continue;
        }
        int32_t total = row.copy, timer = row.timer;
        if (total == 0) continue;
        int32_t pct = static_cast<int32_t>(47u * static_cast<uint32_t>(total - timer) + static_cast<uint32_t>(total >> 1)) / total;
        flag = 1;
        if (pct == 0) pct = 1;
        bool named = (entities.int8(e, 0x152) & 0xff) != 0;
        std::vector<uint8_t> name;
        if (named) {
            for (size_t i = static_cast<size_t>(e) * EntityTable::kStride + 0x152u; i < raw.size() && raw[i] != 0; ++i) {
                name.push_back(raw[i]);
            }
        } else {
            uint32_t res_id = (static_cast<uint32_t>(entities.int32(e, 0)) + 0xf7u) | 0x80000000u;
            name = resource ? resource(res_id) : std::vector<uint8_t>{};
        }
        int32_t mode = entities.int32(e, 0x13a);
        uint32_t id = (kind == 12)
            ? (static_cast<uint32_t>(mode) + 6u * static_cast<uint32_t>(spell_school(e)) + 0x80000006u)
            : (static_cast<uint32_t>(mode) + 0x80000281u);
        auto fmt = resource ? resource(id) : std::vector<uint8_t>{};
        list_overlay_records.push_back(ListOverlayRecord{list_overlay_format(fmt, name), pct});
    }
    return flag;
}

std::vector<ListOverlayDraw> MovementWorld::list_overlay_rows(
    int32_t threshold, int32_t bias, int16_t mouse_y,
    const std::function<int32_t(const std::vector<uint8_t>&)>& text_width) const {
    int32_t n = static_cast<int32_t>(list_overlay_records.size());
    if (n == 0) {
        return {ListOverlayDraw::cursor(0x1f7, 0x8b), ListOverlayDraw::resource_text(0x80000293u)};
    }
    int32_t max_w = 0;
    for (const auto& r : list_overlay_records) {
        max_w = std::max<int32_t>(max_w, text_width ? text_width(r.text) : 0);
    }
    int32_t k = (max_w > threshold) ? (static_cast<int32_t>(static_cast<uint32_t>(max_w) - static_cast<uint32_t>(bias)) / 32) : 0;
    int32_t start = 0;
    if (n - 5 > 0) start = static_cast<int32_t>(mouse_y) / (0x1df / (n - 5));
    if (start >= n) start = n - 1;
    if (start < 0) start = 0;
    std::vector<ListOverlayDraw> draws;
    int32_t j = 0, y = 0x8b;
    while (y < 0xef) {
        if (j + start < n) {
            const auto& r = list_overlay_records[static_cast<size_t>(j + start)];
            int32_t cx = (k > 0) ? static_cast<int32_t>(0x1b8u - static_cast<uint32_t>(k << 5)) : 0x1f4;
            draws.push_back(ListOverlayDraw::cursor(cx, y));
            draws.push_back(ListOverlayDraw::text(r.text));
            if (bias == 0x45) draws.push_back(ListOverlayDraw::fill(0x23e, y, r.percent, 9, 0xf));
        }
        j += 1; y += 0x14;
    }
    return draws;
}

std::vector<ListOverlayDraw> MovementWorld::list_overlay(
    int32_t arg, int16_t mouse_y,
    const std::function<int32_t(const std::vector<uint8_t>&)>& text_width,
    const std::function<std::vector<uint8_t>(uint32_t)>& resource) {
    int32_t mode = (arg == -1) ? list_overlay_mode : arg;
    list_overlay_mode = mode;
    if (mode == 0) {
        list_overlay_records.clear();
        return list_overlay_rows(0x80, 0x368, mouse_y, text_width);
    }
    (void)build_projects_list(local_player, resource);
    return list_overlay_rows(0x45, 0x45, mouse_y, text_width);
}

// ===== Notices =====

void NoticeQueue::shift(uint16_t last_timer) {
    std::memmove(&bytes[kTimerBase], &bytes[kTimerBase + 2], 6);
    std::memmove(&bytes[0], &bytes[kSlotSize], 270);
    set_timer(3, last_timer);
}

void NoticeQueue::push(const std::vector<uint8_t>& text, int32_t duration) {
    size_t slot = 0;
    while (slot < 4 && bytes[slot * kSlotSize] != 0) slot += 1;
    if (slot == 4) { shift(static_cast<uint16_t>(duration)); slot = 3; }
    else { set_timer(slot, static_cast<uint16_t>(duration)); }
    std::vector<uint8_t> source;
    for (uint8_t b : text) { if (b == 0) break; source.push_back(b); }
    source.push_back(0);
    size_t start = slot * kSlotSize;
    size_t count = std::min(source.size(), kSize - start);
    if (count > 0) std::memcpy(&bytes[start], source.data(), count);
}

std::vector<std::pair<int32_t, std::vector<uint8_t>>> NoticeQueue::tick() {
    std::vector<std::pair<int32_t, std::vector<uint8_t>>> draws;
    int32_t y = 40;
    int32_t slot = 0;
    while (slot < 4) {
        uint16_t t = timer(static_cast<size_t>(slot));
        if (t != 0) {
            size_t start = static_cast<size_t>(slot) * kSlotSize;
            std::vector<uint8_t> str;
            for (size_t i = start; i < kSize && bytes[i] != 0; ++i) str.push_back(bytes[i]);
            draws.emplace_back(y, std::move(str));
            y += 20;
            uint16_t nt = static_cast<uint16_t>(t - 1u);
            set_timer(static_cast<size_t>(slot), nt);
            if (nt == 0) {
                shift(0);
                bytes[3 * kSlotSize] = 0;
                slot -= 1;
            }
        }
        slot += 1;
    }
    return draws;
}

} // namespace ww2
