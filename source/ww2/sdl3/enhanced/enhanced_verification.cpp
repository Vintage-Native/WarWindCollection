#include "sdl3/app_frontend.hpp"
#include "sdl3/cinematic_playback.hpp"
#include "sdl3/enhanced/enhanced_controls.hpp"
#include "sdl3/enhanced/enhanced_game_text.hpp"
#include "sdl3/enhanced/enhanced_i18n.hpp"
#include "core/resources.hpp"
#include "sdl3/enhanced/enhanced_text.hpp"
#include "sdl3/enhanced/enhanced_view.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace ww2 {
namespace {

void check_assert(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "Verification failed: " << msg << "\n";
        std::exit(1);
    }
}

void verify_intro_click(WarWindEngine& engine, SDL_Window* window, SDL_Texture* texture,
                        SDL_Renderer* renderer, std::vector<uint8_t>& rgba) {
    const auto intro = engine.opening_cinematic_path();
    if (!SmackerPlayer::kAvailable || !intro) return;
    engine.screen = WarWindEngine::Screen::MainMenu;
    engine.active_overlay = WarWindEngine::Overlay::none();
    engine.options_handler.reset();
    char launcher[] = "WarWindII-Enhanced";
    char* args[] = {launcher, nullptr};
    const auto config = select_frontend(1, args);
    check_assert(config.create != nullptr && config.width == 1280 && config.height == 720,
                 "Enhanced application name did not select its frontend");
    char classic[] = "WarWindII-SDL3";
    char flag[] = "--enhanced";
    char* cli[] = {classic, flag, nullptr};
    const auto defaults = select_frontend(1, cli);
    check_assert(!defaults.create && defaults.width == 640 && defaults.height == 480 &&
                 select_frontend(2, cli).create == config.create,
                 "Classic defaults or Enhanced opt-in registration changed");
    auto frontend = config.create(engine, renderer);
    SDL_Event resize{};
    resize.type = SDL_EVENT_WINDOW_RESIZED;
    resize.window.data1 = 1500;
    resize.window.data2 = 720;
    constexpr int width = 1000;
    check_assert(frontend->handle_event(resize).value_or(false), "Enhanced window resize was not handled");
    frontend->present(rgba);
    int render_width = 0, render_height = 0;
    SDL_GetRenderLogicalPresentation(renderer, &render_width, &render_height, nullptr);
    check_assert(render_width == width && render_height == 480, "Enhanced renderer used the wrong size after a resize");
    const auto buttons = EnhancedUI::buttons(engine, width);
    const auto load = std::find_if(buttons.begin(), buttons.end(), [](const auto& button) { return button.action == 7; });
    check_assert(load != buttons.end(), "Intro regression fixture needs Load Game button");
    SDL_Event press{};
    press.button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    press.button.windowID = SDL_GetWindowID(window);
    press.button.button = SDL_BUTTON_LEFT;
    press.button.x = static_cast<float>(load->x + load->w / 2);
    press.button.y = static_cast<float>(load->y + load->h / 2);
    SDL_Event release = press;
    release.button.type = SDL_EVENT_MOUSE_BUTTON_UP;
    SDL_Event escape{};
    escape.type = SDL_EVENT_KEY_DOWN;
    escape.key.key = SDLK_ESCAPE;

    // Reproduce the old handoff: playback owned the press, and the menu saw its release.
    check_assert(frontend->handle_event(release).value_or(false) &&
                 engine.active_overlay.kind == WarWindEngine::OverlayKind::LoadSave,
                 "Intro regression fixture did not reproduce the leaked click");
    frontend->handle_event(escape);

    for (bool release_already_queued : {false, true}) {
        check_assert(SDL_PushEvent(&press), "Could not queue intro dismissal");
        if (release_already_queued) check_assert(SDL_PushEvent(&release), "Could not queue intro release");
        check_assert(play_cinematic(*intro, engine, texture, renderer, rgba, frontend.get()),
                     "Dismissal exited the game instead of the intro");
        frontend->present(rgba);

        // Keep the button held across playback exit in the delayed-release case.
        if (!release_already_queued)
            check_assert(frontend->handle_event(release).value_or(false), "Dismissal release exited the menu");
        check_assert(engine.active_overlay == WarWindEngine::Overlay::none(), "Intro click opened Load Game beneath the video");

        check_assert(frontend->handle_event(press).value_or(false), "Fresh menu press failed");
        check_assert(frontend->handle_event(release).value_or(false), "Fresh menu release failed");
        check_assert(engine.active_overlay.kind == WarWindEngine::OverlayKind::LoadSave,
                     "First intentional click after intro did not open Load Game");
        frontend->handle_event(escape);
    }
    std::cout << "Intro dismissal owns both queued and delayed mouse releases\n";
}

// Exercise Enhanced input through the same adapter used by the normal event loop.
void verify_enhanced_controls(WarWindEngine& engine, const std::function<void()>& present) {
    check_assert(engine.start_mission(13, true), "Enhanced mission start failed");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    present();
    EnhancedControls controls(engine, true);
    int leader = engine.world->player_i32(engine.world->local_player, 0x37e);
    int ux = -1, uy = -1, gx = -1, gy = -1;
    for (int y = 30; y < 450; ++y) for (int x = 30; x < 480; ++x) {
        int hit = engine.entity_at_screen(x, y);
        if (hit == leader) { ux = x; uy = y; }
        Cell c{(x - 8 + engine.camera_x) / 24, (y - 25 + engine.camera_y) / 24};
        if (!hit && engine.world->occupants[c.index()] == 0 && !engine.world->is_special_order_scenery(c)) {
            gx = x; gy = y;
        }
    }
    check_assert(ux >= 0 && gx >= 0, "Enhanced test requires visible leader and empty ground");
    controls.mouse_down(ux, uy, false); controls.mouse_up(ux, uy, false);
    check_assert(engine.world->selection.head == leader, "Enhanced left-click failed to select");
    auto selection_before = engine.world->selected_entities();
    auto expected_ring = std::make_unique<MovementWorld>(*engine.world);
    check_assert(expected_ring->open_command_ring_for_select(leader), "Reference selected-unit ring unavailable");
    controls.mouse_down(ux, uy, false); controls.mouse_up(ux, uy, false);
    check_assert(engine.command_menu_entity == leader && !engine.command_menu_items.empty(),
                 "Repeated selected-unit click failed to open action menu");
    check_assert(engine.world->selected_entities() == selection_before &&
                 engine.world->command_bar.ring_mask == expected_ring->command_bar.ring_mask,
                 "Enhanced action menu changed selection or available actions");
    present();
    auto move = std::find_if(engine.command_menu_items.begin(), engine.command_menu_items.end(),
        [](const auto& item) { return item.bit == 0; });
    check_assert(move != engine.command_menu_items.end(), "Movement action missing from unit menu");
    int mx = move->x + 12, my = move->y + 12;
    controls.mouse_down(mx, my, false); controls.mouse_up(mx, my, false);
    check_assert(engine.armed_command != WarWindEngine::ArmedCommand::none() && engine.world->selection.head == leader,
                 "Action menu click failed to arm command or changed selection");

    present();
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    check_assert(!engine.world->selection.head && !engine.world->selection.portrait, "Escape failed to deselect");
    present();
    controls.mouse_down(ux, uy, false); controls.mouse_up(ux, uy, false);
    controls.mouse_down(gx, gy, false); controls.mouse_up(gx, gy, false);
    check_assert(!engine.world->selection.head, "Empty left-click issued order or retained selection");
    controls.mouse_down(ux, uy, false); controls.mouse_up(ux, uy, false);
    // Compare the first simulation result against the unchanged contextual order path.
    auto initial = std::make_unique<MovementWorld>(*engine.world);
    Cell goal{(gx - 8 + engine.camera_x) / 24, (gy - 25 + engine.camera_y) / 24};
    check_assert(initial->ground_order(goal, initial->local_player, 0), "Reference order rejected");
    controls.mouse_down(gx, gy, true); controls.mouse_up(gx, gy, true);
    auto actual = std::vector<uint8_t>(engine.world->entities.raw_bytes().begin(), engine.world->entities.raw_bytes().end());
    check_assert(std::equal(actual.begin(), actual.end(), initial->entities.raw_bytes().begin()),
                 "Enhanced contextual order differs from existing game rules");
    check_assert(engine.world->selection.head == leader && !engine.command_menu_entity, "Right-click changed selection or opened ring");
    engine.open_overlay({WarWindEngine::OverlayKind::OnlineHelp, false});
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    check_assert(engine.active_overlay == WarWindEngine::Overlay::none() && engine.world->selection.head == leader,
                 "Escape in help must close help before deselecting");
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    present();
    std::cout << "Enhanced selection/right-order/Escape/overlay checks passed\n";
}

