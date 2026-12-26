#include "sdl3/engine.hpp"

#include "core/resources.hpp"

#include <algorithm>
#include <cstdio>

namespace ww2 {

// ===== OptionsScreensSDL (0x41a9d0) =====

void WarWindEngine::apply_game_options() {
    const auto& o = game_options;
    audio.settings.sfx_enabled = (o.sfx_on() != 0);
    audio.settings.sfx_volume = std::max(0, std::min(64, o.sfx_volume()));
    audio.settings.music_enabled = (o.music_on() != 0);
    audio.settings.music_volume = std::max(0, std::min(64, o.music_volume()));
    audio.settings.game_speed = o.game_speed() + 1;
    audio.settings.scroll_speed = o.scroll_speed();
    opponent_difficulty = o.difficulty();
    cinematic_subtitles = (o.subtitles() != 0);
    show_health_bars_option = (o.health_bars() != 0);
    voices_enabled = (o.voices() != 0);
    use_food_option = (o.use_food() != 0);
    friendly_fire_option = (o.friendly_fire() != 0);
    music_selection = o.music_track() + 1;
    keyboard.scroll_speed = o.scroll_speed();
    keyboard.music_track = o.music_track();
    if (world) {
        world->game_speed_setting = o.game_speed();
        world->difficulty = o.difficulty();
        world->friendly_fire_4bbd80 = o.friendly_fire();
        world->option_4bbd70 = o.subtitles();
        world->alternate_resource_rules = (o.use_food() != 0);
    }
}

void WarWindEngine::save_options_to_registry() {
    for (const auto& kv : GameOptions::sound_keys()) registry[kv.first] = game_options[kv.second];
    for (const auto& kv : GameOptions::game_keys()) registry[kv.first] = game_options[kv.second];
    save_preferences();
}

void WarWindEngine::open_options(int32_t mode) {
    OptionsScreen s(game_options);
    s.mode = mode;
    s.use_food_row = (executable.byte(0x4c603c) != 0);
    if (mode == 5) {
        s.script = current_level_number;
        s.tutorial_index = is_tutorial_level ? tutorial_index : (current_level_number == 0 ? -1 : camp_mission);
        s.tutorial_chain = world ? world->tutorial_mode : false;
    } else {
        s.script = camp_level_number;
        s.tutorial_index = camp_mission;
    }
    if (s.tutorial_index >= 0 && s.tutorial_index < 12) {
        s.tutorial_script = executable.int32(0x4c6280 + 4 * s.tutorial_index);
    }
    options_font = font_normal;
    options_prev_font = font_normal;
    options_handler = std::move(s);
    run_options([](OptionsScreen& scr, const auto& m, const auto& d) { return scr.open(m, d); });
}

void WarWindEngine::poll_options_request() {
    if (options_handler || screen != Screen::Mission || mission_outcome != MovementWorld::MissionOutcome::Ongoing ||
        !world || world->talk_side_4c5f98 == 0) return;
    world->talk_side_4c5f98 = 0;
    bool merchant = (world->dword_4c6d3c == 10);
    if (merchant) return;
    apply_options_effects({OptionsEffect::sfx_attenuation(-10000)});
    open_options(5);
}

void WarWindEngine::run_options(const std::function<std::vector<OptionsEffect>(
    OptionsScreen&, const std::function<int32_t(const OptionsDraw&)>&,
    const std::function<void(const OptionsDraw&)>&)>& body) {
    if (!options_handler) return;
    auto& s = *options_handler;
    s.cursor_x = static_cast<int16_t>(mouse_pos.first);
    s.cursor_y = static_cast<int16_t>(mouse_pos.second);
    s.now = millisecond_clock();
    s.tips = show_tips_at_startup ? 1 : 0;
    s.preview_playing = audio.is_playing(static_cast<int32_t>(0x800203e0u));
    std::swap(fb, options_canvas);
    auto fx = body(s, [this](const OptionsDraw& op) { return options_measure(op); },
                      [this](const OptionsDraw& op) { options_draw(op); });
    std::swap(fb, options_canvas);
    game_options = s.options;
    apply_game_options();
    apply_options_effects(fx);
}

void WarWindEngine::options_idle() {
    poll_options_request();
    if (!options_handler || active_overlay != Overlay::none()) return;
    run_options([](OptionsScreen& s, const auto& m, const auto& d) { return s.tick(m, d); });
}

bool WarWindEngine::options_mouse(int32_t x, int32_t y, bool down) {
    mouse_pos = {x, y};
    int16_t px = static_cast<int16_t>(x), py = static_cast<int16_t>(y);
    run_options([=](OptionsScreen& s, const auto& m, const auto& d) {
        return down ? s.press(px, py, m, d) : s.release(px, py, m, d);
    });
    return !options_quit_requested;
}

bool WarWindEngine::options_key(SDL_Keycode sym) {
    auto vk = virtual_key(sym);
    if (!vk) return true;
    run_options([vk](OptionsScreen& s, const auto&, const auto&) { return s.key(*vk); });
    return !options_quit_requested;
}

void WarWindEngine::apply_options_effects(const std::vector<OptionsEffect>& effects) {
    bool save = false;
    for (const auto& e : effects) {
        switch (e.kind) {
        case OptionsEffect::Kind::Sound:
            audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(e.res), false}});
            break;
        case OptionsEffect::Kind::Music:
            if (e.value < 0) audio.stop_music();
            else audio.play_music(e.value);
            break;
        case OptionsEffect::Kind::MusicAttenuation:
            break;
        case OptionsEffect::Kind::SfxAttenuation:
            if (e.value == -10000) audio.stop_all_ambient();
            break;
        case OptionsEffect::Kind::SpeedTables:
            speed_tables_465530 = e.value;
            if (world) world->speed_tables_465530 = e.value;
            break;
        case OptionsEffect::Kind::Subtitles:
            if (world) {
                world->flags_579450 = e.flag ? (world->flags_579450 | 0x2800) : (world->flags_579450 & ~0x2800);
            }
            break;
        case OptionsEffect::Kind::WriteSetting:
            registry[e.key] = e.value;
            save = true;
            break;
        case OptionsEffect::Kind::Tips:
            show_tips_at_startup = (e.value != 0);
            if (e.value != 0) current_tip_index = 0;
            save = true;
            break;
        case OptionsEffect::Kind::Reseed:
            if (world) world->movement_rng = CRand(millisecond_clock());
            break;
        case OptionsEffect::Kind::ReturnToGame:
            options_handler = std::nullopt;
            break;
        case OptionsEffect::Kind::MainMenu:
            options_handler = std::nullopt;
            if (screen == Screen::Mission) {
                audio.stop_all_ambient();
                world = std::nullopt;
                mission_modal = MissionModal::None;
            }
            screen = Screen::MainMenu;
            break;
        case OptionsEffect::Kind::EndMission:
            audio.stop_all_ambient();
            break;
        case OptionsEffect::Kind::Quit:
            options_quit_requested = true;
            break;
        case OptionsEffect::Kind::Restart:
            if (options_handler) start_mission(options_handler->script);
            break;
        case OptionsEffect::Kind::StartCampaignMission:
            options_handler = std::nullopt;
            start_mission(camp_level_number);
            break;
        case OptionsEffect::Kind::LoadGame:
            open_overlay(Overlay::load_save(false));
            break;
        case OptionsEffect::Kind::SaveGame:
            open_overlay(Overlay::load_save(true));
            break;
        case OptionsEffect::Kind::TutorialLessons:
            options_handler = std::nullopt;
            open_tutorial_slides();
            break;
        case OptionsEffect::Kind::Cinematics:
            open_cinematics_replay();
            break;
        case OptionsEffect::Kind::Credits:
            open_credits_screen(0x41a9d0u);
            break;
        case OptionsEffect::Kind::F9:
            break;
        }
    }
    if (save) save_preferences();
}

