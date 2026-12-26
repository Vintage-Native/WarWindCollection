#include "world.hpp"

#include <algorithm>
#include <cmath>

namespace ww2 {

std::vector<int32_t> MovementWorld::selected_entities() const {
    std::vector<int32_t> list;
    int32_t e = selection.head;
    while (e != 0 && list.size() < 2048) {
        list.push_back(e);
        e = entities.int32(e, 0x86);
    }
    return list;
}

// 0x470240(e)
void MovementWorld::unlink_selected(int32_t e) {
    int32_t prev = entities.int32(e, 0x82);
    int32_t next = entities.int32(e, 0x86);
    int32_t head = 0;
    if (prev != 0) {
        entities.set_int32(prev, 0x86, next);
        head = selection.head;
    } else {
        head = next;
    }
    if (next != 0) entities.set_int32(next, 0x82, prev);
    selection.count -= 1;
    selection.head = head;
    entities.set_int32(e, 0x86, 0);
    entities.set_int32(e, 0x82, 0);
    if (head == 0) {
        command_bar.panel = 7;
        reset_command_panel();
    } else if (entities.int32(head, 0x86) != 0) {
        command_bar.previous_panel = 5;
        if (command_bar.page != 0 && (selection.count == 6 || selection.count == 11)) {
            command_bar.page = wrap_sub(command_bar.page, 1);
        }
        selection.refresh_flags |= 4;
    } else {
        reset_command_panel();
        int32_t category = entities.category(head);
        if (category >= 1 && category <= 3) command_bar.previous_panel = category - 1;
        selection.refresh_flags |= 4;
    }
}

// 0x470370(e)
void MovementWorld::link_selected(int32_t e) {
    if (entities.int32(e, 0x86) != 0 || entities.int32(e, 0x82) != 0 || e == selection.head) return;
    reset_command_panel();
    if (selection.head != 0) {
        command_bar.previous_panel = 5;
    } else {
        int32_t cat = entities.category(e);
        if (cat >= 1 && cat <= 3) command_bar.previous_panel = cat - 1;
    }
    selection.refresh_flags |= 4;
    const ExecutableImage& image = tables.executable;
    int32_t pred = 0, n = 0, lowest_prio = 0xb, victim = 0;
    for (int32_t p : selected_entities()) {
        int32_t c = entities.category(p);
        if (c == 1) {
            int32_t pr = image.int32(0x4c65b0 + 4 * entities.type(p));
            if (pr < lowest_prio) { lowest_prio = pr; victim = p; }
            n += 1;
        } else if (c == 2) {
            if (-1 < lowest_prio) { lowest_prio = -1; victim = p; }
            n += 1;
        }
        if (p < e) pred = p;
    }
    auto insert = [&]() {
        if (pred != 0) {
            int32_t next = entities.int32(pred, 0x86);
            entities.set_int32(e, 0x86, next);
            entities.set_int32(e, 0x82, pred);
            entities.set_int32(pred, 0x86, e);
            if (next != 0) entities.set_int32(next, 0x82, e);
        } else {
            if (n != 0) {
                entities.set_int32(selection.head, 0x82, e);
                entities.set_int32(e, 0x86, selection.head);
            }
            selection.head = e;
        }
    };
    int32_t ec = entities.category(e);
    if (n >= 16 && (ec == 1 || ec == 2)) {
        if (ec == 1) {
            if (lowest_prio != -1 && image.int32(0x4c65b0 + 4 * entities.type(e)) < lowest_prio && (entities.flags(e) & 4) == 0) {
                set_flag(e, 0x56, 1, false);
                return;
            }
            insert();
            unlink_selected(victim);
            set_flag(victim, 0x56, 1, false);
            selection.count += 1;
        } else {
            if (lowest_prio != -1) { set_flag(e, 0x56, 1, false); return; }
            insert();
            unlink_selected(victim);
            set_flag(victim, 0x56, 1, false);
        }
        return;
    }
    insert();
    selection.count += 1;
}

// 0x470bb0(e)
void MovementWorld::deselect(int32_t e) {
    if (e <= 0 || e >= entities.count()) return;
    set_flag(e, 0x56, 4, false);
    if ((entities.flags(e) & 1) == 0) return;
    possession_marker &= ~0xffff;
    selection.refresh_flags |= 4;
    unlink_selected(e);
    set_flag(e, 0x56, 1, false);
    if (selection.portrait <= 0x800) { selection.portrait = 0; return; }
    auto list = selected_entities();
    selection.portrait = list.empty() ? 0 : (list.size() == 1 ? list[0] : 0x801);
}

// 0x470690
void MovementWorld::clear_selection() {
    for (int32_t p : selected_entities()) {
        set_flag(p, 0x56, 1, false);
        selection.count -= 1;
        set_flag(p, 0x56, 4, false);
        entities.set_int32(p, 0x86, 0);
        entities.set_int32(p, 0x82, 0);
    }
    selection.head = 0;
    selection.portrait = 0;
    reset_command_panel();
    command_bar.previous_panel = 7;
}

// 0x470870
void MovementWorld::select_add(int32_t e, bool clear_first, bool keep_others, int32_t player) {
    selection.refresh_flags |= 4;
    int32_t category = entities.category(e);
    if (category == 6) return;
    set_flag(e, 0x56, 0x100000, false);
    if (clear_first) clear_selection();
    if (entities.category(selection.head) == 3) {
        if (local_player == player) deselect(selection.head);
        else set_flag(selection.head, 0x56, 4, false);
    }
    int32_t owner = entities.int32(e, 0x4a);
    if (!keep_others || ((owner == player || owner == 9 || owner == 0xb) && (category == 1 || category == 2))) {
        set_flag(e, 0x56, 1, true);
    }
    link_selected(e);
    if (selection.portrait != 0 && !clear_first) {
        if (selection.portrait != e) selection.portrait = 0x801;
    } else {
        selection.portrait = e;
    }
}

// 0x46ff60
void MovementWorld::box_select(Cell a, Cell b, int32_t player) {
    int32_t x0 = std::max<int32_t>(0, std::min(a.x, b.x));
    int32_t y0 = std::max<int32_t>(0, std::min(a.y, b.y));
    int32_t x1 = std::min<int32_t>(width - 1, std::max(a.x, b.x));
    int32_t y1 = std::min<int32_t>(height - 1, std::max(a.y, b.y));
    for (int32_t e : selected_entities()) deselect(e);
    if (x0 > x1 || y0 > y1) return;
    for (int32_t x = x0; x <= x1; ++x) {
        for (int32_t y = y0; y <= y1; ++y) {
            int32_t e = occupants[static_cast<size_t>(y * 128 + x)];
            while (e != 0) {
                int32_t c = entities.category(e), m = entities.mode(e);
                if ((c == 1 || c == 2) && (entities.flags(e) & 1) == 0 && entities.int32(e, 0x4a) == player &&
                    (entities.int32(e, 0x14e) & 0x40000) == 0 && (entities.int32(e, 0x48) & 0x200) == 0 &&
                    m != 6 && m != 7 && (entities.int32(e, 0x14e) & 0x200) == 0) {
                    select_add(e, false, false, player);
                }
                e = entities.next_occupant(e, x, y) & 0xffff;
            }
        }
    }
}

bool MovementWorld::click_unit(int32_t bp, Cell cell, int32_t player) {
    if (entities.category(bp) != 1) return false;
    int32_t m = entities.mode(bp);
    if (m == 6 || m == 7) return false;
    if ((entities.int32(bp, 0x14e) & 0x200) != 0 && entities.int32(bp, 0x4a) != player) return false;
    if ((entities.int32(bp, 0x14e) & 0x40000) != 0) return false;
    if ((entities.int32(bp, 0x48) & 0x200) != 0) return false;
    if ((entities.flags(bp) & 1) != 0) {
        select_add(bp, false, true, player);
        return true;
    }
    bool r = false;
    int32_t id = bp;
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
            if (entities.int32(id, 0x4a) != player) {
                if (head_owner != player) {
                    deselect(selection.portrait);
                    select_add(id, true, false, player);
                    r = true;
                }
            } else {
                if (head_owner != player) deselect(selection.portrait);
                select_add(id, false, false, player);
                r = true;
            }
        }
        id = nx;
    }
    return r;
}

