#pragma once

#include "core/end_of_mission.hpp"
#include "core/extra_screens.hpp"
#include "core/hall_of_heroes.hpp"
#include "core/netplay/session.hpp"
#include "core/options_screens.hpp"
#include "core/warsav.hpp"
#include "core/world.hpp"
#include "sdl3/render_queue.hpp"
#include "sdl3/smacker_player.hpp"
#include "sdl3/surface8.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ww2 {

class NetplayUi;

// Front ends that show the game's text differently (Enhanced translations)
// see each RES.000 entry as read and may replace the text to show. Null in
// Classic.
class GameTextSource {
public:
    virtual ~GameTextSource() = default;
    virtual void entry(int32_t id, std::string& text) = 0;
    virtual void entry(int32_t id, std::vector<uint8_t>& text) = 0;
};
inline GameTextSource* g_game_text = nullptr;

class WarWindEngine {
public:
    enum class Screen { MainMenu, Campaign, HallOfHeroes, Mission };
    enum class MissionModal { None, StartupTips, MissionGoal, PauseMenu, ScenarioMessage };
    enum class OverlayKind {
        None, GameOptions, SoundOptions, TutorialPicker, ScenarioBrowser,
        LoadSave, Credits, Cinematics, OnlineHelp, TutorialLesson, HallOfHeroes
    };
    struct Overlay {
        OverlayKind kind = OverlayKind::None;
        bool saving = false;
        bool operator==(const Overlay& o) const {
            return kind == o.kind && (kind != OverlayKind::LoadSave || saving == o.saving);
        }
        bool operator!=(const Overlay& o) const { return !(*this == o); }
        static Overlay none() { return {OverlayKind::None, false}; }
        static Overlay load_save(bool s) { return {OverlayKind::LoadSave, s}; }
    };

    enum class ArmedCommandKind {
        None, Move, Attack, Harvest, Repair, Patrol,
        CastSpell, DropItem, CommandBarTarget,
        Hire, Persuade, Tame, Pacify, Mount, Talk, Purchase
    };
    struct ArmedCommand {
        ArmedCommandKind kind = ArmedCommandKind::None;
        int32_t param = 0;
        bool operator==(const ArmedCommand& o) const { return kind == o.kind && param == o.param; }
        bool operator!=(const ArmedCommand& o) const { return !(*this == o); }
        static ArmedCommand none() { return {ArmedCommandKind::None, 0}; }
        static ArmedCommand target() { return {ArmedCommandKind::CommandBarTarget, 0}; }
        static ArmedCommand patrol() { return {ArmedCommandKind::Patrol, 0}; }
        static ArmedCommand cast_spell(int32_t code) { return {ArmedCommandKind::CastSpell, code}; }
        static ArmedCommand drop_item(int32_t item) { return {ArmedCommandKind::DropItem, item}; }
    };

    struct RectHit { int32_t l = 0, t = 0, r = 0, b = 0, action = 0; std::string hint; };
    struct SpriteHit { int32_t id = 0, cat = 0, x = 0, y = 0, w = 0, h = 0; };
    struct CommandMenuItem { int32_t bit = 0, x = 0, y = 0, w = 0, h = 0; };
    struct SubmenuIcon {
        int32_t x = 0, y = 0, w = 0, h = 0;
        std::optional<ProductionAction> action;
        std::optional<int32_t> spell_code;
        int32_t icon_bank = 0, icon_frame = 0;
        std::string label;
        bool affordable = true;
        std::optional<ConstructionSubmenuEntry> construction_entry;
        std::optional<int32_t> ability_index;
    };
    struct HeroSummary { std::string name; int32_t kills = 0; int32_t hp = 0; };
    struct RosterButton { int32_t x = 0, y = 0, w = 0, h = 0, id = 0; };
    struct EndFlags { bool victory = false, alternate = false, defeat = false; };

