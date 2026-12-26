#include "core/format.hpp"
#include "core/hud.hpp"
#include "core/ai_block.hpp"
#include "core/main_menu.hpp"
#include "core/mission_start.hpp"
#include "core/passability.hpp"
#include "core/pass_maps.hpp"
#include "core/things.hpp"
#include "core/unit_route.hpp"
#include "core/world_draw.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace ww1 {
namespace {

// Both 0x418395 and 0x418440 move the last three records to the front
// with 0x49a800 (EAX destination, EDX source, EBX length).
void shift_messages(Memory& m) {
    for (unsigned i = 0; i < 3; ++i)
        m.w16(0x4da4e8 + 2 * i, m.u16(0x4da4ea + 2 * i, 0x49a800), 0x49a800);
    for (unsigned i = 0; i < 270; ++i)
        m.w8(0x4da378 + i, m.u8(0x4da3d2 + i, 0x49a800), 0x49a800);
}

// 0x44a6d0, AX house id, EAX race, RET.
unsigned house_race(const Memory& m, unsigned id) {
    const auto type = m.u8(0x5044a0 + 124 * id, 0x44a6de);
    if (type < 24) return type / 6;
    return type == 24 ? 0 : type == 25 ? 1 : 3;
}

unsigned gauge_width(unsigned current, unsigned maximum) {
    if (!current || !maximum) return 0;
    if (current > maximum) return std::min(maximum, 95u);
    return (95 * current + maximum / 2) / maximum;
}

// 0x42e2e4 calls 0x429998 with EAX current and EDX maximum.
unsigned health_width(const Memory& m, unsigned thing) {
    const auto t = 0x5044a0 + 124 * thing;
    const unsigned maximum = m.u16(0x4b3c39 + 32 * m.u8(t, 0x42e2f4), 0x42e2fe);
    const unsigned current = m.u16(0x4ea7b0 + 120 * m.u16(t + 2, 0x42e307), 0x42e31c);
    return gauge_width(current, maximum);
}

struct HintArea {
    int left, top, right, bottom;
    bool contains(int x, int y) const {
        return x >= left && x <= right && y >= top && y <= bottom;
    }
};

// 0x457f59..0x45858e. The initial signed x test excludes column
// 529 even though the left button at 0x45804b includes it.
unsigned panel_area(const Memory& m, int x, int y) {
    if (x <= 529) return 0;
    constexpr struct { HintArea area; unsigned code; } common[] = {
        {{531,5,627,21}, 1}, {{531,27,585,97}, 2}, {{589,26,632,99}, 15},
        {{530,103,627,108}, 3}, {{547,113,610,131}, 4}, {{531,136,627,232}, 5},
        {{529,235,571,276}, 13}, {{586,236,628,276}, 14}, {{531,281,627,297}, 6},
        {{531,302,585,372}, 7}, {{594,302,625,333}, 8}, {{594,340,625,371}, 9},
        {{531,378,627,383}, 10}, {{531,388,627,393}, 11},
    };
    for (const auto& entry : common)
        if (entry.area.contains(x, y)) return entry.code;

    if (!HintArea{531,398,625,453}.contains(x, y)) return 0;
    const auto id = m.u16(0x4b274c, 0x4581cf);
    if (id >= 2048 || m.u8(0x5044a1 + 124 * id, 0x4581ed) != 2) return 0;
    const auto race = race_of(m, id);
    if (race.unported) throw Unmapped{race.unported};
    if (race.value > 3) return 0;

    // Jump table 0x457f30, in race order. Uncovered pixels in the
    // command region use the shared fallback at 0x4582e4.
    constexpr HintArea buttons[4][5] = {
        {{535,426,564,448}, {535,401,564,420}, {593,400,621,415}, {597,418,619,434}, {593,437,623,450}},
        {{534,430,560,448}, {535,400,556,420}, {596,400,624,410}, {601,414,622,429}, {602,434,622,448}},
        {{532,428,554,450}, {539,404,560,424}, {568,400,589,421}, {595,404,616,424}, {604,429,624,449}},
        {{533,400,565,421}, {534,428,565,448}, {593,400,621,414}, {595,419,619,431}, {593,435,621,449}},
    };
    for (unsigned i = 0; i < 5; ++i)
        if (buttons[race.value][i].contains(x, y)) return 16 + i;
    return 12;
}

void clear_hint(Memory& m) {
    const auto result = reset_44_globals(m);
    if (result.unported) throw Unmapped{result.unported};
}
}  // namespace

// 0x44c9b4 returns the first flagged member, otherwise the local head.
// 0x44ca20, 0x44fe81 and 0x44ff2a consume AX. No arguments, plain RET.
unsigned command_member(Memory& m) {
    const auto head = m.u16(0x4b2640, 0x44c9b6);
    auto id = head;
    while (id) {
        const auto t = 0x5044a0 + 124 * id;
        if (m.u8(t + 16, 0x44c9cc) & 4) break;
        id = m.u16(t + 69, 0x44c9d5);
    }
    if (!id && head && m.u8(0x5044b8 + 124 * head, 0x44c9f2) == m.u8(0x4b342c, 0x44c9f9))
        id = head;
    m.w16(0x4b2640, head, 0x44ca07);
    return id;
}

static void resource_hint(Memory& m, unsigned hint, unsigned duration = 0xffff) {
    // 0x44013c, EAX string id and DX signed duration, plain RET.
    m.w32(0x4b271c, hint, 0x44013c);
    m.w16(0x4b2720, duration, 0x440141);
    m.w8(0x544016, 0, 0x440153);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x440148) | 8, 0x440159);
}

static auto take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

// 0x44c434, AX builder, DX house type, BL column, CL row, plain RET.
static unsigned validate_site(const Memory& m, unsigned builder, unsigned type, int col, int row) {
    const auto ht = 0x4b5e4c + 24 * type;
    const int right = col + m.u8(ht + 8, 0x44c634);
    const int bottom = row + m.u8(ht + 7, 0x44c606);
    bool obscured = false;
    for (int x = col; x < right; ++x) {
        for (int y = row - 1; y <= bottom; ++y) {
            const bool fog = fog_at(m, x / 2, y / 2);
            obscured |= fog;
            if (!fog && !take(passable(m, builder, x, y, 0))) return 0;
            const auto unit = take(thing_at(m, 2, x, y));
            if (!fog && unit && unit != builder) return 0;
            const auto house = take(thing_at(m, 1, x, y));
            if (!fog && house) {
                const auto t = 0x5044a0 + 124 * house;
                if (take(house_health(m, house)) != 4 || m.u8(t, 0x44c514) != type ||
                    m.u16(t + 4, 0x44c529) != col || m.u16(t + 6, 0x44c53f) != row ||
                    take(worker_on(m, house))) return 0;
            }
            const int terrain = m.u16(0x4f1f28 + 2 * (192 * y + x), 0x44c578) >> 11;
            if (terrain != 31 && terrain != 4 && terrain != 5 && terrain != 10 && terrain != 11) return 0;
        }
    }
    return obscured ? 2 : 1;
}

// 0x41b1f3. The preview is updated after drawing the previous rectangle.
void MainMenu::construction_preview(int x, int y) {
    auto& m = memory;
    const auto mode = m.u16(0x4b60ee, 0x41b1d3);
    const bool vehicle = mode == 7 || mode == 8;
    if (vehicle || mode == 9 || mode == 10 || mode == 11) {
        const int size = vehicle || mode == 9 ? 48 : 24;
        const int col = m.u8(0x5440e5, 0x41b55d) + x / 24;
        const int row = m.u8(0x5440e4, 0x41b589) + y / 24;
        m.w32(0x4c2db0, x / 24 * 24, 0x41b59c);
        m.w32(0x4c2db8, x / 24 * 24 + size, 0x41b5ae);
        m.w32(0x4c2db4, y / 24 * 24, 0x41b5bc);
        m.w32(0x4c2dbc, y / 24 * 24 + size, 0x41b5c6);
        const bool valid = vehicle ? take(footprint_open(m, mode == 7 ? -6 : -5, col, row, 0))
                         : mode == 9 ? take(bridge_site(m, col, row))
                         : mode == 11 ? take(tile_site(m, col, row))
                                      : take(passable(m, -4, col, row, 1));
        m.w16(0x544072, valid ? 77 : 10, 0x41b5e2);
        return;
    }
    if (mode != 6) throw Unmapped{0x41b1eb};
    const unsigned owner = m.u8(0x4b342c, 0x41b1f5);
    const unsigned race = m.u8(0x544122 + 257 * (owner - 1), 0x41b200);
    const unsigned kind = m.u16(0x544070, 0x41b218);
    const unsigned type = 6 * race + kind;
    const auto ht = 0x4b5e4c + 24 * type;
    resource_hint(m, m.u32(0x4b6158 + 4 * race, 0x41b238) + kind + 25, 1);
    const int width = m.u8(ht + 8, 0x41b274), height = m.u8(ht + 7, 0x41b299);
    const int cx = m.u8(0x5440e5, 0x41b269), cy = m.u8(0x5440e4, 0x41b293);
    const int col = std::clamp(cx + x / 24 - width / 2, 0, 191 - width);
    const int row = std::clamp(cy + y / 24 - height / 2 - 1, 0, 190 - height) + 1;
    m.w32(0x4c2db0, 24 * (col - cx), 0x41b36e);
    m.w32(0x4c2db8, 24 * (col + width - cx), 0x41b37d);
    m.w32(0x4c2db4, 24 * (row - cy), 0x41b391);
    m.w32(0x4c2dbc, 24 * (row + height - cy), 0x41b39b);
    const auto result = validate_site(m, m.u16(0x4b274c, 0x41b3b3), type, col, row);
    m.w16(0x544072, result == 1 ? 77 : result == 2 ? 15 : 10, 0x41b3c3);
}