void MovementWorld::process_network_orders() {
    if (!network_orders) return;
    for (const auto& order : network_orders->take_due_orders()) {
        post(order.entity, order.message, order.argument, order.value);
    }
}

Cell MovementWorld::boarding_goal(Cell anchor) const {
    int32_t x = anchor.x, y = anchor.y;
    const Cell candidates[4] = { anchor, {x, y + 1}, {x + 1, y + 1}, {x + 1, y} };
    for (const Cell& c : candidates) {
        if (terrain_class(c.x, c.y) == 1) return c;
    }
    return anchor;
}

void MovementWorld::advance_target_marker() {
    if (target_marker_timer >= 1 && target_marker_timer <= 20) {
        target_marker_timer -= 1;
    } else {
        target_marker = 0;
        target_marker_timer = 0;
    }
}

void MovementWorld::order_move(int32_t e, Cell cell) {
    post(e, 0, 0, cell.y * 128 + cell.x);
}

bool MovementWorld::ground_order(Cell cell, int32_t player, int32_t hit_entity) {
    if (cell.x >= width || cell.y >= height) return false;
    if (selection.portrait <= 0x800) {
        int32_t h = selection.head;
        int32_t hc = entities.category(h);
        if (!((hc == 1 || hc == 2) && entities.int32(h, 0x4a) == player)) return false;
    }
    for (int32_t e : selected_entities()) {
        if (entities.category(e) == 1 && entities.int32(e, 0x17e) != 0) {
            post(e, 0xaa, 0, 0);
        }
    }
    ground_click_core(cell.x, cell.y, hit_entity);
    return true;
}

bool MovementWorld::is_special_order_scenery(Cell cell) const {
    int32_t s = scenery(cell.index());
    return (s >= 0 && s < 9) || (s >= 0xfc && s < 0xff);
}

bool MovementWorld::allied_with_local(int32_t e) const {
    int32_t side = entities.int32(e, 0x4a);
    if (side <= 0 || side >= PlayerTable::kCount) return false;
    return (players.int32(side, 0x2a6) & (1 << ((local_player - 1) & 31))) != 0;
}

