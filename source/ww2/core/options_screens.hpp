#pragma once

#include "core/executable.hpp"
#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ww2 {

struct OptionControl {
    uint16_t l = 0, t = 0, r = 0, b = 0, id = 0;
    uint32_t sound = 0;
    bool operator==(const OptionControl&) const = default;
};

struct GameOptions {
    static constexpr size_t kCount = 13;
    static constexpr uint32_t kBase = 0x4bbd50u;
    std::array<int32_t, kCount> values{};

    GameOptions() = default;
    explicit GameOptions(const Executable& exe);
    explicit GameOptions(const std::array<int32_t, kCount>& v) : values(v) {}

    int32_t& operator[](uint32_t addr) { return values[(addr - kBase) / 4u]; }
    int32_t operator[](uint32_t addr) const { return values[(addr - kBase) / 4u]; }

    int32_t sfx_on() const { return (*this)[0x4bbd50]; }
    void set_sfx_on(int32_t v) { (*this)[0x4bbd50] = v; }
    int32_t music_on() const { return (*this)[0x4bbd54]; }
    void set_music_on(int32_t v) { (*this)[0x4bbd54] = v; }
    int32_t sfx_volume() const { return (*this)[0x4bbd58]; }
    void set_sfx_volume(int32_t v) { (*this)[0x4bbd58] = v; }
    int32_t music_volume() const { return (*this)[0x4bbd5c]; }
    void set_music_volume(int32_t v) { (*this)[0x4bbd5c] = v; }
    int32_t music_track() const { return (*this)[0x4bbd60]; }
    void set_music_track(int32_t v) { (*this)[0x4bbd60] = v; }
    int32_t game_speed() const { return (*this)[0x4bbd64]; }
    void set_game_speed(int32_t v) { (*this)[0x4bbd64] = v; }
    int32_t difficulty() const { return (*this)[0x4bbd68]; }
    void set_difficulty(int32_t v) { (*this)[0x4bbd68] = v; }
    int32_t scroll_speed() const { return (*this)[0x4bbd6c]; }
    void set_scroll_speed(int32_t v) { (*this)[0x4bbd6c] = v; }
    int32_t subtitles() const { return (*this)[0x4bbd70]; }
    void set_subtitles(int32_t v) { (*this)[0x4bbd70] = v; }
    int32_t health_bars() const { return (*this)[0x4bbd74]; }
    void set_health_bars(int32_t v) { (*this)[0x4bbd74] = v; }
    int32_t voices() const { return (*this)[0x4bbd78]; }
    void set_voices(int32_t v) { (*this)[0x4bbd78] = v; }
    int32_t use_food() const { return (*this)[0x4bbd7c]; }
    void set_use_food(int32_t v) { (*this)[0x4bbd7c] = v; }
    int32_t friendly_fire() const { return (*this)[0x4bbd80]; }
    void set_friendly_fire(int32_t v) { (*this)[0x4bbd80] = v; }

    int32_t sfx_attenuation() const {
        return sfx_on() == 0 ? -10000 : wrap_mul(5, wrap_sub(wrap_mul(4, sfx_volume()), 256));
    }
    int32_t music_attenuation() const {
        return music_on() == 0 ? -10000 : wrap_mul(5, wrap_sub(wrap_mul(4, music_volume()), 256));
    }

    static const std::vector<std::pair<std::string, uint32_t>>& sound_keys();
    static const std::vector<std::pair<std::string, uint32_t>>& game_keys();
    static const std::vector<std::pair<std::string, uint32_t>>& game_read_keys();

    void load(const std::function<int32_t(const std::string&, int32_t)>& read);
    bool operator==(const GameOptions&) const = default;
};

struct OptionsDraw {
    enum class Kind {
        Font, Panel, Sprite, Cursor, Text, Prompt, Centered, Wrap6, Wrap, Sound, World, RestoreFont
    };
    Kind kind = Kind::Font;
    uint32_t res = 0;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0;
    bool flag = false;

