#include "sdl3/engine.hpp"

#include "core/data_path.hpp"
#include "core/resources.hpp"
#include "sdl3/netplay_ui.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace ww2 {

namespace {

int32_t read_le32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    uint32_t u = static_cast<uint32_t>(d[off]) |
                 (static_cast<uint32_t>(d[off + 1]) << 8) |
                 (static_cast<uint32_t>(d[off + 2]) << 16) |
                 (static_cast<uint32_t>(d[off + 3]) << 24);
    return static_cast<int32_t>(u);
}

Palette with_system_endpoints(const Palette& p) {
    auto rgb = p.rgb;
    if (rgb.size() >= 768) {
        rgb[0] = 0; rgb[1] = 0; rgb[2] = 0;
        rgb[765] = 255; rgb[766] = 255; rgb[767] = 255;
    }
    return Palette{std::move(rgb)};
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

} // namespace

std::optional<std::filesystem::path> WarWindEngine::default_prefs_path() {
    auto cfg = user_config_dir();
    if (!cfg) return std::nullopt;
    return *cfg / "prefs.json";
}

std::filesystem::path WarWindEngine::save_directory() {
    if (auto cfg = user_config_dir()) {
        return *cfg / "saves";
    }
    return std::filesystem::current_path();
}

WarWindEngine::WarWindEngine(const std::filesystem::path& app_dir_in,
                             std::optional<std::filesystem::path> prefs_path_in)
    : app_dir(app_dir_in),
      data_dir(app_dir_in / "DATA"),
      prefs_path(std::move(prefs_path_in)),
      exe_data([&] {
          auto d = read_file_bytes(app_dir_in / "WARWIND2.EXE");
          if (!d) throw std::runtime_error("Cannot read WARWIND2.EXE");
          return *d;
      }()),
      executable([&] {
          auto e = Executable::load(app_dir_in / "WARWIND2.EXE");
          if (!e) throw std::runtime_error("Invalid WARWIND2.EXE");
          return *e;
      }()),
      res001([&] {
          auto d = read_file_bytes(data_dir / "RES.001");
          if (!d) throw std::runtime_error("Cannot read DATA/RES.001");
          return *d;
      }()),
      res008([&] {
          auto d = read_file_bytes(data_dir / "RES.008");
          if (!d) throw std::runtime_error("Cannot read DATA/RES.008");
          return *d;
      }()),
      dialog_tile_bank([&] {
          auto d = load_resource_entry(data_dir, "RES.005", 75);
          if (!d) throw std::runtime_error("Cannot read RES.005[75]");
          return *d;
      }()),
      main_palette([&] {
          auto d = load_resource_entry(data_dir, "RES.001", 0);
          auto p = d ? Palette::from_d3gr(*d, true) : std::nullopt;
          if (!p) throw std::runtime_error("Cannot read RES.001[0] palette");
          return with_system_endpoints(*p);
      }()),
      menu_palette([&] {
          auto d = load_resource_entry(data_dir, "RES.001", 2);
          auto p = d ? Palette::from_d3gr(*d, true) : std::nullopt;
          if (!p) throw std::runtime_error("Cannot read RES.001[2] palette");
          return with_system_endpoints(*p);
      }()),
      font_normal([&] {
          auto d = load_resource_entry(data_dir, "RES.001", 0x36c);
          if (!d) throw std::runtime_error("Cannot read RES.001[0x36c]");
          return *d;
      }()),
      font_limit([&] {
          auto d = load_resource_entry(data_dir, "RES.001", 0x36d);
          if (!d) throw std::runtime_error("Cannot read RES.001[0x36d]");
          return *d;
      }()),
      audio(data_dir),
      renderer(data_dir, exe_data, res001, res008),
      game_options(executable) {
    // Precompute 4 rotated water-cycle palettes (0xf2..0xf5)
    for (int32_t step = 0; step < 4; ++step) {
        auto rgb = main_palette.rgb;
        if (rgb.size() >= 768) {
            constexpr int32_t start = 0xf2;
            for (int32_t j = 0; j < 4; ++j) {
                int32_t src = start + ((step + j) & 3);
                int32_t dst = start + j;
                rgb[static_cast<size_t>(dst * 3 + 0)] = main_palette.rgb[static_cast<size_t>(src * 3 + 0)];
                rgb[static_cast<size_t>(dst * 3 + 1)] = main_palette.rgb[static_cast<size_t>(src * 3 + 1)];
                rgb[static_cast<size_t>(dst * 3 + 2)] = main_palette.rgb[static_cast<size_t>(src * 3 + 2)];
            }
        }
        mission_palettes.push_back(Palette{std::move(rgb)});
    }
    const int32_t priority[10] = {1376, 1377, 1383, 1378, 1384, 1367, 1365, 1366, 1379, 1380};
    for (int32_t id : priority) tip_string_ids.push_back(id);
    for (int32_t id = 1355; id <= 1404; ++id) {
        if (std::find(tip_string_ids.begin(), tip_string_ids.end(), id) == tip_string_ids.end()) {
            tip_string_ids.push_back(id);
        }
    }
    pause_panel = build_stone_panel(16, 13);
    load_preferences();
    build_main_menu();
    build_campaign(2, 0);
    build_hud_frame(2);
}

std::optional<std::filesystem::path> WarWindEngine::opening_cinematic_path() const {
    auto p = data_dir / "VIDS" / "CINE" / "WW2OPEN.SMK";
    std::error_code ec;
    return std::filesystem::exists(p, ec) ? std::optional<std::filesystem::path>(p) : std::nullopt;
}

const Palette& WarWindEngine::active_palette() const {
    if (credits_handler || tutorial_handler) return main_palette;
    if (options_handler) return main_palette;
    switch (screen) {
    case Screen::MainMenu: return menu_palette;
    case Screen::Campaign:
    case Screen::HallOfHeroes: return main_palette;
    case Screen::Mission:
        if (mission_outcome != MovementWorld::MissionOutcome::Ongoing && end_screen_palette) return *end_screen_palette;
        return mission_palettes[static_cast<size_t>(palette_cycle_step & 3)];
    }
    return main_palette;
}

void WarWindEngine::advance_water_palette_cycle() {
    if (screen != Screen::Mission) return;
    palette_cycle_step = (palette_cycle_step + 3) & 3;
}

uint32_t WarWindEngine::simulation_tick_ms() const {
    static constexpr uint32_t kTable[5] = {100, 80, 62, 46, 33};
    int32_t idx = std::max(0, std::min(4, audio.settings.game_speed - 1));
    return kTable[idx];
}

void WarWindEngine::load_preferences() {
    if (!prefs_path) return;
    std::ifstream f(*prefs_path);
    if (!f) return;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    auto find_int = [&](const std::string& key, int64_t def) -> int64_t {
        std::string needle = "\"" + key + "\"";
        size_t pos = content.find(needle);
        if (pos == std::string::npos) return def;
        pos = content.find(':', pos + needle.size());
        if (pos == std::string::npos) return def;
        ++pos;
        while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) ++pos;
        char* end = nullptr;
        long long val = std::strtoll(content.c_str() + pos, &end, 10);
        return (end != content.c_str() + pos) ? static_cast<int64_t>(val) : def;
    };

    int32_t tips = static_cast<int32_t>(find_int("tips", 1));
    show_tips_at_startup = (tips != 0);
    if (tips > 0 && !tip_string_ids.empty()) {
        current_tip_index = (tips - 1) % static_cast<int32_t>(tip_string_ids.size());
    }
    registry.clear();
    size_t reg_pos = content.find("\"registry\"");
    if (reg_pos != std::string::npos) {
        size_t ob = content.find('{', reg_pos);
        size_t cb = (ob != std::string::npos) ? content.find('}', ob) : std::string::npos;
        if (ob != std::string::npos && cb != std::string::npos) {
            std::string sub = content.substr(ob + 1, cb - ob - 1);
            size_t p = 0;
            while (p < sub.size()) {
                size_t q1 = sub.find('"', p);
                if (q1 == std::string::npos) break;
                size_t q2 = sub.find('"', q1 + 1);
                if (q2 == std::string::npos) break;
                std::string k = sub.substr(q1 + 1, q2 - q1 - 1);
                size_t col = sub.find(':', q2 + 1);
                if (col == std::string::npos) break;
                char* end = nullptr;
                long long v = std::strtoll(sub.c_str() + col + 1, &end, 10);
                if (end != sub.c_str() + col + 1) registry[k] = static_cast<int32_t>(v);
                p = static_cast<size_t>(end - sub.c_str());
            }
        }
    }
    // String values (REG_SZ), written by json_escape: \" and \\ only.
    registry_strings.clear();
    size_t str_pos = content.find("\"registryStrings\"");
    if (str_pos != std::string::npos) {
        size_t p = content.find('{', str_pos);
        auto read_string = [&](size_t& q) -> std::optional<std::string> {
            q = content.find('"', q);
            if (q == std::string::npos) return std::nullopt;
            std::string out;
            for (++q; q < content.size() && content[q] != '"'; ++q) {
                if (content[q] == '\\' && q + 1 < content.size()) ++q;
                out.push_back(content[q]);
            }
            if (q >= content.size()) return std::nullopt;
            ++q;
            return out;
        };
        while (p != std::string::npos) {
            size_t next_quote = content.find('"', p);
            size_t close = content.find('}', p);
            if (next_quote == std::string::npos || (close != std::string::npos && close < next_quote)) break;
            auto k = read_string(p);
            if (!k) break;
            p = content.find(':', p);
            if (p == std::string::npos) break;
            auto v = read_string(p);
            if (!v) break;
            registry_strings[*k] = *v;
        }
    }
    game_options.load([this](const std::string& key, int32_t current) {
        auto it = registry.find(key);
        return (it != registry.end()) ? it->second : current;
    });
    apply_game_options();
    campaign_victories[1] = static_cast<uint32_t>(find_int("marinesVictories", 0));
    campaign_victories[2] = static_cast<uint32_t>(find_int("overlordVictories", 0));
    campaign_victories[3] = static_cast<uint32_t>(find_int("descendantsVictories", 0));
    campaign_victories[4] = static_cast<uint32_t>(find_int("sunVictories", 0));
}

void WarWindEngine::save_preferences() {
    if (!prefs_path) return;
    std::error_code ec;
    if (prefs_path->has_parent_path()) std::filesystem::create_directories(prefs_path->parent_path(), ec);
    int32_t tips_val = show_tips_at_startup ? ((current_tip_index % static_cast<int32_t>(tip_string_ids.size())) + 1) : 0;
    std::ofstream f(*prefs_path, std::ios::binary | std::ios::trunc);
    if (!f) return;
    f << "{\n"
      << "  \"gameDataPath\": \"" << json_escape(app_dir.string()) << "\",\n"
      << "  \"tips\": " << tips_val << ",\n"
      << "  \"gameSpeed\": " << audio.settings.game_speed << ",\n"
      << "  \"opponentDifficulty\": " << opponent_difficulty << ",\n"
      << "  \"scrollSpeed\": " << audio.settings.scroll_speed << ",\n"
      << "  \"cinematicSubtitles\": " << (cinematic_subtitles ? "true" : "false") << ",\n"
      << "  \"showHealthBars\": " << (show_health_bars_option ? "true" : "false") << ",\n"
      << "  \"voicesEnabled\": " << (voices_enabled ? "true" : "false") << ",\n"
      << "  \"useFood\": " << (use_food_option ? "true" : "false") << ",\n"
      << "  \"friendlyFire\": " << (friendly_fire_option ? "true" : "false") << ",\n"
      << "  \"sfxEnabled\": " << (audio.settings.sfx_enabled ? "true" : "false") << ",\n"
      << "  \"sfxVolume\": " << audio.settings.sfx_volume << ",\n"
      << "  \"musicEnabled\": " << (audio.settings.music_enabled ? "true" : "false") << ",\n"
      << "  \"musicVolume\": " << audio.settings.music_volume << ",\n"
      << "  \"musicSelection\": " << music_selection << ",\n"
      << "  \"marinesVictories\": " << campaign_victories[1] << ",\n"
      << "  \"overlordVictories\": " << campaign_victories[2] << ",\n"
      << "  \"descendantsVictories\": " << campaign_victories[3] << ",\n"
      << "  \"sunVictories\": " << campaign_victories[4] << ",\n"
      << "  \"registry\": {";
    bool first = true;
    for (const auto& [k, v] : registry) {
        if (!first) f << ", ";
        first = false;
        f << "\"" << json_escape(k) << "\": " << v;
    }
    f << "},\n  \"registryStrings\": {";
    first = true;
    for (const auto& [k, v] : registry_strings) {
        if (!first) f << ", ";
        first = false;
        f << "\"" << json_escape(k) << "\": \"" << json_escape(v) << "\"";
    }
    f << "}\n}\n";
}

void WarWindEngine::record_campaign_victory(int32_t faction, int32_t mission) {
    if (faction < 1 || faction > 4 || mission < 0 || mission >= 12) return;
    campaign_victories[faction] |= (1u << static_cast<uint32_t>(mission));
    save_preferences();
}

int32_t WarWindEngine::completed_mission_count(int32_t faction) const {
    auto it = campaign_victories.find(faction);
    uint32_t mask = (it != campaign_victories.end() ? it->second : 0u) & 0xfffu;
    int32_t count = 0;
    while (mask != 0) { count += static_cast<int32_t>(mask & 1u); mask >>= 1; }
    return count;
}

