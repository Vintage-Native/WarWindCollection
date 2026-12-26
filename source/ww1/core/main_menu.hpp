#pragma once

#include <array>
#include <initializer_list>
#include <memory>
#include <optional>
#include <functional>
#include <string>
#include <string_view>
#include "core/crt.hpp"
#include "core/effects.hpp"
#include "core/exe.hpp"
#include "core/graphics.hpp"
#include "core/mission_begin.hpp"
#include "core/text.hpp"
#include "core/unit_route.hpp"
#include "core/objectives.hpp"

namespace ww1 {

struct CaptureIO {
    virtual ~CaptureIO() = default;
    virtual bool exists(const char* name) = 0;
    virtual bool open(const char* name) = 0;
    virtual void write(std::span<const std::uint8_t> bytes) = 0;
    virtual void close() = 0;
};

// Main menu 0x468bf0 with its indexed front and back buffers.
class MainMenu {
public:
    MainMenu(const Resources&, const ExeImage&, StreamIO*, MidiIO*);
    Passage enter();
    Passage launch();  // 0x41538c through WinMain's 0x1402 message
    void attach_stream(StreamIO& stream) { display.attach_stream(stream); }
    Passage start_application();  // 0x4682e0, message 0x1402
    std::function<unsigned(const char*, unsigned)> read_setting;
    void load_settings();
    bool window_active() const { return !memory.u32(0x4c2c14, 0x415759); }
    Passage window_focus(bool active, unsigned now);
    Passage pointer(std::uint32_t packed);
    Passage input(unsigned message, unsigned argument, const std::function<void(unsigned)>& sleep,
                  std::array<bool, 4> keys = {});
    EffectsIO* effects = nullptr;
    PrimaryAudio* primary = nullptr;
    CaptureIO* capture_io = nullptr;
    struct FileDialog {
        bool save;
        std::string title, filters, directory, extension;
        std::vector<std::uint8_t> background;
    };
    std::function<std::string(const FileDialog&)> choose_file;
    // 0x486464 owns the modal wizard and player window while the menu is suspended.
    std::function<Passage(Heap&)> run_setup;
    using SaveSink = std::function<std::size_t(std::span<const std::uint8_t>)>;
    std::function<SaveSink(const std::string&)> open_save;
    std::function<std::optional<std::vector<std::uint8_t>>(const std::string&)> read_game;
    std::function<std::optional<std::vector<std::uint8_t>>()> read_credits;
    // MessageBoxA button result, 6 for Yes and 7 for No.
    std::function<unsigned(unsigned, const std::string&, const std::string&)> file_message;
    std::function<void()> load_pump;
    std::function<void(unsigned)> restore_clock;
    std::function<void()> post_close;
    std::function<bool(unsigned)> save_tips;
    static constexpr const char* sound_settings[] = {
        "Sound FX Status", "Music Status", "Sound FX Volume", "Music Volume", "Music Selection"
    };
    static constexpr const char* game_settings[] = {
        "Game Speed", "Opponent Difficulty", "Screen Scroll Speed", "Cinematic Subtitles",
        "Enemy Health Bars", "Full Screen Cinematics"
    };
    std::function<void(const char*, unsigned)> write_setting;
    std::function<unsigned()> read_tips;
    void apply_game_settings();
    std::function<unsigned()> read_victories;
    std::function<void(unsigned)> write_victories;
    enum class MovieResult { finished, skipped, quit, failed };
    // 0x411e3f resets the options after switching to the native video size.
    static constexpr unsigned movie_options(unsigned flags) {
        return (flags & 0x40) ? (flags & 0x1e00) | 0x40 : flags;
    }
    using Playback = std::function<MovieResult(std::string_view, unsigned)>;
    bool restart_pending() const { return pending_launch == Launch::restart; }
    bool scenario_pending() const { return pending_launch == Launch::scenario; }
    bool movie_pending() const { return mission_movie != 0; }
    bool movie_starts_game() const { return mission_movie == 4; }
    Passage play_mission_movie(const Playback&, const std::function<void(unsigned)>& sleep);
    Passage enter_game(std::span<const std::uint8_t> levels, unsigned now,
                       std::array<bool, 4> keys, const std::function<void()>& pump,
                       std::optional<unsigned> tips = std::nullopt);
    const Surface8& minimap() const { return map_surface; }
    Passage idle(std::uint32_t now, std::array<bool, 4> keys = {});
    const Surface8& front() const { return display.front; }
    const PaletteTable& palette() const { return display.palette; }
    const Surface8& back() const { return display.back; }
    Passage redraw_terrain() { return view_redraw(memory, display, 1); }
    void redraw_cell(int x, int y);
    const Surface8& terrain() const { return display.terrain; }
    bool in_game() const { return memory.u32(0x4b25a4, 0) == 0x41fd58; }
    bool in_briefing() const { return memory.u32(0x4b25a4, 0) == 0x46c06c; }
    bool in_credits() const { return memory.u32(0x4b25a4, 0) == 0x471d54; }
    bool in_movie_replay() const { return memory.u32(0x4b25a4, 0) == 0x47182c; }
    Memory memory;
    // Optional guest ESP at 0x45d54d via 0x4775d1 -> 0x499d0c.
    // The replay maps only observed out-of-table dwords in memory.
    unsigned profile2_search_esp = 0;
    WatcomRand rng;
    struct AiTrace {
        std::vector<std::array<unsigned, 3>> tier5_tests, candidate_tests;
        unsigned ability_actor{}, ability_mask{}, spell_cell{};
        std::array<unsigned, 5> rejected_site{};  // assignment, x, y, flags, order at 0x497915
        std::array<unsigned, 4> house_request{};  // owner, count, owner, decision
        unsigned research_mask{};
        std::array<unsigned, 5> build_command{};
        std::array<unsigned, 3> task6{};  // player, type checked, worker dispatched
        std::vector<std::array<int, 2>> staffing_cells;
        std::array<unsigned, 3> task7{};  // player, type checked, worker dispatched
        std::array<unsigned, 18> order{};
        unsigned decision{};
        std::array<unsigned, 4> nearby_scores{};
        std::array<unsigned, 2> prior_adjustments{};
        std::array<unsigned, 2> consumer{};
        std::array<unsigned, 4> follow{};
        std::vector<std::array<unsigned, 4>> ground_searches, vehicle_cells, house_lookups;
        std::vector<std::array<unsigned, 3>> selectors, training_checks, prerequisites, walks;
        std::vector<std::array<unsigned, 2>> worker_distances;
        RouteTrace solver;
        std::array<unsigned, 3> count{};
        std::vector<unsigned> cells;
        std::vector<std::array<unsigned, 2>> retry_refreshes;
        std::vector<std::uint8_t> house_edge_cells;
        std::vector<unsigned> base_cells;
        std::vector<std::array<unsigned, 4>> routes;
        std::array<unsigned, 4> base_edge_route{}, base_center_route{};  // id, start, goal, result
        std::vector<std::array<unsigned, 3>> vehicle_orders;  // 0x495a63, id, target, cell
        std::vector<std::array<unsigned, 4>> construction_checks;
    };
    struct HitStack {
        std::optional<unsigned> at_4, at_0;  // Previous contents of the two 0x492320 outputs.
    };
    void resolve_pursuit(unsigned id, unsigned target, bool distant,
                         HitStack prior = {});
    void ai_first_order(unsigned id, unsigned target, HitStack slots, AiTrace* trace);
    void ai_build_task(unsigned player, unsigned task);
    bool ai_training_available(unsigned player, unsigned mask);
    void local_spell_command(unsigned id, unsigned state, std::uint16_t cell);
    bool apply_hit(unsigned id, unsigned target, int change, bool armor = false, HitStack* stack = nullptr,
                   HitStack* response = nullptr);
    std::optional<unsigned> reveal_hidden_unit(unsigned id, HitStack* response = nullptr);
    void begin_game_frame();
    void update_sight();
    void draw_route_overlay();
    Passage evaluate_triggers();
    void step_unit(unsigned id, unsigned here, int x, int y);  // 0x42e140
    void remove_unit(unsigned id);  // 0x42bfb4
    bool release_special(unsigned slot, unsigned race, unsigned player);
    std::function<unsigned()> world_clock;
    std::function<void()> sequence_present;
    struct UnitTrace {
        std::array<unsigned, 3> first{}, nearby{};
        std::vector<std::array<unsigned, 4>> exit_actions;
        std::vector<std::array<unsigned, 3>> draw;
        std::array<unsigned, 3> on_map{};
        std::array<unsigned, 19> pursuit{};
        unsigned expired_leader{}, pause_actor{}, palette_request{};
        std::vector<std::uint8_t> first_pause_frame;
        std::array<unsigned, 3> training_sound{};
        std::array<unsigned, 3> training_row{};
        std::vector<std::array<unsigned, 2>> selection_sounds;
        std::vector<unsigned> recruits, music_requests;
        unsigned checkpoint{0x47c730};
        std::vector<std::array<unsigned, 3>> sounds, hit_rolls, responses;
        std::array<unsigned, 3> house_restart{};
        std::vector<std::array<unsigned, 6>> overlays;
        unsigned flips = 0;
        std::vector<std::array<int, 5>> route_lines;
        std::array<unsigned, 3> damage_selector{};  // calls, SI, coordinate at 0x45f46e
        std::array<unsigned, 5> script_moves{};  // count, member, x, y, command at 0x45fad4
    };
    UnitTrace* unit_trace = nullptr;
    AiTrace* ai_trace = nullptr;
    ObjectiveTrace* objective_trace = nullptr;