// 0x4577e8, EAX thing, signed result in EAX, plain RET.
unsigned hire_cost(const Memory& m, unsigned id) {
    const auto sub = m.u8(0x5044a0 + 124 * id, 0x4577f9);
    const auto kind = m.u8(0x4b3c38 + 32 * sub, 0x457802);
    if (kind == 12) {
        // 0x4577ac, entries returning directly retain the zero in EAX.
        constexpr unsigned prices[] = {1000,1500,2000,900,0,1200,600,0,0,0,1750,1500,0,0,1000};
        return sub >= 52 && sub <= 66 ? prices[sub - 52] : 0;
    }
    const auto table = 0x4ba4b8 + 10 * m.u8(0x4b342e, 0x45781c);
    return static_cast<std::int16_t>(m.u16(table + (kind == 2 ? 0 : 2), 0x457832));
}

void MainMenu::command_hint(unsigned action) {
    auto& m = memory;
    if (action != 18) {
        const auto faction = m.u8(0x4b342e, 0x44cd65);
        resource_hint(m, m.u32(0x4b6158 + 4 * faction, 0x44cd70) + action);
        return;
    }
    // The hire label uses the list head even when another member anchors the row.
    const auto head = m.u16(0x4b2640, 0x44ccee);
    const auto t = 0x5044a0 + 124 * head;
    const auto name = 0x4ea7cb + 120 * m.u16(t + 2, 0x44ccf9);
    const auto label = [&](unsigned id) {
        const auto bytes = resources.entry(id);
        return std::string(bytes.begin(), std::find(bytes.begin(), bytes.end(), 0));
    };
    std::string unit_name;
    if (m.u8(name, 0x44cd03)) {
        for (unsigned a = name; auto c = m.u8(a, 0x44cd12); ++a) unit_name += static_cast<char>(c);
    } else unit_name = label(0x8000015a + m.u8(t, 0x44cd17));
    const FormatArg args[] = {{0, unit_name.c_str()}, {hire_cost(m, head)}};
    auto line = ww1::format(label(0x80000001), args);
    // 0x440100 copies and pads the inline buffer, then disables panel hover.
    line.resize(90, 0);
    std::copy(line.begin(), line.end(), status.begin());
    m.w16(0x4b2720, 0xffff, 0x44011d);
    m.w32(0x4b271c, 0, 0x440124);
    m.w32(0x4b2724, 0, 0x44012d);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x440115) | 8, 0x440133);
}

// 0x41ac24 -> 0x44ca14, no arguments, plain RET. Selection changes
// during the sprite walk, so an earlier button may already be lit.
void MainMenu::command_overlay() {
    auto& m = memory;
    const auto id = command_member(m);
    if (!id) return;
    const auto t = 0x5044a0 + 124 * id;
    const auto camera = m.u8(0x5440e5, 0x44ca41);
    const auto col = static_cast<std::uint8_t>(m.u8(t + 4, 0x44ca3a) - camera);
    if (col > 21) return;
    const int direction = col < 12 ? 1 : -1;
    const auto pointer_x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x413ea1));
    m.w16(0x4b616e, 0, 0x44ca6a);
    m.w16(0x4b6170, 24 * (m.u16(t + 4, 0x44ca7d) + direction - camera), 0x44ca92);
    m.w16(0x4b6172, 24 * (m.u16(t + 6, 0x44ca9b) - m.u8(0x5440e4, 0x44caa3)), 0x44caae);
    for (std::uint8_t row = 0; row < static_cast<std::int16_t>(m.u16(0x4b6168, 0x44cddc)); ++row) {
        const auto base = 0x4b60f4 + 14 * row;
        int x = static_cast<std::int16_t>(m.u16(row ? 0x4b616a : 0x4b6170, 0x44cad9));
        if (row) x -= 43 * direction;
        const auto y = static_cast<std::int16_t>(m.u16(row ? 0x4b616c : 0x4b6172, 0x44caf6) + (row ? 24 : 0));
        const auto count = m.u16(base + 8, 0x44cdc7);
        const auto mask = m.u32(base + 2, 0x44cb28);
        std::uint8_t slot = 0;
        for (std::uint8_t bit = 0; slot < count; ++bit) {
            if (!(mask & (1u << (bit & 31)))) continue;
            const auto left = static_cast<std::int16_t>(x);
            if (row == m.u16(0x4b6156, 0x44cb3a)) {
                const auto right = static_cast<std::int16_t>(left + 24);
                const bool first = !slot, last = slot + 1 == count;
                if ((left < pointer_x && pointer_x < right) ||
                    (pointer_x <= left && (direction > 0 ? first : last)) ||
                    (pointer_x >= right && (direction > 0 ? last : first)))
                    m.w16(base + 6, slot, 0x44cc3a);
            }
            const bool selected = slot == m.u16(base + 6, 0x44cc51);
            const auto group = static_cast<std::int16_t>(m.u16(base, 0x44cc7a));
            const auto action = m.u32(0x4b6190 + 4 * group, 0x44cc89) + bit;
            sprite(0x800100ca, action * 2 + selected, left - 310, y - 230);
            if (selected) {
                command_hint(action);
                m.w16(0x4b616c, y, 0x44cd98);
                m.w16(0x4b616a, x + 4 * direction, 0x44cda4);
            }
            x += 24 * direction;
            ++slot;
        }
    }
}

void update_panel_hint(Memory& m) {
    const auto x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x413ea1));
    const auto y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x413eab));
    const auto code = panel_area(m, x, y);
    const auto current = m.u32(0x4b271c, 0x45869b);
    if (!code) {
        if (current >= 0x80000146 && current <= 0x80000159) clear_hint(m);
        return;
    }
    unsigned hint = 0x80000145 + code;
    if (code == 8 || code == 9) {
        const auto id = m.u16(0x4b274c, 0x458597);
        if (id && id < 2048) {
            const auto unit = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * id, 0x4585b6);
            const auto item = m.u16(unit + (code == 8 ? 22 : 24), 0x4585c8);
            if (item) hint = 0x800003a1 + m.u8(0x5044a0 + 124 * item, 0x4585e2);
        }
    }
    m.w32(0x4b2724, 1, 0x458691);
    if (hint == current) return;
    resource_hint(m, hint);
}

// 0x416fb0, the player name, gauge, leader health and resource count.
void MainMenu::upper_panel(unsigned side) {
    auto& m = memory;
    const auto saved = draw.clip;
    set_clip({518, 639, 0, 130});
    sprite(0x800100c1 + side, 0, 0, 0);
    sprite(0x800100d3 + side, 0, 531, 27);
    if (m.u32(0x4b33f4, 0x417007) && m.u32(0x4b6e84, 0x417010) == 5)
        sprite(0x800100d7 + side, 2, 0, 0);
    if (m.u8(0x4b6d85, 0x417035)) sprite(0x800100d7 + side, 1, 0, 0);
    if (m.u8(0x4b6d84, 0x41705a)) sprite(0x800100d7 + side, 0, 0, 0);

    const unsigned player = 257 * (m.u8(0x4b342c, 0x41707e) - 1u);
    std::vector<std::uint8_t> name;
    for (unsigned a = 0x5440f8 + player; m.u8(a, 0x4170a3); ++a) name.push_back(m.u8(a, 0x4170a3));
    const TextTarget target{blitter, draw, frames, &display.back};
    draw_centred(resources, text, target, 531, 5, 96, name);
    const auto offset = m.u32(0x54412c + player, 0x4170bd) / 113;
    sprite(0x800100cb + side, 0, 448, -17 - static_cast<int>(offset));

    const auto leader = m.u16(0x544192 + player, 0x4170fa);
    auto width = health_width(m, leader);
    if (m.u16(0x4ea7b0 + 120 * m.u16(0x5044a2 + 124 * leader, 0x417132), 0x417141))
        width = std::max(width, 1u);
    if (width) {
        auto result = blit_screen(m, display, 531, 103, 4, width, 93);
        if (result.unported) throw Unmapped{result.unported};
    }
    const auto number = std::to_string(static_cast<std::int32_t>(m.u32(0x544124 + player, 0x417186)));
    draw_centred(resources, text, target, 547, 116, 62,
                 {reinterpret_cast<const std::uint8_t*>(number.data()), number.size()});
    m.w16(0x556980, text.x, 0x4171a9);
    m.w16(0x556982, text.y, 0x4171a9);
    set_clip(saved);
    m.w8(0x4b264c, m.u8(0x4b264c, 0x4171c5) & ~1, 0x4171c5);
}

// 0x42b0d4, EAX melee/ranged selector, DX thing, EAX rating, plain RET.
// The three bytes are summed before bonuses and halving. A zero base
// returns immediately even if equipment would otherwise add damage.
unsigned panel_damage_rating(const Memory& m, unsigned id, bool ranged) {
    const auto t = 0x5044a0 + 124 * id;
    const bool unit = m.u8(t + 1, 0x42b0eb) == 2;
    const auto type = m.u8(t, unit ? 0x42b114 : 0x42b208);
    const auto base = (unit ? 0x4b3c38 + 32 * type + 4 : 0x4b4804 + 28 * type + 17)
                    + (ranged ? 3 : 0);
    unsigned total = m.u8(base, unit ? 0x42b146 : 0x42b229) +
                     m.u8(base + 1, unit ? 0x42b140 : 0x42b226) +
                     m.u8(base + 2, unit ? 0x42b14c : 0x42b22b);
    if (!total) return 0;
    if (unit) {
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x42b138);
        if (m.u8(u + 35, 0x42b16b) & 1) total += 5;
        if (m.u8(0x5044a0 + 124 * m.u16(u + 22, 0x42b179), 0x42b184) == 9 ||
            m.u8(0x5044a0 + 124 * m.u16(u + 24, 0x42b18e), 0x42b19f) == 9) total += 7;
        const auto effect = m.u8(t + 27, 0x42b1b8);
        if (effect == 2) total += 10;
        if (effect == 6) total += 6;
    }
    const auto half = total / 2;
    return half < 5 ? 1 : half < 7 ? 2 : half < 10 ? 3 : half < 13 ? 4 :
           half < 16 ? 5 : half < 19 ? 6 : 7;
}

