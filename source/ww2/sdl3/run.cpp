#include "run.hpp"
#include "core/data_path.hpp"
#include "core/resources.hpp"
#include "sdl3/engine.hpp"
#include "sdl3/app_frontend.hpp"
#include "sdl3/cinematic_playback.hpp"
#include "sdl3/netplay_cli.hpp"
#include "sdl3/netplay_ui.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace ww2 {
namespace {

void check_assert(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "Verification failed: " << msg << "\n";
        std::exit(1);
    }
}

void run_smoke_test(WarWindEngine& engine, int32_t frames, const std::function<void()>& present) {
    engine.screen = WarWindEngine::Screen::MainMenu;
    present();
    int32_t menu_nz = 0;
    for (uint8_t p : engine.fb.pixels) if (p != 0) ++menu_nz;
    check_assert(menu_nz > 250000, "Main menu 8-bit surface rendered blank");

    engine.screen = WarWindEngine::Screen::Campaign;
    present();
    int32_t camp_nz = 0;
    for (uint8_t p : engine.fb.pixels) if (p != 0) ++camp_nz;
    check_assert(camp_nz > 250000, "Campaign 8-bit surface rendered blank");

    check_assert(engine.start_mission(13, false), "start_mission(13) failed");
    check_assert(engine.mission_modal == WarWindEngine::MissionModal::StartupTips, "Expected Startup Tips modal first");
    present();
    auto tip_snap = engine.fb.pixels;
    (void)engine.handle_key(SDLK_RETURN);
    check_assert(engine.mission_modal == WarWindEngine::MissionModal::MissionGoal, "Expected Mission Goal modal after Startup Tips");
    present();
    check_assert(engine.fb.pixels != tip_snap, "Mission Goal modal did not update framebuffer");
    (void)engine.handle_key(SDLK_RETURN);
    check_assert(engine.mission_modal == WarWindEngine::MissionModal::None, "Expected live mission after accepting Mission Goal");

    int32_t leader = engine.world->player_i32(1, 0x37e);
    check_assert(leader != 0, "Leader not discovered by 0x464cf0");
    int32_t veh_checked = 0;
    int32_t e = engine.world->live_entity_head;
    while (e != 0) {
        if (engine.world->entities.category(e) == 2 && engine.world->entities.int32(e, 0x4a) == 0) {
            check_assert(engine.world->vehicle_animation_frame(e) == 0x15, "Disabled vehicle must use frame 0x15");
            ++veh_checked;
        }
        e = engine.world->entities.int32(e, 0x96);
    }
    check_assert(veh_checked == 2, "Expected 2 disabled Hover Pods in Overlord M1");

    // Step live frames and verify water cycle, destination marker, and WARSAV round-trip
    for (int32_t tick = 0; tick < frames; ++tick) {
        engine.cursor_tick = wrap_add(engine.cursor_tick, 1);
        engine.advance_water_palette_cycle();
        engine.step_simulation();
        present();
    }
    check_assert(!engine.world->world_draws.empty(), "World draw queue empty during live mission!");
    check_assert(!engine.drawn_hits.empty(), "No entity sprites rendered onto main map!");
    check_assert(engine.mission_outcome == MovementWorld::MissionOutcome::Ongoing, "Unexpected early mission outcome");
    check_assert(engine.renderer.blend_table.size() == 65536, "RES.001[3] blend table missing");
    check_assert(engine.renderer.fog_masks.size() == 3, "RES.001[4..6] fog masks missing");

    {
        auto warsav_bytes = engine.world->save_warsav();
        auto reloaded = MovementWorld::load_warsav(warsav_bytes, engine.executable);
        check_assert(reloaded.has_value(), "WARSAV round-trip load failed");
        check_assert(reloaded->first.save_kind == engine.world->save_kind, "WARSAV save_kind mismatch");
    }

    // D1 objective modal + end screen latch
    auto d1_world = std::make_unique<MovementWorld>(*engine.world);
    engine.mission_modal = WarWindEngine::MissionModal::MissionGoal;
    present();
    engine.mission_modal = WarWindEngine::MissionModal::None;
    engine.world->mission_flag_617c = 1;
    int32_t d1_frame = engine.frame_number;
    engine.step_simulation();
    check_assert(engine.mission_outcome == MovementWorld::MissionOutcome::Victory && engine.end_flags.victory, "D1 victory latch");
    check_assert(engine.end_screen_background.has_value() && engine.end_screen_palette.has_value(), "D1 end-screen art RES.004");
    present();
    int32_t end_nz = 0;
    for (uint8_t p : engine.fb.pixels) if (p != 0) ++end_nz;
    check_assert(end_nz > 100000, "D1 end screen rendered blank");
    (void)engine.handle_key(SDLK_RETURN);
    check_assert(engine.mission_outcome == MovementWorld::MissionOutcome::Victory && engine.screen == WarWindEngine::Screen::Mission, "D1 end screen ignores keys");
    engine.step_simulation();
    check_assert(engine.frame_number == d1_frame + 1, "D1 latched frame does not advance again");
    auto saved_victories = engine.campaign_victories;
    (void)engine.handle_mouse_down(320, 240, false);
    check_assert(engine.mission_outcome == MovementWorld::MissionOutcome::Ongoing && engine.screen != WarWindEngine::Screen::Mission, "D1 end-screen click leaves mission");
    engine.pending_cinematic = std::nullopt;
    engine.campaign_victories = saved_victories;
    engine.save_preferences();
    engine.world = std::move(*d1_world);
    engine.screen = WarWindEngine::Screen::Mission;
    engine.active_overlay = WarWindEngine::Overlay::none();

    std::cout << "WARWIND2.EXE C++20/SDL3 smoke test passed: leader=" << leader
              << ", wreckedVehicles=" << veh_checked
              << ", blendTable=" << engine.renderer.blend_table.size() << "B"
              << ", fogMasks=" << engine.renderer.fog_masks.size()
              << ", frames=" << frames << "\n";
}