void verify_enhanced_extensions(WarWindEngine& engine, const std::function<void()>& present) {
    auto capture_ui = [&](const char* path) {
        engine.render_frame();
        std::vector<uint8_t> rgba;
        engine.fb.convert_to_rgba(engine.active_palette(), rgba);
        auto* surface = SDL_CreateSurfaceFrom(640, 480, SDL_PIXELFORMAT_ABGR8888, rgba.data(), 640 * 4);
        check_assert(surface && SDL_SaveBMP(surface, path), "UI baseline capture failed");
        SDL_DestroySurface(surface);
    };
    engine.screen = WarWindEngine::Screen::MainMenu;
    capture_ui("build/classic-menu.bmp");

    engine.screen = WarWindEngine::Screen::Campaign;
    capture_ui("build/classic-campaign.bmp");
    check_assert(engine.start_mission(13, true), "Enhanced extension mission start failed");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.mouse_inside_window = false;
    present();
    auto& w = *engine.world;
    int leader = w.player_i32(w.local_player, 0x37e);
    w.select_add(leader, true, false, w.local_player);
    EnhancedControls controls(engine, true);
    int old_x = engine.camera_x, old_y = engine.camera_y;
    controls.key(SDLK_1, SDL_KMOD_CTRL);
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    engine.camera_x = 48; engine.camera_y = 48; w.camera_cell = {2, 2};
    controls.key(SDLK_1, SDL_KMOD_NONE);
    check_assert(w.selection.head == leader && engine.camera_x == 48 && engine.camera_y == 48,
                 "Single group recall must preserve camera");
    controls.key(SDLK_1, SDL_KMOD_NONE);
    check_assert(engine.camera_x != 48 || engine.camera_y != 48, "Double group tap failed to centre camera");
    engine.camera_x = old_x; engine.camera_y = old_y; w.camera_cell = {old_x / 24, old_y / 24};
    controls.key(SDLK_A, SDL_KMOD_NONE);
    check_assert(engine.armed_command.kind == WarWindEngine::ArmedCommandKind::Attack, "A failed to arm attack-move");
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    check_assert(!w.selection.head && engine.armed_command == WarWindEngine::ArmedCommand::none(), "Escape did not cancel attack targeting");
    w.select_add(leader, true, false, w.local_player);
    controls.key(SDLK_A, SDL_KMOD_NONE);
    controls.mouse_down(440, 300, false); controls.mouse_up(440, 300, false);
    Cell goal{(440 - 8 + engine.camera_x) / 24, (300 - 25 + engine.camera_y) / 24};
    check_assert(w.entities.int32(leader, 0x62) == goal.index() && w.entities.mode(leader) == 0,
                 "A-ground must issue travel rather than attack ground");
    // Place a hostile fixture next to the moving unit; use the real target resolver.
    int enemy = w.spawn_entity(w.entities.type(leader), 1, 100000).value_or(0);
    check_assert(enemy != 0, "Hostile fixture allocation failed");
    int next = w.entities.int32(enemy, 0x96), prev = w.entities.int32(enemy, 0x92);
    w.entities.set_record(enemy, w.entities.record(leader));
    w.entities.set_int32(enemy, 0x96, next); w.entities.set_int32(enemy, 0x92, prev);
    w.entities.set_int32(enemy, 0x82, 0); w.entities.set_int32(enemy, 0x86, 0);
    w.entities.set_int32(enemy, 0x4a, 2); w.entities.set_int32(enemy, 0xca, 100000);
    w.entities.set_int32(enemy, 0x13a, 0); w.entities.set_int32(enemy, 0x56, 0);
    w.entities.set_int32(enemy, 0x14e, 0);
    int ex = w.entities.x(leader) + 1, ey = w.entities.y(leader);
    w.entities.set_int16(enemy, 0x4e, static_cast<int16_t>(ex));
    w.entities.set_int16(enemy, 0x50, static_cast<int16_t>(ey));
    w.insert_occupant(enemy, ex, ey);
    w.players.set_i32(1, 0x32e, w.players.i32(1, 0x32e) | 1);
    w.players.set_i32(2, 0x32e, w.players.i32(2, 0x32e) | 1);
    w.players.set_i32(1, 0x2a6, w.players.i32(1, 0x2a6) & ~2);
    check_assert(w.auto_engage_target(leader).value_or(0) == enemy, "Hostile fixture is not attackable");
    engine.keyboard.chat_active = 1;
    controls.tick();
    engine.keyboard.chat_active = 0;
    check_assert(w.entities.mode(leader) == 1 && w.entities.int32(leader, 0xb6) == enemy,
                 "Attack-move failed to engage enemy on route");
    w.entities.set_int32(enemy, 0xca, 0); w.entities.set_int32(enemy, 0x13a, 6);
    controls.tick();
    check_assert(w.entities.mode(leader) == 0 && w.entities.int32(leader, 0x62) == goal.index(),
                 "Attack-move failed to resume original destination");
    EnhancedOrders queue;
    queue.context(w, goal, 0, false);
    Cell second{goal.x - 1, goal.y};
    queue.context(w, second, 0, true);
    check_assert(queue.pending(leader) == 1 && w.entities.int32(leader, 0x62) == goal.index(),
                 "Shift queue replaced current order");
    w.stop_unit(leader); w.paths.erase(leader); w.entities.set_int32(leader, 0x14e, 0);
    w.entities.set_int32(leader, 0x13a, 0);
    queue.tick(w);
    check_assert(queue.pending(leader) == 0 && w.entities.int32(leader, 0x62) == second.index(),
                 "Queued order failed to start after current order finished");
    check_assert(engine.start_mission(13, true), "Widescreen mission start failed");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    present();
    Canvas8 classic(640, 480), enhanced(640, 480);
    auto& rw = *engine.world;
    engine.renderer.render_world(classic, rw, engine.camera_x, engine.camera_y, engine.visible_coarse,
        engine.frame_number, 0, std::nullopt, {0, 0});
    render_enhanced_world(engine.renderer, enhanced, rw, engine.camera_x, engine.camera_y, engine.visible_coarse,
        engine.frame_number, 0, std::nullopt, {0, 0});
    check_assert(classic.pixels == enhanced.pixels, "Enhanced renderer changed original viewport pixels");
    EnhancedView view;
    EnhancedUI::State initial_state;
    view.render(engine, initial_state);
    check_assert(view.canvas.width == 854 && view.canvas.height == 480, "Widescreen dimensions incorrect");
    const EnhancedHud hud{view.canvas.width};
    for (const auto panel : {hud.minimap(), hud.portrait(), hud.details(), hud.action_grid(), hud.inventory()}) {
        const int pitch = view.canvas.width;
        const int background_x = hud.left() + 1;
        for (int edge_y : {EnhancedHud::panel_top, EnhancedHud::panel_end - 1})
            check_assert(view.canvas.pixels[edge_y * pitch + panel.x] !=
                         view.canvas.pixels[edge_y * pitch + background_x], "HUD component edge is misaligned");
        for (int inset_y : {EnhancedHud::panel_top - 1, EnhancedHud::panel_end})
            check_assert(view.canvas.pixels[inset_y * pitch + panel.x] ==
                         view.canvas.pixels[inset_y * pitch + background_x], "HUD component spills into the shared inset");
    }
    for (int width : {640, 854, 1280}) {
        const EnhancedHud layout{width};
        check_assert(std::abs(layout.left() - (width - layout.left() - EnhancedHud::dock_width)) <= 1,
                     "Bottom HUD side margins differ");
        const auto map = layout.minimap();
        const auto toggle = layout.group_move_toggle();
        check_assert(map.x - 2 - layout.left() == EnhancedHud::panel_top - EnhancedHud::top &&
                     layout.left() + EnhancedHud::dock_width - (toggle.x + toggle.width) ==
                         EnhancedHud::screen_height - EnhancedHud::panel_end,
                     "Bottom HUD horizontal padding differs from its vertical padding");
    }
    for (int x : {hud.left() - 12, hud.left() + EnhancedHud::dock_width + 12})
        check_assert(view.canvas.pixels[400 * 854 + x] != 0, "Battlefield missing beside bottom HUD");
    EnhancedControls wide(engine, true, 854, true);
    int owned = engine.world->player_i32(1, 0x37e);
    engine.world->select_add(owned, true, false, 1);
    wide.mouse_down(700, 350, true); wide.mouse_up(700, 350, true);
    Cell wide_goal{(700 - 8 + engine.camera_x) / 24, (350 - 25 + engine.camera_y) / 24};
    check_assert(engine.world->entities.int32(owned, 0x62) == wide_goal.index(), "Extended battlefield click mapping incorrect");
    SDL_Keymod previous_mod = SDL_GetModState();
    SDL_SetModState(SDL_KMOD_SHIFT);
    wide.mouse_down(620, 300, true); wide.mouse_up(620, 300, true);
    SDL_SetModState(previous_mod);
    check_assert(engine.world->entities.int32(owned, 0x62) == wide_goal.index(), "Shift-right-click replaced current order");
    view.render(engine, wide.ui_state());
    std::vector<uint8_t> capture;
    view.canvas.convert_to_rgba(engine.active_palette(), capture);
    SDL_Surface* surface = SDL_CreateSurfaceFrom(854, 480, SDL_PIXELFORMAT_ABGR8888, capture.data(), 854 * 4);
    check_assert(surface && SDL_SaveBMP(surface, "build/enhanced-widescreen.bmp"), "Widescreen capture failed");
    SDL_DestroySurface(surface);
    wide.mouse_down(20, 400, true);
    wide.mouse_up(20, 400, true);
    const Cell lower_side{(20 - 8 + engine.camera_x) / 24, (400 - 25 + engine.camera_y) / 24};
    check_assert(rw.entities.int32(owned, 0x62) == lower_side.index(),
                 "Exposed battlefield beside HUD did not accept a map order");
    const auto mini = hud.minimap();
    const int x = mini.x + mini.width - 8, y = mini.y + mini.height - 8;
    wide.mouse_down(x, y, false);
    wide.mouse_move(mini.x + mini.width - 2, mini.y + mini.height - 2);
    wide.minimap_drag();
    wide.mouse_up(mini.x + mini.width - 2, mini.y + mini.height - 2, false);
    check_assert(engine.camera_y / 24 > rw.height - 18 && engine.camera_x / 24 > 0 &&
                 rw.selection.head == owned, "Bottom minimap drag did not pan or changed selection");
    const auto grid = hud.action_grid();
    const auto click = [&](int x, int y) {
        wide.mouse_down(x, y, false);
        wide.mouse_up(x, y, false);
    };
    const auto action = [&](int id) {
        auto found = std::find(enhanced_action_layout.begin(), enhanced_action_layout.end(), id);
        check_assert(found != enhanced_action_layout.end(), "Missing action layout entry");
        const int index = static_cast<int>(found - enhanced_action_layout.begin());
        wide.ui_state().action_page = index / 16;
        click(grid.x + (index % 4) * EnhancedHud::action_cell + 12, grid.y + ((index % 16) / 4) * EnhancedHud::action_cell + 12);
    };
    action(31);
    check_assert(rw.entities.int16(owned, 0x1ec) == 3, "Bottom HUD stance did not reach existing handler");
    const auto second_page = hud.action_page_tab(1);
    const int original_handling = rw.entities.int32(owned, 0x102);
    rw.entities.set_i32(owned, 0x102, 2); // Make Pacify Animal available on page 2.
    click(second_page.x + 5, second_page.y + 5);
    check_assert(wide.ui_state().action_page == 1, "Compact action tab did not select page 2");
    const int original_mode = rw.entities.mode(owned);
    rw.entities.set_i32(owned, 0x13a, 0x66); // Show only non-page-2 actions while this unit is busy.
    engine.mouse_inside_window = false;
    view.render(engine, wide.ui_state());
    const auto tab_pixel = [&](const EnhancedHud::Region& tab) {
        return view.canvas.pixels[tab.y * view.canvas.width + tab.x];
    };
    const auto dock_color = EnhancedUI::colour(engine.active_palette(), 24, 20, 31);
    const auto toggle = hud.group_move_toggle();
    check_assert(wide.ui_state().action_page == 0 && tab_pixel(second_page) == dock_color,
                 "An empty page 2 stayed open or left a visible tab");
    check_assert(tab_pixel(hud.action_page_tab(0)) != dock_color && tab_pixel(toggle) != dock_color,
                 "Group Move vanished while the first page tab was still visible");
    click(second_page.x + 5, second_page.y + 5);
    check_assert(wide.ui_state().action_page == 0 && rw.selection.head == owned,
                 "A hidden page tab responded to a click");
    rw.entities.set_i32(owned, 0x13a, original_mode);
    view.render(engine, wide.ui_state());
    check_assert(wide.ui_state().action_page == 0 && tab_pixel(second_page) != dock_color,
                 "The page 2 tab did not return when Pacify Animal became available");
    click(second_page.x + 5, second_page.y + 5);
    check_assert(wide.ui_state().action_page == 1, "Restored page 2 tab did not respond");
    const auto first_page = hud.action_page_tab(0);
    click(first_page.x + 5, first_page.y + 5);
    check_assert(wide.ui_state().action_page == 0, "Compact action tab did not return to page 1");
    rw.entities.set_i32(owned, 0x102, original_handling);
    const auto inventory = hud.inventory();
    check_assert(!EnhancedUI::inventory_enabled(rw, {owned}, 2), "Third inventory slot was enabled");
    click(inventory.x + 8, inventory.y + 36);
    check_assert(rw.selection.head == owned && engine.armed_command == WarWindEngine::ArmedCommand::none(),
                 "Disabled inventory slot changed selection or targeting");

    int other = rw.live_entity_head;
    while (other && (other == owned || rw.entities.category(other) != 1 ||
                     rw.entities.int32(other, 0x4a) != rw.local_player ||
                     rw.is_hero_type_45a810(rw.entities.type(other), rw.entity_faction(other))))
        other = rw.entities.int32(other, 0x96);
    check_assert(other != 0, "Group HUD fixture has no non-hero unit");
    check_assert(EnhancedUI::portrait_unit(rw, {other, owned}) == owned,
                 "Portrait priority ignored a hero after the first unit");
    rw.select_add(other, false, false, rw.local_player);
    const auto group = rw.selected_entities();
    check_assert(group.size() == 2 && EnhancedUI::portrait_unit(rw, group) == owned,
                 "Group portrait did not favor the selected hero");
    action(29);
    check_assert(rw.entities.int16(owned, 0x1ec) == 1 && rw.entities.int16(other, 0x1ec) == 1,
                 "HUD stance did not apply to the entire group");
    const auto info = hud.details();
    click(info.x + 4 + (group.front() == other ? 0 : 44) + 10, info.y + 14);
    check_assert(rw.selected_entities() == std::vector<int32_t>{other},
                 "Clicking a group portrait did not select that unit");

    rw.select_add(owned, true, false, rw.local_player);
    wide.key(SDLK_S, SDL_KMOD_NONE);
    const Cell start{rw.entities.x(owned), rw.entities.y(owned)};
    struct MinimapPoint { int x; int y; Cell tile; };
    std::vector<MinimapPoint> targets;
    for (int dy = 0; dy < mini.height && targets.size() < 2; ++dy) {
        for (int dx = 0; dx < mini.width && targets.size() < 2; ++dx) {
            const Cell tile{dx * 128 / mini.width, dy * 128 / mini.height};
            if (tile == start || std::abs(tile.x - start.x) > 8 || std::abs(tile.y - start.y) > 8 ||
                !rw.passable(owned, tile.x, tile.y) || !rw.can_reach(start.x, start.y, tile.x, tile.y)) continue;
            targets.push_back({mini.x + dx, mini.y + dy, tile});
        }
    }
    check_assert(targets.size() == 2, "Minimap order fixture needs two reachable tiles");
    const auto [mx, my, move_tile] = targets[0];
    const auto [ax, ay, attack_tile] = targets[1];
    const auto camera_before = std::pair{engine.camera_x, engine.camera_y};

    wide.key(SDLK_M, SDL_KMOD_NONE);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() && rw.hud_order_mode == 0,
                 "M did not arm the Enhanced Move command");
    const int previous_goal = rw.entities.int32(owned, 0x62);
    wide.mouse_down(mx, my, false);
    wide.mouse_up(20, 100, false);
    check_assert(rw.entities.int32(owned, 0x62) == previous_goal && EnhancedUI::minimap_targeting(engine),
                 "Releasing outside the minimap issued an order or disarmed Move");
    wide.mouse_down(mx, my, false);
    wide.mouse_move(ax, ay);
    wide.minimap_drag();
    wide.mouse_up(mx, my, false);
    check_assert(rw.entities.int32(owned, 0x62) == move_tile.index() &&
                 std::pair{engine.camera_x, engine.camera_y} == camera_before,
                 "Minimap Move did not order the mapped offscreen tile or panned the camera");

    action(1);
    check_assert(engine.armed_command.kind == WarWindEngine::ArmedCommandKind::Attack,
                 "Attack icon did not arm the same attack-move mode as A");
    click(ax, ay);
    check_assert(rw.entities.mode(owned) == 0 && rw.entities.int32(owned, 0x62) == attack_tile.index() &&
                 engine.dest_marker_cell == attack_tile,
                 "Attack icon on the minimap fired at terrain instead of starting attack-move");
    wide.key(SDLK_A, SDL_KMOD_NONE);
    click(mx, my);
    check_assert(rw.entities.mode(owned) == 0 && rw.entities.int32(owned, 0x62) == move_tile.index() &&
                 engine.dest_marker_cell == move_tile,
                 "A followed by a minimap click did not start attack-move");

    wide.key(SDLK_S, SDL_KMOD_NONE);
    wide.key(SDLK_W, SDL_KMOD_NONE);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::patrol(),
                 "W did not arm the Enhanced Waypoint Move command");
    click(mx, my);
    click(ax, ay);
    check_assert(rw.command_bar.waypoint_count == 3 && rw.command_bar.waypoints[1] == move_tile &&
                 rw.command_bar.waypoints[2] == attack_tile,
                 "Minimap waypoints did not preserve their order or mapped tiles");
    click(ax, ay);
    check_assert(rw.command_bar.waypoint_count == 0 &&
                 engine.armed_command == WarWindEngine::ArmedCommand::none() &&
                 rw.entities.int32(owned, 0x1c) == move_tile.x && rw.entities.int32(owned, 0x20) == move_tile.y &&
                 rw.entities.int32(owned, 0x24) == attack_tile.x && rw.entities.int32(owned, 0x28) == attack_tile.y &&
                 std::pair{engine.camera_x, engine.camera_y} == camera_before,
                 "Minimap waypoints failed to submit the existing route or moved the camera");

    check_assert(!EnhancedOrders::can_attack_ground(rw, owned),
                 "Attack Ground is available for a unit without ground damage");
    wide.key(SDLK_E, SDL_KMOD_NONE);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::none(),
                 "Unavailable Attack Ground armed targeting");
    const int cannon = rw.place_vehicle(0x2e, move_tile.x, move_tile.y, 180, rw.local_player);
    check_assert(cannon != 0, "Ground attack fixture could not place a Cannon");
    rw.entities.set_int32(cannon, 0x4a, rw.local_player);
    rw.select_add(cannon, false, false, rw.local_player);
    check_assert(EnhancedUI::unit_action_id(1, 3, EnhancedUI::action_mask(rw), EnhancedUI::hero_abilities(rw)) == -1,
                 "Page 2 slot D showed a command with a Cannon selected");
    auto classic_attack = std::make_unique<MovementWorld>(rw);
    classic_attack->select_add(cannon, true, false, rw.local_player);
    classic_attack->dispatch_targeted_order(attack_tile, 1, 0, 0);

    const int other_order = rw.entities.int32(owned, 0x62);
    const int other_mode = rw.entities.mode(owned);
    wide.key(SDLK_E, SDL_KMOD_NONE);
    check_assert(wide.ui_state().attack_ground,
                 "E did not arm Attack Ground with an eligible Cannon selected");
    click(ax, ay);
    check_assert(rw.entities.mode(cannon) == 1 && rw.entities.int32(cannon, 0xb6) == 0 &&
                 rw.entities.int32(cannon, 0x146) == classic_attack->entities.int32(cannon, 0x146) &&
                 rw.entities.int32(cannon, 0x142) == classic_attack->entities.int32(cannon, 0x142) &&
                 rw.entities.int32(owned, 0x62) == other_order && rw.entities.mode(owned) == other_mode,
                 "Attack Ground did not match the original ground order for the Cannon alone");

    rw.select_add(owned, true, false, rw.local_player);
    rw.select_add(other, false, false, rw.local_player);
    wide.key(SDLK_S, SDL_KMOD_NONE);
    click(toggle.x + 5, toggle.y + 5);
    check_assert(wide.ui_state().group_move && hud.action_back().y + hud.action_back().height <= toggle.y,
                 "Group Move toggle did not enable or overlaps the submenu back button");
    view.render(engine, wide.ui_state());
    check_assert(view.canvas.pixels[toggle.y * view.canvas.width + toggle.x] == 0x4d,
                 "Active Group Move toggle has no active border");

    auto original_formation = std::make_unique<MovementWorld>(rw);
    original_formation->formation_modifier = true;
    check_assert(original_formation->ground_order(move_tile, rw.local_player, 0), "Original formation fixture failed");
    wide.key(SDLK_M, SDL_KMOD_NONE);
    click(mx, my);
    for (int unit : group) {
        check_assert(rw.entities.mode(unit) == 0x82 &&
                     rw.entities.int32(unit, 0x62) == original_formation->entities.int32(unit, 0x62) &&
                     rw.entities.int32(unit, 0x20a) == original_formation->entities.int32(unit, 0x20a),
                     "Move with the toggle active did not keep the original formation and speed");
    }
    check_assert(rw.entities.int32(owned, 0x62) != rw.entities.int32(other, 0x62),
                 "Group Move sent both units to the same tile");

    // Right-click an empty tile while holding Shift, then finish the earlier orders separately.
    engine.camera_x = 0;
    engine.camera_y = 0;
    rw.camera_cell = {0, 0};
    view.render(engine, wide.ui_state());
    int queue_x = 0, queue_y = 0;
    Cell queue_goal{};
    for (int cy = 1; cy < 14 && !queue_x; ++cy) {
        for (int cx = 1; cx < 20 && !queue_x; ++cx) {
            const Cell tile{cx, cy};
            const int px = 20 + cx * 24, py = 37 + cy * 24;
            if (tile == move_tile || rw.is_special_order_scenery(tile) ||
                rw.occupants[tile.index()] != 0 || !rw.passable(owned, cx, cy) ||
                EnhancedUI::battlefield_hit(engine, px, py)) continue;
            queue_x = px;
            queue_y = py;
            queue_goal = tile;
        }
    }
    check_assert(queue_x != 0, "Formation queue fixture needs an empty ground tile");
    const auto mods = SDL_GetModState();
    SDL_SetModState(SDL_KMOD_SHIFT);
    wide.mouse_down(queue_x, queue_y, true);
    wide.mouse_up(queue_x, queue_y, true);
    SDL_SetModState(mods);
    check_assert(rw.entities.mode(owned) == 0x82 && rw.entities.mode(other) == 0x82 &&
                 rw.entities.int32(owned, 0x62) == original_formation->entities.int32(owned, 0x62),
                 "Queued formation replaced the active order");
    const auto finish_previous_move = [&](int unit) {
        rw.post(unit, 0x69, 0, 0);
        rw.pending_requests.remove_requests(unit);
        rw.set_flag(unit, 0x14e, 0x2000, false);
    };
    finish_previous_move(owned);
    wide.tick();
    check_assert(rw.entities.mode(owned) == 0 && rw.entities.mode(other) == 0x82,
                 "Queued formation started before the group was ready");
    finish_previous_move(other);
    auto queued_reference = std::make_unique<MovementWorld>(rw);
    queued_reference->formation_modifier = true;
    check_assert(queued_reference->ground_order(queue_goal, rw.local_player, 0), "Queued formation reference failed");
    rw.select_add(cannon, true, false, rw.local_player);
    wide.tick();
    check_assert(rw.selected_entities() == std::vector<int32_t>{cannon}, "Queued formation changed the current selection");
    check_assert(rw.entities.mode(owned) == 0x82 && rw.entities.mode(other) == 0x82 &&
                 rw.entities.int32(owned, 0x62) == queued_reference->entities.int32(owned, 0x62) &&
                 rw.entities.int32(other, 0x62) == queued_reference->entities.int32(other, 0x62),
                 "Queued formation did not preserve offsets after the group was ready");
    click(toggle.x + 5, toggle.y + 5);
    check_assert(!wide.ui_state().group_move, "Group Move toggle did not turn off");
    rw.clear_selection();
    wide.mouse_move(toggle.x + 5, toggle.y + 5);
    view.render(engine, wide.ui_state());
    check_assert(tab_pixel(first_page) == dock_color && tab_pixel(toggle) == dock_color &&
                 !EnhancedUI::hud_tooltip(engine, hud, wide.ui_state()),
                 "Group Move still rendered or showed a tooltip while the pager was hidden");
    click(toggle.x + 5, toggle.y + 5);
    check_assert(!wide.ui_state().group_move, "Hidden Group Move toggle responded to a click");
    std::cout << "Enhanced attack-move, Attack Ground, formation toggle, queues and minimap orders passed\n";
}

