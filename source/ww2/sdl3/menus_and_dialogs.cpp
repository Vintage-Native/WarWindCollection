#include "sdl3/engine.hpp"

#include "core/resources.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace ww2 {

static std::string to_upper_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

static std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

void WarWindEngine::open_overlay(Overlay next) {
    active_overlay = next;
    overlay_scroll = 0;
    overlay_hover = std::nullopt;
    switch (next.kind) {
    case OverlayKind::Credits: {
        overlay_lines.clear();
        std::ifstream f(data_dir / "CREDITS.TXT", std::ios::binary);
        if (f) {
            std::string line;
            while (std::getline(f, line)) overlay_lines.push_back(trim_ws(line));
        } else {
            overlay_lines = {"War Wind II: Human Onslaught", "DreamForge Intertainment", "", "Open-source portable C++20/SDL3 engine"};
        }
        break;
    }
    case OverlayKind::ScenarioBrowser: {
        scenario_paths.clear();
        std::error_code ec;
        auto net_dir = data_dir / "NETWORK";
        if (std::filesystem::exists(net_dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(net_dir, ec)) {
                if (to_upper_ascii(entry.path().extension().string()) == ".LVL") {
                    scenario_paths.push_back(entry.path());
                }
            }
            std::sort(scenario_paths.begin(), scenario_paths.end(), [](const auto& a, const auto& b) {
                return a.filename().string() < b.filename().string();
            });
        }
        break;
    }
    case OverlayKind::Cinematics: {
        cinematic_paths.clear();
        cinematic_names.clear();
        std::error_code ec;
        for (const auto& dir : {data_dir / "VIDS", data_dir / "VIDS" / "CINE"}) {
            if (!std::filesystem::exists(dir, ec)) continue;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (to_upper_ascii(entry.path().extension().string()) == ".SMK") {
                    cinematic_paths.push_back(entry.path());
                }
            }
        }
        std::sort(cinematic_paths.begin(), cinematic_paths.end(), [](const auto& a, const auto& b) {
            return a.filename().string() < b.filename().string();
        });
        for (const auto& p : cinematic_paths) cinematic_names.push_back(p.filename().string());
        break;
    }
    case OverlayKind::LoadSave: {
        save_file_paths.clear();
        std::error_code ec;
        auto sdir = save_directory();
        auto scan_dir = [&](const std::filesystem::path& dir) {
            if (!std::filesystem::exists(dir, ec)) return;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (to_lower_ascii(entry.path().extension().string()) == ".sav") {
                    save_file_paths.push_back(entry.path());
                }
            }
        };
        scan_dir(sdir);
        auto cwd = std::filesystem::current_path(ec);
        if (!ec && cwd != sdir && cwd != std::filesystem::path("/")) {
            scan_dir(cwd);
        }
        std::sort(save_file_paths.begin(), save_file_paths.end(), [](const auto& a, const auto& b) {
            return a.filename().string() < b.filename().string();
        });
        break;
    }
    case OverlayKind::OnlineHelp:
        overlay_lines = {
            "WAR WIND II - COMMAND REFERENCE (F1)",
            "",
            "Left-click unit: Select & show right-panel info",
            "Left-click selected unit again: Open Command Bar",
            "Left-drag: Box-select group of units",
            "Right-click: Deselect / cancel order / close menu",
            "Ctrl+1..9: Assign hotkey group  |  1..9: Recall group",
            "Space: Center on Leader  |  Arrows/WASD: Scroll",
            "M: Move  A: Attack  S: Stop  B: Build  V: Harvest",
            "R: Repair  F: Fly  L: Land  U: Unload  X: Explore",
            "Y: Buy Influence  C: Cast Spell  I: Inventory",
            "F5: Quick Save  |  F9: Quick Load  |  Esc: Options"
        };
        break;
    case OverlayKind::TutorialLesson: {
        int32_t lesson_id = 1802 + std::max(0, std::min(70, tutorial_lesson_index));
        overlay_lines = wrap_text(res0_string(lesson_id), 308, font_normal);
        break;
    }
    default:
        break;
    }
}