int32_t WarWindEngine::next_uncompleted_mission(int32_t faction) const {
    auto it = campaign_victories.find(faction);
    uint32_t mask = (it != campaign_victories.end()) ? it->second : 0u;
    for (int32_t m = 0; m < 12; ++m) {
        if ((mask & (1u << static_cast<uint32_t>(m))) == 0) return m;
    }
    return 11;
}

std::vector<uint8_t> WarWindEngine::notice_bytes(uint32_t id) const {
    if ((id & 0xffff0000u) == 0x80000000u) {
        return screen_string(id);
    }
    std::vector<uint8_t> bytes;
    int32_t addr = static_cast<int32_t>(id);
    while (bytes.size() < 512) {
        uint8_t b = executable.byte(addr);
        if (b == 0) break;
        bytes.push_back(b);
        ++addr;
    }
    return bytes;
}

void WarWindEngine::draw_notices() {
    auto bank = D3GRBank::parse(font_normal);
    if (!bank) return;
    int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
    fb.set_clip(0, 0, 640, 480);
    for (const auto& notice : notice_draws) {
        for (const auto& g : original_text_glyphs(notice.second, font_normal, 30, notice.first)) {
            if (auto f = bank->frame(g[0])) fb.blit(*f, g[1] + f->x, g[2] + f->y, true);
        }
    }
    fb.set_clip(sl, st, sr, sb);
}

std::string WarWindEngine::res0_string(int32_t id) const {
    if (id < 0) return {};
    auto d = load_resource_entry(data_dir, "RES.000", id);
    if (!d) return {};
    std::string out;
    for (uint8_t b : *d) {
        if (b == 0) break;
        out.push_back(static_cast<char>(b));
    }
    if (g_game_text) g_game_text->entry(id, out);
    return out;
}

void WarWindEngine::post_status_notice(const std::string& text, int32_t frames) {
    status_bar_text = text;
    status_notice_timer = frames;
}