    void gather_order(unsigned id, unsigned t, unsigned u, unsigned command, int col, int row);
    void search_ground(unsigned id, unsigned here, unsigned ground = 1);
    void destroy_vehicle(unsigned id);
    void remember_image(unsigned id);
    void detach_pursuers(unsigned id);
    void resume_waypoints(unsigned id);
    unsigned place_vehicle(unsigned subtype, int x, int y);
    void place_vehicle_command(std::uint16_t subtype, std::uint16_t cell);
    void move_to_cell(unsigned id, unsigned state, unsigned col, unsigned row, unsigned target = 0);
    void build_menu(unsigned t);
    void transform_command(unsigned id, unsigned category, unsigned state);
    void upgrade_command(unsigned id, unsigned bit);
    void choose_player_mode(unsigned bit);
    void ability_command(unsigned id, unsigned bit);
    void research_command();
    void delivery_command(unsigned id, unsigned house, unsigned col, unsigned row);
    void transfer_unit(unsigned target, unsigned old, unsigned owner);
    void command_87(unsigned id);
    void command_sound();
    void hire_command(unsigned id, unsigned player);
    void worker_command(unsigned id, std::uint16_t subtype);
    void dismiss_command(unsigned id);
    void withdraw_command(unsigned id);
    void stop_unit_command(unsigned id);
    void trim_formation();
    void spell_key(unsigned bit);
    void leader_command(unsigned id, unsigned command);
    void leader_action(unsigned leader);
    void heal_unit_command(unsigned id);
    unsigned drop_items(unsigned id, unsigned mask);
    void start_unit_route(unsigned id, unsigned destination);
    void vehicle_pursuit(unsigned id, unsigned t, unsigned c, HitStack prior = {});
    void vehicle_attack_order(unsigned id, unsigned action, unsigned target, std::uint16_t cell);
    Passage request_vehicle_route(unsigned id, unsigned from, unsigned to, unsigned callback);
    void vehicle_move_order(unsigned id, unsigned action, unsigned target, std::uint16_t cell, bool route);
    void start_vehicle_route(unsigned id, std::initializer_list<unsigned> destinations);
    unsigned ai_special_order(unsigned id, unsigned target, AiTrace* trace);
    bool place_foundation(unsigned subtype, int x, int y, unsigned owner);
private:
    unsigned house_center(unsigned house) const;
    std::vector<std::uint8_t> game_bss;
    std::unique_ptr<LevelTables> tables;
    Surface8 map_surface;
    enum class Launch : std::uint8_t { none, restart, scenario };
    Launch pending_launch = Launch::none;
    bool capture_header_ready = false;
    Passage capture_screen();
    Passage game_tick();
    void center_camera(unsigned head);
    void portrait_camera(int x, int y, bool right);
    void level28_sequence();
    void timed_message(std::string_view message, unsigned duration);
    void resource_message(unsigned id, unsigned duration);
    void player_mode_order(unsigned value);
    Passage player_message_key(unsigned key);
    void tick_type_eight(unsigned id, unsigned t);
    Passage tick_car(unsigned id);
    Passage tick_car_three(unsigned id);
    bool release_passengers(unsigned t, unsigned c);
    void vehicle_fixed_order(unsigned t, unsigned id);
    bool move_vehicle(unsigned id, unsigned t, unsigned c);
    void stop_vehicle(unsigned id);
    void start_vehicle(unsigned id, unsigned t, unsigned u, unsigned subtype);
    void build_vehicle(unsigned id, unsigned t, unsigned u);
    void start_construction(unsigned id, unsigned t, unsigned u, unsigned here, unsigned category);
    void draw_fog();
    void draw_paused_game();
    struct HelpScreen;
    Passage help_screen(unsigned message, unsigned argument = 0);
    void store_menu_font();
    void leave_options();
    void return_to_game();
    void option_hover();
    void set_effects_volume(int volume);
    Passage finish_game_frame(unsigned now, bool minimap_outline);
    void cleanup_mission();
    void end_mission();
    Passage draw_result();
    Passage resolve_cursor();
    Passage update_entities(unsigned now);
    enum class SoundPath { outside, hidden, loop_request, one_shot };
    struct SoundResult {
        SoundPath path;
        std::optional<unsigned> ebx;
    };
    SoundResult tile_sound(int col, int row, bool loop, unsigned resource);
    void finish_cell_action(unsigned id, unsigned t, unsigned u, unsigned state);
    void extend_cell_action(unsigned id, unsigned made, unsigned state, int x, int y);
    void trigger_trap(unsigned object, unsigned target);
    void neutral_collection(unsigned id, unsigned t, unsigned u);
    void collect_funds(unsigned id, unsigned t, unsigned u);
    void return_with_collection(unsigned id, unsigned u);
    void deposit_collection(unsigned id, unsigned t, unsigned u, unsigned here);
    Passage check_neighbors(unsigned t);
    Passage owner_sound(unsigned t, unsigned resource);
    SoundResult unit_sound(unsigned t, bool loop, unsigned resource);
    unsigned check_channels(unsigned resource);
    bool effect_playing(unsigned slot);
    unsigned stop_effects(unsigned resource = 0);
    bool reclaim_effect(unsigned slot);
    struct EffectResult {
        bool played;
        std::optional<unsigned> ebx;
    };
    EffectResult play_effect(unsigned resource, bool loop, int volume);
    EffectResult play_one_shot(unsigned resource);
    void refresh_contact(unsigned id, HitStack* prior = nullptr, unsigned attacker = 0);
    void scatter_units(unsigned id, int x, int y);
    void spell_hit(unsigned caster, unsigned t, unsigned u);
    void update_spell_area(unsigned t, unsigned id);
    void remove_spell(unsigned id);
    void ai_spell_command(unsigned id, unsigned state, std::uint16_t cell);
    void cast_unit_spell(unsigned id, unsigned t, unsigned u, unsigned state, int command_cell = -1);
    bool cast_target_spell(unsigned id, unsigned t, unsigned u, unsigned row, unsigned handler, int x, int y);
    Passage tick_stationary(unsigned t, unsigned id);
    void tick_unit_death(unsigned t, unsigned id, unsigned state);
    void relocate_subtype_two(unsigned id);
    void remove_vehicle(unsigned id);
    void clear_unit_command(unsigned id);
    void select_unit(unsigned id, unsigned owner, bool replace = false, bool play = false, bool command = false);
    void construction_preview(int x, int y);
    void select_box(int sx, int sy, int x, int y);
    Passage group_key(unsigned key);
    Passage world_button(bool down, unsigned point);
    void route_click(unsigned x, unsigned y);
    void waypoint_command(unsigned id, unsigned command, unsigned first, unsigned second);
    Passage minimap_camera(int x, int y, bool held);
    void script_move(unsigned id, unsigned args);
    unsigned formation_anchor(unsigned id, unsigned x, unsigned y);
    void choose_command();
    void launch_type_eight(unsigned id, unsigned t, int x, int y);
    void script_ground_order(unsigned id, unsigned x, unsigned y, unsigned pixels,
                             std::optional<unsigned> command);
    void ability_move_command(unsigned id, std::uint16_t bit, std::uint16_t cell);
    void cancel_unit_action(unsigned id, unsigned state);
    void remove_ruin(unsigned id);
    void remove_item(unsigned target);
    void gather_item(unsigned id, unsigned t, unsigned u, int x, int y, bool cliff);
    void deliver_load(unsigned id, unsigned u, unsigned here);
    void release_attackers(unsigned id);
    void begin_death(unsigned id, bool killed);
    void pursuit_sound(unsigned id);
    bool reroute_vehicle(unsigned id, unsigned c, unsigned start, unsigned goal);
    void follow_route(unsigned id, unsigned target);
    void follow_target(unsigned t, unsigned id);
    void pickup_item(unsigned id, unsigned item);
    Passage update_unit(unsigned t, unsigned id, unsigned now);
    void leave_house(unsigned id);
    bool grant_research(unsigned owner, unsigned mask);
    bool finish_research(unsigned id);
    void finish_training(unsigned id, unsigned state);
    void worker_site_order(unsigned id);
    void ai_route_order(unsigned id, unsigned order);
    Passage opening_ai(bool minimap_outline);
    void set_clip(ClipBounds);
    void draw_hud();
    void command_overlay();
    Passage command_key(unsigned key);
    void command_hint(unsigned action);
    void upper_panel(unsigned side);
    void unit_panel(unsigned id);
    void portrait_details(unsigned id);
    Passage scroll_camera(bool horizontal, bool forward);
    void fill_rectangle(int x, int y, int width, int height, unsigned colour);
    void outline(int left, int top, int right, int bottom, unsigned colour);
    void hud_minimap();
    void activity_panel(int request);
    void show_activity_panel(bool active);
    void draw_tips();
    void tips_hint();
    Passage game_input(unsigned message, unsigned argument);
    Passage present_game(unsigned now);
    void panel_box(unsigned id, int x, int y, int rows, int columns, unsigned now);
    void game_keys(std::array<bool, 4>);
    unsigned mission_movie = 0;
    bool play_clip(const Playback&, std::string_view path, unsigned flags);
    void reset_status();
    void reset_mission_state();
    void initialize_surfaces();
    void initialize_audio(unsigned bits);
    void enter_main_screen();
    Passage acknowledge_result();
    std::array<std::uint8_t, 8> cinematic{};
    const Resources& resources;
    std::vector<std::uint8_t> globals, status;
    Heap heap;
    SoftwareBlitter blitter;
    DrawState draw;
    FrameCache cache;
    FrameSurface frames;
    TextState text;