void WarWindEngine::draw_overlay_panel() {
    if (active_overlay.kind == OverlayKind::None) return;
    Canvas8 panel = build_stone_panel(24, 19);
    int32_t px = 128, py = 80;
    fb.blit_surface(panel, 0, 0, px, py, panel.width, panel.height, true);
    int32_t inner_x = px + 22, inner_w = panel.width - 44;

    auto draw_row = [&](int32_t idx, const std::string& text, int32_t y) {
        fb.draw_text_centered(text, (overlay_hover && *overlay_hover == idx) ? font_limit : font_normal,
                              inner_x, y, inner_w);
    };

    switch (active_overlay.kind) {
    case OverlayKind::None: return;
    case OverlayKind::GameOptions: {
        fb.draw_text_centered("GAME OPTIONS", font_limit, inner_x, py + 16, inner_w);
        static const char* kDiffNames[3] = {"Easy", "Normal", "Hard"};
        const char* diff_label = kDiffNames[std::max(0, std::min(2, opponent_difficulty - 1))];
        int32_t done = completed_mission_count(camp_faction);
        std::vector<std::string> rows = {
            "Game Speed: " + std::to_string(audio.settings.game_speed) + " / 5",
            "Scroll Speed: " + std::to_string(audio.settings.scroll_speed) + " / 5",
            std::string("Opponent Difficulty: ") + diff_label,
            std::string("Enemy Health Bars: ") + (show_health_bars_option ? "ON" : "OFF"),
            std::string("Voices: ") + (voices_enabled ? "ON" : "OFF"),
            std::string("Use Food: ") + (use_food_option ? "ON" : "OFF"),
            std::string("Friendly Fire: ") + (friendly_fire_option ? "ON" : "OFF"),
            std::string("Cinematic Subtitles: ") + (cinematic_subtitles ? "ON" : "OFF"),
            std::string("Show Tips at Startup: ") + (show_tips_at_startup ? "ON" : "OFF"),
            "Mission: " + std::to_string(camp_mission + 1) + "/12 (Won " + std::to_string(done) + "/12)"
        };
        for (size_t i = 0; i < rows.size(); ++i) draw_row(static_cast<int32_t>(i), rows[i], py + 40 + static_cast<int32_t>(i) * 21);
        draw_row(10, "Close", py + panel.height - 30);
        break;
    }
    case OverlayKind::SoundOptions: {
        fb.draw_text_centered("SOUND OPTIONS", font_limit, inner_x, py + 18, inner_w);
        int32_t sfx_pct = (audio.settings.sfx_volume * 100) / 64;
        int32_t mus_pct = (audio.settings.music_volume * 100) / 64;
        std::string track_label = (music_selection == 0) ? "Scenario Default" : ("Track " + std::to_string(music_selection));
        draw_row(0, std::string("Sound Effects: ") + (audio.settings.sfx_enabled ? "ON" : "OFF"), py + 50);
        draw_row(1, "SFX Volume: " + std::to_string(sfx_pct) + "% (" + std::to_string(audio.settings.sfx_volume) + "/64)", py + 78);
        draw_row(2, std::string("Music: ") + (audio.settings.music_enabled ? "ON" : "OFF"), py + 106);
        draw_row(3, "Music Volume: " + std::to_string(mus_pct) + "% (" + std::to_string(audio.settings.music_volume) + "/64)", py + 134);
        draw_row(4, "Music Selection: " + track_label, py + 162);
        draw_row(5, "Test Sound Effect", py + 194);
        draw_row(6, "Close", py + panel.height - 34);
        break;
    }
    case OverlayKind::TutorialPicker:
        fb.draw_text_centered("SELECT TUTORIAL (LEVELS 51-58)", font_limit, inner_x, py + 18, inner_w);
        for (int32_t i = 0; i < 8; ++i) {
            draw_row(i, "Tutorial " + std::to_string(i + 1) + " - Level " + std::to_string(51 + i), py + 48 + i * 24);
        }
        draw_row(8, "Cancel", py + panel.height - 34);
        break;
    case OverlayKind::ScenarioBrowser:
        fb.draw_text_centered("CUSTOM SCENARIOS (DATA/NETWORK)", font_limit, inner_x, py + 18, inner_w);
        if (scenario_paths.empty()) {
            fb.draw_text_centered("No .LVL scenarios found", font_normal, inner_x, py + 110, inner_w);
        } else {
            for (int32_t i = 0; i < 8 && overlay_scroll + i < static_cast<int32_t>(scenario_paths.size()); ++i) {
                draw_row(i, scenario_paths[static_cast<size_t>(overlay_scroll + i)].stem().string(), py + 48 + i * 24);
            }
        }
        draw_row(8, "Prev Page", py + panel.height - 56);
        draw_row(9, "Next Page", py + panel.height - 56 + 18);
        fb.draw_text_centered("Close", (overlay_hover && *overlay_hover == 10) ? font_limit : font_normal,
                              inner_x + inner_w - 70, py + panel.height - 34, 70);
        break;
    case OverlayKind::LoadSave:
        fb.draw_text_centered(active_overlay.saving ? "SAVE GAME (.SAV)" : "LOAD SAVED GAME", font_limit, inner_x, py + 18, inner_w);
        if (active_overlay.saving) {
            draw_row(0, "Save to QUICKSAV.SAV", py + 58);
            draw_row(1, "Save to SLOT1.SAV", py + 88);
            draw_row(2, "Save to SLOT2.SAV", py + 118);
            draw_row(3, "Save to SLOT3.SAV", py + 148);
        } else if (save_file_paths.empty()) {
            fb.draw_text_centered("No .SAV files found in workspace", font_normal, inner_x, py + 110, inner_w);
        } else {
            for (int32_t i = 0; i < 8 && overlay_scroll + i < static_cast<int32_t>(save_file_paths.size()); ++i) {
                draw_row(i, save_file_paths[static_cast<size_t>(overlay_scroll + i)].filename().string(), py + 48 + i * 24);
            }
        }
        draw_row(8, "Close", py + panel.height - 34);
        break;
    case OverlayKind::Credits:
        fb.draw_text_centered("CREDITS", font_limit, inner_x, py + 16, inner_w);
        for (int32_t i = 0; i < 15 && overlay_scroll + i < static_cast<int32_t>(overlay_lines.size()); ++i) {
            fb.draw_text_centered(overlay_lines[static_cast<size_t>(overlay_scroll + i)], font_normal, inner_x, py + 38 + i * 14, inner_w);
        }
        draw_row(0, "Up", py + panel.height - 52);
        draw_row(1, "Down", py + panel.height - 36);
        fb.draw_text_centered("Close", (overlay_hover && *overlay_hover == 2) ? font_limit : font_normal,
                              inner_x + inner_w - 65, py + panel.height - 36, 65);
        break;
    case OverlayKind::Cinematics: {
        fb.draw_text_centered("CINEMATICS CATALOG (DATA/VIDS)", font_limit, inner_x, py + 16, inner_w);
        if (cinematic_names.empty()) {
            fb.draw_text_centered("No .SMK cutscenes found", font_normal, inner_x, py + 110, inner_w);
        } else {
            for (int32_t i = 0; i < 12 && overlay_scroll + i < static_cast<int32_t>(cinematic_names.size()); ++i) {
                fb.draw_text(cinematic_names[static_cast<size_t>(overlay_scroll + i)],
                             (overlay_hover && *overlay_hover == 10 + i) ? font_limit : font_normal,
                             inner_x + 12, py + 42 + i * 16, inner_w - 24);
            }
            std::string page = std::to_string(overlay_scroll + 1) + "-" +
                               std::to_string(std::min(overlay_scroll + 12, static_cast<int32_t>(cinematic_names.size()))) +
                               " of " + std::to_string(cinematic_names.size());
            fb.draw_text(page, font_normal, inner_x + inner_w - 110, py + 42, 110);
        }
        fb.draw_text_centered(SmackerPlayer::kAvailable ? "Click a video to play; left-click skips"
                                                        : "Video playback needs libsmacker (not built in)",
                              font_normal, inner_x, py + panel.height - 56, inner_w);
        fb.draw_text_centered("Up", (overlay_hover && *overlay_hover == 1) ? font_limit : font_normal, inner_x, py + panel.height - 34, 90);
        fb.draw_text_centered("Down", (overlay_hover && *overlay_hover == 2) ? font_limit : font_normal, inner_x + 115, py + panel.height - 34, 90);
        fb.draw_text_centered("Close", (overlay_hover && *overlay_hover == 0) ? font_limit : font_normal, inner_x + 230, py + panel.height - 34, 90);
        break;
    }
    case OverlayKind::OnlineHelp:
        fb.draw_text_centered("ONLINE HELP (F1)", font_limit, inner_x, py + 16, inner_w);
        for (int32_t i = 0; i < 15 && i < static_cast<int32_t>(overlay_lines.size()); ++i) {
            fb.draw_text(overlay_lines[static_cast<size_t>(i)], (i == 0) ? font_limit : font_normal,
                         inner_x, py + 38 + i * 14, inner_w);
        }
        draw_row(0, "Close", py + panel.height - 32);
        break;
    case OverlayKind::TutorialLesson:
        fb.draw_text_centered("TUTORIAL LESSON (" + std::to_string(tutorial_lesson_index + 1) + " / 71)",
                              font_limit, inner_x, py + 18, inner_w);
        for (int32_t i = 0; i < 14 && i < static_cast<int32_t>(overlay_lines.size()); ++i) {
            fb.draw_text(overlay_lines[static_cast<size_t>(i)], font_normal, inner_x, py + 44 + i * 13, inner_w);
        }
        fb.draw_text_centered("Prev", (overlay_hover && *overlay_hover == 0) ? font_limit : font_normal, inner_x, py + panel.height - 34, 90);
        fb.draw_text_centered("Next", (overlay_hover && *overlay_hover == 1) ? font_limit : font_normal, inner_x + 115, py + panel.height - 34, 90);
        fb.draw_text_centered("Close", (overlay_hover && *overlay_hover == 2) ? font_limit : font_normal, inner_x + 230, py + panel.height - 34, 90);
        break;
    case OverlayKind::HallOfHeroes:
        fb.draw_text_centered("HALL OF HEROES - SURVIVING VETERANS", font_limit, inner_x, py + 18, inner_w);
        fb.draw_text_centered(res0_string(1079), font_normal, inner_x, py + 38, inner_w);
        for (int32_t i = 0; i < 8 && i < static_cast<int32_t>(hall_of_heroes.size()); ++i) {
            const auto& hero = hall_of_heroes[static_cast<size_t>(i)];
            draw_row(i, hero.name + "  (Kills: " + std::to_string(hero.kills) + ", HP: " + std::to_string(hero.hp) + ")", py + 64 + i * 22);
        }
        draw_row(8, "Continue to Next Mission", py + panel.height - 34);
        break;
    }
}