    std::filesystem::path app_dir;
    std::filesystem::path data_dir;
    std::optional<std::filesystem::path> prefs_path;
    std::vector<uint8_t> exe_data;
    Executable executable;
    std::vector<uint8_t> res001;
    std::vector<uint8_t> res008;
    std::vector<uint8_t> dialog_tile_bank;
    Palette main_palette;
    Palette menu_palette;
    std::vector<Palette> mission_palettes;
    int32_t palette_cycle_step = 0;
    std::optional<Cell> dest_marker_cell;
    int32_t dest_marker_frame = 0;
    std::vector<uint8_t> font_normal;
    std::vector<uint8_t> font_limit;
    SDLAudio audio;
    WorldRenderer renderer;

    Canvas8 fb{640, 480};
    Canvas8 menu_surface{640, 480};
    Canvas8 camp_surface{640, 480};
    Canvas8 hud_surface{640, 480};

    Screen screen = Screen::MainMenu;
    std::vector<RectHit> menu_regions;
    std::optional<int32_t> hover_region;

    std::vector<RectHit> camp_regions;
    std::optional<int32_t> camp_hover_region;
    int32_t camp_faction = 2;
    int32_t camp_mission = 0;
    uint8_t leader_type_4c5588 = 0;
    std::optional<std::pair<std::array<uint8_t, 0xa00>, std::array<uint8_t, 0x1e00>>> hero_roster;
    std::optional<int32_t> speed_tables_465530;
    int32_t camp_level_number = 13;
    std::vector<std::string> camp_briefing_lines;
    int32_t camp_scroll = 0;

    Overlay active_overlay = Overlay::none();
    int32_t overlay_scroll = 0;
    std::optional<int32_t> overlay_hover;
    std::vector<std::string> overlay_lines;
    std::vector<std::filesystem::path> scenario_paths;
    std::vector<std::string> cinematic_names;
    std::vector<std::filesystem::path> cinematic_paths;
    std::optional<std::filesystem::path> pending_cinematic;
    std::vector<std::filesystem::path> save_file_paths;
    int32_t tutorial_lesson_index = 0;
    std::vector<HeroSummary> hall_of_heroes;

    int32_t hud_bank_index = 0x380;
    std::optional<MovementWorld> world;
    std::optional<WarMap> world_map;
    std::unordered_set<int32_t> visible_coarse;
    std::unordered_set<int32_t> explored_coarse;
    int32_t camera_x = 0;
    int32_t camera_y = 0;
    int32_t frame_number = 0;
    uint8_t stance_pulse = 0;
    uint8_t rendered_stance_pulse = 0;
    HUDTickState hud_tick;
    int32_t hud_mode = 5;
    uint16_t hud_end_screen = 0;
    std::vector<TopHUDDraw> top_hud_requests;
    std::vector<TopHUDDraw> unit_hud_requests;
    std::vector<std::pair<uint32_t, int32_t>> pending_notices;
    std::vector<std::pair<int32_t, std::vector<uint8_t>>> notice_draws;
    std::vector<TopHUDDraw> projects_hud_requests;
    std::vector<int32_t> submenu_border_request;
    int32_t cursor_tick = 0;
    bool mouse_inside_window = true;
    bool is_loading_mission = false;
    std::function<void()> on_present;
    std::optional<WorldRenderer::DragAnchor> drag_start;
    std::pair<int32_t, int32_t> mouse_pos{320, 240};
    std::vector<SpriteHit> drawn_hits;

    std::vector<RosterButton> roster_buttons;
    int32_t roster_page = 0;
    bool show_build_submenu = false;
    bool show_spell_submenu = false;
    bool show_unit_skills_page = false;
    std::vector<SubmenuIcon> submenu_icons;
    std::vector<BuildingActionDraw> building_action_draws;
    WallLineAnchor line_preview_anchor{-1, -1, 0, 0};
    bool left_button_held = false;
    std::optional<int32_t> left_press_x;
    KeyboardState keyboard;
    std::optional<int32_t> pending_build_type;
    ArmedCommand armed_command = ArmedCommand::none();
    int32_t command_menu_entity = 0;
    std::vector<CommandMenuItem> command_menu_items;
    std::optional<int32_t> command_menu_hover;
    std::string status_bar_text;
    int32_t status_notice_timer = 0;
    bool show_health_bars_option = false;
    int32_t opponent_difficulty = 2;
    bool cinematic_subtitles = false;
    bool voices_enabled = true;
    bool use_food_option = false;
    bool friendly_fire_option = false;
    int32_t music_selection = 0;
    std::unordered_map<int32_t, uint32_t> campaign_victories{{1, 0}, {2, 0}, {3, 0}, {4, 0}};
    MovementWorld::MissionOutcome mission_outcome = MovementWorld::MissionOutcome::Ongoing;