    struct Display final : IndexedMissionScreen {
        Display(MainMenu&, StreamIO*, MidiIO*);
        Surface8 front{640, 480, std::vector<std::uint8_t>(640 * 480)};
        Surface8 back{640, 480, std::vector<std::uint8_t>(640 * 480)};
        MainMenu& menu;
        Surface8 terrain;
        PaletteTable palette;
        const Resources& resources;
        void sound(Memory&, std::uint32_t track) override;
        void set_cursor(Memory&, std::uint32_t handle) override;
        std::uint32_t blit_fast(Memory&, unsigned, unsigned, unsigned, unsigned, unsigned) override;
        std::uint32_t blt_view(Memory&) override { throw Unmapped{0x4145ec}; }
        void flip_back(Memory&) override {}
        std::uint32_t flip_front(Memory&) override;
        void set_palette(Memory&, std::uint32_t id) override;
        void draw_view(Memory&, std::uint32_t) override;
    } display;

    std::array<std::uint8_t, 43> campaign{};
    unsigned hit(unsigned packed) const;
    void leave_main_screen();
    void enter_setup();
    void idle_setup();
    Passage select_campaign(const std::function<void(unsigned)>& sleep);
    void draw_menu_frame(unsigned id);
    void draw_background();
    std::array<std::uint8_t, 0x90> option_state{};
    void enter_credits(unsigned previous);
    bool credits_at_end() const;
    void draw_credit_caption();
    void idle_credits(unsigned now);
    void advance_credits();
    std::array<std::uint8_t, 4> panel_tiles{};
    void enter_options();
    void clear_options();
    void append_option(unsigned action, unsigned x, unsigned y, unsigned right, unsigned bottom,
                       unsigned sound = 0x800201e7);
    void build_campaign_options();
    void enter_movie_replay();
    void idle_movie_replay();
    void return_to_main_menu();
    void enter_faction_text();
    void draw_faction_text(unsigned now);
    void enter_sound_options();
    void enter_game_options();
    void options_file(bool save, unsigned packed);
    void prepare_game_storage();
    Passage initialize_game_lists(unsigned now);
    struct ReportExit {};
    void report_message(unsigned level, unsigned message, unsigned label = 0, unsigned offset = 0,
                        const std::string& source = {});
    void file_dialog(bool save, unsigned mode, unsigned packed);
    void resume_briefing_mission();
    void resume_loaded_game(unsigned mode);
    void paint_pause_pages(bool hover = false);
    void repaint_screen();
    void draw_game_options(unsigned now);
    void update_speed();
    void adjust_game_setting(unsigned row, unsigned mode);
    void build_pause_options();
    std::uint8_t key_character(unsigned key) const;
    Passage briefing_key(unsigned key);
    Passage option_key(unsigned key);
    void draw_options(unsigned now);
    void draw_sound_options(unsigned now);
    void name_box(int x, int y, unsigned now);
    void draw_world_sprite(unsigned payload);
    void draw_world_list(unsigned header);
    void sprite(unsigned id, int frame, int x, int y);
    unsigned option_hit(unsigned packed, bool sound = false) const;
    void finish_confirmation();
    void option_button(bool down, unsigned packed);
    std::array<std::uint8_t, 0x178> mission_state{};
    std::array<std::uint8_t, 0x1154> roster{};
    void blank_pages();
    void clear_both_pages();
    void first_briefing(bool scenario);
    void enter_briefing();
    std::array<std::uint8_t, 4> briefing_state{};
    std::array<std::uint8_t, 4> briefing_tiles{};
    std::array<std::uint8_t, 3> separator{};
    void briefing_button(bool down, unsigned packed);
    unsigned briefing_hit(unsigned packed, bool hint) const;
    unsigned format_briefing();
    unsigned briefing_text(unsigned block, bool measure);
    void draw_briefing_page(unsigned now);
    void briefing_hint();
    void briefing_details();
    void hero_panel(bool editable, unsigned thing, unsigned unit, unsigned first, unsigned second);
    void draw_briefing_roster(unsigned now);
    void idle_briefing(unsigned now);
    void idle_options(unsigned now);
};

void return_load(Memory& m, Heap& heap, std::span<std::uint8_t> maps, MainMenu::AiTrace* trace,
                 unsigned id, unsigned from, bool cliff);
void route_from_exit(Memory& m, Heap& heap, WatcomRand& rng, std::span<std::uint8_t> maps,
                     MainMenu::AiTrace* trace, unsigned id, unsigned target);

}  // namespace ww1