const D3GRBank* WarWindEngine::options_bank(uint32_t res) {
    if (auto it = options_banks.find(res); it != options_banks.end()) return &it->second;
    char archive[16];
    std::snprintf(archive, sizeof(archive), "RES.%03u", (res >> 16) & 0xffu);
    auto d = load_resource_entry(data_dir, archive, static_cast<int32_t>(res & 0xffffu));
    if (!d) return nullptr;
    auto b = D3GRBank::parse(*d);
    if (!b) return nullptr;
    auto [it, _] = options_banks.emplace(res, std::move(*b));
    return &it->second;
}

int32_t WarWindEngine::options_wrap(const OptionsDraw& op, bool draw) {
    std::vector<uint8_t> s;
    int32_t first = 0, max_lines = 0x63, mode = 0, x = 0, y = 0, lh = 0, w = 0;
    if (op.kind == OptionsDraw::Kind::Wrap6) {
        s = screen_string(op.res);
        mode = op.a; x = op.b; y = op.c; lh = op.d; w = op.e;
    } else if (op.kind == OptionsDraw::Kind::Wrap) {
        s = screen_string(op.res);
        first = op.a; max_lines = op.b; mode = op.c; x = op.d; y = op.e; lh = op.f; w = op.g;
    } else {
        return 0;
    }
    const auto& font = options_font;
    bool hang = false;
    return ScreenLayout::wrap(
        s, first, max_lines, mode, x, y, lh, w,
        [&](uint8_t ch) { return Canvas8::glyph_advance(ch, font); },
        hang,
        [&](const TextDraw& t) {
            if (!draw) return;
            if (t.kind == TextDraw::Kind::Cursor) {
                options_pen = {t.a, t.b};
            } else {
                std::vector<uint8_t> bytes;
                int32_t i = t.a, n = t.b;
                while (n != 0 && i >= 0 && static_cast<size_t>(i) < s.size() && s[static_cast<size_t>(i)] != 0) {
                    bytes.push_back(s[static_cast<size_t>(i)]);
                    ++i;
                    n = wrap_sub(n, 1);
                }
                options_pen.first = fb.draw_bytes(bytes, font, options_pen.first, options_pen.second);
            }
        });
}

int32_t WarWindEngine::options_measure(const OptionsDraw& op) {
    return options_wrap(op, false);
}

