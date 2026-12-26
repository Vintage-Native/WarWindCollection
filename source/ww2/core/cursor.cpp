#include "world.hpp"

#include <algorithm>

namespace ww2 {

// ===== MissionCursor =====

bool MovementWorld::has_subtype_zero_building_493540(int32_t x, int32_t y) const {
    int32_t b = occupant(3, x, y);
    return b != 0 && tables.building_kind(entities.type(b)) == 0;
}

bool MovementWorld::is_burnable_scenery_40dfd0(int32_t x, int32_t y) const {
    if (x < 0 || x >= 128 || y < 0 || y >= 128) return false;
    int32_t s = scenery(y * 128 + x);
    return (s >= 0 && s <= 0x23) || (s >= 0x4c && s <= 0x4d) ||
           (s >= 0x78 && s <= 0x7b) || (s >= 0xd0 && s <= 0xdb) || (s >= 0xe8 && s <= 0xf3);
}

bool MovementWorld::has_free_inventory_slot_432680(int32_t e) const {
    int32_t count = cargo_slot_count(e);
    if (count <= 0) return false;
    for (int32_t slot = 0; slot < std::min<int32_t>(4, count); ++slot) {
        if (entities.int32(e, 0xba + 4 * slot) == 0) return true;
    }
    return false;
}

std::optional<MissionCursorState> MovementWorld::resolve_mission_cursor_46e8e0(
    int32_t mouse_x, int32_t mouse_y, bool hud_visible, int32_t hit_entity,
    MissionCursorState current_cursor) const {
    if (hud_visible && mouse_x >= 0x1e8) return MissionCursorState{0x80010264u, false};
    int32_t pm = possession_marker & 0xffff;
    if (pm == 2) return MissionCursorState{0x80010264u, false};
    int32_t tile_x = (mouse_x - 8) / 24 + camera_cell.x;
    int32_t tile_y = (mouse_y - 25) / 24 + camera_cell.y;
    if (tile_x >= width || tile_y >= height || tile_x < 0 || tile_y < 0 || mouse_x < 8 || mouse_y < 25) {
        return std::nullopt;
    }
    int32_t hit = hit_entity & 0xffff;
    int32_t bldg_at_tile = occupant(3, tile_x, tile_y);
    int32_t veh_at_tile = occupant(2, tile_x, tile_y);
    int32_t sel = selection.head;
    int32_t portrait = selection.portrait;
    int32_t local = local_player;
    const Executable& image = tables.executable;

    uint32_t edi = 0x80010264u;
    bool ebx = false;

    if (sel == 0 || entities.int32(sel, 0x4a) != local) {
        if (hit != 0 && entities.int32(hit, 0x4a) == local) {
            int32_t hc = entities.category(hit);
            if (hc == 5 || (hc == 6 && entities.type(hit) == 0x11)) {
                edi = 0x8001026cu; ebx = true;
            } else {
                ebx = true;
            }
        }
        return MissionCursorState{edi, ebx};
    }

    bool is_default_order = false, can_target_unit = false, can_target_vehicle = false;
    bool can_target_building = false, allow_corpse_target = false, invert_animated = false;

    switch (pm) {
    case 0x00: if (sel != 0) is_default_order = true; break;
    case 0x05: is_default_order = false; edi = 0x80010264u; break;
    case 0x07: {
        int32_t dx = (8 - mouse_x) / 24 + entities.x(sel) - camera_cell.x;
        int32_t dy = (25 - mouse_y) / 24 + entities.y(sel) - camera_cell.y;
        ebx = true;
        if (dx == 0) edi = dy < 0 ? 0x80010278u : 0x80010274u;
        else if (dx < 0) edi = (dy == 0) ? 0x80010276u : (dy > 0 ? 0x80010275u : 0x80010277u);
        else edi = (dy == 0) ? 0x8001027au : (dy > 0 ? 0x8001027bu : 0x80010279u);
        break;
    }
    case 0x08: edi = 0x8001026eu; break;
    case 0x09:
        edi = 0x80010265u;
        if (hit != 0 && (image.int16(0x4bc586 + 184 * entities.type(hit)) & 4) != 0) {
            int32_t f_hit = entity_faction(hit), f_sel = entity_faction(sel);
            bool race_ok = (f_hit == f_sel) || (f_sel == 4 && veh_at_tile != 0 && entities.type(veh_at_tile) == 0x67);
            if (race_ok && entity_value(hit) > entities.int32(hit, 0xca)) {
                can_target_vehicle = true; can_target_unit = true;
            }
        } else if (bldg_at_tile != 0) {
            int32_t max_hp = image.int32(0x4ca5cc + 110 * entities.type(bldg_at_tile));
            can_target_building = max_hp > entities.int32(bldg_at_tile, 0xca);
        }
        break;
    case 0x0a: edi = 0x80010266u; break;
    case 0x0b: edi = 0x80010261u; break;
    case 0x0c: invert_animated = true; edi = 0x80010260u; break;
    case 0x0d: edi = 0x80010262u; can_target_unit = true; can_target_vehicle = true; break;
    case 0x0e: edi = 0x80010262u; break;
    case 0x0f:
        edi = 0x80010263u;
        if (hud_order_mode == 0x31) { can_target_unit = false; ebx = true; }
        else if (hud_order_mode == 0x32) { allow_corpse_target = true; can_target_unit = true; }
        else if (hud_order_mode == 0x35) { can_target_unit = false; }
        else { can_target_unit = true; }
        break;
    case 0x1b: edi = 0x80010267u; ebx = true; break;
    case 0x1c: edi = 0x8001026fu; break;
    default: edi = current_cursor.res_id; break;
    }

    if (entities.category(sel) == 3) is_default_order = false;

    auto finish = [&]() -> MissionCursorState {
        if (pm == 0x0c && (hud_order_mode == 0xae || hud_order_mode == 0xad)) {
            int32_t rx = mouse_x / 24 + camera_cell.x, ry = mouse_y / 24 + camera_cell.y;
            if (Direction::distance(entities.x(sel), entities.y(sel), rx, ry) > 16 * 100) ebx = false;
        }
        if (invert_animated) ebx = !ebx;
        return MissionCursorState{edi, ebx};
    };
    auto can_attack_weapon = [&]() { return portrait >= 0x800 || weapon_class(sel) != 0xd; };
    auto has_repair_skill = [&](int32_t e) { return unit_build_skill(e) >= 0 || unit_tech_skill(e) >= 0; };
    auto ground_hover = [&]() -> MissionCursorState {
        if (pm == 0x0e) {
            if (is_burnable_scenery_40dfd0(tile_x, tile_y)) { edi = 0x80010262u; ebx = true; }
            return finish();
        }
        int32_t sel_type = entities.type(sel);
        if (pm == 0x08 || (is_default_order && (has_repair_skill(sel) || sel_type == 0x53))) {
            int32_t s = scenery(tile_y * 128 + tile_x);
            bool harvestable = (s >= 0 && s < 9) || s >= 0x3e8 ||
                               (s >= 0xfc && s <= 0xfe && portrait == sel && sel_type == 0x53);
            if (harvestable && entities.int32(sel, 0x4a) == local) {
                edi = 0x8001026eu; ebx = true;
                return finish();
            }
        }
        if (entities.int32(sel, 0x4a) == local && pm == 0) {
            edi = 0x80010260u;
            ebx = passable(sel, tile_x, tile_y, true);
        }
        return finish();
    };

    if (hit == 0 || sight_hidden(tile_x >> 1, tile_y >> 1)) return ground_hover();
    if (edi == 0x80010261u && entities.category(hit) != 0) { ebx = true; return finish(); }
    if (pm == 0x07) { ebx = true; return finish(); }

    int32_t hit_cat = entities.category(hit);
    int32_t hit_owner = entities.int32(hit, 0x4a);
    int32_t hit_type = entities.type(hit);
    int32_t sel_owner = entities.int32(sel, 0x4a);

    switch (hit_cat) {
    case 1: {
        if (has_subtype_zero_building_493540(tile_x, tile_y)) return finish();
        int32_t local_race = players.int32(local, 0x2a);
        int32_t hit_race = entity_faction(hit);
        int32_t def_flags = image.int16(0x4bc586 + 184 * hit_type);
        bool is_non_hostile = (def_flags == 1 && hit_owner == 0) ||
                              hit_owner == local ||
                              (hit_owner > 8 && hit_owner != 0xb) ||
                              (hit_owner == 0xb && (hit_race == local_race || (local_race == 4 && hit_race == 3)));
        if (!is_non_hostile) {
            int32_t st = entities.mode(hit);
            if (st == 6) {
                if (allow_corpse_target) ebx = true;
                return finish();
            } else if (st != 7) {
                if (is_default_order) {
                    if ((entities.int32(hit, 0x14e) & 0x200) != 0) { edi = 0x80010260u; ebx = true; }
                    else if (can_engage(sel, hit, true) && can_attack_weapon()) { edi = 0x80010261u; ebx = true; }
                    else { edi = 0x80010260u; ebx = true; }
                }
                return finish();
            }
        }
        int32_t st = entities.mode(hit);
        if ((st == 6 || st == 7) && allow_corpse_target) { ebx = true; return finish(); }
        if (pm == 0x05) ebx = true;
        else if (pm == 0x1c) {
            edi = 0x8001026fu;
            if (hit_owner == 9 || hit_owner == 0xb) {
                int32_t sel_race = players.int32(sel_owner, 0x2a);
                switch (hit_type) {
                case 0x56: case 0x5b: ebx = (sel_race == 3 || sel_race == 4); break;
                case 0x57: case 0x58: case 0x5c: case 0x5d: ebx = (sel_race == 1); break;
                case 0x59: case 0x5a: case 0x5e: case 0x5f: ebx = (sel_race == 2); break;
                default: break;
                }
            }
        } else if (pm == 0x1d) { if (hit_type <= 0xb) ebx = true; }
        else if (pm == 0x1e) { if (hit_type <= 0xb && hit_owner == 0) ebx = true; }
        else if (pm == 0x1f) { if (hit_type == 0) ebx = true; }
        else if (is_default_order) { edi = 0x80010264u; ebx = true; }
        else if (can_target_unit && (entities.int32(hit, 0x14e) & 0x200) == 0) ebx = true;
        break;
    }
    case 2:
        if (bldg_at_tile != 0 && has_subtype_zero_building_493540(tile_x, tile_y)) return finish();
        if (hit_owner != sel_owner && hit_owner != 0) {
            if (is_default_order && can_attack_weapon()) { edi = 0x80010261u; ebx = true; }
        } else if (is_default_order) {
            if (entities.int32(hit, 0xca) <= 0) {
                int32_t f_hit = entity_faction(hit), f_sel = entity_faction(sel);
                if ((f_hit == f_sel || (f_sel == 4 && hit_type == 0x67)) && portrait < 0x800 && has_repair_skill(sel)) {
                    edi = 0x80010265u; ebx = true;
                } else { edi = 0x80010264u; ebx = false; }
            } else {
                if (entities.int32(hit, 0xc6) == 0 && entities.category(sel) != 2 && (entities.flags(hit) & 0x200000) == 0) {
                    edi = 0x8001026du; ebx = true;
                } else { edi = 0x80010264u; ebx = false; }
            }
        } else {
            if (pm == 0x05 || can_target_vehicle) ebx = true;
        }
        break;
    case 3:
        if (!is_default_order) {
            if (can_target_building) ebx = true;
        } else {
            bool allied = false;
            if (hit_owner <= 8 && hit_owner == sel_owner) allied = true;
            else if (hit_owner >= 0 && hit_owner < PlayerTable::kCount) {
                allied = (players.int32(hit_owner, 0x2a6) & (1 << ((sel_owner - 1) & 31))) != 0;
            }
            int32_t hp = entities.int32(hit, 0xca);
            if (allied) {
                int32_t max_hp = image.int32(0x4ca5cc + 110 * hit_type);
                if (hp > 0 && max_hp > hp && !building_admits(hit, tile_x, tile_y) && portrait < 0x800 && has_repair_skill(sel)) {
                    edi = 0x80010265u; ebx = true;
                } else { edi = 0x80010260u; ebx = false; }
            } else {
                if (hp > 0 && (!building_admits(hit, tile_x, tile_y) || tables.building_kind(hit_type) == 2) && can_attack_weapon()) {
                    edi = 0x80010261u; ebx = false;
                } else { edi = 0x80010260u; ebx = false; }
            }
        }
        break;
    case 4:
        if (is_default_order) { edi = 0x80010260u; ebx = true; }
        break;
    case 5:
        if (is_default_order) {
            if (sel == 0) { ebx = (occupant(0xb, tile_x, tile_y) == 0); edi = 0x8001026cu; }
            else { edi = 0x80010260u; ebx = true; }
        }
        break;
    case 6:
        if (hit_type == 0x11 && portrait == 0 && hit_owner == local) { edi = 0x8001026cu; ebx = true; }
        else if (is_default_order) {
            if (hit_type == 0x1d || hit_type == 0x1e || hit_type == 0x12) {
                if (hit_owner != local && can_attack_weapon()) { edi = 0x80010261u; ebx = true; }
            } else { edi = 0x80010260u; ebx = true; }
        }
        break;
    case 7:
        if (is_default_order && hit_type <= 0x1c) {
            if (portrait == sel && entities.category(sel) == 1 && has_free_inventory_slot_432680(sel)) {
                edi = 0x80010266u; ebx = true;
            } else { edi = 0x80010260u; ebx = true; }
        }
        break;
    default:
        if (is_default_order) {
            if (hit_owner != local && can_attack_weapon()) { edi = 0x80010261u; ebx = true; }
        } else if (sel_owner == local && pm == 0) {
            edi = 0x80010260u; ebx = true;
        }
        break;
    }
    return finish();
}

// ===== PlacementPreview =====

int32_t MovementWorld::construction_preview_site(int32_t builder, int32_t type, int32_t x, int32_t y) const {
    int32_t d = 0x4ca5c8 + 110 * type;
    const Executable& image = tables.executable;
    int32_t extra = (image.int32(d) == 2) ? 0 : 1;
    int32_t ax = x, ay = y;
    int32_t right = wrap_add(ax, image.int32(d + 16));
    int32_t bottom = wrap_add(ay, image.int32(d + 12));
    int32_t end_y = wrap_add(bottom, extra);
    int16_t cx = static_cast<int16_t>(ax);
    bool hidden = false, special_ground = false;
    int16_t cy = static_cast<int16_t>(wrap_sub(ay, extra));
    while (static_cast<int32_t>(cx) < right) {
        while (static_cast<int32_t>(cy) < end_y) {
            int32_t px = cx, py = cy;
            int32_t hx = cx >> 1, hy = cy >> 1;
            bool obscured = (visibility.get(static_cast<size_t>(hx / 32 + 2 * hy)) & VisibilityMemory::bit(hx)) != 0;
            if (obscured) hidden = true;
            if (static_cast<int32_t>(cy) >= ay && static_cast<int32_t>(cy) <= bottom) {
                int32_t cell = wrap_add(wrap_add(wrap_mul(ay, 128), ax), 129);
                int32_t s = scenery(cell);
                if (s >= 0xfc && s < 0x100) special_ground = true;
            }
            if (!obscured) {
                if (!passable(builder, px, py)) return 0;
                for (int32_t cat : {7, 6, 4, 5}) {
                    if (occupant(cat, px, py) != 0) return 0;
                }
            }
            int32_t unit = occupant(1, px, py);
            if (!obscured && unit != 0 && unit != builder) return 0;
            int32_t building = occupant(3, px, py);
            if (!obscured && building != 0) {
                if (damage_stage(building) != 0 || entities.type(building) != type ||
                    entities.x(building) != x || entities.y(building) != y || under_construction(building)) return 0;
            }
            int32_t sc = scenery(py * 128 + px);
            if (sc >= 0 && sc < 9) return 0;
            cy = static_cast<int16_t>(cy + 1);
        }
        cx = static_cast<int16_t>(cx + 1);
        cy = static_cast<int16_t>(wrap_sub(ay, extra));
    }
    if (hidden) return 2;
    return (type == 0x13 || type == 0x1e) ? (special_ground ? 1 : 0) : 1;
}

bool MovementWorld::placement_has_land_neighbour(int32_t x, int32_t y) const {
    for (int32_t i = 0; i < 8; ++i) {
        int32_t p = 0x4b7d70 + 4 * i;
        int32_t nx = wrap_add(x, tables.executable.int16(p));
        int32_t ny = wrap_add(y, tables.executable.int16(p + 2));
        if (nx >= 0 && nx <= 127 && ny >= 0 && ny <= 127 && passable(-1, nx, ny)) return true;
    }
    return false;
}

void MovementWorld::update_placement_preview(int32_t screen_x, int32_t screen_y) {
    if (static_cast<uint32_t>(command_bar.targeting_placement) == 0) return;
    int32_t gx = (static_cast<int32_t>(static_cast<int16_t>(screen_x)) - 8) / 24;
    int32_t gy = (static_cast<int32_t>(static_cast<int16_t>(screen_y)) - 25) / 24;
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    int32_t x = wrap_add(gx, cam_x), y = wrap_add(gy, cam_y);
    int16_t cursor = static_cast<int16_t>(possession_marker);
    int32_t left = wrap_add(wrap_mul(gx, 24), 8);
    int32_t top = wrap_add(wrap_mul(gy, 24), 25);
    int32_t w = 48, h = 48, result = 0;
    switch (cursor) {
    case 20: {
        int32_t type = command_bar.placement_type, d = 0x4ca5c8 + 110 * type;
        int32_t bw = tables.executable.int16(d + 16);
        int32_t bh = static_cast<int16_t>(tables.executable.int32(d + 12) + 1);
        int32_t px = std::min(std::max<int32_t>(static_cast<int16_t>(wrap_sub(x, 1)), 0), wrap_sub(127, bw));
        int32_t py = std::min(std::max<int32_t>(static_cast<int16_t>(wrap_sub(y, 2)), 0), wrap_sub(127, bh));
        px = static_cast<int16_t>(px); py = static_cast<int16_t>(py);
        left = wrap_add(wrap_mul(wrap_sub(px, cam_x), 24), 8);
        top = wrap_add(wrap_mul(wrap_sub(py, cam_y), 24), 49);
        w = wrap_mul(bw, 24); h = wrap_mul(wrap_sub(bh, 1), 24);
        result = construction_preview_site(selection.head, type, px, wrap_add(py, 1));
        break;
    }
    case 21: result = fits(-6, x, y) ? 1 : 0; break;
    case 22:
        w = 24; h = 24;
        result = (passable(-8, static_cast<int16_t>(x), static_cast<int16_t>(y)) && placement_has_land_neighbour(x, y)) ? 1 : 0;
        break;
    case 23: result = fits(-5, x, y) ? 1 : 0; break;
    case 24: result = (cast_block_clear(x, y) == true) ? 1 : 0; break;
    case 25:
        w = 24; h = 24;
        result = passable(-4, static_cast<int16_t>(x), static_cast<int16_t>(y), true) ? 1 : 0;
        break;
    case 26:
        w = 24; h = 24;
        if (search_passable(0, Cell(static_cast<int16_t>(x), static_cast<int16_t>(y)))) {
            int32_t item = occupant(6, x, y);
            result = (item != 0 && (entities.type(item) == 0x1f || entities.type(item) == 0x20)) ? 0 : 1;
        }
        break;
    default:
        left = wrap_add(left, 24);
        result = fits(-1, wrap_add(x, 1), y) ? 1 : 0;
        break;
    }
    command_bar.placement_rectangle = {left, top, wrap_add(left, w), wrap_add(top, h)};
    command_bar.placement_preview_color = (result == 1) ? 0x4d : ((result == 2) ? 0x0f : 0x0a);
}

// ===== WallLinePreview =====

WallLineAnchor MovementWorld::wall_line_press_anchor(int32_t x_in, int32_t y_in, Cell camera, Cell previous_camera,
                                                     int32_t cursor, bool hud_visible, bool modal_blocked) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    bool minimap = hud_visible && x >= 500 && x <= 628 && y >= 325 && y <= 453;
    bool capture_camera = !modal_blocked && static_cast<int16_t>(cursor) == 25 &&
                          !minimap && (!hud_visible || x <= 488);
    Cell saved = capture_camera ? camera : previous_camera;
    return WallLineAnchor{x, y, static_cast<int16_t>(saved.x), static_cast<int16_t>(saved.y)};
}