std::vector<std::string> WarWindEngine::wrap_text(const std::string& raw, int32_t max_width, const std::vector<uint8_t>& font) const {
    std::vector<std::string> wrapped;
    size_t pos = 0;
    while (pos <= raw.size()) {
        size_t next = raw.find('\x01', pos);
        if (next == std::string::npos) next = raw.size();
        std::string para = raw.substr(pos, next - pos);
        std::string line;
        size_t wp = 0;
        while (wp < para.size()) {
            while (wp < para.size() && para[wp] == ' ') ++wp;
            if (wp >= para.size()) break;
            size_t we = para.find(' ', wp);
            if (we == std::string::npos) we = para.size();
            std::string word = para.substr(wp, we - wp);
            std::string candidate = line.empty() ? word : (line + " " + word);
            if (!line.empty() && Canvas8::measure_text(candidate, font) > max_width) {
                wrapped.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            wp = we;
        }
        wrapped.push_back(line);
        if (next == raw.size()) break;
        pos = next + 1;
    }
    return wrapped;
}

Canvas8 WarWindEngine::build_stone_panel(int32_t cols, int32_t rows) const {
    Canvas8 panel(cols * 16, rows * 16);
    uint32_t seed = 0x8000u;
    auto variant = [&]() -> int32_t {
        seed = seed * 214013u + 2531011u;
        return static_cast<int32_t>((seed >> 16) & 3u);
    };
    auto bank = D3GRBank::parse(dialog_tile_bank);
    if (!bank) return panel;
    static constexpr int32_t kFill[4] = {9, 10, 17, 18};
    for (int32_t row = 0; row < rows; ++row) {
        for (int32_t col = 0; col < cols; ++col) {
            int32_t tile = 0;
            if (row == 0 || row == rows - 1) {
                int32_t base = (row == 0) ? 0 : 24;
                tile = base + (col < 2 ? col : (col >= cols - 2 ? col - (cols - 4) : (4 + variant())));
            } else if (col == 0 || col == cols - 1) {
                if (row == 1) tile = (col == 0) ? 8 : 11;
                else if (row == rows - 2) tile = (col == 0) ? 16 : 19;
                else tile = ((col == 0) ? 12 : 20) + variant();
            } else {
                tile = kFill[variant()];
            }
            if (auto f = bank->frame(tile)) {
                panel.blit(*f, col * 16 + f->x, row * 16 + f->y, true);
            }
        }
    }
    return panel;
}

void WarWindEngine::rebuild_tip_modal() {
    int32_t tip_id = tip_string_ids[static_cast<size_t>(current_tip_index) % tip_string_ids.size()];
    tip_lines = wrap_text(res0_string(tip_id), 300, font_normal);
    int32_t rows = std::max(8, static_cast<int32_t>(tip_lines.size()) + 6);
    tip_panel = build_stone_panel(22, rows);
}

void WarWindEngine::rebuild_goal_modal(int32_t level_number, const std::optional<std::string>& custom_title) {
    std::string raw = custom_title ? *custom_title : res0_string(0x4b0 + level_number);
    goal_lines = wrap_text(raw, 300, font_normal);
    int32_t rows = std::max(5, static_cast<int32_t>(goal_lines.size()) + 4);
    goal_panel = build_stone_panel(22, rows);
    goal_choice_y = 188 + 6 * static_cast<int32_t>(goal_lines.size()) + 45;
}

void WarWindEngine::build_main_menu() {
    auto art = load_resource_entry(data_dir, "RES.004", 6);
    if (!art) throw std::runtime_error("Cannot read RES.004[6]");
    auto bank = D3GRBank::parse(*art);
    auto frame = bank ? bank->frame(0) : std::nullopt;
    if (!frame) throw std::runtime_error("Invalid RES.004[6]");
    menu_surface.clear(0);
    menu_surface.blit(*frame, 0, 0, false);
    menu_regions.clear();
    for (int32_t i = 0; i < 11; ++i) {
        size_t row = 0xba9a0u + static_cast<size_t>(i * 24);
        int32_t label = read_le32(exe_data, row + 20);
        menu_regions.push_back(RectHit{
            read_le32(exe_data, row), read_le32(exe_data, row + 4),
            read_le32(exe_data, row + 8), read_le32(exe_data, row + 12),
            read_le32(exe_data, row + 16), res0_string(0x312 + label)
        });
    }
}

void WarWindEngine::build_campaign(int32_t faction, int32_t mission) {
    camp_faction = faction;
    camp_mission = std::max(0, std::min(11, mission));
    camp_level_number = read_le32(exe_data, 0xc477cu + static_cast<size_t>(4 * (13 * camp_faction + camp_mission)));
    camp_scroll = 0;
    auto bank = graphics_bank_entry(res001, 0x37c);
    if (!bank) throw std::runtime_error("Invalid RES.001[0x37c]");
    camp_surface.clear(0);
    static constexpr int32_t kFrames[13] = {0, 3, 7, 13, 15, 17, 19, 21, 2, 5, 9, 11, 25};
    for (int32_t idx : kFrames) {
        if (auto f = bank->frame(idx)) camp_surface.blit(*f, f->x, f->y, idx != 0);
    }
    struct LabelPos { int32_t id, x, y; };
    static constexpr LabelPos kLabels[20] = {
        {0x33c,117,20},{0x33d,453,20},{0x341,47,106},{0x342,41,125},
        {0x343,50,184},{0x344,41,203},{0x345,31,263},{0x346,49,282},
        {0x347,32,341},{0x348,35,360},{0x349,536,106},{0x34a,553,125},
        {0x34b,534,184},{0x34c,553,203},{0x34d,537,263},{0x34e,544,282},
        {0x34f,559,341},{0x350,553,360},{0x351,344,398},{0x352,344,420}
    };
    for (const auto& l : kLabels) camp_surface.draw_text(res0_string(l.id), font_normal, l.x, l.y);
    camp_briefing_lines = wrap_text(res0_string(0x4b0 + camp_level_number), 265, font_normal);
    camp_regions = {
        {123,262,166,294,1,"Load saved game"}, {123,183,166,215,2,"Load tutorial"},
        {474,105,517,137,14,"Game options"}, {474,183,517,215,10,"Sound options"},
        {123,105,166,137,4,"Initial briefing"}, {474,262,517,294,5,"Earned cinematics"},
        {474,340,517,372,21,"Credits"}, {247,6,312,46,15,"Quit game"},
        {328,6,393,46,0,"Start game"}, {123,340,166,372,18,"Main menu"},
        {300,379,340,412,31,"Scroll up"}, {300,415,340,447,32,"Scroll down"}
    };
}

std::optional<int32_t> WarWindEngine::campaign_hover_frame(int32_t action) {
    switch (action) {
    case 4: return 1; case 2: return 4; case 1: return 6; case 18: return 8;
    case 14: return 10; case 10: return 12; case 5: return 14; case 21: return 16;
    case 31: return 18; case 32: return 20; case 15: return 22; case 0: return 26;
    default: return std::nullopt;
    }
}

void WarWindEngine::build_hud_frame(int32_t faction) {
    hud_bank_index = 0x37e + std::max(1, std::min(4, faction));
    auto bank = graphics_bank_entry(res001, hud_bank_index);
    if (!bank) bank = graphics_bank_entry(res001, 0x380);
    if (!bank) throw std::runtime_error("Invalid RES.001[HUD]");
    hud_surface.clear(0);
    for (int32_t id : {0, 42, 1, 2}) {
        if (auto f = bank->frame(id)) hud_surface.blit(*f, f->x, f->y, true);
    }
}

void WarWindEngine::install_world_callbacks(MovementWorld& mw) {
    mw.on_sound_cue = [this](const SoundCue& cue) { audio.handle(cue); };
    mw.on_movement_notice = [this](uint32_t id, int32_t frames) { pending_notices.emplace_back(id, frames); };
    mw.on_music_cue = [this](const MusicCue& cue) {
        if (std::holds_alternative<MusicStopCue>(cue)) audio.stop_music();
        else if (const auto* p = std::get_if<MusicPlayCue>(&cue)) audio.play_music(p->res_index, p->loop);
    };
}

bool WarWindEngine::start_mission(int32_t level_number, bool skip_dialogs) {
    auto bytes = load_resource_entry(data_dir, "SCENARIO/LEVELS/LEVELS.DAT", level_number - 1);
    if (!bytes) return false;
    return load_level_bytes(*bytes, level_number, std::nullopt, skip_dialogs);
}

bool WarWindEngine::start_scenario(const std::filesystem::path& path, bool skip_dialogs) {
    auto bytes = read_file_bytes(path);
    if (!bytes) return false;
    return load_level_bytes(*bytes, 0, "Custom Scenario: " + path.stem().string(), skip_dialogs);
}

bool WarWindEngine::load_level_bytes(const std::vector<uint8_t>& bytes, int32_t level_number,
                                     const std::optional<std::string>& custom_title, bool skip_dialogs) {
    is_loading_mission = true;
    if (on_present) on_present();

    auto map = WarMap::parse(bytes);
    if (!map) {
        is_loading_mission = false;
        return false;
    }
    world_map = *map;
    level_bytes = bytes;
    current_level_number = level_number;
    is_tutorial_level = (level_number >= 51 && level_number <= 58);
    tutorial_index = -1;
    for (int32_t i = 0; i < 12; ++i) {
        if (executable.int32(0x4c6280 + 4 * i) == level_number) { tutorial_index = i; break; }
    }
    build_hud_frame(camp_faction);
    MovementWorld mw(*map, executable);
    mw.game_speed_setting = game_options.game_speed();
    mw.speed_tables_465530 = speed_tables_465530 ? *speed_tables_465530 : (game_options.game_speed() + 1);
    mw.difficulty = game_options.difficulty();
    mw.friendly_fire_4bbd80 = game_options.friendly_fire();
    mw.option_4bbd70 = game_options.subtitles();
    mw.alternate_resource_rules = (game_options.use_food() != 0);
    mw.visibility.build_high_ground(bytes);
    mw.custom_scenario_4c6174 = (level_number == 0);
    auto carry = std::move(pending_hall_carry);
    pending_hall_carry = std::nullopt;
    if (net_session && net_session->phase() == net::NetSession::Phase::LoadMap) {
        net::apply_options(mw, net_session->options());
        net_session->begin_match(mw, static_cast<uint32_t>(SDL_GetTicks()));
        build_hud_frame(mw.players.int32(mw.local_player, 0x2a));
    } else {
        mw.start_live_mission(camp_faction, (is_tutorial_level && tutorial_index >= 0) ? tutorial_index : camp_mission,
                              is_tutorial_level, false, std::nullopt, leader_type_4c5588, hero_roster, carry);
    }
    leader_type_4c5588 = mw.leader_type_4c5588;
    hero_roster = std::make_pair(mw.hero_roster_8b0a30, mw.hero_cargo_74d3e0);
    mw.start_recording_world_draws();
    install_world_callbacks(mw);
    mw.notices.clear();
    pending_notices.clear();
    notice_draws.clear();
    world = std::move(mw);
    hud_tick = HUDTickState{};
    hud_mode = 5;
    hud_end_screen = 0;
    top_hud_requests = world->top_hud_draws(keyboard.hud_visible, world->hud_frame_4);
    submenu_border_request.clear();
    renderer.reset_mission();
    audio.stop_all_ambient();
    frame_number = 0;
    dest_marker_cell = std::nullopt;
    dest_marker_frame = 0;
    palette_cycle_step = 0;
    mission_outcome = MovementWorld::MissionOutcome::Ongoing;
    end_flags = EndFlags{};
    end_screen_background = std::nullopt;
    end_screen_palette = std::nullopt;
    message_voice_played = false;
    pending_build_type = std::nullopt;
    armed_command = ArmedCommand::none();
    close_command_menu();
    show_build_submenu = false;
    show_spell_submenu = false;
    active_overlay = Overlay::none();
    roster_page = 0;
    drag_start = std::nullopt;
    modal_hover = std::nullopt;
    status_bar_text.clear();
    status_notice_timer = 0;
    explored_coarse.clear();
    visible_coarse.clear();

    cursor_tick = wrap_add(cursor_tick, 3);
    if (on_present) on_present();
    renderer.bake_terrain(bytes);
    update_sight();
    center_on_leader();
    refresh_submenu_icons();
    rebuild_tip_modal();
    rebuild_goal_modal(level_number, custom_title);
    mission_modal = skip_dialogs ? MissionModal::None : (show_tips_at_startup ? MissionModal::StartupTips : MissionModal::MissionGoal);
    screen = Screen::Mission;
    int32_t track = (music_selection > 0) ? (music_selection - 1) : MovementWorld::mission_music_track(std::max(1, level_number));
    world->background_music_track = track;
    audio.play_music(track);
    is_loading_mission = false;
    return true;
}

void WarWindEngine::center_on_leader() {
    if (!world) return;
    const auto& w = *world;
    int32_t leader = w.player_i32(w.local_player, 0x37e);
    if (leader != 0 && w.entities.category(leader) == 1) {
        camera_x = std::max(0, std::min(3072 - 480, w.entities.x(leader) * 24 - 240));
        camera_y = std::max(0, std::min(3072 - 431, w.entities.y(leader) * 24 - 215));
        return;
    }
    int32_t e = w.live_entity_head;
    while (e != 0) {
        if (w.entities.category(e) == 1 && w.entities.int32(e, 0x4a) == w.local_player) {
            camera_x = std::max(0, std::min(3072 - 480, w.entities.x(e) * 24 - 240));
            camera_y = std::max(0, std::min(3072 - 431, w.entities.y(e) * 24 - 215));
            return;
        }
        e = w.entities.int32(e, 0x96);
    }
}

void WarWindEngine::update_sight(bool reset_detection) {
    if (!world) return;
    visible_coarse = world->update_sight_40cb50(explored_coarse, reset_detection);
}

void WarWindEngine::close_command_menu() {
    command_menu_entity = 0;
    command_menu_items.clear();
    command_menu_hover = std::nullopt;
    if (status_notice_timer == 0) status_bar_text.clear();
}

void WarWindEngine::open_command_menu(int32_t entity) {
    if (!world || entity == 0 || !world->open_command_ring()) {
        close_command_menu();
        return;
    }
    show_command_ring(entity);
}

void WarWindEngine::show_command_ring(int32_t entity) {
    if (!world) return;
    const auto& w = *world;
    uint32_t mask = w.command_bar.ring_mask;
    int32_t anchor = static_cast<int32_t>(w.command_bar.spell_entity) & 0xffff;
    uint8_t diff = static_cast<uint8_t>((w.entities.int16(anchor, 0x4e) - w.camera_cell.x) & 0xff);
    int32_t dir = (diff < 12) ? 1 : -1;
    int32_t start_x = w.command_bar.ring_x + (dir > 0 ? 0 : -24);
    int32_t clamped_y = std::max(28, std::min(428, w.command_bar.ring_y));
    std::vector<CommandMenuItem> items;
    int32_t slot = 0;
    for (int32_t bit = 0; bit < 28; ++bit) {
        if ((mask & (1u << static_cast<uint32_t>(bit))) == 0) continue;
        int32_t ix = std::max(10, std::min(462, start_x + slot * dir * 24));
        items.push_back(CommandMenuItem{bit, ix, clamped_y, 24, 24});
        ++slot;
    }
    command_menu_entity = entity;
    command_menu_items = std::move(items);
    command_menu_hover = std::nullopt;
}

void WarWindEngine::refresh_submenu_icons() {
    projects_hud_requests.clear();
    if (world && world->command_bar.previous_panel != 3) {
        if (auto draws = world->inspection_hud_draws(show_unit_skills_page, rendered_stance_pulse,
                                                     [this](int32_t id) { return res0_string(id); })) {
            unit_hud_requests = std::move(*draws);
            return;
        }
        if (world->command_bar.previous_panel == 9) {
            projects_hud_requests = world->projects_hud_draws();
            return;
        }
    }
    unit_hud_requests.clear();
    submenu_icons.clear();
    building_action_draws.clear();
    if (!world || world->selection.head == 0 || (!show_spell_submenu && world->selected_entities().size() != 1)) {
        show_build_submenu = false;
        show_spell_submenu = false;
        return;
    }
    int32_t head = world->selection.head;
    int32_t cat = world->entities.category(head);
    if (show_build_submenu) {
        auto entries = world->refresh_construction_submenu_records(head);
        for (size_t slot = 0; slot < entries.size(); ++slot) {
            const auto& entry = entries[slot];
            SubmenuIcon icon;
            icon.x = 505 + 30 * static_cast<int32_t>(slot % 4);
            icon.y = 96 + 32 * static_cast<int32_t>(slot / 4);
            icon.w = 28; icon.h = 28;
            icon.icon_bank = (entry.kind == 3) ? 0x2b2 : 0x2b1;
            icon.icon_frame = entry.index;
            icon.affordable = (entry.restrictions == 0);
            icon.construction_entry = entry;
            // 0x456e41..0x456ebc: construction hover text in RES.000.
            int32_t faction = world->entity_faction(head);
            if (entry.kind == 2) {
                int32_t text = entry.index == 0 ? ((faction == 1 || faction == 2) ? 2 : 3)
                                               : entry.index + 3;
                icon.label = res0_string(text);
            } else if (entry.kind == 3 && faction >= 1 && faction <= 4) {
                icon.label = res0_string(entry.index + 0x82);
            } else if (entry.kind == 5) {
                icon.label = res0_string(entry.index + 0xc);
            }
            submenu_icons.push_back(std::move(icon));
        }
        return;
    }
    if (show_spell_submenu) {
        auto abilities = world->refresh_ability_submenu_records();
        for (size_t slot = 0; slot < abilities.size(); ++slot) {
            SubmenuIcon icon;
            icon.x = 503 + 30 * static_cast<int32_t>(slot % 4);
            icon.y = 94 + 32 * static_cast<int32_t>(slot / 4);
            icon.w = 28; icon.h = 28;
            icon.icon_bank = 0x2b4;
            icon.icon_frame = abilities[slot];
            icon.affordable = true;
            icon.ability_index = abilities[slot];
            submenu_icons.push_back(std::move(icon));
        }
        return;
    }
    if (cat == 1 || cat == 2) {
        unit_hud_requests = world->unit_hud_draws(head, show_unit_skills_page, rendered_stance_pulse, 0);
        return;
    }
    if (cat != 3) return;
    for (auto& rec : world->command_bar.panel_records) rec.kind = 0;
    building_action_draws = world->refresh_building_action_records(head);
}

std::string WarWindEngine::entity_display_name(int32_t id, const MovementWorld& w) const {
    auto bytes = w.entities.raw_bytes();
    size_t start = static_cast<size_t>(id) * EntityTable::kStride + 0x152u;
    if (start < bytes.size()) {
        size_t end = std::min(bytes.size(), static_cast<size_t>(id + 1) * EntityTable::kStride);
        size_t len = 0;
        while (start + len < end && bytes[start + len] != 0 && len < 48) ++len;
        if (len > 0) return std::string(reinterpret_cast<const char*>(bytes.data() + start), len);
    }
    int32_t cat = w.entities.category(id);
    int32_t type = w.entities.type(id);
    if (cat == 3) {
        std::string s = res0_string(0x270 + type);
        return s.empty() ? ("Building " + std::to_string(type)) : s;
    }
    std::string s = res0_string(247 + type);
    return s.empty() ? ("Unit " + std::to_string(type)) : s;
}

int32_t WarWindEngine::entity_max_hp(int32_t id, const MovementWorld& w) const {
    int32_t cat = w.entities.category(id);
    int32_t type = w.entities.type(id);
    if (cat == 3) return std::max(1, w.tables.executable.int32(w.building_descriptor(type) + 0x20));
    int32_t bonus = (w.entities.int32(id, 0x14e) & 1) * 10;
    return std::max(1, w.tables.executable.int32(0x4bc4d4 + 184 * type) + bonus);
}

void WarWindEngine::draw_hud_hp_bar(int32_t x, int32_t y, int32_t max_w, int32_t h, int32_t hp, int32_t max_hp, uint8_t color) {
    if (hp <= 0 || max_hp <= 0) return;
    int32_t width = (hp > max_hp) ? std::min(max_w, max_hp) : std::max(1, std::min(max_w, (max_w * hp + max_hp / 2) / max_hp));
    fb.fill_rect(x, y, width, h, color);
}

void WarWindEngine::draw_right_panel(const MovementWorld& w) {
    auto hud_bank = graphics_bank_entry(res001, hud_bank_index);
    if (!hud_bank) hud_bank = graphics_bank_entry(res001, 0x380);

    if (w.command_bar.previous_panel != 3 && w.command_bar.inspected_entity != 0) {
        roster_buttons.clear();
        draw_top_hud(unit_hud_requests);
        return;
    }
    if (w.command_bar.previous_panel == 7 && hud_bank) {
        if (auto bg = hud_bank->frame(40)) {
            int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
            fb.set_clip(488, 90, 640, 325);
            fb.blit(*bg, bg->x, bg->y, true);
            fb.set_clip(sl, st, sr, sb);
        }
    }
    if (w.command_bar.previous_panel == 9) {
        roster_buttons.clear();
        draw_top_hud(projects_hud_requests);
        return;
    }
    roster_buttons.clear();
    std::vector<int32_t> selected;
    for (int32_t id : w.selected_entities()) {
        if (w.entities.int32(id, 0xca) > 0 && (w.entities.flags(id) & 0x20) == 0) selected.push_back(id);
    }

    if (!selected.empty() && (show_build_submenu || show_spell_submenu)) {
        draw_submenu_icon_grid(hud_bank);
        return;
    }
    if (selected.size() == 1) {
        int32_t id = selected[0];
        roster_page = 0;
        int32_t cat = w.entities.category(id);
        int32_t type = w.entities.type(id);
        int32_t owner = w.entities.int32(id, 0x4a);
        if (cat == 1 || cat == 2) {
            draw_top_hud(unit_hud_requests);
            if (owner == w.local_player && !show_unit_skills_page) draw_stance_border(id, w);
            return;
        }
        bool is_foreign = (owner != w.local_player && owner >= 1 && owner <= 4);
        if (hud_bank) {
            if (auto f16 = hud_bank->frame(16)) fb.blit(*f16, f16->x, f16->y, true);
        }
        if (is_foreign) {
            int32_t ef = w.entity_faction(id);
            std::string fname = (ef > 0) ? res0_string(0x1cb + ef) : entity_display_name(id, w);
            fb.draw_text_centered(fname, font_normal, 506, 101, 115);
            int32_t p_bank = (ef > 0) ? (0x388 + ef) : ((cat == 3 ? 0x2b9 : 0x2e6) + type);
            if (auto p = renderer.cached_frame(static_cast<int32_t>(0x80010000u | static_cast<uint32_t>(p_bank)), 0)) {
                fb.blit(*p, 539, 120, false);
            }
            draw_hud_hp_bar(540, 176, 48, 4, std::max(0, w.entities.int32(id, 0xca)), entity_max_hp(id, w), 0x4d);
            return;
        }
        fb.draw_text_centered(entity_display_name(id, w), font_normal, 506, 101, 115);
        int32_t portrait_entry = (cat == 3 ? 0x2b9 : 0x2e6) + type;
        if (auto p = renderer.cached_frame(static_cast<int32_t>(0x80010000u | static_cast<uint32_t>(portrait_entry)), 0)) {
            fb.blit(*p, (cat == 2) ? 538 : 539, 120, false);
        }
        int32_t hp = std::max(0, w.entities.int32(id, 0xca));
        int32_t max_hp = entity_max_hp(id, w);
        if (cat == 3) draw_building_health_bar(id, w);
        else draw_hud_hp_bar(540, 176, 48, 4, hp, max_hp, 0x4d);

        if (cat == 3) {
            if (type == 0xa || type == 0x15 || type == 0x1f) {
                if (hud_bank) {
                    if (auto f36 = hud_bank->frame(36)) {
                        for (int32_t dy : {0x64, 0x7c, 0x9e, 0xb6}) fb.blit(*f36, f36->x, f36->y + dy, true);
                    }
                }
                int32_t users = w.player_i32(w.local_player, 0x31e);
                int32_t cap = w.player_i32(w.local_player, 0x31a);
                fb.draw_text_centered(res0_string(0x7dd), font_normal, 509, 201, 115);
                fb.draw_text_centered(users == 1 ? res0_string(0x7de) : (std::to_string(users) + " units"), font_normal, 509, 225, 115);
                fb.draw_text_centered(res0_string(0x7e0), font_normal, 509, 259, 115);
                fb.draw_text_centered(cap == 1 ? res0_string(0x7e1) : (std::to_string(cap) + " units"), font_normal, 509, 283, 115);
            } else {
                draw_building_action_panel(building_action_draws);
            }
        }
    } else if (selected.size() > 1) {
        int32_t max_page = std::max(0, (static_cast<int32_t>(selected.size()) - 1) / 6);
        if (roster_page > max_page) roster_page = max_page;
        int32_t start_idx = roster_page * 6;
        for (int32_t idx = 0; idx < 6 && start_idx + idx < static_cast<int32_t>(selected.size()); ++idx) {
            int32_t id = selected[static_cast<size_t>(start_idx + idx)];
            int32_t y_off = idx * 36;
            if (hud_bank) {
                if (auto f37 = hud_bank->frame(37)) fb.blit(*f37, f37->x, f37->y + y_off, true);
                if (auto f36 = hud_bank->frame(36)) fb.blit(*f36, f36->x, f36->y + y_off, true);
            }
            fb.draw_text_centered(entity_display_name(id, w), font_normal, 509, 100 + y_off, 115);
            draw_hud_hp_bar(539, 122 + y_off, 48, 4, std::max(0, w.entities.int32(id, 0xca)), entity_max_hp(id, w), 0x4d);
            roster_buttons.push_back(RosterButton{506, 96 + y_off, 116, 34, id});
        }
        if (selected.size() > 6 && hud_bank) {
            if (auto f33 = hud_bank->frame(33)) fb.blit(*f33, f33->x, f33->y, true);
        }
    }
}

void WarWindEngine::draw_building_action_panel(const std::vector<BuildingActionDraw>& draws) {
    for (const auto& call : draws) {
        if (auto f = renderer.cached_frame(call.resource, call.frame)) {
            fb.blit(*f, call.x + static_cast<int32_t>(static_cast<uint16_t>(f->x)),
                    call.y + static_cast<int32_t>(static_cast<uint16_t>(f->y)), !call.opaque);
        }
    }
}

void WarWindEngine::draw_submenu_icon_grid(const std::optional<D3GRBank>& hud_bank) {
    auto slot_frame = hud_bank ? hud_bank->frame(61) : std::nullopt;
    auto disabled_mask = renderer.cached_frame(static_cast<int32_t>(0x800102b5u), 0x70);
    for (const auto& item : submenu_icons) {
        bool construction = item.construction_entry.has_value() || item.ability_index.has_value();
        if (slot_frame) {
            fb.blit(*slot_frame,
                    item.x + (construction ? static_cast<int32_t>(static_cast<uint16_t>(slot_frame->x)) : 0),
                    item.y + (construction ? static_cast<int32_t>(static_cast<uint16_t>(slot_frame->y)) : 0), true);
        }
        int32_t icon_ox = item.construction_entry ? item.construction_entry->icon_offset_x : 2;
        if (auto icon = renderer.cached_frame(static_cast<int32_t>(0x80010000u | static_cast<uint32_t>(item.icon_bank)), item.icon_frame)) {
            fb.blit(*icon,
                    item.x + icon_ox + (construction ? static_cast<int32_t>(static_cast<uint16_t>(icon->x)) : 0),
                    item.y + 2 + (construction ? static_cast<int32_t>(static_cast<uint16_t>(icon->y)) : 0), !construction);
        }
        bool dimmed = item.construction_entry ? item.construction_entry->dimmed : !item.affordable;
        if (dimmed && disabled_mask) {
            fb.blit(*disabled_mask,
                    item.x + icon_ox + (construction ? static_cast<int32_t>(static_cast<uint16_t>(disabled_mask->x)) : 0),
                    item.y + 2 + (construction ? static_cast<int32_t>(static_cast<uint16_t>(disabled_mask->y)) : 0), true);
        }
        if (item.action && item.action->kind == ProductionActionKind::BuildBuilding &&
            pending_build_type && *pending_build_type == item.action->param) {
            fb.stroke_rect(item.x, item.y, item.x + 27, item.y + 27, 0x0f);
        }
    }
}

void WarWindEngine::draw_command_menu() {
    if (command_menu_entity == 0 || command_menu_items.empty()) return;
    for (size_t idx = 0; idx < command_menu_items.size(); ++idx) {
        const auto& item = command_menu_items[idx];
        bool hovered = (command_menu_hover && *command_menu_hover == static_cast<int32_t>(idx));
        if (auto f = renderer.cached_frame(static_cast<int32_t>(0x800102b8u), item.bit + (hovered ? 28 : 0))) {
            fb.blit(*f, item.x, item.y, true);
        }
    }
}

void WarWindEngine::draw_custom_goal_modal() {
    int32_t top = 188 - 6 * static_cast<int32_t>(goal_lines.size());
    fb.blit_surface(goal_panel, 0, 0, 125, top - 12, goal_panel.width, goal_panel.height, true);
    for (size_t i = 0; i < goal_lines.size(); ++i) {
        if (!goal_lines[i].empty()) fb.draw_text(goal_lines[i], font_normal, 150, top + 12 + static_cast<int32_t>(i) * 12, 300);
    }
    std::string prompt = res0_string(2019), yes_l = res0_string(1028), no_l = res0_string(1029);
    fb.draw_text(prompt.empty() ? "Start Game?" : prompt, font_normal, 262, goal_choice_y - 15);
    fb.draw_text(yes_l.empty() ? "Yes" : yes_l, (modal_hover && *modal_hover == 1) ? font_limit : font_normal, 273, goal_choice_y);
    fb.draw_text(no_l.empty() ? "No" : no_l, (modal_hover && *modal_hover == 2) ? font_limit : font_normal, 313, goal_choice_y);
}

void WarWindEngine::draw_modal_dialog() {
    switch (mission_modal) {
    case MissionModal::None: return;
    case MissionModal::StartupTips: {
        int32_t top = std::max(56, 230 - tip_panel.height / 2);
        fb.blit_surface(tip_panel, 0, 0, 125, top, tip_panel.width, tip_panel.height, true);
        for (size_t i = 0; i < tip_lines.size(); ++i) {
            fb.draw_text(tip_lines[i], font_normal, 150, top + 24 + static_cast<int32_t>(i) * 12, 300);
        }
        int32_t cb_y = top + tip_panel.height - 54;
        fb.fill_rect(150, cb_y, 12, 12, 0);
        fb.stroke_rect(150, cb_y, 161, cb_y + 11, 0x0f);
        if (show_tips_at_startup) fb.fill_rect(153, cb_y + 3, 6, 6, 0x4d);
        std::string chk = res0_string(1053);
        fb.draw_text(chk.empty() ? "Show tips at startup" : chk,
                     (modal_hover && *modal_hover == 0) ? font_limit : font_normal, 168, cb_y + 1, 280);
        int32_t btn_y = top + tip_panel.height - 30;
        std::string next_t = res0_string(1052), start_t = res0_string(1057);
        fb.draw_text_centered(next_t.empty() ? "Next tip" : next_t,
                              (modal_hover && *modal_hover == 1) ? font_limit : font_normal, 148, btn_y, 135);
        fb.draw_text_centered(start_t.empty() ? "Start scenario" : start_t,
                              (modal_hover && *modal_hover == 2) ? font_limit : font_normal, 300, btn_y, 155);
        break;
    }
    case MissionModal::MissionGoal:
        draw_objective_modal();
        break;
    case MissionModal::ScenarioMessage:
        draw_scenario_message_modal();
        break;
    case MissionModal::PauseMenu: {
        int32_t px = 192, py = 120;
        fb.blit_surface(pause_panel, 0, 0, px, py, pause_panel.width, pause_panel.height, true);
        static const char* kItems[7] = {
            "Return to Game", "Save Game", "Load Game", "Game Options",
            "Sound Options", "Online Help (F1)", "Abandon Mission"
        };
        for (int32_t i = 0; i < 7; ++i) {
            fb.draw_text_centered(kItems[i], (modal_hover && *modal_hover == i) ? font_limit : font_normal,
                                  px + 16, py + 22 + i * 24, pause_panel.width - 32);
        }
        break;
    }
    }
}

void WarWindEngine::draw_cursor() {
    if (!mouse_inside_window) return;
    if (is_loading_mission) {
        auto bank = graphics_bank_entry(res001, 0x25f);
        int32_t count = std::max(1, bank ? bank->frame_count() : 4);
        if (auto f = renderer.cached_frame(static_cast<int32_t>(0x8001025fu), (cursor_tick / 3) % count)) {
            fb.blit(*f, mouse_pos.first - 11 + f->x, mouse_pos.second - 11 + f->y, true);
        }
        return;
    }
    if (screen == Screen::MainMenu) {
        if (auto f = renderer.cached_frame(static_cast<int32_t>(0x8001025du), 0)) {
            fb.blit(*f, mouse_pos.first + f->x, mouse_pos.second + f->y, true);
        }
        return;
    }
    uint32_t res_id = 0x80010264u;
    bool animate = false;
    int32_t hot_x = 0, hot_y = 0;
    if (screen == Screen::Mission && mission_modal == MissionModal::None && active_overlay == Overlay::none() &&
        mission_outcome == MovementWorld::MissionOutcome::Ongoing && command_menu_entity == 0 && world) {
        constexpr int32_t edge = 4;
        bool sc_left = mouse_pos.first <= edge, sc_right = mouse_pos.first >= 639 - edge;
        bool sc_top = mouse_pos.second <= edge, sc_bottom = mouse_pos.second >= 479 - edge;
        if (sc_left || sc_right || sc_top || sc_bottom) {
            animate = true; hot_x = 10; hot_y = 10;
            if (sc_top && sc_left) res_id = 0x8001027bu;
            else if (sc_top && sc_right) res_id = 0x80010275u;
            else if (sc_bottom && sc_left) res_id = 0x80010279u;
            else if (sc_bottom && sc_right) res_id = 0x80010277u;
            else if (sc_top) res_id = 0x80010274u;
            else if (sc_bottom) res_id = 0x80010278u;
            else if (sc_left) res_id = 0x8001027au;
            else res_id = 0x80010276u;
        } else {
            world->camera_cell = Cell{camera_x / 24, camera_y / 24};
            int32_t hover = entity_at_screen(mouse_pos.first, mouse_pos.second);
            if (auto resolved = world->resolve_mission_cursor_46e8e0(mouse_pos.first, mouse_pos.second,
                                                                     keyboard.hud_visible, hover, MissionCursorState{})) {
                res_id = resolved->res_id;
                animate = resolved->animated;
            }
        }
    }
    int32_t bank_id = static_cast<int32_t>(res_id & 0xffffu);
    auto bank = graphics_bank_entry(res001, bank_id);
    int32_t pose = animate ? ((cursor_tick / 3) % std::max(1, bank ? bank->frame_count() : 1)) : 0;
    if (auto f = renderer.cached_frame(static_cast<int32_t>(res_id), pose)) {
        fb.blit(*f, mouse_pos.first - hot_x + f->x, mouse_pos.second - hot_y + f->y, true);
    }
}

void WarWindEngine::advance_hud_tick() {
    if (!world) return;
    auto& w = *world;
    int32_t mode = (mission_modal == MissionModal::PauseMenu) ? 6 : hud_mode;
    if (mission_modal == MissionModal::MissionGoal || mission_modal == MissionModal::ScenarioMessage ||
        mode == 6 || mode == 7 || mode == 10) {
        w.movement_rng = CRand(w.hud_random_clock + w.hud_random_seed_base);
    }
    if (mission_modal == MissionModal::ScenarioMessage) {
        w.movement_rng = CRand(millisecond_clock());
    }
    for (const auto& n : pending_notices) w.notices.push(notice_bytes(n.first), n.second);
    pending_notices.clear();
    int32_t random700 = w.rand() % 700;
    int32_t random7 = w.rand() % 7;
    hud_tick.kill_countdown = static_cast<uint8_t>(w.hud_kill_countdown & 0xffu);
    hud_tick.attack_countdown = static_cast<uint8_t>(w.hud_attack_countdown & 0xffu);
    uint32_t refresh = static_cast<uint32_t>(w.selection.refresh_flags);
    if (mission_modal == MissionModal::StartupTips || mission_modal == MissionModal::MissionGoal ||
        mission_modal == MissionModal::ScenarioMessage || mode == 6 || mode == 7 || mode == 10) {
        refresh |= 0xffu;
    }
    bool top = hud_tick.advance(random700, random7, mode, hud_end_screen, refresh);
    w.selection.refresh_flags = static_cast<int32_t>(refresh);
    w.hud_kill_countdown = (w.hud_kill_countdown & ~255u) | static_cast<uint32_t>(hud_tick.kill_countdown);
    w.hud_attack_countdown = (w.hud_attack_countdown & ~255u) | static_cast<uint32_t>(hud_tick.attack_countdown);
    bool shown = keyboard.hud_visible;
    if (shown && (w.command_bar.previous_panel == 2 || w.command_bar.previous_panel == 3)) {
        submenu_border_request.assign(w.command_bar.panel_counters.begin(), w.command_bar.panel_counters.end());
        submenu_border_request.push_back(2);
        submenu_border_request.push_back(static_cast<int32_t>(HUDTickState::border_color(rendered_stance_pulse)));
    } else {
        submenu_border_request.clear();
    }
    if (top) top_hud_requests = w.top_hud_draws(shown, w.hud_frame_4);
    bool selection = (hud_tick.selection_refresh != 0);
    if (selection) hud_tick.selection_refresh = static_cast<uint8_t>(hud_tick.selection_refresh - 1);
    if (hud_tick.secondary_refresh != 0) {
        hud_tick.secondary_refresh = static_cast<uint8_t>(hud_tick.secondary_refresh - 1);
        if (shown) w.selection.refresh_flags &= ~2;
    }
    notice_draws = w.notices.tick();
    if (mission_modal == MissionModal::MissionGoal && current_level_number != 0) {
        w.movement_rng = CRand(millisecond_clock());
    }
    if (selection && shown) {
        refresh_submenu_icons();
        world->selection.refresh_flags &= ~4;
        submenu_border_request.clear();
    }
}

void WarWindEngine::draw_top_hud(const std::vector<TopHUDDraw>& requests) {
    int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
    for (const auto& req : requests) {
        const auto& v = req.values;
        fb.set_clip(req.clip[0], req.clip[1], req.clip[2], req.clip[3]);
        switch (req.kind) {
        case 0:
            if (auto f = renderer.cached_frame(v[0], v[1])) fb.blit(*f, v[2] + f->x, v[3] + f->y, true);
            break;
        case 1:
            fb.fill_rect(v[0], v[1], v[2], v[3], static_cast<uint8_t>(v[4] & 0xff));
            break;
        case 5:
            draw_building_action_panel({BuildingActionDraw{v[4] != 0, v[0], v[1], v[2], v[3]}});
            break;
        case 4: {
            auto saved = submenu_border_request;
            submenu_border_request = v;
            draw_submenu_border();
            submenu_border_request = std::move(saved);
            break;
        }
        case 2:
        case 3: {
            const auto& font = (!v.empty() && static_cast<uint32_t>(v.back()) == 0x8001036du) ? font_limit : font_normal;
            std::string text = (req.kind == 2) ? req.text : res0_string(v[3] & 0xffff);
            draw_original_hud_text(text, font, v[0], v[1], v[2]);
            break;
        }
        default:
            break;
        }
    }
    fb.set_clip(sl, st, sr, sb);
}

void WarWindEngine::draw_submenu_border() {
    if (submenu_border_request.size() != 6) return;
    const auto& r = submenu_border_request;
    int32_t l = std::min(r[0], r[2]), t = std::min(r[1], r[3]);
    int32_t right = std::max(r[0], r[2]), bottom = std::max(r[1], r[3]);
    if (l == right || t == bottom) return;
    uint8_t color = static_cast<uint8_t>(r[5] & 0xff);
    if (t >= fb.clip_top && t < fb.clip_bottom) fb.fill_rect(l, t, right - l, 2, color);
    if (right >= fb.clip_left && right < fb.clip_right) fb.fill_rect(right, t, 2, bottom - t, color);
    if (bottom >= fb.clip_top && bottom < fb.clip_bottom) fb.fill_rect(l, bottom, right - l + 2, 2, color);
    if (l >= fb.clip_left && l < fb.clip_right) fb.fill_rect(l, t, 2, bottom - t, color);
}

void WarWindEngine::draw_original_hud_text(const std::string& text, const std::vector<uint8_t>& font,
                                           int32_t x, int32_t y, int32_t width) {
    auto bank = D3GRBank::parse(font);
    if (!bank) return;
    for (const auto& g : original_hud_text_glyphs(text, font, x, y, width)) {
        if (auto f = bank->frame(g[0])) fb.blit(*f, g[1] + f->x, g[2] + f->y, true);
    }
}

void WarWindEngine::step_simulation() {
    if (options_handler) return;
    if (status_notice_timer > 0) {
        --status_notice_timer;
        if (status_notice_timer == 0 && command_menu_entity == 0 && armed_command == ArmedCommand::none()) {
            status_bar_text.clear();
        }
    }
    if (screen != Screen::Mission || !world || mission_outcome != MovementWorld::MissionOutcome::Ongoing ||
        mission_modal != MissionModal::None || active_overlay != Overlay::none()) {
        rendered_stance_pulse = stance_pulse;
        if (screen == Screen::Mission && world && mission_outcome == MovementWorld::MissionOutcome::Ongoing) advance_hud_tick();
        return;
    }
    simulate_mission_frame();
}

void WarWindEngine::simulate_mission_frame() {
    rendered_stance_pulse = stance_pulse;
    stance_pulse = static_cast<uint8_t>((static_cast<uint8_t>(stance_pulse + 1)) % 14);
    if (mouse_inside_window && keyboard.right_held == 0) {
        sync_keyboard_settings();
        world->camera_cell = Cell{camera_x / 24, camera_y / 24};
        auto u = world->edge_scroll(mouse_pos.first, mouse_pos.second, keyboard.scroll_speed,
                                    keyboard.hud_visible, keyboard.redraw_argument);
        if (u.first || u.second) {
            camera_x = world->camera_cell.x * 24;
            camera_y = world->camera_cell.y * 24;
        }
    }
    ++frame_number;
    if (dest_marker_frame > 0) {
        ++dest_marker_frame;
        if (dest_marker_frame > 8) {
            dest_marker_frame = 0;
            dest_marker_cell = std::nullopt;
        }
    }
    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
    world->shift_key_state = key_modifiers(SDL_GetModState()).shift;
    update_sight(frame_number % 16 == 0);
    world->world_draw_options = WorldDrawOptions{
        .health_bars = show_health_bars_option ? 1 : 0,
        .roofs_hidden = 0,
        .pulse = static_cast<uint8_t>((frame_number + 13) % 14)
    };
    if (world->live_game_frame(frame_number)) {
        latch_mission_end();
        return;
    }
    world->advance_target_marker();
    if (!world->pending_building_ghosts.empty()) {
        auto ghosts = std::move(world->pending_building_ghosts);
        world->pending_building_ghosts.clear();
        for (const auto& g : ghosts) renderer.record_building_ghost(g);
    }
    renderer.advance_flicker_random(*world);
    int32_t p = world->selection.portrait;
    if (p > 0 && p <= 0x800 && world->entities.int32(p, 0x4a) != world->local_player) {
        int32_t cx = world->entities.x(p) >> 1, cy = world->entities.y(p) >> 1;
        if (visible_coarse.count(cy * 64 + cx) == 0) world->deselect(p);
    }
    advance_hud_tick();
    if (world) {
        int32_t head = world->selection.head;
        if (world->command_bar.previous_panel != 3 && world->command_bar.inspected_entity != 0) {
            if (auto draws = world->inspection_hud_draws(show_unit_skills_page, rendered_stance_pulse,
                                                         [this](int32_t id) { return res0_string(id); })) {
                unit_hud_requests = std::move(*draws);
            }
        } else if (head != 0 && !show_build_submenu && !show_spell_submenu &&
                   world->command_bar.previous_panel != 9) {
            int32_t cat = world->entities.category(head);
            if (cat == 1 || cat == 2) {
                unit_hud_requests = world->unit_hud_draws(head, show_unit_skills_page, rendered_stance_pulse, 0);
            }
        }
    }
    sync_core_dialog();
}

void WarWindEngine::collect_hall_of_heroes() {
    hall_of_heroes.clear();
    if (!world) return;
    int32_t e = world->live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        ++steps;
        if (world->entities.category(e) == 1 && world->entities.int32(e, 0x4a) == 1 && world->entities.int32(e, 0xca) > 0) {
            hall_of_heroes.push_back(HeroSummary{
                entity_display_name(e, *world),
                world->entities.int32(e, 0x112),
                world->entities.int32(e, 0xca)
            });
        }
        e = world->entities.int32(e, 0x96);
    }
    std::sort(hall_of_heroes.begin(), hall_of_heroes.end(), [](const HeroSummary& a, const HeroSummary& b) {
        return a.kills > b.kills;
    });
}