    EndFlags end_flags;
    std::optional<IndexedFrame> end_screen_background;
    std::optional<Palette> end_screen_palette;
    ModalGeometry objective_geometry;
    bool message_voice_played = false;
    int32_t tutorial_index = -1;
    std::unordered_map<uint32_t, std::vector<uint8_t>> screen_fonts;
    std::vector<uint8_t> painter_font;
    std::pair<int32_t, int32_t> painter_pen{0, 0};

    GameOptions game_options;
    std::unordered_map<std::string, int32_t> registry;
    std::unordered_map<std::string, std::string> registry_strings;  // REG_SZ values
    std::optional<OptionsScreen> options_handler;
    Canvas8 options_canvas{640, 480};
    std::vector<uint8_t> options_font;
    std::vector<uint8_t> options_prev_font;
    std::pair<int32_t, int32_t> options_pen{0, 0};
    std::unordered_map<uint32_t, D3GRBank> options_banks;
    bool options_quit_requested = false;

    Canvas8 hall_canvas{640, 480};
    std::vector<uint8_t> hall_font;
    std::pair<int32_t, int32_t> hall_pen{0, 0};
    std::unordered_map<uint32_t, D3GRBank> hall_banks;
    bool hall_quit_requested = false;
    std::optional<WarsavMemory> pending_hall_carry;
    std::optional<std::vector<uint8_t>> levels_archive_data;

    std::optional<CreditsScreen> credits_handler;
    std::optional<CinematicsReplayQueue> cinematics_queue;
    std::optional<TutorialSlidesScreen> tutorial_handler;
    Canvas8 extra_canvas{640, 480};
    std::vector<uint8_t> painter_entity_text;
    std::function<uint32_t()> millisecond_clock = []() { return static_cast<uint32_t>(SDL_GetTicks()); };
    bool is_tutorial_level = false;
    std::vector<uint8_t> level_bytes;

    MissionModal mission_modal = MissionModal::None;
    bool show_tips_at_startup = true;
    int32_t current_tip_index = 0;
    int32_t current_level_number = 13;
    std::optional<int32_t> modal_hover;
    std::vector<std::string> tip_lines;
    Canvas8 tip_panel{1, 1};
    std::vector<std::string> goal_lines;
    Canvas8 goal_panel{1, 1};
    int32_t goal_choice_y = 260;
    Canvas8 pause_panel{1, 1};
    std::vector<int32_t> tip_string_ids;

    static std::optional<std::filesystem::path> default_prefs_path();
    static std::filesystem::path save_directory();

    WarWindEngine(const std::filesystem::path& app_dir_in,
                  std::optional<std::filesystem::path> prefs_path_in = default_prefs_path());

    int32_t view_right() const { return keyboard.hud_visible ? 0x1e8 : 0x278; }
    std::optional<std::filesystem::path> opening_cinematic_path() const;
    const Palette& active_palette() const;
    void advance_water_palette_cycle();
    uint32_t simulation_tick_ms() const;

    // Preferences
    void load_preferences();
    void save_preferences();
    void record_campaign_victory(int32_t faction, int32_t mission);
    int32_t completed_mission_count(int32_t faction) const;
    int32_t next_uncompleted_mission(int32_t faction) const;

    // Resources & helpers
    std::vector<uint8_t> notice_bytes(uint32_t id) const;
    void draw_notices();
    std::string res0_string(int32_t id) const;
    std::vector<std::string> wrap_text(const std::string& raw, int32_t max_width, const std::vector<uint8_t>& font) const;
    Canvas8 build_stone_panel(int32_t cols, int32_t rows) const;
    void post_status_notice(const std::string& text, int32_t frames = 64);