// 0x42b02c, AX thing, EAX rating, plain RET.
unsigned panel_armor_rating(const Memory& m, unsigned id) {
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x42b044);
    unsigned armor;
    if (m.u8(t + 1, 0x42b05a) == 2) {
        armor = m.u8(u + 27, 0x42b06f);
        if (m.u8(0x5044a0 + 124 * m.u16(u + 22, 0x42b06b), 0x42b07c) == 6 ||
            m.u8(0x5044a0 + 124 * m.u16(u + 24, 0x42b088), 0x42b093) == 6) armor += 2;
    } else {
        armor = m.u8(0x4b481f + 28 * m.u8(t, 0x42b0a2), 0x42b0b9);
    }
    return std::min(armor, 4u);
}

// 0x4173bc, entered with a single local unit or vehicle in focus.
void MainMenu::portrait_details(unsigned id) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    const TextTarget target{blitter, draw, frames, &display.back};
    sprite(0x800100c1 + m.u8(0x4b342e, 0x4173c7), 21, 0, 0);
    const auto line = [&](int y, unsigned resource) {
        move_to(text, 531, y);
        draw_text(resources, text, target, resources.entry(resource));
    };
    line(283, 0x8000040f);
    line(294, 0x800003c1 + panel_damage_rating(m, id, false));
    line(316, 0x80000410);
    line(327, 0x800003c1 + panel_damage_rating(m, id, true));
    line(349, 0x80000411);
    line(360, 0x800003b7 + panel_armor_rating(m, id));
    line(382, 0x80000412);
    const bool unit = m.u8(t + 1, 0x4174d9) == 2;
    const auto type = m.u8(t, unit ? 0x4174e2 : 0x4174f5);
    line(393, 0x800003c9 + m.u8((unit ? 0x4b4798 : 0x4b47df) + type,
                                 unit ? 0x4174ed : 0x417500));
    if (unit) {
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41756d);
        line(415, 0x80000413);
        line(426, 0x800003bc + m.u8(u + 30, 0x41757c));
        move_to(text, 531, 437);
        const FormatArg args[] = {{m.u16(u + 16, 0x4175c2)}};
        const auto pattern = resources.entry(0x80000414);
        const auto end = std::find(pattern.begin(), pattern.end(), 0);
        if (end == pattern.end()) throw Unmapped{0x41094c};
        const auto hp = ww1::format(std::string(pattern.begin(), end), args);
        draw_text(resources, text, target, {reinterpret_cast<const std::uint8_t*>(hp.data()), hp.size()});
    }
    m.w16(0x556980, text.x, 0x43fe3d);
    m.w16(0x556982, text.y, 0x43fd2c);
}

// 0x41762b, single selection. The caller has painted the panel
// background and installed its clip. Both gauges use 0x429998.
void MainMenu::unit_panel(unsigned id) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    if (m.u8(0x4b2658, 0x4173af)) return portrait_details(id);
    const TextTarget target{blitter, draw, frames, &display.back};
    const auto label = [&](int x, int y, int width, std::span<const std::uint8_t> name) {
        draw_centred(resources, text, target, x, y, width, name);
        m.w16(0x556980, text.x, 0x440074);
        m.w16(0x556982, text.y, 0x440074);
    };
    const auto fill = [&](int x, int y, unsigned width, unsigned height, unsigned colour) {
        const auto result = blit_screen(m, display, x, y, height, width, colour);
        if (result.unported) throw Unmapped{result.unported};
    };
    const auto kind = m.u8(t + 1, 0x417612);
    if (kind == 1) {
        // 0x417c1c. Owner zero leaves just the name on the cleared panel.
        const auto type = m.u8(t, 0x417c28);
        label(531, 284, 96, resources.entry(0x800001a9 + type));
        const auto owner = m.u8(t + 24, 0x417c41);
        if (!owner) return;
        const auto definition = 0x4b5e4c + 24 * type;
        const auto category = m.u8(definition, 0x417cd9);
        if (type >= 24 && type <= 27) {
            sprite(0x800100df, type < 26 ? type - 23 : 0, 531, 302);
        } else {
            sprite(0x800100cf + house_race(m, id), m.u8(0x4b33dd + category, 0x417ce3), 531, 302);
        }
        // 0x44a720, AX house, EAX width, RET. Only nonzero HP gets a minimum pixel.
        const auto h = 0x503f28 + 7 * m.u16(t + 2, 0x44a747);
        const auto hp = m.u16(h + 2, 0x44a75f);
        const auto width = gauge_width(hp, m.u16(definition + 1, 0x44a74e));
        if (hp) fill(531, 378, std::max(1u, width), 4, 93);
        const auto side = m.u8(0x4b342e, 0x417d67);
        sprite(0x800100c1 + side, 15, 0, 0);
        if (owner != m.u8(0x4b342c, 0x417d7f) || category != 2) return;
        // 0x417dc6..0x417e23. The two arithmetic shifts sign-extend the upper words.
        const unsigned offset = 257 * (owner - 1);
        const auto used = static_cast<std::int32_t>(m.u32(0x54418e + offset, 0x417dc6)) >> 16;
        const auto limit = static_cast<std::int32_t>(m.u32(0x4b47e2 + 2 * side, 0x417ddf)) >> 16;
        const auto total = limit * m.u8(0x544136 + offset, 0x417dd2);
        const FormatArg args[] = {{static_cast<unsigned>(total)}, {static_cast<unsigned>(used)}};
        const auto pattern = resources.entry(0x80000409);
        const auto end = std::find(pattern.begin(), pattern.end(), 0);
        if (end == pattern.end()) throw Unmapped{0x41094c};
        const auto line = ww1::format(std::string(pattern.begin(), end), args);
        const auto result = wrapped_lines(resources, text, target,
            {reinterpret_cast<const std::uint8_t*>(line.data()), line.size()}, LineMode::left,
            0, 99, 534, 400, 16, 90);
        if (result.unported) throw Unmapped{result.unported};
        m.w16(0x556980, text.x, 0x417e23);
        m.w16(0x556982, text.y, 0x417e23);
        return;
    }
    if (kind == 8) {
        const unsigned portrait = 1 - m.u8(t, 0x418033);
        label(531, 284, 96, resources.entry(0x800001cb + portrait));
        sprite(0x800100dc, portrait, 531, 302);
        const auto unit = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41807e);
        fill(531, 378, std::max(1u, gauge_width(m.u16(unit + 16, 0x41808a), 80)), 4, 93);
        return;
    }
    if (kind == 3) {
        // 0x417e2d. The vehicle name and portrait use the subtype directly.
        const auto type = m.u8(t, 0x417e39);
        label(531, 284, 96, resources.entry(0x800001c5 + type));
        if (type == 4) sprite(0x800100df, 3, 531, 302);
        else if (type == 5) sprite(0x800100dd, m.u8(0x4b33d7, 0x417e89), 531, 302);
        else sprite(0x800100db, type, 531, 302);
        // 0x43f90c, AX id, RET. Only living vehicles get a minimum pixel.
        const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0x43f933);
        const auto hp = m.u8(car + 21, 0x43f94b);
        const auto width = gauge_width(hp, m.u16(0x4b4804 + 28 * type, 0x43f93a));
        if (hp || width) fill(531, 378, std::max(1u, width), 4, 93);
        if (m.u8(t + 24, 0x417f19) == m.u8(0x4b342c, 0x417f13)) {
            // 0x417f22..0x417ffa redraws the accumulated list after each occupied seat.
            std::vector<std::uint8_t> names;
            for (unsigned seat = 0; seat < 4; ++seat) {
                const auto passenger = m.u16(car + 12 + 2 * seat, 0x417f44);
                if (!passenger) continue;
                const auto rider = 0x5044a0 + 124 * passenger;
                auto name = 0x4ea7a0 + 120 * m.u16(rider + 2, 0x417f61) + 43;
                if (m.u8(name, 0x417f71)) {
                    while (const auto ch = m.u8(name++, 0x417f9d)) names.push_back(ch);
                } else {
                    for (auto ch : resources.entry(0x8000015a + m.u8(rider, 0x417f80))) {
                        if (!ch) break;
                        names.push_back(ch);
                    }
                }
                names.push_back(1);  // 0x4b056c
                const auto result = wrapped_lines(resources, text, target, names, LineMode::left,
                                                  0, 99, 534, 400, 12, 90);
                if (result.unported) throw Unmapped{result.unported};
                m.w16(0x556980, text.x, 0x417ff5);
                m.w16(0x556982, text.y, 0x417ff5);
            }
        }
        sprite(0x800100c1 + m.u8(0x4b342e, 0x418011), 15, 0, 0);
        return;
    }
    if (kind != 2) throw Unmapped{0x41762b};
    const auto race = race_of(m, id);
    if (race.unported) throw Unmapped{race.unported};
    const bool has_race = race.value != 0xffffffffu;
    const auto sub = m.u8(t, 0x417642);
    // 0x41764f -> 0x416ee4, AX selected thing, plain RET. The
    // special portrait precedes the name and replaces the class sprite.
    if (sub >= 52 && sub <= 70) {
        constexpr unsigned portraits[] = {11, 12, 10, 11, 12, 10, 11, 12, 10, 11, 12, 10, 4, 5, 11, 13, 13, 13, 13};
        const auto sheet = sub == 64 || sub == 65 ? 0x800100df : 0x800100d3 + race.value;
        sprite(sheet, portraits[sub - 52], 531, 302);
    }
    const auto player = m.u8(0x4b342c, 0x417664);
    const bool local = player == m.u8(t + 24, 0x41766a);
    const unsigned u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x4176c9);
    const auto category = m.u8(0x4b3c38 + 32 * sub, 0x41775a);
    if (!has_race) {
        // 0x4179a5..0x417a07. The subtype indexes the name and a separate portrait table.
        label(531, 284, 96, resources.entry(0x8000015a + sub));
        sprite(0x800100dd, m.u8(0x4b33d1 + sub, 0x4179d0), 531, 302);
        sprite(0x800100c1 + m.u8(0x4b342e, 0x4179fb), 15, 0, 0);
    } else if (!local && !m.u8(0x4b2675, 0x417654)) {
        // 0x4177b0 uses the race label and portrait for foreign units.
        label(531, 284, 96, resources.entry(0x800001a5 + race.value));
        sprite(0x800100e0, race.value, 531, 302);
        sprite(0x800100c1 + m.u8(0x4b342e, 0x417807), 15, 0, 0);
    } else {
        const auto tier = unit_status(m, t, false);
        const auto side = 257 * (player - 1u);
        const unsigned name = id == m.u16(0x544192 + side, 0x41769a) ? 0x5440f8 + side : u + 43;
        if (name != u + 43 || m.u8(name, 0x4176d7)) {
            std::vector<std::uint8_t> bytes;
            for (auto a = name; m.u8(a, 0x4176b9); ++a) bytes.push_back(m.u8(a, 0x4176b9));
            label(531, 284, 96, bytes);
        } else label(531, 284, 96, resources.entry(0x8000015a + sub));
        if (sub < 52) sprite(0x800100d3 + race.value, category - 1, 531, 302);
        if (tier) label(530, 360, 56, resources.entry(0x80000426 + std::min(3u, tier - 1)));
    }
    const auto bits = m.u8(u + 35, 0x41785a);
    if (has_race) {
        sprite(0x800100e3 + race.value, 0, 0, 0);
        for (unsigned i = 0; i < 5; ++i)
            if (bits & (1 << i)) sprite(0x800100e3 + race.value, i + 1, 0, 0);
    }
    fill(531, 378, std::max(1u, health_width(m, id)), 4, 93);
    if (!local) return;
    if (category == 2 || category == 3 || sub == 57 || sub == 32 || (bits & 1))
        fill(594, 340, 31, 31, 0);
    fill(594, 302, 31, 31, 0);
    const auto maximum = m.u8(0x4b3c4a + 32 * sub, 0x417ae6);
    if (maximum) {
        const auto width = gauge_width(m.u8(u + 18, 0x42e36b), maximum);
        if (width) fill(531, 388, width, 4, 15);
    } else {
        const auto event = find_event(m, id, 28);
        if (event.unported) throw Unmapped{event.unported};
        if (event.value) {
            const unsigned remaining = m.u16(0x5425bb + 9 * event.value, 0x417b48);
            const unsigned duration = m.u16(0x5425bd + 9 * event.value, 0x417b5b);
            if (!duration) throw Unmapped{0x417b75};
            fill(531, 388, std::max(1u, (95 * remaining + duration / 2) / duration), 4, 15);
        } else sprite(0x800100c1 + m.u8(0x4b342e, 0x417ba5), 15, 0, 0);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const auto item = m.u16(u + 22 + 2 * i, 0x417bd2);
        const auto frame = m.u8(0x4b33e3 + m.u8(0x5044a0 + 124 * item, 0x417be4), 0x417bea);
        if (frame) sprite(0x800100e1, frame - 1, 594, 302 + 38 * i);
    }
}