void WarWindEngine::update_placement_preview_from_input() {
    if (screen != Screen::Mission || mission_modal != MissionModal::None || active_overlay != Overlay::none() || !world) return;
    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
    if (world->command_bar.targeting_placement == 0) {
        if (world->command_bar.targeting_line != 0) {
            world->update_wall_line_preview(mouse_pos.first, mouse_pos.second,
                                            line_preview_anchor.x, line_preview_anchor.y,
                                            Cell{line_preview_anchor.camera_x, line_preview_anchor.camera_y});
        }
        return;
    }
    for (int32_t i = 0; i < 128; ++i) world->visibility.words[static_cast<size_t>(i)] = UINT32_MAX;
    for (int32_t cell : visible_coarse) {
        int32_t x = cell % 64, y = cell / 64;
        world->visibility.words[static_cast<size_t>(2 * y + x / 32)] &= ~VisibilityMemory::bit(x);
    }
    world->update_placement_preview(mouse_pos.first, mouse_pos.second);
}

void WarWindEngine::render_frame() {
    update_placement_preview_from_input();
    fb.reset_clip();
    if (credits_handler || tutorial_handler) {
        fb.blit_surface(extra_canvas, 0, 0, 0, 0, 640, 480);
        if (tutorial_handler) draw_cursor();
        return;
    }
    if (options_handler) {
        fb.blit_surface(options_canvas, 0, 0, 0, 0, 640, 480);
        draw_overlay_panel();
        draw_cursor();
        return;
    }
    switch (screen) {
    case Screen::MainMenu:
        fb.blit_surface(menu_surface, 0, 0, 0, 0, 640, 480);
        if (hover_region && *hover_region >= 0 && *hover_region < static_cast<int32_t>(menu_regions.size())) {
            fb.draw_text_centered(menu_regions[static_cast<size_t>(*hover_region)].hint, font_normal, 0, 438, 630);
        }
        draw_overlay_panel();
        break;
    case Screen::Campaign:
        fb.blit_surface(camp_surface, 0, 0, 0, 0, 640, 480);
        if (active_overlay == Overlay::none() && camp_hover_region &&
            *camp_hover_region >= 0 && *camp_hover_region < static_cast<int32_t>(camp_regions.size())) {
            if (auto fid = campaign_hover_frame(camp_regions[static_cast<size_t>(*camp_hover_region)].action)) {
                if (auto bank = graphics_bank_entry(res001, 0x37c)) {
                    if (auto f = bank->frame(*fid)) fb.blit(*f, f->x, f->y, true);
                }
            }
        }
        for (int32_t row = 0; row < 21 && camp_scroll + row < static_cast<int32_t>(camp_briefing_lines.size()); ++row) {
            fb.draw_text(camp_briefing_lines[static_cast<size_t>(camp_scroll + row)], font_normal, 187, 115 + row * 12, 265);
        }
        draw_overlay_panel();
        break;
    case Screen::HallOfHeroes:
        fb.blit_surface(hall_canvas, 0, 0, 0, 0, 640, 480);
        draw_overlay_panel();
        break;
    case Screen::Mission:
        if (mission_outcome != MovementWorld::MissionOutcome::Ongoing) draw_end_screen();
        else draw_mission_view();
        break;
    }
    draw_cursor();
}