// 0x40be80
void MovementWorld::ground_click_core(int32_t click_x, int32_t click_y, int32_t hit) {
    int32_t x = click_x, y = click_y;
    int32_t local = local_player, head = selection.head;
    int32_t s = scenery(y * 128 + x);
    int32_t order = (s >= 0 && s < 9) ? 0x0b : ((s >= 0xfc && s < 0xff) ? 0xf1 : 0);
    int32_t target = 0;
    std::optional<int32_t> anchor;
    if (formation_modifier) {
        order = 0x82;
        float best = 9999.0f;
        int32_t nearest = 0;
        for (int32_t e : selected_entities()) {
            int32_t dx = entities.x(e) - x, dy = entities.y(e) - y;
            double d = std::abs(std::sqrt(static_cast<double>(dx * dx + dy * dy)));
            if (d < static_cast<double>(best)) {
                best = static_cast<float>(d);
                nearest = e;
            }
        }
        anchor = nearest;
    }
    auto weapon_check = [&]() {
        order = (selection.portrait < 0x800 && weapon_class(head) == 0xd) ? 0 : 1;
    };
    auto skills = [&](int32_t e) {
        return unit_build_skill(e) >= 0 || unit_tech_skill(e) >= 0;
    };
    int32_t hit_owner = entities.int32(hit, 0x4a);
    if (hit != 0 && hit_owner != local) {
        switch (entities.category(hit)) {
        case 1: {
            order = 0;
            int32_t m = entities.mode(hit);
            if (m == 6 || m == 7 || allied_with_local(hit) || (entities.int32(hit, 0x14e) & 0x200) != 0) break;
            if (hit_owner == 0xb) {
                int32_t f = entity_faction(hit), lf = players.int32(local, 0x2a);
                if (f == lf || (lf == 4 && f == 3)) break;
            } else if (hit_owner > 8) {
                break;
            }
            target = tower_redirect(head, hit);
            weapon_check();
            break;
        }
        case 2:
            target = hit;
            order = 0;
            if (entities.int32(hit, 0xca) <= 0) {
                int32_t f1 = entity_faction(hit), f2 = entity_faction(head);
                if (!(f1 == f2 || (f2 == 4 && entities.type(hit) == 0x67))) break;
                if (selection.portrait >= 0x800) break;
                if (skills(head)) order = 0x22;
            } else if (hit_owner == 0) {
                if (entities.int32(hit, 0xc6) != 0 || entities.category(head) == 2 || (entities.flags(hit) & 0x200002) != 0) break;
                order = 0xa;
            } else {
                weapon_check();
            }
            break;
        case 3:
            order = 0;
            if (damage_stage(hit) == 0) break;
            if (building_admits(hit, x, y) && tables.executable.int32(0x4ca5c8 + 110 * entities.type(hit)) != 2) break;
            target = hit;
            weapon_check();
            break;
        case 6: {
            order = 0;
            int32_t t = entities.type(hit);
            if (!((t == 0x1d || t == 0x1e || t == 0x12) && hit_owner < 8)) break;
            target = hit;
            weapon_check();
            break;
        }
        default: break;
        }
    } else if (hit != 0) {
        switch (entities.category(hit)) {
        case 2: {
            order = 0;
            int32_t f = entities.flags(hit);
            if (entities.int32(hit, 0xca) == 0 || (f & 2) != 0 || (hit_owner != 0 && hit_owner != local) || (f & 0x200000) != 0) break;
            order = 0xa;
            target = hit;
            break;
        }
        case 3: {
            order = 0;
            int32_t t = entities.type(hit), d = 0x4ca5c8 + 110 * t;
            if (!under_construction(hit) && damage_stage(hit) == 0) {
                x = entities.x(hit) + tables.executable.int32(d + 0x10) / 2;
                y = entities.y(hit) + tables.executable.int32(d + 0xc) / 2;
            }
            int32_t ho = entities.int32(head, 0x4a);
            if (!(hit_owner <= 8 && ho == hit_owner)) {
                if (hit_owner < 0 || hit_owner >= PlayerTable::kCount) break;
                if ((players.int32(hit_owner, 0x2a6) & (1 << ((ho - 1) & 31))) == 0) break;
            }
            int32_t hp = entities.int32(hit, 0xca);
            if (hp <= 0 || tables.executable.int32(d + 4) <= hp) break;
            if (building_admits(hit, click_x, click_y)) break;
            if (selection.portrait >= 0x800) break;
            if (skills(head)) order = 0x22;
            break;
        }
        default: break;
        }
    }
    dispatch_selection(order, target, x, y, anchor);
}

// 0x40c5c0
void MovementWorld::dispatch_selection(int32_t order, int32_t target, int32_t x, int32_t y, std::optional<int32_t> anchor) {
    auto list = selected_entities();
    int32_t head = selection.head, local = local_player;
    if ((entities.flags(head) & 0x10000) == 0 && entities.int32(head, 0x4a) == local) {
        if (target == 0) ground_marker = Cell(x, y);
        else { target_marker = target; target_marker_timer = 20; }
    }
    auto in_skip_set = [](int32_t o) {
        return (o >= 0x11 && o <= 0x21) || o == 0x73 || o == 0x22 ||
               (o >= 0xb0 && o <= 0xd7) || (o >= 0x4d && o <= 0x62);
    };
    auto skipped_for_list = [&](int32_t e) {
        int32_t o = entities.mode(e);
        return entities.category(e) == 1 &&
               (o == 0x66 || (entities.int32(e, 0x48) & 4) != 0 || (entities.int32(e, 0x14e) & 0x200) != 0 || in_skip_set(o));
    };
    int32_t prev = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        int32_t e = list[i];
        if (skipped_for_list(e)) continue;
        int32_t o = entities.mode(e);
        int32_t next = (i + 1 < list.size()) ? list[i + 1] : 0;
        if (next != 0) {
            if (o != 0xad) post(e, 0x8f, prev, next);
        } else if (prev != 0 && o != 0xad) {
            post(e, 0x8f, prev, 0);
        }
        prev = e;
    }
    int32_t dx = 0, dy = 0;
    for (int32_t e : list) {
        int32_t c = entities.category(e);
        if (c == 1 && in_skip_set(entities.mode(e))) continue;
        int32_t msg = order, tgt = target;
        if (order == 1) {
            if (space_key_4c61a4 != 0) msg = 2;
            if (tgt != 0 && !can_engage(e, tgt, true)) { msg = 0; tgt = 0; }
        }
        if (entities.int32(e, 0x4a) != local && (entities.flags(e) & 0x400) == 0) continue;
        if (anchor) {
            dx = entities.x(e) - entities.x(*anchor);
            dy = entities.y(e) - entities.y(*anchor);
        }
        if (y + dy >= 0x80) dy = 0x7f - y;
        if (y + dy < 0) dy = -y;
        if (x + dx < 0) dx = -x;
        if (x + dx >= 0x80) dx = 0x7f - x;
        int32_t index = ((y + dy) << 7) + dx + x;
        if (c == 1) {
            int32_t m = entities.mode(e);
            if (!(m == 0x66 || (entities.int32(e, 0x48) & 4) != 0 || (entities.int32(e, 0x14e) & 0x200) != 0 || m == 0xad)) {
                post(e, msg, tgt & 0xffff, index);
            }
            if (entities.int32(e, 0x86) != 0 && entities.mode(e) != 0xad) post(e, 0x8c, 0, 0);
        } else if (c == 2) {
            if (entities.int32(e, 0xca) == 0 || entities.mode(e) == 0xad) continue;
            post(e, msg, tgt & 0xffff, index);
            if (entities.int32(e, 0x86) != 0) post(e, 0x8c, 0, 0);
        }
    }
    for (int32_t e : selected_entities()) {
        if (entities.mode(e) != 0xad) post(e, 0x8b, 0, 0);
    }
}

// ===== TargetedOrders =====