// 0x4181b4. Every dirty panel receives two redraws.
void MainMenu::draw_hud() {
    auto& m = memory;
    const auto side = m.u8(0x4b342e, 0x416fd7);
    const auto base = 0x800100c1 + side;
    const auto saved = draw.clip;
    text.font = m.u32(0x556984, 0x43fd80);
    text.spacing = m.u8(0x556988, 0x43fd80);
    auto dirty = [&](unsigned bits) { m.w8(0x4b264c, bits, 0x41821e); };
    auto mask = [&] { return m.u8(0x4b264c, 0x418267); };
    const auto counter = m.u32(0x4b33f4, 0x4181b8);
    if (static_cast<std::int32_t>(counter) <= 0 && m.u32(0x4b6e84, 0x4181c1) == 5 &&
        !m.u16(0x4b26ca, 0x4181ca)) {
        if (rng.next() % 700 < 5) {
            const auto duration = rng.next() % 7;
            m.w32(0x4b33f4, duration, 0x4181fb);
            if (duration) dirty(mask() | 1);
        }
    } else {
        dirty(mask() | 1);
        m.w32(0x4b33f4, counter - 1, 0x418224);
    }
    for (auto a : {0x4b6d85, 0x4b6d84}) {
        if (auto n = m.u8(a, 0x41822a)) {
            dirty(mask() | 1);
            m.w8(a, n - 1, 0x41823f);
        }
    }
    for (unsigned i : {0, 2, 1, 3}) {
        const auto a = 0x4b33f8 + i;
        if (mask() & (1u << i)) m.w8(a, m.u8(a, 0x418270) + 2, 0x418270);
    }
    if (m.u8(0x4b2672, 0x4182a7) && (m.u8(0x542530, 0x4182b0) & 1)) return;
    auto pending = [&](unsigned a) {
        const auto n = m.u8(a, 0x4182bd);
        if (n) m.w8(a, n - 1, 0x4182cb);
        return n != 0;
    };
    if (pending(0x4b33f8)) upper_panel(side);
    if (pending(0x4b33fa)) {
        // 0x417280, lower panel.
        set_clip({512, 639, 278, 452});
        sprite(base, 0, 0, 0);
        const auto selection = m.u16(0x4b274c, 0x4172c6);
        if (selection == 0x801) {
            sprite(0x800100de, side, 531, 302);
            const TextTarget target{blitter, draw, frames, &display.back};
            draw_centred(resources, text, target, 531, 284, 96, resources.entry(0x800001a1 + side));
            m.w16(0x556980, text.x, 0x440034);
            m.w16(0x556982, text.y, 0x440034);
            for (int frame : {14, 15}) sprite(base, frame, 0, 0);
        } else if (selection) unit_panel(selection);
        else for (int frame : {10, 14, 15}) sprite(base, frame, 0, 0);
        set_clip(saved);
        dirty(mask() & ~4);
    }
    if (pending(0x4b33f9)) {
        // 0x4180fc restores the clip before drawing the two indicators.
        set_clip({518, 639, 131, 277});
        sprite(base, 0, 0, 0);
        set_clip(saved);
        if (m.u32(0x5568a0, 0x456ea4)) sprite(base, 19, 0, 0);
        if (m.u32(0x5440f0, 0x456eac)) sprite(base, 17, 0, 0);
        dirty(mask() & ~2);
    }
    if (pending(0x4b33fb)) {
        dirty(mask() & ~8);
        sprite(base, 1, 0, 0);
        const auto duration = static_cast<std::int16_t>(m.u16(0x4b2720, 0x417202));
        if (duration) {
            const TextTarget target{blitter, draw, frames, &display.back};
            move_to(text, 30, 460);
            const auto hint = m.u32(0x4b271c, 0x41721b);
            if (hint) draw_text(resources, text, target, resources.entry(hint));
            else draw_text(resources, text, target, status);
            m.w16(0x556980, text.x, 0x43fe3d);
            m.w16(0x556982, text.y, 0x43fd2c);
            if (duration > 0) {
                m.w16(0x4b2720, duration - 1, 0x417247);
                if (duration == 1) clear_hint(m);
            }
        }
    }
    // 0x41833b resolves the next message after drawing the pending strip.
    if (!m.u32(0x4b2644, 0x418320) && !m.u32(0x4b2648, 0x418329) && m.u32(0x4b2724, 0x418332) == 1)
        update_panel_hint(m);
    int y = 15;
    for (unsigned i = 0; i < 4;) {
        const auto timer = 0x4da4e8 + 2 * i;
        const auto duration = m.u16(timer, 0x41834e);
        if (duration) {
            std::array<std::uint8_t, 90> line{};
            for (unsigned j = 0; j < line.size(); ++j)
                line[j] = m.u8(0x4da378 + 90 * i + j, 0x41836c);
            move_to(text, 30, y);
            draw_text(resources, text, {blitter, draw, frames, &display.back}, line);
            m.w16(0x556980, text.x, 0x43fe3d);
            m.w16(0x556982, text.y, 0x43fd2c);
            y += 20;
            m.w16(timer, duration - 1, 0x41837d);
            if (duration == 1) {
                shift_messages(m);
                m.w16(0x4da4ee, 0, 0x4183b3);
                m.w8(0x4da486, 0, 0x4183ba);
                continue;  // 0x4183a9 retries this index at the next baseline.
            }
        }
        ++i;
    }
}

void MainMenu::resource_message(unsigned id, unsigned duration) {
    const auto bytes = resources.entry(id);
    const auto end = std::find(bytes.begin(), bytes.end(), 0);
    if (end == bytes.end()) throw Unmapped{0x41094c};
    timed_message(std::string(bytes.begin(), end), duration);
}

// 0x4183cc takes EAX string, EDX duration and returns plain.
void MainMenu::timed_message(std::string_view message, unsigned duration) {
    auto& m = memory;
    unsigned slot = 0;
    while (slot < 4 && m.u8(0x4da378 + 90 * slot, 0x418421)) ++slot;
    if (slot == 4) {
        shift_messages(m);
        slot = 3;
    }
    m.w16(0x4da4e8 + 2 * slot, duration, 0x4183f2);
    const auto dest = 0x4da378 + 90 * slot;
    for (unsigned i = 0; i < message.size(); ++i) m.w8(dest + i, message[i], 0x4183fd);
    m.w8(dest + message.size(), 0, 0x4183fd);
}