void WarWindEngine::draw_mission_view() {
    fb.blit_surface(hud_surface, 0, 0, 0, 0, 640, 480);
    drawn_hits.clear();
    if (!world) return;
    bool live_ui = (mission_modal == MissionModal::None && active_overlay == Overlay::none());
    int32_t hover = (live_ui && command_menu_entity == 0) ? entity_at_screen(mouse_pos.first, mouse_pos.second) : 0;
    static const std::unordered_set<int32_t> kEmptySet;
    const auto& vis = (mission_modal == MissionModal::None) ? visible_coarse : kEmptySet;
    std::optional<WorldRenderer::BuildPreview> bp;
    if (live_ui && pending_build_type && world->selection.head != 0 &&
        mouse_pos.first >= 8 && mouse_pos.first < view_right() &&
        mouse_pos.second >= 25 && mouse_pos.second < 456) {
        int32_t cx = std::max(0, std::min(127, (mouse_pos.first - 8 + camera_x) / 24));
        int32_t cy = std::max(0, std::min(127, (mouse_pos.second - 25 + camera_y) / 24));
        auto sz = world->tables.building_size(*pending_build_type);
        bool ok = world->building_site_clear(world->selection.head, *pending_build_type, cx, cy);
        bp = WorldRenderer::BuildPreview{cx, cy, sz.width, sz.height, ok};
    }
    std::optional<WorldRenderer::DestMarker> dm;
    if (dest_marker_frame > 0 && dest_marker_cell) dm = WorldRenderer::DestMarker{*dest_marker_cell, dest_marker_frame};
    auto drag_opt = (live_ui && world->command_bar.targeting_placement == 0 && world->command_bar.targeting_line == 0)
        ? drag_start : std::nullopt;
    renderer.render_world(
        fb, *world, camera_x, camera_y, vis, frame_number, hover,
        drag_opt, mouse_pos, bp, dm, show_health_bars_option, keyboard.hud_visible,
        [this](int32_t id, int32_t cat, int32_t x, int32_t y, int32_t w_px, int32_t h_px) {
            drawn_hits.push_back(SpriteHit{id, cat, x, y, w_px, h_px});
        });
    if (live_ui) {
        draw_placement_preview(*world, drag_start ? drag_start->x : -1, drag_start.has_value());
        draw_wall_line_preview(*world, left_button_held);
    }
    draw_top_hud(top_hud_requests);
    if (!status_bar_text.empty()) fb.draw_text(status_bar_text, font_normal, 13, 465, 472);
    if (keyboard.hud_visible) {
        draw_right_panel(*world);
        draw_submenu_border();
    }
    if (keyboard.overlay_key != 0) {
        draw_list_overlay();
    } else if (keyboard.hud_visible) {
        renderer.render_minimap(fb, *world, camera_x, camera_y, vis,
                                (mission_modal == MissionModal::None) ? explored_coarse : kEmptySet,
                                frame_number, mission_modal == MissionModal::None);
    }
    draw_notices();
    draw_command_menu();
    draw_modal_dialog();
    draw_overlay_panel();
}