void verify_enhanced_resource_orders(WarWindEngine& engine) {
    check_assert(enhanced_action_id(0, 9, 1u << 13) == 13 &&
                 enhanced_action_id(0, 9, (1u << 13) | (1u << 15)) == 15 &&
                 enhanced_action_id(1, 5, (1u << 13) | (1u << 15)) == 13 &&
                 enhanced_action_id(1, 5, 1u << 13) == -1 &&
                 enhanced_action_id(0, 11, 1u << 5) == 5 &&
                 enhanced_action_id(0, 12, (1u << 3) | (1u << 11)) == 11 &&
                 enhanced_action_id(0, 11, 1u << 4) == 4 &&
                 enhanced_action_id(0, 12, 1u << 3) == 3,
                 "Enhanced action alternatives selected the wrong command");
    engine.camp_faction = 2;
    engine.camp_mission = 0;
    check_assert(engine.start_mission(13, true), "Resource order mission failed to start");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.mouse_inside_window = false;
    EnhancedView view;
    EnhancedControls controls(engine, true, view.canvas.width, true);
    auto& world = *engine.world;
    const int leader = world.player_i32(world.local_player, 0x37e);
    int carrier = 0;
    Cell pile{};
    const auto distance_to = [&](int unit, Cell cell) {
        const int dx = world.entities.x(unit) - cell.x;
        const int dy = world.entities.y(unit) - cell.y;
        return dx * dx + dy * dy;
    };
    for (int unit = world.live_entity_head; unit && !carrier; unit = world.entities.int32(unit, 0x96)) {
        if (unit == leader || world.entities.category(unit) != 1 ||
            world.entities.int32(unit, 0x4a) != world.local_player) continue;
        world.set_flag(unit, 0x14e, 4, true); // Grant a cargo slot if this fixture lacks one.
        if (world.entities.int32(unit, 0xba)) continue;
        const Cell origin{world.entities.x(unit), world.entities.y(unit)};
        for (int direction = 0; direction < 8; ++direction) {
            const Cell cell = origin.step(direction).step(direction);
            if (!cell.in_bounds() || distance_to(unit, cell) >= distance_to(leader, cell) ||
                world.sight_hidden(cell.x / 2, cell.y / 2) || !world.passable(unit, cell.x, cell.y) ||
                !world.can_reach(origin.x, origin.y, cell.x, cell.y) ||
                world.occupants[static_cast<size_t>(cell.index())]) continue;
            carrier = unit;
            pile = cell;
            break;
        }
    }
    check_assert(carrier != 0, "Resource fixture could not place a nearby loose pile");
    const auto resource = world.make_item(14, pile.x, pile.y, 60);
    check_assert(resource.has_value(), "Could not create loose resource fixture");
    world.insert_occupant(*resource, pile.x, pile.y);
    world.select_add(leader, true, false, world.local_player);
    world.select_add(carrier, false, false, world.local_player);
    const int leader_destination = world.entities.int32(leader, 0x62);
    view.render(engine, controls.ui_state());
    const auto drawn = std::find_if(engine.drawn_hits.begin(), engine.drawn_hits.end(),
                                   [&](const auto& hit) { return hit.id == *resource; });
    check_assert(drawn != engine.drawn_hits.end(), "Resource fixture did not render");
    const int x = drawn->x + drawn->w / 2;
    const int y = drawn->y + drawn->h / 2;
    controls.mouse_down(x, y, true);
    controls.mouse_up(x, y, true);
    check_assert(world.entities.int32(carrier, 0x62) == pile.index() &&
                 world.entities.int32(leader, 0x62) == leader_destination && !world.entities.int32(carrier, 0xba),
                 "Resource click did not send only the nearest carrier");
    for (int i = 0; i < 90 && world.entities.int32(carrier, 0xba) != *resource; ++i)
        controls.step();
    check_assert(world.entities.int32(carrier, 0xba) == *resource &&
                 !world.occupant(7, pile.x, pile.y), "Carrier did not pick up resource upon arrival");

    world.select_add(carrier, true, false, world.local_player);
    const EnhancedHud hud{view.canvas.width};
    const auto inventory = hud.inventory();
    controls.mouse_move(inventory.x + 5, inventory.y + 5);
    const auto item_tooltip = EnhancedUI::hud_tooltip(engine, hud, controls.ui_state());
    check_assert(item_tooltip && item_tooltip->title == "Resources" && item_tooltip->detail == "Amount: 60" &&
                 item_tooltip->anchor.x == inventory.x, "Carried resource tooltip did not identify the inventory item");
    const auto inventory_click = [&](bool right) {
        controls.mouse_down(inventory.x + 5, inventory.y + 5, right);
        controls.mouse_up(inventory.x + 5, inventory.y + 5, right);
    };
    inventory_click(false);
    check_assert(world.entities.int32(carrier, 0xba) == *resource,
                 "Left-click consumed a resource bundle with no active use");
    inventory_click(true);
    check_assert(EnhancedUI::targeted_inventory_item(engine, controls.ui_state().inventory) == *resource &&
                 world.entities.int32(carrier, 0xba) == *resource,
                 "Right-click did not reserve the item for a targeted drop");

    Cell drop_tile{};
    bool found_drop_tile = false;
    for (int direction = 0; direction < 8 && !found_drop_tile; ++direction) {
        const Cell candidate = pile.step(direction).step(direction);
        if (!candidate.in_bounds() || world.occupants[candidate.index()] || !world.passable(carrier, candidate.x, candidate.y) ||
            !world.can_reach(pile.x, pile.y, candidate.x, candidate.y)) continue;
        const int px = 20 + candidate.x * 24 - engine.camera_x;
        const int py = 37 + candidate.y * 24 - engine.camera_y;
        if (px < 8 || px >= view.canvas.width - 8 || py < 25 || py >= EnhancedHud::top) continue;
        drop_tile = candidate;
        found_drop_tile = true;
    }
    check_assert(found_drop_tile, "Inventory drop fixture has no reachable visible destination");
    const int drop_x = 20 + drop_tile.x * 24 - engine.camera_x;
    const int drop_y = 37 + drop_tile.y * 24 - engine.camera_y;
    controls.mouse_move(drop_x, drop_y);
    engine.mouse_inside_window = true;
    EnhancedUI::State baseline;
    view.render(engine, baseline);
    const auto normal = view.canvas.pixels;
    view.render(engine, controls.ui_state());
    const auto slot_corner = static_cast<size_t>(inventory.y * view.canvas.width + inventory.x);
    bool cursor_icon_visible = false;
    for (int row = drop_y + 10; row < drop_y + 24; ++row)
        for (int col = drop_x + 12; col < std::min(drop_x + 24, view.canvas.width); ++col)
            if (normal[row * view.canvas.width + col] != view.canvas.pixels[row * view.canvas.width + col])
                cursor_icon_visible = true;
    check_assert(view.canvas.pixels[slot_corner] != normal[slot_corner] && cursor_icon_visible,
                 "Targeted drop did not disable its slot or attach the item sprite to the cursor");

    controls.mouse_down(drop_x, drop_y, false);
    controls.mouse_up(drop_x, drop_y, false);
    check_assert(!controls.ui_state().inventory.target && controls.ui_state().inventory.dropping_item == *resource &&
                 world.entities.int32(carrier, 0x62) == drop_tile.index() && world.entities.int32(carrier, 0xba) == *resource,
                 "Confirming the drop did not send the carrier to the tile with its item");
    for (int tick = 0; tick < 90 && world.entities.int32(carrier, 0xba) == *resource; ++tick)
        controls.step();
    check_assert(!world.entities.int32(carrier, 0xba) && world.occupant(7, drop_tile.x, drop_tile.y) == *resource &&
                 world.entities.x(carrier) == drop_tile.x && world.entities.y(carrier) == drop_tile.y &&
                 world.entities.int32(*resource, 0x62) == 60,
                 "Carrier did not place the unchanged item on the clicked tile after arriving");
    controls.mouse_move(inventory.x + 5, inventory.y + 5);
    check_assert(!EnhancedUI::hud_tooltip(engine, hud, controls.ui_state()), "Empty inventory showed a tooltip after the item was dropped");
    view.render(engine, controls.ui_state());
    check_assert(std::any_of(engine.drawn_hits.begin(), engine.drawn_hits.end(),
                            [&](const auto& hit) { return hit.id == *resource; }),
                 "Dropped item did not render");
    const auto kit = world.make_item(1, drop_tile.x, drop_tile.y, 3);
    check_assert(kit.has_value(), "Could not make a Medical Kit for the inventory use check");
    world.entities.set_i32(carrier, 0xba, *kit);
    world.set_flag(*kit, 0x56, 0x20, true);
    world.entities.set_i32(carrier, 0xca, std::max(1, world.entity_value(carrier) - 20));
    auto reference = std::make_unique<MovementWorld>(world);
    reference->click_inventory_item(*kit, carrier, 0);
    inventory_click(false);
    check_assert(world.entities.int32(*kit, 0x62) == 2 && world.entities.int32(carrier, 0xba) == *kit &&
                 world.entities.int32(carrier, 0xca) == reference->entities.int32(carrier, 0xca),
                 "Left-click did not use precisely one Medical Kit charge with its original healing");
    world.entities.set_i32(carrier, 0xca, std::max(1, world.entity_value(carrier) - 20));
    controls.key(SDLK_7, SDL_KMOD_NONE);
    check_assert(world.entities.int32(*kit, 0x62) == 2, "Top-row 7 used an inventory item");
    controls.key(SDLK_KP_7, SDL_KMOD_NONE);
    check_assert(world.entities.int32(*kit, 0x62) == 1, "Numpad 7 did not use inventory slot 1");

    int second_carrier = 0;
    for (int unit = world.live_entity_head; unit && !second_carrier; unit = world.entities.int32(unit, 0x96)) {
        if (world.entities.category(unit) != 1 || !EnhancedUI::stance_available(world, unit)) continue;
        const int capacity = world.cargo_slot_count(unit);
        const bool has_extra_slot = (world.entities.int32(unit, 0x14e) & 4) != 0;
        if (capacity + !has_extra_slot >= 2) second_carrier = unit;
    }
    const auto device = world.make_item(12, drop_tile.x, drop_tile.y, 0);
    check_assert(second_carrier && device, "Numpad 8 fixture needs a second slot and a Teleport Device");
    world.set_flag(second_carrier, 0x14e, 4, true);
    world.entities.set_i32(second_carrier, 0xbe, *device);
    world.set_flag(*device, 0x56, 0x20, true);
    world.select_add(second_carrier, true, false, world.local_player);
    controls.key(SDLK_8, SDL_KMOD_NONE);
    check_assert(!controls.ui_state().inventory.target, "Top-row 8 armed an inventory item");
    controls.key(SDLK_KP_8, SDL_KMOD_NONE);
    const auto& target = controls.ui_state().inventory.target;
    check_assert(target && target->unit == second_carrier && target->slot == 1 &&
                 target->item == *device && !target->drop, "Numpad 8 did not target the item in inventory slot 2");
    std::cout << "Enhanced grid alternatives, nearest-unit pickup, inventory use, hotkeys and targeted drop passed\n";
}