// 0x47b1c8 takes a zero-based player slot in EAX. 0x47b094
// has no arguments and lists two eligible players per message.
Passage MainMenu::player_message_key(unsigned key) {
    auto& m = memory;
    if (m.u8(0x5440da, 0x41f1b5)) return {0, 0x41f2a8};
    if (!m.u8(0x4b276c, 0x47b395)) {
        if (key == 0x70) {
            // 0x47b382 sends order 122. The local handler at 0x48aeed
            // uses CX before the per-actor flag writes at 0x48a7ad.
            if (!m.u32(0x4ba4b4, 0x48a69d)) return {0, 0x489144};
            m.w8(0x4b265f, m.u8(0x4b342c, 0x47b35d), 0x48aef2);
            if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
            return {1, 0};
        }
        // 0x47b395 leaves DL zero on F2..F8. F9..F12 send the
        // zero-based slot in CX only with the command row closed.
        const bool send = key >= 0x78 && !m.u16(0x4b6168, 0x44fea9);
        if (send) player_mode_order(key - 0x78);
        if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
        return {send ? 1u : 0u, 0};
    }
    const unsigned local = m.u8(0x4b342c, 0x47b1d6) - 1;
    const auto eligible = [&](unsigned i) {
        return i != local && (m.u8(0x544194 + 257 * i, 0x47b0c7) & 4);
    };
    bool list = key == 0x70;
    if (!list) {
        const auto slot = key - 0x71;
        if (slot < 8 && eligible(slot)) {
            const auto a = 0x544194 + 257 * slot;
            m.w8(a, m.u8(a, 0x47b1e8) ^ 128, 0x47b1f8);
            list = true;
        } else if (slot == 8 || slot == 9) {
            for (unsigned i = 0; i < 8; ++i) {
                if (!eligible(i)) continue;
                const auto a = 0x544194 + 257 * i;
                const auto flags = m.u8(a, 0x47b246);
                m.w8(a, slot == 8 ? flags | 128 : flags & 127, slot == 8 ? 0x47b222 : 0x47b263);
            }
            list = true;
        }
    }
    if (list) {
        const auto read = [&](unsigned a) {
            std::string s;
            for (; auto c = m.u8(a, 0x47b147); ++a) s += static_cast<char>(c);
            return s;
        };
        std::string line;
        for (unsigned i = 0; i < 8; ++i) {
            if (!eligible(i)) continue;
            const bool second = !line.empty();
            if (second) line += read(0x4b1868);
            const auto name = read(0x5440f8 + 257 * i);
            const auto label = resources.entry((m.u8(0x544194 + 257 * i, 0x47b11c) & 128) ? 0x80000284 : 0x80000283);
            const auto end = std::find(label.begin(), label.end(), 0);
            if (end == label.end()) return {0, 0x41094c};
            const std::string status_text(label.begin(), end);
            const FormatArg args[] = {{0, name.c_str()}, {0, status_text.c_str()}, {i + 2}};
            line += ww1::format(read(0x4b186c), args);
            if (second) {
                timed_message(line, 160);
                line.clear();
            }
        }
        if (!line.empty()) timed_message(line, 160);
    }
    if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
    return {key == 0x70 ? 1u : 0u, 0};
}

// 0x4184c8. The camera outline always lies inside the full screen clip.
void MainMenu::hud_minimap() {
    auto& m = memory;
    const auto copy = blit(blitter, draw, map_surface, {0, 0, 96, 96}, &display.back, {530, 136, 626, 232}, 0, false);
    if (copy.unported) throw Unmapped{copy.unported};
    if (!m.u32(0x4b2648, 0x418526)) draw_world_list(0x5424a4);
    const int x = m.u8(0x5440e3, 0x41853b), y = m.u8(0x5440e2, 0x418556);
    const int left = std::max(530, x + 529), right = std::min(625, x + 541);
    const int top = std::max(136, y + 135), bottom = std::min(231, y + 146);
    outline(left, top, right, bottom, 77);
}

// 0x414888, six stack dwords, RET 24. Both callers use thickness one.
void MainMenu::outline(int left, int top, int right, int bottom, unsigned colour) {
    if (left == right || top == bottom) return;
    if (left > right) std::swap(left, right);
    if (top > bottom) std::swap(top, bottom);
    const auto& c = draw.clip;
    if (bottom < c.y_min || top > c.y_max || right < c.x_min || left > c.x_max) return;
    const auto edge = [&](int x, int y, int width, int height) {
        fill_rectangle(x, y, width, height, colour);
    };
    if (top >= c.y_min) edge(left, top, right - left, 1);
    if (right <= c.x_max) edge(right, top, 1, bottom - top);
    if (bottom <= c.y_max) edge(left, bottom, right - left + 1, 1);
    if (left >= c.x_min) edge(left, top, 1, bottom - top);
}

// 0x48d9c0, drawn after the HUD and minimap on a tips frame.
void MainMenu::draw_tips() {
    auto& m = memory;
    const unsigned side = m.u8(0x4b342e, 0x48d9c5);
    const auto font = [&](unsigned id) {
        set_font(resources, text, id);
        m.w32(0x556984, text.font, 0x43fcfc);
        m.w8(0x556988, text.spacing, 0x43fcfc);
    };
    font(0x800100e7 + 4 * side);
    panel_box(0x800100c5 + side, 110, 100, 11, 17, m.u32(0x4c29ec, 0x410988));
    const auto buttons = 0x8004000a + side;
    sprite(buttons, 6, 133, 220);
    const TextTarget target{blitter, draw, frames, &display.back};
    move_to(text, 178, 199);
    draw_text(resources, text, target, resources.entry(0x8000042e));
    sprite(buttons, (m.u32(0x4ba520, 0x48da40) ^ 1) + 4, 153, 195);
    if (m.u32(0x4ba518, 0x48da5d)) sprite(buttons, 7, 133, 220);
    if (m.u32(0x4ba51c, 0x48da88)) sprite(buttons, 8, 133, 220);
    const auto tip = resources.entry(0x8000053f + m.u32(0x4ba514, 0x48dab3));
    const auto result = wrapped_lines(resources, text, target, tip, LineMode::left, 0, 99, 133, 123, 15, 249);
    if (result.unported) throw Unmapped{result.unported};
    m.w16(0x556980, text.x, 0x48dad9);
    m.w16(0x556982, text.y, 0x48dad9);
    font(0x800100e9 + 4 * side);

    tips_hint();
}

// 0x48dd4c runs at both 0x48daf2 (paint) and 0x41af1a (presentation).
void MainMenu::tips_hint() {
    auto& m = memory;
    const auto x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x413ea1));
    const auto y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x413eab));
    const auto hint = y < 230 || y > 277 ? 0u : x >= 145 && x <= 198 ? 0x8000042du
                                             : x >= 321 && x <= 374 ? 0x80000430u : 0u;
    if (hint) {
        const auto label = resources.entry(hint);
        bool end = false;
        for (unsigned i = 0; i < 90; ++i) {
            end = end || i >= label.size() || label[i] == 0;
            m.w8(0x544016 + i, end ? 0 : label[i], 0x440110);
        }
        m.w16(0x4b2720, 960, 0x44011d);
        m.w32(0x4b271c, 0, 0x440124);
        m.w32(0x4b2724, 0, 0x44012d);
    } else {
        m.w32(0x4b271c, 0, 0x44013c);
        m.w16(0x4b2720, 0, 0x440141);
        m.w8(0x544016, 0, 0x440153);
    }
    m.w8(0x4b264c, m.u8(0x4b264c, 0x440148) | 8, 0x440159);
}

// 0x41fd58 dispatches EBX (packed mouse coordinates) in EAX on press
// and EDX on release. 0x41db1c forwards the release coordinates in EAX.
// 0x41be20, EAX points to the packed release coordinates, plain RET.
void MainMenu::select_box(int sx, int sy, int x, int y) {
    auto& m = memory;
    const int col = m.u8(0x5440e5, 0x41be56), row = m.u8(0x5440e4, 0x41beb3);
    // Only the lower x bound uses the clamped endpoint.
    const int left = col + std::min(sx / 24, std::min(x, 517) / 24);
    const int right = col + std::max(sx / 24, x / 24);
    const int top = row + std::min(sy / 24, y / 24);
    const int bottom = row + std::max(sy / 24, y / 24);
    m.w16(0x4b60ee, 1, 0x41bf47);
    m.w16(0x4b6168, 0, 0x44fed7);
    if (!m.u8(0x4b276e, 0x41bf55)) {
        for (auto n = m.u16(0x4b2640, 0x41bf60); n;) {
            const auto next = m.u16(0x5044e5 + 124 * n, 0x41bf73);
            if (m.u8(0x5044a1 + 124 * n, 0x41bf87) != 2) throw Unmapped{0x41cb5c};
            clear_unit_command(n);
            n = next;
        }
    }
    const auto local = m.u8(0x4b342c, 0x41bfdd);
    for (int i = left; i <= right; ++i) {
        for (int j = top; j <= bottom; ++j) {
            unsigned id = m.u16(0x4f1f28 + j * 384 + i * 2, 0x41bfba) & 0x7ff;
            while (id) {
                const auto t = 0x5044a0 + 124 * id;
                if (m.u8(t + 27, 0x41bfd4) != 1 || m.u8(t + 38, 0x41bfe3) == local) {
                    const auto kind = m.u8(t + 1, 0x41bffc);
                    if ((kind == 2 || kind == 3) && !(m.u8(t + 16, 0x41c00c) & 1) &&
                        m.u8(t + 24, 0x41c01b) == local)
                        select_unit(id, local);
                }
                id = m.u16(t + 14, 0x41c041);
            }
        }
    }
    m.w32(0x4b33cc, 0xffffffff, 0x41c097);
    if (m.u32(0x4b2704, 0x41c091)) {
        resource_hint(m, 0, 0);
        play_one_shot(m.u32(0x4b2704, 0x41c0db));
        m.w32(0x4b2704, 0, 0x41c0ee);
    }
}