bool MovementWorld::placement_target_click_blocked() const {
    return static_cast<uint32_t>(command_bar.targeting_placement) != 0 &&
           command_bar.placement_preview_color == 0x0a;
}

std::optional<Cell> MovementWorld::prepare_line_target(int32_t screen_x, int32_t screen_y,
                                                       int32_t start_x, int32_t start_y,
                                                       Cell start_camera) {
    auto axis = [](int32_t screen, int32_t origin) -> int32_t {
        return (static_cast<int32_t>(static_cast<int16_t>(screen)) - origin) / 24;
    };
    int32_t camera_x = camera_cell.x;
    int32_t camera_y = camera_cell.y;
    int32_t packed = wrap_add(wrap_mul(wrap_add(axis(screen_y, 25), camera_y), 128),
                              wrap_add(axis(screen_x, 8), camera_x));
    entities.set_int32(selection.head, 0x182, packed);
    int32_t end_x = packed % 128, end_y = packed / 128;
    int32_t x = wrap_add(wrap_sub(axis(start_x, 8), wrap_sub(camera_x, static_cast<int32_t>(static_cast<int16_t>(start_camera.x)))), camera_x);
    int32_t y = wrap_add(wrap_sub(axis(start_y, 25), wrap_sub(camera_y, static_cast<int32_t>(static_cast<int16_t>(start_camera.y)))), camera_y);
    if (end_y != y) {
        if (end_x != x) return std::nullopt;
        if (occupant(4, end_x, end_y) != 0 || occupant(5, end_x, end_y) != 0) return std::nullopt;
    }
    while ((occupants[static_cast<size_t>(wrap_add(wrap_mul(y, 128), x))] & 0xffff) != 0) {
        if (x == end_x) {
            if (y == end_y) break;
            y = wrap_add(y, y < end_y ? 1 : -1);
        } else if (y == end_y) {
            x = wrap_add(x, x < end_x ? 1 : -1);
        }
    }
    return Cell(x, y);
}

Cell MovementWorld::construction_target_cell(Cell cell) const {
    int32_t x = static_cast<int32_t>(static_cast<int16_t>(cell.x));
    int32_t y = static_cast<int32_t>(static_cast<int16_t>(cell.y));
    int32_t descriptor = 0x4ca5c8 + 110 * static_cast<int32_t>(command_bar.placement_type);
    if (tables.executable.int32(descriptor) == 1) {
        return Cell(std::max<int32_t>(1, std::min<int32_t>(126, x)),
                    std::max<int32_t>(2, std::min<int32_t>(189, y)));
    }
    int32_t half_width = tables.executable.int32(descriptor + 16) / 2;
    int32_t half_height = tables.executable.int32(descriptor + 12) / 2;
    int32_t bounded_x = std::max(half_width, std::min(wrap_sub(127, half_width), x));
    int32_t bounded_y = std::max(wrap_add(half_height, 1), std::min(wrap_sub(190, half_height), y));
    return Cell(static_cast<int16_t>(bounded_x), static_cast<int16_t>(bounded_y));
}

Cell MovementWorld::prepare_construction_target(Cell cell) {
    if ((possession_marker & 0xffff) != 20) return cell;
    Cell adjusted = construction_target_cell(cell);
    int32_t current = selection.head;
    while (current != 0) {
        if (entities.category(current) == 1 && entities.int32(current, 0x17e) != 0) {
            post(current, 0xaa, 0, 0, !network_orders.has_value());
        }
        current = entities.int32(current, 0x86);
    }
    return adjusted;
}

bool MovementWorld::finish_command_target_click() {
    if (command_bar.targeting_placement == 1 || command_bar.targeting_line == 1) {
        command_bar.targeting_placement = 0;
        command_bar.targeting_line = 0;
    }
    if ((possession_marker & 0xffff) == 15) return true;
    possession_marker &= ~0xffff;
    hud_order_mode = 0;
    return false;
}

void MovementWorld::command_target_click(Cell cell, int32_t screen_x, int32_t screen_y,
                                         int32_t sprite_hit, bool modifier) {
    if ((possession_marker & 0xffff) == 7) {
        int32_t direction = exploration_direction(screen_x, screen_y);
        int32_t current = selection.head;
        while (current != 0) {
            post(current, 0xe5, direction, 5);
            current = entities.int32(current, 0x86);
        }
        possession_marker &= ~0xffff;
        hud_order_mode = 0;
        return;
    }
    targeted_order(cell, hud_order_mode, screen_x, screen_y, sprite_hit, modifier);
}

void MovementWorld::targeted_order(Cell cell, int32_t message, int32_t screen_x, int32_t screen_y,
                                   int32_t sprite_hit, bool modifier) {
    int32_t target = 0;
    int32_t anchor = 0;
    switch (message) {
    case 1:
    case 5:
        target = targeted_attack_target(sprite_hit);
        if (modifier) message += 1;
        break;
    case 0x22: {
        auto repair_target = targeted_repair_target(cell);
        if (!repair_target) return;
        target = *repair_target;
        break;
    }
    case 0x72:
    case 0xdf:
        target = occupant(1, cell.x, cell.y) & 0xffff;
        if (target == 0) { message = 0; possession_marker = 0; }
        break;
    case 0xe0:
        target = occupant(1, cell.x, cell.y) & 0xffff;
        if (entities.type(target) != 0) { message = 0; possession_marker = 0; }
        break;
    case 0x82: {
        int32_t current = selection.head & 0xffff;
        while (current != 0) {
            if ((entities.flags(current) & 8) != 0) { anchor = current; break; }
            current = entities.int16(current, 0x86) & 0xffff;
        }
        break;
    }
    case 0xae: {
        int32_t range_entity = selection.head;
        if (selection.portrait != range_entity) {
            float nearest = 10000.0f;
            int32_t current = range_entity;
            while (current != 0) {
                int32_t dx = entities.x(current) - static_cast<int32_t>(static_cast<int16_t>(cell.x));
                int32_t dy = entities.y(current) - static_cast<int32_t>(static_cast<int16_t>(cell.y));
                int32_t squared = wrap_add(wrap_mul(dx, dx), wrap_mul(dy, dy));
                double distance = std::sqrt(static_cast<double>(squared));
                if (distance < static_cast<double>(nearest)) {
                    range_entity = current;
                    nearest = static_cast<float>(distance);
                }
                current = entities.int32(current, 0x86);
            }
            anchor = range_entity;
            range_entity = 0;
        }
        int32_t x = static_cast<int16_t>(camera_cell.x + static_cast<int32_t>(static_cast<int16_t>(screen_x)) / 24);
        int32_t y = static_cast<int16_t>(camera_cell.y + static_cast<int32_t>(static_cast<int16_t>(screen_y)) / 24);
        if (spell_range(range_entity, Cell(x, y), 16) == 0) {
            possession_marker = 0;
            return;
        }
        break;
    }
    default: break;
    }
    dispatch_targeted_order(cell, message, target, anchor);
}