std::optional<int32_t> WarWindEngine::overlay_hit_test(int32_t x, int32_t y) const {
    if (active_overlay.kind == OverlayKind::None) return std::nullopt;
    int32_t px = 128, py = 80, pw = 24 * 16, ph = 19 * 16;
    if (x < px || x >= px + pw || y < py || y >= py + ph) return std::nullopt;
    int32_t inner_x = px + 22, inner_w = pw - 44;

    switch (active_overlay.kind) {
    case OverlayKind::None: return std::nullopt;
    case OverlayKind::GameOptions:
        for (int32_t i = 0; i < 10; ++i) {
            if (y >= py + 38 + i * 21 && y <= py + 56 + i * 21) return i;
        }
        if (y >= py + ph - 36 && y <= py + ph - 12) return 10;
        break;
    case OverlayKind::SoundOptions: {
        int32_t ys[7] = {50, 78, 106, 134, 162, 194, ph - 34};
        for (int32_t i = 0; i < 7; ++i) {
            if (y >= py + ys[i] - 4 && y <= py + ys[i] + 18) return i;
        }
        break;
    }
    case OverlayKind::TutorialPicker:
        for (int32_t i = 0; i < 8; ++i) {
            if (y >= py + 44 + i * 24 && y <= py + 64 + i * 24) return i;
        }
        if (y >= py + ph - 40 && y <= py + ph - 16) return 8;
        break;
    case OverlayKind::ScenarioBrowser:
        for (int32_t i = 0; i < 8; ++i) {
            if (y >= py + 44 + i * 24 && y <= py + 64 + i * 24) return i;
        }
        if (y >= py + ph - 40 && y <= py + ph - 16 && x >= inner_x + inner_w - 80) return 10;
        if (y >= py + ph - 60 && y <= py + ph - 40) return 8;
        if (y >= py + ph - 40 && y <= py + ph - 16) return 9;
        break;
    case OverlayKind::LoadSave: {
        int32_t rows = active_overlay.saving ? 4 : 8;
        for (int32_t i = 0; i < rows; ++i) {
            int32_t ry = active_overlay.saving ? (py + 54 + i * 30) : (py + 44 + i * 24);
            if (y >= ry && y <= ry + 20) return i;
        }
        if (y >= py + ph - 40 && y <= py + ph - 16) return 8;
        break;
    }
    case OverlayKind::Credits:
        if (y >= py + ph - 42 && y <= py + ph - 18 && x >= inner_x + inner_w - 75) return 2;
        if (y >= py + ph - 56 && y <= py + ph - 38) return 0;
        if (y >= py + ph - 38 && y <= py + ph - 18) return 1;
        break;
    case OverlayKind::Cinematics: {
        if (y >= py + ph - 40 && y <= py + ph - 16) {
            if (x < inner_x + 100) return 1;
            if (x < inner_x + 220) return 2;
            return 0;
        }
        int32_t count = std::min(12, std::max(0, static_cast<int32_t>(cinematic_names.size()) - overlay_scroll));
        for (int32_t i = 0; i < count; ++i) {
            if (y >= py + 42 + i * 16 && y <= py + 56 + i * 16 && x < inner_x + inner_w - 110) return 10 + i;
        }
        break;
    }
    case OverlayKind::OnlineHelp:
        if (y >= py + ph - 42 && y <= py + ph - 16) return 0;
        break;
    case OverlayKind::TutorialLesson:
        if (y >= py + ph - 40 && y <= py + ph - 16) {
            if (x < inner_x + 100) return 0;
            if (x < inner_x + 220) return 1;
            return 2;
        }
        break;
    case OverlayKind::HallOfHeroes:
        if (y >= py + ph - 40 && y <= py + ph - 16) return 8;
        break;
    }
    return std::nullopt;
}