void verify_enhanced_boarding(WarWindEngine& engine) {
    // Match the Classic Hover Pod boarding scenario above.
    engine.camp_faction = 2;
    engine.camp_mission = 0;
    engine.camp_level_number = 13;
    check_assert(engine.start_mission(13, true), "Enhanced boarding mission failed to start");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.mouse_inside_window = false;
    EnhancedView view;
    EnhancedControls controls(engine, true, view.canvas.width, true);
    auto& world = *engine.world;
    const int rider = world.player_i32(world.local_player, 0x37e);
    constexpr int pod = 3;
    const auto has_sprite = [&](int id) {
        return std::any_of(engine.drawn_hits.begin(), engine.drawn_hits.end(),
                           [id](const auto& hit) { return hit.id == id; });
    };
    view.render(engine, controls.ui_state());
    check_assert(has_sprite(rider) && has_sprite(pod), "Boarding fixture requires visible rider and Hover Pod");
    world.select_add(rider, true, false, world.local_player);
    view.render(engine, controls.ui_state());
    auto pod_sprite = std::find_if(engine.drawn_hits.begin(), engine.drawn_hits.end(),
                                   [](const auto& hit) { return hit.id == pod; });
    int x = pod_sprite->x + pod_sprite->w / 2;
    int y = pod_sprite->y + pod_sprite->h / 2;
    controls.mouse_move(x, y);
    check_assert(EnhancedUI::battlefield_hit(engine, x, y) == pod, "Hover Pod sprite is obstructed");
    auto cursor = world.resolve_mission_cursor_46e8e0(x, y, true, pod, MissionCursorState{});
    check_assert(cursor && cursor->res_id == 0x8001026du, "Classic cursor did not resolve to the boarding key");
    view.render(engine, controls.ui_state());
    auto expected = view.canvas;
    engine.cursor_tick = 0;
    auto key = engine.renderer.cached_frame(static_cast<int32_t>(cursor->res_id), 0);
    check_assert(key.has_value(), "Boarding key graphic unavailable");
    expected.blit(*key, x + key->x, y + key->y, true);
    engine.mouse_inside_window = true;
    view.render(engine, controls.ui_state());
    check_assert(view.canvas.pixels == expected.pixels, "Enhanced hover did not draw the Classic boarding key");

    controls.mouse_down(x, y, true);
    controls.mouse_up(x, y, true);
    const auto aboard = [&]() {
        for (int offset : {0xba, 0xbe, 0xc2, 0xc6})
            if (world.entities.int32(pod, offset) == rider) return true;
        return false;
    };
    check_assert(world.selection.head == rider && !aboard(), "Selection changed before the rider boarded");
    for (int tick = 0; tick < 40 && !aboard(); ++tick) {
        controls.step();
        if (!aboard()) check_assert(world.selection.head == rider, "Boarding approach selected the Hover Pod early");
    }
    check_assert(aboard() && world.entities.int32(pod, 0x4a) == world.local_player,
                 "Enhanced right-click did not board the Hover Pod");
    check_assert(world.selected_entities() == std::vector<int32_t>{pod} && world.selection.portrait == pod,
                 "Enhanced boarding did not transfer selection and portrait to the Hover Pod");
    engine.render_frame();
    check_assert(!has_sprite(rider) && has_sprite(pod), "Classic did not hide the boarded rider");
    view.render(engine, controls.ui_state());
    check_assert(!has_sprite(rider) && has_sprite(pod), "Enhanced still drew or hit-tested the boarded rider");
    const auto grid = EnhancedHud{view.canvas.width}.action_grid();
    const int slot_size = EnhancedHud::action_cell;
    controls.mouse_down(grid.x + slot_size + 8, grid.y + 3 * slot_size + 8, false);
    controls.mouse_up(grid.x + slot_size + 8, grid.y + 3 * slot_size + 8, false);
    check_assert(EnhancedUI::unload_targeting(engine) && engine.status_bar_text == "Left-click to unload here",
                 "Unload Vehicle did not arm targeting or display its prompt");

    const Cell origin{world.entities.x(pod), world.entities.y(pod)};
    auto destination = origin.step(2);
    for (int direction = 0; direction < 8; ++direction) {
        const Cell adjacent = origin.step(direction);
        if (world.passable(pod, adjacent.x, adjacent.y) && world.passable(rider, adjacent.x, adjacent.y)) {
            destination = adjacent;
            break;
        }
    }
    x = 8 + destination.x * 24 - engine.camera_x + 12;
    y = 25 + destination.y * 24 - engine.camera_y + 12;
    controls.mouse_move(x, y);
    engine.mouse_inside_window = false;
    view.render(engine, controls.ui_state());
    const int arrow_pixel = (y + 1) * view.canvas.width + x;
    const auto before_cursor = view.canvas.pixels[arrow_pixel];
    engine.mouse_inside_window = true;
    view.render(engine, controls.ui_state());
    check_assert(view.canvas.pixels[arrow_pixel] == 0x4d && before_cursor != view.canvas.pixels[arrow_pixel],
                 "Unload cursor did not draw its landing mark");
    controls.mouse_down(x, y, false);
    controls.mouse_up(x, y, false);
    check_assert(!EnhancedUI::unload_targeting(engine) && !aboard(),
                 "Left-click did not confirm the Hover Pod unload");
    check_assert(world.entities.int32(pod, 0x4a) == 0 &&
                 world.selected_entities() == std::vector<int32_t>{rider} && world.selection.portrait == rider,
                 "Immediate unload did not select the rider in place of the neutral Hover Pod");
    view.render(engine, controls.ui_state());
    check_assert(has_sprite(rider), "Unloaded passenger did not return to the battlefield");

    check_assert(engine.start_mission(13, true), "Deselect-before-boarding mission failed to start");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.mouse_inside_window = false;
    auto& next_world = *engine.world;
    const int next_rider = next_world.player_i32(next_world.local_player, 0x37e);
    next_world.select_add(next_rider, true, false, next_world.local_player);
    view.render(engine, controls.ui_state());
    pod_sprite = std::find_if(engine.drawn_hits.begin(), engine.drawn_hits.end(),
                              [](const auto& hit) { return hit.id == pod; });
    check_assert(pod_sprite != engine.drawn_hits.end(), "Deselect-before-boarding Hover Pod not visible");
    x = pod_sprite->x + pod_sprite->w / 2;
    y = pod_sprite->y + pod_sprite->h / 2;
    controls.mouse_down(x, y, true);
    controls.mouse_up(x, y, true);
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    for (int tick = 0; tick < 40 && next_world.entities.int32(pod, 0x4a) == 0; ++tick) controls.step();
    check_assert(next_world.entities.int32(pod, 0x4a) == next_world.local_player && next_world.selection.head == 0,
                 "Boarding overrode the player's deselection");

    next_world.select_add(pod, true, false, next_world.local_player);
    controls.key(SDLK_D, SDL_KMOD_NONE);
    check_assert(EnhancedUI::unload_targeting(engine), "D did not arm Unload Vehicle");
    const auto mini = EnhancedHud{view.canvas.width}.minimap();
    const Cell remote{next_world.entities.x(pod) + 4, next_world.entities.y(pod)};
    x = mini.x + (remote.x * mini.width + 127) / 128;
    y = mini.y + (remote.y * mini.height + 127) / 128;
    const auto [tx, ty] = EnhancedHud{view.canvas.width}.minimap_tile(x, y);
    controls.mouse_down(x, y, false);
    controls.mouse_up(x, y, false);
    check_assert(next_world.entities.mode(pod) == 0x10 && next_world.selection.head == pod &&
                 next_world.entities.int32(pod, 0x62) == Cell(tx, ty).index(),
                 "Minimap unload did not route to the mapped tile with the vehicle still selected");
    for (int tick = 0; tick < 180 && (next_world.entities.flags(next_rider) & 0x20) != 0; ++tick)
        controls.step();
    check_assert(next_world.selected_entities() == std::vector<int32_t>{next_rider} &&
                 next_world.selection.portrait == next_rider && (next_world.entities.flags(next_rider) & 0x20) == 0,
                 "Routed unload did not select the rider on arrival");
    std::cout << "Enhanced boarding and unload selection, cursors and passenger visibility passed\n";
}