std::optional<int32_t> WarWindEngine::modal_hit_test(int32_t x, int32_t y) const {
    switch (mission_modal) {
    case MissionModal::None: return std::nullopt;
    case MissionModal::StartupTips: {
        int32_t top = std::max(56, 230 - tip_panel.height / 2);
        int32_t cb_y = top + tip_panel.height - 54;
        if (x >= 146 && x <= 440 && y >= cb_y - 2 && y <= cb_y + 16) return 0;
        int32_t btn_y = top + tip_panel.height - 30;
        if (y >= btn_y - 4 && y <= btn_y + 18) {
            if (x >= 148 && x <= 285) return 1;
            if (x >= 298 && x <= 455) return 2;
        }
        return std::nullopt;
    }
    case MissionModal::ScenarioMessage: return 0;
    case MissionModal::MissionGoal:
        if (current_level_number != 0) {
            int32_t c = MovementWorld::objective_choice(static_cast<int16_t>(x), static_cast<int16_t>(y), objective_geometry);
            return c == 0 ? std::nullopt : std::optional<int32_t>(c);
        }
        if (y < goal_choice_y - 2 || y > goal_choice_y + 20) return std::nullopt;
        if (x >= 266 && x <= 302) return 1;
        if (x >= 306 && x <= 345) return 2;
        return std::nullopt;
    case MissionModal::PauseMenu: {
        int32_t px = 192, py = 120;
        if (x < px + 12 || x > px + pause_panel.width - 12) return std::nullopt;
        for (int32_t i = 0; i < 7; ++i) {
            int32_t row_y = py + 22 + i * 24;
            if (y >= row_y - 2 && y <= row_y + 16) return i;
        }
        return std::nullopt;
    }
    }
    return std::nullopt;
}

std::string WarWindEngine::mission_hover_tooltip(int32_t x, int32_t y) const {
    if (mission_modal == MissionModal::StartupTips) {
        auto h = modal_hit_test(x, y);
        if (!h) return {};
        if (*h == 0) return res0_string(0x41d);
        if (*h == 1) return res0_string(0x41c);
        if (*h == 2) return res0_string(0x421);
        return {};
    }
    if (mission_modal != MissionModal::None || active_overlay != Overlay::none() || !world) return {};
    if (keyboard.overlay_key != 0) return {};
    if (!keyboard.hud_visible && !(y <= 24 && x <= 477)) return {};
    if (command_menu_entity != 0) {
        for (const auto& item : command_menu_items) {
            if (x >= item.x && x < item.x + item.w && y >= item.y && y < item.y + item.h) return res0_string(0x66 + item.bit);
        }
        return {};
    }
    for (const auto& icon : submenu_icons) {
        if (x >= icon.x && x < icon.x + icon.w && y >= icon.y && y < icon.y + icon.h) return icon.label;
    }
    // 0x456c82..0x456da2: building actions use the displayed frame, including
    // disabled actions whose command index has been cleared to zero.
    if (world->command_bar.previous_panel == 2 && x >= 505 && x <= 652 && y >= 121 && y <= 315) {
        if (auto hit = MovementWorld::building_action_hit(x, y)) {
            if (hit->slot >= 0 && static_cast<size_t>(hit->slot) < world->command_bar.panel_records.size()) {
                const auto& record = world->command_bar.panel_records[static_cast<size_t>(hit->slot)];
                if (record.kind != 0) {
                    int32_t frame = record.frame;
                    if (frame >= 34 && frame <= 36 && x >= 593) frame += 22;
                    return res0_string(frame + 0x2b);
                }
            }
        }
        return {};
    }
    if (x >= 0 && x <= 25 && y >= 0 && y <= 24) return res0_string(0xce);
    if (x >= 500 && x <= 628 && y >= 325 && y <= 453) return res0_string(0xc9);
    if (x >= 37 && x <= 135 && y >= 3 && y <= 21) return res0_string(0xcc);
    if (x >= 208 && x <= 306 && y >= 3 && y <= 21) return res0_string(0xcb);
    if (x >= 379 && x <= 477 && y >= 3 && y <= 21) return res0_string(0xca);
    if (x >= 496 && x <= 532 && y >= 28 && y <= 51) return res0_string(0xc8);

    const auto& w = *world;
    int32_t leader = w.player_i32(1, 0x37e);
    if (leader != 0 && w.entities.category(leader) == 1) {
        int32_t abilities = w.tables.executable.int32(0x4bc564 + 184 * w.entities.type(leader));
        if (abilities != -1) {
            if (x >= 492 && x <= 512 && y >= 56 && y <= 72 && (abilities & (1 << 29))) return res0_string(0xd9);
            if (x >= 514 && x <= 534 && y >= 56 && y <= 72 && (abilities & (1 << 31))) return res0_string(0xd8);
            if (x >= 492 && x <= 512 && y >= 72 && y <= 88 && (abilities & (1 << 30))) return res0_string(0xd7);
            if (x >= 514 && x <= 534 && y >= 72 && y <= 88 && (abilities & (1 << 28))) return res0_string(0xd6);
        }
    }
    if (x >= 506 && x <= 621 && y >= 3 && y <= 24) return res0_string(0xc5);
    if (x >= 537 && x <= 590 && y >= 25 && y <= 78) return res0_string(0xc6);
    if (x >= 605 && x <= 622 && y >= 26 && y <= 87) return res0_string(0xd3);
    if (x >= 540 && x <= 588 && y >= 83 && y <= 86) return res0_string(0xc7);

    if (x <= 488 || y > 327) return {};
    std::vector<int32_t> selected;
    for (int32_t id : w.selected_entities()) {
        if (w.entities.int32(id, 0xca) > 0 && (w.entities.flags(id) & 0x20) == 0) selected.push_back(id);
    }
    static constexpr int32_t kStanceRes[4] = {0xc1, 0xc2, 0xc3, 0xc4};
    if (selected.size() == 1) {
        int32_t id = selected[0];
        int32_t cat = w.entities.category(id);
        int32_t owner = w.entities.int32(id, 0x4a);
        if (cat == 1) {
            if (owner == w.local_player) {
                if (!show_unit_skills_page && y >= 223 && y <= 250) {
                    for (int32_t s = 0; s < 4; ++s) {
                        if (x >= 505 + s * 30 && x <= 532 + s * 30) return res0_string(kStanceRes[s]);
                    }
                }
                if (x >= 609 && x <= 623 && y >= 302 && y <= 316) return res0_string(0xd5);
            }
            if (x >= 552 && x <= 575 && y >= 196 && y <= 219 && w.entities.int32(id, 0x11e) > 0) return res0_string(0xbf);
            if (x >= 588 && x <= 611 && y >= 196 && y <= 219) return res0_string(0xbe);
            if (x >= 517 && x <= 540 && y >= 197 && y <= 220) return res0_string(0xbd);
            if (x >= 506 && x <= 621 && y >= 96 && y <= 117) return res0_string(0xb7);
            if (x >= 537 && x <= 590 && y >= 118 && y <= 171) return res0_string(0xb8);
            if (x >= 507 && x <= 530 && y >= 158 && y <= 189) return res0_string(0xb9);
            if (x >= 507 && x <= 530 && y >= 123 && y <= 154) return res0_string(0xba);
            if (x >= 600 && x <= 620 && y >= 124 && y <= 144) return res0_string(0xc0);
            if (x >= 540 && x <= 593 && y >= 176 && y <= 185) return res0_string(0xbb);
            if (x >= 540 && x <= 593 && y >= 187 && y <= 196) return res0_string(0xbc);
        } else if (cat == 2) {
            if (x >= 506 && x <= 621 && y >= 96 && y <= 117) return res0_string(0x6da);
            if (x >= 537 && x <= 590 && y >= 118 && y <= 171) return res0_string(0x6db);
            if (x >= 507 && x <= 530 && y >= 158 && y <= 189) return res0_string(0x6dc);
            if (x >= 507 && x <= 530 && y >= 123 && y <= 154) return res0_string(0x6dd);
            if (x >= 540 && x <= 593 && y >= 176 && y <= 185) return res0_string(0x6de);
            if (x >= 588 && x <= 611 && y >= 196 && y <= 219) return res0_string(0x6d8);
            if (x >= 517 && x <= 540 && y >= 197 && y <= 220) return res0_string(0x6d9);
            if (owner == w.local_player) {
                if (y >= 223 && y <= 250) {
                    for (int32_t s = 0; s < 4; ++s) {
                        if (x >= 505 + s * 30 && x <= 532 + s * 30) return res0_string(kStanceRes[s]);
                    }
                }
                int32_t cap = std::max(0, std::min(4, w.tables.executable.int32(0x4bc53c + 184 * w.entities.type(id))));
                if (y >= 282 && y <= 293) {
                    for (int32_t s = 0; s < cap; ++s) {
                        if (x >= 508 + s * 20 && x <= 519 + s * 20) return res0_string(0x6e1 + s);
                    }
                }
            }
        }
    } else if (selected.size() > 6) {
        if (x >= 609 && x <= 623 && y >= 302 && y <= 316) return res0_string(0xd5);
    }
    return {};
}

void WarWindEngine::handle_mouse_move(int32_t x, int32_t y) {
    mouse_pos = {x, y};
    if (active_overlay != Overlay::none()) {
        overlay_hover = overlay_hit_test(x, y);
        return;
    }
    if (screen == Screen::MainMenu) {
        hover_region = std::nullopt;
        for (size_t i = 0; i < menu_regions.size(); ++i) {
            const auto& r = menu_regions[i];
            if (x >= r.l && x <= r.r && y >= r.t && y <= r.b) { hover_region = static_cast<int32_t>(i); break; }
        }
    } else if (screen == Screen::Campaign) {
        camp_hover_region = std::nullopt;
        for (size_t i = 0; i < camp_regions.size(); ++i) {
            const auto& r = camp_regions[i];
            if (x >= r.l && x <= r.r && y >= r.t && y <= r.b) { camp_hover_region = static_cast<int32_t>(i); break; }
        }
    } else if (screen == Screen::HallOfHeroes) {
        hall_mouse_move(x, y);
    } else if (screen == Screen::Mission) {
        if (mission_modal != MissionModal::None) modal_hover = modal_hit_test(x, y);
        if (command_menu_entity != 0) {
            command_menu_hover = std::nullopt;
            for (size_t i = 0; i < command_menu_items.size(); ++i) {
                const auto& m = command_menu_items[i];
                if (x >= m.x && x < m.x + m.w && y >= m.y && y < m.y + m.h) { command_menu_hover = static_cast<int32_t>(i); break; }
            }
        }
        std::string tip = mission_hover_tooltip(x, y);
        if (!tip.empty()) status_bar_text = std::move(tip);
        else if (armed_command == ArmedCommand::none() && status_notice_timer == 0) status_bar_text.clear();
    }
}