int32_t MovementWorld::exploration_direction(int32_t screen_x, int32_t screen_y) const {
    int32_t dx = entities.x(selection.head) + (8 - static_cast<int32_t>(static_cast<int16_t>(screen_x))) / 24 - camera_cell.x;
    int32_t dy = entities.y(selection.head) + (25 - static_cast<int32_t>(static_cast<int16_t>(screen_y))) / 24 - camera_cell.y;
    if (dx == 0) return dy < 0 ? 4 : 0;
    if (dx < 0) {
        if (dy == 0) return 2;
        return dy > 0 ? 1 : 3;
    }
    if (dy == 0) return 6;
    return dy > 0 ? 7 : 5;
}

std::optional<int32_t> MovementWorld::targeted_repair_target(Cell cell) const {
    int32_t target = occupant(0xb, cell.x, cell.y) & 0xffff;
    if (target == 0) {
        target = occupant(3, cell.x, cell.y) & 0xffff;
        if (target == 0) return std::nullopt;
        int32_t maximum = tables.executable.int32(0x4ca5cc + 110 * entities.type(target));
        if (entities.int32(target, 0xca) == maximum) return std::nullopt;
    } else {
        int32_t descriptor = 0x4bc586 + 184 * entities.type(target);
        if ((tables.executable.byte(descriptor) & 4) == 0) return std::nullopt;
        if (entity_value(target) == entities.int32(target, 0xca)) return std::nullopt;
    }
    int32_t target_faction = entity_faction(target);
    int32_t head_faction = entity_faction(selection.head);
    if (target_faction != head_faction && !(head_faction == 4 && entities.type(target) == 0x67)) return std::nullopt;
    if (under_construction(target)) return std::nullopt;
    return target;
}

int32_t MovementWorld::targeted_attack_target(int32_t sprite_hit) const {
    int32_t hit = sprite_hit & 0xffff;
    if (entities.category(hit) == 3 && entities.type(hit) == 0x28) {
        return tower_redirect(selection.head, 0);
    }
    return tower_redirect(selection.head, hit);
}

static bool targeted_order_busy(int32_t mode) {
    return (mode >= 0x11 && mode <= 0x21) || mode == 0x73 || mode == 0x22 ||
           (mode >= 0xb0 && mode <= 0xd7) || (mode >= 0x4d && mode <= 0x62);
}

void MovementWorld::dispatch_targeted_order(Cell cell, int32_t message, int32_t target, int32_t anchor) {
    int32_t head = selection.head;
    if ((entities.flags(head) & 0x10000) == 0 && entities.int32(head, 0x4a) == local_player) {
        if (target != 0 && entities.int32(target, 0x4a) != local_player) {
            target_marker = target;
            target_marker_timer = 20;
        } else {
            ground_marker = cell;
        }
    }
    int32_t current = selection.head;
    int32_t previous = 0;
    while (current != 0) {
        int32_t mode = entities.mode(current);
        bool skip = entities.category(current) == 1 &&
                    (mode == 0x66 || mode == 0x64 || (entities.int32(current, 0x48) & 4) != 0 ||
                     (entities.int32(current, 0x14e) & 0x200) != 0 || targeted_order_busy(mode));
        if (!skip) {
            int32_t next = entities.int32(current, 0x86);
            if (mode != 0xad && (next != 0 || previous != 0)) {
                post(current, 0x8f, previous, next);
            }
            previous = current;
        }
        current = entities.int32(current, 0x86);
    }
    int32_t dx = 0, dy = 0;
    current = selection.head;
    while (current != 0) {
        int32_t category = entities.category(current);
        if (!(category == 1 && targeted_order_busy(entities.mode(current))) &&
            (entities.int32(current, 0x4a) == local_player || (entities.flags(current) & 0x400) != 0)) {
            if (anchor != 0) {
                dx = entities.x(current) - entities.x(anchor);
                dy = entities.y(current) - entities.y(anchor);
            }
            if (cell.y + dy >= 128) dy = 127 - cell.y;
            if (cell.y + dy < 0) dy = -cell.y;
            if (cell.x + dx < 0) dx = -cell.x;
            if (cell.x + dx >= 128) dx = 127 - cell.x;
            post(current, 0xf6, cell.x, cell.y);
            int32_t packed = wrap_add(wrap_mul(wrap_add(cell.y, dy), 128), wrap_add(cell.x, dx));
            if (category == 1) {
                int32_t mode = entities.mode(current);
                bool special = (message >= 0x23 && message <= 0x41);
                bool ordinary = mode != 0x66 && mode != 0xad &&
                                (entities.int32(current, 0x48) & 4) == 0 &&
                                (entities.int32(current, 0x14e) & 0x200) == 0 && !special;
                if (ordinary) {
                    post(current, message, target & 0xffff, packed);
                } else if (special && mode != 0xad && (entities.flags(current) & 0x1000000) != 0) {
                    post(current, message, target & 0xffff, packed);
                    set_flag(current, 0x56, 0x1000000, false);
                }
                if (entities.int32(current, 0x86) != 0 && entities.mode(current) != 0xad) {
                    post(current, 0x8c, 0, 0);
                }
            } else if (category == 2 && entities.mode(current) != 0xad) {
                post(current, message, target & 0xffff, packed);
                if (entities.int32(current, 0x86) != 0 && entities.mode(current) != 0xad) {
                    post(current, 0x8c, 0, 0);
                }
            }
        }
        current = entities.int32(current, 0x86);
    }
    current = selection.head;
    while (current != 0) {
        if (entities.mode(current) != 0xad) post(current, 0x8b, 0, 0);
        current = entities.int32(current, 0x86);
    }
}