void verify_enhanced_hero_and_pause(WarWindEngine& engine) {
    engine.camp_faction = 2;
    engine.camp_mission = 0;
    check_assert(engine.start_mission(13, true), "Hero grid mission failed to start");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    constexpr int width = 854;
    EnhancedControls controls(engine, true, width, true);
    auto& world = *engine.world;
    const int side = world.local_player;
    const int hero = world.player_i32(side, 0x37e);
    check_assert(!EnhancedUI::hero_abilities(world)[0], "Hero songs were available with no hero selected");
    world.select_add(hero, true, false, side);
    world.players.set_i32(side, 0x326, 3000);
    const auto abilities = EnhancedUI::hero_abilities(world);
    check_assert(abilities[0] && abilities[0]->message == 0x6d && abilities[0]->frame == 9 &&
                 abilities[1] && abilities[1]->message == 0x6c && abilities[1]->frame == 11 &&
                 !abilities[2] && !abilities[3],
                 "Overlord hero capability bits resolved to the wrong action slots");
    check_assert(EnhancedUI::unit_action_id(0, 10, 1u << 19, abilities) == 19,
                 "Work Song did not preserve a displaced Unload command in K");
    constexpr uint32_t buy_and_unload = (1u << 18) | (1u << 19);
    check_assert(EnhancedUI::unit_action_id(0, 10, buy_and_unload, abilities) == 18 &&
                 EnhancedUI::unit_action_id(1, 8, buy_and_unload, abilities) == 19,
                 "Buy Influence did not take K while preserving a displaced Unload on page 2");
    check_assert(EnhancedUI::unit_action_id(0, 6, 1u << 3, abilities) == 3,
                 "Magic Song did not preserve a displaced Build command in G");
    constexpr uint32_t explore_and_cast = (1u << 22) | (1u << 11);
    check_assert(EnhancedUI::unit_action_id(0, 6, explore_and_cast, abilities) == 22 &&
                 EnhancedUI::unit_action_id(1, 11, explore_and_cast, abilities) == 11,
                 "Explore Map did not take G while preserving a displaced Cast Spell on page 2");

    const EnhancedHud hud{width};
    const auto grid = hud.action_grid();
    const int x = grid.x + EnhancedHud::action_cell + 8;
    const int y = grid.y + 3 * EnhancedHud::action_cell + 8;
    world.players.set_i32(side, 0x326, 1750);
    const auto work_only = EnhancedUI::hero_abilities(world);
    check_assert(work_only[0] && work_only[0]->message == 0x6c && !work_only[1] &&
                 EnhancedUI::unit_action_id(0, 13, buy_and_unload, work_only) == 19 &&
                 EnhancedUI::unit_action_id(0, 10, buy_and_unload, work_only) == 18 &&
                 EnhancedUI::unit_action_id(1, 8, buy_and_unload, work_only) == -1,
                 "Work Song did not move into M after Magic Song became unavailable");
    world.players.set_i32(side, 0x326, 1000);
    const int flags = world.player_flags(side);
    controls.mouse_move(x + EnhancedHud::action_cell, y);
    check_assert(!EnhancedUI::hero_abilities(world)[0] && !EnhancedUI::hud_tooltip(engine, hud, controls.ui_state()),
                 "Unaffordable Songs still occupied action slots or had a tooltip");
    controls.mouse_down(x, y, false);
    controls.mouse_up(x, y, false);
    check_assert(world.player_i32(side, 0x326) == 1000 && world.player_flags(side) == flags,
                 "An unavailable Song changed the world");

    EnhancedView view;
    const auto portrait = hud.portrait();
    const int bar_x = portrait.x + 4;
    const int bar_width = portrait.width - 8;
    const int influence_y = portrait.y + portrait.height - 4 - EnhancedHud::portrait_bar_height;
    const int health_y = influence_y - EnhancedHud::portrait_bar_gap - EnhancedHud::portrait_bar_height;
    const auto pixel = [&](int px, int py) { return view.canvas.pixels[py * width + px]; };
    const auto shows_bar_label = [&](const std::string& value, int y) {
        Canvas8 label(bar_width, EnhancedHud::portrait_bar_height);
        label.draw_text_centered(value, engine.font_normal, 0, 1, bar_width);
        bool drew_label = false;
        for (int row = 0; row < label.height; ++row) {
            for (int col = 0; col < bar_width; ++col) {
                const auto glyph = label.pixels[row * bar_width + col];
                if (glyph == 0) continue;
                if (pixel(bar_x + col, y + row) != glyph) return false;
                drew_label = true;
            }
        }
        return drew_label;
    };
    engine.mouse_inside_window = true;
    view.render(engine, controls.ui_state());
    const auto empty_slot_border = pixel(grid.x + EnhancedHud::action_cell, grid.y + 3 * EnhancedHud::action_cell);
    const auto influence_yellow = EnhancedUI::colour(engine.active_palette(), 240, 200, 28);
    const auto trim = EnhancedUI::colour(engine.active_palette(), 112, 90, 121);
    check_assert(pixel(bar_x, health_y) == 0x4d &&
                 pixel(bar_x + 10, influence_y) == influence_yellow &&
                 pixel(bar_x + 32, influence_y) != influence_yellow &&
                 shows_bar_label("1000/5000", influence_y) &&
                 shows_bar_label(std::to_string(world.entities.int32(hero, 0xca)) + "/" +
                                 std::to_string(world.entity_value(hero)), health_y),
                 "Portrait bars failed to render");
    world.players.set_i32(side, 0x326, 3000);
    const int hero_hp = world.entities.int32(hero, 0xca);
    world.entities.set_i32(hero, 0xca, hero_hp - 10);
    controls.mouse_move(x, y);
    view.render(engine, controls.ui_state());
    const auto work_tip = EnhancedUI::hud_tooltip(engine, hud, controls.ui_state());
    check_assert(work_tip && work_tip->title == "Work Song" && pixel(grid.x + 4, grid.y - 7) == trim &&
                 pixel(grid.x + EnhancedHud::action_cell, grid.y + 3 * EnhancedHud::action_cell) != empty_slot_border &&
                 pixel(bar_x + 32, influence_y) == influence_yellow && shows_bar_label("3000/5000", influence_y) &&
                 shows_bar_label(std::to_string(hero_hp - 10) + "/" + std::to_string(world.entity_value(hero)), health_y),
                 "Portrait labels did not update after changing health and Influence");
    world.entities.set_i32(hero, 0xca, hero_hp);
    controls.mouse_down(x, y, false);
    controls.mouse_up(x, y, false);
    check_assert(world.player_i32(side, 0x326) == 1750 &&
                 (static_cast<uint32_t>(world.player_flags(side)) & 0x40000000u) != 0,
                 "Hero slot N did not invoke the original Work Song payment and effect");
    const auto after_cast = EnhancedUI::hero_abilities(world);
    check_assert(after_cast[0] && after_cast[0]->message == 0x6c && after_cast[0]->active && !after_cast[1],
                 "The remaining active Song did not repack after spending Influence");

    world.entities.set_i32(hero, 0x122, 1);
    const int action_row = grid.y + 2 * EnhancedHud::action_cell + 8;
    controls.mouse_down(x, action_row, false);
    controls.mouse_up(x, action_row, false);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() && world.hud_order_mode == 0x72,
                 "Page 1 slot J did not arm Persuade");
    world.players.set_i32(side, 0x2f2, 2500);
    controls.mouse_down(x + EnhancedHud::action_cell, action_row, false);
    controls.mouse_up(x + EnhancedHud::action_cell, action_row, false);
    check_assert(world.player_i32(side, 0x326) == 2750 && world.player_i32(side, 0x2f2) == 500,
                 "Page 1 slot K did not buy 1,000 Influence");

    const int explore_x = grid.x + 2 * EnhancedHud::action_cell + 8;
    const int explore_y = grid.y + EnhancedHud::action_cell + 8;
    controls.mouse_down(explore_x, explore_y, false);
    controls.mouse_up(explore_x, explore_y, false);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 (world.possession_marker & 0xffff) == 7, "Page 1 slot G did not arm Explore Map");
    controls.key(SDLK_S, SDL_KMOD_NONE);

    controls.key(SDLK_F10, SDL_KMOD_NONE);
    check_assert(engine.mission_modal == WarWindEngine::MissionModal::PauseMenu, "F10 did not open the pause menu");
    const int frame = engine.frame_number;
    controls.step();
    check_assert(engine.frame_number == frame, "Simulation advanced while the F10 menu was open");
    controls.key(SDLK_F10, SDL_KMOD_NONE);
    check_assert(engine.mission_modal == WarWindEngine::MissionModal::None && world.selection.head == hero,
                 "F10 did not return to the mission with selection intact");

    world.entities.set_int32(hero, 0xe6, 999);
    world.entities.set_int32(hero, 0x11e, 3);
    check_assert((EnhancedUI::action_mask(world) & (1u << 11)) != 0 && !world.ability_submenu_indices().empty(),
                 "Spell shortcut fixture cannot cast spells");
    controls.key(SDLK_C, SDL_KMOD_NONE);
    engine.handle_key_up(SDLK_C, SDL_KMOD_NONE);
    check_assert(engine.show_spell_submenu && !engine.submenu_icons.empty(),
                 "C did not open the Enhanced spell submenu");
    const auto targeted_spell = std::find_if(engine.submenu_icons.begin(), engine.submenu_icons.end(),
                                            [&](const auto& icon) {
        return icon.ability_index && world.tables.executable.int32(0x4c9660 + 36 * *icon.ability_index) == 0;
    });
    check_assert(targeted_spell != engine.submenu_icons.end(), "Spell shortcut fixture has no targeted spell");
    const int ability = *targeted_spell->ability_index;
    const auto letter = world.tables.executable.byte(0x4c3188 + 2 * 61 + ability);
    const auto key = static_cast<SDL_Keycode>(SDLK_A + letter - 'A');
    controls.key(key, SDL_KMOD_NONE);
    engine.handle_key_up(key, SDL_KMOD_NONE);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 world.hud_order_mode == world.tables.executable.int32(0x4c9658 + 36 * ability),
                 "The selected spell hotkey did not arm its target");
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);

    constexpr int builder = 4;
    world.entities.set_i32(builder, 0, 35); // Overlord Herdsman.
    world.entities.set_i32(builder, 0x4a, side);
    world.entities.set_i32(builder, 0x13a, 0);
    world.entities.set_i32(builder, 0x10a, 3);
    world.entities.set_i32(builder, 0x10e, 3);
    const bool enforce_costs = world.order_costs_enforced;
    world.order_costs_enforced = false;
    world.select_add(builder, true, false, side);
    check_assert((EnhancedUI::action_mask(world) & (1u << 3)) != 0,
                 "Construction shortcut fixture cannot build");
    controls.key(SDLK_B, SDL_KMOD_NONE);
    engine.handle_key_up(SDLK_B, SDL_KMOD_NONE);
    check_assert(engine.show_build_submenu && !engine.submenu_icons.empty(),
                 "B did not open the Enhanced construction submenu");
    const auto building = std::find_if(engine.submenu_icons.begin(), engine.submenu_icons.end(), [](const auto& icon) {
        return icon.affordable && icon.construction_entry && icon.construction_entry->kind == 3 &&
               icon.construction_entry->index >= 11 && icon.construction_entry->index < 19;
    });
    check_assert(building != engine.submenu_icons.end(), "Build shortcut fixture has no affordable building");
    const auto build_letter = world.tables.executable.byte(0x4c3188 + 61 + 9 + building->construction_entry->index);
    const auto build_key = static_cast<SDL_Keycode>(SDLK_A + build_letter - 'A');
    controls.key(build_key, SDL_KMOD_NONE);
    engine.handle_key_up(build_key, SDL_KMOD_NONE);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 world.command_bar.targeting_placement == 1,
                 "The selected building hotkey did not arm placement");
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    world.select_add(builder, true, false, side);
    const auto click = [&](int px, int py) {
        controls.mouse_down(px, py, false);
        controls.mouse_up(px, py, false);
    };
    const auto actions = EnhancedUI::action_grid(engine, controls.ui_state());
    int build_slot = 0;
    while (build_slot < 16 && EnhancedUI::unit_action_id(0, build_slot, actions.mask, actions.abilities) != 3)
        ++build_slot;
    check_assert(build_slot < 16, "Construction fixture has no Build button");
    const auto click_action = [&](int slot) {
        click(grid.x + (slot % 4) * EnhancedHud::action_cell + 8,
              grid.y + (slot / 4) * EnhancedHud::action_cell + 8);
    };
    click_action(build_slot);
    check_assert(engine.show_build_submenu && !engine.submenu_icons.empty(),
                 "Clicking Build did not open the construction submenu");
    const auto blueprint = std::find_if(engine.submenu_icons.begin(), engine.submenu_icons.end(), [&](const auto& icon) {
        return icon.affordable && icon.construction_entry && icon.construction_entry->kind == 3 &&
               world.tables.executable.byte(0x4c3188 + 61 + 9 + icon.construction_entry->index) == build_letter;
    });
    check_assert(blueprint != engine.submenu_icons.end(), "Build button submenu lost the affordable blueprint");
    const int blueprint_index = static_cast<int>(blueprint - engine.submenu_icons.begin());
    if (blueprint_index >= 16) {
        const auto page = hud.action_page_tab(blueprint_index / 16);
        click(page.x + 5, page.y + 5);
    }
    click_action(blueprint_index % 16);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 (world.possession_marker & 0xffff) == 20, "Clicking a blueprint did not arm construction placement");

    const int build_mode = world.hud_order_mode;
    const int build_type = world.command_bar.placement_type;
    const int build_cost = world.tables.executable.int32(world.building_descriptor(build_type) + 0x18);
    world.players.set_i32(side, 0x2f2, build_cost + 500);
    std::pair<int, int> build_point{}, blocked_point{};
    Cell build_cell{};
    view.render(engine, controls.ui_state());
    for (int px = width - 20; px >= 20 && !build_point.first; px -= 24) {
        for (int py = 49; py < EnhancedHud::top; py += 24) {
            world.update_placement_preview(px, py);
            const Cell target = world.construction_target_cell({
                (px - 8 + engine.camera_x) / 24, (py - 25 + engine.camera_y) / 24});
            if (world.placement_target_click_blocked()) blocked_point = {px, py};
            if (world.command_bar.placement_preview_color == 0x4d &&
                world.building_site_clear(builder, build_type, target.x - 1, target.y - 1) &&
                world.can_reach(world.entities.x(builder), world.entities.y(builder), target.x, target.y)) {
                build_point = {px, py};
                build_cell = target;
                break;
            }
        }
    }
    check_assert(build_point.first && blocked_point.first, "Construction fixture needs valid and invalid map tiles");
    controls.mouse_move(build_point.first, build_point.second);
    view.render(engine, controls.ui_state());
    const auto rect = world.command_bar.placement_rectangle;
    check_assert(pixel(rect[0], rect[1]) == world.command_bar.placement_preview_color,
                 "Enhanced view did not draw the construction footprint");
    click(blocked_point.first, blocked_point.second);
    check_assert(world.entities.mode(builder) != build_mode && world.command_bar.targeting_placement == 1,
                 "Invalid ground submitted an order or ended construction targeting");
    auto original_build = std::make_unique<MovementWorld>(world);
    original_build->command_target_click(original_build->prepare_construction_target(build_cell),
                                         build_point.first, build_point.second, 0);
    click(build_point.first, build_point.second);
    check_assert(world.entities.mode(builder) == build_mode &&
                 world.entities.mode(builder) == original_build->entities.mode(builder) &&
                 world.entities.int32(builder, 0x62) == original_build->entities.int32(builder, 0x62),
                 "Build button placement did not submit the original construction order");
    for (int tick = 0; tick < 180 && !world.occupant(3, build_cell.x, build_cell.y); ++tick)
        controls.step();
    const int construction = world.occupant(3, build_cell.x, build_cell.y);
    check_assert(construction && world.entities.type(construction) == build_type &&
                 world.player_i32(side, 0x2f2) == 500,
                 "The builder did not start construction and pay the original cost at the selected location");
    world.order_costs_enforced = enforce_costs;
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    world.select_add(builder, true, false, side);
    const auto info = hud.details();
    const auto skills = EnhancedUI::info_skills(world, {builder}, info);
    const auto build_skill = std::find_if(skills.begin(), skills.end(), [](const auto& skill) {
        return skill.kind == 2;
    });
    check_assert(build_skill != skills.end(), "Info tooltip fixture has no Building icon");
    controls.mouse_move(build_skill->area.x + 5, build_skill->area.y + 5);
    const auto skill_tip = EnhancedUI::hud_tooltip(engine, hud, controls.ui_state());
    check_assert(skill_tip && skill_tip->title == "Building Skill" &&
                 skill_tip->detail == "Level 3. Determines which buildings the unit can build.",
                 "Building icon tooltip did not show the original skill name, level, and purpose");
    controls.mouse_move(build_skill->area.x + 23, build_skill->area.y + 5);
    check_assert(EnhancedUI::hud_tooltip(engine, hud, controls.ui_state()).has_value(), "Hovering the skill rating lost its tooltip");
    view.render(engine, controls.ui_state());
    check_assert(pixel(info.x + 4, info.y - 7) == trim, "Info skill tooltip did not render above the panel");
    world.select_add(hero, false, false, side);
    check_assert(!EnhancedUI::hud_tooltip(engine, hud, controls.ui_state()), "A group selection showed a stale unit skill tooltip");
    std::cout << "Enhanced hero song slots, F10 pause menu, Build placement and build and spell hotkeys passed\n";
}