    // Menus, campaign, mission loading
    void build_main_menu();
    void build_campaign(int32_t faction, int32_t mission);
    void build_hud_frame(int32_t faction);
    bool start_mission(int32_t level_number, bool skip_dialogs = false);
    bool start_scenario(const std::filesystem::path& path, bool skip_dialogs = false);
    void center_on_leader();
    void update_sight(bool reset_detection = true);
    void close_command_menu();
    void open_command_menu(int32_t entity);
    void show_command_ring(int32_t entity);
    void refresh_submenu_icons();
    void draw_building_action_panel(const std::vector<BuildingActionDraw>& draws);
    void draw_submenu_icon_grid(const std::optional<D3GRBank>& hud_bank);
    void draw_custom_goal_modal();
    void advance_hud_tick();
    void draw_top_hud(const std::vector<TopHUDDraw>& requests);
    void draw_submenu_border();
    void draw_original_hud_text(const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t width);
    void step_simulation();
    // One mission simulation frame (the body of step_simulation). A network
    // match calls it from the lockstep gate instead of the frame timer.
    void simulate_mission_frame();
    // Multiplayer (Classic only): sdl3/netplay_cli.cpp and sdl3/netplay_ui.cpp.
    // The session arrives after the lobby closed; netplay_idle runs the start
    // handshake, loads the map and paces the lockstep frames.
    void start_netplay(std::unique_ptr<net::Transport> transport, std::unique_ptr<net::NetSession> session);
    void stop_netplay();
    void netplay_idle();
    bool netplay_active() const { return net_session != nullptr; }
    net::NetSession* netplay_session() { return net_session.get(); }
    // The multiplayer screen (wizard, lobby); null when not available.
    std::shared_ptr<NetplayUi> net_ui;
    void collect_hall_of_heroes();
    void update_placement_preview_from_input();
    void render_frame();
    void draw_mission_view();
    std::string mission_hover_tooltip(int32_t x, int32_t y) const;
    void handle_mouse_move(int32_t x, int32_t y);
    int32_t entity_at_screen(int32_t x, int32_t y) const;
    void execute_command_menu_bit(int32_t bit);
    void draw_stance_buttons(int32_t entity, const MovementWorld& w);
    void draw_inline_inventory(int32_t entity, const MovementWorld& w);
    void draw_placement_preview(const MovementWorld& w, int32_t start_x, bool button_held);
    void draw_building_health_bar(int32_t entity, const MovementWorld& w);
    void draw_wall_line_preview(const MovementWorld& w, bool button_held);
    void draw_stance_border(int32_t entity, const MovementWorld& w);
    void jump_hud_camera(int32_t entity);
    bool handle_mouse_down(int32_t x, int32_t y, bool right);
    bool handle_mouse_up(int32_t x, int32_t y, bool right);
    bool handle_key(SDL_Keycode sym, SDL_Keymod mod = SDL_KMOD_NONE);

    // KeyboardInput
    static std::optional<int32_t> virtual_key(SDL_Keycode sym);
    static KeyModifiers key_modifiers(SDL_Keymod mod);
    void sync_keyboard_settings();
    void sync_input_state_from_core();
    void apply_input_effects(const std::vector<KeyEffect>& effects);
    void mission_key_down(SDL_Keycode sym, SDL_Keymod mod);
    void handle_key_up(SDL_Keycode sym, SDL_Keymod mod);
    void mission_right_press(int32_t x, int32_t y);
    void mission_right_release(int32_t x, int32_t y, SDL_Keymod mod);
    int32_t overlay_text_width(const std::vector<uint8_t>& text) const;
    std::vector<uint8_t> overlay_resource(uint32_t id) const;
    void draw_list_overlay();
    void minimap_drag_frame();

    // MenusAndDialogs + WARSAV
    void open_overlay(Overlay next);
    void draw_overlay_panel();
    std::optional<int32_t> overlay_hit_test(int32_t x, int32_t y) const;
    void handle_overlay_click(int32_t x, int32_t y);
    bool save_native_warsav(const std::filesystem::path& path);
    bool load_native_warsav(const std::filesystem::path& path);

    // OptionsScreensSDL
    void apply_game_options();
    void save_options_to_registry();
    void open_options(int32_t mode);
    void poll_options_request();
    void options_idle();
    bool options_mouse(int32_t x, int32_t y, bool down);
    bool options_key(SDL_Keycode sym);
    void apply_options_effects(const std::vector<OptionsEffect>& effects);
    int32_t options_measure(const OptionsDraw& op);
    void options_draw(const OptionsDraw& op);