void MovementWorld::update_wall_line_preview(int32_t screen_x, int32_t screen_y, int32_t start_x, int32_t start_y, Cell start_camera) {
    if (static_cast<uint32_t>(command_bar.targeting_line) == 0 || static_cast<int16_t>(possession_marker) != 25) return;
    int32_t sx = static_cast<int16_t>(start_x), sy = static_cast<int16_t>(start_y);
    if (sx >= 488) return;
    int32_t mx = static_cast<int16_t>(screen_x), my = static_cast<int16_t>(screen_y);
    int32_t dx = wrap_sub(camera_cell.x, static_cast<int16_t>(start_camera.x));
    int32_t dy = wrap_sub(camera_cell.y, static_cast<int16_t>(start_camera.y));
    command_bar.line_preview_ready = 1;
    int32_t x = static_cast<int16_t>(wrap_add(sx, wrap_mul(dx, -24)));
    int32_t y = static_cast<int16_t>(wrap_add(sy, wrap_mul(dy, -24)));
    command_bar.line_preview_start = Cell(x, y);
    command_bar.line_preview_end = Cell(std::min<int32_t>(mx, 504), std::min<int32_t>(my, 480));
    command_bar.placement_rectangle = {x, y, command_bar.line_preview_end.x, command_bar.line_preview_end.y};
    bool aligned = ((8 - mx) / 24 + (sx - 8) / 24 == dx) || ((25 - my) / 24 + (sy - 25) / 24 == dy);
    command_bar.line_preview_color = (sx >= 0 && aligned) ? 77 : 10;
}