void WarWindEngine::handle_overlay_click(int32_t x, int32_t y) {
    auto hit_opt = overlay_hit_test(x, y);
    if (!hit_opt) return;
    int32_t hit = *hit_opt;
    switch (active_overlay.kind) {
    case OverlayKind::None: break;
    case OverlayKind::GameOptions:
        switch (hit) {
        case 0: audio.settings.game_speed = (audio.settings.game_speed % 5) + 1; save_preferences(); break;
        case 1: audio.settings.scroll_speed = (audio.settings.scroll_speed % 5) + 1; save_preferences(); break;
        case 2: opponent_difficulty = (opponent_difficulty % 3) + 1; save_preferences(); break;
        case 3: show_health_bars_option = !show_health_bars_option; save_preferences(); break;
        case 4: voices_enabled = !voices_enabled; save_preferences(); break;
        case 5: use_food_option = !use_food_option; save_preferences(); break;
        case 6: friendly_fire_option = !friendly_fire_option; save_preferences(); break;
        case 7: cinematic_subtitles = !cinematic_subtitles; save_preferences(); break;
        case 8: show_tips_at_startup = !show_tips_at_startup; save_preferences(); break;
        case 9: build_campaign(camp_faction, (camp_mission + 1) % 12); break;
        case 10: active_overlay = Overlay::none(); break;
        default: break;
        }
        break;
    case OverlayKind::SoundOptions:
        switch (hit) {
        case 0: audio.settings.sfx_enabled = !audio.settings.sfx_enabled; save_preferences(); break;
        case 1: audio.settings.sfx_volume = (audio.settings.sfx_volume >= 64) ? 16 : std::min(64, audio.settings.sfx_volume + 16); save_preferences(); break;
        case 2: audio.settings.music_enabled = !audio.settings.music_enabled; save_preferences(); break;
        case 3: audio.settings.music_volume = (audio.settings.music_volume >= 64) ? 16 : std::min(64, audio.settings.music_volume + 16); save_preferences(); break;
        case 4:
            music_selection = (music_selection + 1) % 7;
            save_preferences();
            if (music_selection > 0) audio.play_music(music_selection - 1);
            break;
        case 5: audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x80020001u), false}}); break;
        case 6: active_overlay = Overlay::none(); break;
        default: break;
        }
        break;
    case OverlayKind::TutorialPicker:
        active_overlay = Overlay::none();
        if (hit >= 0 && hit < 8) {
            tutorial_lesson_index = 0;
            start_mission(51 + hit);
        }
        break;
    case OverlayKind::ScenarioBrowser:
        if (hit >= 0 && hit < 8) {
            int32_t idx = overlay_scroll + hit;
            if (idx >= 0 && idx < static_cast<int32_t>(scenario_paths.size())) {
                active_overlay = Overlay::none();
                start_scenario(scenario_paths[static_cast<size_t>(idx)]);
            }
        } else if (hit == 8) {
            overlay_scroll = std::max(0, overlay_scroll - 8);
        } else if (hit == 9) {
            if (overlay_scroll + 8 < static_cast<int32_t>(scenario_paths.size())) overlay_scroll += 8;
        } else if (hit == 10) {
            active_overlay = Overlay::none();
        }
        break;
    case OverlayKind::LoadSave:
        if (active_overlay.saving) {
            static const char* kNames[4] = {"QUICKSAV.SAV", "SLOT1.SAV", "SLOT2.SAV", "SLOT3.SAV"};
            if (hit >= 0 && hit < 4) {
                auto target = save_directory() / kNames[hit];
                if (save_native_warsav(target)) {
                    post_status_notice(std::string("Saved to ") + kNames[hit]);
                    active_overlay = Overlay::none();
                } else {
                    post_status_notice(std::string("Failed to save ") + kNames[hit]);
                }
            } else if (hit == 8) {
                active_overlay = Overlay::none();
            }
        } else {
            if (hit >= 0 && hit < 8) {
                int32_t idx = overlay_scroll + hit;
                if (idx >= 0 && idx < static_cast<int32_t>(save_file_paths.size()) &&
                    load_native_warsav(save_file_paths[static_cast<size_t>(idx)])) {
                    post_status_notice("Loaded " + save_file_paths[static_cast<size_t>(idx)].filename().string());
                }
            } else if (hit == 8) {
                active_overlay = Overlay::none();
            }
        }
        break;
    case OverlayKind::Credits:
        if (hit == 0) overlay_scroll = std::max(0, overlay_scroll - 5);
        else if (hit == 1) overlay_scroll = std::min(std::max(0, static_cast<int32_t>(overlay_lines.size()) - 15), overlay_scroll + 5);
        else if (hit == 2) active_overlay = Overlay::none();
        break;
    case OverlayKind::Cinematics:
        if (hit == 1) overlay_scroll = std::max(0, overlay_scroll - 12);
        else if (hit == 2) { if (overlay_scroll + 12 < static_cast<int32_t>(cinematic_paths.size())) overlay_scroll += 12; }
        else if (hit >= 10) {
            int32_t idx = overlay_scroll + hit - 10;
            if (SmackerPlayer::kAvailable && idx >= 0 && idx < static_cast<int32_t>(cinematic_paths.size())) {
                pending_cinematic = cinematic_paths[static_cast<size_t>(idx)];
            }
        } else {
            active_overlay = Overlay::none();
        }
        break;
    case OverlayKind::OnlineHelp:
        active_overlay = Overlay::none();
        break;
    case OverlayKind::TutorialLesson:
        if (hit == 0) { tutorial_lesson_index = std::max(0, tutorial_lesson_index - 1); open_overlay({OverlayKind::TutorialLesson, false}); }
        else if (hit == 1) { tutorial_lesson_index = std::min(70, tutorial_lesson_index + 1); open_overlay({OverlayKind::TutorialLesson, false}); }
        else { active_overlay = Overlay::none(); }
        break;
    case OverlayKind::HallOfHeroes:
        if (hit == 8) {
            active_overlay = Overlay::none();
            build_campaign(camp_faction, std::min(11, camp_mission + 1));
            screen = Screen::Campaign;
            audio.play_music(MovementWorld::kMenuMusicTrack);
        }
        break;
    }
}