// Generated references stay outside the shipped application. An explicit
// directory isolates a verifier run from previously generated references.
std::filesystem::path reference_path(const std::filesystem::path& name) {
    namespace fs = std::filesystem;
    if (const char* dir = std::getenv("WW2_CHECKS"); dir && *dir) return fs::path(dir) / name;
    return fs::path("checks/ww2") / name;
}

void run_pixel_differential_verification(WarWindEngine& engine, const std::function<void()>& present) {
    auto construction_hover = read_file_bytes(reference_path("construction-hover.bin"));
    check_assert(construction_hover && construction_hover->size() == 4u * 3u * 64u * 4u,
                 "Run python3 checks/ww2/check-construction-hover.py for the hover oracle");
    int32_t hover_checked = 0;
    for (int32_t faction = 1; faction <= 4; ++faction) {
        check_assert(engine.start_mission(13, true), "Construction hover mission load failed");
        constexpr int32_t workers[] = {12, 33, 52, 70};
        auto& w = *engine.world;
        w.entities.set_i32(4, 0, workers[faction - 1]);
        w.entities.set_i32(4, 0x10a, 3);
        w.entities.set_i32(4, 0x10e, 3);
        w.players.set_i32(1, 0x2a, faction);
        w.select_add(4, true, false, 1);
        w.command_bar.previous_panel = 3;
        engine.show_build_submenu = true;
        engine.show_spell_submenu = false;
        engine.refresh_submenu_icons();
        check_assert(!engine.submenu_icons.empty(), "Construction hover test has no icons");
        for (const auto& icon : engine.submenu_icons) {
            check_assert(icon.construction_entry.has_value(), "Missing construction record");
            const auto& entry = *icon.construction_entry;
            int32_t kind_slot = entry.kind == 2 ? 0 : entry.kind == 3 ? 1 : 2;
            check_assert((entry.kind == 2 || entry.kind == 3 || entry.kind == 5) &&
                         entry.index >= 0 && entry.index < 64, "Unexpected construction hover record");
            size_t offset = static_cast<size_t>(((faction - 1) * 3 + kind_slot) * 64 + entry.index) * 4;
            uint32_t resource = read_u32(*construction_hover, offset);
            auto expected = engine.res0_string(static_cast<int32_t>(resource & 0xffffu));
            engine.handle_mouse_move(icon.x + 1, icon.y + 1);
            check_assert(!expected.empty() && engine.status_bar_text == expected,
                         "Construction hover status text differs from original executable");
            ++hover_checked;
        }
    }
    std::cout << "Construction hover: " << hover_checked << " real icons matched original status-text requests\n";

    auto building_hover = read_file_bytes(reference_path("building-hover.bin"));
    check_assert(building_hover && building_hover->size() == 678u * 4u,
                 "Run python3 checks/ww2/check-building-hover.py for the building hover oracle");
    check_assert(engine.start_mission(13, true), "Building hover mission load failed");
    auto& hover_world = *engine.world;
    hover_world.entities.set_i32(19, 0, 11); // Headquarters
    hover_world.entities.set_i32(19, 0x4a, 1);
    hover_world.select_add(19, true, false, 1);
    hover_world.command_bar.previous_panel = 2;
    engine.show_build_submenu = false;
    engine.show_spell_submenu = false;
    engine.refresh_submenu_icons();
    check_assert(hover_world.command_bar.panel_records[11].frame == 45,
                 "Headquarters Extended Training icon missing");
    engine.handle_mouse_move(596, 121);
    check_assert(engine.status_bar_text == engine.res0_string(0x58),
                 "Headquarters Extended Training hover text missing");
    size_t building_hover_case = 0;
    for (int32_t column = 0; column < 3; ++column) {
        int32_t x = 508 + column * 44, y = column == 1 ? 190 : 121;
        int32_t slot = column == 2 ? 11 : column * 7;
        for (uint8_t kind : {uint8_t{0}, uint8_t{4}}) {
            for (int32_t frame = 0; frame < 113; ++frame) {
                hover_world.command_bar.panel_records[static_cast<size_t>(slot)] =
                    SubmenuRecord{kind, 0, 0x10000000, frame};
                uint32_t res = read_u32(*building_hover, 4 * building_hover_case++);
                std::string expected = res == 0 ? std::string{} : engine.res0_string(static_cast<int32_t>(res & 0xffffu));
                check_assert(engine.mission_hover_tooltip(x, y) == expected,
                             "Building hover text differs from original executable");
            }
        }
    }
    std::cout << "Building hover: 678 original decisions matched, including Headquarters Extended Training\n";

    // 0x4786d6: roof submission is independent of the 14-phase UI pulse.
    // Exercise the application loop: core-only probes miss miswired draw options.
    auto roof_reference = read_file_bytes(reference_path("building-roof-pulse.bin"));
    check_assert(roof_reference && roof_reference->size() == 56,
                 "Run python3 checks/ww2/check-building-roof-pulse.py for the roof oracle");
    bool saved_mouse_inside = engine.mouse_inside_window;
    engine.mouse_inside_window = false;
    for (int32_t damage = 0; damage < 2; ++damage) {
        check_assert(engine.start_mission(13, true), "Roof test mission load failed");
        engine.camera_x = 14 * 24;
        engine.camera_y = 18 * 24;
        engine.world->entities.set_i32(18, 0xca, damage == 0 ? 650 : 225);
        for (int32_t pulse = 0; pulse < 14; ++pulse) {
            engine.step_simulation();
            present();
            int32_t roof = 255;
            for (const auto& draw : engine.renderer.last_world_submissions) {
                if (draw.kind == WorldSubmission::Kind::Sprite && draw.site == 0x4786db &&
                    draw.args.size() >= 10 && draw.args[6] == 18) roof = draw.args[1];
            }
            check_assert(roof == (*roof_reference)[static_cast<size_t>(damage * 28 + pulse)],
                         "Application loop roof disagrees with original pulse oracle");
            check_assert(engine.world->world_draw_options.pulse == pulse,
                         "Application loop did not advance the UI pulse");
            auto hidden_options = engine.world->world_draw_options;
            hidden_options.roofs_hidden = 1;
            int32_t hidden_roof = 255;
            for (const auto& draw : engine.world->dispatch_world_sprite(3, 18, hidden_options)) {
                if (draw.kind == WorldSubmission::Kind::Sprite && draw.site == 0x4786db)
                    hidden_roof = draw.args[1];
            }
            check_assert(hidden_roof == (*roof_reference)[static_cast<size_t>(damage * 28 + 14 + pulse)],
                         "Explicit roof toggle disagrees with original oracle");
        }
    }
    engine.mouse_inside_window = saved_mouse_inside;
    std::cout << "Building roofs: 56 original decisions matched; application loop covers all 14 pulse phases\n";

    // 1. Pixel-exact fog check if checks fixtures exist
    std::unordered_set<int32_t> visible_pattern;
    for (int32_t i = 0; i < 4096; ++i) {
        int32_t m = ((i % 64) + 2 * (i / 64)) % 7;
        if (m == 0 || m == 3 || m == 4) visible_pattern.insert(i);
    }
    struct FogFixture { const char* name; int32_t cx, cy; };
    const FogFixture fixtures[3] = {{"hidden", 0, 0}, {"pattern", 3, 5}, {"edge", 108, 110}};
    int32_t fog_checked = 0;
    for (const auto& fx : fixtures) {
        auto expected = read_file_bytes(reference_path("world-fog-" + std::string(fx.name) + ".bin"));
        if (!expected) continue;
        check_assert(expected->size() == 480u * 431u, "Fog fixture size mismatch");
        Canvas8 surf(640, 480);
        surf.set_clip(8, 25, 488, 456);
        static const std::unordered_set<int32_t> kEmpty;
        engine.renderer.render_fog(surf, fx.cx * 24, fx.cy * 24,
                                   std::string(fx.name) == "hidden" ? kEmpty : visible_pattern);
        int32_t mismatches = 0;
        for (int32_t y = 0; y < 431; ++y) {
            for (int32_t x = 0; x < 480; ++x) {
                if (surf.pixels[static_cast<size_t>((25 + y) * 640 + (8 + x))] != (*expected)[static_cast<size_t>(y * 480 + x)]) {
                    ++mismatches;
                }
            }
        }
        check_assert(mismatches == 0, std::string("SDL3 fog mismatch for ") + fx.name);
        fog_checked += static_cast<int32_t>(expected->size());
    }
    if (fog_checked > 0) {
        std::cout << "SDL3 pixel-exact fog matched QEMU references: " << fog_checked << " / " << fog_checked << " pixels\n";
    }

    // 2. Minimap marker check if fixture exists
    if (auto exp_mini = read_file_bytes(reference_path("minimap-markers/original-pixels-tick1.bin"))) {
        check_assert(engine.start_mission(13, true), "start_mission(13) failed");
        check_assert(exp_mini->size() == 155u * 140u, "Minimap fixture size mismatch");
        Canvas8 mini_surf(640, 480);
        auto saved_terrain = engine.renderer.minimap_terrain;
        engine.renderer.minimap_terrain.assign(128 * 128, 0);
        engine.renderer.render_minimap(mini_surf, *engine.world, 0, 0,
                                       engine.visible_coarse, engine.explored_coarse, 1, true, false);
        int32_t marker_matches = 0;
        for (int32_t row = 0; row < 155; ++row) {
            for (int32_t col = 0; col < 140; ++col) {
                uint8_t exp = (*exp_mini)[static_cast<size_t>(row * 140 + col)];
                uint8_t got = mini_surf.pixels[static_cast<size_t>((325 + row) * 640 + (500 + col))];
                check_assert(got == exp, "Tick-1 minimap pixel mismatch");
                if (exp != 0) ++marker_matches;
            }
        }
        check_assert(marker_matches == 10, "Expected 10 tick-1 minimap markers");
        engine.renderer.minimap_terrain = std::move(saved_terrain);
        std::cout << "SDL3 pixel-exact minimap tick-1 matched QEMU reference (" << marker_matches << "/10 markers, 21700/21700 px)\n";
    }

    // 3. Overlays + SMK + audio
    engine.screen = WarWindEngine::Screen::Campaign;
    engine.camp_hover_region = 0;
    present();
    for (auto kind : {WarWindEngine::OverlayKind::GameOptions, WarWindEngine::OverlayKind::SoundOptions,
                      WarWindEngine::OverlayKind::TutorialPicker, WarWindEngine::OverlayKind::ScenarioBrowser,
                      WarWindEngine::OverlayKind::LoadSave, WarWindEngine::OverlayKind::Credits,
                      WarWindEngine::OverlayKind::Cinematics, WarWindEngine::OverlayKind::OnlineHelp,
                      WarWindEngine::OverlayKind::TutorialLesson}) {
        engine.open_overlay({kind, false});
        present();
    }
    engine.open_overlay({WarWindEngine::OverlayKind::Cinematics, false});
    if (SmackerPlayer::kAvailable && !engine.cinematic_paths.empty()) {
        auto player = SmackerPlayer::open(engine.cinematic_paths[0], engine.audio.output_rate());
        check_assert(player != nullptr, "SMK open failed");
        int32_t frames = 0;
        size_t samples = 0;
        std::vector<uint8_t> rgba;
        while (frames < 8 && player->advance()) { ++frames; samples += player->take_audio().size(); }
        player->write_rgba(rgba);
        check_assert(frames == std::min(8, player->frame_count()) && player->width() == 640 && rgba.size() == 640u * 480u * 4, "SMK decode failed");
        std::cout << "SMK cinematics: " << engine.cinematic_paths.size() << " videos; "
                  << engine.cinematic_paths[0].filename().string() << " "
                  << player->width() << "x" << player->height() << " y" << player->y_scale()
                  << " " << player->frame_count() << " frames, " << frames << " decoded, " << samples << " audio samples\n";
    }
    engine.open_overlay(WarWindEngine::Overlay::none());

    // 4. D2 options, D4 Hall of Heroes, Credits, Tutorials, Level 9, Overlord Stage 2, Hover Pod boarding
    engine.open_options(1);
    check_assert(engine.options_handler && engine.options_handler->mode == 3 && engine.options_handler->controls.size() == 12, "D2 campaign open");
    engine.options_idle();
    engine.options_handler = std::nullopt;

    engine.build_campaign(1, 0);
    check_assert(engine.start_mission(1, true), "start_mission(1) failed");
    engine.world->mission_index = 1;
    engine.open_hall_of_heroes();
    check_assert(engine.screen == WarWindEngine::Screen::HallOfHeroes, "D4 Hall screen did not activate");
    check_assert(engine.world->hall_memory.i32(0x4c5560) == -1 &&
                 engine.world->hall_memory.u16(0x4c55ac) == 0,
                 "Hall entry must not act as a Continue click");
    engine.hall_idle();
    check_assert(engine.world->hall_memory.u16(0x4c55ac) == 0,
                 "Hall idle must not open the Continue confirmation");
    // Control 0 is Continue. Exercise real input and rendering, not just the latch.
    int32_t hall_continue_x = engine.executable.int16(0x4c4858) + 1;
    int32_t hall_continue_y = engine.executable.int16(0x4c485a) + 1;
    (void)engine.hall_mouse_down(hall_continue_x, hall_continue_y, false);
    engine.hall_render_to_canvas();
    check_assert(engine.world->hall_memory.u16(0x4c55ac) == 1,
                 "Hall Continue click must open its confirmation");
    (void)engine.hall_mouse_down(hall_continue_x, hall_continue_y, true);
    check_assert(engine.world->hall_memory.u16(0x4c55ac) == 0,
                 "Hall confirmation must remain dismissible");
    engine.hall_start_next_mission();
    check_assert(engine.screen == WarWindEngine::Screen::Mission && engine.camp_mission == 1, "D4 Hall carry-in failed");

    engine.open_credits_screen(0x424f00u);
    check_assert(engine.credits_handler.has_value(), "D4 Credits did not open");
    engine.credits_dismiss();
    check_assert(!engine.credits_handler.has_value(), "D4 Credits did not close");

    engine.open_tutorial_slides();
    check_assert(engine.tutorial_handler.has_value(), "D4 Tutorials did not open");
    engine.tutorial_key(SDLK_RIGHT);
    check_assert(engine.tutorial_handler->slide_index == 1, "D4 Tutorials right key did not advance");
    engine.tutorial_handler = std::nullopt;

    // Level 9 400-frame run
    engine.build_campaign(1, 8);
    check_assert(engine.start_mission(9, true), "start_mission(9) failed");
    for (int i = 0; i < 400; ++i) engine.step_simulation();
    std::cout << "Level 9 live 400-frame run verified\n";

    // Overlord Stage 2 (level 14) 200-frame run
    engine.camp_faction = 2; engine.camp_mission = 1; engine.camp_level_number = 14;
    engine.leader_type_4c5588 = 0; engine.pending_hall_carry = std::nullopt;
    check_assert(engine.start_mission(14, true), "start_mission(14) failed");
    int32_t trophies = 0, cur = engine.world->live_entity_head, st = 0;
    while (cur != 0 && st < 2048) {
        ++st;
        if (engine.world->entities.int32(cur, 0x4a) >= 0x5a) ++trophies;
        cur = engine.world->entities.int32(cur, 0x96);
    }
    int32_t leader14 = engine.world->player_i32(1, 0x37e);
    check_assert(trophies == 0, "Overlord Stage 2 left carry trophies");
    check_assert(leader14 != 0 && engine.world->entities.type(leader14) == 0x1f, "Overlord Stage 2 leader invalid");
    for (int i = 0; i < 200; ++i) engine.step_simulation();
    check_assert(engine.mission_outcome == MovementWorld::MissionOutcome::Ongoing, "Overlord Stage 2 unexpected outcome");
    std::cout << "Overlord Stage 2 verified (0 carry trophies, leader=" << leader14 << " type=0x1f, 200 frames ongoing)\n";

    // Hover Pod boarding -> fog -> select -> move
    engine.camp_faction = 2; engine.camp_mission = 0; engine.camp_level_number = 13;
    check_assert(engine.start_mission(13, true), "start_mission(13) failed");
    int32_t pod = 3, leader13 = 1;
    engine.world->select_add(leader13, true, false, 1);
    engine.world->ground_click_core(engine.world->entities.x(pod), engine.world->entities.y(pod), pod);
    for (int i = 0; i < 40; ++i) engine.step_simulation();
    check_assert(engine.world->entities.int32(pod, 0x4a) == 1, "Hover Pod not captured after boarding");
    check_assert(engine.world->selection.head == 0, "Classic unexpectedly selected the boarded Hover Pod");
    check_assert(engine.world->target_marker == 0 && engine.world->target_marker_timer == 0, "Target marker did not expire");
    engine.update_sight();
    int32_t pod_x0 = engine.world->entities.x(pod), pod_y0 = engine.world->entities.y(pod);
    check_assert(engine.visible_coarse.count((pod_y0 / 2) * 64 + (pod_x0 / 2)) != 0, "Boarded Hover Pod did not disclose fog");
    KeyModifiers mods;
    (void)engine.world->world_left_click(Cell{pod_x0, pod_y0}, 100, 100, pod, mods, false);
    check_assert(engine.world->selection.head == pod, "Failed to select boarded Hover Pod");
    (void)engine.world->world_left_click(Cell{pod_x0 + 4, pod_y0}, 200, 100, 0, mods, false);
    for (int i = 0; i < 30; ++i) engine.step_simulation();
    int32_t pod_x1 = engine.world->entities.x(pod), pod_y1 = engine.world->entities.y(pod);
    check_assert(pod_x1 != pod_x0 || pod_y1 != pod_y0, "Boarded Hover Pod did not move");
    std::cout << "Hover Pod board/sight/control verified (pod " << pod << ": (" << pod_x0 << "," << pod_y0
              << ") -> (" << pod_x1 << "," << pod_y1 << "))\n";

    // Full smoke test
    run_smoke_test(engine, 32, present);
}