void WarWindEngine::options_draw(const OptionsDraw& op) {
    switch (op.kind) {
    case OptionsDraw::Kind::Font:
        options_prev_font = options_font;
        options_font = screen_font(op.res);
        break;
    case OptionsDraw::Kind::RestoreFont:
        std::swap(options_font, options_prev_font);
        break;
    case OptionsDraw::Kind::Panel: {
        CRand rng;
        auto bank = D3GRBank::parse(dialog_tile_bank);
        if (!bank) return;
        for (const auto& t : ScreenLayout::stone_panel(op.a, op.b, op.c, op.d, op.flag, rng)) {
            if (auto f = bank->frame(t.frame)) fb.blit(*f, t.x + f->x, t.y + f->y, true);
        }
        break;
    }
    case OptionsDraw::Kind::Sprite:
        if (const auto* b = options_bank(op.res)) {
            if (auto f = b->frame(op.a)) fb.blit(*f, op.b + f->x, op.c + f->y, true);
        }
        break;
    case OptionsDraw::Kind::Cursor:
        options_pen = {op.a, op.b};
        break;
    case OptionsDraw::Kind::Text:
    case OptionsDraw::Kind::Prompt:
        options_pen.first = fb.draw_bytes(screen_string(op.res), options_font, options_pen.first, options_pen.second);
        break;
    case OptionsDraw::Kind::Centered: {
        auto s = screen_string(op.res);
        int32_t width = 0;
        for (uint8_t b : s) width += Canvas8::glyph_advance(b, options_font);
        fb.draw_bytes(s, options_font, wrap_add(op.a, wrap_sub(op.c, width) >> 1), op.b);
        break;
    }
    case OptionsDraw::Kind::Wrap6:
    case OptionsDraw::Kind::Wrap:
        (void)options_wrap(op, true);
        break;
    case OptionsDraw::Kind::Sound:
        audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(op.res), false}});
        break;
    case OptionsDraw::Kind::World:
        draw_mission_view();
        break;
    }
}

// ===== EndOfMissionScreens =====

const std::vector<uint8_t>& WarWindEngine::screen_font(uint32_t id) {
    if (auto it = screen_fonts.find(id); it != screen_fonts.end()) return it->second;
    auto f = load_resource_entry(data_dir, "RES.001", static_cast<int32_t>(id & 0xffffu));
    auto [it, _] = screen_fonts.emplace(id, f ? std::move(*f) : font_normal);
    return it->second;
}

std::vector<uint8_t> WarWindEngine::screen_string(uint32_t id) const {
    auto d = load_resource_entry(data_dir, "RES.000", static_cast<int32_t>(id & 0xffffu));
    if (!d) return {};
    std::vector<uint8_t> out;
    for (uint8_t b : *d) {
        if (b == 0) break;
        out.push_back(b);
    }
    if (g_game_text) g_game_text->entry(static_cast<int32_t>(id & 0xffffu), out);
    return out;
}

int32_t WarWindEngine::screen_wrap6(const ScreenDraw& d) {
    std::vector<uint8_t> s;
    if (d.kind == ScreenDraw::Kind::Wrap6) s = screen_string(d.res);
    else if (d.kind == ScreenDraw::Kind::Wrap6Entity) s = painter_entity_text;
    else return 0;
    const auto& font = painter_font;
    bool hang = false;
    return ScreenLayout::wrap(
        s, 0, 0x63, d.a, d.b, d.c, d.d, d.e,
        [&](uint8_t ch) { return Canvas8::glyph_advance(ch, font); },
        hang,
        [&](const TextDraw& t) {
            if (t.kind == TextDraw::Kind::Cursor) {
                painter_pen = {t.a, t.b};
            } else {
                std::vector<uint8_t> bytes;
                int32_t i = t.a, n = t.b;
                while (n != 0 && i >= 0 && static_cast<size_t>(i) < s.size() && s[static_cast<size_t>(i)] != 0) {
                    bytes.push_back(s[static_cast<size_t>(i)]);
                    ++i;
                    n = wrap_sub(n, 1);
                }
                painter_pen.first = fb.draw_bytes(bytes, font, painter_pen.first, painter_pen.second);
            }
        });
}

void WarWindEngine::screen_draw(const ScreenDraw& d) {
    switch (d.kind) {
    case ScreenDraw::Kind::Font:
        painter_font = screen_font(d.res);
        break;
    case ScreenDraw::Kind::Centered: {
        auto s = screen_string(d.res);
        int32_t width = 0;
        for (uint8_t b : s) width += Canvas8::glyph_advance(b, painter_font);
        fb.draw_bytes(s, painter_font, wrap_add(d.a, wrap_sub(d.c, width) >> 1), d.b);
        break;
    }
    case ScreenDraw::Kind::Cursor:
        painter_pen = {d.a, d.b};
        break;
    case ScreenDraw::Kind::Formatted: {
        auto s = screen_string(d.res);
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            if (s[i] == 0x25 && (s[i + 1] == 0x64 || s[i + 1] == 0x69)) {
                std::string num = std::to_string(d.a);
                std::vector<uint8_t> out(s.begin(), s.begin() + static_cast<ptrdiff_t>(i));
                out.insert(out.end(), num.begin(), num.end());
                out.insert(out.end(), s.begin() + static_cast<ptrdiff_t>(i + 2), s.end());
                s = std::move(out);
                break;
            }
        }
        painter_pen.first = fb.draw_bytes(s, painter_font, painter_pen.first, painter_pen.second);
        break;
    }
    case ScreenDraw::Kind::ResourceText:
        painter_pen.first = fb.draw_bytes(screen_string(d.res), painter_font, painter_pen.first, painter_pen.second);
        break;
    case ScreenDraw::Kind::Panel: {
        CRand rng;
        bool fill_only = (world && world->dword_4c6d3c == 3);
        auto bank = D3GRBank::parse(dialog_tile_bank);
        if (!bank) return;
        for (const auto& t : ScreenLayout::stone_panel(d.a, d.b, d.c, d.d, fill_only, rng)) {
            if (auto f = bank->frame(t.frame)) fb.blit(*f, t.x + f->x, t.y + f->y, true);
        }
        break;
    }
    case ScreenDraw::Kind::Sound:
        audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(d.res), false}});
        break;
    case ScreenDraw::Kind::Wrap6:
    case ScreenDraw::Kind::Wrap6Entity:
        (void)screen_wrap6(d);
        break;
    }
}