int32_t WarWindEngine::entity_at_screen(int32_t x, int32_t y) const {
    if (world) {
        if (auto hit = world->sprite_hits.hit(x, y, Cell{camera_x / 24, camera_y / 24},
                                              world->entities, world->occupants); hit && *hit != 0) {
            return *hit;
        }
    }
    for (auto it = drawn_hits.rbegin(); it != drawn_hits.rend(); ++it) {
        if (it->cat != 3 && x >= it->x - 4 && x < it->x + it->w + 4 && y >= it->y - 4 && y < it->y + it->h + 4) return it->id;
    }
    for (auto it = drawn_hits.rbegin(); it != drawn_hits.rend(); ++it) {
        if (it->cat == 3 && x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return it->id;
    }
    return 0;
}

void WarWindEngine::execute_command_menu_bit(int32_t bit) {
    if (!world) { close_command_menu(); return; }
    int32_t head = world->selection.head;
    int32_t cmd_entity = (command_menu_entity != 0) ? command_menu_entity : head;
    std::optional<int32_t> ordinal;
    for (size_t i = 0; i < command_menu_items.size(); ++i) {
        if (command_menu_items[i].bit == bit) { ordinal = static_cast<int32_t>(i); break; }
    }
    close_command_menu();
    if (ordinal && (world->command_bar.ring_mask & (1u << static_cast<uint32_t>(bit))) != 0) {
        world->run_ring_command(bit, *ordinal);
    } else {
        world->execute_command_bar(bit, cmd_entity);
    }
    if ((world->possession_marker & 0xffff) == 0) armed_command = ArmedCommand::none();
    switch (bit) {
    case 3:
        armed_command = ArmedCommand::none();
        show_build_submenu = true; show_spell_submenu = false;
        refresh_submenu_icons();
        break;
    case 11:
        armed_command = ArmedCommand::none();
        show_spell_submenu = true; show_build_submenu = false;
        refresh_submenu_icons();
        break;
    case 0: case 1: case 4: case 6: case 9: case 13:
    case 15: case 16: case 17: case 19: case 20: case 21: case 22:
        armed_command = ArmedCommand::target();
        break;
    case 23:
        armed_command = ArmedCommand::patrol();
        break;
    default:
        break;
    }
}

void WarWindEngine::draw_stance_buttons(int32_t entity, const MovementWorld& w) {
    if (auto hud_bank = graphics_bank_entry(res001, hud_bank_index)) {
        for (int32_t frame : {24, 26, 28, 30}) {
            if (auto icon = hud_bank->frame(frame)) fb.blit(*icon, icon->x, icon->y, true);
        }
    }
    draw_stance_border(entity, w);
}

void WarWindEngine::draw_inline_inventory(int32_t entity, const MovementWorld& w) {
    auto hud_bank = graphics_bank_entry(res001, hud_bank_index);
    int32_t slots = std::max(0, w.cargo_slot_count(entity));
    for (int32_t slot = 0; slot < slots; ++slot) {
        if (hud_bank) {
            if (auto bg = hud_bank->frame(32)) fb.blit(*bg, bg->x + 46 * slot, bg->y, true);
        }
        int32_t item = w.entities.int32(entity, 0xba + 4 * slot);
        if (item != 0) {
            if (auto icon = renderer.cached_frame(w.entities.int32(item, 0x52), w.entities.int32(item, 8))) {
                fb.blit(*icon, 509 + 46 * slot + icon->x, 256 + icon->y, true);
            }
        }
    }
}

void WarWindEngine::draw_placement_preview(const MovementWorld& w, int32_t start_x, bool button_held) {
    if (w.command_bar.targeting_placement == 0 || w.command_bar.targeting_line != 0 ||
        static_cast<int16_t>(start_x) >= 500) return;
    const auto& r = w.command_bar.placement_rectangle;
    if (r[0] == r[2] || r[1] == r[3]) return;
    int32_t phase = static_cast<int32_t>(rendered_stance_pulse);
    uint8_t color = !button_held ? w.command_bar.placement_preview_color
                                 : static_cast<uint8_t>(phase < 7 ? phase + 8 : 22 - phase);
    int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
    fb.set_clip(8, 25, view_right(), 456);
    fb.stroke_rect(r[0], r[1], r[2], r[3], color);
    fb.set_clip(sl, st, sr, sb);
}

void WarWindEngine::draw_building_health_bar(int32_t entity, const MovementWorld& w) {
    int32_t width = w.building_hud_health_width(entity);
    if (width > 0) fb.fill_rect(540, 176, width, 4, 0x4d);
}

void WarWindEngine::draw_wall_line_preview(const MovementWorld& w, bool button_held) {
    auto line = w.wall_line_preview_draw(button_held, keyboard.hud_visible);
    if (!line) return;
    int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
    fb.set_clip(8, 25, view_right(), 456);
    fb.draw_gdi_line(line->start.x, line->start.y, line->end.x, line->end.y, static_cast<uint8_t>(line->color & 0xff));
    fb.set_clip(sl, st, sr, sb);
}

void WarWindEngine::draw_stance_border(int32_t entity, const MovementWorld& w) {
    int32_t left = 505 + 30 * w.stance_index(entity);
    uint8_t phase = (mission_modal == MissionModal::None && active_overlay == Overlay::none()) ? rendered_stance_pulse : stance_pulse;
    uint8_t color = WorldRenderer::pulse_color_index(static_cast<int32_t>(phase));
    fb.fill_rect(left, 223, 27, 2, color);
    fb.fill_rect(left + 27, 223, 2, 27, color);
    fb.fill_rect(left, 250, 29, 2, color);
    fb.fill_rect(left, 223, 2, 27, color);
}

void WarWindEngine::jump_hud_camera(int32_t entity) {
    if (!world) return;
    Cell cell = MovementWorld::original_hud_camera_cell(world->entities.x(entity), world->entities.y(entity), 128, 128);
    camera_x = cell.x * 24;
    camera_y = cell.y * 24;
    world->camera_cell = cell;
}

bool WarWindEngine::handle_mouse_down(int32_t x, int32_t y, bool right) {
    mouse_pos = {x, y};
    if (credits_handler) { credits_dismiss(); return true; }
    if (tutorial_handler) { if (!right) tutorial_mouse(x, y, true); return true; }
    if (options_handler && active_overlay == Overlay::none()) return right ? true : options_mouse(x, y, true);
    if (screen == Screen::HallOfHeroes && active_overlay == Overlay::none()) return hall_mouse_down(x, y, right);
    if (!right && screen == Screen::Mission && world) {
        left_button_held = true;
        left_press_x = x;
        line_preview_anchor = MovementWorld::wall_line_press_anchor(
            x, y, Cell{camera_x / 24, camera_y / 24},
            Cell{line_preview_anchor.camera_x, line_preview_anchor.camera_y},
            world->possession_marker, keyboard.hud_visible,
            active_overlay != Overlay::none() || mission_modal != MissionModal::None || mission_outcome != MovementWorld::MissionOutcome::Ongoing);
    }
    if (active_overlay != Overlay::none()) {
        if (right) active_overlay = Overlay::none();
        else handle_overlay_click(x, y);
        return true;
    }
    if (screen != Screen::Mission || !world) return true;
    if (mission_modal != MissionModal::None) return true;
    if (mission_outcome != MovementWorld::MissionOutcome::Ongoing) {
        if (!right) end_screen_click();
        return true;
    }
    if (!right && x >= 4 && x <= 22 && y >= 4 && y <= 22) {
        open_overlay({is_tutorial_level ? OverlayKind::TutorialLesson : OverlayKind::OnlineHelp, false});
        return true;
    }
    if (!right && keyboard.hud_visible && x > 488 && y <= 86) return true;
    if (!right && keyboard.hud_visible && x > 488 && world->command_bar.previous_panel == 9 &&
        !(x >= 500 && x <= 628 && y >= 325 && y <= 453)) {
        if (auto target = world->press_projects_hud(x, y)) jump_hud_camera(*target);
        refresh_submenu_icons();
        return true;
    }
    if (right) {
        mission_right_press(x, y);
        return true;
    }
    if (command_menu_entity != 0) {
        for (const auto& item : command_menu_items) {
            if (x >= item.x && x < item.x + item.w && y >= item.y && y < item.y + item.h) {
                execute_command_menu_bit(item.bit);
                return true;
            }
        }
        close_command_menu();
    }
    if (x >= 607 && x <= 626 && y >= 300 && y <= 320) {
        auto sel = world->selected_entities();
        if (sel.size() > 6) {
            int32_t max_page = std::max(0, (static_cast<int32_t>(sel.size()) - 1) / 6);
            roster_page = (roster_page + 1) % (max_page + 1);
            return true;
        } else if (sel.size() == 1 && world->entities.category(world->selection.head) == 1 &&
                   world->entities.int32(world->selection.head, 0x4a) == world->local_player &&
                   world->command_bar.previous_panel == 0 && !show_build_submenu && !show_spell_submenu &&
                   x >= 609 && x <= 623 && y >= 302 && y <= 316) {
            show_unit_skills_page = !show_unit_skills_page;
            refresh_submenu_icons();
            return true;
        }
    }
    for (const auto& row : roster_buttons) {
        if (x >= row.x && x < row.x + row.w && y >= row.y && y < row.y + row.h) {
            Cell cell{world->entities.x(row.id), world->entities.y(row.id)};
            world->clear_selection();
            (void)world->click_unit(row.id, cell, 1);
            show_build_submenu = false; show_spell_submenu = false;
            refresh_submenu_icons();
            return true;
        }
    }
    if (!show_unit_skills_page && !show_build_submenu && !show_spell_submenu &&
        world->selected_entities().size() == 1 && world->entities.category(world->selection.head) == 1 &&
        world->click_inline_inventory(x, y)) {
        int32_t pm = world->possession_marker & 0xffff;
        if (pm == 6 || pm == 13 || pm == 14) armed_command = ArmedCommand::target();
        world->selection.refresh_flags |= 4;
        return true;
    }
    if (!show_build_submenu && !show_spell_submenu && !show_unit_skills_page &&
        world->selected_entities().size() == 1 && world->entities.category(world->selection.head) <= 2 &&
        world->click_stance(x, y)) {
        world->selection.refresh_flags |= 4;
        return true;
    }
    if ((show_build_submenu || show_spell_submenu) && MovementWorld::construction_submenu_hit(x, y)) return true;
    if (!show_build_submenu && !show_spell_submenu && world->selected_entities().size() == 1 &&
        world->entities.category(world->selection.head) == 3) {
        auto draws = world->building_action_press_draws(x, y);
        building_action_draws.insert(building_action_draws.end(), draws.begin(), draws.end());
        if (!draws.empty() || MovementWorld::building_action_hit(x, y)) return true;
    }
    for (const auto& icon : submenu_icons) {
        if (x >= icon.x && x < icon.x + icon.w && y >= icon.y && y < icon.y + icon.h) {
            if (icon.spell_code && icon.affordable) {
                armed_command = ArmedCommand::cast_spell(*icon.spell_code);
                show_spell_submenu = false;
                refresh_submenu_icons();
                post_status_notice("Select target for " + icon.label);
                return true;
            }
            if (icon.action && icon.action->affordable && world->selection.head != 0) {
                if (icon.action->kind == ProductionActionKind::BuildBuilding) {
                    int32_t bt = icon.action->param;
                    pending_build_type = (pending_build_type && *pending_build_type == bt) ? std::nullopt : std::optional<int32_t>(bt);
                    post_status_notice("Click map to place " + icon.label);
                } else {
                    (void)world->issue_production_action(icon.action->kind, icon.action->param, world->selection.head);
                    refresh_submenu_icons();
                }
            }
            return true;
        }
    }
    keyboard.press = {static_cast<int16_t>(x), static_cast<int16_t>(y),
                      static_cast<int16_t>(camera_x / 24), static_cast<int16_t>(camera_y / 24)};
    if (keyboard.hud_visible && x >= 500 && x <= 628 && y >= 325 && y <= 453) {
        minimap_drag_frame();
        return true;
    }
    if (!(keyboard.hud_visible && x > 488) && y >= 25 && y < 456) {
        drag_start = WorldRenderer::DragAnchor{x, y, camera_x, camera_y};
    }
    return true;
}

bool WarWindEngine::release_submenu_action(int32_t x, int32_t y) {
    if (!world) return false;
    if (show_build_submenu || show_spell_submenu) {
        if (auto hit = MovementWorld::construction_submenu_hit(x, y)) {
            if (auto record = world->submenu_click_fields(hit->slot)) {
                world->selection.refresh_flags |= 4;
                world->click_submenu_record(hit->slot, hit->column, hit->row);
                if ((record->kind == 2 || record->kind == 3) && record->restrictions == 0 && world->hud_order_mode != 0x60) {
                    armed_command = ArmedCommand::target();
                } else if (record->kind == 5 && (static_cast<uint32_t>(record->restrictions) & 0xf0000000u) == 0) {
                    armed_command = ((world->possession_marker & 0xffff) == 15) ? ArmedCommand::target() : ArmedCommand::none();
                }
                return true;
            }
        }
    }
    if (!show_build_submenu && !show_spell_submenu && world->selected_entities().size() == 1 &&
        world->entities.category(world->selection.head) == 3) {
        if (auto hit = MovementWorld::building_action_hit(x, y)) {
            if (auto record = world->submenu_click_fields(hit->slot)) {
                world->selection.refresh_flags |= 4;
                world->click_building_action_record(SubmenuRecord{record->kind, record->index, record->restrictions, 0},
                                                    hit->column, hit->row);
                if ((world->possession_marker & 0xffff) == 5) armed_command = ArmedCommand::target();
                return true;
            }
        }
    }
    return false;
}

bool WarWindEngine::handle_mouse_up(int32_t x, int32_t y, bool right) {
    mouse_pos = {x, y};
    if (tutorial_handler) { if (!right) tutorial_mouse(x, y, false); return true; }
    if (options_handler && active_overlay == Overlay::none()) return right ? true : options_mouse(x, y, false);
    if (screen == Screen::HallOfHeroes && active_overlay == Overlay::none()) return hall_mouse_up(x, y, right);
    if (right && screen == Screen::Mission && world && active_overlay == Overlay::none() &&
        mission_modal == MissionModal::None && mission_outcome == MovementWorld::MissionOutcome::Ongoing) {
        mission_right_release(x, y, SDL_GetModState());
        return true;
    }
    if (!right && screen == Screen::Mission) {
        left_button_held = false;
        left_press_x = std::nullopt;
        if (world && world->release_hud_inspection()) refresh_submenu_icons();
    }
    if (right || active_overlay != Overlay::none()) return true;

    switch (screen) {
    case Screen::MainMenu:
        for (const auto& hit : menu_regions) {
            if (x >= hit.l && x <= hit.r && y >= hit.t && y <= hit.b) {
                switch (hit.action) {
                case 0:
                    // Multiplayer (0x424649): the multiplayer screen.
                    if (net_ui) net_ui->enter_from_main_menu();
                    break;
                case 1: case 2: case 3: case 4: {
                    static constexpr int32_t kFac[5] = {0, 2, 4, 3, 1};
                    build_campaign(kFac[hit.action], 0);
                    audio.stop_music();
                    audio.play_music(game_options.music_track());
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    screen = Screen::Campaign;
                    open_options(1);
                    break;
                }
                case 5:
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    if (SmackerPlayer::kAvailable) {
                        if (auto intro = opening_cinematic_path()) pending_cinematic = *intro;
                    }
                    break;
                case 6:
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    open_credits_screen(0x424f00u);
                    break;
                case 7:
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    open_overlay(Overlay::load_save(false));
                    break;
                case 8: return false;
                case 9:
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    break;
                case 10:
                    audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
                    open_tutorial_slides();
                    break;
                default: break;
                }
                break;
            }
        }
        break;
    case Screen::Campaign:
        for (const auto& hit : camp_regions) {
            if (x >= hit.l && x <= hit.r && y >= hit.t && y <= hit.b) {
                switch (hit.action) {
                case 0: start_mission(camp_level_number); break;
                case 1: open_overlay(Overlay::load_save(false)); break;
                case 2: open_overlay({OverlayKind::TutorialPicker, false}); break;
                case 4: camp_scroll = 0; break;
                case 5: open_overlay({OverlayKind::Cinematics, false}); break;
                case 10: open_overlay({OverlayKind::SoundOptions, false}); break;
                case 14: open_overlay({OverlayKind::GameOptions, false}); break;
                case 15: return false;
                case 18: screen = Screen::MainMenu; break;
                case 21: open_overlay({OverlayKind::Credits, false}); break;
                case 31: camp_scroll = std::max(0, camp_scroll - 1); break;
                case 32: camp_scroll = std::min(std::max(0, static_cast<int32_t>(camp_briefing_lines.size()) - 21), camp_scroll + 1); break;
                default: break;
                }
                break;
            }
        }
        break;
    case Screen::HallOfHeroes:
        break;
    case Screen::Mission:
        if (mission_modal != MissionModal::None) {
            if (auto hit = modal_hit_test(x, y)) {
                switch (mission_modal) {
                case MissionModal::StartupTips:
                    if (*hit == 0) {
                        show_tips_at_startup = !show_tips_at_startup;
                        save_preferences();
                        audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e1u), false}});
                    } else if (*hit == 1) {
                        current_tip_index = (current_tip_index + 1) % static_cast<int32_t>(tip_string_ids.size());
                        rebuild_tip_modal();
                        save_preferences();
                    } else if (*hit == 2) {
                        if (show_tips_at_startup) current_tip_index = (current_tip_index + 1) % static_cast<int32_t>(tip_string_ids.size());
                        save_preferences();
                        audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e3u), false}});
                        mission_modal = MissionModal::MissionGoal;
                        modal_hover = std::nullopt;
                    }
                    break;
                case MissionModal::MissionGoal:
                    if (*hit == 1) {
                        mission_modal = MissionModal::None; modal_hover = std::nullopt;
                        if (world) world->dialog_4c5e68 = 0;
                        if (is_tutorial_level) { tutorial_lesson_index = 0; open_overlay({OverlayKind::TutorialLesson, false}); }
                    } else if (*hit == 2) {
                        mission_modal = MissionModal::None;
                        if (world) world->dialog_4c5e68 = 0;
                        screen = Screen::MainMenu;
                        audio.play_music(MovementWorld::kMenuMusicTrack);
                    }
                    break;
                case MissionModal::ScenarioMessage:
                    dismiss_scenario_message();
                    break;
                case MissionModal::PauseMenu:
                    mission_modal = MissionModal::None;
                    switch (*hit) {
                    case 1: open_overlay(Overlay::load_save(true)); break;
                    case 2: open_overlay(Overlay::load_save(false)); break;
                    case 3: open_overlay({OverlayKind::GameOptions, false}); break;
                    case 4: open_overlay({OverlayKind::SoundOptions, false}); break;
                    case 5: open_overlay({OverlayKind::OnlineHelp, false}); break;
                    case 6: screen = Screen::Campaign; audio.play_music(MovementWorld::kMenuMusicTrack); break;
                    default: break;
                    }
                    break;
                case MissionModal::None: break;
                }
            }
            return true;
        }
        if (mission_outcome == MovementWorld::MissionOutcome::Ongoing && world && keyboard.hud_visible && x > 488 && y <= 86) {
            auto result = world->click_top_right_hud(x, y, false);
            if (result.second) jump_hud_camera(*result.second);
            refresh_submenu_icons();
            return true;
        }
        if (mission_outcome == MovementWorld::MissionOutcome::Ongoing && world && world->command_bar.previous_panel == 9 &&
            x >= 609 && x <= 623 && y >= 302 && y <= 316) {
            world->next_projects_hud_page();
            refresh_submenu_icons();
            return true;
        }
        if (!drag_start && release_submenu_action(x, y)) return true;
        if (drag_start && world) {
            auto start = *drag_start;
            drag_start = std::nullopt;
            int32_t sx = start.x + start.cam_x - camera_x;
            int32_t sy = start.y + start.cam_y - camera_y;
            int32_t end_x = std::max(8, std::min(487, x));
            int32_t end_y = std::max(25, std::min(455, y));
            Cell c1{std::max(0, std::min(127, (end_x - 8 + camera_x) / 24)),
                    std::max(0, std::min(127, (end_y - 25 + camera_y) / 24))};
            bool is_line_target = (armed_command == ArmedCommand::target() &&
                                   (world->possession_marker & 0xffff) == 25 &&
                                   (world->hud_order_mode == 0x56 || world->hud_order_mode == 0x57 || world->hud_order_mode == 0x58));
            bool is_bldg_target = (armed_command == ArmedCommand::target() && (world->possession_marker & 0xffff) == 5);
            if (!is_line_target && !is_bldg_target && (std::abs(x - sx) > 16 || std::abs(y - sy) > 16)) {
                pending_build_type = std::nullopt; armed_command = ArmedCommand::none();
                show_build_submenu = false; show_spell_submenu = false;
                close_command_menu();
                if (!keyboard.hud_visible || start.x < 500) {
                    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
                    world->drag_select(static_cast<int16_t>(x), static_cast<int16_t>(y), keyboard.press,
                                       keyboard.hud_visible, key_modifiers(SDL_GetModState()).shift);
                }
            } else {
                if (pending_build_type && world->selection.head != 0) {
                    if (world->issue_production_action(ProductionActionKind::BuildBuilding, *pending_build_type, world->selection.head, c1)) {
                        pending_build_type = std::nullopt; show_build_submenu = false;
                        post_status_notice("Construction ordered");
                    } else {
                        post_status_notice("Cannot build here");
                    }
                } else if (armed_command != ArmedCommand::none() && world->selection.head != 0) {
                    int32_t sprite_hit = entity_at_screen(x, y);
                    int32_t cell_hit = (sprite_hit != 0) ? sprite_hit : world->occupants[static_cast<size_t>(c1.index())];
                    int32_t head = world->selection.head;
                    bool retain = false;
                    switch (armed_command.kind) {
                    case ArmedCommandKind::Patrol:
                        if (world->append_command_waypoint(c1)) world->submit_command_waypoints();
                        else return true;
                        break;
                    case ArmedCommandKind::CommandBarTarget:
                        if (is_bldg_target) {
                            world->target_building_action(head, static_cast<int32_t>(static_cast<uint16_t>(sprite_hit)));
                            retain = true;
                            break;
                        }
                        if (world->placement_target_click_blocked()) return true;
                        {
                            std::optional<Cell> target_cell;
                            if (is_line_target) {
                                world->camera_cell = Cell{camera_x / 24, camera_y / 24};
                                target_cell = world->prepare_line_target(x, y, start.x, start.y, Cell{start.cam_x / 24, start.cam_y / 24});
                            } else {
                                target_cell = world->prepare_construction_target(c1);
                            }
                            if (target_cell) world->command_target_click(*target_cell, x, y, sprite_hit);
                            retain = world->finish_command_target_click();
                        }
                        break;
                    case ArmedCommandKind::CastSpell:
                        world->post(head, armed_command.param, cell_hit, c1.index());
                        break;
                    case ArmedCommandKind::DropItem:
                        world->post(head, 0x0e, armed_command.param, c1.index());
                        break;
                    case ArmedCommandKind::Repair:
                        if (cell_hit != 0) world->post(head, 0x22, cell_hit, c1.index());
                        break;
                    case ArmedCommandKind::Harvest:
                        world->post(head, 0x0b, 0, c1.index());
                        break;
                    default:
                        if (world->ground_order(c1, 1, cell_hit) && cell_hit == 0) {
                            dest_marker_cell = c1; dest_marker_frame = 1;
                        }
                        break;
                    }
                    armed_command = retain ? ArmedCommand::target() : ArmedCommand::none();
                    if (status_notice_timer == 0) status_bar_text.clear();
                } else {
                    int32_t sprite_hit = entity_at_screen(x, y);
                    int32_t cell_hit = (sprite_hit != 0) ? sprite_hit : world->occupants[static_cast<size_t>(c1.index())];
                    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
                    auto mods = key_modifiers(SDL_GetModState());
                    auto result = world->world_left_click(c1, x, y, cell_hit, mods, keyboard.dword_4c6118 != 0);
                    if (result == WorldClickResult::GroundDispatched && cell_hit == 0) {
                        dest_marker_cell = c1; dest_marker_frame = 1;
                    }
                    sync_input_state_from_core();
                }
            }
            refresh_submenu_icons();
        }
        break;
    }
    return true;
}