/// Prints deterministic state digest for differential verification.
void run_oracle_dump(const std::filesystem::path& app_dir, int32_t level, int32_t frames) {
    auto data_dir = app_dir / "DATA";
    auto exe = Executable::load(app_dir / "WARWIND2.EXE");
    check_assert(exe.has_value(), "Invalid WARWIND2.EXE");
    auto lvl_bytes = load_resource_entry(data_dir, "SCENARIO/LEVELS/LEVELS.DAT", level - 1);
    check_assert(lvl_bytes.has_value(), "Cannot load level");
    auto map = WarMap::parse(*lvl_bytes);
    check_assert(map.has_value(), "Invalid WARMAP");

    auto w_ptr = std::make_unique<MovementWorld>(*map, *exe);
    auto& w = *w_ptr;
    w.visibility.build_high_ground(*lvl_bytes);
    int32_t faction = (level >= 1 && level <= 12) ? 1 : (level >= 13 && level <= 24) ? 2 : (level >= 25 && level <= 36) ? 3 : 4;
    int32_t mission_idx = (level - 1) % 12;
    w.start_live_mission(faction, mission_idx, false);
    w.movement_rng = CRand(0x12345678u);

    std::unordered_set<int32_t> explored;
    for (int32_t f = 1; f <= frames; ++f) {
        (void)w.update_sight_40cb50(explored, f % 16 == 0);
        (void)w.live_game_frame(f);
    }
    int32_t live_count = 0;
    int32_t e = w.live_entity_head, guard = 0;
    uint32_t pos_hash = 2166136261u;
    while (e != 0 && guard < 2048) {
        ++guard;
        ++live_count;
        pos_hash = (pos_hash ^ static_cast<uint32_t>(e)) * 16777619u;
        pos_hash = (pos_hash ^ static_cast<uint32_t>(w.entities.x(e))) * 16777619u;
        pos_hash = (pos_hash ^ static_cast<uint32_t>(w.entities.y(e))) * 16777619u;
        pos_hash = (pos_hash ^ static_cast<uint32_t>(w.entities.int32(e, 0xca))) * 16777619u;
        e = w.entities.int32(e, 0x96);
    }
    uint32_t rng_seed = w.movement_rng ? w.movement_rng->seed : 0u;
    std::printf("LEVEL %d FRAMES %d RNG 0x%08x LIVE %d HASH 0x%08x EXPLORED %zu\n",
                level, frames, rng_seed, live_count, pos_hash, explored.size());
}