bool WarWindEngine::save_native_warsav(const std::filesystem::path& path) {
    if (!world) return false;
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    world->save_kind = (screen == Screen::HallOfHeroes) ? 3 : 1;
    world->camera_cell = Cell{std::max(0, std::min(127, camera_x / 24)), std::max(0, std::min(127, camera_y / 24))};
    auto bytes = world->save_warsav();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return f.good();
}

bool WarWindEngine::load_native_warsav(const std::filesystem::path& path) {
    auto data = read_file_bytes(path);
    if (!data || data->size() < 6 || std::memcmp(data->data(), "WARMAP", 6) != 0) return false;
    auto loaded = MovementWorld::load_warsav(*data, executable);
    if (!loaded) return false;
    world.emplace(std::move(loaded->first));
    world_map = world->map;
    level_bytes = *data;
    int32_t f1_fac = world->player_i32(1, 0x2a);
    if (f1_fac == 0) f1_fac = camp_faction;
    camp_faction = std::max(1, std::min(4, f1_fac));
    camp_mission = std::max(0, std::min(11, world->mission_index));
    build_hud_frame(camp_faction);
    world->live_mission_mode = true;
    world->start_recording_world_draws();
    install_world_callbacks(*world);
    leader_type_4c5588 = world->leader_type_4c5588;
    hero_roster = std::make_pair(world->hero_roster_8b0a30, world->hero_cargo_74d3e0);
    hud_tick = HUDTickState{};
    hud_mode = 5;
    hud_end_screen = 0;
    top_hud_requests = world->top_hud_draws(keyboard.hud_visible, world->hud_frame_4);
    submenu_border_request.clear();
    renderer.reset_mission();
    renderer.bake_terrain(*data);
    audio.stop_all_ambient();
    camera_x = std::max(0, std::min(127 * 24, world->camera_cell.x * 24));
    camera_y = std::max(0, std::min(127 * 24, world->camera_cell.y * 24));
    explored_coarse.clear();
    visible_coarse.clear();
    update_sight();
    mission_outcome = MovementWorld::MissionOutcome::Ongoing;
    active_overlay = Overlay::none();
    options_handler = std::nullopt;
    mission_modal = MissionModal::None;
    if (world->save_kind == 3) open_hall_of_heroes();
    else screen = Screen::Mission;
    return true;
}

} // namespace ww2