// ===== SubmenuOrders =====

int32_t MovementWorld::building_action_icon_frame(int32_t command) const {
    int32_t first = wrap_sub(command, 0x12);
    if (command <= 0x68 && static_cast<uint32_t>(first) <= 0x3a) {
        uint8_t branch = tables.executable.byte(0x47b20c + first);
        if (branch < 18) {
            static constexpr int32_t kMap[18] = {0,1,2,3,4,6,5,7,8,13,12,11,10,14,9,17,16,15};
            return kMap[branch];
        }
    }
    int32_t linear = wrap_sub(command, 0x68);
    if (linear <= 0x26) return wrap_add(linear, 0x12);
    int32_t second = wrap_sub(command, 0x8e);
    if (second <= 6 && static_cast<uint32_t>(wrap_sub(second, 1)) <= 5) return second + 0x26;
    int32_t third = wrap_sub(command, 0x95);
    if (static_cast<uint32_t>(third) <= 11) {
        static constexpr int32_t kMap3[12] = {0x22,0x23,0x24,0x2e,0x2f,0x30,0x31,0x32,0x33,0x34,0x35,0x36};
        return kMap3[third];
    }
    return second;
}

int32_t MovementWorld::building_action_restrictions(int32_t side, int32_t command) const {
    if (!order_costs_enforced) return 0;
    uint32_t index = static_cast<uint32_t>(command) - 3u;
    if (index > 0x60u) return 0;
    uint8_t branch = tables.executable.byte(0x45468c + static_cast<int32_t>(index));
    if (branch >= 17) return 0;
    static constexpr int32_t kCosts[17] = {150,500,800,200,500,700,200,500,1000,100,200,300,5000,5000,5000,500,5000};
    int32_t mask = players.int32(side, 0x2f2) < kCosts[branch] ? 0x20000000 : 0;
    if ((branch == 12 || branch == 13 || branch == 14 || branch == 16) && players.int32(side, 0x326) < 5000) {
        mask |= 0x10000000;
    }
    if (branch == 13 || branch == 14) {
        int32_t bit = (branch == 13) ? 0x10000 : 0x20000;
        if ((players.int32(side, 0x32a) & bit) == 0) mask |= 0x400000;
    }
    return mask;
}

int32_t MovementWorld::special_build_restrictions(int32_t side, int32_t index_in, int32_t worker) const {
    if (!order_costs_enforced || side == 0) return 0;
    uint32_t index = static_cast<uint32_t>(index_in);
    uint32_t address = 0x4c3d08u + index * 16u;
    int32_t cost = tables.executable.int32(static_cast<int32_t>(address));
    int32_t resources = players.int32(side, 0x2f2);
    int32_t mask = cost > resources ? 0x20000000 : 0;
    if (index > 8u) return mask;
    int32_t requirement = 0, failure = 0;
    switch (index) {
    case 0: case 3: requirement = 1; failure = 0x400000; break;
    case 1: case 4: requirement = 2; failure = 0x800000; break;
    case 2: requirement = 3; failure = 0x8000000; break;
    case 5: requirement = 3; failure = 0x4000000; break;
    case 6: requirement = 2; failure = 0x2000000; break;
    case 7: requirement = 1; failure = 0x1000000; break;
    default: {
        int32_t faction = players.int32(side, 0x2a);
        requirement = (faction == 1) ? 3 : 2;
        failure = (faction == 1) ? 0x4000000 : 0x2000000;
        break;
    }
    }
    int32_t skill = (index <= 4u) ? unit_build_skill(worker) : unit_tech_skill(worker);
    if (skill < requirement) mask |= failure;
    return mask;
}

void MovementWorld::execute_spell_submenu(int32_t index_in) {
    hud_word_4c94bc = 8;
    uint32_t index = static_cast<uint32_t>(index_in);
    if (index > 8u) return;
    static constexpr int32_t kOrders[9] = {0x58,0x56,0x57,0x50,0x51,0x53,0x54,0x55,0x52};
    hud_order_mode = kOrders[index];
    possession_marker = (index == 3u || index == 4u) ? 0x18 : 0x19;
    if (on_sound_cue) on_sound_cue(SoundPlayCue{static_cast<int32_t>(0x800200fe), false});
}

void MovementWorld::execute_build_submenu(int32_t index_in, int32_t entity) {
    hud_word_4c94bc = 8;
    uint32_t index = static_cast<uint32_t>(index_in);
    if (index > 51u) return;
    static constexpr int32_t kOrders[52] = {
        0xb0,0xb1,0xb5,0xb7,0xb3,0xb9,0xb4,0xee,0xef,0x62,0x61,
        0xba,0xbb,0xbf,0xc1,0xbd,0xc4,0xbe,0xc3,0x59,0x5a,0x5b,0x5c,
        0xc5,0xc6,0xc8,0xc9,0xca,0xcb,0xcc,0xcd,0xce,0x5d,0x5e,0x5f,
        0x60,0xcf,0xd0,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xe8,0xe7,0xe6,
        0xe9,0xea,0xeb,0xed,0xec
    };
    hud_order_mode = kOrders[index];
    if (index == 35u) {
        post(entity, 0x60, local_player, 0, true);
    } else {
        if ((index >= 7u && index <= 10u) || index == 19u || index == 21u || (index >= 49u && index <= 51u)) {
            possession_marker = 0x19;
        } else if (index == 20u || index == 22u || index == 32u || index == 33u || index == 44u || (index >= 46u && index <= 48u)) {
            possession_marker = 0x15;
        } else if (index == 34u) {
            possession_marker = 0x17;
        } else if (index == 45u) {
            possession_marker = 0x16;
        } else {
            possession_marker = 0x14;
        }
    }
    if (on_sound_cue) on_sound_cue(SoundPlayCue{static_cast<int32_t>(0x800200fe), false});
}

// ===== AbilitySubmenu =====

