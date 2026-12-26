#pragma once
#include "sdl3/enhanced/enhanced_render.hpp"
#include "sdl3/enhanced/enhanced_text.hpp"
#include "sdl3/enhanced/enhanced_i18n.hpp"
#include "sdl3/engine.hpp"
#include "sdl3/enhanced/enhanced_ui.hpp"
#include "core/resources.hpp"
namespace ww2 {
class EnhancedView {
    static void menu_dialog_palette(Canvas8& dialog, const WarWindEngine& e) {
        if (e.screen != WarWindEngine::Screen::MainMenu || e.options_handler) return;
        // Stone panels/fonts use the campaign palette; the menu artwork has its own palette.
        std::array<uint8_t, 256> colours{};
        for (int i = 1; i < 256; ++i) colours[i] = EnhancedUI::colour(e.menu_palette,
            e.main_palette.rgb[i * 3], e.main_palette.rgb[i * 3 + 1], e.main_palette.rgb[i * 3 + 2]);
        for (auto& pixel : dialog.pixels) pixel = colours[pixel];
        // The dialog's text cells move to the menu palette too.
        if (auto* text = EnhancedText::current()) text->remap(dialog, colours);
    }
    static void draw_unload_cursor(Canvas8& surface, int x, int y) {
        // The tip is the target point. Outlined arrow and landing bar stay visible over terrain.
        for (int offset : {-1, 0, 1}) {
            surface.draw_line(x + offset, y - 15, x + offset, y - 3, 0);
            surface.draw_line(x - 6, y - 8 + offset, x, y - 2 + offset, 0);
            surface.draw_line(x + 6, y - 8 + offset, x, y - 2 + offset, 0);
        }
        surface.draw_line(x, y - 14, x, y - 3, 255);
        surface.draw_line(x - 5, y - 7, x, y - 2, 255);
        surface.draw_line(x + 5, y - 7, x, y - 2, 255);
        surface.fill_rect(x - 6, y, 13, 3, 0);
        surface.draw_line(x - 5, y + 1, x + 5, y + 1, 0x4d);
    }

    void fit_sprite(const IndexedFrame& frame, int x, int y, int width, int height, bool transparent = false) {
        if (frame.width <= 0 || frame.height <= 0) return;
        const int draw_width = std::max(1, std::min(width, frame.width * height / frame.height));
        const int draw_height = std::max(1, std::min(height, frame.height * width / frame.width));
        x += (width - draw_width) / 2;
        y += (height - draw_height) / 2;
        for (int row = 0; row < draw_height; ++row)
            for (int col = 0; col < draw_width; ++col) {
                const auto pixel = frame.pixels[(row * frame.height / draw_height) * frame.width +
                                                col * frame.width / draw_width];
                if (!transparent || pixel) canvas.put_pixel(x + col, y + row, pixel);
            }
    }

    void draw_tooltip(const WarWindEngine& e, const EnhancedUI::HudTooltip& tooltip, uint8_t background, uint8_t trim) {
        if (tooltip.title.empty()) return;
        constexpr int inset = 6;
        constexpr int line_height = 13;
        auto lines = enhanced_i18n::wrap(e, tooltip.title, 224, e.font_normal);
        if (!tooltip.detail.empty()) {
            const auto detail = enhanced_i18n::wrap(e, tooltip.detail, 224, e.font_normal);
            lines.insert(lines.end(), detail.begin(), detail.end());
        }
        int width = 0;
        for (const auto& line : lines) width = std::max(width, enhanced_i18n::measure(line, e.font_normal));
        width = std::min(width, 224) + 2 * inset;
        const int height = static_cast<int>(lines.size()) * line_height + 2 * inset;
        const int x = std::clamp(tooltip.anchor.x, 4, canvas.width - width - 4);
        const int y = tooltip.anchor.y - height - 6;
        canvas.fill_rect(x, y, width, height, background);
        canvas.stroke_rect(x, y, x + width - 1, y + height - 1, trim);
        for (size_t line = 0; line < lines.size(); ++line)
            enhanced_i18n::draw(canvas, lines[line], e.font_normal, x + inset, y + inset + line_height * static_cast<int>(line),
                                width - 2 * inset);
    }