// The window as the Enhanced frontend presents it: the frame scaled to the
// output, then (with_ttf) the game text drawn from the TTF on top.
void capture_window(SDL_Renderer* renderer, EnhancedText& text, const Canvas8& canvas, const Palette& palette,
                    bool with_ttf, const std::string& path, const Canvas8* pointer = nullptr) {
    std::vector<uint8_t> pixels;
    (with_ttf ? text.prepare(canvas, palette) : canvas).convert_to_rgba(palette, pixels);
    SDL_Texture* frame = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, canvas.width, canvas.height);
    check_assert(frame != nullptr, "window capture texture failed");
    SDL_SetTextureScaleMode(frame, SDL_SCALEMODE_NEAREST);
    SDL_UpdateTexture(frame, nullptr, pixels.data(), canvas.width * 4);
    SDL_SetRenderLogicalPresentation(renderer, canvas.width, canvas.height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, frame, nullptr, nullptr);
    if (with_ttf) text.draw(canvas.width, canvas.height);
    if (with_ttf && pointer) {
        // The pointer layer above the text, as EnhancedApp shows it.
        std::vector<uint8_t> layer(pointer->pixels.size() * 4);
        for (size_t i = 0; i < pointer->pixels.size(); ++i) {
            const size_t c = pointer->pixels[i] * 3u;
            layer[i * 4] = palette.rgb[c];
            layer[i * 4 + 1] = palette.rgb[c + 1];
            layer[i * 4 + 2] = palette.rgb[c + 2];
            layer[i * 4 + 3] = pointer->pixels[i] ? 255 : 0;
        }
        SDL_Texture* top = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, pointer->width, pointer->height);
        check_assert(top != nullptr, "pointer capture texture failed");
        SDL_SetTextureScaleMode(top, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(top, SDL_BLENDMODE_BLEND);
        SDL_UpdateTexture(top, nullptr, layer.data(), pointer->width * 4);
        SDL_RenderTexture(renderer, top, nullptr, nullptr);
        SDL_DestroyTexture(top);
    }
    SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
    check_assert(shot && SDL_SaveBMP(shot, path.c_str()), "window capture failed");
    SDL_DestroySurface(shot);
    SDL_DestroyTexture(frame);
    SDL_SetRenderLogicalPresentation(renderer, canvas.width, canvas.height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
}

void verify_enhanced_ui(WarWindEngine& engine) {
    // Window captures go to an offscreen target the size of the default
    // Enhanced window, whatever the (dummy) window here is.
    SDL_Surface* target = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    check_assert(target != nullptr, "offscreen target failed");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(target);
    check_assert(renderer != nullptr, "offscreen renderer failed");
    struct Cleanup {
        SDL_Surface* s; SDL_Renderer* r;
        ~Cleanup() { SDL_DestroyRenderer(r); SDL_DestroySurface(s); }
    } cleanup{target, renderer};
    EnhancedText text(renderer);
    EnhancedView view;
    EnhancedControls controls(engine, true, 854, true);
    auto capture = [&](EnhancedView& view, const char* path) {
        controls.options_idle();
        view.render(engine, controls.ui_state());
        std::vector<uint8_t> pixels;
        view.canvas.convert_to_rgba(engine.active_palette(), pixels);
        auto* surface = SDL_CreateSurfaceFrom(view.canvas.width, 480, SDL_PIXELFORMAT_ABGR8888, pixels.data(), view.canvas.width * 4);
        check_assert(surface && SDL_SaveBMP(surface, path), "Enhanced UI capture failed");
        SDL_DestroySurface(surface);
        std::string stem(path);
        stem.resize(stem.size() - 4);
        capture_window(renderer, text, view.canvas, engine.active_palette(), false, stem + "-window-bitmap.bmp");
        capture_window(renderer, text, view.canvas, engine.active_palette(), true, stem + "-window-ttf.bmp", &view.pointer);
    };
    engine.options_handler.reset(); engine.active_overlay = WarWindEngine::Overlay::none();
    engine.screen = WarWindEngine::Screen::MainMenu;
    engine.mouse_pos = {0, 0};
    engine.mouse_inside_window = false;
    capture(view, "build/enhanced-menu.bmp");
    {
        // The language button: the next language each click, saved (to a
        // test file here) and used at the next start.
        auto& file = enhanced_i18n::choice_file();
        const auto user_file = file;
        file = "build/verify-language.txt";
        std::filesystem::remove(file);
        enhanced_i18n::load(engine.data_dir);
        enhanced::translations() = enhanced::Translations{};
        const auto& list = enhanced_i18n::available();
        check_assert(!list.empty() && list.front() == "en", "English is not the first language");
        const auto language_button = [&]() -> std::optional<EnhancedUI::Button> {
            for (const auto& b : EnhancedUI::buttons(engine, 854))
                if (b.action == EnhancedUI::language_action) return b;
            return std::nullopt;
        };
        const auto saved = [&] {
            std::ifstream f(file);
            std::string code;
            std::getline(f, code);
            return code;
        };
        if (list.size() > 1) {
            auto b = language_button();
            check_assert(b && b->label == "Language: English", "language button missing or mislabelled");
            const auto press = [&] {
                const int x = b->x + b->w / 2, y = b->y + b->h / 2;
                controls.mouse_down(x, y, false);
                controls.mouse_up(x, y, false);
            };
            press();
            check_assert(enhanced_i18n::current() == list[1] && saved() == list[1], "language button did not switch and save");
            check_assert(engine.screen == WarWindEngine::Screen::MainMenu && engine.active_overlay == WarWindEngine::Overlay::none(),
                         "language button reached the game's menu");
            b = language_button();
            const std::string name = enhanced_i18n::native_name(list[1]);
            check_assert(b && b->label.size() > name.size() &&
                         b->label.compare(b->label.size() - name.size(), name.size(), name) == 0,
                         "language button does not name the new language");
            capture(view, "build/enhanced-menu-language.bmp");
            if (!std::getenv("WW2_LANG")) {
                enhanced::translations() = enhanced::Translations{};
                enhanced_i18n::load(engine.data_dir);
                check_assert(enhanced_i18n::current() == list[1], "saved language not used at start");
            }
            for (size_t i = 1; i < list.size(); ++i) {
                b = language_button();
                press();
            }
            check_assert(enhanced_i18n::current() == "en" && saved() == "en", "language button did not come back to English");
        } else {
            check_assert(!language_button(), "language button without other languages");
        }
        enhanced::translations() = enhanced::Translations{};
        std::filesystem::remove(file);
        file = user_file;
        std::cout << "Enhanced language button: " << list.size() << " languages, switch, save and restore passed\n";
    }
    for (int width : {640, 854, 1280}) {
        for (const auto& b : EnhancedUI::buttons(engine, width)) {
            check_assert(b.x >= 0 && b.x + b.w <= width && b.y + b.h <= 480, "Menu layout escaped viewport");
            if (!b.enabled) continue;
            auto mapped = EnhancedUI::pointer(engine, width, b.x + b.w / 2, b.y + b.h / 2);
            check_assert(mapped == std::pair<int, int>{b.source_x, b.source_y}, "Menu render/input rectangles diverged");
        }
    }
    auto click = [&](int action) {
        auto buttons = EnhancedUI::buttons(engine, 854);
        auto b = std::find_if(buttons.begin(), buttons.end(), [=](const auto& item) { return item.action == action; });
        check_assert(b != buttons.end(), "Enhanced menu action missing");
        int x = b->x + b->w / 2, y = b->y + b->h / 2;
        controls.mouse_move(x, y);
        controls.mouse_down(x, y, false); controls.mouse_up(x, y, false);
    };
    auto main_pixels = view.canvas.pixels;
    click(7);
    check_assert(engine.active_overlay.kind == WarWindEngine::OverlayKind::LoadSave, "Widescreen load button failed");
    capture(view, "build/enhanced-load.bmp");
    check_assert(view.canvas.pixels[150 * 854 + 20] == main_pixels[150 * 854 + 20],
                 "Load dialog reverted the widescreen menu background");
    controls.key(SDLK_ESCAPE, SDL_KMOD_NONE);
    click(1);
    check_assert(engine.screen == WarWindEngine::Screen::Campaign && engine.options_handler && engine.options_handler->mode == 3,
                 "Widescreen campaign card failed to enter normal campaign options path");
    capture(view, "build/enhanced-campaign.bmp");
    {
        // The briefing box scrolls with the wheel and its scrollbar; no Up/Down buttons.
        for (const auto& b : EnhancedUI::buttons(engine, 854))
            check_assert(b.action != 31 && b.action != 32, "briefing Up/Down buttons still shown");
        const EnhancedUI::Briefing box(854);
        // A briefing longer than the box, so the scrollbar shows.
        const int script = engine.options_handler->script;
        for (int s = 0; s < 64 && static_cast<int>(EnhancedUI::briefing_lines(engine, 854).size()) <= EnhancedUI::Briefing::rows(); ++s)
            engine.options_handler->script = s;
        const int lines = static_cast<int>(EnhancedUI::briefing_lines(engine, 854).size());
        check_assert(lines > EnhancedUI::Briefing::rows(), "no briefing longer than the box to test scrolling");
        const int cx = box.x + box.width / 2, cy = EnhancedUI::Briefing::top + 40;
        check_assert(!controls.wheel(box.x - 4, cy, -1.0f), "wheel outside the briefing box scrolled it");
        check_assert(controls.wheel(cx, cy, -1.0f), "wheel over the briefing box was not taken");
        const int max_first = EnhancedUI::Briefing::max_first(lines);
        check_assert(EnhancedUI::briefing_first(engine) == std::min(3, max_first), "wheel did not scroll three lines");
        controls.wheel(cx, cy, 5.0f);
        check_assert(EnhancedUI::briefing_first(engine) == 0, "wheel scrolled past the top");
        if (lines > EnhancedUI::Briefing::rows()) {
            // Drag the thumb to the bottom of the track, then page up from below it... and above.
            const int tx = box.track_x() + 2;
            const auto [thumb_y, thumb_h] = EnhancedUI::Briefing::thumb(lines, 0);
            controls.mouse_down(tx, thumb_y + 2, false);
            controls.mouse_move(tx, EnhancedUI::Briefing::track_y + EnhancedUI::Briefing::track_h + 40);
            controls.mouse_up(tx, EnhancedUI::Briefing::track_y + EnhancedUI::Briefing::track_h + 40, false);
            check_assert(EnhancedUI::briefing_first(engine) == max_first, "dragging the thumb did not reach the end");
            controls.mouse_down(tx, EnhancedUI::Briefing::track_y + 1, false);
            controls.mouse_up(tx, EnhancedUI::Briefing::track_y + 1, false);
            check_assert(EnhancedUI::briefing_first(engine) == std::max(0, max_first - (EnhancedUI::Briefing::rows() - 1)),
                         "clicking the track above the thumb did not page up");
            capture(view, "build/enhanced-campaign-scrolled.bmp");
            EnhancedUI::set_briefing_first(engine, 0, lines);
        }
        engine.options_handler->script = script;
        std::cout << "Enhanced briefing scroll: " << lines << " lines, wheel"
                  << (lines > EnhancedUI::Briefing::rows() ? ", thumb drag and track paging" : "") << " passed\n";
    }
    {
        // In Chinese: Enhanced strings and the game's briefing from
        // catalogues (test text, not a translation), drawn as runs and
        // wrapped between characters.
        auto& t = enhanced::translations();
        const int script = engine.options_handler->script;
        const uint32_t id = static_cast<uint32_t>(0x4b0 + script);
        const std::string english = enhanced::as_utf8(engine.res0_string(static_cast<int32_t>(id)));
        t.language = "zh_CN";
        t.ui.add("", "CAMPAIGN BRIEFING", "战役简报");
        t.ui.add("", "Start game", "开始游戏");
        t.game.add(enhanced::game_context(id), english,
                   "目标：消灭地图上所有的Overlord单位，并且保护好你的首领（Leader）。如果首领阵亡，任务就失败了。"
                   "\n\n提示：先在营地附近建立防线，然后派出侦察兵寻找敌人的基地。敌人会从北方和东方同时进攻，"
                   "所以不要把全部兵力集中在一个地方。收集足够的资源以后，再训练更强大的部队。");
        check_assert(EnhancedUI::game_text(engine, static_cast<int32_t>(id)).rfind("目标", 0) == 0,
                     "game text translation not used");
        engine.mouse_pos = {0, 0};
        capture(view, "build/enhanced-campaign-zh.bmp");
        const EnhancedUI::Briefing box(854);
        const auto lines = EnhancedUI::briefing_lines(engine, 854);
        check_assert(lines.size() >= 4, "Chinese briefing was not wrapped");
        std::string joined;
        for (const auto& line : lines) {
            check_assert(enhanced_i18n::measure(line, engine.font_normal) <= box.text_width(),
                         "Chinese briefing line wider than the box: " + line);
            check_assert(line.rfind("，", 0) != 0 && line.rfind("。", 0) != 0 && line.rfind("）", 0) != 0,
                         "a line starts with closing punctuation: " + line);
            joined += line;
        }
        check_assert(joined.find("首领（Leader）。") != std::string::npos, "wrapping lost or reordered text");
        bool heading_run = false;
        for (int y = 44; y < 56 && !heading_run; ++y)
            heading_run = text_cell::is_run(text.cell(view.canvas, 22, y));
        check_assert(heading_run, "translated heading not drawn as a run");
        t = enhanced::Translations{};
        std::cout << "Enhanced translations: Chinese campaign screen (" << lines.size() << " briefing lines) passed\n";
    }
    {
        // The game's own dialogs: a translated entry goes through the game's
        // res0_string, wrapping and drawing as stand-ins, and is drawn as
        // the translation, with none of the stand-ins' pixels left.
        EnhancedGameText source;
        auto& t = enhanced::translations();
        const uint32_t id = static_cast<uint32_t>(0x4b0 + engine.options_handler->script);
        const std::string english = load_res0_string(engine.data_dir, id);
        const std::string zh = "目标：摧毁所有S.U.N.建筑，并且保护好你的首领（Leader）。\n\n"
                               "提示：敌人会从北方和东方同时进攻，所以不要把全部兵力集中在一个地方。";
        t.language = "zh_CN";
        t.game.add(enhanced::game_context(id), enhanced::as_utf8(english), zh);
        const std::string laid = engine.res0_string(static_cast<int32_t>(id));
        check_assert(laid != english && std::all_of(laid.begin(), laid.end(), [](char c) {
                         const auto b = static_cast<uint8_t>(c);
                         return b < 0x80 || enhanced::StandIns::stand_in(b);
                     }), "translation not handed to the game as stand-ins");
        const auto lines = engine.wrap_text(laid, 300, engine.font_normal);
        check_assert(lines.size() >= 4, "the game's wrapping did not break the stand-ins");
        constexpr uint8_t kPanel = 0x11;
        Canvas8 dialog(640, 480);
        dialog.clear(kPanel);
        std::string joined;
        for (size_t i = 0; i < lines.size(); ++i) {
            check_assert(Canvas8::measure_text(lines[i], engine.font_normal) <= 300, "a laid-out line is too wide");
            dialog.draw_text(lines[i], engine.font_normal, 150, 100 + static_cast<int32_t>(i) * 12, 300);
            if (lines[i].empty()) continue;
            const auto decoded = enhanced::stand_ins().decode(lines[i]);
            check_assert(decoded.has_value(), "a laid-out line was not recognised: " + lines[i]);
            joined += *decoded;
            const uint64_t cell = text.cell(dialog, 150, 100 + static_cast<int32_t>(i) * 12);
            check_assert(text_cell::is_run(cell), "a laid-out line is not drawn as the translation");
        }
        std::string flat = zh;
        flat.erase(std::remove(flat.begin(), flat.end(), '\n'), flat.end());
        check_assert(joined == flat, "decoded lines differ from the translation: " + joined);
        {
            const Canvas8& shown = text.prepare(dialog, engine.active_palette());
            check_assert(std::all_of(shown.pixels.begin(), shown.pixels.end(), [](uint8_t v) { return v == kPanel; }),
                         "stand-in pixels left on the frame");
        }
        capture_window(renderer, text, dialog, engine.active_palette(), true, "build/enhanced-dialog-zh-window-ttf.bmp");
        // Without the translation the game reads the original again.
        t = enhanced::Translations{};
        check_assert(engine.res0_string(static_cast<int32_t>(id)) == english, "the original text changed");
        // A translation that drops or changes a printf directive is not used.
        t.game.add(enhanced::game_context(0x3fb), "Lost: %d", "损失");
        t.game.add(enhanced::game_context(0x3fc), "Won: %d", "获胜：%d");
        check_assert(!enhanced::game_text_for_layout(0x3fb, "Lost: %d") &&
                     enhanced::game_text_for_layout(0x3fc, "Won: %d").has_value(), "printf directives not checked");
        t = enhanced::Translations{};
        enhanced::stand_ins().clear();
        std::cout << "Enhanced translations: the game's dialog text through stand-ins (" << lines.size()
                  << " lines), directives passed\n";
    }
    click(14);
    check_assert(engine.options_handler && engine.options_handler->game_panel, "Widescreen game-options button failed");
    capture(view, "build/enhanced-options.bmp");
    click(0);
    check_assert(engine.options_handler && !engine.options_handler->panel_open, "Apply options failed to return to briefing");
    click(0);
    check_assert(engine.screen == WarWindEngine::Screen::Mission && !engine.options_handler,
                 "Widescreen Start Game button failed to launch mission");
    capture(view, "build/enhanced-startup.bmp");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.active_overlay = WarWindEngine::Overlay::none();
    auto& w = *engine.world;
    int unit = w.player_i32(w.local_player, 0x37e);
    Cell from{w.entities.x(unit), w.entities.y(unit)};
    Cell to{engine.camera_x / 24 + 23, from.y};
    w.move_unit(unit, from, to);
    engine.update_sight();
    w.select_add(unit, true, false, w.local_player);
    engine.refresh_submenu_icons();
    view.render(engine, controls.ui_state());
    auto hit = std::find_if(engine.drawn_hits.begin(), engine.drawn_hits.end(), [=](const auto& item) { return item.id == unit; });
    check_assert(hit != engine.drawn_hits.end() && hit->x > 488, "Wide action-menu fixture not in added battlefield");
    int x = hit->x + hit->w / 2, y = hit->y + hit->h / 2;
    controls.mouse_down(x, y, false); controls.mouse_up(x, y, false);
    check_assert(engine.command_menu_entity == unit && !engine.command_menu_items.empty(), "Wide selected-unit menu missing");
    capture(view, "build/enhanced-actions.bmp");
    const auto with_actions = view.canvas.pixels;

    view.canvas = Canvas8(1000, 480);
    controls.set_width(view.canvas.width);
    view.render(engine, controls.ui_state());
    const auto move = std::find(enhanced_action_layout.begin(), enhanced_action_layout.end(), 0);
    check_assert(move != enhanced_action_layout.end() && (EnhancedUI::action_mask(w) & 1u),
                 "Move action unavailable in HUD fixture");
    const int slot = static_cast<int>(move - enhanced_action_layout.begin());
    controls.ui_state().action_page = slot / 16;
    const auto resized_grid = EnhancedHud{view.canvas.width}.action_grid();
    x = resized_grid.x + (slot % 4) * EnhancedHud::action_cell + 12;
    y = resized_grid.y + ((slot % 16) / 4) * EnhancedHud::action_cell + 12;
    controls.mouse_move(x, y);
    const auto tooltip = EnhancedUI::hud_tooltip(engine, EnhancedHud{view.canvas.width}, controls.ui_state());
    check_assert(tooltip && tooltip->title == engine.res0_string(0x66) && tooltip->anchor.x == resized_grid.x,
                 "Docked Move tooltip missing after resize");
    controls.mouse_down(x, y, false);
    controls.mouse_up(x, y, false);
    check_assert(engine.command_menu_entity == 0 && engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 w.selection.head == unit, "Docked Move action did not arm its command");

    view.canvas = Canvas8(854, 480);
    controls.set_width(view.canvas.width);
    engine.mouse_inside_window = false;
    view.render(engine, controls.ui_state());
    check_assert(std::equal(with_actions.begin() + 25 * 854, with_actions.begin() + EnhancedHud::top * 854,
                            view.canvas.pixels.begin() + 25 * 854),
                 "Docked actions changed the battlefield above the HUD");
    std::cout << "Enhanced launch/menu/briefing/options/startup/wide-action-menu checks passed\n";
}