int32_t MovementWorld::selected_ability_caster(int32_t requested_index, int32_t entity) const {
    int32_t index = requested_index;
    const ExecutableImage& image = tables.executable;
    if (index == -1) {
        int32_t scan = 0;
        while (true) {
            int32_t mode = image.int32(0x4c9658 + 36 * scan);
            if (mode == hud_order_mode) { index = scan; break; }
            if (mode == 0x41) break;
            scan += 1;
        }
    }
    int32_t mana = 0;
    if (selection.portrait == 0x801) {
        int32_t current = selection.head;
        while (current != 0) {
            mana = wrap_add(mana, entities.int32(current, 0xe6));
            current = entities.int32(current, 0x86);
        }
    } else {
        mana = entities.int32(entity, 0xe6);
    }
    int32_t cost = image.int32(0x4c9664 + 36 * index);
    if (index == 21) {
        int32_t count = 0;
        int32_t current = selection.head;
        while (current != 0) {
            int32_t next = entities.int32(current, 0x86);
            int32_t last = cargo_slot_count(current);
            if (last >= 0) {
                for (int32_t slot = 0; slot <= last; ++slot) {
                    if (entities.int32(current, 0xba + 4 * slot) != 0) count = wrap_add(count, 1);
                }
            }
            current = next;
        }
        cost = wrap_mul(cost, count);
    }
    int32_t owner = entities.int32(entity, 0x4a);
    if (owner != 0 && (static_cast<uint32_t>(players.int32(owner, 0x32e)) & 0x80000000u) != 0) {
        cost /= 2;
    }
    return mana >= cost ? entity : 0;
}

void MovementWorld::execute_ability_submenu(int32_t index, int32_t entity) {
    hud_order_mode = 0;
    possession_marker = 0;
    hud_word_4c94bc = 4;
    int32_t owner = entities.int32(entity, 0x4a);
    if (owner != 0) {
        if ((players.int32(owner, 0x32e) & 0x30000000) != 0) return;
        if ((players.int32(owner, 0x32e) & 0x80) != 0 && cargo_resource_value(entity) > 0) return;
    }
    if (selected_ability_caster(index, entity) != 0) {
        set_flag(entity, 0x56, 0x1000000, true);
        dispatch_selected_ability(entity, index);
    } else {
        if (on_movement_notice) on_movement_notice(0x800003ec, 160);
        if (on_sound_cue) on_sound_cue(SoundPlayCue{static_cast<int32_t>(0x800203dc), false});
    }
}

void MovementWorld::dispatch_selected_ability(int32_t entity, int32_t index) {
    int32_t base = 0x4c9658 + 36 * index;
    int32_t mode = tables.executable.int32(base);
    bool immediate_ability = tables.executable.int32(base + 8) != 0;
    int32_t packed = wrap_add(wrap_mul(entities.int16(entity, 0x50), 128), entities.int16(entity, 0x4e));
    possession_marker = (possession_marker & ~0xffff) | (immediate_ability ? 0 : 15);
    hud_order_mode = immediate_ability ? 0 : mode;
    int32_t current = selection.head;
    while (current != 0) {
        int32_t next = entities.int32(current, 0x86);
        int32_t previous = entities.int32(current, 0x82);
        post(current, 0xf2, next, previous, !network_orders.has_value());
        if ((tables.executable.int32(base + 24) != 0 || current == entity) && immediate_ability) {
            post(current, mode, 0, packed, !network_orders.has_value());
        }
        current = next;
    }
    post(entity, 0xf3, 0, 0, !network_orders.has_value());
    set_flag(entity, 0x56, 4, false);
}

void MovementWorld::click_ability_submenu(int32_t index, int32_t column, int32_t row) {
    int32_t head = selection.head;
    if ((entities.int16(head, 0x48) & 0x14) != 0) return;
    int32_t owner = entities.int32(head, 0x4a);
    if (owner != 0 && (players.int32(owner, 0x32e) & 0x30000000) != 0) return;
    execute_ability_submenu(index, static_cast<uint16_t>(command_bar.spell_entity));
    int32_t x = 507 + 30 * column, y = 98 + 32 * row;
    command_bar.panel_counters = {x, y, x + 22, y + 22};
    clear_selection_mark();
    int32_t current = selection.head;
    while (current != 0) {
        set_flag(current, 0x56, 4, false);
        current = entities.int32(current, 0x86);
    }
}

std::vector<int32_t> MovementWorld::ability_submenu_indices() const {
    int32_t role = unit_race(selection.head);
    int32_t skill = 6;
    int32_t current = selection.head;
    while (current != 0) {
        skill = std::min(skill, entities.int32(current, 0x11e));
        if (unit_race(current) != role) skill = 0;
        current = entities.int32(current, 0x86);
    }
    int32_t base = 0x4c63a8 + 76 * role;
    int32_t index = tables.executable.int32(base + 24);
    if (skill < 1) return {};
    std::vector<int32_t> result;
    for (int32_t level = 0; level < skill; ++level) {
        int32_t count = tables.executable.int32(base + 4 * level);
        if (count > 0) {
            for (int32_t k = 0; k < count; ++k) {
                if (index == 24) index += 1;
                result.push_back(index);
                index += 1;
            }
        }
    }
    return result;
}

std::vector<int32_t> MovementWorld::refresh_ability_submenu_records() {
    auto indices = ability_submenu_indices();
    for (size_t slot = 0; slot < command_bar.panel_records.size(); ++slot) {
        bool used = slot < indices.size();
        command_bar.panel_records[slot].kind = used ? 5 : 0;
        command_bar.panel_records[slot].index = used ? indices[slot] : 0;
        command_bar.panel_records[slot].restrictions = used ? indices[slot] : 0;
    }
    command_bar.panel = command_bar.previous_panel;
    return indices;
}

// ===== ConstructionSubmenu =====

