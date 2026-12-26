#include "world.hpp"

#include <algorithm>
#include <array>

namespace ww2 {

// ===== Stance =====

int32_t MovementWorld::stance_index(int32_t entity) const {
    int32_t flags = entities.int32(entity, 0x14e);
    return ((flags & 8) == 0 ? 0 : 2) + ((flags & 0x10) == 0 ? 0 : 1);
}

bool MovementWorld::click_stance(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    int32_t head = selection.head, owner = entities.int32(head, 0x4a);
    if (owner != local_player || y < 223 || y > 250) return false;
    constexpr std::array<int32_t, 4> kMsgs{0xd8, 0xd9, 0xdb, 0xda};
    for (int32_t i = 0; i < 4; ++i) {
        if (x >= 505 + i * 30 && x <= 532 + i * 30) {
            post(head, kMsgs[static_cast<size_t>(i)], owner, 0, !network_orders.has_value());
            return true;
        }
    }
    return false;
}

// ===== RightButton =====

void MovementWorld::set_possession_word(int32_t v) {
    possession_marker = (possession_marker & ~0xffff) | (v & 0xffff);
}

int32_t MovementWorld::right_press(int32_t cursor_x, int32_t cursor_y, KeyboardState& keys) {
    if (keys.input_block_a != 0 || keys.dialog != 0) return 1;
    int32_t x = static_cast<int16_t>(cursor_x), y = static_cast<int16_t>(cursor_y);
    int32_t p = selection.portrait;
    if (x >= 0x219 && x <= 0x24e && y >= 0x19 && y <= 0x4e && p <= 0x800 &&
        entities.int32(p, 0x4a) == local_player && (entities.int32(p, 4) == 1 || entities.int32(p, 4) == 2)) {
        keys.portrait_right_press = 1;
        selection.refresh_flags |= 4;
        return 1;
    }
    keys.right_held = 1;
    return 1;
}

std::vector<KeyEffect> MovementWorld::reopen_ring(int32_t e, bool multi, bool clear_both) {
    std::vector<KeyEffect> effects;
    if (clear_both) {
        if (command_bar.targeting_placement == 1 || command_bar.targeting_line == 1) {
            command_bar.targeting_line = 0;
            command_bar.targeting_placement = 0;
            effects.push_back(KeyEffect::cursor_show());
        }
    } else if (command_bar.targeting_placement == 1) {
        command_bar.targeting_placement = 0;
        effects.push_back(KeyEffect::cursor_show());
    }
    bool had4 = (entities.flags(e) & 4) != 0;
    select_add(e, !multi, true, local_player);
    int32_t mode = entities.int32(e, 0x13a);
    if (!had4 && mode != 6 && mode != 7 &&
        (selection.portrait == 0x801 || command_bar.previous_panel <= 2) && open_command_ring()) {
        set_possession_word(2);
        set_flag(e, 0x14e, 0x80, false);
        set_flag(e, 0x56, 4, true);
    }
    set_flag(e, 0x56, 4, true);
    return effects;
}

std::pair<int32_t, std::vector<KeyEffect>> MovementWorld::right_release(
    int32_t raw_x, int32_t raw_y, int32_t hovered, const KeyModifiers& mods, KeyboardState& keys) {
    if (keys.input_block_a != 0 || keys.dialog != 0) return {1, {}};
    command_bar.submenu = 0;
    command_bar.patrol = 0;
    if (command_bar.waypoint_count != 0) command_bar.waypoint_count = 0;
    int32_t di = selection.head & 0xffff;
    if (keys.dword_4c6118 != 0) keys.dword_4c6118 = 0;
    reset_hud_display();
    int32_t owner = entities.int32(di, 0x4a);
    if (owner != local_player && owner != 9 && owner != 0xb) deselect(di);
    if (mods.shift) {
        di = selection.head & 0xffff;
        while (di != 0) {
            int32_t next = entities.int32(di, 0x86);
            deselect(di);
            di = next & 0xffff;
        }
        command_bar.spell_entity = 0;
    }
    int16_t cur = static_cast<int16_t>(possession_marker);
    if (cur == 5) {
        set_possession_word(0);
        command_bar.panel_counters.fill(0);
        selection.refresh_flags |= 4;
        return {1, {}};
    }
    auto post_drop_clear = [&]() {
        int32_t e = selection.head;
        while (e != 0) {
            int32_t next = entities.int32(e, 0x86);
            if (entities.int32(e, 4) == 1) post(e, 0x42, local_player, 0, !network_orders.has_value());
            e = next;
        }
    };
    bool to_hover = false;
    if (cur > 4) {
        if ((cur == 0xd || cur == 0xe) && selection.head != 0) post_drop_clear();
        di = selection.head & 0xffff;
        set_possession_word(0);
        bool multi = entities.int32(di, 0x86) > 0;
        reset_command_panel();
        int32_t spell = command_bar.spell_entity & 0xffff;
        while (di != 0) {
            if (di == spell) return {1, reopen_ring(di, multi, true)};
            di = entities.int32(di, 0x86) & 0xffff;
        }
        to_hover = true;
    } else if (cur > 2) {
        di = selection.head & 0xffff;
        set_possession_word(0);
        bool multi = entities.int32(di, 0x86) > 0;
        while (di != 0) {
            if (di == (command_bar.spell_entity & 0xffff)) return {1, reopen_ring(di, multi, false)};
            di = entities.int32(di, 0x86) & 0xffff;
        }
        reset_command_panel();
        to_hover = true;
    }
    if (!to_hover) {
        while (di != 0) {
            int32_t next = entities.int32(di, 0x86);
            if ((entities.flags(di) & 4) != 0) {
                clear_selection_mark();
                set_flag(di, 0x56, 4, false);
                set_possession_word(0);
                return {1, {}};
            }
            di = next & 0xffff;
        }
    }
    int32_t h = hovered & 0xffff;
    if (h != 0 && (entities.flags(h) & 1) != 0) {
        deselect(h);
        return {1, {}};
    }
    di = selection.head & 0xffff;
    while (di != 0) {
        int32_t next = entities.int32(di, 0x86);
        deselect(di);
        command_bar.spell_entity = 0;
        di = next & 0xffff;
    }
    set_possession_word(0);
    if (command_bar.targeting_placement == 1 || command_bar.targeting_line == 1) {
        command_bar.targeting_line = 0;
        command_bar.targeting_placement = 0;
        return {1, {KeyEffect::cursor_show()}};
    }
    if (keys.hud_visible && static_cast<int16_t>(raw_x) > 0x1e8) {
        auto [handled, cam_e] = click_top_right_hud(raw_x, raw_y, true);
        (void)handled;
        if (cam_e.has_value()) {
            camera_cell = original_hud_camera_cell(entities.x(*cam_e), entities.y(*cam_e), width, height);
            return {1, {KeyEffect::redraw(1)}};
        }
        return {1, {}};
    }
    reset_command_panel();
    return {1, {}};
}

// ===== WorldClick =====

void MovementWorld::set_status_message(int32_t id, int32_t value) {
    command_bar.display_offset = id;
    command_bar.display_count = value;
    command_bar.display_entries[0] = 0;
    selection.refresh_flags |= 1;
}

bool MovementWorld::select_cell_chain(int32_t start, Cell cell, bool shift) {
    bool r = false;
    int32_t id = start & 0xffff;
    while (id != 0) {
        int32_t nx = entities.next_occupant(id, cell.x, cell.y) & 0xffff;
        if (entities.category(nx) >= 3) nx = entities.next_occupant(nx, cell.x, cell.y) & 0xffff;
        int32_t c = entities.category(id);
        if (c > 3) {
            if ((entities.flags(id) & 1) != 0) unlink_selected(id);
            set_flag(id, 0x56, 1, false);
            r = false;
        } else if (!(c == 1 && (entities.mode(id) == 6 || entities.mode(id) == 7))) {
            int32_t head_owner = entities.int32(selection.head, 0x4a);
            if (entities.int32(id, 0x4a) != local_player) {
                if (head_owner != local_player) {
                    deselect(selection.portrait);
                    select_add(id, true, false, local_player);
                    r = true;
                }
            } else {
                if (head_owner != local_player) deselect(selection.portrait);
                select_add(id, shift, false, local_player);
                r = true;
            }
        }
        id = nx;
    }
    return r;
}

void MovementWorld::click_selected(int32_t bp, bool vehicle) {
    command_bar.spell_entity = bp & 0xffff;
    if (vehicle) set_status_message(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(bp, 0)) + 0x800001d0u), 0xa0);
    bool had_focus = (entities.flags(bp) & 4) != 0;
    select_add(bp, false, true, local_player);
    if (had_focus) return;
    int32_t m = entities.mode(bp);
    if (m != 6 && m != 7 && (selection.portrait == 0x801 || command_bar.previous_panel <= 2) && open_command_ring()) {
        possession_marker = (possession_marker & ~0xffff) | 2;
        set_flag(bp, 0x14e, 0x80, false);
        set_flag(bp, 0x56, 4, true);
    }
}