// 0x41eb00 takes the packed press in EAX. 0x41db1c takes button
// flags in EAX and the packed release in EDX. Both return plain.
Passage MainMenu::world_button(bool down, unsigned point) {
    auto& m = memory;
    const int x = static_cast<std::int16_t>(point), y = static_cast<std::int16_t>(point >> 16);
    const auto mode = static_cast<std::int16_t>(m.u16(0x4b60ee, 0x41eb59));
    if (down) {
        m.w32(0x4b33cc, 0xffffffff, 0x41eb30);
        for (unsigned i = 0; i < 16; i += 4) m.w32(0x4c2db0 + i, 0, 0x41eb43);
        if (!m.u32(0x4b2644, 0x41eb4c) && mode <= 1) {
            if (y >= 237 && y <= 275 && ((x >= 531 && x <= 569) || (x >= 588 && x <= 626))) {
                show_activity_panel(x <= 569);
                return {1, 0};
            }
            m.w32(0x4b33cc, point, 0x41ec69);
        }
        return {1, 0};
    }
    if (m.u32(0x4b2644, 0x41db81)) {
        m.w32(0x4b2644, 0, 0x41db98);
        m.w8(0x4b264c, m.u8(0x4b264c, 0x41db8a) | 2, 0x41db9e);
        return {1, 0};
    }
    if (mode == 2) {
        choose_command();
        return {1, 0};
    }
    const int sx = static_cast<std::int16_t>(m.u16(0x4b33cc, 0x41dbce));
    const int sy = static_cast<std::int16_t>(m.u16(0x4b33ce, 0x41dc0e));
    if (sx >= 0 && (std::abs(x - sx) > 16 || std::abs(y - sy) > 16)) {
        select_box(sx, sy, x, y);
        return {1, 0};
    }
    m.w32(0x4b33cc, 0xffffffff, 0x41dc55);
    if (x > 517 && !(x >= 530 && x <= 626 && y >= 136 && y <= 232)) {
        portrait_camera(x, y, false);
        return {1, 0};
    }
    // 0x41dfae and 0x41eaba issue command 145 before replacing a unit order.
    // 0x48a684 takes EAX local mode, DX id, BX command, CX and stack zero, RET 4.
    const auto cancel_order = [&](unsigned t, unsigned u, unsigned caller) -> unsigned {
        if (!m.u32(0x4ba4b4, caller)) return 0x489144;
        m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
        m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
        m.w32(u + 97, 0, 0x48af59);
        return 0;
    };
    if (mode >= 5) {
        const unsigned command = m.u16(0x4b60ec, 0x41dcd1);
        if (command == 0x55) {
            const auto id = m.u16(0x4b274c, 0x41dce1);
            const auto t = 0x5044a0 + 124 * id;
            const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41dcf8);
            const auto state = m.u8(u + 21, 0x41dd09);
            if (state == 2 || state == 3) return {1, 0};
            const int ox = static_cast<std::int16_t>(m.u16(t + 4, 0x41dd26));
            const int oy = static_cast<std::int16_t>(m.u16(t + 6, 0x41dd26));
            const int dx = (x > 517 ? 2 * (x - 530) : x / 24 + m.u8(0x5440e5, 0x41db3e)) - ox;
            const int dy = (x > 517 ? 2 * (y - 136) : y / 24 + m.u8(0x5440e4, 0x41db59)) - oy;
            const int distance = std::max(std::abs(dx), std::abs(dy));
            const int col = ox + clipped_delta(dx, distance, 15);
            const int row = oy + clipped_delta(dy, distance, 15);
            if (take(passable(m, -1, col, row, 0)) && !take(thing_at(m, 1, col, row))) {
                // 0x48a684, BX 85, CX zero, stacked 16-bit cell, RET 4.
                const auto cell = static_cast<std::uint16_t>(192 * row + col);
                if (!m.u32(0x4ba4b4, 0x41ddad)) return {0, 0x489144};
                m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
                if (m.u8(t + 1, 0x48a7ad) != 2) return {0, 0x48d1b6};
                m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
                if (!(m.u8(t + 18, 0x48a820) & 32)) {
                    const unsigned dest = (cell % 192) | ((cell / 192) << 16);
                    const auto node = take(calloc_41056c(m, heap, 12));
                    m.w32(node, dest, 0x48b933);
                    replace_route(m, heap, u, node);
                    take(set_unit_state(m, id, 85));
                    take(start_unit_move(m, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), id));
                    m.w32(u + 84, dest, 0x48b981);
                }
                m.w8(t + 37, 0, 0x41ddd7);
            }
            m.w16(0x4b60ec, 0, 0x41dd6b);
            m.w16(0x4b60ee, 1, 0x41dd71);
            m.w16(0x4b6168, 0, 0x44fed7);
            return {1, 0};
        }
        const unsigned head = m.u16(0x4b2640, 0x41ddf4);
        // 0x41de1f issues command 87 before testing the preview color.
        for (auto n = head; n; n = m.u16(0x5044e5 + 124 * n, 0x41de2c))
            if (m.u8(0x5044b0 + 124 * n, 0x41de08) & 4) command_87(n);
        // Release tests the last preview color, even if the pointer moved.
        if (m.u32(0x4b2748, 0x41de38) && m.u16(0x544072, 0x41de41) == 10) {
            m.w16(0x4b60ee, 1, 0x41de52);
            m.w16(0x4b6168, 0, 0x44fed7);
            m.w32(0x4b2748, 0, 0x41de5e);
            if (auto p = resume_notice(m, &display); p.unported) return p;
            return {1, 0};
        }
        int col = x > 517 ? 2 * (x - 530) : x / 24 + m.u8(0x5440e5, 0x41db3e);
        int row = x > 517 ? 2 * (y - 136) : y / 24 + m.u8(0x5440e4, 0x41db59);
        if (mode == 6) {
            if (command < 11 || command > 16) return {0, 0x41dfdf};
            const unsigned owner = m.u8(0x4b342c, 0x41de87);
            const unsigned race = m.u8(0x544122 + 257 * (owner - 1), 0x41de98);
            const unsigned type = 6 * race + m.u16(0x544070, 0x41deac);
            const auto ht = 0x4b5e4c + 24 * type;
            const int w = m.u8(ht + 8, 0x41dec9) / 2, h = m.u8(ht + 7, 0x41df18) / 2;
            col = std::clamp(col, w, 191 - w);
            row = std::clamp(row, h + 1, 190 - h);
        } else if (!(mode == 5 && (command <= 1 || command == 7 || command == 17 || command == 18 || command == 49 || command == 107 ||
                      (command >= 50 && command < 70))) && (command < 70 || command > 80)) return {0, 0x41df6a};
        for (auto n = head; n; n = m.u16(0x5044e5 + 124 * n, 0x41dfb6)) {
            const auto t = 0x5044a0 + 124 * n;
            if (m.u8(t + 1, 0x41df7a) != 2) continue;
            const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41df83);
            if (m.u32(u + 97, 0x41df92)) {
                if (auto stop = cancel_order(t, u, 0x41dfa2)) return {0, stop};
            }
        }
        if (!head) return {0, 0x41dfdf};
        script_ground_order(head, col, row, point, command);
        play_one_shot(order_voice(m, true));
        m.w16(0x4b60ee, 1, 0x41e22e);
        m.w16(0x4b6168, 0, 0x44fed7);
        if (m.u32(0x4b2748, 0x41e23c) == 1) {
            m.w32(0x4b2748, 0, 0x41e247);
            if (auto p = resume_notice(m, &display); p.unported) return p;
            m.w8(0x4c2d57, 0, 0x41403e);
        }
        m.w16(0x4b60ec, 0, 0x41e25e);
        return {1, 0};
    }
    auto id = sprite_at(m, x, y);
    if (m.u8(0x5440e0, 0x41e27f) || m.u8(0x4b276d, 0x41e288)) id = 0;
    const auto local = m.u8(0x4b342c, 0x41e2c2);
    const auto focus = m.u16(0x4b274c, 0x41e659);
    if (id) {
        const auto t = 0x5044a0 + 124 * id;
        const auto owner = m.u8(t + 24, 0x41e2c8);
        const auto kind = m.u8(t + 1, 0x41e2e3);
        if (unit_status(m, t, true) != 4 || owner == local) {
            // 0x41ccdc, AX thing, EDX tile and EBX replace flag, plain RET.
            const auto select = [&](unsigned caller) {
                // 0x41cd53 routes even locally owned kind 8 through the
                // empty-focus check and forces replacement regardless of Shift.
                const bool single = owner != local || kind == 8;
                if (single && focus) return false;
                const bool replace = single || !m.u8(0x4b276e, caller);
                if (!replace && (m.u8(t + 16, 0x41cdd2) & 1)) clear_unit_command(id);
                else select_unit(id, local, replace, true);
                return true;
            };
            if (kind == 1 && (!focus || (focus < 2048 &&
                m.u8(0x5044a1 + 124 * focus, 0x41e561) == 1 &&
                m.u8(0x5044b8 + 124 * focus, 0x41e574) == local))) {
                // 0x41e4c7 and 0x41e58e always replace an existing house selection.
                select_unit(id, local, true, true);
                const auto selected = m.u16(0x4b274c, 0x41e4ce);
                if (focus || m.u8(0x5044b8 + 124 * selected, 0x41e4e2) == local) {
                    const auto type = m.u8(t, 0x41e4f1);
                    const auto category = m.u8(0x4b5e4c + 24 * type, 0x41e503);
                    const auto hint = category == 6 ? 0x8000040a + type :
                        m.u32(0x4b6158 + 4 * house_race(m, id), 0x41e51b) + 25 + category;
                    resource_hint(m, hint, 480);
                }
                if (selected < 2048 && (owner == 9 || owner == 10)) resource_hint(m, 0x800003b6, 160);
                return {1, 0};
            }
            if (kind == 3) {
                const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0x41e3d2);
                const bool full = m.u16(car + 12, 0x41e3f6) && m.u16(car + 14, 0x41e3fd) &&
                                  m.u16(car + 16, 0x41e404) && m.u16(car + 18, 0x41e40b);
                if (!focus || full || (focus < 2048 && m.u8(0x5044a1 + 124 * focus, 0x41e452) == 3)) {
                    if (select(0x41e412)) return {1, 0};
                }
            }
            if (kind == 8 && select(0x41e482)) {
                if (m.u16(0x4b274c, 0x41e5e9) < 2048 && (owner == 9 || owner == 10))
                    resource_hint(m, 0x800003b6, 160);
                return {1, 0};
            }
            if (kind == 2) {
                const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41e302);
                const auto state = m.u8(u + 21, 0x41e313);
                if (state != 2 && state != 3 && !(m.u8(u + 37, 0x41e32b) & 1)) {
                    if (select(0x41e338)) {
                        if (m.u16(0x4b274c, 0x41e353) <= 2048 && owner == local) {
                            const unsigned category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x41e376), 0x41e37f);
                            const auto base = m.u32(0x4b2754 + 4 * m.u8(0x4b342e, 0x41e392), 0x41e397);
                            resource_hint(m, base + (category > 10 ? 10 : category - 1), 160);
                        }
                        if ((owner == 9 || owner == 10) &&
                            m.u8(0x4b3c38 + 32 * m.u8(t, 0x41e62b), 0x41e639) != 1)
                            resource_hint(m, 0x800003b6, 160);
                        return {1, 0};
                    }
                }
            }
        }
    }
    const auto head = m.u16(0x4b2640, 0x41ea7b);
    const auto t = 0x5044a0 + 124 * focus;
    const auto kind = focus > 2048 ? 0 : m.u8(t + 1, 0x41e677);
    if (focus > 2048 || ((kind == 2 || kind == 3 || kind == 8) && m.u8(t + 24, 0x41e69c) == local)) {
        const int col = x > 517 ? 2 * (x - 530) : x / 24 + m.u8(0x5440e5, 0x41db3e);
        const int row = x > 517 ? 2 * (y - 136) : y / 24 + m.u8(0x5440e4, 0x41db59);
        if (m.u8(0x4b276d, 0x41e6ba) || m.u8(0x5440e0, 0x41e6c7)) {
            route_click(col, row);
            return {1, 0};
        }
        // The two acknowledgement branches alternate even with effects disabled.
        play_one_shot(order_voice(m, false));
        if (!head || (focus <= 2048 && head != focus)) return {0, 0x41ea86};
        for (auto n = head; n; n = m.u16(0x5044e5 + 124 * n, 0x41eac2)) {
            const auto member = 0x5044a0 + 124 * n;
            if (m.u8(member + 1, 0x41ea89) != 2) continue;
            const auto u = 0x4ea7a0 + 120 * m.u16(member + 2, 0x41ea94);
            if (m.u32(u + 97, 0x41ea9e)) {
                if (auto stop = cancel_order(member, u, 0x41eaae)) return {0, stop};
            }
        }
        // 0x41eaea -> 0x4287ec, EAX row, EDX column, EBX local, ECX pixels.
        script_ground_order(head, col, row, point, std::nullopt);
    }
    return {1, 0};
}