void verify_enhanced_building_actions(WarWindEngine& engine) {
    engine.camp_faction = 2;
    engine.camp_mission = 0;
    check_assert(engine.start_mission(13, true), "Building action mission failed to start");
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.mouse_inside_window = false;
    auto& world = *engine.world;
    constexpr int headquarters_type = 11;
    const int leader = world.player_i32(world.local_player, 0x37e);
    int headquarters = 0;
    for (int row = 3; row < 12 && !headquarters; ++row) {
        for (int column = 3; column < 17; ++column) {
            const int x = engine.camera_x / 24 + column;
            const int y = engine.camera_y / 24 + row;
            if (!world.building_site_clear(leader, headquarters_type, x, y)) continue;
            const int hp = world.tables.executable.int32(world.building_descriptor(headquarters_type) + 4);
            headquarters = world.create_building(headquarters_type, x, y, hp, world.local_player).value_or(0);
            break;
        }
    }
    check_assert(headquarters != 0, "Could not place the Headquarters fixture");
    engine.update_sight();
    world.players.set_i32(world.local_player, 0x2f2, 10000);
    world.players.set_i32(world.local_player, 0x326, 5000);
    world.players.set_i32(world.local_player, 0x31e, 10000);
    EnhancedView view;
    EnhancedControls controls(engine, true, view.canvas.width, true);
    const auto click = [&](int x, int y) {
        controls.mouse_down(x, y, false);
        controls.mouse_up(x, y, false);
    };
    view.render(engine, controls.ui_state());
    const auto building = std::find_if(engine.drawn_hits.begin(), engine.drawn_hits.end(),
        [headquarters](const auto& hit) { return hit.id == headquarters; });
    check_assert(building != engine.drawn_hits.end(), "Headquarters fixture did not render");
    click(building->x + building->w / 2, building->y + building->h / 2);
    check_assert(world.selection.head == headquarters, "Clicking Headquarters did not select it");

    const EnhancedHud hud{view.canvas.width};
    const auto grid = hud.action_grid();
    const auto actions = EnhancedUI::action_grid(engine, controls.ui_state());
    const auto training = std::find_if(actions.production.begin(), actions.production.end(),
        [](const auto& action) { return action.record.index == 148; });
    check_assert(training != actions.production.end(), "Headquarters grid has no Extended Training command");
    const int slot = static_cast<int>(training - actions.production.begin());
    check_assert(slot < 16, "Headquarters training fixture does not fit on the first page");
    const int x = grid.x + (slot % 4) * EnhancedHud::action_cell;
    const int y = grid.y + (slot / 4) * EnhancedHud::action_cell;
    controls.mouse_move(x + 5, y + 5);
    const auto tooltip = EnhancedUI::hud_tooltip(engine, hud, controls.ui_state());
    check_assert(tooltip && tooltip->title == engine.res0_string(0x58),
                 "Grid training tooltip did not use the original label");
    view.render(engine, controls.ui_state());
    const auto pixel = [&](int px, int py) { return view.canvas.pixels[py * view.canvas.width + px]; };
    check_assert(pixel(x, y) == EnhancedUI::colour(engine.active_palette(), 112, 90, 121),
                 "Training was not drawn as a button in its grid cell");
    const auto empty = EnhancedUI::colour(engine.active_palette(), 24, 20, 31);
    check_assert(pixel(grid.x + 5, grid.y + grid.height - 5) == empty,
                 "An empty grid cell still contains part of the old building panel");

    auto original = std::make_unique<MovementWorld>(world);
    original->click_building_action_record(training->record, training->hit.column, training->hit.row);
    click(x + 5, y + 5);
    check_assert(engine.armed_command == WarWindEngine::ArmedCommand::target() &&
                 world.command_bar.building_command == original->command_bar.building_command &&
                 world.possession_marker == original->possession_marker &&
                 world.selection.head == headquarters, "Training grid button did not arm the original building command");
    std::cout << "Enhanced building command grid and Extended Training targeting passed\n";
}