    // EndOfMissionScreens
    const std::vector<uint8_t>& screen_font(uint32_t id);
    std::vector<uint8_t> screen_string(uint32_t id) const;
    int32_t screen_wrap6(const ScreenDraw& d);
    void screen_draw(const ScreenDraw& d);
    void draw_objective_modal();
    void draw_scenario_message_modal();
    void dismiss_scenario_message();
    void sync_core_dialog();
    int32_t end_faction() const;
    void latch_mission_end();
    void draw_end_screen();
    std::optional<std::filesystem::path> cinematic_path(const std::optional<std::string>& path) const;
    void end_screen_click();
    uint32_t campaign_victory_bits(const std::string& name) const;
    void set_campaign_victory_bits(const std::string& name, uint32_t v);

    // HallOfHeroesSDL
    void open_hall_of_heroes();
    void hall_idle();
    void hall_mouse_move(int32_t x, int32_t y);
    bool hall_mouse_down(int32_t x, int32_t y, bool right);
    bool hall_mouse_up(int32_t x, int32_t y, bool right);
    bool hall_key(SDL_Keycode sym, SDL_Keymod mod);
    void hall_render_to_canvas();
    void hall_start_next_mission();

    // ExtraScreensSDL
    void open_credits_screen(uint32_t return_handler = 0x424f00u);
    void credits_idle();
    void credits_dismiss();
    void open_cinematics_replay();
    void cinematics_idle();
    void open_tutorial_slides();
    void tutorial_idle();
    void tutorial_mouse(int32_t x, int32_t y, bool down);
    void tutorial_key(SDL_Keycode sym);

    // Mission panels and cursor
    std::string entity_display_name(int32_t id, const MovementWorld& w) const;
    int32_t entity_max_hp(int32_t id, const MovementWorld& w) const;
    void draw_command_menu();
    void draw_modal_dialog();
    void draw_cursor();

private:
    std::unique_ptr<net::Transport> net_transport;
    std::unique_ptr<net::NetSession> net_session;
    bool net_match_loaded = false;

    bool load_level_bytes(const std::vector<uint8_t>& bytes, int32_t level_number,
                          const std::optional<std::string>& custom_title, bool skip_dialogs);
    void install_world_callbacks(MovementWorld& mw);
    void rebuild_tip_modal();
    void rebuild_goal_modal(int32_t level_number, const std::optional<std::string>& custom_title = std::nullopt);
    static std::optional<int32_t> campaign_hover_frame(int32_t action);
    void draw_hud_hp_bar(int32_t x, int32_t y, int32_t max_w, int32_t h, int32_t hp, int32_t max_hp, uint8_t color = 0x4d);
    void draw_right_panel(const MovementWorld& w);
    std::optional<int32_t> modal_hit_test(int32_t x, int32_t y) const;
    bool release_submenu_action(int32_t x, int32_t y);

    const D3GRBank* options_bank(uint32_t res);
    int32_t options_wrap(const OptionsDraw& op, bool draw);
    void run_options(const std::function<std::vector<OptionsEffect>(
        OptionsScreen&, const std::function<int32_t(const OptionsDraw&)>&,
        const std::function<void(const OptionsDraw&)>&)>& body);

    const std::vector<uint8_t>* load_levels_archive_data();
    const D3GRBank* hall_bank(uint32_t res);
    std::string hall_string(uint32_t res) const;
    int32_t hall_wrap(const std::vector<uint8_t>& bytes, int32_t first, int32_t max_lines, int32_t mode,
                      int32_t x, int32_t y, int32_t line_height, int32_t width, bool draw);
    void hall_apply_draw(const HallDraw& op);
    void drain_hall_effects();

    void apply_credits(const std::vector<CreditsDraw>& draws, const std::vector<CreditsEffect>& effects);
    int32_t tutorial_wrap(uint32_t res, int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, bool draw);
    void render_tutorial_draws(const std::vector<TutorialDraw>& draws);
    void apply_tutorial_effects(const std::vector<TutorialEffect>& effects);
};

} // namespace ww2