std::optional<SubmenuClickFields> MovementWorld::submenu_click_fields(int32_t slot) const {
    if (slot >= 0 && slot < static_cast<int32_t>(command_bar.panel_records.size())) {
        const auto& r = command_bar.panel_records[static_cast<size_t>(slot)];
        return SubmenuClickFields{r.kind, r.index, r.restrictions};
    }
    if (slot == 27) {
        return SubmenuClickFields{
            tables.executable.byte(0x4c5e57),
            selection.head,
            tables.executable.int32(0x4c5e5c)
        };
    }
    if (slot == 28) {
        return SubmenuClickFields{
            0, 0,
            static_cast<int32_t>(static_cast<uint32_t>(mission_flag_5e6c) << 24)
        };
    }
    return std::nullopt;
}

std::optional<SubmenuHit> MovementWorld::construction_submenu_hit(int32_t x_in, int32_t y_in) {
    int32_t x = static_cast<int16_t>(x_in), y = static_cast<int16_t>(y_in);
    if (x < 505 || x > 652 || y < 96 || y > 315) return std::nullopt;
    int32_t dx = x - 505, dy = y - 96;
    if (dx % 30 > 27 || dy % 32 > 27) return std::nullopt;
    int32_t col = dx / 30, row = dy / 32;
    return SubmenuHit{col + 4 * row, col, row};
}

void MovementWorld::click_construction_submenu(const ConstructionSubmenuEntry& entry, int32_t column, int32_t row) {
    if ((static_cast<uint32_t>(entry.restrictions) & 0xf0000000u) != 0) {
        if (entities.int32(selection.head, 0x4a) == local_player) {
            for (int32_t bit = 0; bit < 4; ++bit) {
                if ((static_cast<uint32_t>(entry.restrictions) & (0x10000000u << bit)) != 0) {
                    if (on_movement_notice) on_movement_notice(static_cast<uint32_t>(0x800003ba + bit), 160);
                }
            }
        }
        return;
    }
    if (entry.restrictions == 0) {
        if (entry.kind == 2) {
            execute_spell_submenu(entry.index);
            if (hud_order_mode == 0x56 || hud_order_mode == 0x57 || hud_order_mode == 0x58) {
                command_bar.targeting_line = 1;
            } else {
                command_bar.targeting_placement = 1;
            }
        } else if (entry.kind == 3) {
            execute_build_submenu(entry.index, selection.head);
            command_bar.placement_type = static_cast<uint8_t>(wrap_add(hud_order_mode, 0x50));
            if (hud_order_mode != 0x60) command_bar.targeting_placement = 1;
        }
    }
    if (static_cast<uint8_t>(entry.kind) >= 2) {
        int32_t x = 507 + 30 * column, y = 98 + 32 * row;
        command_bar.panel_counters = {x, y, x + 22, y + 22};
    }
    clear_selection_mark();
    int32_t current = selection.head;
    while (current != 0) {
        set_flag(current, 0x56, 4, false);
        current = entities.int32(current, 0x86);
    }
}

int32_t MovementWorld::construction_submenu_restrictions(int32_t entity, int32_t index, int32_t kind) const {
    if (!order_costs_enforced) return 0;
    int32_t owner = entities.int32(entity, 0x4a);
    if (kind == 3) {
        return building_build_restrictions(owner, tables.executable.int32(0x4c6920 + 4 * index), entity);
    }
    if (kind == 2) {
        return special_build_restrictions(owner, tables.executable.int32(0x4c69f0 + 4 * index), entity);
    }
    return 0;
}

std::vector<std::pair<ConstructionSubmenuEntry, bool>> MovementWorld::construction_submenu_candidates(int32_t entity) const {
    int32_t faction = entity_faction(entity);
    if (faction < 1 || faction > 4) return {};
    static constexpr int32_t kStarts[4] = {0, 11, 23, 36};
    static constexpr int32_t kEnds[4] = {11, 23, 36, 52};
    std::vector<std::pair<ConstructionSubmenuEntry, bool>> entries;
    for (int32_t kind : {3, 2}) {
        int32_t start = (kind == 3) ? kStarts[faction - 1] : 0;
        int32_t end = (kind == 3) ? kEnds[faction - 1] : 9;
        for (int32_t index = start; index < end; ++index) {
            int32_t mask = construction_submenu_restrictions(entity, index, kind);
            bool promoting = (faction == 3 && kind == 3 && index == 35 && entities.mode(entity) == 0x60);
            if (faction == 3 && kind == 3 && index == 35 && entities.type(entity) != 0x3e) mask = -1;
            bool visible = ((mask & 0x0fffffff) == 0) || promoting;
            bool dimmed = (mask != 0) || promoting;
            entries.push_back({
                ConstructionSubmenuEntry{kind, index, mask, dimmed, (faction == 3 && kind == 2 && dimmed) ? 4 : 2},
                visible
            });
        }
    }
    return entries;
}

std::vector<ConstructionSubmenuEntry> MovementWorld::construction_submenu_entries(int32_t entity) const {
    std::vector<ConstructionSubmenuEntry> result;
    for (const auto& [entry, visible] : construction_submenu_candidates(entity)) {
        if (visible) result.push_back(entry);
    }
    return result;
}

std::vector<ConstructionSubmenuEntry> MovementWorld::refresh_construction_submenu_records(int32_t entity) {
    for (auto& r : command_bar.panel_records) r.kind = 0;
    std::vector<ConstructionSubmenuEntry> visible;
    int32_t faction = entity_faction(entity);
    for (const auto& [e, is_vis] : construction_submenu_candidates(entity)) {
        size_t slot = visible.size();
        command_bar.panel_records[slot].kind = static_cast<uint8_t>(e.kind);
        command_bar.panel_records[slot].index = e.index;
        command_bar.panel_records[slot].restrictions = e.restrictions;
        if (is_vis) visible.push_back(e);
        else if (faction != 4) command_bar.panel_records[slot] = SubmenuRecord{};
    }
    return visible;
}

void MovementWorld::click_submenu_record(int32_t slot, int32_t column, int32_t row) {
    auto record = submenu_click_fields(slot);
    if (!record) return;
    if (record->kind == 5 && (static_cast<uint32_t>(record->restrictions) & 0xf0000000u) == 0) {
        click_ability_submenu(record->index, column, row);
    } else {
        click_construction_submenu(
            ConstructionSubmenuEntry{record->kind, record->index, record->restrictions, false, 2},
            column, row);
    }
}

} // namespace ww2