std::optional<bool> MovementWorld::entity_click(int32_t hit, Cell cell, int32_t screen_x, int32_t screen_y, bool shift) {
    int32_t bp = hit & 0xffff;
    int32_t local = local_player;
    if (visibility_mode(bp) == 4 && entities.int32(bp, 0x4a) != local) return false;
    int32_t owner = entities.int32(bp, 0x4a);
    bool ebx = false;
    switch (entities.category(bp)) {
    case 1: {
        int32_t m = entities.mode(bp);
        if (m == 6 || m == 7) break;
        int32_t g = entities.int32(bp, 0x14e);
        if ((g & 0x200) != 0 && owner != local) break;
        if ((g & 0x40000) != 0) break;
        if ((entities.int32(bp, 0x48) & 0x200) != 0) break;
        if ((entities.flags(bp) & 1) != 0) { click_selected(bp, false); return std::nullopt; }
        set_status_message(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(bp, 0)) + 0x800001d0u), 0xa0);
        ebx = select_cell_chain(bp, cell, shift);
        break;
    }
    case 2: {
        int32_t f = entities.flags(bp);
        if ((f & 1) != 0) { click_selected(bp, true); return std::nullopt; }
        int32_t p = selection.portrait;
        bool has_free = (entities.int32(bp, 0xba) == 0 || entities.int32(bp, 0xbe) == 0 ||
                         entities.int32(bp, 0xc2) == 0 || entities.int32(bp, 0xc6) == 0);
        if (p != 0 && has_free) {
            if (entities.category(selection.head) != 2 && (f & 0x200000) == 0) break;
        }
        set_status_message(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(bp, 0)) + 0x800001d0u), 0xa0);
        ebx = select_cell_chain(bp, cell, shift);
        break;
    }
    case 3: {
        int32_t p = selection.portrait;
        if (p == 0) {
            select_add(bp, true, false, local);
            if (entities.int32(selection.portrait, 0x4a) == local) {
                set_status_message(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(bp, 0)) + 0x80000238u), 0x1e0);
            }
            ebx = true;
        } else if (p < 0x800 && entities.category(p) == 3 && entities.int32(p, 0x4a) == local) {
            select_add(bp, true, false, local);
            ebx = true;
            set_status_message(static_cast<int32_t>(static_cast<uint32_t>(entities.int32(bp, 0)) + 0x80000238u), 0x1e0);
        }
        break;
    }
    case 5: {
        if (selection.head == 0) {
            int32_t cy = (screen_y - 0x19) / 24 + camera_cell.y;
            int32_t cx = (screen_x - 8) / 24 + camera_cell.x;
            if (occupant(0xb, cx, cy) == 0 && owner == local) post(bp, 0xdd, 0, 0);
        }
        break;
    }
    case 6:
        if (entities.int32(bp, 0) == 0x11 && selection.portrait == 0 && owner == local) {
            int32_t packed = static_cast<int32_t>(
                static_cast<uint32_t>(entities.int16(bp, 0x50)) * 128u +
                static_cast<uint32_t>(entities.int16(bp, 0x4e)));
            post(bp, 0xdc, 0, packed);
        }
        break;
    default:
        break;
    }
    if (ebx && selection.portrait < 0x800 && owner == 0xa && entities.category(bp) != 1) {
        set_status_message(static_cast<int32_t>(0x800003c6u), 0xa0);
    }
    return ebx;
}