// 0x43c5f4, AX passenger, returns AX carrier or the original id, plain RET.
static unsigned carrier_for_camera(const Memory& m, unsigned passenger) {
    const auto player = m.u8(0x4b342c, 0x43c5fb);
    for (auto id = m.u16(0x54419d + 257 * (player - 1), 0x43c608); id;
         id = m.u16(0x5044a0 + 124 * id + 61, 0x43c64d)) {
        const auto slot = m.u16(0x5044a0 + 124 * id + 2, 0x43c61f);
        for (unsigned seat = 0; seat < 4; ++seat)
            if (m.u16(0x4e980c + 40 * slot + 2 * seat, 0x43c629 + 9 * seat) == passenger) return id;
    }
    return passenger;
}

// 0x41ce50. Left and right releases at 0x41dcb0 and 0x41edc3 pass
// signed pixel coordinates packed in EAX and the button in DL, plain RET.
void MainMenu::portrait_camera(int x, int y, bool right) {
    auto& m = memory;
    const auto player = m.u8(0x4b342c, 0x41ce58);
    auto next = m.u16(0x4b3404, 0x41ce5e);
    unsigned target = 0;
    if (x >= 531 && x <= 585) {
        if (y >= 27 && y <= 97) {
            if (right) {
                target = m.u16(0x544192 + 257 * (player - 1), 0x41cf24);
            } else {
                // 0x41ceb1 sign-extends the starting slot before IDIV.
                const int start = static_cast<std::int16_t>(next);
                for (int i = 0; i < 2048; ++i) {
                    const auto id = static_cast<std::uint16_t>((start + i) % 2048);
                    const auto t = 0x5044a0 + 124 * id;
                    if (m.u8(t + 1, 0x41cec5) != 2) continue;
                    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x41cece);
                    const auto action = m.u8(u + 21, 0x41cedd);
                    if (action != 1 && action != 0x72) continue;
                    if (m.u8(t + 24, 0x41cef5) != player || (m.u8(t + 16, 0x41ceff) & 2)) continue;
                    next = id + 1;
                    target = id;
                    break;
                }
            }
        } else if (y >= 302 && y <= 372) {
            const auto focus = m.u16(0x4b274c, 0x41cf4f);
            if (focus <= 0x800 && !right) target = focus;
        }
    }
    m.w8(0x4b342c, player, 0x41cf68);
    m.w16(0x4b3404, next, 0x41cf6e);
    if (target) center_camera(target);
}

// 0x42196c, AX thing, plain RET. Rebuild after setting both origins.
void MainMenu::center_camera(unsigned head) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * head;
    int col = static_cast<std::int32_t>(m.u32(t + 2, 0x421982)) >> 16;
    int row = static_cast<std::int32_t>(m.u32(t + 4, 0x421988)) >> 16;
    if (m.u8(t + 18, 0x42199a) & 32) {
        const auto carrier = 0x5044a0 + 124 * carrier_for_camera(m, head);
        col = static_cast<std::int32_t>(m.u32(carrier + 2, 0x4219b3)) >> 16;
        row = static_cast<std::int32_t>(m.u32(carrier + 4, 0x4219ba)) >> 16;
    }
    const int x = std::clamp(col - 11, 0, 170);
    const int y = std::clamp(row - 10, 0, 172);
    m.w8(0x5440e5, x, 0x4219e8);
    m.w8(0x5440e4, y, 0x421a17);
    m.w8(0x5440e3, x / 2, 0x421a2d);
    m.w8(0x5440e2, y / 2, 0x421a3b);
    // 0x421a45 also records the drawn origin for subsequent minimap holds.
    take(redraw_terrain());
}

// 0x47b280, EAX virtual key. Digit and Backspace paths.
Passage MainMenu::group_key(unsigned key) {
    auto& m = memory;
    if (m.u8(0x5440da, 0x41f1b5)) return {0, 0x41f2a8};
    // Backspace keeps DL zero (0x47b332 -> 0x47b4db). Plain and shifted
    // digits keep DH zero (0x47b4e8 / 0x47b522 -> 0x47b78a). All return
    // unhandled at 0x47b85c while a command menu is open.
    if (m.u16(0x4b6168, 0x44fea9)) {
        if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
        return {};
    }
    const unsigned slot = key == 8 ? 0 : 0x4b99e0 + 36 * (key - '0');
    if (key != 8 && m.u8(0x4b276e, 0x47afb8)) {
        // 0x47adac, EAX slot index, RET. Leave the old suffix after the terminator.
        unsigned dst = slot;
        for (auto n = m.u16(0x4b2640, 0x47adb7); n; n = m.u16(0x5044e5 + 124 * n, 0x47ade8)) {
            if (m.u8(0x5044a1 + 124 * n, 0x47adcd) == 8) continue;
            m.w16(dst, n, 0x47add9);
            dst += 2;
        }
        m.w16(dst, 0, 0x47adf6);
    } else if (key == 8 || (!m.u8(0x4b276d, 0x47b4ee) && !m.u8(0x4b276c, 0x47b4f7))) {
        // 0x47ae00 (EAX slot index) and 0x47aebc (no arguments), both RET.
        for (auto n = m.u16(0x4b2640, 0x47ae07); n;) {
            const auto next = m.u16(0x5044e5 + 124 * n, 0x47ae1b);
            if (m.u8(0x5044a1 + 124 * n, 0x47ae28) != 2) return {0, 0x41cb5c};
            clear_unit_command(n);
            n = next;
        }
        m.w16(0x4b2640, 0, 0x47ae42);
        if (key == 8) {
            m.w32(0x4b33cc, 0, 0x47af02);
            select_box(0, 0, 518, 479);
        } else {
            for (unsigned i = 0; i < 18; ++i) {
                const auto n = m.u16(slot + 2 * i, 0x47ae49);
                if (!n || (m.u8(0x5044b0 + 124 * n, 0x47ae63) & 32)) break;
                select_unit(n, m.u8(0x4b342c, 0x47ae78));
            }
            if (const auto head = m.u16(0x4b2640, 0x47aea0)) center_camera(head);
        }
    }
    if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
    return {1, 0};
}

// 0x41af69 while held, 0x41ed16 on release. Only the timer skips an unchanged view.
Passage MainMenu::minimap_camera(int x, int y, bool held) {
    auto& m = memory;
    const int col = std::clamp(x - 535, 0, 85);
    const int row = std::clamp(y - 141, 0, 86);
    m.w8(0x5440e3, col, held ? 0x41af99 : 0x41ed46);
    m.w8(0x5440e5, 2 * col, held ? 0x41afa0 : 0x41ed4d);
    m.w8(0x5440e2, row, held ? 0x41afda : 0x41ed80);
    m.w8(0x5440e4, 2 * row, held ? 0x41afe9 : 0x41ed87);
    if (held && m.u16(0x4b272a, 0x41afd3) == 2 * col && m.u16(0x4b272c, 0x41aff3) == 2 * row)
        return {1, 0};
    if (m.u16(0x4b60ee, held ? 0x41b005 : 0x41ed8c) == 2)
        m.w8(0x4b264c, 255, held ? 0x41b00f : 0x41ed96);
    if (auto result = redraw_terrain(); result.unported) return result;
    return {1, 0};
}