void verify_enhanced_text(WarWindEngine& engine) {
    const auto& font = engine.font_normal;
    const auto parsed = enhanced::BitmapFont::parse(font);
    check_assert(parsed.has_value(), "RES.001 0x36c did not parse as a glyph bank");
    const auto& a = *parsed->glyphs['A'];
    const auto& b = *parsed->glyphs['b'];
    const int32_t lh = parsed->line_height;
    constexpr uint8_t kBg = 0xc8;
    constexpr int kW = 154, kH = 86;  // 1280x720 output: a fractional scale of 8.31

    // Classic (no observer): the reference pixels.
    check_assert(g_canvas_observer == nullptr, "a canvas observer was left installed");
    Canvas8 reference(kW, kH);
    reference.clear(kBg);
    reference.draw_text("Ab", font, 3, 4);

    SDL_Surface* target = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = target ? SDL_CreateSoftwareRenderer(target) : nullptr;
    check_assert(renderer != nullptr, "offscreen renderer failed");
    struct Cleanup {
        SDL_Surface* s; SDL_Renderer* r;
        ~Cleanup() { SDL_DestroyRenderer(r); SDL_DestroySurface(s); }
    } cleanup{target, renderer};
    EnhancedText text(renderer);
    check_assert(text.active(), "Exo 2 not found (build/fonts or assets/fonts): Enhanced text not installed");
    check_assert(text.cell(reference, 3 + a.gx, 4 + a.gy + a.height / 2) == 0, "cells recorded without the observer");

    // Recording: pixels unchanged; the cells of both glyphs, ink flagged.
    Canvas8 c(kW, kH);
    c.clear(kBg);
    c.draw_text("Ab", font, 3, 4);
    check_assert(c.pixels == reference.pixels, "recording text changed the bitmap pixels");
    const int32_t word_w = a.advance + b.advance;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const uint64_t cell = text.cell(c, x, y);
            const bool in_cell = x >= 3 && x < 3 + word_w && y >= 4 && y < 4 + lh;
            const bool is_ink = c.pixels[static_cast<size_t>(y * kW + x)] != kBg;
            check_assert(text_cell::present(cell) == (in_cell || is_ink), "glyph cells not recorded");
            check_assert(text_cell::ink(cell) == is_ink, "ink flag does not match the glyph pixels");
            if (is_ink) check_assert(text_cell::under(cell) == kBg && text_cell::drawn(cell) == c.pixels[static_cast<size_t>(y * kW + x)],
                                     "lost the pixel under a glyph");
        }
    }
    const Palette& pal = engine.active_palette();
    {
        const Canvas8& shown = text.prepare(c, pal);
        check_assert(std::all_of(shown.pixels.begin(), shown.pixels.end(), [](uint8_t v) { return v == kBg; }),
                     "prepare did not restore the pixels under the glyphs");
    }

    // Output: lit pixels only around the word, at the fractional scale.
    float above = 1.0f;  // allowed above the line, in frame pixels
    const auto render_lit = [&](const Canvas8& canvas, int32_t& inside, int32_t& outside, float& scale, SDL_FRect& r,
                                int32_t cut) {
        text.prepare(canvas, pal);
        SDL_SetRenderLogicalPresentation(renderer, kW, kH, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_GetRenderLogicalPresentationRect(renderer, &r);
        scale = r.w / static_cast<float>(kW);
        text.draw(kW, kH);
        SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
        SDL_Surface* rgba = shot ? SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32) : nullptr;
        SDL_DestroySurface(shot);
        check_assert(rgba != nullptr, "could not read back the rendered text");
        inside = outside = 0;
        // The word's cells, with room for Exo 2's wider letters and descenders.
        const float x0 = r.x + 3.0f * scale, x1 = r.x + static_cast<float>(std::min(cut, 3 + word_w + 2)) * scale;
        const float y0 = r.y + (4.0f - above) * scale, y1 = r.y + static_cast<float>(4 + lh + 1) * scale;
        for (int y = 0; y < rgba->h; ++y) {
            const uint8_t* row = static_cast<uint8_t*>(rgba->pixels) + y * rgba->pitch;
            for (int x = 0; x < rgba->w; ++x) {
                if ((row[x * 4] | row[x * 4 + 1] | row[x * 4 + 2]) == 0) continue;
                const bool in = x >= x0 && x < x1 && y >= y0 && y < y1;
                (in ? inside : outside) += 1;
            }
        }
        SDL_DestroySurface(rgba);
    };
    int32_t inside = 0, outside = 0;
    float scale = 0;
    SDL_FRect r{};
    render_lit(c, inside, outside, scale, r, kW);
    check_assert(scale > 1.0f && std::fabs(scale - std::round(scale)) > 0.05f, "test needs a fractional output scale");
    check_assert(inside > 0 && outside == 0, "Exo 2 word misplaced: " + std::to_string(inside) + " lit inside, " +
                 std::to_string(outside) + " outside");
    const int32_t whole = inside;

    // The pointer over a word: drawn into the frame, but the word stays
    // whole (the pointer is shown above it on its own layer).
    {
        Canvas8 hover(kW, kH);
        hover.clear(kBg);
        hover.draw_text("Ab", font, 3, 4);
        {
            EnhancedText::PointerScope scope;
            for (int y = 4; y < 4 + lh; ++y)
                for (int x = 3; x < 3 + a.advance + 1; ++x) hover.put_pixel(x, y, 0x21);
        }
        check_assert(text_cell::present(text.cell(hover, 3, 4)) && text_cell::pointer(text.cell(hover, 3, 4)),
                     "pointer pixels cleared the text under them");
        render_lit(hover, inside, outside, scale, r, kW);
        check_assert(inside == whole && outside == 0, "text under the pointer was cut: " + std::to_string(inside) +
                     " lit, " + std::to_string(whole) + " whole");
    }

    // A later fill hides what it covers: cells and output alike.
    const int32_t cut = 3 + a.advance / 2;
    c.fill_rect(cut, 0, kW, kH, 0x20);
    for (int y = 0; y < kH; ++y)
        for (int x = cut; x < kW; ++x)
            check_assert(!text_cell::present(text.cell(c, x, y)), "fill_rect left glyph cells");
    {
        const Canvas8& shown = text.prepare(c, pal);
        for (size_t p = 0; p < shown.pixels.size(); ++p)
            check_assert(shown.pixels[p] == (static_cast<int>(p % kW) >= cut ? 0x20 : kBg), "prepare restored a covered pixel");
    }
    render_lit(c, inside, outside, scale, r, cut);
    check_assert(inside > 0 && inside < whole && outside == 0, "covered part of a word was drawn: " +
                 std::to_string(inside) + " lit inside, " + std::to_string(outside) + " outside");

    // A transparent blit carries the cells; ink drawn over transparency
    // takes what is underneath at the destination.
    Canvas8 overlay(kW, kH);
    overlay.draw_text("Ab", font, 3, 4);
    Canvas8 dest(kW, kH);
    dest.clear(0x55);
    dest.blit_surface(overlay, 0, 0, 0, 0, kW, kH, true);
    for (int y = 4; y < 4 + lh; ++y)
        for (int x = 3; x < 3 + word_w; ++x)
            check_assert(text_cell::present(text.cell(dest, x, y)), "transparent blit lost glyph cells");
    {
        const Canvas8& shown = text.prepare(dest, pal);
        check_assert(std::all_of(shown.pixels.begin(), shown.pixels.end(), [](uint8_t v) { return v == 0x55; }),
                     "transparent blit lost the pixels under its glyphs");
    }
    // A write without a hook (a direct pixel store) drops the ink it changes.
    Canvas8 direct(kW, kH);
    direct.clear(kBg);
    direct.draw_text("Ab", font, 3, 4);
    for (auto& v : direct.pixels) if (v != kBg) v = 0x21;
    {
        const Canvas8& shown = text.prepare(direct, pal);
        check_assert(shown.pixels == direct.pixels, "ink overwritten without a hook was still replaced");
    }
    // Text the bitmap font cannot draw: a run. Nothing on the canvas; drawn
    // in its place, and clipped like a word when partly covered.
    {
        Canvas8 zh(kW, kH);
        zh.clear(kBg);
        const std::string han = "中文";
        check_assert(enhanced_i18n::measure(han, font) > 0, "a run measured nothing");
        enhanced_i18n::draw(zh, han, font, 3, 4, word_w);
        check_assert(std::all_of(zh.pixels.begin(), zh.pixels.end(), [](uint8_t v) { return v == kBg; }),
                     "a run drew on the canvas");
        const uint64_t first = text.cell(zh, 3, 4);
        check_assert(text_cell::is_run(first) && text_cell::run_col(first) == 0 && text_cell::row(first) == 0 &&
                     !text_cell::ink(first), "run cells not recorded");
        check_assert(!text_cell::present(text.cell(zh, 3 + word_w, 4)), "run wider than its room");
        above = 2.0f;  // CJK characters stand taller than Latin capitals
        render_lit(zh, inside, outside, scale, r, kW);
        check_assert(inside > 0 && outside == 0, "run misplaced: " + std::to_string(inside) + " lit inside, " +
                     std::to_string(outside) + " outside");
        const int32_t run_whole = inside;
        zh.fill_rect(3, 4, 3, lh, kBg);
        render_lit(zh, inside, outside, scale, r, kW);
        check_assert(inside > 0 && inside < run_whole && outside == 0, "a covered run was not clipped");
        above = 1.0f;
    }
    SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    std::cout << "Enhanced Exo 2 text: cells, restore, covering, pointer, transparent blits, unhooked writes, runs and placement at scale "
              << scale << " passed\n";
}

// Catalogues: .po reading, lookup and fallback, placeholders, encodings.
void verify_enhanced_catalog() {
    using enhanced::Catalog;
    const char* po = R"(# A test catalogue.
msgid ""
msgstr ""
"Language: zh_CN\n"

#. A note for translators.
#: source/sdl3/enhanced/enhanced_ui.hpp
msgid "Quit game"
msgstr "退出游戏"

msgctxt "menu"
msgid "Credits"
msgstr "制作"
"人员"

#, fuzzy
msgid "Busy"
msgstr "忙"

msgid "Idle"
msgstr ""

msgid "Line\n\"two\""
msgstr "A\tB"

#, python-brace-format
msgid "{0} of {1}"
msgid_plural "{0} of {1}s"
msgstr[0] "{1}的{0}"
msgstr[1] "x"

#~ msgid "Gone"
#~ msgstr "旧"
)";
    std::string error;
    const auto cat = Catalog::parse_po(po, &error);
    check_assert(cat.has_value(), "test catalogue did not parse: " + error);
    const auto is = [&](std::string_view ctx, std::string_view id, const char* want) {
        const std::string* got = cat->find(ctx, id);
        return want ? got && *got == want : got == nullptr;
    };
    check_assert(is("", "Quit game", "退出游戏"), "plain entry");
    check_assert(is("menu", "Credits", "制作人员") && is("", "Credits", nullptr), "context or continued string");
    check_assert(is("", "Busy", nullptr) && is("", "Idle", nullptr), "fuzzy or untranslated entry used");
    check_assert(is("", "Line\n\"two\"", "A\tB"), "escapes");
    check_assert(is("", "{0} of {1}", "{1}的{0}") && is("", "Gone", nullptr), "plural or obsolete entry");
    check_assert(cat->size() == 4, "unexpected entries in the test catalogue");
    check_assert(!Catalog::parse_po("msgid \"a\"\nmsgstr \"b\nmsgid", &error) && !error.empty(),
                 "malformed catalogue accepted");

    auto& t = enhanced::translations();
    t = enhanced::Translations{};
    check_assert(enhanced::tr("Quit game") == "Quit game", "English fallback");
    t.ui = *cat;
    check_assert(enhanced::tr("Quit game") == "退出游戏" && enhanced::trc("menu", "Credits") == "制作人员", "tr/trc");
    check_assert(enhanced::trf("{0} of {1}", "3", "5") == "5的3", "placeholders not reordered");
    check_assert(enhanced::format("{0}{2}{x}{", {"a", "b"}) == "a{2}{x}{", "unknown placeholders changed");
    t.game.add(enhanced::game_context(0x4b0), "Hi\nthere", "你好");
    check_assert(enhanced::game_context(0x4b0) == "RES.000/0x04b0", "game text context");
    check_assert(enhanced::game_text(0x4b0, "Hi\x01there") == "你好", "game text by entry and English text");
    check_assert(enhanced::game_text(0x4b0, "Changed") == "Changed" && enhanced::game_text(0x4b1, "Hi\x01there") == "Hi\nthere",
                 "game text fallback");
    t.game.add(enhanced::game_context(0x100), "Canister", "罐子");
    check_assert(enhanced::game_text_by_english("Canister") == "罐子" && enhanced::game_text_by_english("Nobody") == "Nobody",
                 "game text by English text");
    t = enhanced::Translations{};

    check_assert(enhanced::cp1252_to_utf8("caf\xe9 \x80") == "café €", "code page 1252 to UTF-8");
    check_assert(enhanced::utf8_to_cp1252("café €") == std::optional<std::string>("caf\xe9 \x80"), "UTF-8 to code page 1252");
    check_assert(!enhanced::utf8_to_cp1252("中文").has_value(), "CJK fits code page 1252");
    check_assert(enhanced::as_utf8("caf\xe9\x01x") == "café\nx" && enhanced::as_utf8("中文") == "中文", "as_utf8");
    check_assert(!enhanced::valid_utf8("\xe4\xb8") && !enhanced::valid_utf8("\xc0\x80") && enhanced::valid_utf8("aé中"),
                 "UTF-8 validation");
    std::cout << "Enhanced catalogues: .po reading, fallback, placeholders and encodings passed\n";
}

} // namespace

void verify_frontend(WarWindEngine& engine, const std::function<void()>& present,
                     SDL_Window* window, SDL_Texture* texture, SDL_Renderer* renderer,
                     std::vector<uint8_t>& rgba) {
    // English, whatever the system's language.
    enhanced::translations() = enhanced::Translations{};
    verify_enhanced_catalog();
    verify_enhanced_controls(engine, present);
    verify_enhanced_extensions(engine, present);
    verify_enhanced_resource_orders(engine);
    verify_enhanced_boarding(engine);
    verify_enhanced_hero_and_pause(engine);
    verify_enhanced_building_actions(engine);
    verify_enhanced_ui(engine);
    verify_enhanced_text(engine);
    verify_intro_click(engine, window, texture, renderer, rgba);
}

} // namespace ww2