WorldClickResult MovementWorld::world_left_click(
    Cell cell, int32_t screen_x, int32_t screen_y, int32_t hit, const KeyModifiers& mods, bool stance_cycle) {
    int32_t sx = static_cast<int16_t>(screen_x), sy = static_cast<int16_t>(screen_y);
    if (stance_cycle) {
        int32_t h = hit & 0xffff;
        if (h != 0 && entities.category(h) <= 2 && entities.int32(h, 0x4a) == local_player) {
            entities.set_int16(h, 0x1ec, static_cast<int16_t>((entities.int16(h, 0x1ec) + 1) & 3));
        }
        return WorldClickResult::Handled;
    }
    int32_t bp = hit & 0xffff;
    if (command_bar.waypoint_count != 0 || mods.alt || command_bar.patrol != 0) bp = 0;
    if (bp != 0) {
        auto ebx = entity_click(bp, cell, sx, sy, mods.shift);
        if (!ebx.has_value() || *ebx) return WorldClickResult::Handled;
    }
    if (selection.portrait <= 0x800) {
        int32_t h = selection.head;
        if (!((entities.category(h) == 1 || entities.category(h) == 2) && entities.int32(h, 0x4a) == local_player)) {
            return WorldClickResult::Handled;
        }
    }
    if (mods.alt || command_bar.waypoint_count != 0 || command_bar.patrol != 0) {
        if (!append_command_waypoint(cell)) return WorldClickResult::Handled;
    }
    if (command_bar.waypoint_count != 0) {
        submit_command_waypoints();
        command_bar.waypoint_count = 0;
        return WorldClickResult::Handled;
    }
    for (int32_t e : selected_entities()) {
        if (entities.category(e) == 1 && entities.int32(e, 0x17e) != 0) post(e, 0xaa, 0, 0);
    }
    ground_click_core(cell.x, cell.y, hit & 0xffff);
    return WorldClickResult::GroundDispatched;
}

// ===== KeyInput =====

uint8_t MovementWorld::virtual_key_character(int32_t vk) {
    if ((vk >= 0x41 && vk <= 0x5a) || (vk >= 0x30 && vk <= 0x39)) return static_cast<uint8_t>(vk);
    switch (vk) {
    case 0x08: case 0x09: case 0x0d: case 0x1b: case 0x20: return static_cast<uint8_t>(vk);
    case 0xba: return 0x3b;
    case 0xbb: return 0x3d;
    case 0xbc: return 0x2c;
    case 0xbd: return 0x2d;
    case 0xbe: return 0x2e;
    case 0xbf: return 0x2f;
    case 0xc0: return 0x60;
    case 0xdb: return 0x5b;
    case 0xdc: return 0x5c;
    case 0xdd: return 0x5d;
    case 0xde: return 0x27;
    default: return 0;
    }
}

uint8_t MovementWorld::key_character(int32_t vk, bool shift) {
    uint8_t c = virtual_key_character(vk);
    if (c >= 0x41 && c <= 0x5a) c = static_cast<uint8_t>(c + 0x20);
    if (!shift) return c;
    if (c >= 0x61 && c <= 0x7a) c = static_cast<uint8_t>(c - 0x20);
    switch (c) {
    case 0x2f: return 0x3f;
    case 0x2c: return 0x3c;
    case 0x2e: return 0x3e;
    case 0x27: return 0x22;
    case 0x3b: return 0x3a;
    case 0x2d: return 0x5f;
    case 0x3d: return 0x2b;
    case 0x5b: return 0x7b;
    case 0x5d: return 0x7d;
    case 0x60: return 0x7e;
    case 0x5c: return 0x7c;
    default:
        if (c >= 0x30 && c <= 0x39) {
            constexpr char kShiftedDigits[] = ")!@#$%^&*(";
            return static_cast<uint8_t>(kShiftedDigits[c - 0x30]);
        }
        return c;
    }
}