void WarWindEngine::draw_objective_modal() {
    if (!world) return;
    if (current_level_number == 0) {
        draw_custom_goal_modal();
        return;
    }
    objective_geometry = world->objective_modal(
        [this](const ScreenDraw& d) { return screen_wrap6(d); },
        [this](const ScreenDraw& d) { screen_draw(d); });
}

void WarWindEngine::draw_scenario_message_modal() {
    if (!world) return;
    int32_t e = world->selection.head;
    painter_entity_text.clear();
    for (int32_t i = 0; i < 640 - 0x192; ++i) {
        uint8_t b = static_cast<uint8_t>(world->entities.int8(e, 0x192 + i) & 0xff);
        if (b == 0) break;
        painter_entity_text.push_back(b);
    }
    bool played = message_voice_played;
    std::vector<ScreenDraw> sounds;
    objective_geometry = world->scenario_message_modal(
        e, played,
        [this](const ScreenDraw& d) { return screen_wrap6(d); },
        [&](const ScreenDraw& d) {
            if (d.kind == ScreenDraw::Kind::Sound) sounds.push_back(d);
            else screen_draw(d);
        });
    message_voice_played = played;
    for (const auto& s : sounds) screen_draw(s);
}

void WarWindEngine::dismiss_scenario_message() {
    if (!world) return;
    int32_t e = world->selection.head;
    world->mission_flag_5e6c = 0;
    world->dialog_4c5e68 = 0;
    message_voice_played = false;
    if (e != 0) world->apply_bits(e, 0x56, 4, 2);
    mission_modal = MissionModal::None;
    modal_hover = std::nullopt;
}

void WarWindEngine::sync_core_dialog() {
    if (!world || mission_modal != MissionModal::None || world->dialog_4c5e68 == 0) return;
    mission_modal = (world->mission_flag_5e6c == 1) ? MissionModal::ScenarioMessage : MissionModal::MissionGoal;
    modal_hover = std::nullopt;
}

int32_t WarWindEngine::end_faction() const {
    int32_t f = world ? world->player_i32(world->local_player, 0x2a) : 0;
    return (f >= 1 && f <= 4) ? f : std::max(1, std::min(4, camp_faction));
}

void WarWindEngine::latch_mission_end() {
    if (!world) return;
    mission_outcome = world->mission_outcome_flags();
    end_flags = EndFlags{world->mission_flag_617c != 0, world->mission_flag_6184 != 0, world->mission_flag_6180 != 0};
    bool won = end_flags.victory || end_flags.alternate;
    int32_t f = end_faction();
    end_screen_palette = std::nullopt;
    if (auto d = load_resource_entry(data_dir, "RES.004", (won ? 0x0f : 0x17) + f); d && d->size() >= 16) {
        size_t pal_base = static_cast<size_t>((*d)[12]) | (static_cast<size_t>((*d)[13]) << 8) |
                          (static_cast<size_t>((*d)[14]) << 16) | (static_cast<size_t>((*d)[15]) << 24);
        if (auto p = Palette::from_raw(*d, pal_base + 4)) {
            auto rgb = p->rgb;
            rgb[0] = 0; rgb[1] = 0; rgb[2] = 0;
            rgb[765] = 255; rgb[766] = 255; rgb[767] = 255;
            end_screen_palette = Palette{rgb};
        }
    }
    end_screen_background = std::nullopt;
    if (auto d = load_resource_entry(data_dir, "RES.004", (won ? 0x13 : 0x1b) + f)) {
        if (auto bank = D3GRBank::parse(*d)) end_screen_background = bank->frame(0);
    }
    if (audio.settings.music_enabled) audio.play_music(won ? 0xa : 9);
    else audio.stop_music();
    if (end_flags.victory) collect_hall_of_heroes();
}

void WarWindEngine::draw_end_screen() {
    fb.clear(0);
    if (end_screen_background) fb.blit(*end_screen_background, end_screen_background->x, end_screen_background->y, false);
    if (world) {
        world->outcome_summary(0x70,
                               [this](const ScreenDraw& d) { return screen_wrap6(d); },
                               [this](const ScreenDraw& d) { screen_draw(d); });
    }
}

std::optional<std::filesystem::path> WarWindEngine::cinematic_path(const std::optional<std::string>& path) const {
    if (!path || !SmackerPlayer::kAvailable) return std::nullopt;
    std::filesystem::path p = data_dir;
    size_t pos = 0;
    while (pos < path->size()) {
        size_t next = path->find('\\', pos);
        if (next == std::string::npos) next = path->size();
        if (next > pos) p /= path->substr(pos, next - pos);
        pos = next + 1;
    }
    std::error_code ec;
    return std::filesystem::exists(p, ec) ? std::optional<std::filesystem::path>(p) : std::nullopt;
}

void WarWindEngine::end_screen_click() {
    if (!world) return;
    mission_outcome = MovementWorld::MissionOutcome::Ongoing;
    end_screen_background = std::nullopt;
    end_screen_palette = std::nullopt;
    bool won617c = end_flags.victory, alt6184 = end_flags.alternate, lost6180 = end_flags.defeat;
    end_flags = EndFlags{};
    if (is_tutorial_level) {
        if (won617c) {
            int32_t next = tutorial_index + 1;
            int32_t level = (next >= 0 && next < 12) ? executable.int32(0x4c6280 + 4 * next) : -1;
            if (level != -1 && start_mission(level)) return;
        }
        screen = Screen::MainMenu;
        audio.play_music(MovementWorld::kMenuMusicTrack);
        return;
    }
    if (won617c || alt6184) {
        world->scenario_byte_8cd440 = 0;
        world->overlord_gate_4c5eac = 0;
    }
    world->record_campaign_progress(
        [this](const std::string& name) { return campaign_victory_bits(name); },
        [this](const std::string& name, uint32_t v) { set_campaign_victory_bits(name, v); });
    std::optional<std::string> video;
    if (won617c || alt6184) video = world->victory_cinematic(end_faction(), world->mission_index);
    if (lost6180) video = MovementWorld::loss_cinematic(end_faction());
    if (won617c && current_level_number != 0) {
        world->mission_index += 1;
        camp_mission = world->mission_index;
        open_hall_of_heroes();
    } else {
        screen = Screen::MainMenu;
    }
    audio.play_music(MovementWorld::kMenuMusicTrack);
    if (auto p = cinematic_path(video)) pending_cinematic = *p;
}