    void draw_unit_panels(WarWindEngine& e, const EnhancedHud& hud, EnhancedUI::State& state,
                          uint8_t trim, uint8_t disabled) {
        auto& world = *e.world;
        const auto selected = world.selected_entities();
        const auto portrait = hud.portrait();
        const auto info = hud.details();
        const auto inventory = hud.inventory();
        const auto grid = hud.action_grid();
        const auto border = [&](const EnhancedHud::Region& area) {
            canvas.stroke_rect(area.x - 1, area.y - 1, area.x + area.width, std::min(area.y + area.height, canvas.height - 1), trim);
        };
        const auto draw_portrait = [&](int unit, int x, int y, int width, int height) {
            const int bank = (world.entities.category(unit) == 3 ? 0x2b9 : 0x2e6) + world.entities.type(unit);
            if (auto frame = e.renderer.cached_frame(static_cast<int32_t>(0x80010000u | bank), 0))
                fit_sprite(*frame, x, y, width, height);
        };
        border(portrait);
        border(info);
        if (const int unit = EnhancedUI::portrait_unit(world, selected)) {
            const bool show_influence = EnhancedUI::is_hero(world, unit) &&
                world.entities.int32(unit, 0x4a) == world.local_player;
            const int x = portrait.x + 4, width = portrait.width - 8;
            const int bar_bottom = portrait.y + portrait.height - 4;
            constexpr int bar_height = EnhancedHud::portrait_bar_height;
            constexpr int bar_stride = bar_height + EnhancedHud::portrait_bar_gap;
            const int health_y = bar_bottom - bar_height - (show_influence ? bar_stride : 0);
            const auto bar = [&](int y, int value, int maximum, uint8_t color) {
                const int fill = static_cast<int>(static_cast<int64_t>(std::clamp(value, 0, maximum)) * width / maximum);
                canvas.fill_rect(x, y, width, bar_height, disabled);
                canvas.fill_rect(x, y, fill, bar_height, color);
                const auto label = std::to_string(std::max(0, value)) + "/" + std::to_string(maximum);
                const int label_width = std::min(width, Canvas8::measure_text(label, e.font_normal) + 4);
                canvas.fill_rect(x + (width - label_width) / 2, y + 1, label_width, bar_height - 2, 0);
                canvas.draw_text_centered(label, e.font_normal, x, y + 1, width);
            };
            draw_portrait(unit, x, portrait.y + 4, width, health_y - portrait.y - 8);
            bar(health_y, world.entities.int32(unit, 0xca), e.entity_max_hp(unit, world), 0x4d);
            if (show_influence)
                bar(health_y + bar_stride, world.player_i32(world.local_player, 0x326), EnhancedUI::max_influence,
                    EnhancedUI::colour(e.active_palette(), 240, 200, 28));
        }

        const int unit = selected.empty() ? 0 : selected.front();
        if (selected.size() > 1) {
            for (size_t i = 0; i < std::min<size_t>(selected.size(), 16); ++i) {
                const int x = info.x + 4 + static_cast<int>(i % 4) * EnhancedHud::group_column;
                const int y = info.y + 4 + static_cast<int>(i / 4) * EnhancedHud::group_row;
                draw_portrait(selected[i], x, y, 42, 21);
                const int hp = std::max(0, world.entities.int32(selected[i], 0xca));
                const int max_hp = e.entity_max_hp(selected[i], world);
                canvas.fill_rect(x, y + 21, std::clamp(hp * 42 / max_hp, 0, 42), 2, 0x4d);
            }
        } else if (unit) {
            enhanced_i18n::draw(canvas, enhanced_i18n::shown_name(e.entity_display_name(unit, world)), e.font_normal, info.x + 8,
                                info.y + 4, info.width - 16);
            const auto line = [&](const std::string& label, int y) {
                enhanced_i18n::draw(canvas, label, e.font_normal, info.x + 8, info.y + y, 112);
            };
            const int category = world.entities.category(unit);
            if (category == 1 || category == 2) {
                const int supplies = world.cargo_resource_value(unit);
                line(enhanced::trf("Butanium use: {0}", std::to_string(world.entity_capacity(unit))), 19);
                line(enhanced::trf("Supplies use: {0}",
                                   std::to_string(world.alternate_resource_rules ? supplies : (supplies > 0))), 33);
                line(enhanced::trf("Armor: {0}", std::to_string(world.stat_armor(unit))), 47);
                line(enhanced::trf("Attack: {0}", std::to_string(world.unit_hud_attack(unit))), 61);
                const int mode = world.entities.mode(unit);
                const bool moving = (world.entities.flags(unit) & 2) != 0;
                const char* status = mode >= 1 && mode <= 5 ? enhanced::N_("Attacking") :
                    mode == 0x0a ? enhanced::N_("Boarding") : mode == 0x0b || mode == 0xf1 ? enhanced::N_("Gathering") :
                    mode == 0x22 ? enhanced::N_("Repairing") : moving ? enhanced::N_("Moving") :
                    mode == 0 ? enhanced::N_("Idle") : enhanced::N_("Busy");
                // TRANSLATORS: {0} is what the unit is doing, such as "Moving".
                line(enhanced::trf("Status: {0}", enhanced::tr(status)), 75);
                for (const auto& [kind, level, area] : EnhancedUI::info_skills(world, selected, info)) {
                    const int frame = kind == 5 || kind == 9
                        ? (kind == 5 ? 50 : 54) + std::clamp(level - 1, 0, kind == 5 ? 3 : 5)
                        : world.unit_hud_skill_frame(kind, level);
                    if (auto sprite = e.renderer.cached_frame(static_cast<int32_t>(0x80010000u | e.hud_bank_index), frame))
                        fit_sprite(*sprite, area.x, area.y, area.height, area.height, true);
                    canvas.draw_text(std::to_string(level), e.font_normal, area.x + 22, area.y + 4, area.width - 22);
                }
            }
        }

        const int targeted_item = EnhancedUI::targeted_inventory_item(e, state.inventory);
        for (int slot = 0; slot < 8; ++slot) {
            const int cell = EnhancedHud::inventory_cell;
            const int x = inventory.x + (slot % 2) * cell;
            const int y = inventory.y + (slot / 2) * cell;
            const bool enabled = EnhancedUI::inventory_enabled(world, selected, slot);
            const int item = enabled ? world.entities.int32(unit, 0xba + 4 * slot) : 0;
            const bool reserved = item && (item == targeted_item || item == state.inventory.dropping_item);
            const int last_y = y + cell - (slot / 2 == 3 ? 1 : 2);
            canvas.stroke_rect(x, y, x + cell - (slot % 2 == 1 ? 1 : 2), last_y, enabled && !reserved ? trim : disabled);
            if (item) {
                if (auto frame = e.renderer.cached_frame(world.entities.int32(item, 0x52), world.entities.int32(item, 8)))
                    fit_sprite(*frame, x + 2, y + 2, cell - 4, cell - 4, true);
                if (reserved) canvas.draw_line(x + 3, y + cell - 5, x + cell - 5, y + 3, disabled);
            }
        }

        const auto actions = EnhancedUI::action_grid(e, state);
        const auto& [submenu, mask, abilities, pages, page, building, production] = actions;
        const auto [mx, my] = e.mouse_pos;
        for (int slot = 0; slot < 16; ++slot) {
            const int cell = EnhancedHud::action_cell;
            const int x = grid.x + (slot % 4) * cell;
            const int y = grid.y + (slot / 4) * cell;
            const int id = EnhancedUI::unit_action_id(page, slot, mask, abilities);
            bool available = false, active_stance = false;
            std::optional<IndexedFrame> icon;
            const auto* building_action = actions.production_at(slot);
            if (building) {
                if (building_action) {
                    available = building_action->record.index != 0;
                    const bool hover = available && mx >= x && mx < x + cell && my >= y && my < y + cell;
                    icon = e.renderer.cached_frame(EnhancedUI::building_action_bank,
                                                   building_action->record.frame + (hover ? 56 : 0));
                }
            } else if (submenu) {
                const size_t index = static_cast<size_t>(page * 16 + slot);
                if (index < e.submenu_icons.size()) {
                    const auto& entry = e.submenu_icons[index];
                    available = entry.affordable;
                    if (available)
                        icon = e.renderer.cached_frame(static_cast<int32_t>(0x80010000u | entry.icon_bank), entry.icon_frame);
                }
            } else if (page == 0 && slot >= 12 && abilities[slot - 12]) {
                const auto& ability = *abilities[slot - 12];
                available = true;
                icon = e.renderer.cached_frame(static_cast<int32_t>(0x80010000u | e.hud_bank_index),
                                               ability.frame + (ability.active ? 1 : 0));
            } else if (id >= 28 && id <= 31) {
                available = std::any_of(selected.begin(), selected.end(), [&](int member) {
                    return EnhancedUI::stance_available(world, member);
                });
                if (available) {
                    icon = e.renderer.cached_frame(static_cast<int32_t>(0x80010000u | e.hud_bank_index), 24 + 2 * (id - 28));
                    active_stance = std::all_of(selected.begin(), selected.end(), [&](int member) {
                        return !EnhancedUI::stance_available(world, member) || world.stance_index(member) == id - 28;
                    });
                }
            } else if (EnhancedUI::command_available(id, mask)) {
                available = true;
                const bool hover = mx >= x && mx < x + cell && my >= y && my < y + cell;
                icon = e.renderer.cached_frame(static_cast<int32_t>(0x800102b8u), id + (hover ? 28 : 0));
            }
            const int last_y = y + cell - (slot / 4 == 3 ? 1 : 2);
            canvas.stroke_rect(x, y, x + cell - (slot % 4 == 3 ? 1 : 2), last_y, active_stance ? 0x4d : available ? trim : disabled);
            if (icon) fit_sprite(*icon, x + 1, y + 1, cell - 3, cell - 3, true);
            if (building_action && !available) {
                if (auto blocked = e.renderer.cached_frame(EnhancedUI::building_action_bank, 112))
                    fit_sprite(*blocked, x + 1, y + 1, cell - 3, cell - 3, true);
            }
        }
        if (actions.pager_visible(world.selection.head) && !building) {
            const auto toggle = hud.group_move_toggle();
            const bool toggle_hover = toggle.contains(mx, my);
            const auto toggle_border = state.group_move ? uint8_t{0x4d} : trim;
            canvas.stroke_rect(toggle.x, toggle.y, toggle.x + toggle.width - 1, toggle.y + toggle.height - 1, toggle_border);
            if (auto icon = e.renderer.cached_frame(static_cast<int32_t>(0x800102b8u), 17 + (toggle_hover ? 28 : 0)))
                fit_sprite(*icon, toggle.x + 1, toggle.y + 1, toggle.width - 2, toggle.height - 2, true);
        }
        if (actions.pager_visible(world.selection.head)) {
            for (int tab = 0; tab < pages; ++tab) {
                const auto button = hud.action_page_tab(tab);
                canvas.stroke_rect(button.x, button.y, button.x + button.width - 1,
                                   button.y + button.height - 1, tab == page ? 0x4d : trim);
                canvas.draw_text_centered(std::to_string(tab + 1), e.font_normal,
                                          button.x, button.y + 4, button.width);
            }
        }
        if (submenu) {
            const auto back = hud.action_back();
            canvas.stroke_rect(back.x, back.y, back.x + back.width - 1, back.y + back.height - 1, trim);
            canvas.draw_text_centered("<", e.font_normal, back.x, back.y + 4, back.width);
        }
    }
    // The pointer is drawn into the frame as before, with the text under it
    // kept whole, and again into `pointer`, which the frontend shows above
    // the Enhanced text.
    template <class Draw> void draw_pointer(WarWindEngine& e, const Draw& draw) {
        {
            EnhancedText::PointerScope scope;
            draw();
        }
        std::swap(e.fb, pointer);
        draw();
        std::swap(e.fb, pointer);
    }
public:
    Canvas8 canvas{854, 480};
    // The pointer alone (index 0 = transparent), the size of `canvas`.
    Canvas8 pointer{854, 480};
    bool mission(const WarWindEngine& e) const {
        return e.screen == WarWindEngine::Screen::Mission && e.world &&
            e.mission_outcome == MovementWorld::MissionOutcome::Ongoing &&
            !e.options_handler && !e.tutorial_handler && !e.credits_handler;
    }
    void render(WarWindEngine& e, EnhancedUI::State& state) {
        auto mouse = e.mouse_pos;
        bool inside = e.mouse_inside_window;
        e.mouse_inside_window = false;
        auto modal = e.mission_modal;
        auto overlay = e.active_overlay;
        int menu_entity = e.command_menu_entity;
        if (mission(e)) e.command_menu_entity = 0;
        if (mission(e)) e.mission_modal = WarWindEngine::MissionModal::None;
        if (mission(e) || EnhancedUI::menu_background(e)) e.active_overlay = WarWindEngine::Overlay::none();
        e.render_frame();
        e.mission_modal = modal;
        e.active_overlay = overlay;
        e.command_menu_entity = menu_entity;
        e.mouse_inside_window = inside;
        canvas.clear();
        if (pointer.width != canvas.width || pointer.height != canvas.height) pointer = Canvas8(canvas.width, canvas.height);
        else pointer.clear();
        int extra = canvas.width - 640;
        if (EnhancedUI::menu_background(e)) {
            EnhancedUI::render(canvas, e);
            std::swap(e.fb, canvas);
            if (e.active_overlay != WarWindEngine::Overlay::none()) {
                Canvas8 dialog(640, 480);
                std::swap(e.fb, dialog);
                e.draw_overlay_panel();
                std::swap(e.fb, dialog);
                menu_dialog_palette(dialog, e);
                e.fb.blit_surface(dialog, 0, 0, extra / 2, 0, 640, 480, true);
            }
            draw_pointer(e, [&e] { e.draw_cursor(); });
            std::swap(e.fb, canvas);
            if (e.active_overlay != WarWindEngine::Overlay::none()) e.draw_overlay_panel();
            return;
        }
        if (!mission(e)) {
            EnhancedUI::background(canvas, e);
            canvas.blit_surface(e.fb, 0, 0, extra / 2, 0, 640, 480);
            std::swap(e.fb, canvas);
            e.mouse_pos = mouse;
            draw_pointer(e, [&e] { e.draw_cursor(); });
            std::swap(e.fb, canvas);
            return;
        }
        const EnhancedHud hud{canvas.width};
        const int field_bottom = EnhancedHud::bottom(e.keyboard.hud_visible);
        const int render_bottom = e.keyboard.hud_visible ? canvas.height : field_bottom;
        canvas.blit_surface(e.fb, 0, 0, 0, 0, 488, 25);
        for (int x = 488; x < canvas.width; ++x)
            canvas.blit_surface(e.hud_surface, 320 + (x - 488) % 128, 0, x, 0, 1, 25);
        auto& w = *e.world;
        auto saved = std::move(w.world_draws);
        w.world_draws.clear();
        w.camera_cell = {e.camera_x / 24, e.camera_y / 24};
        for (int id = w.live_entity_head, guard = 0; id && guard < 2048; ++guard) {
            int next = w.entities.int32(id, 0x96);
            bool hidden = w.sight_hidden(w.entities.x(id) / 2, w.entities.y(id) / 2);
            const int category = w.entities.category(id);
            // Passengers stay in the live list, but the world update omits their sprites.
            if ((w.entities.flags(id) & 0x20) == 0 &&
                !(category == 1 && (hidden || w.entities.mode(id) == 0xad))) {
                auto draws = w.submit_world_sprite(hidden, id, w.world_draw_options);
                w.world_draws.insert(w.world_draws.end(), draws.begin(), draws.end());
            }
            id = next;
        }
        e.drawn_hits.clear();
        std::optional<WorldRenderer::DestMarker> marker;
        if (e.dest_marker_cell && e.dest_marker_frame > 0) marker = WorldRenderer::DestMarker{*e.dest_marker_cell, e.dest_marker_frame};
        const bool construction_targeting = EnhancedUI::construction_targeting(e);
        std::optional<WorldRenderer::BuildPreview> preview;
        if (e.pending_build_type && w.selection.head && mouse.first >= 8 &&
            mouse.first < canvas.width - 8 &&
            mouse.second >= 25 && mouse.second < render_bottom &&
            (!e.keyboard.hud_visible || !hud.covers(mouse.first, mouse.second))) {
            int x = (mouse.first - 8 + e.camera_x) / 24, y = (mouse.second - 25 + e.camera_y) / 24;
            auto size = w.tables.building_size(*e.pending_build_type);
            bool valid = w.building_site_clear(w.selection.head, *e.pending_build_type, x, y);
            preview = WorldRenderer::BuildPreview{x, y, size.width, size.height, valid};
        }
        render_enhanced_world(e.renderer, canvas, w, e.camera_x, e.camera_y,
            e.visible_coarse, e.frame_number, 0, construction_targeting ? std::nullopt : e.drag_start, mouse, preview, marker,
            e.show_health_bars_option, e.keyboard.hud_visible,
            [&e, this, render_bottom](int id, int cat, int x, int y, int width, int height) {
                if (x + width > 8 && x < canvas.width - 8 && y + height > 25 && y < render_bottom)
                    e.drawn_hits.push_back({id, cat, x, y, width, height});
            }, true);
        w.world_draws = std::move(saved);
        canvas.reset_clip();
        if (construction_targeting && modal == WarWindEngine::MissionModal::None &&
            overlay == WarWindEngine::Overlay::none() &&
            mouse.first >= 8 && mouse.first < canvas.width - 8 &&
            mouse.second >= 25 && mouse.second < render_bottom &&
            (!e.keyboard.hud_visible || !hud.covers(mouse.first, mouse.second))) {
            const auto& r = w.command_bar.placement_rectangle;
            if (r[0] != r[2] && r[1] != r[3]) {
                canvas.set_clip(8, 25, canvas.width - 8, render_bottom);
                canvas.stroke_rect(r[0], r[1], r[2], r[3], w.command_bar.placement_preview_color);
                canvas.reset_clip();
            }
        }
        if (e.keyboard.hud_visible) {
            e.renderer.render_minimap(e.fb, w, e.camera_x, e.camera_y, e.visible_coarse,
                e.explored_coarse, e.frame_number, true, false);
            const auto& palette = e.active_palette();
            const auto panel = EnhancedUI::colour(palette, 24, 20, 31);
            const auto trim = EnhancedUI::colour(palette, 112, 90, 121);
            canvas.fill_rect(hud.left(), field_bottom, EnhancedHud::dock_width, 480 - field_bottom, panel);
            canvas.fill_rect(hud.left(), field_bottom, EnhancedHud::dock_width, 2, trim);
            const auto draw_region = [&](const EnhancedHud::Region& region, bool copy) {
                canvas.stroke_rect(region.x - 2, region.y - 2, region.x + region.width + 1,
                                   std::min(region.y + region.height + 1, canvas.height - 1), trim);
                if (!copy) return;
                for (int y = region.y; y < region.y + region.height; ++y) {
                    const int source_y = region.source_row(y);
                    if (!region.source_width) {
                        canvas.blit_surface(e.fb, region.source_x, source_y, region.x, y, region.width, 1);
                    } else {
                        for (int x = region.x; x < region.x + region.width; ++x)
                            canvas.put_pixel(x, y, e.fb.pixels[source_y * e.fb.width + region.source_column(x)]);
                    }
                }
            };
            draw_region(hud.minimap(), true);
            draw_unit_panels(e, hud, state, trim, EnhancedUI::colour(palette, 53, 49, 60));
            std::optional<EnhancedUI::HudTooltip> tooltip;
            if (inside && modal == WarWindEngine::MissionModal::None && overlay == WarWindEngine::Overlay::none() &&
                !e.drag_start && e.keyboard.overlay_key == 0) {
                tooltip = EnhancedUI::hud_tooltip(e, hud, state);
            }
            if (tooltip && !tooltip->title.empty()) draw_tooltip(e, *tooltip, panel, trim);
            else if (!e.status_bar_text.empty()) {
                const int text_y = field_bottom - 13;
                const int text_width = std::min(EnhancedHud::dock_width - 16,
                    enhanced_i18n::measure(e.status_bar_text, e.font_normal));
                canvas.fill_rect(hud.minimap().x - 4, text_y, text_width + 8, 13, panel);
                enhanced_i18n::draw(canvas, e.status_bar_text, e.font_normal, hud.minimap().x, text_y + 2, text_width);
            }
            const auto mini = hud.minimap();
            canvas.set_clip(mini.x, mini.y, mini.x + mini.width, mini.y + mini.height);
            const int camera_left = mini.x + (e.camera_x / 24) * mini.width / mini.source_width;
            const int camera_top = mini.y + (e.camera_y / 24) * mini.height / mini.source_height;
            canvas.stroke_rect(camera_left, camera_top, camera_left + (canvas.width - 16) * mini.width / (24 * mini.source_width),
                               camera_top + (field_bottom - 25) * mini.height / (24 * mini.source_height), 0x4d);
            canvas.reset_clip();
        } else {
            enhanced_i18n::draw(canvas, e.status_bar_text, e.font_normal, 13, 465, canvas.width - 26);
        }
        std::swap(e.fb, canvas);
        e.draw_notices();
        if (!e.keyboard.hud_visible) e.draw_command_menu();
        if (e.mission_modal != WarWindEngine::MissionModal::None || e.active_overlay != WarWindEngine::Overlay::none()) {
            Canvas8 dialog(640, 480);
            std::swap(e.fb, dialog);
            e.draw_modal_dialog();
            e.draw_overlay_panel();
            std::swap(e.fb, dialog);
            e.fb.blit_surface(dialog, 0, 0, extra / 2, 0, 640, 480, true);
        }
        if (inside) {
            MissionCursorState cursor;
            bool unload = false;
            const int right = e.fb.width - 8;
            const bool attack = e.armed_command.kind == WarWindEngine::ArmedCommandKind::Attack;
            if (modal == WarWindEngine::MissionModal::None && overlay == WarWindEngine::Overlay::none() &&
                menu_entity == 0 && mouse.first >= 8 && mouse.first < right &&
                mouse.second >= 25 && mouse.second < render_bottom &&
                (!e.keyboard.hud_visible || !hud.covers(mouse.first, mouse.second))) {
                if (EnhancedUI::unload_targeting(e)) {
                    unload = true;
                } else if (attack) {
                    cursor.res_id = 0x80010261u;
                } else {
                    const int hit = EnhancedUI::battlefield_hit(e, mouse.first, mouse.second);
                    // The Enhanced viewport already excluded the HUD at its actual width.
                    cursor = w.resolve_mission_cursor_46e8e0(mouse.first, mouse.second, false, hit, cursor)
                        .value_or(cursor);
                }
            } else if (modal == WarWindEngine::MissionModal::None && overlay == WarWindEngine::Overlay::none() &&
                       hud.minimap().contains(mouse.first, mouse.second) && EnhancedUI::minimap_targeting(e)) {
                unload = EnhancedUI::unload_targeting(e);
                cursor.res_id = attack ? 0x80010261u : 0x80010260u;
            }
            int frame = 0;
            if (cursor.animated) {
                const auto bank = graphics_bank_entry(e.res001, static_cast<int32_t>(cursor.res_id & 0xffffu));
                frame = (e.cursor_tick / 3) % std::max(1, bank ? bank->frame_count() : 1);
            }
            const auto sprite = unload ? std::nullopt : e.renderer.cached_frame(static_cast<int32_t>(cursor.res_id), frame);
            std::optional<IndexedFrame> icon;
            if (modal == WarWindEngine::MissionModal::None && overlay == WarWindEngine::Overlay::none()) {
                if (const int item = EnhancedUI::targeted_inventory_item(e, state.inventory))
                    icon = e.renderer.cached_frame(w.entities.int32(item, 0x52), w.entities.int32(item, 8));
            }
            draw_pointer(e, [&] {
                if (unload) draw_unload_cursor(e.fb, mouse.first, mouse.second);
                else if (sprite) e.fb.blit(*sprite, mouse.first + sprite->x, mouse.second + sprite->y, true);
                if (icon) {
                    const int x = std::clamp(mouse.first + 12, 0, std::max(0, e.fb.width - icon->width));
                    const int y = std::clamp(mouse.second + 10, 0, std::max(0, e.fb.height - icon->height));
                    e.fb.blit(*icon, x, y, true);
                }
            });
        }
        std::swap(e.fb, canvas);
        // Keep the engine's Classic-sized diagnostic canvas representative of the
        // current modal; the displayed Enhanced canvas retains its wider backdrop.
        if (e.mission_modal != WarWindEngine::MissionModal::None || e.active_overlay != WarWindEngine::Overlay::none()) {
            e.draw_modal_dialog();
            e.draw_overlay_panel();
        }
    }
};
} // namespace ww2