bool MovementWorld::head_is_commandable() const {
    int32_t head = selection.head;
    if (head == 0) return false;
    int32_t owner = entities.int32(head, 0x4a);
    return owner == local_player || owner == 0xb;
}

void MovementWorld::reset_hud_display() {
    command_bar.display_count = 0;
    command_bar.display_offset = 0;
    command_bar.display_dirty = 1;
    command_bar.display_entries.fill(0);
    selection.refresh_flags |= 1;
}

void MovementWorld::command_bar_reset_display() {
    reset_hud_display();
}

void MovementWorld::select_message(int32_t e, bool clear_first, bool keep_others, int32_t side) {
    select_add(e, clear_first, keep_others, side);
}

bool MovementWorld::open_command_ring_for_select(int32_t e) {
    command_bar.spell_entity = e & 0xffff;
    return open_command_ring();
}

KeyEffect MovementWorld::jump_camera(int32_t e) {
    camera_cell = original_hud_camera_cell(entities.x(e), entities.y(e), width, height);
    return KeyEffect::redraw(1);
}

std::vector<KeyEffect> MovementWorld::backspace_deselect() {
    int32_t e = selection.head & 0xffff;
    while (e != 0) {
        int32_t next = entities.int32(e, 0x86) & 0xffff;
        deselect(e);
        e = next;
    }
    selection.head = 0;
    return {KeyEffect::box_select_point(0x1e8, 0x1df)};
}

std::vector<KeyEffect> MovementWorld::toggle_alliance(int32_t i) {
    if (i >= 0 && i < 4) {
        if (local_player - i != 1 && (player_flags(i + 1) & 1) != 0) {
            set_player_flags(i + 1, player_flags(i + 1) ^ 0x20);
            return {KeyEffect::alliance_list(alliance_list())};
        }
    }
    if (i != 5 && i != 6) return {};
    for (int32_t k = 0; k < 4; ++k) {
        if ((player_flags(k + 1) & 1) != 0 && local_player - k != 1) {
            int32_t v = player_flags(k + 1);
            set_player_flags(k + 1, (i == 5) ? (v | 0x20) : (v & ~0x20));
        }
    }
    return {KeyEffect::alliance_list(alliance_list())};
}