uint32_t WarWindEngine::campaign_victory_bits(const std::string& name) const {
    auto get = [&](int32_t k) -> uint32_t {
        auto it = campaign_victories.find(k);
        return (it != campaign_victories.end()) ? it->second : 0u;
    };
    if (name == "Sun Scenario Victories") return get(1);
    if (name == "Overlord Scenario Victories") return get(2);
    if (name == "Marines Scenario Victories") return get(3);
    if (name == "Descendants Scenario Victories") return get(4);
    return 0u;
}

void WarWindEngine::set_campaign_victory_bits(const std::string& name, uint32_t v) {
    int32_t f = 0;
    if (name == "Sun Scenario Victories") f = 1;
    else if (name == "Overlord Scenario Victories") f = 2;
    else if (name == "Marines Scenario Victories") f = 3;
    else if (name == "Descendants Scenario Victories") f = 4;
    if (f == 0) return;
    campaign_victories[f] = v;
    save_preferences();
}

// ===== HallOfHeroesSDL (0x45fec0) =====

const std::vector<uint8_t>* WarWindEngine::load_levels_archive_data() {
    if (levels_archive_data) return &*levels_archive_data;
    auto d = read_file_bytes(data_dir / "SCENARIO" / "LEVELS" / "LEVELS.DAT");
    if (!d) return nullptr;
    levels_archive_data = std::move(*d);
    return &*levels_archive_data;
}

const D3GRBank* WarWindEngine::hall_bank(uint32_t res) {
    if (auto it = hall_banks.find(res); it != hall_banks.end()) return &it->second;
    char archive[16];
    std::snprintf(archive, sizeof(archive), "RES.%03u", (res >> 16) & 0xffu);
    auto d = load_resource_entry(data_dir, archive, static_cast<int32_t>(res & 0xffffu));
    if (!d) return nullptr;
    auto b = D3GRBank::parse(*d);
    if (!b) return nullptr;
    auto [it, _] = hall_banks.emplace(res, std::move(*b));
    return &it->second;
}

std::string WarWindEngine::hall_string(uint32_t res) const {
    auto bytes = screen_string(res);
    return std::string(bytes.begin(), bytes.end());
}

int32_t WarWindEngine::hall_wrap(const std::vector<uint8_t>& bytes, int32_t first, int32_t max_lines, int32_t mode,
                                 int32_t x, int32_t y, int32_t line_height, int32_t width, bool draw) {
    const auto& font = hall_font;
    bool hang = false;
    return ScreenLayout::wrap(
        bytes, first, max_lines, mode, x, y, line_height, width,
        [&](uint8_t ch) { return Canvas8::glyph_advance(ch, font); },
        hang,
        [&](const TextDraw& t) {
            if (!draw) return;
            if (t.kind == TextDraw::Kind::Cursor) {
                hall_pen = {t.a, t.b};
            } else {
                std::vector<uint8_t> out;
                int32_t i = t.a, n = t.b;
                while (n != 0 && i >= 0 && static_cast<size_t>(i) < bytes.size() && bytes[static_cast<size_t>(i)] != 0) {
                    out.push_back(bytes[static_cast<size_t>(i)]);
                    ++i;
                    n = wrap_sub(n, 1);
                }
                hall_pen.first = fb.draw_bytes(out, font, hall_pen.first, hall_pen.second);
            }
        });
}

void WarWindEngine::open_hall_of_heroes() {
    const auto* levels = load_levels_archive_data();
    if (!world || !levels) {
        build_campaign(camp_faction, std::min(11, camp_mission + 1));
        screen = Screen::Campaign;
        return;
    }
    world->hall_effects.clear();
    world->hall_setup_1402(*levels);
    leader_type_4c5588 = world->leader_type_4c5588;
    hero_roster = std::make_pair(world->hero_roster_8b0a30, world->hero_cargo_74d3e0);
    hall_font = font_normal;
    hall_pen = {0, 0};
    hall_canvas.clear(0);
    screen = Screen::HallOfHeroes;
    hall_render_to_canvas();
    drain_hall_effects();
}

void WarWindEngine::hall_idle() {
    if (screen != Screen::HallOfHeroes || active_overlay != Overlay::none() || options_handler || !world) return;
    world->hall_tick_1401(millisecond_clock(), static_cast<int16_t>(mouse_pos.first), static_cast<int16_t>(mouse_pos.second));
    drain_hall_effects();
}

void WarWindEngine::hall_mouse_move(int32_t x, int32_t y) {
    if (!world) return;
    world->hall_update_dialog_hover_45eb10(static_cast<int16_t>(x), static_cast<int16_t>(y));
    drain_hall_effects();
}

bool WarWindEngine::hall_mouse_down(int32_t x, int32_t y, bool right) {
    if (!world) return true;
    uint16_t px = static_cast<uint16_t>(x), py = static_cast<uint16_t>(y);
    if (right) world->hall_r_button_down_45fb90(px, py);
    else world->hall_l_button_down_45f770(px, py, game_options.sfx_attenuation());
    drain_hall_effects();
    return !hall_quit_requested;
}