std::optional<WallLineDraw> MovementWorld::wall_line_preview_draw(bool button_held, bool hud_visible) const {
    if (static_cast<uint32_t>(command_bar.targeting_line) == 0 || !button_held ||
        command_bar.line_preview_ready == 0 ||
        static_cast<int16_t>(command_bar.line_preview_start.x) >= (hud_visible ? 488 : 632)) return std::nullopt;
    return WallLineDraw{command_bar.line_preview_start, command_bar.line_preview_end, command_bar.line_preview_color};
}

// ===== DragSelect =====

DragSelectRect MovementWorld::drag_select_rect(int16_t x, int16_t y, const std::array<int16_t, 4>& press, bool hud_visible) const {
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    int32_t dcx = wrap_sub(cam_x, press[2]), dcy = wrap_sub(cam_y, press[3]);
    int32_t px = x, py = y;
    int32_t s_cx = wrap_add(wrap_sub((static_cast<int32_t>(press[0]) - 8) / 24, dcx), cam_x);
    int32_t r = hud_visible ? 0x1e8 : 0x278;
    int32_t e_x = (r < px) ? r : px;
    int16_t min_x = static_cast<int16_t>(std::min(wrap_add(cam_x, (e_x - 8) / 24), s_cx));
    int32_t e_row = (py - 0x19) / 24;
    int32_t s_cy = wrap_add(cam_y, wrap_sub((static_cast<int32_t>(press[1]) - 0x19) / 24, dcy));
    int16_t min_y = static_cast<int16_t>(std::min(wrap_add(wrap_add(dcy, e_row), cam_y), s_cy));
    int16_t max_x = static_cast<int16_t>(std::max(wrap_add((px - 8) / 24, cam_x), s_cx));
    int16_t max_y = static_cast<int16_t>(std::max(wrap_add(e_row, cam_y), s_cy));
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= width) max_x = static_cast<int16_t>(width - 1);
    if (max_y >= height) max_y = static_cast<int16_t>(height - 1);
    return DragSelectRect{min_x, min_y, max_x, max_y};
}