    static OptionsDraw font(uint32_t r) { OptionsDraw o; o.kind = Kind::Font; o.res = r; return o; }
    static OptionsDraw panel(uint32_t bank, int32_t x, int32_t y, int32_t rows, int32_t cols, bool fill_only) {
        OptionsDraw o; o.kind = Kind::Panel; o.res = bank; o.a = x; o.b = y; o.c = rows; o.d = cols; o.flag = fill_only; return o;
    }
    static OptionsDraw sprite(uint32_t r, int32_t frame, int32_t x, int32_t y) {
        OptionsDraw o; o.kind = Kind::Sprite; o.res = r; o.a = frame; o.b = x; o.c = y; return o;
    }
    static OptionsDraw cursor(int32_t x, int32_t y) {
        OptionsDraw o; o.kind = Kind::Cursor; o.a = x; o.b = y; return o;
    }
    static OptionsDraw text(uint32_t r) { OptionsDraw o; o.kind = Kind::Text; o.res = r; return o; }
    static OptionsDraw prompt(uint32_t r) { OptionsDraw o; o.kind = Kind::Prompt; o.res = r; return o; }
    static OptionsDraw centered(int32_t x, int32_t y, int32_t w, uint32_t r) {
        OptionsDraw o; o.kind = Kind::Centered; o.a = x; o.b = y; o.c = w; o.res = r; return o;
    }
    static OptionsDraw wrap6(int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t r) {
        OptionsDraw o; o.kind = Kind::Wrap6; o.a = mode; o.b = x; o.c = y; o.d = lh; o.e = w; o.res = r; return o;
    }
    static OptionsDraw wrap(int32_t first, int32_t max_lines, int32_t mode, int32_t x, int32_t y, int32_t lh, int32_t w, uint32_t r) {
        OptionsDraw o; o.kind = Kind::Wrap; o.a = first; o.b = max_lines; o.c = mode; o.d = x; o.e = y; o.f = lh; o.g = w; o.res = r; return o;
    }
    static OptionsDraw sound(uint32_t r, int32_t atten) {
        OptionsDraw o; o.kind = Kind::Sound; o.res = r; o.a = atten; return o;
    }
    static OptionsDraw world() { OptionsDraw o; o.kind = Kind::World; return o; }
    static OptionsDraw restore_font() { OptionsDraw o; o.kind = Kind::RestoreFont; return o; }
};

struct OptionsEffect {
    enum class Kind {
        Sound, Music, MusicAttenuation, SfxAttenuation, SpeedTables, Subtitles, WriteSetting,
        Tips, Reseed, ReturnToGame, MainMenu, EndMission, Quit, Restart, StartCampaignMission,
        LoadGame, SaveGame, TutorialLessons, Cinematics, Credits, F9
    };
    Kind kind = Kind::Reseed;
    uint32_t res = 0;
    int32_t value = 0;
    bool flag = false;
    std::string key;

    static OptionsEffect sound(uint32_t r) { OptionsEffect e; e.kind = Kind::Sound; e.res = r; return e; }
    static OptionsEffect music(int32_t n) { OptionsEffect e; e.kind = Kind::Music; e.value = n; return e; }
    static OptionsEffect music_attenuation(int32_t v) { OptionsEffect e; e.kind = Kind::MusicAttenuation; e.value = v; return e; }
    static OptionsEffect sfx_attenuation(int32_t v) { OptionsEffect e; e.kind = Kind::SfxAttenuation; e.value = v; return e; }
    static OptionsEffect speed_tables(int32_t v) { OptionsEffect e; e.kind = Kind::SpeedTables; e.value = v; return e; }
    static OptionsEffect subtitles(bool on) { OptionsEffect e; e.kind = Kind::Subtitles; e.flag = on; return e; }
    static OptionsEffect write_setting(std::string k, int32_t v) {
        OptionsEffect e; e.kind = Kind::WriteSetting; e.key = std::move(k); e.value = v; return e;
    }
    static OptionsEffect tips(int32_t v) { OptionsEffect e; e.kind = Kind::Tips; e.value = v; return e; }
    static OptionsEffect reseed() { OptionsEffect e; e.kind = Kind::Reseed; return e; }
    static OptionsEffect return_to_game(bool palette) { OptionsEffect e; e.kind = Kind::ReturnToGame; e.flag = palette; return e; }
    static OptionsEffect main_menu(bool from_mission) { OptionsEffect e; e.kind = Kind::MainMenu; e.flag = from_mission; return e; }
    static OptionsEffect end_mission() { OptionsEffect e; e.kind = Kind::EndMission; return e; }
    static OptionsEffect quit() { OptionsEffect e; e.kind = Kind::Quit; return e; }
    static OptionsEffect restart() { OptionsEffect e; e.kind = Kind::Restart; return e; }
    static OptionsEffect start_campaign_mission() { OptionsEffect e; e.kind = Kind::StartCampaignMission; return e; }
    static OptionsEffect load_game() { OptionsEffect e; e.kind = Kind::LoadGame; return e; }
    static OptionsEffect save_game() { OptionsEffect e; e.kind = Kind::SaveGame; return e; }
    static OptionsEffect tutorial_lessons() { OptionsEffect e; e.kind = Kind::TutorialLessons; return e; }
    static OptionsEffect cinematics() { OptionsEffect e; e.kind = Kind::Cinematics; return e; }
    static OptionsEffect credits() { OptionsEffect e; e.kind = Kind::Credits; return e; }
    static OptionsEffect f9() { OptionsEffect e; e.kind = Kind::F9; return e; }
};

struct OptionsScreen {
    static constexpr uint32_t kFont36c = 0x8001036cu;
    static constexpr uint32_t kFont36d = 0x8001036du;
    static constexpr uint32_t kCampaignArt = 0x8001037cu;

