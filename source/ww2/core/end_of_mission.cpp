#include "end_of_mission.hpp"
#include "world.hpp"

#include <array>
#include <cstdio>

namespace ww2 {

// ===== ScreenLayout =====

std::vector<PanelTile> ScreenLayout::stone_panel(
    int32_t x, int32_t start_y, int32_t in_rows, int32_t in_cols, bool fill_only, CRand& rng) {
    rng = CRand(0x8000u);
    int32_t rows = (in_rows < 1) ? 1 : in_rows;
    int32_t cols = (in_cols < 1) ? 1 : in_cols;
    constexpr std::array<int32_t, 4> kFill{9, 10, 0x11, 0x12};
    std::vector<PanelTile> tiles;
    int32_t y = start_y;
    auto put = [&](int32_t frame, int32_t px) { tiles.push_back(PanelTile{frame, px, y}); };
    auto r4 = [&]() -> int32_t { return rng.next() & 3; };
    auto fill_row = [&]() -> int32_t {
        int32_t px = wrap_add(x, 0x10);
        for (int32_t i = 0; i < cols; ++i) {
            put(kFill[static_cast<size_t>(r4())], px);
            px = wrap_add(px, 0x10);
        }
        return cols;
    };
    if (!fill_only) {
        put(0, x);
        put(1, wrap_add(x, 0x10));
        int32_t count = 0;
        if (cols - 2 > 0) {
            count = cols - 2;
            int32_t px = wrap_add(x, 0x20);
            for (int32_t i = 0; i < count; ++i) {
                put(4 + r4(), px);
                px = wrap_add(px, 0x10);
            }
        }
        put(2, wrap_add(x, wrap_mul(count + 2, 0x10)));
        put(3, wrap_add(x, wrap_mul(count + 3, 0x10)));
    }
    if (rows >= 2) {
        y = wrap_add(y, 0x10);
        if (!fill_only) put(8, x);
        int32_t n = fill_row();
        if (!fill_only) put(0xb, wrap_add(x, wrap_mul(n + 1, 0x10)));
        if (rows - 2 > 0) {
            for (int32_t i = 0; i < rows - 2; ++i) {
                y = wrap_add(y, 0x10);
                if (!fill_only) put(0xc + r4(), x);
                int32_t m = fill_row();
                if (!fill_only) {
                    int32_t px = wrap_add(x, wrap_mul(m + 1, 0x10));
                    put(0x14 + r4(), px);
                }
            }
        }
        y = wrap_add(y, 0x10);
        if (!fill_only) put(0x10, x);
        int32_t k = fill_row();
        if (!fill_only) put(0x13, wrap_add(x, wrap_mul(k + 1, 0x10)));
    } else {
        y = wrap_add(y, 0x10);
        put(0xc + r4(), x);
        int32_t k = fill_row();
        int32_t px = wrap_add(x, wrap_mul(k + 1, 0x10));
        put(0x14 + r4(), px);
    }
    if (!fill_only) {
        y = wrap_add(y, 0x10);
        put(0x18, x);
        put(0x19, wrap_add(x, 0x10));
        int32_t count = 0;
        if (cols - 2 > 0) {
            count = cols - 2;
            int32_t px = wrap_add(x, 0x20);
            for (int32_t i = 0; i < count; ++i) {
                put(0x1c + r4(), px);
                px = wrap_add(px, 0x10);
            }
        }
        put(0x1a, wrap_add(x, wrap_mul(count + 2, 0x10)));
        put(0x1b, wrap_add(x, wrap_mul(count + 3, 0x10)));
    }
    return tiles;
}

int32_t ScreenLayout::measure(
    const std::vector<uint8_t>& s, int32_t start, int32_t count,
    const std::function<int32_t(uint8_t)>& char_width) {
    auto b = [&](int32_t i) -> uint8_t {
        return (i >= 0 && i < static_cast<int32_t>(s.size())) ? s[static_cast<size_t>(i)] : 0;
    };
    int32_t total = 0, n = count, i = start;
    if (b(i) == 0) return 0;
    while (n != 0) {
        total = wrap_add(total, char_width(b(i)));
        i += 1;
        n = wrap_sub(n, 1);
        if (b(i) == 0) break;
    }
    return total;
}

int32_t ScreenLayout::wrap(
    const std::vector<uint8_t>& s, int32_t first, int32_t max_lines, int32_t mode,
    int32_t x, int32_t start_y, int32_t line_height, int32_t width,
    const std::function<int32_t(uint8_t)>& char_width, bool& hang,
    const std::function<void(const TextDraw&)>& draw) {
    auto b = [&](int32_t i) -> uint8_t {
        return (i >= 0 && i < static_cast<int32_t>(s.size())) ? s[static_cast<size_t>(i)] : 0;
    };
    int32_t drawn = 0, idx = 0, space_w = 0, y = start_y;
    bool have = false;
    if (b(0) == 0) return 0;
    int32_t cur = 0, start = 0;
    while (true) {
        if (have) {
            uint8_t bl = b(cur);
            if (!(first > idx) && !(wrap_add(first, max_lines) < idx)) {
                int32_t n = cur - start;
                if (mode == 1) {
                    int32_t m = measure(s, start, n, char_width);
                    draw(TextDraw::cursor(wrap_add(x, wrap_sub(width, m) >> 1), y));
                    draw(TextDraw::text(start, n));
                } else if (mode == 0) {
                    draw(TextDraw::cursor(x, y));
                    draw(TextDraw::text(start, n));
                }
                y = wrap_add(y, line_height);
                drawn = wrap_add(drawn, 1);
            }
            idx = wrap_add(idx, 1);
            if (bl == 0) return drawn;
            if (cur < start) { hang = true; return drawn; }
            have = false;
            space_w = 0;
            start = cur + 1;
            if (bl == 0x20) {
                while (b(start) == 0x20) start += 1;
            }
        }
        int32_t word_w = 0, line_w = 0;
        int32_t esi = start;
        while (true) {
            line_w = wrap_add(line_w, word_w);
            word_w = space_w;
            cur = esi;
            if (b(esi) != 0x20) {
                do {
                    uint8_t c = b(esi);
                    if (c == 0 || c == 1) break;
                    esi += 1;
                    word_w = wrap_add(word_w, char_width(c));
                } while (b(esi) != 0x20);
            }
            if (wrap_add(word_w, line_w) > width) { cur -= 1; break; }
            uint8_t c = b(esi);
            if (c == 0 || c == 1 || c == 2) { cur = esi; break; }
            esi += 1;
            space_w = char_width(0x20);
        }
        have = true;
    }
}

// ===== MovementWorld EndOfMission methods =====

void MovementWorld::outcome_summary(
    int32_t x78, const std::function<int32_t(const ScreenDraw&)>& wrap6,
    const std::function<void(const ScreenDraw&)>& draw) const {
    auto local_field = [&](size_t off) -> int32_t { return player_i32(local_player, off); };
    bool won = (mission_flag_617c != 0 || mission_flag_6184 != 0);
    draw(ScreenDraw::font(won ? 0x8001036fu : 0x80010370u));
    draw(ScreenDraw::centered(0, 0x9a, 0x280, won ? 0x800003f9u : 0x800003fau));
    int32_t y = 0x9a;
    int32_t code = mission_flag_5e6c;
    if (code != 0 && mission_flag_6180 != 0) {
        uint32_t res = static_cast<uint32_t>(code) + 0x80000353u;
        int32_t n = wrap6(ScreenDraw::wrap6(0, wrap_add(x78, 0x20), 0xc2, 0x14, 0x190, res));
        y = wrap_add(wrap_mul(n, 20), 0xc2);
    }
    y = wrap_add(y, 0x14);
    std::array<std::pair<uint32_t, int32_t>, 6> stats{{
        {0x800003fbu, local_field(0x2f2)},
        {0x800003fcu, local_field(0x36a)},
        {0x800003fdu, local_field(0x36e)},
        {0x800003feu, wrap_sub(local_field(0x36a), local_field(0x36e))},
        {0x800003ffu, local_field(0x372)},
        {0x80000400u, local_field(0x362)},
    }};
    for (auto [res, val] : stats) {
        draw(ScreenDraw::cursor(wrap_add(x78, 0x20), y));
        draw(ScreenDraw::formatted(res, val));
        y = wrap_add(y, 0x14);
    }
    draw(ScreenDraw::font(0x8001036cu));
}

uint32_t MovementWorld::objective_resource() const {
    if (tutorial_mode) {
        int32_t t = tables.executable.int32(0x4c6280 + 4 * mission_index);
        return static_cast<uint32_t>(t) + 1u + 0x800004b1u;
    }
    return static_cast<uint32_t>(death_script) - 1u + 0x800004b1u;
}

ModalGeometry MovementWorld::objective_modal(
    const std::function<int32_t(const ScreenDraw&)>& wrap6,
    const std::function<void(const ScreenDraw&)>& draw) const {
    uint32_t res = objective_resource();
    draw(ScreenDraw::font(0x8001036cu));
    int32_t n = wrap6(ScreenDraw::wrap6(2, 0, 0, 0xc, 0x12c, res));
    int32_t top = wrap_sub(0xbc, wrap_mul(n, 12) / 2);
    int32_t rows = n;
    if (tutorial_mode ? (mission_index == 6) : (death_script == 0x2e || death_script == 0x2d)) {
        rows = wrap_sub(n, 3);
    }
    draw(ScreenDraw::panel(0x8005004bu, 0x7d, wrap_sub(top, 0xc), rows, 0x14));
    (void)wrap6(ScreenDraw::wrap6(0, 0x96, wrap_add(top, 0xc), 0xc, 0x12c, res));
    draw(ScreenDraw::cursor(0x106, wrap_add(wrap_add(top, wrap_mul(n, 12)), 0x1e)));
    draw(ScreenDraw::resource_text(0x800007e3u));
    draw(ScreenDraw::cursor(0x111, wrap_add(wrap_add(top, wrap_mul(n, 12)), 0x2d)));
    draw(ScreenDraw::resource_text(0x80000404u));
    draw(ScreenDraw::cursor(0x139, wrap_add(wrap_add(top, wrap_mul(n, 12)), 0x2d)));
    draw(ScreenDraw::resource_text(0x80000405u));
    return ModalGeometry{n, top};
}

int32_t MovementWorld::objective_choice(int16_t x, int16_t y, const ModalGeometry& g) {
    int32_t y0 = wrap_add(wrap_add(g.top, wrap_mul(g.lines, 12)), 0x2d);
    int32_t y1 = wrap_add(wrap_add(g.top, wrap_mul(g.lines, 12)), 0x41);
    if (static_cast<int32_t>(y) < y0 || static_cast<int32_t>(y) > y1) return 0;
    if (x >= 0x10c && x <= 0x12c) return 1;
    if (x >= 0x134 && x <= 0x154) return 2;
    return 0;
}

ModalGeometry MovementWorld::scenario_message_modal(
    int32_t e, bool& voice_played,
    const std::function<int32_t(const ScreenDraw&)>& wrap6,
    const std::function<void(const ScreenDraw&)>& draw) {
    draw(ScreenDraw::font(0x8001036cu));
    int32_t n = wrap6(ScreenDraw::wrap6_entity(2, 0, 0, 0xc, 0x12c));
    int32_t top = wrap_sub(0xbc, wrap_mul(n, 12) / 2);
    draw(ScreenDraw::panel(0x8005004bu, 0x7d, wrap_sub(top, 0xc), wrap_add(n, 1), 0x14));
    (void)wrap6(ScreenDraw::wrap6_entity(0, 0x96, wrap_add(top, 0xc), 0xc, 0x12c));
    draw(ScreenDraw::cursor(0x106, wrap_add(wrap_add(top, wrap_mul(n, 12)), 0x1e)));
    if (death_script == 0x28 && entities.int32(e, 0) == 0x66) {
        set_player_flags(local_player, player_flags(local_player) | 0x200);
    }
    if (!voice_played) {
        int32_t v = voice_index(e);
        if (v != 15) draw(ScreenDraw::sound(0x800203efu + static_cast<uint32_t>(v)));
        voice_played = true;
    }
    return ModalGeometry{n, top};
}

int32_t MovementWorld::voice_index(int32_t e) const {
    uint32_t w = static_cast<uint32_t>(entities.int32(e, 0x192));
    uint8_t c0 = static_cast<uint8_t>(w & 0xffu);
    uint8_t c1 = static_cast<uint8_t>((w >> 8) & 0xffu);
    switch (death_script) {
    case 2: return 0;
    case 5: return 1;
    case 6: return 2;
    case 10: return 3;
    case 14: return 4;
    case 19: return (c0 == 0x4e || c1 == 0x4e) ? 5 : 6;
    case 26: return 7;
    case 35: return 8;
    case 37:
        if (c0 == 0x49 || c1 == 0x49) return 9;
        return (c0 == 0x42 || c1 == 0x42) ? 10 : 11;
    case 40: return (c0 == 0x59 || c1 == 0x59) ? 12 : 15;
    case 42: return 13;
    case 44: return 14;
    default: return 15;
    }
}

void MovementWorld::record_campaign_progress(
    const std::function<uint32_t(const std::string&)>& read,
    const std::function<void(const std::string&, uint32_t)>& write) const {
    if (session_mode != 0) return;
    int32_t f = player_i32(local_player, 0x2a);
    if (f < 1 || f > 4) return;
    static const std::array<std::string, 4> kNames{
        "Sun Scenario Victories",
        "Overlord Scenario Victories",
        "Marines Scenario Victories",
        "Descendants Scenario Victories",
    };
    uint32_t bit = 1u << static_cast<uint32_t>(mission_index & 31);
    const std::string& name = kNames[static_cast<size_t>(f - 1)];
    if (mission_flag_617c != 0) {
        if (mission_index >= 13) return;
        write(name, read(name) | bit);
    } else if (mission_flag_6184 != 0) {
        std::string read_name = (f == 2) ? "Overlords Scenario Victories" : name;
        write(name, read(read_name) | bit);
    }
}

void MovementWorld::update_scenario_byte(int32_t source, int32_t e) {
    if (death_script == 0x17 && session_mode != 1) {
        if (entities.int32(source, 0x4a) == local_player && entities.int32(e, 0x4a) == local_player &&
            entities.int32(source, 0xb6) == e && type_class(e) == 3) {
            scenario_byte_8cd440 = 1;
        }
    } else {
        scenario_byte_8cd440 = 0;
    }
}

int32_t MovementWorld::type_class(int32_t e) const {
    int32_t t = entities.type(e);
    switch (entity_faction(e)) {
    case 1: {
        int32_t i = wrap_sub(t, 0xc);
        if (i < 0 || i > 0xb) return 1;
        constexpr std::array<int32_t, 12> kTbl{0, 3, 3, 3, 1, 1, 3, 3, 3, 3, 2, 2};
        return (kTbl[static_cast<size_t>(i)] == 3) ? 1 : 0;
    }
    case 2: {
        int32_t i = wrap_sub(t, 0x23);
        if (i < 0 || i > 5) return 2;
        constexpr std::array<int32_t, 6> kTbl{0, 0, 2, 2, 1, 1};
        return (kTbl[static_cast<size_t>(i)] == 2) ? 2 : 3;
    }
    case 3: case 4: return 4;
    default: return 5;
    }
}

void MovementWorld::overlord_side_change() {
    int32_t e = live_entity_head;
    while (e != 0) {
        int32_t cat = entities.category(e);
        if (entities.int32(e, 0x4a) == local_player && (cat == 1 || cat == 2) && type_class(e) == 3) {
            entities.set_int32(e, 0x4a, 2);
            entities.set_int16(e, 0x1ec, 0);
            apply_bits(e, 0x14e, 0x20, 2);
            apply_bits(e, 0x14e, 8, 2);
            apply_bits(e, 0x14e, 0x10, 2);
        }
        e = entities.int32(e, 0x96);
    }
}

int32_t MovementWorld::mission_objective_check(int32_t side, const WinCheckHooks& hooks) {
    int32_t s = death_script;
    int32_t alt = 0;
    if (s == 0xa) alt = 1;
    if (s == 0x2a) alt = 2;
    if (s == 0x2c) alt = 3;
    if (local_player == side && player_i32(side, 0x37e) == 0) {
        if (hooks.post_defeat) hooks.post_defeat(side);
        else post(side, 0x98, 0, 0);
        return 0;
    }
    auto eval = [&](int32_t addr) -> int32_t {
        if (hooks.objective) return hooks.objective(side - 1, addr);
        return evaluate_objective(side - 1, addr) ? 1 : 0;
    };
    if (session_mode == 1) {
        unported_calls.emplace_back(0x4023c2, side);
        return 0;
    }
    if (session_mode != 0 && session_mode != 2) return 0;
    if (tutorial_mode) return eval(0x4b3048 + 263 * mission_index);
    int32_t main_addr = 0x4b325c + 263 * (12 * campaign_faction + mission_index);
    if (s != 5 && s != 0xa && s != 0x2a && s != 0x2c) return eval(main_addr);
    if (eval(main_addr) != 0) return 1;
    return eval(0x4b3a90 + 263 * alt);
}

void MovementWorld::mission_win_check(int32_t frame, bool custom_scenario, const WinCheckHooks& hooks) {
    auto check = [&](int32_t side) -> int32_t {
        if (hooks.check_402260) return hooks.check_402260(side);
        return mission_objective_check(side, hooks);
    };
    if (session_mode == 0) {
        if (mission_index == -1 || custom_scenario) return;
        if (death_script == 0x17) {
            if (overlord_gate_4c5eac == 0 &&
                ((player_i32(2, 0x39a) == 0 && player_i32(3, 0x39a) == 0) || scenario_byte_8cd440 != 0)) {
                if (hooks.side_change) hooks.side_change();
                else overlord_side_change();
                overlord_gate_4c5eac = 1;
            } else if (player_i32(local_player, 0x37e) == 0) {
                if (hooks.post_defeat) hooks.post_defeat(local_player);
                else post(local_player, 0x98, 0, 0);
            }
        }
        if (frame % 160 != 0) return;
        if (death_script == 0x17) {
            if (overlord_gate_4c5eac != 0 && check(local_player) == 1) mission_flag_6184 = 1;
            return;
        }
        if (check(local_player) != 1) return;
        if (mission_index == 11 || death_script == 0xb || death_script == 0x16 ||
            death_script == 0x17 || death_script == 0x23 ||
            (death_script == 0x2c && mission_flag_4b3044 != 0)) {
            mission_flag_6184 = 1;
        } else {
            mission_flag_617c = 1;
        }
    } else if (session_mode == 2) {
        if (mission_index == -1 || frame % 160 != 0) return;
        if (check(local_player) == 1) mission_flag_6184 = 1;
        for (int32_t side = 1; side <= 4; ++side) {
            if ((player_flags(side) & 2) != 0) (void)check(side);
        }
    } else if (session_mode == 1) {
        if (frame % 160 == 0) unported_calls.emplace_back(0x46d175, local_player);
    }
}

void MovementWorld::mission_win_check(int32_t frame, bool custom_scenario) {
    mission_win_check(frame, custom_scenario, WinCheckHooks{});
}

std::optional<std::string> MovementWorld::victory_cinematic(int32_t f, int32_t m) const {
    uint8_t branch = mission_branch_4b3040;
    uint8_t flag = mission_flag_4b3044;
    std::optional<std::string> path;
    auto put = [&](const char* fmt, int32_t v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), fmt, v);
        path = std::string("VIDS\\CINE\\") + buf;
    };
    switch (f) {
    case 1:
        if (m != 4 && m != 9 && m != 10 && m != 11) put("SUN0%01d.SMK", m + 1);
        if (m == 4) put(branch == 5 ? "SUN0%01d.SMK" : "SUN0%01dA.SMK", m + 1);
        if (m == 9) put(branch == 0xb ? "SUN%02d.SMK" : "SUN%02dA.SMK", m + 1);
        if (m == 10 || m == 11) put("SUN%02d.SMK", m + 1);
        break;
    case 2:
        if (m != 1 && m != 3 && m != 6 && m != 8 && m != 11 && m != 9 && m != 10) put("OVERLO%01d.SMK", m + 1);
        if (m == 1 || m == 3 || m == 6 || m == 8) put("OVERLD0%01d.SMK", m + 1);
        if (m == 9 || m == 10) put("OVERLO%02d.SMK", m + 1);
        if (m == 11) put("OVERLD%02d.SMK", m + 1);
        break;
    case 3:
        if (m != 9 && m != 10 && m != 11) put("MARINE0%01d.SMK", m + 1);
        if (m == 9 || m == 10 || m == 11) put("MARINE%02d.SMK", m + 1);
        break;
    case 4:
        if (m != 2 && m != 5 && m != 7 && m != 9 && m != 10 && m != 11) put("DESCN0%01d.SMK", m + 1);
        if (m == 2) put("DESCN0%01dB.SMK", m + 1);
        if (m == 5) put(branch == 0x2a ? "DESCN0%01dB.SMK" : "DESCN0%01dA.SMK", m + 1);
        if (m == 7) put(flag != 0 ? "DESCN0%01dB.SMK" : "DESCN0%01dA.SMK", m + 1);
        if (m == 10) put("DESCN0%02d.SMK", m + 1);
        if (m == 9 || m == 11) put("DESCN%02d.SMK", m + 1);
        break;
    default:
        break;
    }
    return path;
}

std::optional<std::string> MovementWorld::loss_cinematic(int32_t f) {
    switch (f) {
    case 1: return "VIDS\\CINE\\SUNLOSE.SMK";
    case 2: return "VIDS\\CINE\\OVERLORD.SMK";
    case 3: return "VIDS\\CINE\\MARINELO.SMK";
    case 4: return "VIDS\\CINE\\DESCNLOS.SMK";
    default: return std::nullopt;
    }
}

MovementWorld::MissionOutcome MovementWorld::mission_outcome_flags() const {
    if (mission_flag_617c != 0 || mission_flag_6184 != 0) return MissionOutcome::Victory;
    if (mission_flag_6180 != 0) return MissionOutcome::Defeat;
    return MissionOutcome::Ongoing;
}

} // namespace ww2