/// Prompts the user via SDL3's native OS folder picker to locate their War Wind II installation.
std::optional<std::filesystem::path> prompt_for_game_data_dir(SDL_Window* window) {
    struct DialogState {
        std::atomic<bool> done{false};
        std::string chosen;
    };
    while (true) {
        SDL_ShowSimpleMessageBox(
            SDL_MESSAGEBOX_INFORMATION,
            "War Wind II — Locate Game Data",
            "War Wind II game data (WARWIND2.EXE and DATA/) was not found.\n\n"
            "Please select your War Wind II installation folder.\n"
            "Your selection will be remembered for future launches.",
            window);

        DialogState state;
        auto callback = [](void* userdata, const char* const* filelist, int /*filter*/) {
            auto* st = static_cast<DialogState*>(userdata);
            if (filelist && filelist[0] && filelist[0][0]) {
                st->chosen = filelist[0];
            }
            st->done.store(true);
        };
        SDL_ShowOpenFolderDialog(callback, &state, window, nullptr, false);
        SDL_Event ev{};
        while (!state.done.load()) {
            while (SDL_PollEvent(&ev)) {
                if (ev.type == SDL_EVENT_QUIT) return std::nullopt;
            }
            SDL_Delay(16);
        }
        if (state.chosen.empty()) return std::nullopt; // User cancelled

        std::filesystem::path picked(state.chosen);
        if (is_valid_game_data_dir(picked)) {
            save_game_data_path(picked);
            return picked;
        }
        if (picked.has_parent_path() && is_valid_game_data_dir(picked.parent_path())) {
            save_game_data_path(picked.parent_path());
            return picked.parent_path();
        }
        SDL_ShowSimpleMessageBox(
            SDL_MESSAGEBOX_ERROR,
            "Invalid War Wind II Folder",
            "The selected folder does not contain WARWIND2.EXE and DATA/RES.001.\n"
            "Please select your War Wind II installation folder.",
            window);
    }
}

} // namespace
} // namespace ww2