bool WarWindEngine::hall_mouse_up(int32_t x, int32_t y, bool right) {
    if (!world) return true;
    uint16_t px = static_cast<uint16_t>(x), py = static_cast<uint16_t>(y);
    if (right) {
        world->hall_r_button_up_45fb70();
    } else {
        static const std::vector<uint8_t> kEmpty;
        const auto* levels = load_levels_archive_data();
        world->hall_l_button_up_45ee10(px, py, levels ? *levels : kEmpty, game_options.sfx_attenuation());
    }
    drain_hall_effects();
    return !hall_quit_requested;
}

bool WarWindEngine::hall_key(SDL_Keycode sym, SDL_Keymod mod) {
    if (!world) return true;
    auto vk = virtual_key(sym);
    if (!vk) return true;
    bool shift = (mod & SDL_KMOD_SHIFT) != 0;
    (void)world->hall_key_down_45fdf0(
        *vk, shift,
        [this](uint8_t ch) { return Canvas8::glyph_advance(ch, hall_font); },
        [this](const std::vector<uint8_t>& bytes) {
            int32_t w = 0;
            for (uint8_t b : bytes) w += Canvas8::glyph_advance(b, hall_font);
            return w;
        });
    drain_hall_effects();
    return !hall_quit_requested;
}

void WarWindEngine::hall_render_to_canvas() {
    if (!world) return;
    int16_t px = static_cast<int16_t>(mouse_pos.first), py = static_cast<int16_t>(mouse_pos.second);
    std::swap(fb, hall_canvas);
    auto draws = world->hall_render_45c460(
        px, py,
        [this](uint32_t r) { return hall_string(r); },
        [this](int32_t first, int32_t max_l, int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t res) {
            return hall_wrap(screen_string(res), first, max_l, mode, x, y, lh, w, false);
        },
        [this](int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t res) {
            return hall_wrap(screen_string(res), 0, 0x63, mode, x, y, lh, w, false);
        });
    for (const auto& op : draws) hall_apply_draw(op);
    std::swap(fb, hall_canvas);
    leader_type_4c5588 = world->leader_type_4c5588;
}

void WarWindEngine::hall_apply_draw(const HallDraw& op) {
    switch (op.kind) {
    case HallDraw::Kind::Sprite:
        if (const auto* b = hall_bank(op.res_id)) {
            if (auto f = b->frame(op.a)) fb.blit(*f, op.b + f->x, op.c + f->y, true);
        }
        break;
    case HallDraw::Kind::FillRect:
        fb.fill_rect(op.a, op.b, op.c, op.d, static_cast<uint8_t>(op.e & 0xff));
        break;
    case HallDraw::Kind::FrameRect:
        fb.stroke_rect(op.a, op.b, op.c, op.d, static_cast<uint8_t>(op.f & 0xff));
        break;
    case HallDraw::Kind::SetFont:
        hall_font = screen_font(op.res_id);
        break;
    case HallDraw::Kind::MoveCursor:
        hall_pen = {op.a, op.b};
        break;
    case HallDraw::Kind::DrawChar: {
        std::vector<uint8_t> one{op.ch};
        hall_pen.first = fb.draw_bytes(one, hall_font, hall_pen.first, hall_pen.second);
        break;
    }
    case HallDraw::Kind::DrawText: {
        std::vector<uint8_t> bytes(op.text.begin(), op.text.end());
        hall_pen.first = fb.draw_bytes(bytes, hall_font, hall_pen.first, hall_pen.second);
        break;
    }
    case HallDraw::Kind::DrawStringID:
        hall_pen.first = fb.draw_bytes(screen_string(op.res_id), hall_font, hall_pen.first, hall_pen.second);
        break;
    case HallDraw::Kind::DrawCenteredText: {
        std::vector<uint8_t> s(op.text.begin(), op.text.end());
        int32_t tw = 0;
        for (uint8_t b : s) tw += Canvas8::glyph_advance(b, hall_font);
        fb.draw_bytes(s, hall_font, op.a + ((op.c - tw) >> 1), op.b);
        break;
    }
    case HallDraw::Kind::DrawCenteredStringID: {
        auto s = screen_string(op.res_id);
        int32_t tw = 0;
        for (uint8_t b : s) tw += Canvas8::glyph_advance(b, hall_font);
        fb.draw_bytes(s, hall_font, op.a + ((op.c - tw) >> 1), op.b);
        break;
    }
    case HallDraw::Kind::DrawWrappedScroll:
        (void)hall_wrap(screen_string(op.res_id), op.a, op.b, op.c, op.d, op.e, op.f, op.g, true);
        break;
    case HallDraw::Kind::DrawWrappedBox:
        if (op.a != 2) (void)hall_wrap(screen_string(op.res_id), 0, 0x63, op.a, op.b, op.c, op.d, op.e, true);
        break;
    case HallDraw::Kind::StonePanel: {
        CRand rng;
        auto bank = D3GRBank::parse(dialog_tile_bank);
        if (!bank) return;
        for (const auto& t : ScreenLayout::stone_panel(op.a, op.b, op.c, op.d, false, rng)) {
            if (auto f = bank->frame(t.frame)) fb.blit(*f, t.x + f->x, t.y + f->y, true);
        }
        break;
    }
    case HallDraw::Kind::SetCursor:
        break;
    }
}