std::vector<std::vector<AllianceEntry>> MovementWorld::alliance_list() const {
    std::vector<std::vector<AllianceEntry>> lines;
    std::vector<AllianceEntry> line;
    for (int32_t k = 0; k < 8; ++k) {
        int32_t side = k + 1;
        int32_t flags = (side >= 0 && side < PlayerTable::kCount) ? player_flags(side) : 0;
        if ((flags & 1) == 0 || local_player - k == 1) continue;
        line.push_back(AllianceEntry{side, (flags & 0x20) != 0, k + 2});
        if (line.size() == 2) { lines.push_back(line); line.clear(); }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void MovementWorld::post_to_owned_selection(int32_t message) {
    int32_t e = selection.head;
    while (e != 0) {
        if (entities.int32(e, 0x4a) == local_player) post(e, message, local_player, 0, !network_orders.has_value());
        e = entities.int32(e, 0x86);
    }
}

int32_t MovementWorld::overlay_volume(const KeyboardState& k) {
    return (k.sound_enabled == 0)
        ? -10000
        : static_cast<int32_t>(5u * (4u * static_cast<uint32_t>(k.sound_volume) - 0x100u));
}

std::pair<int32_t, std::vector<KeyEffect>> MovementWorld::special_key(
    int32_t vk, const KeyModifiers& mods, KeyboardState& keys) {
    std::vector<KeyEffect> effects;
    uint8_t ch = 0;
    bool compute_character = true;
    int32_t leader = player_i32(local_player, 0x37e);
    bool open = (possession_marker == 2);
    if (vk >= 8 && vk <= 0x7b) {
        compute_character = false;
        switch (vk) {
        case 0x08:
            if (!open) { keys.press[0] = 0; keys.press[1] = 0; return {1, backspace_deselect()}; }
            break;
        case 0x23:
        case 0x24: {
            auto [handled, cam_e] = click_top_right_hud(vk == 0x23 ? 0x204 : 0x219, vk == 0x23 ? 0x1f : 0x76, vk == 0x24);
            (void)handled;
            if (cam_e.has_value()) effects.push_back(jump_camera(*cam_e));
            return {1, effects};
        }
        case 0x70:
            if (mods.ctrl) return {1, {KeyEffect::alliance_list(alliance_list())}};
            post(leader, 0x90, local_player, 0, !network_orders.has_value());
            return {1, {}};
        case 0x71:
        case 0x72:
            if (mods.ctrl) {
                auto a = toggle_alliance(vk - 0x71);
                effects.insert(effects.end(), a.begin(), a.end());
            }
            break;
        case 0x73:
            if (mods.ctrl) {
                auto a = toggle_alliance(vk - 0x71);
                effects.insert(effects.end(), a.begin(), a.end());
            } else {
                keys.dword_4c6118 = 0;
            }
            break;
        case 0x74:
        case 0x75:
        case 0x76:
            if (mods.ctrl) {
                auto a = toggle_alliance(vk - 0x71);
                effects.insert(effects.end(), a.begin(), a.end());
            } else {
                constexpr std::array<int32_t, 3> kStanceMsgs{0xd8, 0xd9, 0xdb};
                post_to_owned_selection(kStanceMsgs[static_cast<size_t>(vk - 0x74)]);
            }
            break;
        case 0x77:
            post_to_owned_selection(0xda);
            break;
        case 0x7a:
            keys.hud_visible = toggle_hud(keys.hud_visible);
            effects.push_back(KeyEffect::redraw(1));
            break;
        case 0x7b:
            if (!open) {
                post(leader, 0x91, vk - 0x78, 0, !network_orders.has_value());
                return {1, effects};
            }
            break;
        case 0x78:
        case 0x79:
            break;
        default:
            compute_character = true;
            break;
        }
    }
    if (compute_character) ch = key_character(vk, mods.shift);
    bool unhandled = false;
    open = (possession_marker == 2);
    switch (ch) {
    case 0:
        return {0, effects};
    case 0x21: case 0x23: case 0x24: case 0x25: case 0x26:
    case 0x28: case 0x29: case 0x2a: case 0x40: case 0x5e:
        if (!open) {
            assign_hotkey_group(static_cast<int32_t>(virtual_key_character(vk)) - 0x30);
            return {1, effects};
        }
        break;
    case 0x2b: case 0x3d: case 0x2d: case 0x5f:
        if (session_mode != 1 && !open) {
            if (ch == 0x2b || ch == 0x3d) { if (game_speed_setting < 5) game_speed_setting += 1; }
            else if (game_speed_setting != 0) game_speed_setting -= 1;
            effects.push_back(KeyEffect::game_speed(game_speed_setting + 1));
            return {1, effects};
        }
        break;
    case 0x2c: case 0x3c: case 0x2e: case 0x3e:
        if (!open) {
            int32_t step = (ch == 0x2c || ch == 0x3c) ? 9 : 1;
            keys.music_track = static_cast<int32_t>(static_cast<uint32_t>(keys.music_track) + static_cast<uint32_t>(step)) % 10;
            effects.push_back(KeyEffect::music(keys.music_track));
            return {1, effects};
        }
        break;
    case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
    case 0x35: case 0x36: case 0x37: case 0x38: case 0x39:
        if (!open) {
            if (!mods.alt && !mods.ctrl) {
                auto u = recall_hotkey_group(static_cast<int32_t>(ch) - 0x30);
                if (u.has_value() && u->redraw.has_value()) effects.push_back(KeyEffect::redraw(*u->redraw));
            }
            return {1, effects};
        }
        break;
    case 0x53:
    case 0x73:
        if (mods.ctrl && !mods.alt) {
            effects.push_back(KeyEffect::screenshot());
            return {1, effects};
        }
        unhandled = true;
        break;
    case 0x5b:
    case 0x5d:
        if (!open) {
            effects.push_back(KeyEffect::overlay(ch == 0x5b ? 1 : 0));
            keys.overlay_key = 1;
            effects.push_back(KeyEffect::sound(0x800200feu, overlay_volume(keys)));
            return {1, effects};
        }
        break;
    default:
        unhandled = true;
        break;
    }
    if (!unhandled) return {0, effects};
    if (open) return {letter_hotkey(ch) ? 1 : 0, effects};
    if (!head_is_commandable()) return {0, effects};
    if (command_bar.targeting_placement != 0) {
        possession_marker = 0;
        command_bar.targeting_placement = 0;
        effects.push_back(KeyEffect::cursor_show());
    }
    if (!open_command_ring()) return {1, effects};
    possession_marker = 2;
    if (letter_hotkey(ch)) return {1, effects};
    possession_marker = 0;
    clear_selection_mark();
    return {0, effects};
}

bool MovementWorld::letter_hotkey(uint8_t character) {
    if (!head_is_commandable()) return false;
    uint8_t ch = character;
    if (ch >= 0x61 && ch <= 0x7a) ch = static_cast<uint8_t>(ch - 0x20);
    const Executable& image = tables.executable;
    auto letter = [&](int32_t row, int32_t i) -> uint8_t {
        return image.byte(0x4c3188 + 61 * row + i);
    };
    int32_t row = (command_bar.submenu == 3) ? 1 : ((command_bar.submenu == 0xb) ? 2 : 0);
    switch (row) {
    case 2: {
        for (int32_t k = 0; k < 27; ++k) {
            const auto& rec = command_bar.panel_records[static_cast<size_t>(k)];
            if (rec.kind != 5 || letter(2, rec.index) != ch) continue;
            int32_t head = selection.head;
            if ((entities.int16(head, 0x48) & 0x14) != 0) return false;
            int32_t owner = entities.int32(head, 0x4a);
            if (owner != 0 && (player_flags(owner) & 0x30000000) != 0) return false;
            dispatch_submenu(0x489ce0, rec.index, command_bar.spell_entity & 0xffff);
            return true;
        }
        return false;
    }
    case 1: {
        int32_t faction = entity_faction(selection.head);
        int32_t ci = static_cast<int32_t>(ch);
        int32_t d = ci - 0x49;
        bool spell = (ci >= 0x49 && ci <= 0x5a) &&
                     (d == 0 || d == 1 || d == 5 || d == 6 || d == 7 || d == 8 || d == 15 || d == 16 || d == 17);
        int32_t kind = spell ? 2 : 3;
        int32_t lo = 0, hi = 8;
        if (!spell) {
            switch (faction) {
            case 1: lo = 9; hi = 0x14; break;
            case 2: lo = 0x14; hi = 0x20; break;
            case 3: lo = 0x20; hi = 0x2d; break;
            case 4: lo = 0x2d; hi = 0x3d; break;
            default: return false;
            }
        }
        for (int32_t i = lo; i <= hi; ++i) {
            int32_t wanted = (kind == 2) ? i : (i - 9);
            int32_t found_k = -1;
            for (int32_t k = 0; k < 27; ++k) {
                const auto& rec = command_bar.panel_records[static_cast<size_t>(k)];
                if (static_cast<int32_t>(rec.kind) == kind && rec.index == wanted) { found_k = k; break; }
            }
            if (found_k < 0) continue;
            if (letter(1, i) != ch) continue;
            if (command_bar.panel_records[static_cast<size_t>(found_k)].restrictions != 0) return false;
            if (kind == 2) {
                dispatch_submenu(0x4895e0, i, selection.head);
                if (ch == 0x4f || ch == 0x5a || ch == 0x4e) command_bar.targeting_line = 1;
                else command_bar.targeting_placement = 1;
            } else {
                dispatch_submenu(0x4896f0, i - 9, selection.head);
                command_bar.placement_type = static_cast<uint8_t>(hud_order_mode + 0x50);
                command_bar.targeting_placement = 1;
            }
            return true;
        }
        return false;
    }
    default: {
        uint32_t mask = command_bar.ring_mask;
        int32_t count = command_bar.ring_count & 0xffff;
        int32_t ord = 0;
        for (int32_t bit = 0; bit < 28; ++bit) {
            if (ord >= count) return false;
            if ((mask & (1u << static_cast<uint32_t>(bit))) == 0) continue;
            if (letter(0, bit) == ch) {
                run_ring_command(bit, ord);
                return true;
            }
            ord += 1;
        }
        return false;
    }
    }
}

void MovementWorld::run_ring_command(int32_t bit, int32_t ordinal) {
    int32_t e = command_bar_entity() & 0xffff;
    command_bar.ring_bit = ordinal;
    int32_t x = entities.int16(e, 0x4e), y = entities.int16(e, 0x50);
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    int32_t dir = (static_cast<uint8_t>(x - cam_x) < 0xc) ? 1 : -1;
    command_bar.ring_icon_y = static_cast<int32_t>(24u * static_cast<uint32_t>(y - cam_y) + 0x19u);
    command_bar.ring_icon_x = static_cast<int32_t>(
        (24u * static_cast<uint32_t>(ordinal) + 0x1cu) * static_cast<uint32_t>(dir) +
        24u * static_cast<uint32_t>(x - cam_x) + 8u);
    switch (command_bar.ring_kind) {
    case 0: dispatch_submenu(0x488de0, bit, e); break;
    case 1: dispatch_submenu(0x4896f0, bit, e); break;
    case 2: dispatch_submenu(0x489ce0, bit, e); break;
    default: break;
    }
}

void MovementWorld::dispatch_submenu(int32_t address, int32_t index, int32_t entity) {
    if (on_submenu_dispatch && on_submenu_dispatch(address, index, entity)) return;
    switch (address) {
    case 0x488de0: execute_command_bar(index, entity); break;
    case 0x4895e0: execute_spell_submenu(index); break;
    case 0x4896f0: execute_build_submenu(index, entity); break;
    default: execute_ability_submenu(index, entity); break;
    }
}

int32_t MovementWorld::command_bar_entity() const {
    int32_t id = selection.head & 0xffff;
    while (id != 0) {
        if ((entities.flags(id) & 4) != 0) return id;
        id = entities.int32(id, 0x86) & 0xffff;
    }
    int32_t head = selection.head;
    if (head != 0 && entities.int32(head, 0x4a) == local_player) return head & 0xffff;
    return 0;
}

std::pair<int32_t, std::vector<KeyEffect>> MovementWorld::key_down(
    int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
    const std::function<bool(uint8_t)>& glyph) {
    if (keys.input_block_a != 0 || keys.dialog != 0) return {0, {}};
    if (vk == 0x09) {
        gather_to_screen_centre();
        return {1, {}};
    }
    if (vk >= 0x25 && vk <= 0x28) {
        auto u = arrow_scroll(vk, keys.scroll_speed, keys.hud_visible, keys.redraw_argument);
        std::vector<KeyEffect> eff;
        if (u.has_value() && u->redraw.has_value()) eff.push_back(KeyEffect::redraw(*u->redraw));
        return {1, eff};
    }
    if (keys.chat_active != 0) return {chat_key(vk, mods, keys, glyph), {}};
    if (vk == 0x0d) {
        keys.chat_text.fill(0);
        keys.chat_limit = 0x32;
        keys.chat_active = 1;
        keys.chat_pending = 1;
        return {1, {}};
    }
    if (vk == 0x1b) {
        if (static_cast<int16_t>(possession_marker) > 1) return {1, {}};
        reset_hud_display();
        int32_t leader = player_i32(local_player, 0x37e);
        post(leader, 0x7b, local_player, 0, !network_orders.has_value());
        return {1, {}};
    }
    auto [r, effects] = special_key(vk, mods, keys);
    if (r != 0) return {1, effects};
    uint8_t c = key_character(vk, mods.shift);
    if (c == 0x56 || c == 0x76) {
        effects.push_back(KeyEffect::version_notice());
        return {1, effects};
    }
    return {0, effects};
}

int32_t MovementWorld::chat_key(
    int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
    const std::function<bool(uint8_t)>& glyph) {
    size_t n = 0;
    while (n < keys.chat_text.size() && keys.chat_text[n] != 0) ++n;
    if (vk == 0x08 && n != 0) { keys.chat_text[n - 1] = 0; return 1; }
    if (vk == 0x0d) { keys.chat_done = 1; return 1; }
    if (vk == 0x1b) { keys.chat_text[0] = 0; keys.chat_done = 1; return 1; }
    uint8_t c = key_character(vk, mods.shift);
    if (c < 0x20 || !(glyph && glyph(c))) return 0;
    if (static_cast<int32_t>(n) >= static_cast<int32_t>(keys.chat_limit) - 1) return 0;
    keys.chat_text[n] = c;
    keys.chat_text[n + 1] = 0;
    return 1;
}

std::pair<int32_t, std::vector<KeyEffect>> MovementWorld::window_key_down(
    int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
    const std::function<bool(uint8_t)>& glyph) {
    auto [r, effects] = key_down(vk, mods, keys, glyph);
    if (keys.chat_pending != 0 && keys.chat_done != 0) {
        keys.chat_pending = 0;
        keys.chat_done = 0;
        keys.chat_active = 0;
        std::vector<uint8_t> text;
        for (uint8_t b : keys.chat_text) { if (b == 0) break; text.push_back(b); }
        auto [shown, packets] = submit_chat_line(text);
        if (shown.has_value()) effects.push_back(KeyEffect::chat(*shown, packets));
        keys.chat_text.fill(0);
    }
    return {r, effects};
}

std::pair<int32_t, std::vector<KeyEffect>> MovementWorld::key_up(
    int32_t vk, bool sys, const KeyModifiers& mods, KeyboardState& keys) {
    uint8_t c = key_character(vk, mods.shift);
    switch (c) {
    case 0x5b:
    case 0x5d:
        keys.overlay_key = 0;
        selection.refresh_flags |= 2;
        return {1, {}};
    case 0x6e:
        if (keys.dialog != 0) return {sys ? 1 : 0, {KeyEffect::dialog_no()}};
        break;
    case 0x79:
        if (keys.dialog != 0) {
            keys.dialog_byte_4c5e70 = 0;
            keys.dialog = 0;
        }
        break;
    default:
        break;
    }
    return {sys ? 1 : 0, {}};
}

// ===== CameraKeys =====

int32_t MovementWorld::coarse_camera(int32_t v) { return v / 4; }

int32_t MovementWorld::camera_max_x(bool hud_visible) const {
    return width - (hud_visible ? 0 : 6) - 20;
}

std::optional<CameraUpdate> MovementWorld::arrow_scroll(
    int32_t vk, int32_t scroll_speed, bool hud_visible, int32_t redraw_argument) {
    int32_t s = static_cast<int32_t>(static_cast<uint32_t>(scroll_speed) + 1u);
    int32_t x = camera_cell.x, y = camera_cell.y;
    switch (vk) {
    case 0x25:
        x = static_cast<int32_t>(static_cast<uint32_t>(x) - static_cast<uint32_t>(s));
        if (!(width > x)) x = 0;
        if (x < 0) x = 0;
        break;
    case 0x26:
        y = static_cast<int32_t>(static_cast<uint32_t>(y) - static_cast<uint32_t>(s));
        if (!(height > y)) y = 0;
        if (y < 0) y = 0;
        break;
    case 0x27: {
        int32_t max_x = camera_max_x(hud_visible);
        x = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(s));
        if (max_x < x) x = max_x;
        break;
    }
    case 0x28:
        y = static_cast<int32_t>(static_cast<uint32_t>(y) + static_cast<uint32_t>(s));
        if (height - 18 < y) y = height - 18;
        break;
    default:
        return std::nullopt;
    }
    camera_cell = Cell{x, y};
    bool all = (static_cast<int16_t>(possession_marker) == 2);
    if (all) selection.refresh_flags = 0xff;
    return CameraUpdate{redraw_argument, all};
}

std::pair<std::optional<CameraUpdate>, std::optional<CameraUpdate>> MovementWorld::edge_scroll(
    int32_t x, int32_t y, int32_t scroll_speed, bool hud_visible, int32_t redraw_argument) {
    int16_t cx = static_cast<int16_t>(x), cy = static_cast<int16_t>(y);
    int32_t s = static_cast<int32_t>(static_cast<uint32_t>(scroll_speed) + 1u);
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    std::pair<std::optional<CameraUpdate>, std::optional<CameraUpdate>> updates;
    auto moved = [&]() -> CameraUpdate {
        camera_cell = Cell{cam_x, cam_y};
        bool all = (static_cast<int16_t>(possession_marker) == 2);
        if (all) selection.refresh_flags = 0xff;
        return CameraUpdate{redraw_argument, all};
    };
    int32_t max_x = camera_max_x(hud_visible);
    if (cx > 0x27e && max_x > cam_x) {
        cam_x = static_cast<int32_t>(static_cast<uint32_t>(cam_x) + static_cast<uint32_t>(s));
        if (max_x < cam_x) cam_x = max_x;
        updates.first = moved();
    } else if (cx < 1 && cam_x >= 1) {
        cam_x = static_cast<int32_t>(static_cast<uint32_t>(cam_x) - static_cast<uint32_t>(s));
        if (!(width > cam_x)) cam_x = 0;
        if (cam_x < 0) cam_x = 0;
        updates.first = moved();
    }
    int32_t max_y = height - 18;
    if (cy > 0x1de && max_y > cam_y) {
        cam_y = static_cast<int32_t>(static_cast<uint32_t>(cam_y) + static_cast<uint32_t>(s));
        if (max_y < cam_y) cam_y = max_y;
        updates.second = moved();
    } else if (cy < 1 && cam_y >= 1) {
        cam_y = static_cast<int32_t>(static_cast<uint32_t>(cam_y) - static_cast<uint32_t>(s));
        if (!(height > cam_y)) cam_y = 0;
        if (cam_y < 0) cam_y = 0;
        updates.second = moved();
    }
    return updates;
}

bool MovementWorld::toggle_hud(bool hud_visible) {
    bool shown = !hud_visible;
    int32_t max_x = camera_max_x(shown);
    if (!(max_x >= camera_cell.x)) camera_cell = Cell{max_x, camera_cell.y};
    selection.refresh_flags |= 5;
    return shown;
}

std::optional<CameraUpdate> MovementWorld::minimap_drag(
    int32_t x, int32_t y, int32_t press_x, bool left_held, bool right_held, bool hud_visible, Cell drawn_camera) {
    int32_t cx = static_cast<int16_t>(x), cy = static_cast<int16_t>(y);
    if (right_held || !left_held || !hud_visible || static_cast<int16_t>(press_x) < 500 ||
        cx < 500 || cx > 0x274 || cy < 0x145 || cy > 0x1c5) return std::nullopt;
    int32_t nx = cx - 0x200;
    if (!(nx > 0)) nx = 0;
    if (!(nx < width - 20)) nx = width - 20;
    int32_t ny = cy - 0x14f;
    if (!(ny > 0)) ny = 0;
    if (!(ny < height - 18)) ny = height - 18;
    camera_cell = Cell{nx, ny};
    if (static_cast<int16_t>(drawn_camera.x) == nx && static_cast<int16_t>(drawn_camera.y) == ny) {
        return CameraUpdate{std::nullopt, false};
    }
    bool all = (static_cast<int16_t>(possession_marker) == 2);
    if (all) selection.refresh_flags = 0xff;
    return CameraUpdate{1, all};
}

void MovementWorld::set_group_word(int32_t index, int16_t value) {
    if (index < 0 || index >= 180) return;
    hotkey_groups[static_cast<size_t>(index / 18)][static_cast<size_t>(index % 18)] = value;
}

void MovementWorld::assign_hotkey_group(int32_t g) {
    int32_t index = 18 * g;
    int32_t e = selection.head;
    while (e != 0) {
        set_group_word(index, static_cast<int16_t>(e));
        index += 1;
        e = entities.int32(e, 0x86);
    }
    set_group_word(index, 0);
    if (selection.head == 0) {
        set_group_word(index + 1, static_cast<int16_t>((camera_cell.y << 7) + camera_cell.x));
    }
}

std::optional<CameraUpdate> MovementWorld::recall_hotkey_group(int32_t g) {
    if (g < 0 || g >= 10) return std::nullopt;
    int16_t first = hotkey_groups[static_cast<size_t>(g)][0];
    if (first == 0) {
        int32_t v = static_cast<int32_t>(hotkey_groups[static_cast<size_t>(g)][1]);
        camera_cell = Cell{v % 128, v / 128};
        return CameraUpdate{1, false};
    }
    int32_t e = selection.head;
    while (e != 0) {
        int32_t next = entities.int32(e, 0x86);
        deselect(e);
        e = next;
    }
    selection.head = 0;
    for (int32_t k = 0; k < 18; ++k) {
        int32_t idx = 18 * g + k;
        int32_t id = static_cast<int32_t>(hotkey_groups[static_cast<size_t>(idx / 18)][static_cast<size_t>(idx % 18)]);
        if (id == 0 || (entities.flags(id) & 0x20) != 0) break;
        select_add(id, false, false, local_player);
    }
    if (selection.head == 0) return std::nullopt;
    camera_cell = original_hud_camera_cell(entities.x(selection.head), entities.y(selection.head), width, height);
    return CameraUpdate{1, false};
}

std::vector<std::array<int32_t, 4>> MovementWorld::screen_centre_gather_orders() const {
    int32_t cx = camera_cell.x, cy = camera_cell.y;
    int32_t centre = (static_cast<int32_t>(static_cast<int16_t>(cy + 10)) << 7) +
                     static_cast<int32_t>(static_cast<int16_t>(cx + 10));
    int32_t xlo = std::max<int32_t>(0, cx - 0x16);
    int32_t ylo = std::max<int32_t>(0, cy - 0x14);
    int32_t xhi = std::min<int32_t>(height - 1, cx + 0x2b);
    int32_t yhi = std::min<int32_t>(width - 1, cy + 0x27);
    std::vector<std::array<int32_t, 4>> orders;
    int32_t x = xlo & 0xffff;
    while (x <= xhi) {
        int32_t y = ylo & 0xffff;
        while (y <= yhi) {
            int32_t e = occupant(1, x, y) & 0xffff;
            if (e != 0 && entities.int32(e, 0x4a) == local_player) {
                orders.push_back({e, 0, 0, centre});
            }
            y = (y + 1) & 0xffff;
        }
        x = (x + 1) & 0xffff;
    }
    return orders;
}

void MovementWorld::gather_to_screen_centre() {
    for (const auto& o : screen_centre_gather_orders()) {
        post(o[0], o[1], o[2], o[3], !network_orders.has_value());
    }
}

} // namespace ww2