int ww2::run(int argc, char** argv) {
    using namespace ww2;
    try {
        std::optional<int32_t> smoke_frames;
        bool verify_diff = false;
        const auto frontend_config = select_frontend(argc, argv);
        bool oracle_dump = false;
        int32_t oracle_level = 13;
        int32_t oracle_frames = 30;
        std::vector<std::string> data_args;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--smoke-frames" && i + 1 < argc) {
                smoke_frames = std::atoi(argv[++i]);
            } else if (arg == "--verify-diff") {
                verify_diff = true;
            } else if (arg == "--oracle-dump") {
                oracle_dump = true;
            } else if (arg == "--level" && i + 1 < argc) {
                oracle_level = std::atoi(argv[++i]);
            } else if (arg == "--frames" && i + 1 < argc) {
                oracle_frames = std::atoi(argv[++i]);
            } else {
                data_args.push_back(arg);
            }
        }

        auto netplay = take_netplay_args(data_args);
        bool netplay_selftest = std::find(data_args.begin(), data_args.end(), "--net-selftest") != data_args.end();

        auto app_dir_opt = find_game_data_path(argc, argv);
        if (netplay_selftest || (netplay && netplay->frames > 0)) {
            if (!app_dir_opt || !is_valid_game_data_dir(*app_dir_opt)) {
                throw std::runtime_error("War Wind II game data not found. Pass --data <path> or set WARWIND2_DATA.");
            }
            if (netplay_selftest) {
                bool ok = run_netplay_selftest(*app_dir_opt, std::cout);
                std::cout << (ok ? "netplay selftest: PASS\n" : "netplay selftest: FAIL\n");
                return ok ? 0 : 1;
            }
            return run_netplay_headless(*netplay, *app_dir_opt);
        }
        if (oracle_dump) {
            if (!app_dir_opt || !is_valid_game_data_dir(*app_dir_opt)) {
                throw std::runtime_error("War Wind II game data not found. Pass --data <path> or set WARWIND2_DATA.");
            }
            run_oracle_dump(*app_dir_opt, oracle_level, oracle_frames);
            return 0;
        }

        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
            throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
        }

        SDL_Window* window = SDL_CreateWindow(frontend_config.title, frontend_config.width, frontend_config.height,
                                              SDL_WINDOW_RESIZABLE);
        if (!window) {
            SDL_Quit();
            throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
        }

        bool is_headless_check = verify_diff || smoke_frames.has_value();
        std::filesystem::path app_dir;
        if (app_dir_opt && is_valid_game_data_dir(*app_dir_opt)) {
            app_dir = *app_dir_opt;
        } else if (is_headless_check) {
            SDL_DestroyWindow(window);
            SDL_Quit();
            throw std::runtime_error("War Wind II game data not found. Pass --data <path> or set WARWIND2_DATA.");
        } else {
            auto picked = prompt_for_game_data_dir(window);
            if (!picked) {
                SDL_DestroyWindow(window);
                SDL_Quit();
                return 0;
            }
            app_dir = *picked;
        }

        SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) {
            SDL_DestroyWindow(window);
            SDL_Quit();
            throw std::runtime_error(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
        }
        SDL_SetRenderVSync(renderer, 1);
        SDL_SetRenderLogicalPresentation(renderer, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);

        SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                                 SDL_TEXTUREACCESS_STREAMING, 640, 480);
        if (!texture) {
            SDL_DestroyRenderer(renderer);
            SDL_DestroyWindow(window);
            SDL_Quit();
            throw std::runtime_error("SDL_CreateTexture failed");
        }
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_HideCursor();

        std::optional<std::filesystem::path> test_prefs_path;
        if (is_headless_check) {
            test_prefs_path = std::filesystem::path("/tmp") / ("warwind2-sdl3-test-prefs-" + std::to_string(getpid()) + ".json");
        } else {
            test_prefs_path = WarWindEngine::default_prefs_path();
        }

        {
            auto engine_ptr = std::make_unique<WarWindEngine>(app_dir, test_prefs_path);
            auto& engine = *engine_ptr;
            auto frontend = frontend_config.create && !verify_diff
                ? frontend_config.create(engine, renderer) : nullptr;
            std::vector<uint8_t> rgba(640u * 480u * 4u, 255);

            auto present = [&]() {
                if (frontend) {
                    frontend->present(rgba);
                    return;
                }
                engine.render_frame();
                engine.fb.convert_to_rgba(engine.active_palette(), rgba);
                if (engine.net_ui && engine.net_ui->active()) engine.net_ui->render(rgba);
                SDL_UpdateTexture(texture, nullptr, rgba.data(), 640 * 4);
                SDL_RenderClear(renderer);
                SDL_RenderTexture(renderer, texture, nullptr, nullptr);
                SDL_RenderPresent(renderer);
            };
            engine.on_present = present;

            if (verify_diff) {
                std::filesystem::create_directories("build");
                run_pixel_differential_verification(engine, present);
                verify_frontend(engine, present, window, texture, renderer, rgba);
            } else if (smoke_frames) {
                run_smoke_test(engine, std::max(*smoke_frames, 32), present);
            } else {
                // The multiplayer screen (main-menu Multiplayer button), Classic only.
                if (!frontend) engine.net_ui = std::make_shared<NetplayUi>(engine, window);
                if (netplay) {
                    if (frontend) throw std::runtime_error("multiplayer is Classic only; drop --enhanced");
                    start_graphical_netplay(engine, *netplay, app_dir);
                    engine.audio.play_music(MovementWorld::kMenuMusicTrack);
                } else if (SmackerPlayer::kAvailable) {
                    if (auto intro = engine.opening_cinematic_path()) engine.pending_cinematic = *intro;
                    else engine.audio.play_music(MovementWorld::kMenuMusicTrack);
                } else {
                    engine.audio.play_music(MovementWorld::kMenuMusicTrack);
                }
                bool running = true;
                uint64_t last_tick = SDL_GetTicks();
                uint64_t last_cursor_tick = last_tick;
                uint64_t last_water_cycle = last_tick;
                SDL_Event event{};
                while (running) {
                    if (engine.pending_cinematic) {
                        auto url = *engine.pending_cinematic;
                        engine.pending_cinematic = std::nullopt;
                        running = play_cinematic(url, engine, texture, renderer, rgba, frontend.get());
                        if (frontend && running) present();
                        last_tick = SDL_GetTicks();
                        continue;
                    }
                    while (SDL_PollEvent(&event)) {
                        SDL_ConvertEventToRenderCoordinates(renderer, &event);
                        if (frontend) {
                            if (auto result = frontend->handle_event(event)) {
                                running = running && *result;
                                continue;
                            }
                        }
                        if (engine.net_ui && engine.net_ui->handle_event(event)) continue;
                        switch (event.type) {
                        case SDL_EVENT_QUIT:
                            running = false;
                            break;
                        case SDL_EVENT_WINDOW_MOUSE_ENTER:
                            engine.mouse_inside_window = true;
                            break;
                        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                            engine.mouse_inside_window = false;
                            break;
                        case SDL_EVENT_MOUSE_MOTION:
                            engine.mouse_inside_window = true;
                            engine.handle_mouse_move(static_cast<int32_t>(event.motion.x), static_cast<int32_t>(event.motion.y));
                            break;
                        case SDL_EVENT_MOUSE_BUTTON_DOWN:
                            running = engine.handle_mouse_down(static_cast<int32_t>(event.button.x), static_cast<int32_t>(event.button.y),
                                                               event.button.button == SDL_BUTTON_RIGHT);
                            break;
                        case SDL_EVENT_MOUSE_BUTTON_UP:
                            running = engine.handle_mouse_up(static_cast<int32_t>(event.button.x), static_cast<int32_t>(event.button.y),
                                                             event.button.button == SDL_BUTTON_RIGHT);
                            break;
                        case SDL_EVENT_KEY_DOWN:
                            running = engine.handle_key(event.key.key, event.key.mod);
                            break;
                        case SDL_EVENT_KEY_UP:
                            engine.handle_key_up(event.key.key, event.key.mod);
                            break;
                        default:
                            break;
                        }
                    }
                    if (frontend) frontend->idle();
                    else {
                        engine.minimap_drag_frame();
                        engine.options_idle();
                    }
                    engine.hall_idle();
                    engine.credits_idle();
                    engine.cinematics_idle();
                    engine.tutorial_idle();
                    if (engine.options_quit_requested || engine.hall_quit_requested) running = false;
                    uint64_t now = SDL_GetTicks();
                    if (now - last_cursor_tick >= 33) {
                        last_cursor_tick = now;
                        engine.cursor_tick = wrap_add(engine.cursor_tick, 1);
                    }
                    if (now - last_water_cycle >= 250) {
                        last_water_cycle = now;
                        engine.advance_water_palette_cycle();
                    }
                    if (engine.net_ui) engine.net_ui->idle();
                    if (engine.netplay_active()) {
                        // The lockstep gate paces a network match (0x46fc10).
                        engine.netplay_idle();
                    } else if (now - last_tick >= engine.simulation_tick_ms()) {
                        last_tick = now;
                        if (frontend) frontend->step();
                        else engine.step_simulation();
                    }
                    present();
                    SDL_Delay(4);
                }
            }
        }

        if (is_headless_check && test_prefs_path) {
            std::error_code ec;
            std::filesystem::remove(*test_prefs_path, ec);
        }
        SDL_DestroyTexture(texture);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "WarWindII-SDL3 error: " << ex.what() << "\n";
        return 1;
    }
}