    GameOptions options;
    std::array<int32_t, GameOptions::kCount> snapshot{};
    int32_t mode = 0;
    int32_t previous_mode = 0;
    int32_t sub_mode = 0;
    std::vector<OptionControl> controls;
    int32_t pressed = -1;
    int32_t hover = -1;
    int32_t hold5c = 0;
    int32_t hold_sfx = 0;
    int32_t hold_music = 0;
    int32_t hold_speed = 0;
    int32_t hold_difficulty = 0;
    int32_t hold_scroll = 0;
    uint8_t step_snapshot = 0;
    uint32_t hold_time = 0;
    uint8_t dirty = 0;
    uint32_t redraw_time = 0;
    int32_t x78 = 0x134, y74 = 0x19;
    int32_t x7c = 0x86, y80 = 0x1e;
    uint32_t bank = 0;
    uint32_t art = 0;
    int32_t confirm = 0;
    int32_t confirm_action = 0;
    uint32_t confirm_prompt = 0;
    int16_t confirm_hover = 0;
    int32_t screen_state = -1;

    uint8_t briefing_shown = 1;
    uint8_t panel_open = 0;
    uint8_t sound_panel = 0;
    uint8_t game_panel = 0;
    uint8_t quit_latch = 0;
    uint8_t load_pressed = 0;
    uint8_t scroll_up = 0;
    uint8_t scroll_up_lit = 1;
    uint8_t scroll_down = 0;
    uint8_t measure_first = 1;
    int32_t briefing_lines = 0;
    int32_t first_lines = 0;
    int32_t briefing_first = 0;
    int32_t scroll_direction = 0;
    int32_t briefing_count = 0;
    int32_t briefing_top = 0;
    int32_t pending_tutorial = -1;

    int32_t script = 0;
    int32_t tutorial_index = -1;
    int32_t tutorial_script = 0;
    bool tutorial_chain = false;
    bool use_food_row = false;
    int32_t tips = 1;
    bool sound_device = true;
    int16_t cursor_x = 0, cursor_y = 0;
    uint32_t now = 0;
    bool preview_playing = false;
    int32_t lobby_4c94d8 = 0;
    int16_t list_head_word = -1;

    explicit OptionsScreen(const GameOptions& opts) : options(opts), snapshot(opts.values) {}

    bool panel_fill_only() const { return mode == 3 && confirm == 0; }
    void add(int32_t id, int32_t l, int32_t t, int32_t r, int32_t b, uint32_t sound);
    int32_t hit(int16_t x, int16_t y) const;
    uint32_t hit_sound(int16_t x, int16_t y) const;
    void teardown() { controls.clear(); }

    void register_campaign();
    void campaign_idle(const std::function<void(const OptionsDraw&)>& draw);
    void register_campaign_game();
    void register_game();
    void register_sound();
    void register_campaign_sound();
    std::vector<OptionsEffect> setup_options_list(
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw);
    std::vector<OptionsEffect> open(
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw);
    void open_confirm(int32_t a);

    void render(const std::function<int32_t(const OptionsDraw&)>& measure,
                const std::function<void(const OptionsDraw&)>& draw);
    void update_hover();
    std::vector<OptionsEffect> press(
        int16_t x, int16_t y,
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw);
    std::vector<OptionsEffect> tick(
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw);
    std::vector<OptionsEffect> key(int32_t vk);
    std::vector<OptionsEffect> release(
        int16_t x, int16_t y,
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw);

private:
    int16_t frame_word(int32_t id) const;
    void render_campaign(const std::function<int32_t(const OptionsDraw&)>& measure,
                         const std::function<void(const OptionsDraw&)>& draw);
    int32_t render_briefing(const std::function<int32_t(const OptionsDraw&)>& measure,
                            const std::function<void(const OptionsDraw&)>& draw);
    void render_sound(const std::function<void(const OptionsDraw&)>& draw) const;
    void render_game(const std::function<void(const OptionsDraw&)>& draw) const;
    void render_goal(const std::function<int32_t(const OptionsDraw&)>& measure,
                     const std::function<void(const OptionsDraw&)>& draw) const;
    void render_tutorial_goal(const std::function<int32_t(const OptionsDraw&)>& measure,
                              const std::function<void(const OptionsDraw&)>& draw) const;
    std::vector<OptionsEffect> redraw(
        const std::function<int32_t(const OptionsDraw&)>& measure,
        const std::function<void(const OptionsDraw&)>& draw, bool do_hover = true);
    std::vector<OptionsEffect> save_keys(const std::vector<std::pair<std::string, uint32_t>>& keys) const;
    std::vector<OptionsEffect> save_game() const;
    std::vector<OptionsEffect> save_sound() const;
    std::vector<OptionsEffect> apply() const;
    std::vector<OptionsEffect> back_to_game();
    std::vector<OptionsEffect> confirm_yes();
};

} // namespace ww2