void WarWindEngine::drain_hall_effects() {
    if (!world) return;
    auto effects = std::move(world->hall_effects);
    world->hall_effects.clear();
    for (const auto& e : effects) {
        switch (e.kind) {
        case HallEffect::Kind::Render:
            hall_render_to_canvas();
            break;
        case HallEffect::Kind::FillRect:
            hall_canvas.fill_rect(e.a, e.b, e.c, e.d, static_cast<uint8_t>(e.e & 0xff));
            break;
        case HallEffect::Kind::Sound:
            audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(e.res_id), false}});
            break;
        case HallEffect::Kind::Transition:
            if (e.a == 0x476b40) {
                hall_start_next_mission();
                return;
            } else if (e.a == 0x424f00) {
                if (world) {
                    world->hall_teardown_1403();
                    leader_type_4c5588 = world->leader_type_4c5588;
                    hero_roster = std::make_pair(world->hero_roster_8b0a30, world->hero_cargo_74d3e0);
                }
                world = std::nullopt;
                screen = Screen::MainMenu;
                audio.play_music(MovementWorld::kMenuMusicTrack);
                return;
            }
            break;
        case HallEffect::Kind::CloseApp:
            hall_quit_requested = true;
            break;
        case HallEffect::Kind::LoadGameDialog:
            open_overlay(Overlay::load_save(false));
            break;
        case HallEffect::Kind::SaveGameDialog:
            open_overlay(Overlay::load_save(true));
            break;
        default:
            break;
        }
    }
}

void WarWindEngine::hall_start_next_mission() {
    if (!world) return;
    world->hall_teardown_1403();
    int32_t next_mission = world->mission_index;
    int32_t faction = world->player_i32(1, 0x2a);
    if (faction == 0) faction = camp_faction;
    int32_t next_level = world->campaign_death_script(faction, next_mission);
    leader_type_4c5588 = world->leader_type_4c5588;
    hero_roster = std::make_pair(world->hero_roster_8b0a30, world->hero_cargo_74d3e0);
    pending_hall_carry = world->hall_memory;
    camp_faction = faction;
    camp_mission = next_mission;
    camp_level_number = next_level;
    if (next_level > 0 && start_mission(next_level)) return;
    pending_hall_carry = std::nullopt;
    screen = Screen::MainMenu;
    audio.play_music(MovementWorld::kMenuMusicTrack);
}

// ===== ExtraScreensSDL (Credits, Cinematics replay, Tutorial slideshow) =====

void WarWindEngine::open_credits_screen(uint32_t return_handler) {
    auto data = read_file_bytes(data_dir.parent_path() / "credits.txt");
    if (!data) data = read_file_bytes(data_dir / "credits.txt");
    if (!data) {
        std::string fallback = "War Wind II\n\x1b";
        data = std::vector<uint8_t>(fallback.begin(), fallback.end());
    }
    CreditsScreen cr;
    auto [draws, fx] = cr.open(*data, return_handler, millisecond_clock());
    credits_handler = std::move(cr);
    apply_credits(draws, fx);
}

void WarWindEngine::credits_idle() {
    if (!credits_handler) return;
    auto [draws, fx] = credits_handler->tick(millisecond_clock());
    apply_credits(draws, fx);
}

void WarWindEngine::credits_dismiss() {
    if (!credits_handler) return;
    auto [draws, fx] = credits_handler->close_420810();
    apply_credits(draws, fx);
}

void WarWindEngine::apply_credits(const std::vector<CreditsDraw>& draws, const std::vector<CreditsEffect>& effects) {
    std::swap(fb, extra_canvas);
    for (const auto& d : draws) {
        if (d.kind == CreditsDraw::Kind::FillRect) {
            fb.fill_rect(d.a, d.b, d.c, d.d, static_cast<uint8_t>(d.e & 0xff));
        } else if (d.kind == CreditsDraw::Kind::DrawCenteredText) {
            std::vector<uint8_t> s(d.text.begin(), d.text.end());
            int32_t tw = 0;
            for (uint8_t b : s) tw += Canvas8::glyph_advance(b, font_normal);
            fb.draw_bytes(s, font_normal, d.a + ((d.c - tw) >> 1), d.b);
        }
    }
    std::swap(fb, extra_canvas);
    for (const auto& e : effects) {
        if (e.kind == CreditsEffect::Kind::Music) {
            if (e.value < 0) audio.stop_music();
            else audio.play_music(e.value);
        } else if (e.kind == CreditsEffect::Kind::Transition) {
            credits_handler = std::nullopt;
            if (e.handler == 0x424f00u) screen = Screen::MainMenu;
        }
    }
}

void WarWindEngine::open_cinematics_replay() {
    uint32_t mask = 0;
    if (auto it = campaign_victories.find(camp_faction); it != campaign_victories.end()) mask = it->second;
    if (mask == 0) {
        open_overlay({OverlayKind::Cinematics, false});
        return;
    }
    cinematics_queue = CinematicsReplayQueue{mask, 0};
    cinematics_idle();
}

void WarWindEngine::cinematics_idle() {
    if (pending_cinematic || !cinematics_queue) return;
    auto fx = cinematics_queue->tick_1401();
    for (const auto& e : fx) {
        if (e.kind == CinematicsEffect::Kind::PlayVictoryCinematic) {
            if (world) {
                auto path = world->victory_cinematic(camp_faction, e.mission);
                if (auto p = cinematic_path(path)) pending_cinematic = *p;
            }
        } else if (e.kind == CinematicsEffect::Kind::ReturnToOptions) {
            cinematics_queue = std::nullopt;
        }
    }
}

