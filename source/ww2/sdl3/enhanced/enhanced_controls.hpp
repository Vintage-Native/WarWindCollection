#pragma once
#include "sdl3/engine.hpp"
#include "sdl3/enhanced/enhanced_ui.hpp"
#include "core/enhanced/catalog.hpp"
#include "sdl3/enhanced/enhanced_i18n.hpp"
#include "core/enhanced/enhanced_orders.hpp"
#include <cstdlib>

namespace ww2 {
// Optional input adapter. Classic handlers and simulation rules remain unchanged.
class EnhancedControls {
    WarWindEngine& e;
    bool enabled;
    int width;
    bool bottom_hud;
    bool hud_drag = false;
    bool minimap_target_pressed = false;
    bool menu_click = false;
    bool briefing_drag = false;  // dragging the briefing scrollbar's thumb
    int briefing_grab = 0;       // where in the thumb it was grabbed
    float wheel_lines = 0;       // wheel movement not yet a whole line
    bool right_pressed = false;
    EnhancedOrders orders;
    EnhancedUI::State state;
    int last_frame = -1;
    int last_group = -1;
    uint64_t last_group_time = 0;
    std::array<std::vector<std::pair<int, int>>, 10> groups;
    bool live() const {
        return enabled && e.screen == WarWindEngine::Screen::Mission && e.world &&
            e.active_overlay == WarWindEngine::Overlay::none() &&
            e.mission_modal == WarWindEngine::MissionModal::None &&
            e.mission_outcome == MovementWorld::MissionOutcome::Ongoing &&
            !e.credits_handler && !e.tutorial_handler && !e.options_handler &&
            !e.keyboard.input_block_a && !e.keyboard.dialog && !e.keyboard.chat_active;
    }
    bool mission_geometry() const {
        return enabled && e.screen == WarWindEngine::Screen::Mission && e.world &&
            e.active_overlay == WarWindEngine::Overlay::none() &&
            e.mission_modal == WarWindEngine::MissionModal::None &&
            e.mission_outcome == MovementWorld::MissionOutcome::Ongoing &&
            !e.credits_handler && !e.tutorial_handler && !e.options_handler;
    }
    bool map(int x, int y) const {
        if (x < 8 || x >= field_right() || y < 25) return false;
        if (bottom_hud && e.keyboard.hud_visible)
            return y < 480 && !EnhancedHud{width}.covers(x, y);
        return y < field_bottom();
    }
    int field_right() const {
        return e.keyboard.hud_visible && !bottom_hud ? width - 152 : width - 8;
    }
    int field_bottom() const {
        return bottom_hud ? EnhancedHud::bottom(e.keyboard.hud_visible) : 456;
    }
    void set_camera(Cell cell) {
        auto& world = *e.world;
        const int columns = (field_right() - 8 + 23) / 24;
        const int rows = (field_bottom() - 25 + 23) / 24;
        world.camera_cell = {std::clamp(cell.x, 0, std::max(0, world.width - columns)),
                             std::clamp(cell.y, 0, std::max(0, world.height - rows))};
        e.camera_x = world.camera_cell.x * 24;
        e.camera_y = world.camera_cell.y * 24;
    }
    int hit_at(int x, int y) const {
        if (width == 640 && !bottom_hud) return e.entity_at_screen(x, y);
        return EnhancedUI::battlefield_hit(e, x, y);
    }
    std::pair<int, int> ui_point(int x, int y) const {
        if (!mission_geometry()) return {x - (width - 640) / 2, y};
        if (bottom_hud) {
            if (e.keyboard.hud_visible) {
                if (auto point = EnhancedHud{width}.legacy_point(x, y)) return *point;
            }
            if (map(x, y)) return {std::min(x, 487), y};
            if (y >= field_bottom()) return {-1000, -1000};
            return {x, y};
        }
        return {e.keyboard.hud_visible && x >= width - 152 ? x - (width - 640) : x, y};
    }
    bool legacy_up(int x, int y, bool right) {
        if ((!bottom_hud && width == 640) || !live() || !map(x, y)) {
            auto point = ui_point(x, y);
            bool result = e.handle_mouse_up(point.first, point.second, right);
            e.mouse_pos = {x, y};
            return result;
        }
        // Translate extended-map targets into the existing 480px target viewport.
        int shift = x >= 488 ? ((x - 8) / 480) * 480 : 0;
        int camera = e.camera_x;
        e.camera_x += shift;
        if (e.drag_start) { e.drag_start->x -= shift; e.drag_start->cam_x += shift; }
        auto hits = e.drawn_hits;
        auto sprite_hits = e.world->sprite_hits;
        e.world->sprite_hits = {};
        for (auto& hit : e.drawn_hits) hit.x -= shift;
        orders.cancel_selected(*e.world);
        bool result = e.handle_mouse_up(x - shift, y, right);
        e.drawn_hits = std::move(hits);
        e.world->sprite_hits = sprite_hits;
        e.camera_x = camera;
        e.world->camera_cell = {camera / 24, e.camera_y / 24};
        e.mouse_pos = {x, y};
        return result;
    }
    void show_actions(int unit, int x, int y) {
        auto& w = *e.world;
        w.camera_cell = {e.camera_x / 24, e.camera_y / 24};
        if (w.open_command_ring_for_select(unit)) {
            w.possession_marker = 2;
            e.show_command_ring(unit);
            if (bottom_hud && e.keyboard.hud_visible) {
                state.action_page = 0;
                return;
            }
            int columns = std::min(8, static_cast<int>(e.command_menu_items.size()));
            int rows = (static_cast<int>(e.command_menu_items.size()) + 7) / 8;
            int left = std::clamp(x + 16, 8, std::max(8, field_right() - 8 - columns * 24));
            int top = std::clamp(y + 16, 25, std::max(25, field_bottom() - rows * 24));
            for (size_t i = 0; i < e.command_menu_items.size(); ++i) {
                e.command_menu_items[i].x = left + static_cast<int>(i % 8) * 24;
                e.command_menu_items[i].y = top + static_cast<int>(i / 8) * 24;
            }
        }
    }
    void arm_attack(bool ground = false) {
        cancel();
        e.armed_command = {WarWindEngine::ArmedCommandKind::Attack, 0};
        state.attack_ground = ground;
        e.world->hud_order_mode = 1;
        e.world->possession_marker = 11;
        e.status_bar_text = ground
            ? enhanced::tr("Attack Ground: select a tile") : enhanced::tr("Attack-move: select a destination or enemy");
    }
    bool attack_targeting() const {
        using Kind = WarWindEngine::ArmedCommandKind;
        return e.armed_command.kind == Kind::Attack;
    }
    void execute_menu_action(int id) {
        if (id == 1) {
            arm_attack();
            return;
        }
        e.execute_command_menu_bit(id);
        if (id == 19 && EnhancedUI::unload_targeting(e))
            e.status_bar_text = enhanced::tr("Left-click to unload here");
    }
    void activate_unit_action(int id) {
        auto& world = *e.world;
        if (id == 1) {
            execute_menu_action(id);
        } else {
            cancel();
            if (id != 0 || !state.group_move) orders.cancel_selected(world);
            const int head = world.selection.head;
            if (world.open_command_ring_for_select(head)) {
                e.show_command_ring(head);
                execute_menu_action(id);
                if (e.show_build_submenu || e.show_spell_submenu) state.action_page = 0;
            }
        }
    }
    void activate_submenu_icon(const WarWindEngine::SubmenuIcon& icon) {
        if (!icon.affordable) return;
        const int x = icon.x + 8, y = icon.y + 8;
        e.handle_mouse_down(x, y, false);
        e.handle_mouse_up(x, y, false);
    }
    bool action_hotkey(SDL_Keycode sym) {
        auto& world = *e.world;
        const int letter = 'A' + static_cast<int>(sym - SDLK_A);
        const auto hotkey = [&](int row, int index) {
            return world.tables.executable.byte(0x4c3188 + 61 * row + index);
        };
        if (e.show_build_submenu || e.show_spell_submenu) {
            for (const auto& icon : e.submenu_icons) {
                if (icon.ability_index && hotkey(2, *icon.ability_index) == letter) {
                    activate_submenu_icon(icon);
                    return true;
                }
                if (icon.construction_entry) {
                    const auto& entry = *icon.construction_entry;
                    const int index = entry.index + (entry.kind == 3 ? 9 : 0);
                    if (hotkey(1, index) == letter) {
                        activate_submenu_icon(icon);
                        return true;
                    }
                }
            }
        }
        if (sym == SDLK_S) {
            orders.cancel_selected(world);
            cancel();
            world.post_to_owned_selection(0x69);
            return true;
        }
        if (sym == SDLK_A) {
            const auto selected = world.selected_entities();
            if (std::any_of(selected.begin(), selected.end(), [&](int unit) {
                const int category = world.entities.category(unit);
                return (category == 1 || category == 2) && world.entities.int32(unit, 0x4a) == world.local_player;
            })) arm_attack();
            return true;
        }
        if (sym == SDLK_E) {
            const auto selected = world.selected_entities();
            if (std::any_of(selected.begin(), selected.end(), [&](int unit) {
                return EnhancedOrders::can_attack_ground(world, unit);
            })) arm_attack(true);
            return true;
        }
        const uint32_t mask = EnhancedUI::action_mask(world);
        for (int id = 0; id < 28; ++id) {
            if ((mask & (1u << id)) != 0 && hotkey(0, id) == letter) {
                activate_unit_action(id);
                return true;
            }
        }
        return false;
    }
    void dispatch_attack(Cell goal, int hit) {
        auto& world = *e.world;
        const bool append = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        if (state.attack_ground) {
            orders.attack_ground(world, goal, append);
        } else if (hit && world.entities.int32(hit, 0x4a) != world.local_player && !world.allied_with_local(hit)) {
            orders.context(world, goal, hit, append);
        } else if (orders.attack_move(world, goal, append)) {
            e.dest_marker_cell = goal;
            e.dest_marker_frame = 1;
        }
        cancel();
        e.refresh_submenu_icons();
    }
    bool formation_move_targeting() const {
        return state.group_move && e.armed_command == WarWindEngine::ArmedCommand::target() &&
            e.world->hud_order_mode == 0 && (e.world->possession_marker & 0xffff) == 12;
    }
    void dispatch_formation_move(Cell goal) {
        auto& world = *e.world;
        if (goal.x < 0 || goal.x >= world.width || goal.y < 0 || goal.y >= world.height) return;
        const bool append = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        if (orders.context(world, goal, 0, append, true)) {
            e.dest_marker_cell = goal;
            e.dest_marker_frame = 1;
        }
        cancel();
        e.refresh_submenu_icons();
    }
    void use_inventory_item(const EnhancedUI::InventoryTarget& target, Cell goal) {
        auto& world = *e.world;
        const int type = world.entities.type(target.item);
        const bool aimed = type == 12 || (type >= 2 && type <= 7 && type != 3);
        const bool immediate = !world.network_orders.has_value();
        world.post(target.unit, 0x42, world.local_player, 0, immediate);
        world.click_inventory_item(target.item, target.unit, target.slot);
        if (aimed) {
            orders.cancel_selected(world);
            world.post(target.unit, world.hud_order_mode, 0, goal.index(), immediate);
        }
        cancel();
        e.refresh_submenu_icons();
    }
    void inventory_click(int x, int y, bool right) {
        const auto area = EnhancedHud{width}.inventory();
        const int slot = (x - area.x) / EnhancedHud::inventory_cell +
            2 * ((y - area.y) / EnhancedHud::inventory_cell);
        inventory_slot(slot, right);
    }
    void inventory_slot(int slot, bool right) {
        auto& world = *e.world;
        const auto selected = world.selected_entities();
        if (!EnhancedUI::inventory_enabled(world, selected, slot)) return;
        const int unit = selected.front(), item = world.entities.int32(unit, 0xba + 4 * slot);
        if (world.entities.category(item) != 7 || !EnhancedUI::stance_available(world, unit) ||
            orders.pending_drop_item(unit) == item) return;
        const bool already_targeted = EnhancedUI::targeted_inventory_item(e, state.inventory) == item;
        if (already_targeted && !right) return;
        cancel();
        const EnhancedUI::InventoryTarget target{unit, slot, item, right};
        if (right) {
            if (already_targeted) return;
            state.inventory.target = target;
            e.status_notice_timer = 0;
            e.status_bar_text = enhanced::tr("Click the ground to drop this item");
            return;
        }
        const int type = world.entities.type(item);
        const bool bomb = type >= 2 && type <= 7 && type != 3;
        if (type == 12 || (bomb && world.entities.int32(unit, 0x106) > 0)) {
            state.inventory.target = target;
            e.status_notice_timer = 0;
            e.status_bar_text = enhanced::tr("Click a location to use this item");
        } else if (type == 1 || type == 3 || bomb) {
            use_inventory_item(target, {world.entities.x(unit), world.entities.y(unit)});
        } else {
            e.post_status_notice(enhanced::tr("This item has no active use"));
        }
    }
    void target_inventory(Cell goal) {
        auto& world = *e.world;
        if (!goal.in_bounds() || goal.x >= world.width || goal.y >= world.height || !EnhancedUI::targeted_inventory_item(e, state.inventory)) return;
        const auto target = *state.inventory.target;
        if (!target.drop) {
            use_inventory_item(target, goal);
            return;
        }
        if (!orders.drop_inventory_item(world, target.unit, target.slot, target.item, goal)) {
            e.post_status_notice(enhanced::tr("Cannot drop the item here"));
            return;
        }
        state.inventory.dropping_item = orders.pending_drop_item(target.unit);
        e.dest_marker_cell = goal;
        e.dest_marker_frame = 1;
        cancel();
        e.refresh_submenu_icons();
    }
    void target_construction(Cell goal, int x, int y) {
        auto& world = *e.world;
        if (!goal.in_bounds() || goal.x >= world.width || goal.y >= world.height) return;
        const auto mouse = e.mouse_pos;
        e.mouse_pos = {x, y};
        e.update_placement_preview_from_input();
        e.mouse_pos = mouse;
        if (world.placement_target_click_blocked()) return;
        orders.cancel_selected(world);
        const Cell target = world.prepare_construction_target(goal);
        world.command_target_click(target, x, y, 0);
        e.armed_command = world.finish_command_target_click()
            ? WarWindEngine::ArmedCommand::target() : WarWindEngine::ArmedCommand::none();
        if (e.status_notice_timer == 0) e.status_bar_text.clear();
        e.refresh_submenu_icons();
    }
    void target_minimap(Cell goal) {
        auto& world = *e.world;
        if (goal.x < 0 || goal.x >= world.width || goal.y < 0 || goal.y >= world.height) return;
        if (EnhancedUI::targeted_inventory_item(e, state.inventory)) {
            target_inventory(goal);
            return;
        }
        if (attack_targeting()) {
            dispatch_attack(goal, 0);
            return;
        }
        if (formation_move_targeting()) {
            dispatch_formation_move(goal);
            return;
        }
        if (EnhancedUI::construction_targeting(e)) {
            target_construction(goal, 8 + (goal.x - e.camera_x / 24) * 24,
                                25 + (goal.y - e.camera_y / 24) * 24);
            return;
        }
        orders.cancel_selected(world);
        const int unit = world.selection.head;
        using Kind = WarWindEngine::ArmedCommandKind;
        if (e.pending_build_type) {
            if (world.issue_production_action(ProductionActionKind::BuildBuilding, *e.pending_build_type, unit, goal)) {
                e.pending_build_type.reset();
                e.show_build_submenu = false;
                e.post_status_notice(enhanced::tr("Construction ordered"));
            } else {
                e.post_status_notice(enhanced::tr("Cannot build here"));
            }
        } else if (e.armed_command.kind == Kind::Patrol) {
            if (!world.append_command_waypoint(goal)) return;
            world.submit_command_waypoints();
            world.command_bar.waypoint_count = 0;
            e.armed_command = WarWindEngine::ArmedCommand::none();
        } else {
            world.camera_cell = {e.camera_x / 24, e.camera_y / 24};
            const int x = 8 + (goal.x - world.camera_cell.x) * 24;
            const int y = 25 + (goal.y - world.camera_cell.y) * 24;
            world.update_placement_preview(x, y);
            if (world.placement_target_click_blocked()) {
                e.post_status_notice(enhanced::tr("Cannot target this tile"));
                return;
            }
            std::vector<UnloadingVehicle> unloading;
            if (EnhancedUI::unload_targeting(e)) {
                for (int vehicle : world.selected_entities())
                    capture_unloading_vehicle(world, vehicle, world.hud_order_mode, unloading);
            }
            const Cell target = world.prepare_construction_target(goal);
            world.command_target_click(target, x, y, 0);
            e.armed_command = world.finish_command_target_click()
                ? WarWindEngine::ArmedCommand::target() : WarWindEngine::ArmedCommand::none();
            select_unloaded_passengers(unloading);
        }
        if (e.status_notice_timer == 0 && e.armed_command == WarWindEngine::ArmedCommand::none())
            e.status_bar_text.clear();
        e.refresh_submenu_icons();
    }
    bool bottom_click(int x, int y) {
        const EnhancedHud hud{width};
        auto& world = *e.world;
        const auto selected = world.selected_entities();
        const int head = world.selection.head;
        if (hud.inventory().contains(x, y)) {
            inventory_click(x, y, false);
            return true;
        }
        const auto info = hud.details();
        if (info.contains(x, y)) {
            if (selected.size() > 1 && y >= info.y + 4 && y < info.y + 4 + 4 * EnhancedHud::group_row &&
                x >= info.x + 4 && x < info.x + 180) {
                const size_t index = static_cast<size_t>((x - info.x - 4) / EnhancedHud::group_column +
                                                         4 * ((y - info.y - 4) / EnhancedHud::group_row));
                if (index < selected.size()) {
                    const int unit = selected[index];
                    cancel();
                    world.select_add(unit, true, false, world.local_player);
                    state.action_page = 0;
                    e.refresh_submenu_icons();
                }
            }
            return true;
        }
        const auto actions = EnhancedUI::action_grid(e, state);
        const auto& [submenu, mask, abilities, pages, page, building, production] = actions;
        if (submenu && hud.action_back().contains(x, y)) {
            cancel();
            e.refresh_submenu_icons();
            state.action_page = 0;
            return true;
        }
        if (actions.pager_visible(head)) {
            if (!building && hud.group_move_toggle().contains(x, y)) {
                state.group_move = !state.group_move;
                return true;
            }
            for (int tab = 0; tab < pages; ++tab) {
                if (hud.action_page_tab(tab).contains(x, y)) {
                    state.action_page = tab;
                    return true;
                }
            }
        }

        const auto grid = hud.action_grid();
        if (!grid.contains(x, y)) return false;
        const int slot = (x - grid.x) / EnhancedHud::action_cell +
                         4 * ((y - grid.y) / EnhancedHud::action_cell);
        if (!head) return true;
        if (building) {
            if (const auto* action = actions.production_at(slot)) {
                if (action->record.index != 0) cancel();
                world.selection.refresh_flags |= 4;
                world.click_building_action_record(action->record, action->hit.column, action->hit.row);
                if ((world.possession_marker & 0xffff) == 5)
                    e.armed_command = WarWindEngine::ArmedCommand::target();
                e.refresh_submenu_icons();
            }
            return true;
        }
        if (submenu) {
            const size_t index = static_cast<size_t>(page * 16 + slot);
            if (index < e.submenu_icons.size()) activate_submenu_icon(e.submenu_icons[index]);
            return true;
        }

        if (page == 0 && slot >= 12 && abilities[slot - 12]) {
            const auto& ability = *abilities[slot - 12];
            cancel();
            world.post(ability.hero, ability.message, 0, 0, !world.network_orders.has_value());
            e.refresh_submenu_icons();
            return true;
        }

        const int id = EnhancedUI::unit_action_id(page, slot, mask, abilities);
        if (id >= 28 && id <= 31) {
            constexpr std::array<int, 4> stance_messages{0xd8, 0xd9, 0xdb, 0xda};
            for (int unit : selected)
                if (EnhancedUI::stance_available(world, unit))
                    world.post(unit, stance_messages[id - 28], world.local_player, 0, !world.network_orders.has_value());
            e.refresh_submenu_icons();
        } else if (EnhancedUI::command_available(id, mask)) {
            activate_unit_action(id);
        }
        return true;
    }
    void cancel() {
        auto& w = *e.world;
        e.close_command_menu();
        e.armed_command = WarWindEngine::ArmedCommand::none();
        state.inventory.target.reset();
        state.attack_ground = false;
        e.pending_build_type.reset();
        e.show_build_submenu = e.show_spell_submenu = false;
        w.possession_marker = 0;
        w.command_bar.targeting_line = w.command_bar.targeting_placement = 0;
        w.command_bar.submenu = w.command_bar.patrol = w.command_bar.waypoint_count = 0;
        e.keyboard.dword_4c6118 = 0;
        e.status_bar_text.clear();
    }
    static constexpr std::array<int, 4> passenger_seats{0xba, 0xbe, 0xc2, 0xc6};
    struct UnloadingVehicle {
        int vehicle;
        std::array<int, 4> passengers{};
    };
    static void capture_unloading_vehicle(const MovementWorld& world, int vehicle, int order,
                                          std::vector<UnloadingVehicle>& unloading) {
        const auto& entities = world.entities;
        if (entities.int32(vehicle, 0x4a) != world.local_player) return;
        UnloadingVehicle snapshot{vehicle};
        if (order == 0xe1) {
            snapshot.passengers[0] = entities.int32(vehicle, 0x1e8);
        } else if ((order == 0x10 || order == 0x0f) && entities.category(vehicle) == 2) {
            for (size_t i = 0; i < passenger_seats.size(); ++i)
                snapshot.passengers[i] = entities.int32(vehicle, passenger_seats[i]);
        }
        for (int& passenger : snapshot.passengers)
            if ((entities.flags(passenger) & 0x20) == 0) passenger = 0;
        if (std::any_of(snapshot.passengers.begin(), snapshot.passengers.end(), [](int passenger) { return passenger != 0; }))
            unloading.push_back(snapshot);
    }
    void select_unloaded_passengers(const std::vector<UnloadingVehicle>& unloading) {
        auto& world = *e.world;
        const auto& entities = world.entities;
        bool selection_changed = false;
        for (const auto& [vehicle, passengers] : unloading) {
            if (entities.int32(vehicle, 0xca) <= 0 || entities.mode(vehicle) == 6 || entities.mode(vehicle) == 7) continue;
            for (int passenger : passengers) {
                if (entities.category(passenger) != 1 || entities.int32(passenger, 0x4a) != world.local_player ||
                    entities.int32(passenger, 0xca) <= 0 || (entities.flags(passenger) & 0x21) != 0) continue;
                world.deselect(vehicle);
                world.select_add(passenger, false, false, world.local_player);
                selection_changed = true;
            }
        }
        if (selection_changed) {
            cancel();
            state.action_page = 0;
            e.refresh_submenu_icons();
        }
    }
    void step_with_transport_selection() {
        auto* world = mission_geometry() ? &*e.world : nullptr;
        std::vector<int32_t> riders;
        std::vector<UnloadingVehicle> unloading;
        if (world) {
            riders = world->selected_entities();
            for (int unit : riders) capture_unloading_vehicle(*world, unit, world->entities.mode(unit), unloading);
            std::erase_if(riders, [&](int unit) {
                return world->entities.category(unit) != 1 ||
                    world->entities.int32(unit, 0x4a) != world->local_player ||
                    (world->entities.flags(unit) & 0x20) != 0;
            });
        }
        e.step_simulation();
        if (!world || !e.world || &*e.world != world ||
            e.mission_outcome != MovementWorld::MissionOutcome::Ongoing) return;
        select_unloaded_passengers(unloading);

        auto& entities = world->entities;
        bool selection_changed = false;
        for (int rider : riders) {
            // Successful boarding hides and deselects the rider and leaves its vehicle target in place.
            if ((entities.flags(rider) & 0x21) != 0x20) continue;
            const int vehicle = entities.int32(rider, 0xb6);
            if (entities.category(vehicle) != 2 || entities.int32(vehicle, 0x4a) != world->local_player ||
                entities.int32(vehicle, 0xca) <= 0 || (entities.flags(vehicle) & 0x20) != 0) continue;
            if (std::none_of(passenger_seats.begin(), passenger_seats.end(),
                             [&](int offset) { return entities.int32(vehicle, offset) == rider; }))
                continue;

            if (e.command_menu_entity == rider) e.close_command_menu();
            if ((entities.flags(vehicle) & 1) != 0) continue;
            const bool empty_selection = world->selection.head == 0;
            if (empty_selection) {
                cancel();
                state.action_page = 0;
            }
            world->select_add(vehicle, empty_selection, false, world->local_player);
            selection_changed = true;
        }
        if (selection_changed) e.refresh_submenu_icons();
    }
public:
    EnhancedControls(WarWindEngine& engine, bool active, int viewport_width = 640, bool use_bottom_hud = false)
        : e(engine), enabled(active), width(viewport_width), bottom_hud(active && use_bottom_hud) {}
    void set_width(int value) {
        width = std::clamp(value, 640, 1920);
    }
    EnhancedUI::State& ui_state() { return state; }
    void tick() {
        if (!enabled) return;
        if (!e.world || e.frame_number < last_frame || e.screen != WarWindEngine::Screen::Mission) {
            orders.clear();
            state.inventory = {};
            state.attack_ground = false;
            for (auto& group : groups) group.clear();
            last_group = -1;
        }
        last_frame = e.frame_number;
        if (mission_geometry()) {
            orders.tick(*e.world);
            state.inventory.dropping_item = orders.pending_drop_item(e.world->selection.head);
            if (state.inventory.target && !EnhancedUI::targeted_inventory_item(e, state.inventory))
                state.inventory.target.reset();
        }
    }
    // The campaign briefing box scrolls with the wheel and its scrollbar.
    bool briefing_scrollable(int x, int y) const {
        return enabled && EnhancedUI::menu(e) && EnhancedUI::campaign(e) && EnhancedUI::Briefing(width).contains(x, y);
    }
    void briefing_scroll_to(int first) {
        EnhancedUI::set_briefing_first(e, first, static_cast<int>(EnhancedUI::briefing_lines(e, width).size()));
    }
    // Wheel notches (positive = away from the user); true when it scrolled the briefing.
    bool wheel(int x, int y, float notches) {
        if (!briefing_scrollable(x, y)) { wheel_lines = 0; return false; }
        wheel_lines += notches * 3.0f;  // three lines a notch; trackpads add fractions
        const int lines = static_cast<int>(wheel_lines);
        wheel_lines -= static_cast<float>(lines);
        if (lines) briefing_scroll_to(EnhancedUI::briefing_first(e) - lines);
        return true;
    }
    void briefing_drag_to(int y) {
        const int lines = static_cast<int>(EnhancedUI::briefing_lines(e, width).size());
        const int h = EnhancedUI::Briefing::thumb(lines, 0).second;
        const int travel = std::max(1, EnhancedUI::Briefing::track_h - h);
        const int top = y - briefing_grab - EnhancedUI::Briefing::track_y;
        briefing_scroll_to((top * EnhancedUI::Briefing::max_first(lines) + travel / 2) / travel);
    }
    void mouse_move(int x, int y) {
        if (briefing_drag) {
            briefing_drag_to(y);
            e.mouse_pos = {x, y};
            return;
        }
        if (enabled && EnhancedUI::menu(e)) {
            auto p = EnhancedUI::pointer(e, width, x, y);
            e.handle_mouse_move(p.first, p.second);
            e.mouse_pos = {x, y};
            return;
        }
        auto point = ui_point(x, y);
        if (live() && e.command_menu_entity && (!bottom_hud || !e.keyboard.hud_visible)) point = {x, y};
        if (!live() || !EnhancedUI::targeted_inventory_item(e, state.inventory))
            e.handle_mouse_move(point.first, point.second);
        e.mouse_pos = {x, y};
    }
    void options_idle() {
        auto mouse = e.mouse_pos;
        if (enabled && EnhancedUI::menu(e)) e.mouse_pos = EnhancedUI::pointer(e, width, mouse.first, mouse.second);
        else if (enabled && e.options_handler) e.mouse_pos = ui_point(mouse.first, mouse.second);
        e.options_idle();
        e.mouse_pos = mouse;
    }
    void minimap_drag() {
        if (bottom_hud) {
            if (!hud_drag || !live() || !e.keyboard.hud_visible) return;
            const int columns = (field_right() - 8) / 24;
            const int rows = (field_bottom() - 25) / 24;
            const auto [x, y] = EnhancedHud{width}.minimap_tile(e.mouse_pos.first, e.mouse_pos.second);
            set_camera({x - columns / 2, y - rows / 2});
            return;
        }
        if (width == 640) { e.minimap_drag_frame(); return; }
        if (!hud_drag) return;
        auto mouse = e.mouse_pos;
        e.mouse_pos = ui_point(mouse.first, mouse.second);
        e.minimap_drag_frame();
        e.mouse_pos = mouse;
    }
    void step() {
        tick();
        auto mouse = e.mouse_pos;
        if (bottom_hud && mission_geometry()) {
            const bool inside = e.mouse_inside_window;
            if (inside && !right_pressed && !hud_drag && e.keyboard.right_held == 0) {
                const int speed = e.keyboard.scroll_speed + 1;
                const int horizontal = (mouse.first >= width - 1) - (mouse.first < 1);
                const int vertical = (mouse.second >= 479) - (mouse.second < 1);
                set_camera({e.camera_x / 24 + horizontal * speed, e.camera_y / 24 + vertical * speed});
            }
            e.mouse_inside_window = false;
            step_with_transport_selection();
            e.mouse_inside_window = inside;
            return;
        }
        if (width > 640 && live()) e.mouse_pos.first = mouse.first >= width - 1 ? 639 : std::min(mouse.first, 638);
        step_with_transport_selection();
        if (width > 640 && e.world) {
            int max_x = std::max(0, (e.world->width * 24 - (field_right() - 8)) / 24 * 24);
            e.camera_x = std::min(e.camera_x, max_x);
            e.world->camera_cell = {e.camera_x / 24, e.camera_y / 24};
        }
        e.mouse_pos = mouse;
    }
    bool mouse_down(int x, int y, bool right) {
        if (!right) minimap_target_pressed = false;
        if (!right && enabled && EnhancedUI::menu(e) && EnhancedUI::main_menu(e)) {
            // The language button: the next language with a catalogue.
            for (const auto& b : EnhancedUI::buttons(e, width)) {
                if (b.action != EnhancedUI::language_action || !b.contains(x, y)) continue;
                const auto& list = enhanced_i18n::available();
                auto it = std::find(list.begin(), list.end(), enhanced_i18n::current());
                const size_t next = it == list.end() ? 0 : static_cast<size_t>(it - list.begin() + 1) % list.size();
                enhanced_i18n::choose(list[next], e.data_dir);
                e.mouse_pos = {x, y};
                menu_click = true;
                return true;
            }
        }
        if (!right && briefing_scrollable(x, y) && EnhancedUI::Briefing(width).on_track(x, y)) {
            const int lines = static_cast<int>(EnhancedUI::briefing_lines(e, width).size());
            if (lines > EnhancedUI::Briefing::rows()) {
                const int first = EnhancedUI::briefing_first(e);
                const auto [thumb_y, thumb_h] = EnhancedUI::Briefing::thumb(lines, first);
                if (y < thumb_y) briefing_scroll_to(first - (EnhancedUI::Briefing::rows() - 1));
                else if (y >= thumb_y + thumb_h) briefing_scroll_to(first + (EnhancedUI::Briefing::rows() - 1));
                else { briefing_drag = true; briefing_grab = y - thumb_y; }
                e.mouse_pos = {x, y};
                menu_click = true;
                return true;
            }
        }
        if (enabled && EnhancedUI::menu(e)) {
            auto p = EnhancedUI::pointer(e, width, x, y);
            bool result = e.handle_mouse_down(p.first, p.second, right);
            e.mouse_pos = {x, y};
            return result;
        }
        if (bottom_hud && live() && !right && e.keyboard.hud_visible && bottom_click(x, y)) {
            e.mouse_pos = {x, y};
            menu_click = true;
            return true;
        }
        if (right && bottom_hud && live() && e.keyboard.hud_visible && EnhancedHud{width}.inventory().contains(x, y)) {
            e.mouse_pos = {x, y};
            right_pressed = false;
            inventory_click(x, y, true);
            return true;
        }
        if (!right && bottom_hud && live() && e.keyboard.hud_visible &&
            (EnhancedUI::minimap_targeting(e) || EnhancedUI::targeted_inventory_item(e, state.inventory)) &&
            EnhancedHud{width}.minimap().contains(x, y)) {
            e.mouse_pos = {x, y};
            hud_drag = false;
            minimap_target_pressed = true;
            return true;
        }
        if (live() && !right && e.command_menu_entity) {
                for (const auto& item : e.command_menu_items) {
                if ((!bottom_hud || !e.keyboard.hud_visible) &&
                    x >= item.x && x < item.x + item.w && y >= item.y && y < item.y + item.h) {
                    int bit = item.bit;
                    if (bit != 1 && (bit != 0 || !state.group_move)) orders.cancel_selected(*e.world);
                    execute_menu_action(bit);
                    menu_click = true;
                    return true;
                }
            }
            e.close_command_menu();
            e.world->possession_marker = 0;
        }
        if ((width > 640 || bottom_hud) && live() && !right) {
            hud_drag = !bottom_hud && !map(x, y);
            if (bottom_hud && e.keyboard.hud_visible && EnhancedHud{width}.minimap().contains(x, y)) {
                e.mouse_pos = {x, y};
                hud_drag = true;
                minimap_drag();
                return true;
            }
            if (map(x, y)) {
                e.mouse_pos = {x, y};
                e.left_button_held = true;
                e.left_press_x = x;
                e.keyboard.press = {static_cast<int16_t>(x), static_cast<int16_t>(y),
                    static_cast<int16_t>(e.camera_x / 24), static_cast<int16_t>(e.camera_y / 24)};
                e.drag_start = WorldRenderer::DragAnchor{x, y, e.camera_x, e.camera_y};
                return true;
            }
        }

        if (live() && right) {
            e.mouse_pos = {x, y};
            right_pressed = map(x, y);
            return true;
        }
        auto point = ui_point(x, y);
        bool result = e.handle_mouse_down(point.first, point.second, right);
        if (width > 640 || bottom_hud) e.mouse_pos = {x, y};
        return result;
    }
    bool mouse_up(int x, int y, bool right) {
        if (!right && minimap_target_pressed) {
            minimap_target_pressed = false;
            e.mouse_pos = {x, y};
            const EnhancedHud hud{width};
            if (live() && e.keyboard.hud_visible && hud.minimap().contains(x, y) &&
                (EnhancedUI::minimap_targeting(e) || EnhancedUI::targeted_inventory_item(e, state.inventory))) {
                const auto [tx, ty] = hud.minimap_tile(x, y);
                target_minimap({tx, ty});
            }
            return true;
        }
        if (!right) briefing_drag = false;
        if (!right && menu_click) { menu_click = false; return true; }
        if (enabled && EnhancedUI::menu(e)) {
            auto p = EnhancedUI::pointer(e, width, x, y);
            bool result = e.handle_mouse_up(p.first, p.second, right);
            e.mouse_pos = {x, y};
            return result;
        }
        if (!right && bottom_hud && hud_drag) {
            hud_drag = false;
            return true;
        }
        if (!right) hud_drag = false;
        if (right && enabled) {
            bool pressed = right_pressed;
            right_pressed = false;
            if (live()) {
                e.mouse_pos = {x, y};
                if (pressed && map(x, y)) {
                    bool append = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                    cancel();
                    auto& w = *e.world;
                    Cell cell{(x - 8 + e.camera_x) / 24, (y - 25 + e.camera_y) / 24};
                    if (cell.x < 0 || cell.y < 0 || cell.x >= w.width || cell.y >= w.height) return true;
                    // Sprite hit testing respects the rendered visibility list.
                    int hit = hit_at(x, y);
                    w.camera_cell = {e.camera_x / 24, e.camera_y / 24};
                    const bool formation = state.group_move && !hit && !w.is_special_order_scenery(cell);
                    if (w.selection.head && !orders.pickup_resource(w, cell, hit, append) &&
                        orders.context(w, cell, hit, append, formation) && !hit) {
                        e.dest_marker_cell = cell;
                        e.dest_marker_frame = 1;
                    }
                    e.sync_input_state_from_core();
                }
                return true;
            }
        }
        if (bottom_hud && live() && !right && e.drag_start && EnhancedUI::construction_targeting(e)) {
            const auto start = *e.drag_start;
            const int start_x = start.x + start.cam_x - e.camera_x;
            const int start_y = start.y + start.cam_y - e.camera_y;
            if (!map(x, y) || (std::abs(x - start_x) <= 16 && std::abs(y - start_y) <= 16)) {
                e.drag_start.reset();
                e.left_button_held = false;
                e.left_press_x.reset();
                e.mouse_pos = {x, y};
                if (map(x, y)) target_construction({(x - 8 + e.camera_x) / 24, (y - 25 + e.camera_y) / 24}, x, y);
                return true;
            }
        }
        if (live() && !right && e.drag_start &&
            (attack_targeting() || formation_move_targeting() || EnhancedUI::targeted_inventory_item(e, state.inventory))) {
            e.drag_start.reset();
            e.left_button_held = false;
            e.left_press_x.reset();
            if (map(x, y)) {
                Cell goal{(x - 8 + e.camera_x) / 24, (y - 25 + e.camera_y) / 24};
                if (EnhancedUI::targeted_inventory_item(e, state.inventory)) target_inventory(goal);
                else if (formation_move_targeting()) dispatch_formation_move(goal);
                else dispatch_attack(goal, hit_at(x, y));
            }
            return true;
        }
        if (live() && !right && e.drag_start &&
            e.armed_command == WarWindEngine::ArmedCommand::none() && !e.pending_build_type) {
            auto start = *e.drag_start;
            int sx = start.x + start.cam_x - e.camera_x;
            int sy = start.y + start.cam_y - e.camera_y;
            if ((width > 640 || bottom_hud) && (std::abs(x - sx) > 16 || std::abs(y - sy) > 16)) {
                e.drag_start.reset(); e.left_button_held = false; e.left_press_x.reset();
                auto& w = *e.world;
                w.clear_selection();
                for (const auto& hit : e.drawn_hits) {
                    if (hit.cat > 2 || w.entities.int32(hit.id, 0x4a) != w.local_player ||
                        w.entities.mode(hit.id) == 6 || w.entities.mode(hit.id) == 7) continue;
                    int cx = hit.x + hit.w / 2, cy = hit.y + hit.h / 2;
                    if (map(cx, cy) && cx >= std::min(sx, x) && cx <= std::max(sx, x) &&
                        cy >= std::min(sy, y) && cy <= std::max(sy, y) &&
                        !(w.entities.flags(hit.id) & 1)) w.select_add(hit.id, false, false, w.local_player);
                }
                e.refresh_submenu_icons();
                return true;
            }
            if (std::abs(x - sx) <= 16 && std::abs(y - sy) <= 16) {
                e.mouse_pos = {x, y};
                e.drag_start.reset();
                e.left_button_held = false;
                e.left_press_x.reset();
                auto& w = *e.world;
                if (map(x, y)) {
                    int hit = hit_at(x, y);
                    auto selected = w.selected_entities();
                    if (hit && w.entities.int32(hit, 0x4a) == w.local_player &&
                        std::find(selected.begin(), selected.end(), hit) != selected.end()) {
                        show_actions(hit, x, y);
                        return true;
                    }
                    w.clear_selection();
                    cancel();
                    state.action_page = 0;
                    if (hit && w.entities.category(hit) <= 3 &&
                        w.entities.mode(hit) != 6 && w.entities.mode(hit) != 7)
                        w.select_add(hit, false, false, w.local_player);
                    w.selection.refresh_flags |= 0xf;
                    e.refresh_submenu_icons();
                }
                return true;
            }
        }
        if (!right && live() && map(x, y) && EnhancedUI::unload_targeting(e)) {
            std::vector<UnloadingVehicle> unloading;
            for (int vehicle : e.world->selected_entities())
                capture_unloading_vehicle(*e.world, vehicle, e.world->hud_order_mode, unloading);
            const bool handled = legacy_up(x, y, right);
            if (e.world) select_unloaded_passengers(unloading);
            return handled;
        }
        return legacy_up(x, y, right);
    }
    bool key(SDL_Keycode sym, SDL_Keymod mod) {
        if (enabled && sym == SDLK_F10 && !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) {
            if (e.screen == WarWindEngine::Screen::Mission &&
                e.mission_modal == WarWindEngine::MissionModal::PauseMenu &&
                e.active_overlay == WarWindEngine::Overlay::none()) {
                e.mission_modal = WarWindEngine::MissionModal::None;
                e.modal_hover.reset();
                return true;
            }
            if (live()) {
                e.mission_modal = WarWindEngine::MissionModal::PauseMenu;
                e.modal_hover.reset();
                e.drag_start.reset();
                e.left_button_held = false;
                e.left_press_x.reset();
                hud_drag = false;
                right_pressed = false;
                return true;
            }
        }
        if (bottom_hud && live() && (sym == SDLK_LEFT || sym == SDLK_RIGHT || sym == SDLK_UP || sym == SDLK_DOWN)) {
            const int speed = e.keyboard.scroll_speed + 1;
            set_camera({e.camera_x / 24 + ((sym == SDLK_RIGHT) - (sym == SDLK_LEFT)) * speed,
                        e.camera_y / 24 + ((sym == SDLK_DOWN) - (sym == SDLK_UP)) * speed});
            return true;
        }
        if (live() && sym >= SDLK_0 && sym <= SDLK_9 && !(mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))) {
            int group = static_cast<int>(sym - SDLK_0);
            auto& w = *e.world;
            if (mod & SDL_KMOD_CTRL) {
                groups[group].clear();
                for (int id : w.selected_entities())
                    if (w.entities.int32(id, 0x4a) == w.local_player && w.entities.category(id) <= 2)
                        groups[group].push_back({id, w.entities.type(id)});
                last_group = -1;
            } else {
                Cell camera = w.camera_cell;
                uint64_t now = SDL_GetTicks();
                bool centre = last_group == group && now - last_group_time <= 350;
                if (groups[group].empty()) return true;
                state.inventory.target.reset();
                w.clear_selection();
                for (auto [id, type] : groups[group])
                    if (w.entities.type(id) == type && w.entities.int32(id, 0x4a) == w.local_player &&
                        w.entities.int32(id, 0xca) > 0 && w.entities.mode(id) != 6 && w.entities.mode(id) != 7)
                        w.select_add(id, false, false, w.local_player);
                if (centre && w.selection.head) w.camera_cell = MovementWorld::original_hud_camera_cell(
                    w.entities.x(w.selection.head), w.entities.y(w.selection.head), w.width, w.height);
                if (!centre) w.camera_cell = camera;
                else { e.camera_x = w.camera_cell.x * 24; e.camera_y = w.camera_cell.y * 24; }
                last_group = group; last_group_time = now;
                e.refresh_submenu_icons();
            }
            return true;
        }
        last_group = -1;
        if (live() && (sym == SDLK_KP_7 || sym == SDLK_KP_8) &&
            !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) {
            inventory_slot(sym == SDLK_KP_7 ? 0 : 1, false);
            return true;
        }
        if (live() && sym >= SDLK_A && sym <= SDLK_Z &&
            !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) && action_hotkey(sym)) return true;

        if (live() && sym == SDLK_ESCAPE) {
            cancel();
            e.world->clear_selection();
            e.world->selection.refresh_flags |= 0xf;
            e.drag_start.reset();
            e.left_button_held = false;
            e.left_press_x.reset();
            right_pressed = false;
            e.refresh_submenu_icons();
            return true;
        }
        const bool hud_was_visible = e.keyboard.hud_visible;
        const bool running = e.handle_key(sym, mod);
        if (bottom_hud && e.command_menu_entity) {
            if (hud_was_visible && !e.keyboard.hud_visible)
                e.show_command_ring(e.command_menu_entity);
        }
        return running;
    }
};
} // namespace ww2