bool WarWindEngine::handle_key(SDL_Keycode sym, SDL_Keymod mod) {
    if (credits_handler) { credits_dismiss(); return true; }
    if (tutorial_handler) { tutorial_key(sym); return true; }
    if (options_handler && active_overlay == Overlay::none()) return options_key(sym);
    if (screen == Screen::HallOfHeroes && active_overlay == Overlay::none()) return hall_key(sym, mod);
    if (sym == SDLK_F1) {
        open_overlay(active_overlay.kind == OverlayKind::OnlineHelp ? Overlay::none() : Overlay{OverlayKind::OnlineHelp, false});
        return true;
    }
    if (active_overlay != Overlay::none()) {
        if (sym == SDLK_ESCAPE) active_overlay = Overlay::none();
        else if (active_overlay.kind == OverlayKind::TutorialLesson && (sym == SDLK_RIGHT || sym == SDLK_RETURN)) {
            tutorial_lesson_index = std::min(70, tutorial_lesson_index + 1);
            open_overlay({OverlayKind::TutorialLesson, false});
        } else if (active_overlay.kind == OverlayKind::TutorialLesson && sym == SDLK_LEFT) {
            tutorial_lesson_index = std::max(0, tutorial_lesson_index - 1);
            open_overlay({OverlayKind::TutorialLesson, false});
        }
        return true;
    }
    if (screen == Screen::Mission && mission_modal == MissionModal::ScenarioMessage) return true;
    if (screen == Screen::Mission && mission_modal != MissionModal::None) {
        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SPACE) {
            if (mission_modal == MissionModal::StartupTips) {
                if (show_tips_at_startup) current_tip_index = (current_tip_index + 1) % static_cast<int32_t>(tip_string_ids.size());
                save_preferences();
                mission_modal = MissionModal::MissionGoal;
            } else {
                mission_modal = MissionModal::None;
                if (world) world->dialog_4c5e68 = 0;
                if (is_tutorial_level) { tutorial_lesson_index = 0; open_overlay({OverlayKind::TutorialLesson, false}); }
            }
            modal_hover = std::nullopt;
        } else if (sym == SDLK_ESCAPE) {
            if (mission_modal == MissionModal::PauseMenu) mission_modal = MissionModal::None;
            else { mission_modal = MissionModal::None; screen = Screen::Campaign; audio.play_music(MovementWorld::kMenuMusicTrack); }
        }
        return true;
    }
    if (screen == Screen::Mission && mission_outcome != MovementWorld::MissionOutcome::Ongoing) return true;
    if (screen == Screen::Mission && world) {
        mission_key_down(sym, mod);
        return true;
    }
    int32_t step = std::max(1, audio.settings.scroll_speed) * 24;
    switch (sym) {
    case SDLK_ESCAPE:
        if (command_menu_entity != 0) close_command_menu();
        else if (show_build_submenu || show_spell_submenu) { show_build_submenu = false; show_spell_submenu = false; refresh_submenu_icons(); }
        else if (armed_command != ArmedCommand::none() || pending_build_type) { armed_command = ArmedCommand::none(); pending_build_type = std::nullopt; status_bar_text.clear(); }
        else if (screen == Screen::Campaign) screen = Screen::MainMenu;
        else return false;
        break;
    case SDLK_SPACE: center_on_leader(); break;
    case SDLK_LEFT: camera_x = std::max(0, camera_x - step); break;
    case SDLK_RIGHT: camera_x = std::min(3072 - 480, camera_x + step); break;
    case SDLK_UP: camera_y = std::max(0, camera_y - step); break;
    case SDLK_DOWN: camera_y = std::min(3072 - 431, camera_y + step); break;
    case SDLK_F5:
        if (save_native_warsav(save_directory() / "QUICKSAV.SAV")) post_status_notice("Quick-saved to QUICKSAV.SAV");
        break;
    case SDLK_F9: {
        auto qs = save_directory() / "QUICKSAV.SAV";
        if (std::filesystem::exists(qs) && load_native_warsav(qs)) {
            post_status_notice("Loaded QUICKSAV.SAV");
        }
        break;
    }
    default: break;
    }
    return true;
}

} // namespace ww2