void WarWindEngine::open_tutorial_slides() {
    TutorialSlidesScreen ts(executable);
    auto [draws, fx] = ts.open_1402(
        executable, mouse_pos.first, mouse_pos.second,
        [this](int32_t m, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t res) {
            return tutorial_wrap(res, m, x, y, lh, w, false);
        });
    tutorial_handler = std::move(ts);
    apply_tutorial_effects(fx);
    render_tutorial_draws(draws);
}

void WarWindEngine::tutorial_idle() {
    if (!tutorial_handler || active_overlay != Overlay::none()) return;
    auto draws = tutorial_handler->draw_40e540(
        executable, mouse_pos.first, mouse_pos.second,
        [this](int32_t m, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t res) {
            return tutorial_wrap(res, m, x, y, lh, w, false);
        });
    render_tutorial_draws(draws);
}

void WarWindEngine::tutorial_mouse(int32_t x, int32_t y, bool down) {
    mouse_pos = {x, y};
    if (!tutorial_handler) return;
    auto fx = down ? tutorial_handler->l_button_down(x, y)
                   : tutorial_handler->l_button_up(x, y, executable);
    apply_tutorial_effects(fx);
}

void WarWindEngine::tutorial_key(SDL_Keycode sym) {
    if (!tutorial_handler) return;
    auto vk = virtual_key(sym);
    if (!vk) return;
    auto fx = tutorial_handler->key_down(*vk, executable);
    apply_tutorial_effects(fx);
}

int32_t WarWindEngine::tutorial_wrap(uint32_t res, int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, bool draw) {
    auto bytes = screen_string(res);
    const auto& font = font_normal;
    bool hang = false;
    std::pair<int32_t, int32_t> pen{x, y};
    return ScreenLayout::wrap(
        bytes, 0, 0x63, mode, x, y, lh, w,
        [&](uint8_t ch) { return Canvas8::glyph_advance(ch, font); },
        hang,
        [&](const TextDraw& t) {
            if (!draw) return;
            if (t.kind == TextDraw::Kind::Cursor) {
                pen = {t.a, t.b};
            } else {
                std::vector<uint8_t> out;
                int32_t i = t.a, n = t.b;
                while (n != 0 && i >= 0 && static_cast<size_t>(i) < bytes.size() && bytes[static_cast<size_t>(i)] != 0) {
                    out.push_back(bytes[static_cast<size_t>(i)]);
                    ++i;
                    n = wrap_sub(n, 1);
                }
                pen.first = fb.draw_bytes(out, font, pen.first, pen.second);
            }
        });
}

void WarWindEngine::render_tutorial_draws(const std::vector<TutorialDraw>& draws) {
    std::swap(fb, extra_canvas);
    std::pair<int32_t, int32_t> pen{0, 0};
    for (const auto& d : draws) {
        switch (d.kind) {
        case TutorialDraw::Kind::FillRect:
            fb.fill_rect(d.a, d.b, d.c, d.d, static_cast<uint8_t>(d.e & 0xff));
            break;
        case TutorialDraw::Kind::BlitOpaque:
        case TutorialDraw::Kind::Sprite: {
            char archive[16];
            std::snprintf(archive, sizeof(archive), "RES.%03u", (d.res_id >> 16) & 0xffu);
            if (auto data = load_resource_entry(data_dir, archive, static_cast<int32_t>(d.res_id & 0xffffu))) {
                if (auto bank = D3GRBank::parse(*data)) {
                    if (auto f = bank->frame(d.a)) {
                        fb.blit(*f, d.b + f->x, d.c + f->y, d.kind == TutorialDraw::Kind::Sprite);
                    }
                }
            }
            break;
        }
        case TutorialDraw::Kind::StonePanel: {
            CRand rng;
            if (auto bank = D3GRBank::parse(dialog_tile_bank)) {
                for (const auto& t : ScreenLayout::stone_panel(d.a, d.b, d.c, d.d, false, rng)) {
                    if (auto f = bank->frame(t.frame)) fb.blit(*f, t.x + f->x, t.y + f->y, true);
                }
            }
            break;
        }
        case TutorialDraw::Kind::WrapBox:
            if (d.a != 2) (void)tutorial_wrap(d.res_id, d.a, d.b, d.c, d.d, d.e, true);
            break;
        case TutorialDraw::Kind::MoveCursor:
            pen = {d.a, d.b};
            break;
        case TutorialDraw::Kind::DrawStringID:
            pen.first = fb.draw_bytes(screen_string(d.res_id), font_normal, pen.first, pen.second);
            break;
        case TutorialDraw::Kind::Present:
            break;
        }
    }
    std::swap(fb, extra_canvas);
}

void WarWindEngine::apply_tutorial_effects(const std::vector<TutorialEffect>& effects) {
    for (const auto& e : effects) {
        switch (e.kind) {
        case TutorialEffect::Kind::Sound:
            audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(e.res_id), false}});
            break;
        case TutorialEffect::Kind::Music:
            if (e.value < 0) audio.stop_music();
            else audio.play_music(e.value);
            break;
        case TutorialEffect::Kind::SetFont:
        case TutorialEffect::Kind::Screenshot:
            break;
        case TutorialEffect::Kind::ReturnToMainMenu:
            tutorial_handler = std::nullopt;
            screen = Screen::MainMenu;
            audio.play_music(MovementWorld::kMenuMusicTrack);
            break;
        case TutorialEffect::Kind::StartTutorialMission: {
            tutorial_handler = std::nullopt;
            camp_faction = 5;
            camp_mission = 0;
            int32_t lvl = executable.int32(0x4c6280);
            if (lvl > 0 && start_mission(lvl)) return;
            screen = Screen::MainMenu;
            break;
        }
        }
    }
}

} // namespace ww2