Passage MainMenu::game_input(unsigned message, unsigned argument) {
    auto& m = memory;
    if (m.u16(0x4b26ca, 0x41fdab)) {
        if (message == 0x202) return acknowledge_result();
        if (message == 0x1c) return {0, 0x41fe18};
        if (message == 2) return {0, 0x41fe49};
        return {};
    }
    const bool tips = m.u32(0x4b2648, 0x41eb08) != 0;
    if (message == 0x101 && (argument == 0xdb || argument == 0xdd)) {
        const auto c = key_character(argument);
        if (c == '[' || c == ']') {
            m.w32(0x4b2644, 0, 0x41efda);
            m.w8(0x4b264c, m.u8(0x4b264c, 0x41efcf) | 2, 0x41efe0);
            return {1, 0};
        }
        return {};
    }
    if (message == 0x100) {
        if (!tips && (argument == 8 || (argument >= '0' && argument <= '9'))) return group_key(argument);
        if (!tips && argument >= 0x70 && argument <= 0x7b)
            return player_message_key(argument);
        if (!tips && (argument == 9 || (argument >= 0x10 && argument <= 0x12) ||
                      argument == 0x1b || argument == ' ' || argument == 0x23 || argument == 0x24 ||
                      (argument >= 0xba && argument <= 0xc0) || (argument >= 0xdb && argument <= 0xde) ||
                      (argument >= 'A' && argument <= 'Z')))
            return command_key(argument);
        if (!tips && argument >= 0x25 && argument <= 0x28)
            return scroll_camera(argument & 1, argument >= 0x27);
        if (!tips) return {0, 0x41f00c};
        if (m.u32(0x4b2764, 0x4200c4) && m.u8(0x5440dc, 0x4200d0)) return {0, 0x4200d9};
        return {};  // 0x41f378
    }
    if (!tips && (message == 0x204 || message == 0x205)) {
        m.w32(0x4b33c8, message == 0x204, message == 0x204 ? 0x420168 : 0x420141);
        if (message == 0x204) {
            // 0x420174 -> 0x41fcb4 reads the current pointer through
            // 0x413ea0 (EAX destination) even though EAX held the event.
            const auto x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x413ea1));
            const auto y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x413eab));
            if (x >= 531 && x <= 585 && y >= 302 && y <= 372) {
                const auto id = m.u16(0x4b274c, 0x41fcf6);
                const auto t = 0x5044a0 + 124 * id;
                if (id <= 0x800 && m.u8(t + 24, 0x41fd13) == m.u8(0x4b342c, 0x41fd19)) {
                    const auto kind = m.u8(t + 1, 0x41fd21);
                    if (kind == 2 || kind == 3) {
                        m.w8(0x4b2658, 1, 0x41fd31);
                        m.w8(0x4b264c, m.u8(0x4b264c, 0x41fd38) | 4, 0x41fd38);
                    }
                }
            }
            return {1, 0};
        }
        // 0x41ec88, EAX flags, EDX packed point, plain RET.
        if (m.u8(0x5440e0, 0x41ec9b)) m.w8(0x5440e0, 0, 0x41ecaa);
        if (m.u8(0x4b2658, 0x41ecb0) == 1) {
            m.w8(0x4b2658, 0, 0x41ecbb);
            m.w8(0x4b264c, m.u8(0x4b264c, 0x41ecc1) | 4, 0x41ecc1);
        }
        if (m.u32(0x4b2748, 0x41ecc8) == 1) {
            m.w32(0x4b2748, 0, 0x41ecd3);
            if (auto p = resume_notice(m, &display); p.unported) return p;
            m.w8(0x4c2d57, 0, 0x41403e);
        }
        const auto x = static_cast<std::int16_t>(argument), y = static_cast<std::int16_t>(argument >> 16);
        if (x >= 530 && x <= 626 && y >= 136 && y <= 232) return minimap_camera(x, y, false);
        if (x > 517) {
            portrait_camera(x, y, true);
            return {1, 0};
        }
        const auto hit = sprite_at(m, x, y);
        const auto hit_kind = hit ? m.u8(0x5044a1 + 124 * hit, 0x41ee06) : 0;
        // 0x41ee1e and 0x41ee25 send all other kinds, including houses,
        // to the same command cancellation loop as empty terrain.
        if (hit_kind == 2 || hit_kind == 3 || hit_kind == 8) {
            // 0x41ee9e / 0x41eefc -> 0x48a684. EAX local mode, DX hit,
            // BX 0x56, CX player, Shift on the stack, RET 4.
            const auto t = 0x5044a0 + 124 * hit;
            const auto player = m.u8(0x4b342c, 0x41eebb);
            const auto owner = m.u8(t + 24, 0x41ee2b);
            const bool unit = hit_kind == 2;
            const auto u = unit ? 0x4ea7a0 + 120 * m.u16(t + 2, 0x41ee53) : 0;
            if (unit) {
                if (owner != player && owner != 11 && owner != 12) return {1, 0};
                if (m.u8(u + 21, 0x41ee62) == 0x55) return {1, 0};
            } else if (owner != player) return {1, 0};
            const bool replace = !m.u8(0x4b276e, 0x41eece);
            if (replace) {
                for (auto n = m.u16(0x4b2640, 0x41c6c4); n; n = m.u16(0x5044e5 + 124 * n, 0x41c717)) {
                    if (!(m.u8(0x5044b0 + 124 * n, 0x41c6d8) & 4)) continue;
                    const auto other = m.u8(0x5044b8 + 124 * n, 0x41c6e1);
                    if (other == player || other == 11 || other == 12) command_87(n);
                }
            }
            if (!m.u32(0x4ba4b4, 0x41eef1)) return {0, 0x489144};
            take(flag_op(m, t + 16, 0x100000, 2));
            if (unit) {
                m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
                const auto state = m.u8(u + 21, 0x48a837);
                if (state == 2 || state == 3 || (m.u8(t + 18, 0x48a847) & 32)) return {1, 0};
            } else if (hit_kind == 3) {
                const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x48d1c1);
                if (!m.u8(c + 21, 0x48d288)) return {1, 0};
            }
            const auto previous = m.u8(t + 16, unit ? 0x48c91e : hit_kind == 3 ? 0x48d46d : 0x48d903) & 4;
            select_unit(hit, player, replace, true, true);
            if (!previous) {
                if (!build_command_row(m)) {
                    // 0x48ca2b and 0x48d50a. Drop the command bit but keep the selection.
                    command_87(hit);
                    resource_message(0x800003d7, 160);
                    return {1, 0};
                }
                m.w16(0x4b60ee, 2, unit ? 0x48c9f6 : hit_kind == 3 ? 0x48d4f9 : 0x48d984);
                if (unit) take(flag_op(m, u + 35, 0x1000, 2));
            }
            return {1, 0};
        }
        for (auto n = m.u16(0x4b2640, 0x41ef0d); n;) {
            const auto t = 0x5044a0 + 124 * n;
            const auto next = m.u16(t + 69, 0x41ef33);
            const auto owner = m.u8(t + 24, 0x41ef25);
            if (owner != m.u8(0x4b342c, 0x41ef2d) && owner != 11 && owner != 12) {
                // 0x41ef68 bypasses order 88 and leaves the unit's state alone.
                take(unlink_selection(m, n));
                take(flag_op(m, t + 16, 1, 2));
                m.w16(0x4b274c, 0, 0x41ef88);
                m.w16(0x4b2640, 0, 0x41ef8f);
            } else {
                const auto kind = m.u8(t + 1, 0x41ef61);
                // Vehicle order 88 reaches 0x41cb5c at 0x48d2c4 or
                // 0x48d446 depending on HP. Houses use 0x48d802.
                if (kind != 1 && kind != 2 && kind != 3 && kind != 8) return {0, 0x48a684};
                clear_unit_command(n);
            }
            n = next;
        }
        close_commands(m);
        m.w16(0x4b60ee, 1, 0x41efa7);
        m.w16(0x4b6168, 0, 0x44fed7);
        return {1, 0};
    }
    if (message != 0x201 && message != 0x202) return {0, 0x41fe6b};
    const bool down = message == 0x201;
    m.w32(0x4b33c4, down, down ? 0x420158 : 0x420129);
    if (!tips) return world_button(down, argument);
    const auto x = static_cast<std::int16_t>(argument);
    const auto y = static_cast<std::int16_t>(argument >> 16);
    const bool next = x >= 145 && x <= 198 && y >= 230 && y <= 277;
    const bool close = x >= 321 && x <= 374 && y >= 230 && y <= 277;
    if (down) {
        // 0x48dafc writes "tips" on press, even if the release is elsewhere.
        if (next) m.w32(0x4ba518, 1, 0x48db35);
        else if (close) {
            m.w32(0x4ba51c, 1, 0x48dba5);
            const auto value = m.u32(0x4ba520, 0x48db9f) ? m.u32(0x4ba514, 0x48dbb3) : 0;
            if (!save_tips) return {0, 0x4789ec};
            if (!save_tips(value)) return {0, 0x41051c};
        } else if (x >= 153 && x <= 173 && y >= 195 && y <= 215) {
            m.w8(0x4ba520, m.u8(0x4ba520, 0x48dc26) ^ 1, 0x48dc35);
        } else return {1, 0};
        play_one_shot(next ? 0x800201e8 : close ? 0x800201e9 : 0x800201e7);
    } else {
        // 0x48dc78 ignores which button was pressed.
        auto tip = m.u32(0x4ba514, 0x48dc7f);
        m.w32(0x4ba51c, 0, 0x48dc8a);
        m.w32(0x4ba518, 0, 0x48dc90);
        if (next) tip = static_cast<std::int32_t>(tip + 1) % 62;
        m.w32(0x4ba514, tip, next ? 0x48dcd0 : 0x48dcdb);
        if (close) {
            m.w32(0x4b271c, 0, 0x44013c);
            m.w16(0x4b2720, 0, 0x440141);
            m.w8(0x544016, 0, 0x440153);
            m.w8(0x4b264c, m.u8(0x4b264c, 0x440148) | 8, 0x440159);
        }
        m.w32(0x4b2648, !close, 0x41db77);
    }
    return {1, 0};
}
}  // namespace ww1

// 0x414818, EAX x, EDX y, EBX width, ECX height, colour on stack.
void ww1::MainMenu::fill_rectangle(int x, int y, int width, int height, unsigned colour) {
    Rect src{}, dst{x, y, x + width, y + height};
    clip_rects(src, dst, draw.clip, 0);
    const auto result = blit_screen(memory, display, dst.left, dst.top,
                                    std::max(1, dst.bottom - dst.top), std::max(1, dst.right - dst.left), colour);
    if (result.unported) throw Unmapped{result.unported};
}

// 0x41b02a and 0x41f00c update one axis per redraw.
ww1::Passage ww1::MainMenu::scroll_camera(bool horizontal, bool forward) {
    auto& m = memory;
    const unsigned address = horizontal ? 0x5440e5 : 0x5440e4;
    const int delta = m.u8(0x4b76b7, 0x41b02a) + 1;
    unsigned value = (m.u8(address, 0x41b02a) + (forward ? delta : -delta)) & 255;
    if (forward) value = std::min(value, horizontal ? 170u : 173u);
    else if (value >= 192) value = 0;
    m.w8(address, value, 0x41b02a);
    m.w8(address - 2, value / 2, 0x41b02a);
    if (m.u16(0x4b60ee, 0x41b02a) == 2) m.w8(0x4b264c, 255, 0x41b02a);
    const auto result = view_redraw(m, display, m.u32(0x4b6e94, 0x41b0fa));
    return {1, result.unported};
}