void MovementWorld::drag_select(int16_t x, int16_t y, std::array<int16_t, 4>& press, bool hud_visible, bool shift) {
    auto rect = drag_select_rect(x, y, press, hud_visible);
    possession_marker &= ~0xffff;
    if (!shift) {
        int32_t e = selection.head;
        while (e != 0) {
            int32_t next = entities.int32(e, 0x86);
            deselect(e);
            e = next;
        }
    }
    if (rect.min_x <= rect.max_x && rect.min_y <= rect.max_y) {
        for (int32_t cx = rect.min_x; cx <= rect.max_x; ++cx) {
            for (int32_t cy = rect.min_y; cy <= rect.max_y; ++cy) {
                int32_t bp = occupants[static_cast<size_t>(cy * 128 + cx)] & 0xffff;
                while (bp != 0) {
                    int32_t e = bp;
                    int32_t c = entities.category(e), m = entities.mode(e), g = entities.int32(e, 0x14e);
                    if (c >= 1 && c <= 2 && (entities.flags(e) & 1) == 0 && entities.int32(e, 0x4a) == local_player &&
                        (g & 0x40000) == 0 && (entities.int8(e, 0x49) & 2) == 0 && m != 6 && m != 7 && (g & 0x200) == 0) {
                        select_add(e, false, false, local_player);
                    }
                    command_bar.spell_entity = bp;
                    bp = entities.next_occupant(e, cx, cy) & 0xffff;
                }
            }
        }
    }
    press[0] = -1;
    press[1] = -1;
}

} // namespace ww2
