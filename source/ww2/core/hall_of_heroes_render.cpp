#include "hall_of_heroes.hpp"
#include "world.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace ww2 {

namespace {

int32_t buf_u8(const std::array<uint8_t, 0xa00>& buf, int32_t off) {
    return (off >= 0 && static_cast<size_t>(off) < buf.size()) ? static_cast<int32_t>(buf[static_cast<size_t>(off)]) : 0;
}
int32_t buf_u16(const std::array<uint8_t, 0xa00>& buf, int32_t off) {
    if (off < 0 || static_cast<size_t>(off + 1) >= buf.size()) return 0;
    return static_cast<int32_t>(buf[static_cast<size_t>(off)]) | (static_cast<int32_t>(buf[static_cast<size_t>(off + 1)]) << 8);
}
template <size_t N>
int32_t buf_i32(const std::array<uint8_t, N>& buf, int32_t off) {
    if (off < 0 || static_cast<size_t>(off + 3) >= buf.size()) return 0;
    uint32_t u = static_cast<uint32_t>(buf[static_cast<size_t>(off)]) |
                 (static_cast<uint32_t>(buf[static_cast<size_t>(off + 1)]) << 8) |
                 (static_cast<uint32_t>(buf[static_cast<size_t>(off + 2)]) << 16) |
                 (static_cast<uint32_t>(buf[static_cast<size_t>(off + 3)]) << 24);
    return static_cast<int32_t>(u);
}

std::string read_cstr(std::span<const uint8_t> bytes, int32_t start, size_t limit = 256) {
    std::string out;
    if (start < 0) return out;
    for (size_t i = static_cast<size_t>(start); i < bytes.size() && out.size() < limit; ++i) {
        if (bytes[i] == 0) break;
        out.push_back(static_cast<char>(bytes[i]));
    }
    return out;
}

std::string format_simple_int(const std::string& fmt, int32_t val) {
    size_t pos = fmt.find("%d");
    if (pos == std::string::npos) pos = fmt.find("%i");
    if (pos == std::string::npos) return fmt;
    return fmt.substr(0, pos) + std::to_string(val) + fmt.substr(pos + 2);
}

} // namespace

void MovementWorld::set_status_text(const std::string& text, int32_t count) {
    for (size_t i = 0; i < 0x5a; ++i) {
        command_bar.display_entries[i] = (i < text.size()) ? static_cast<uint8_t>(text[i]) : 0;
    }
    command_bar.display_offset = 0;
    command_bar.display_dirty = 1;
    command_bar.display_count = count;
    selection.refresh_flags |= 1;
}

int32_t MovementWorld::scale_bar_40db10(int32_t cur, int32_t max_val, int32_t width) {
    if (cur == 0 || max_val == 0) return 0;
    if (max_val < cur) return (width < max_val) ? width : max_val;
    int32_t num = wrap_add(wrap_mul(width, cur), max_val >> 1);
    return num / max_val;
}

int32_t MovementWorld::hall_max_hp_45b440(int32_t type) const {
    int32_t hp = tables.executable.int32(0x4bc4d4 + 184 * type);
    if (type >= 0 && static_cast<size_t>(640 * type + 0x152) <= entities.raw_bytes().size()) {
        if ((entities.int32(type, 0x14e) & 1) != 0) hp = wrap_add(hp, 10);
    }
    return hp;
}

int32_t MovementWorld::hall_skill_frame_458db0(int32_t kind, int32_t level) const {
    int32_t f = tables.executable.int32(0x4c6790 + 4 * kind);
    if (f == 0x32) f = tables.executable.int32(0x4c6760 + 4 * level);
    else if (f == 0x36) f = tables.executable.int32(0x4c6778 + 4 * level);
    return (f < 0) ? 0 : f;
}

void MovementWorld::hall_clear_skill_grid_458e00(std::vector<HallDraw>& draws) {
    for (int32_t y = 0xd3; y < 0x12d; y += 0x12) {
        for (int32_t x = 0x10c; x < 0x178; x += 0x12) {
            if (!(x == 0x166 && y == 0x11b)) draws.push_back(HallDraw::fill_rect(x, y, 0xe, 0xe, 0));
        }
    }
}

void MovementWorld::hall_clear_item_slots_458f30(std::vector<HallDraw>& draws) {
    for (int32_t x = 0x111; x < 0x186; x += 0x27) {
        draws.push_back(HallDraw::fill_rect(x, 0x12e, 0x10, 0x10, 0));
    }
}

int32_t MovementWorld::hall_collect_skills_458e50(const std::array<int32_t, 12>& skills) {
    for (uint32_t i = 0; i < 10; ++i) hall_memory.set32(0x743910u + 4u * i, static_cast<uint32_t>(-1));
    int32_t count = 0, slot = 0;
    for (int32_t idx = 0; idx < 12; ++idx) {
        if (idx == 6 || idx == 7 || idx == 10) continue;
        int32_t val = skills[static_cast<size_t>(idx)];
        if (val >= 0) {
            if (slot < 5) {
                hall_memory.set32(0x743910u + 8u * static_cast<uint32_t>(slot), static_cast<uint32_t>(idx));
                hall_memory.set32(0x743914u + 8u * static_cast<uint32_t>(slot), static_cast<uint32_t>(val));
                slot += 1; count += 1;
            }
        } else if (slot < 5) {
            hall_memory.set32(0x743910u + 8u * static_cast<uint32_t>(slot), static_cast<uint32_t>(-1));
        }
    }
    return count;
}

int32_t MovementWorld::hall_average_base_damage(int32_t type) const {
    int32_t base = 0x4bc4d0 + 184 * type;
    auto d = [&](int32_t off) -> int32_t { return tables.executable.int32(base + off); };
    uint32_t scale_bits = static_cast<uint32_t>(tables.executable.int32(0x4b21d8));
    double scale = static_cast<double>(std::bit_cast<float>(scale_bits));
    float first = static_cast<float>(static_cast<double>(wrap_add(d(0x10), d(0x14))) * scale * static_cast<double>(d(0x18)));
    float second = static_cast<float>(static_cast<double>(wrap_add(d(0x1c), d(0x20))) * scale * static_cast<double>(d(0x24)));
    double value = 0.0;
    if (std::bit_cast<int32_t>(first) > 0) {
        value = (std::bit_cast<int32_t>(second) > 0) ? (static_cast<double>(first) + static_cast<double>(second)) : static_cast<double>(first);
    } else {
        value = static_cast<double>(second);
    }
    int64_t integer = (std::isfinite(value) && value >= -9223372036854775808.0 && value < 9223372036854775808.0)
        ? static_cast<int64_t>(value)
        : std::numeric_limits<int64_t>::min();
    return static_cast<int32_t>(integer) / 2;
}

int32_t MovementWorld::hall_damage_bonus_459cf0(int32_t dmg, int32_t idx, int32_t target) const {
    int32_t s = dmg;
    if (target != 0 && (entities.int32(target, 0x56) & 0x200000) != 0) {
        int32_t wt = tables.executable.int32(0x4bc548 + 184 * entities.type(idx));
        if (wt == 3 || wt == 0xc) s = s / 2;
    }
    int32_t wl = weapon_level(idx);
    if (wl >= 1 && target != 0) {
        int32_t cat = buf_i32(hero_roster_8b0a30, 640 * target + 4);
        int32_t tt = buf_i32(hero_roster_8b0a30, 640 * target);
        if (cat == 3 || (tables.executable.byte(0x4bc586 + 184 * tt) & 4) != 0) s = wrap_mul(wl + 1, s);
    }
    if ((entities.int32(idx, 0x14e) & 4) != 0) s = wrap_add(s, 10);
    uint32_t p1 = static_cast<uint32_t>(player_i32(1, 0x5a));
    if ((p1 & 0x20000000u) != 0) s = wrap_add(s, 5);
    if ((p1 & 0x80000000u) != 0) {
        if ((buf_u8(hero_roster_8b0a30, 640 * idx + 0x48) & 8) != 0) s = wrap_add(s, 3);
        int32_t ht = buf_i32(hero_roster_8b0a30, 640 * idx);
        if (tables.executable.int32(0x4bc518 + 184 * ht) != 0) s = wrap_add(s, s);
    }
    int32_t flg = buf_u16(hero_roster_8b0a30, 640 * idx + 0x48);
    if ((flg & 0x0400) != 0) s = wrap_add(s, s);
    if ((flg & 0x0800) != 0) s = wrap_add(s, s);
    return s;
}

int32_t MovementWorld::hall_damage_bonus_459e20(int32_t dmg, int32_t idx, int32_t target) const {
    int32_t s = dmg;
    if (target != 0 && (entities.int32(target, 0x56) & 0x200000) != 0) {
        int32_t wt = tables.executable.int32(0x4bc548 + 184 * entities.type(idx));
        if (wt == 3 || wt == 0xc) s = s / 2;
    }
    int32_t wl = weapon_level(idx);
    if (wl >= 1 && target != 0) {
        uint32_t toff = static_cast<uint32_t>(0x284 * target);
        int32_t cat = hall_memory.i32(0x76e214u + toff);
        int32_t tt = hall_memory.i32(0x76e210u + toff);
        if (cat == 3 || (tables.executable.byte(0x4bc586 + 184 * tt) & 4) != 0) s = wrap_mul(wl + 1, s);
    }
    if ((entities.int32(idx, 0x14e) & 4) != 0) s = wrap_add(s, 10);
    uint32_t voff = static_cast<uint32_t>(0x284 * idx);
    int32_t vtype = hall_memory.i32(0x76e210u + voff);
    int32_t owner = entities.int32(vtype, 0x4a);
    uint32_t p5a = (owner >= 0 && owner < PlayerTable::kCount) ? static_cast<uint32_t>(player_i32(owner, 0x5a)) : 0u;
    if ((p5a & 0x20000000u) != 0) s = wrap_add(s, 5);
    if ((p5a & 0x80000000u) != 0) {
        if ((hall_memory.u8(0x76e258u + voff) & 8) != 0) s = wrap_add(s, 3);
        if (tables.executable.int32(0x4bc518 + 184 * vtype) != 0) s = wrap_add(s, s);
    }
    uint16_t flg = hall_memory.u16(0x76e258u + voff);
    if ((flg & 0x0400) != 0) s = wrap_add(s, s);
    if ((flg & 0x0800) != 0) s = wrap_add(s, s);
    return s;
}

int32_t MovementWorld::hall_damage_bonus_459f80(int32_t dmg, int32_t idx, int32_t target) const {
    int32_t s = dmg;
    if (target != 0 && (entities.int32(target, 0x56) & 0x200000) != 0) {
        int32_t wt = tables.executable.int32(0x4bc548 + 184 * entities.type(idx));
        if (wt == 3 || wt == 0xc) s = s / 2;
    }
    int32_t wl = weapon_level(idx);
    if (wl >= 1 && target != 0) {
        uint32_t toff = static_cast<uint32_t>(640 * target);
        int32_t cat = hall_memory.i32(0x8af634u + toff);
        int32_t tt = hall_memory.i32(0x8af630u + toff);
        if (cat == 3 || (tables.executable.byte(0x4bc586 + 184 * tt) & 4) != 0) s = wrap_mul(wl + 1, s);
    }
    if ((entities.int32(idx, 0x14e) & 4) != 0) s = wrap_add(s, 10);
    uint32_t doff = static_cast<uint32_t>(640 * idx);
    int32_t dtype = hall_memory.i32(0x8af630u + doff);
    int32_t owner = entities.int32(dtype, 0x4a);
    uint32_t p5a = (owner >= 0 && owner < PlayerTable::kCount) ? static_cast<uint32_t>(player_i32(owner, 0x5a)) : 0u;
    if ((p5a & 0x20000000u) != 0) s = wrap_add(s, 5);
    if ((p5a & 0x80000000u) != 0) {
        if ((hall_memory.u8(0x8af678u + doff) & 8) != 0) s = wrap_add(s, 3);
        if (tables.executable.int32(0x4bc518 + 184 * dtype) != 0) s = wrap_add(s, s);
    }
    uint16_t flg = hall_memory.u16(0x8af678u + doff);
    if ((flg & 0x0400) != 0) s = wrap_add(s, s);
    if ((flg & 0x0800) != 0) s = wrap_add(s, s);
    return s;
}

int32_t MovementWorld::hall_stat_attack_45a0c0(int32_t idx) const {
    return hall_damage_bonus_459cf0(hall_average_base_damage(buf_i32(hero_roster_8b0a30, 640 * idx)), idx, 0);
}
int32_t MovementWorld::hall_stat_attack_45a1c0(int32_t idx) const {
    return hall_damage_bonus_459e20(hall_average_base_damage(hall_memory.i32(static_cast<uint32_t>(0x76e210 + 0x284 * idx))), idx, 0);
}
int32_t MovementWorld::hall_stat_attack_45a2c0(int32_t idx) const {
    return hall_damage_bonus_459f80(hall_average_base_damage(hall_memory.i32(static_cast<uint32_t>(0x8af630 + 640 * idx))), idx, 0);
}

int32_t MovementWorld::hall_stat_armor_45a3c0(int32_t idx) const {
    uint32_t off = static_cast<uint32_t>(0x284 * idx);
    if (hall_memory.i32(0x76e214u + off) == 3) return 0;
    int32_t type = hall_memory.i32(0x76e210u + off);
    int32_t armor = tables.executable.int32(0x4bc514 + 184 * type);
    uint32_t cargo_addr = static_cast<uint32_t>(0x7686ba + 0x780 * idx);
    for (int i = 0; i < 3; ++i) {
        int32_t item = hall_memory.i32(cargo_addr);
        if (item == 8) {
            armor = wrap_add(armor, 1);
            if ((entities.int32(item, 0x56) & 0x02000000) != 0) armor = wrap_add(armor, 1);
        }
        cargo_addr += 0x284u;
    }
    uint32_t bits = hall_memory.u32(0x76e35eu + off);
    if ((bits & 5u) != 0) armor = wrap_add(armor, 1);
    else if ((bits & 0x10000000u) != 0) armor = wrap_add(armor, 2);
    else if ((bits & 0x00800000u) != 0) armor = wrap_add(armor, 1);
    if ((hall_memory.u8(0x76e259u + off) & 4) != 0) armor = wrap_add(armor, 5);
    return armor;
}

int32_t MovementWorld::hall_stat_armor_45a480(int32_t idx) const {
    uint32_t off = static_cast<uint32_t>(640 * idx);
    if (hall_memory.i32(0x8af634u + off) == 3) return 0;
    int32_t type = hall_memory.i32(0x8af630u + off);
    int32_t armor = tables.executable.int32(0x4bc514 + 184 * type);
    for (uint32_t j = 0; j < 3; ++j) {
        int32_t item = hall_memory.i32(0x8af6eau + off + 4u * j);
        uint32_t ioff = static_cast<uint32_t>(640 * item);
        if (hall_memory.i32(0x8af630u + ioff) == 8) {
            armor = wrap_add(armor, 1);
            if ((hall_memory.u32(0x8af77eu + ioff) & 0x02000000u) != 0) armor = wrap_add(armor, 1);
        }
    }
    uint32_t bits = hall_memory.u32(0x8af77eu + off);
    if ((bits & 5u) != 0) armor = wrap_add(armor, 1);
    else if ((bits & 0x10000000u) != 0) armor = wrap_add(armor, 2);
    else if ((bits & 0x00800000u) != 0) armor = wrap_add(armor, 1);
    if ((hall_memory.u8(0x8af679u + off) & 4) != 0) armor = wrap_add(armor, 5);
    return armor;
}

int32_t MovementWorld::hall_stat_armor_45a540(int32_t idx) const {
    int32_t off = 640 * idx;
    if (buf_i32(hero_roster_8b0a30, off + 4) == 3) return 0;
    int32_t type = buf_i32(hero_roster_8b0a30, off);
    int32_t armor = tables.executable.int32(0x4bc514 + 184 * type);
    for (int32_t j = 0; j < 3; ++j) {
        int32_t item = buf_i32(hero_roster_8b0a30, off + 0xba + 4 * j);
        int32_t ioff = 640 * item;
        if (buf_i32(hero_roster_8b0a30, ioff) == 8) {
            armor = wrap_add(armor, 1);
            if ((static_cast<uint32_t>(buf_i32(hero_roster_8b0a30, ioff + 0x14e)) & 0x02000000u) != 0) armor = wrap_add(armor, 1);
        }
    }
    uint32_t bits = static_cast<uint32_t>(buf_i32(hero_roster_8b0a30, off + 0x14e));
    if ((bits & 5u) != 0) armor = wrap_add(armor, 1);
    else if ((bits & 0x10000000u) != 0) armor = wrap_add(armor, 2);
    else if ((bits & 0x00800000u) != 0) armor = wrap_add(armor, 1);
    if ((buf_u8(hero_roster_8b0a30, off + 0x49) & 4) != 0) armor = wrap_add(armor, 5);
    return armor;
}

void MovementWorld::hall_tooltip_45bcf0(int32_t x, int32_t y, const std::function<std::string(uint32_t)>& resolve_string) {
    if (hall_memory.u16(0x4c55b4) != 0 || hall_memory.u16(0x4c55ac) != 0 ||
        hall_memory.u16(0x4c55d4) != 0 || hall_memory.u16(0x4c55d0) != 0) return;
    int32_t screen_mode = hall_memory.i32(0x4c4684);
    int32_t m98 = static_cast<int8_t>(hall_memory.u8(0x4c4698));
    int32_t result = -1, matched_idx = 0;
    std::string skill_text;
    bool broke = false;
    auto exe_u16 = [&](int32_t a) -> int32_t { return tables.executable.int16(a) & 0xffff; };

    for (int32_t idx = 0; idx < 80; ++idx) {
        matched_idx = idx;
        int32_t rec = 0x4c4840 + 42 * idx;
        int32_t x1 = exe_u16(rec + 0x18), y1 = exe_u16(rec + 0x1a);
        int32_t x2 = exe_u16(rec + 0x1c), y2 = exe_u16(rec + 0x1e);
        if (y < y1 || y2 < y || x < x1 || x2 < x) continue;
        int32_t en_off = ((mission_index == 0) ? rec : (rec + 6)) + 2 * m98;
        if (exe_u16(en_off) == 0) continue;
        int32_t id = exe_u16(rec + 0x20);
        if (m98 == 2 && hall_memory.i32(0x4c5568) <= 0x10 && (id == 0xe || id == 0xf)) continue;
        if (id == 0 && screen_mode == 2) { result = 0x2f; broke = true; break; }
        if (id >= 0x16 && id <= 0x1d) {
            if (screen_mode == 1) continue;
            int32_t cap = static_cast<int32_t>(hall_memory.u8(0x4c47fc)) - 0x5a;
            if (cap < id - 0x15) continue;
        }
        if (id == 0x2e) {
            if (hall_memory.u16(0x4c55bc) != 0 && hall_memory.u8(0x4c55a8) == 0) result = 0x2d;
            else if (hall_left_held_4c67c0 && hall_memory.u8(0x4c55a8) != 0) result = 0x31;
            else result = 0x2c;
            broke = true; break;
        }
        if (id >= 0x12 && id <= 0x15) {
            int32_t ha = hall_memory.i32(0x4c47d4);
            if (ha == 0 || (ha == 1 && idx - 0x12 > 0) || (ha == 2 && idx - 0x12 > 1) || (ha == 3 && idx - 0x12 > 2)) {
                result = 0x30; broke = true; break;
            }
        }
        if (id == 0x2d || id == 0xc || id == 0xd) continue;
        if ((id == 0xa || id == 0xb) && (hall_memory.i32(0x4c55a0) < 1 || screen_mode == 2)) continue;
        if (id == 0x2c && (hall_memory.i32(0x4c55a0) == 0 || screen_mode == 2)) continue;
        if ((id == 0xe || id == 0xf) && hall_left_held_4c67c0 && hall_memory.u8(0x4c55a8) != 0) continue;

        if (id >= 0x33 && id <= 0x4f) {
            int32_t col = (x1 - 0x10c) / 0x11;
            int32_t row = (y1 - 0xd3) / 0x11;
            int32_t sk_kind = hall_memory.i32(static_cast<uint32_t>(0x743910 + 8 * row));
            int32_t sk_lvl = hall_memory.i32(static_cast<uint32_t>(0x743914 + 8 * row));
            if (sk_kind >= 0 && sk_lvl >= 0 && sk_lvl <= 6) {
                if (sk_kind == 9) {
                    if (col < sk_lvl) {
                        skill_text = resolve_string(static_cast<uint32_t>(sk_kind) + 0x800006e8u) +
                                     resolve_string(static_cast<uint32_t>(col) + 0x800006fbu);
                        broke = true; break;
                    }
                } else if (sk_kind == 5) {
                    if (col < sk_lvl) {
                        skill_text = resolve_string(static_cast<uint32_t>(sk_kind) + 0x800006e8u) +
                                     resolve_string(static_cast<uint32_t>(col) + 0x80000700u);
                        broke = true; break;
                    }
                } else if (col < sk_lvl || col == 0) {
                    skill_text = resolve_string(static_cast<uint32_t>(sk_kind) + 0x800006e8u) +
                                 resolve_string(sk_lvl == 0 ? 0x800006f4u : (static_cast<uint32_t>(col) + 0x800006f5u));
                    broke = true; break;
                }
            }
            continue;
        }
        if (id < 0x33) result = exe_u16(rec + 0x22);
    }
    if (!broke) matched_idx = 80;

    if (result == -1) {
        reset_hud_display();
        int32_t id = (matched_idx < 80) ? exe_u16(0x4c4860 + 42 * matched_idx) : 0;
        if (id >= 0x33 && id <= 0x4f) set_status_text(format_simple_int(skill_text, matched_idx + 1), -1);
    } else if (result == 0x53) {
        int32_t slot = matched_idx - 1;
        reset_hud_display();
        int32_t hired = hall_memory.i32(static_cast<uint32_t>(0x4c46e0 + 4 * slot));
        int32_t vet = hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * slot));
        uint32_t fmt_id = (hired == 0) ? (vet != 0 ? 0x80000296u : 0x80000297u) : (vet != 0 ? 0x80000298u : 0x80000299u);
        set_status_text(format_simple_int(resolve_string(fmt_id), slot + 1), -1);
    } else {
        set_status_message(static_cast<int32_t>(static_cast<uint32_t>(result) + 0x80000295u), -1);
    }
}

void MovementWorld::hall_cursor_45c2d0(
    int16_t /*cursor_x*/, int16_t /*cursor_y*/, uint32_t current_res_id, uint8_t current_anim,
    std::vector<HallDraw>& draws) {
    int16_t marker = static_cast<int16_t>(possession_marker);
    uint32_t res_id = 0x80010264u;
    int32_t anim = 0;
    if (marker == 2) {
        if (current_res_id != res_id) draws.push_back(HallDraw::set_cursor(res_id, 0, 0, -1, 0));
        return;
    }
    int32_t m = marker;
    if (m >= 0 && m <= 0x1b) {
        switch (tables.executable.byte(0x45c43c + m)) {
        case 0: break;
        case 1: res_id = 0x80010265u; break;
        case 2: res_id = 0x80010266u; break;
        case 3: res_id = 0x80010261u; break;
        case 4: res_id = 0x80010260u; break;
        case 5: res_id = 0x80010262u; break;
        case 6: res_id = 0x80010263u; break;
        case 7: res_id = 0x80010267u; break;
        default: res_id = current_res_id; break;
        }
    } else {
        res_id = current_res_id;
    }
    if (entities.int32(selection.head, 0x4a) == local_player && marker == 0) {
        res_id = 0x80010260u;
        anim = 1;
    }
    if (marker == 0xc || marker >= 0x1b) anim = (anim == 0) ? 1 : 0;
    if (anim != 0) {
        if (res_id != current_res_id || current_anim != 1) draws.push_back(HallDraw::set_cursor(res_id, 0, 3, -1, 1));
    } else {
        if (res_id != current_res_id || current_anim != 0) draws.push_back(HallDraw::set_cursor(res_id, 0, 3, -1, 0));
    }
}

std::vector<HallDraw> MovementWorld::hall_render_45c460(
    int16_t cursor_x, int16_t cursor_y,
    const std::function<std::string(uint32_t)>& resolve_string,
    const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_scroll,
    const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box) {
    std::vector<HallDraw> draws;
    auto hr8 = [&](uint32_t a) -> int32_t { return static_cast<int32_t>(hall_memory.u8(a)); };
    auto hr16 = [&](uint32_t a) -> int32_t { return static_cast<int32_t>(hall_memory.u16(a)); };
    auto hr32 = [&](uint32_t a) -> int32_t { return hall_memory.i32(a); };
    auto exe_u16 = [&](int32_t a) -> int32_t { return tables.executable.int16(a) & 0xffff; };
    auto exe_i32 = [&](int32_t a) -> int32_t { return tables.executable.int32(a); };
    auto read_hall_cstr = [&](uint32_t addr) -> std::string {
        std::string out;
        for (uint32_t i = 0; i < 64; ++i) {
            uint8_t b = hall_memory.u8(addr + i);
            if (b == 0) break;
            out.push_back(static_cast<char>(b));
        }
        return out;
    };
    auto write_hall_name = [&](uint32_t dst, const std::string& text) {
        size_t old_len = 0;
        while (old_len < 64 && hall_memory.u8(dst + static_cast<uint32_t>(old_len)) != 0) ++old_len;
        if (old_len > 0) hall_memory.zero(dst, old_len);
        for (size_t i = 0; i < text.size(); ++i) hall_memory.set8(dst + static_cast<uint32_t>(i), static_cast<uint8_t>(text[i]));
    };
    auto draw_skill_badges = [&](int32_t count) {
        if (count <= 0) return;
        int32_t dy = 0;
        for (int32_t row = 0; row < count; ++row) {
            int32_t kind = hr32(0x743910u + 8u * static_cast<uint32_t>(row));
            int32_t lvl = hr32(0x743914u + 8u * static_cast<uint32_t>(row));
            if (kind >= 0) {
                if (kind == 9) {
                    for (int32_t k = 0; k < lvl; ++k) draws.push_back(HallDraw::sprite(0x80010376u, k + 0x20, k * 0x12, dy, 0));
                } else if (kind == 5) {
                    for (int32_t k = 0; k < lvl; ++k) draws.push_back(HallDraw::sprite(0x80010376u, k + 0x1c, k * 0x12, dy, 0));
                } else if (lvl == 0) {
                    draws.push_back(HallDraw::sprite(0x80010376u, hall_skill_frame_458db0(kind, 0) - 0x16, 0, dy, 0));
                    draws.push_back(HallDraw::sprite(0x80010376u, 0x26, 0, dy, 0));
                } else if (lvl > 0) {
                    int32_t frm = hall_skill_frame_458db0(kind, lvl) - 0x16;
                    for (int32_t k = 0; k < lvl; ++k) draws.push_back(HallDraw::sprite(0x80010376u, frm, k * 0x12, dy, 0));
                }
            }
            dy += 0x12;
        }
    };

    if (hr32(0x4c4828) != 0) {
        draws.push_back(HallDraw::sprite(0x80010383u, 0, 0, 0, 0));
        draws.push_back(HallDraw::set_font(0x8001036cu));
        uint32_t base_idx = static_cast<uint32_t>(hr32(0x4c481c));
        uint32_t prompt_id = base_idx + 0x800006c0u;
        draws.push_back(HallDraw::draw_wrapped_box(2, 0, 0, 0xc, 0x12c, prompt_id));
        int32_t lines = measure_wrap_box(2, 0, 0, 0xc, 0x12c, prompt_id);
        hall_memory.set32(0x4c4830, static_cast<uint32_t>(lines));
        int32_t top_y = wrap_sub(0xbc, wrap_mul(12, lines) / 2);
        hall_memory.set32(0x4c4834, static_cast<uint32_t>(top_y));
        draws.push_back(HallDraw::stone_panel(0x8005004bu, 0x91, top_y - 0xc, lines + 3, 0x14));
        draws.push_back(HallDraw::draw_wrapped_box(0, 0xaa, top_y + 0xc, 0xc, 0x12c, prompt_id));
        (void)measure_wrap_box(0, 0xaa, top_y + 0xc, 0xc, 0x12c, prompt_id);
        draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x23));
        draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c1u));
        draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x37));
        draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c2u));

        draws.push_back(HallDraw::set_font(0x8001036cu));
        int32_t hover = hr8(0x4c482c);
        draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x23));
        if (hover == 1) {
            draws.push_back(HallDraw::set_font(0x8001036du));
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c1u));
            draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x37));
            draws.push_back(HallDraw::set_font(0x8001036cu));
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c2u));
        } else if (hover == 2) {
            draws.push_back(HallDraw::set_font(0x8001036cu));
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c1u));
            draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x37));
            draws.push_back(HallDraw::set_font(0x8001036du));
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c2u));
            draws.push_back(HallDraw::set_font(0x8001036cu));
        } else {
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c1u));
            draws.push_back(HallDraw::move_cursor(0xaa, top_y + 12 * lines + 0x37));
            draws.push_back(HallDraw::draw_string_id(base_idx + 0x800006c2u));
        }
        return draws;
    }

    for (int32_t f : {0, 1, 3, 0xa, 0xc}) draws.push_back(HallDraw::sprite(0x80010376u, f, 0, 0, 0));
    draws.push_back(HallDraw::sprite(0x80010377u, 0, exe_u16(0x4c4dc2), exe_u16(0x4c4dc4), 0));
    draws.push_back(HallDraw::sprite(0x80010377u, 1, exe_u16(0x4c4d98), exe_u16(0x4c4d9a), 0));
    draws.push_back(HallDraw::sprite(0x80010377u, 3, exe_u16(0x4c4dec), exe_u16(0x4c4dee), 0));
    draws.push_back(HallDraw::sprite(0x80010377u, 2, exe_u16(0x4c49d2), exe_u16(0x4c49d4), 0));
    draws.push_back(HallDraw::sprite(0x80010377u, 4, exe_u16(0x4c4858), exe_u16(0x4c485a), 0));
    draws.push_back(HallDraw::sprite(0x80010376u, 5, 0, 0, 0));

    // 0x45aac0 hero offers
    constexpr std::array<std::array<int32_t, 4>, 4> kOfferCoords{{
        {0x4c, 0xca, 0x57, 0x93}, {0xa7, 0xca, 0xb2, 0x93},
        {0x4c, 0x126, 0x57, 0xef}, {0xa7, 0x126, 0xb2, 0xef},
    }};
    for (uint32_t i = 0; i < 4; ++i) {
        int32_t ht = hr32(0x4c47b0u + 4u * i);
        if (ht == 0) continue;
        const auto& c = kOfferCoords[i];
        draws.push_back(HallDraw::draw_centered_string_id(c[0], c[1], 0x48, static_cast<uint32_t>(ht) + 0x8000015fu));
        draws.push_back(HallDraw::sprite(static_cast<uint32_t>(ht) + 0x800102e6u, 0, c[2], c[3], 0));
    }
    draws.push_back(HallDraw::sprite(0x80010376u, 0x10, 0, 0, 0));

    if (hr16(0x4c55bc) == 0) {
        int32_t first = hr32(0x4c557c), max_l = (hr32(0x4c4680) != 0) ? 0x96 : 0x10;
        draws.push_back(HallDraw::set_font(0x8001036cu));
        draws.push_back(HallDraw::draw_wrapped_scroll(first, max_l, 0, 0x187, 0x85, 0xb, 0xb8, 0x800004e2u));
        int32_t h_lines = measure_wrap_scroll(first, max_l, 0, 0x187, 0x85, 0xb, 0xb8, 0x800004e2u);
        hall_memory.set32(0x4c5574, static_cast<uint32_t>(h_lines));
        if (hr32(0x4c4680) != 0) { hall_memory.set32(0x4c4680, 0); hall_memory.set32(0x4c5578, static_cast<uint32_t>(h_lines)); }
    }
    if (hr16(0x4c55bc) != 0) {
        draws.push_back(HallDraw::sprite(0x80010377u, exe_u16(0x4c4b2e), exe_u16(0x4c4b22), exe_u16(0x4c4b24), 0));
        draws.push_back(HallDraw::sprite(0x80010377u, 5, exe_u16(0x4c4af8), exe_u16(0x4c4afa), 0));
        int32_t lvl = campaign_death_script(player_i32(1, 0x2a), mission_index);
        uint32_t res = static_cast<uint32_t>(lvl) + 0x800004b0u;
        int32_t first = hr32(0x4c5570);
        draws.push_back(HallDraw::set_font(0x8001036cu));
        draws.push_back(HallDraw::draw_wrapped_scroll(first, 0x10, 0, 0x187, 0x85, 0xb, 0xb8, res));
        int32_t b_lines = measure_wrap_scroll(first, 0x10, 0, 0x187, 0x85, 0xb, 0xb8, res);
        hall_memory.set32(0x4c5568, static_cast<uint32_t>(b_lines));
        if (hr32(0x4c467c) != 0) { hall_memory.set32(0x4c467c, 0); hall_memory.set32(0x4c556c, static_cast<uint32_t>(b_lines)); }
    }
    if (hr16(0x4c55b8) != 0) {
        draws.push_back(HallDraw::sprite(0x80010377u, exe_u16(0x4c4b04), exe_u16(0x4c4af8), exe_u16(0x4c4afa), 0));
        draws.push_back(HallDraw::sprite(0x80010377u, 6, exe_u16(0x4c4b22), exe_u16(0x4c4b24), 0));
    }

    int32_t heroes_avail = hr32(0x4c47d4);
    constexpr std::array<int32_t, 4> kLockAddrs{0x4c4b4c, 0x4c4b76, 0x4c4ba0, 0x4c4bca};
    if (heroes_avail >= 0 && heroes_avail <= 3) {
        for (int32_t slot = heroes_avail; slot < 4; ++slot) {
            int32_t a = kLockAddrs[static_cast<size_t>(slot)];
            draws.push_back(HallDraw::sprite(0x80010376u, 0xf, exe_u16(a) - 0xc, exe_u16(a + 2) - 1, 0));
        }
    }

    for (int32_t slot = 0; slot < 4; ++slot) {
        if (hr32(0x4c47a0u + 4u * static_cast<uint32_t>(slot)) == 0 || heroes_avail <= slot) continue;
        int32_t r = 0x4c4b4e + 42 * slot;
        int32_t x1 = exe_u16(r - 2), y1 = exe_u16(r), x2 = exe_u16(r + 2), y2 = exe_u16(r + 4);
        draws.push_back(HallDraw::frame_rect(x1, y1, x2, y2, 1, 0xe));
        draws.push_back(HallDraw::frame_rect(x1 + 1, y1 + 1, x2 - 1, y2 - 1, 1, 0xe));
        if (hall_left_held_4c67c0 && hr8(0x4c55a8) != 0) {
            draws.push_back(HallDraw::fill_rect(0x180, 0x81, 0xc6, 0xc6, 0));
            int32_t bt = static_cast<int32_t>(leader_type_4c5588) - 0xc;
            if (bt >= 0 && bt <= 0x39) {
                int32_t bidx = tables.executable.byte(0x45e908 + bt);
                if (bidx < 11) {
                    uint32_t bres = static_cast<uint32_t>(bidx) + 0x800006abu;
                    draws.push_back(HallDraw::set_font(0x8001036cu));
                    draws.push_back(HallDraw::draw_wrapped_scroll(0, 0x10, 0, 0x187, 0x85, 0xb, 0xb8, bres));
                    (void)measure_wrap_scroll(0, 0x10, 0, 0x187, 0x85, 0xb, 0xb8, bres);
                }
            }
            draws.push_back(HallDraw::sprite(0x80010376u, 0x11, 0, 0, 0));
            int32_t hero_type = static_cast<int32_t>(leader_type_4c5588);
            int32_t hero_idx = hero_type - hr8(0x4c5584);
            draws.push_back(HallDraw::draw_centered_string_id(0x11b, 0x5f, 0x46, static_cast<uint32_t>(hero_type) + 0x8000015fu));
            draws.push_back(HallDraw::sprite(static_cast<uint32_t>(hero_type) + 0x800102e6u, 0, 0x127, 0x71, 0));
            int32_t hp = hall_max_hp_45b440(hero_type);
            int32_t hp_bar = scale_bar_40db10(hp, hp, 0x30);
            if (hp_bar != 0) draws.push_back(HallDraw::fill_rect(0x128, 0xa7, hp_bar, 4, 0x4d));
            int32_t mana = exe_i32(0x4bc518 + 184 * hero_type);
            if (mana != 0) {
                int32_t m_bar = scale_bar_40db10(mana, mana, 0x30);
                if (m_bar != 0) {
                    draws.push_back(HallDraw::sprite(0x80010376u, 0x13, 0, 0, 0));
                    draws.push_back(HallDraw::fill_rect(0x128, 0xb0, m_bar, 4, 0xf));
                }
            }
            hall_clear_item_slots_458f30(draws);
            int32_t roster_type = buf_i32(hero_roster_8b0a30, 640 * hero_idx);
            int32_t item_max = exe_i32(0x4bc53c + 184 * roster_type);
            if (item_max >= 0) {
                for (int32_t j = 0, ix = 0x111; j <= item_max; ++j, ix += 0x27) {
                    if (buf_i32(hero_roster_8b0a30, 640 * hero_idx + 0xba + 4 * j) != 0) {
                        int32_t cbase = 640 * (3 * hero_idx + j);
                        draws.push_back(HallDraw::sprite(static_cast<uint32_t>(buf_i32(hero_cargo_74d3e0, cbase + 0x52)),
                                                         buf_i32(hero_cargo_74d3e0, cbase + 8), ix, 0x12e, 0));
                    }
                }
            }
            draws.push_back(HallDraw::draw_centered_text(0x10b, 0x96, 0x13, std::to_string(exe_i32(0x4bc540 + 184 * hero_type))));
            draws.push_back(HallDraw::draw_centered_text(0x10b, 0x75, 0x13, std::to_string(exe_i32(0x4bc544 + 184 * hero_type))));
            draws.push_back(HallDraw::draw_centered_text(0x112, 0xbd, 0x12, std::to_string(hall_stat_armor_45a540(hero_idx))));
            int32_t exp = buf_i32(hero_roster_8b0a30, 640 * hero_idx + 0x11e);
            if (exp > 0) draws.push_back(HallDraw::draw_centered_text(0x139, 0xbe, 0xc, std::to_string(exp)));
            hall_clear_skill_grid_458e00(draws);
            std::array<int32_t, 12> sk{};
            for (int32_t k = 0; k < 12; ++k) sk[static_cast<size_t>(k)] = buf_i32(hero_roster_8b0a30, 640 * hero_idx + 0x102 + 4 * k);
            draw_skill_badges(hall_collect_skills_458e50(sk));
            draws.push_back(HallDraw::draw_centered_text(0x15b, 0xbe, 0x12, std::to_string(hall_stat_attack_45a0c0(hero_idx))));
            int32_t equip = buf_i32(hero_roster_8b0a30, 640 * hero_idx + 0x14e);
            int32_t eq_frame = ((equip & 2) != 0) ? 0x14 : (((equip & 1) != 0) ? 0x15 : (((equip & 4) != 0) ? 0x16 : 0x27));
            draws.push_back(HallDraw::sprite(0x80010376u, eq_frame, 0, 0, 0));
        } else {
            draws.push_back(HallDraw::fill_rect(0x127, 0x71, 0x32, 0x32, 0));
        }
    }

    int32_t pressed = hr32(0x4c5560);
    if (pressed == 0 || pressed == 9 || pressed == 0x10 || pressed == 0x11 || pressed == 0x20 || pressed == 0x21 || pressed == 0x22) {
        int32_t off = 42 * pressed;
        draws.push_back(HallDraw::sprite(0x80010377u, exe_u16(0x4c4864 + off), exe_u16(0x4c4858 + off), exe_u16(0x4c485a + off), 0));
        pressed = hr32(0x4c5560);
        if (pressed == 9) hall_memory.set16(0x4c55b4, 1);
        if (pressed == 0) hall_memory.set16(0x4c55ac, 1);
        if (pressed == 0x22) hall_memory.set16(0x4c55d0, 1);
    }
    if (pressed == 0x11) { hall_memory.set16(0x4c55b8, 0); hall_memory.set16(0x4c55bc, 1); }
    else if (pressed == 0x10) { hall_memory.set16(0x4c55b8, 1); hall_memory.set16(0x4c55bc, 0); }

    int32_t army_idx = hr32(0x4c5590);
    if (hr32(0x4c5598) != army_idx || army_idx == 0 || hr8(0x4c5564) != 0) {
        hall_memory.set32(0x4c5598, static_cast<uint32_t>(army_idx));
    }
    bool drew_blank_cover = false;
    if (hr8(0x4c55a8) == 0 && hr32(0x4c4810) == -1 && hr32(0x4c4818) == -1 && hr32(0x4c55a0) > 0) {
        if (hr32(0x4c4684) == 2) {
            drew_blank_cover = true;
        } else {
            int32_t skip = 0;
            uint32_t voff = static_cast<uint32_t>(0x284 * army_idx);
            if (hr8(0x76e38au + voff) != 0 && army_idx == 0 && hr32(0x76e490u + voff) == 0 && hr32(0x8b3430) == 0) {
                for (int guard = 0; guard < 2048; ++guard) {
                    skip += 1;
                    if (hr32(static_cast<uint32_t>(0x8b3430 + 4 * skip)) != 0) break;
                }
            }
            int32_t name_ent = hr32(static_cast<uint32_t>(0x76c210 + 4 * army_idx));
            std::string custom_name = read_cstr(entities.raw_bytes(), 640 * name_ent + 0x152);
            std::string disp_name = custom_name.empty()
                ? resolve_string(static_cast<uint32_t>(entities.type(name_ent)) + 0x8000015fu) : custom_name;
            write_hall_name(0x4dc7a0, disp_name);

            int32_t eff_ent = hr32(static_cast<uint32_t>(0x76c210 + 4 * (army_idx + skip)));
            if (hr8(0x4c5564) != 0) {
                draws.push_back(HallDraw::move_cursor(0x11b, 0x5f));
                draws.push_back(HallDraw::draw_text(read_cstr(entities.raw_bytes(), 640 * eff_ent + 0x152)));
                draws.push_back(HallDraw::draw_char(0x5f));
            } else {
                draws.push_back(HallDraw::draw_centered_text(0x11b, 0x5f, 0x46, read_hall_cstr(0x4dc7a0)));
            }
            int32_t eff_type = entities.type(eff_ent);
            draws.push_back(HallDraw::sprite(static_cast<uint32_t>(eff_type) + 0x800102e6u, 0, 0x127, 0x71, 0));
            int32_t hp = hall_max_hp_45b440(eff_type);
            int32_t hp_bar = scale_bar_40db10(hp, hp, 0x30);
            if (hp_bar != 0) draws.push_back(HallDraw::fill_rect(0x128, 0xa7, hp_bar, 4, 0x4d));
            int32_t mana = exe_i32(0x4bc518 + 184 * eff_type);
            if (mana != 0) {
                int32_t m_bar = scale_bar_40db10(mana, mana, 0x30);
                if (m_bar != 0) {
                    draws.push_back(HallDraw::sprite(0x80010376u, 0x13, 0, 0, 0));
                    draws.push_back(HallDraw::fill_rect(0x128, 0xb0, m_bar, 4, 0xf));
                }
            }
            hall_clear_item_slots_458f30(draws);
            int32_t item_max = exe_i32(0x4bc53c + 184 * eff_type);
            if (item_max >= 0) {
                for (int32_t j = 0, ix = 0x111; j <= item_max; ++j, ix += 0x27) {
                    int32_t cid = entities.int32(eff_ent, 0xba + 4 * j);
                    if (cid != 0) {
                        draws.push_back(HallDraw::sprite(static_cast<uint32_t>(entities.int32(cid, 0x52)),
                                                         entities.int32(cid, 8), ix, 0x12e, 0));
                    }
                }
            }
            int32_t active_before = 0;
            for (int32_t k = 0; k < army_idx; ++k) {
                if (hr32(static_cast<uint32_t>(0x8b3430 + 4 * k)) == 1) active_before += 1;
            }
            draws.push_back(HallDraw::draw_centered_text(0x133, 0x170, 0x1a, std::to_string(active_before + 1)));
            draws.push_back(HallDraw::draw_centered_text(0x10b, 0x96, 0x13, std::to_string(exe_i32(0x4bc540 + 184 * eff_type))));
            draws.push_back(HallDraw::draw_centered_text(0x10b, 0x75, 0x13, std::to_string(exe_i32(0x4bc544 + 184 * eff_type))));
            draws.push_back(HallDraw::draw_centered_text(0x112, 0xbd, 0x12, std::to_string(stat_armor(eff_ent))));
            int32_t exp = entities.int32(eff_ent, 0x11e);
            if (exp > 0) draws.push_back(HallDraw::draw_centered_text(0x139, 0xbe, 0xc, std::to_string(exp)));
            hall_clear_skill_grid_458e00(draws);
            std::array<int32_t, 12> sk{};
            for (int32_t k = 0; k < 12; ++k) sk[static_cast<size_t>(k)] = entities.int32(eff_ent, 0x102 + 4 * k);
            draw_skill_badges(hall_collect_skills_458e50(sk));
            draws.push_back(HallDraw::draw_centered_text(0x15b, 0xbe, 0x12, std::to_string(unit_hud_attack(eff_ent))));
            int32_t equip = entities.int32(eff_ent, 0x14e);
            int32_t eq_frame = ((equip & 2) != 0) ? 0x14 : (((equip & 1) != 0) ? 0x15 : (((equip & 4) != 0) ? 0x16 : 0x27));
            draws.push_back(HallDraw::sprite(0x80010376u, eq_frame, 0, 0, 0));
        }
    }

    if (drew_blank_cover || hr32(0x4c4684) == 2 || hr32(0x4c55a0) == 0) {
        draws.push_back(HallDraw::sprite(0x80010376u, 0xe, 0, 0, 0));
        draws.push_back(HallDraw::sprite(0x80010376u, 0x27, 0, 0, 0));
        if (hr8(0x4c55a8) == 0) { hall_clear_item_slots_458f30(draws); hall_clear_skill_grid_458e00(draws); }
    }

    pressed = hr32(0x4c5560);
    if ((pressed == 0xa || pressed == 0xb) && hr32(0x4c55a0) > 1) {
        draws.push_back(HallDraw::sprite(0x80010376u, exe_u16(0x4c4864 + 42 * pressed), 0, 0, 0));
        pressed = hr32(0x4c5560);
    }
    if (pressed >= 0xe && pressed <= 0xf) {
        draws.push_back(HallDraw::sprite(0x80010376u, exe_u16(0x4c4864 + 42 * pressed), 0, 0, 0));
    }

    bool m_quit = hr16(0x4c55b4) != 0, m_cont = hr16(0x4c55ac) != 0;
    bool m_disc = hr16(0x4c55d4) != 0, m_menu = hr16(0x4c55d0) != 0;
    if (m_quit || m_cont || m_disc || m_menu) {
        draws.push_back(HallDraw::set_font(0x8001036cu));
        if (m_quit || m_cont) draws.push_back(HallDraw::stone_panel(0x8005004bu, 0xc9, 0xc8, 4, 0xb));
        else draws.push_back(HallDraw::stone_panel(0x8005004bu, 0xc9, 0xc8, 5, 0xc));
        draws.push_back(HallDraw::move_cursor(0xe2, 0xdc));
        if (m_cont) draws.push_back(HallDraw::draw_string_id(0x80000000u));
        else if (m_quit) draws.push_back(HallDraw::draw_string_id(0x80000402u));
        else if (m_disc) {
            draws.push_back(HallDraw::draw_string_id(0x8000040fu));
            draws.push_back(HallDraw::move_cursor(0xe2, 0xe7)); draws.push_back(HallDraw::draw_string_id(0x80000410u));
            draws.push_back(HallDraw::move_cursor(0xe2, 0xf2)); draws.push_back(HallDraw::draw_string_id(0x80000411u));
        } else {
            draws.push_back(HallDraw::draw_string_id(0x80000412u));
            draws.push_back(HallDraw::move_cursor(0xe2, 0xe7)); draws.push_back(HallDraw::draw_string_id(0x80000413u));
            draws.push_back(HallDraw::move_cursor(0xe2, 0xf2)); draws.push_back(HallDraw::draw_string_id(0x80000414u));
        }
        int32_t yes_x = (m_quit || m_cont) ? 0xe7 : 0xfb;
        int32_t yes_y = (m_quit || m_cont) ? 0xfa : 0x10e;
        int32_t no_x = (m_quit || m_cont) ? 0x13d : 0x151;
        draws.push_back(HallDraw::move_cursor(yes_x, yes_y));
        bool hov1 = hr16(0x749542) == 1 || hr16(0x749540) == 1 || hr16(0x8b5430) == 1 || hr16(0x76c200) == 1;
        bool hov2 = hr16(0x749542) == 2 || hr16(0x749540) == 2 || hr16(0x8b5430) == 2 || hr16(0x76c200) == 2;
        if (hov1) {
            draws.push_back(HallDraw::set_font(0x8001036du)); draws.push_back(HallDraw::draw_string_id(0x80000404u));
            draws.push_back(HallDraw::move_cursor(no_x, yes_y));
            draws.push_back(HallDraw::set_font(0x8001036cu)); draws.push_back(HallDraw::draw_string_id(0x80000405u));
        } else if (hov2) {
            draws.push_back(HallDraw::set_font(0x8001036cu)); draws.push_back(HallDraw::draw_string_id(0x80000404u));
            draws.push_back(HallDraw::move_cursor(no_x, yes_y));
            draws.push_back(HallDraw::set_font(0x8001036du)); draws.push_back(HallDraw::draw_string_id(0x80000405u));
            draws.push_back(HallDraw::set_font(0x8001036cu));
        } else {
            draws.push_back(HallDraw::draw_string_id(0x80000404u));
            draws.push_back(HallDraw::move_cursor(no_x, yes_y)); draws.push_back(HallDraw::draw_string_id(0x80000405u));
        }
    }

    for (int32_t slot = 0, vx = 0xf; slot < 8; ++slot, vx += 0x4d) {
        if (hr32(0x4c4700u + 4u * static_cast<uint32_t>(slot)) == 0) {
            int32_t r = 0x4c4884 + 42 * slot;
            draws.push_back(HallDraw::sprite(0x80010376u, 0xf, exe_u16(r - 2) - 0xc, exe_u16(r) - 1, 0));
        } else {
            uint32_t vbase = 0x76e210u + 0x284u * static_cast<uint32_t>(slot);
            int32_t vtype = hr32(vbase);
            std::string cname = read_hall_cstr(vbase + 0x152u);
            write_hall_name(0x4dc770, cname.empty() ? resolve_string(static_cast<uint32_t>(vtype) + 0x8000015fu) : cname);
            draws.push_back(HallDraw::draw_centered_text(vx, 0x3b, 0x47, read_hall_cstr(0x4dc770)));
            draws.push_back(HallDraw::sprite(static_cast<uint32_t>(vtype) + 0x800102e6u, 0, vx + 0xb, 4, 0));

            int32_t insp = hr32(0x4c4810);
            if (insp != -1) {
                uint32_t ibase = static_cast<uint32_t>(0x76e210 + 0x284 * insp);
                int32_t itype = hr32(ibase);
                std::string icname = read_hall_cstr(ibase + 0x152u);
                write_hall_name(0x4dc770, icname.empty() ? resolve_string(static_cast<uint32_t>(itype) + 0x8000015fu) : icname);
                draws.push_back(HallDraw::draw_centered_text(0x11b, 0x5f, 0x46, read_hall_cstr(0x4dc770)));
                draws.push_back(HallDraw::sprite(static_cast<uint32_t>(itype) + 0x800102e6u, 0, 0x127, 0x71, 0));
                int32_t hp = hall_max_hp_45b440(itype);
                int32_t hp_bar = scale_bar_40db10(hp, hp, 0x30);
                if (hp_bar != 0) draws.push_back(HallDraw::fill_rect(0x128, 0xa7, hp_bar, 4, 0x4d));
                int32_t mana = exe_i32(0x4bc518 + 184 * itype);
                if (mana != 0) {
                    int32_t m_bar = scale_bar_40db10(mana, mana, 0x30);
                    if (m_bar != 0) {
                        draws.push_back(HallDraw::sprite(0x80010376u, 0x13, 0, 0, 0));
                        draws.push_back(HallDraw::fill_rect(0x128, 0xb0, m_bar, 4, 0xf));
                    }
                }
                hall_clear_item_slots_458f30(draws);
                int32_t item_max = exe_i32(0x4bc53c + 184 * itype);
                if (item_max >= 0) {
                    for (int32_t j = 0, ix = 0x111; j <= item_max; ++j, ix += 0x27) {
                        if (hr32(ibase + 0xbau + 4u * static_cast<uint32_t>(j)) != 0) {
                            uint32_t caddr = static_cast<uint32_t>(0x768600 + 640 * (3 * insp + j));
                            draws.push_back(HallDraw::sprite(static_cast<uint32_t>(hr32(caddr + 0x52u)), hr32(caddr + 8u), ix, 0x12e, 0));
                        }
                    }
                }
                draws.push_back(HallDraw::draw_centered_text(0x10b, 0x96, 0x13, std::to_string(exe_i32(0x4bc540 + 184 * itype))));
                draws.push_back(HallDraw::draw_centered_text(0x10b, 0x75, 0x13, std::to_string(exe_i32(0x4bc544 + 184 * itype))));
                draws.push_back(HallDraw::draw_centered_text(0x112, 0xbd, 0x12, std::to_string(hall_stat_armor_45a3c0(insp))));
                int32_t exp = hr32(ibase + 0x11eu);
                if (exp > 0) draws.push_back(HallDraw::draw_centered_text(0x139, 0xbe, 0xc, std::to_string(exp)));
                hall_clear_skill_grid_458e00(draws);
                std::array<int32_t, 12> sk{};
                for (int32_t k = 0; k < 12; ++k) sk[static_cast<size_t>(k)] = hr32(ibase + 0x102u + 4u * static_cast<uint32_t>(k));
                draw_skill_badges(hall_collect_skills_458e50(sk));
                draws.push_back(HallDraw::draw_centered_text(0x15b, 0xbe, 0x12, std::to_string(hall_stat_attack_45a1c0(insp))));
                int32_t equip = hr32(ibase + 0x14eu);
                int32_t eq_frame = ((equip & 2) != 0) ? 0x14 : (((equip & 1) != 0) ? 0x15 : (((equip & 4) != 0) ? 0x16 : 0x27));
                draws.push_back(HallDraw::sprite(0x80010376u, eq_frame, 0, 0, 0));
            }
        }
    }

    if (hr32(0x4c4684) == 2) {
        int32_t cap = hr8(0x4c47fc) - 0x5a;
        for (int32_t slot = 0, dx = 0xf; slot < 8; ++slot, dx += 0x4d) {
            int32_t occ = hr32(0x4c4740u + 4u * static_cast<uint32_t>(slot));
            if (occ != 0 && cap > slot) {
                uint32_t dbase = 0x8af630u + 640u * static_cast<uint32_t>(slot);
                int32_t dtype = hr32(dbase);
                std::string cname = read_hall_cstr(dbase + 0x152u);
                write_hall_name(0x4dc740, cname.empty() ? resolve_string(static_cast<uint32_t>(dtype) + 0x8000015fu) : cname);
                int32_t r = 0x4c4bf6 + 42 * slot;
                draws.push_back(HallDraw::sprite(0x80010376u, 0x12, exe_u16(r - 2) - 0xc, exe_u16(r) - 1, 0));
                draws.push_back(HallDraw::draw_centered_text(dx, 0x1cd, 0x47, read_hall_cstr(0x4dc740)));
                draws.push_back(HallDraw::sprite(static_cast<uint32_t>(dtype) + 0x800102e6u, 0, dx + 0xb, 0x196, 0));

                int32_t insp = hr32(0x4c4818);
                if (insp != -1 && cap > insp) {
                    uint32_t ibase = static_cast<uint32_t>(0x8af630 + 640 * insp);
                    int32_t itype = hr32(ibase);
                    std::string icname = read_hall_cstr(ibase + 0x152u);
                    write_hall_name(0x4dc740, icname.empty() ? resolve_string(static_cast<uint32_t>(itype) + 0x8000015fu) : icname);
                    draws.push_back(HallDraw::draw_centered_text(0x11b, 0x5f, 0x46, read_hall_cstr(0x4dc740)));
                    draws.push_back(HallDraw::sprite(static_cast<uint32_t>(itype) + 0x800102e6u, 0, 0x127, 0x71, 0));
                    int32_t hp = hall_max_hp_45b440(itype);
                    int32_t hp_bar = scale_bar_40db10(hp, hp, 0x30);
                    if (hp_bar != 0) draws.push_back(HallDraw::fill_rect(0x128, 0xa7, hp_bar, 4, 0x4d));
                    int32_t mana = exe_i32(0x4bc518 + 184 * itype);
                    if (mana != 0) {
                        int32_t src_ent = hr32(static_cast<uint32_t>(0x4c46c0 + 4 * insp));
                        int32_t src_mana = exe_i32(0x4bc518 + 184 * entities.type(src_ent));
                        int32_t m_bar = scale_bar_40db10(mana, src_mana, 0x30);
                        if (m_bar != 0) {
                            draws.push_back(HallDraw::sprite(0x80010376u, 0x13, 0, 0, 0));
                            draws.push_back(HallDraw::fill_rect(0x128, 0xb0, m_bar, 4, 0xf));
                        }
                    }
                    hall_clear_item_slots_458f30(draws);
                    int32_t item_max = exe_i32(0x4bc53c + 184 * itype);
                    if (item_max >= 0) {
                        for (int32_t j = 0, ix = 0x111; j <= item_max; ++j, ix += 0x27) {
                            if (hr32(ibase + 0xbau + 4u * static_cast<uint32_t>(j)) != 0) {
                                uint32_t caddr = static_cast<uint32_t>(0x743940 + 640 * (3 * insp + j));
                                draws.push_back(HallDraw::sprite(static_cast<uint32_t>(hr32(caddr + 0x52u)), hr32(caddr + 8u), ix, 0x12e, 0));
                            }
                        }
                    }
                    draws.push_back(HallDraw::draw_centered_text(0x10b, 0x96, 0x13, std::to_string(exe_i32(0x4bc540 + 184 * itype))));
                    draws.push_back(HallDraw::draw_centered_text(0x10b, 0x75, 0x13, std::to_string(exe_i32(0x4bc544 + 184 * itype))));
                    draws.push_back(HallDraw::draw_centered_text(0x112, 0xbd, 0x12, std::to_string(hall_stat_armor_45a480(insp))));
                    int32_t exp = hr32(ibase + 0x11eu);
                    if (exp > 0) draws.push_back(HallDraw::draw_centered_text(0x139, 0xbe, 0xc, std::to_string(exp)));
                    hall_clear_skill_grid_458e00(draws);
                    std::array<int32_t, 12> sk{};
                    for (int32_t k = 0; k < 12; ++k) sk[static_cast<size_t>(k)] = hr32(ibase + 0x102u + 4u * static_cast<uint32_t>(k));
                    draw_skill_badges(hall_collect_skills_458e50(sk));
                    draws.push_back(HallDraw::draw_centered_text(0x15b, 0xbe, 0x12, std::to_string(hall_stat_attack_45a2c0(insp))));
                    int32_t equip = hr32(ibase + 0x14eu);
                    int32_t eq_frame = ((equip & 2) != 0) ? 0x14 : (((equip & 1) != 0) ? 0x15 : (((equip & 4) != 0) ? 0x16 : 0x27));
                    draws.push_back(HallDraw::sprite(0x80010376u, eq_frame, 0, 0, 0));
                }
            } else if (hr32(0x4c4684) == 2 && occ == 0 && cap > slot) {
                int32_t r = 0x4c4bf6 + 42 * slot;
                draws.push_back(HallDraw::sprite(0x80010376u, 0xf, exe_u16(r - 2) - 0xc, exe_u16(r) - 1, 0));
            }
        }
    }

    if (hr16(0x4c55b0) != 0) {
        draws.push_back(HallDraw::set_font(0x8001036cu));
        draws.push_back(HallDraw::stone_panel(0x8005004bu, 0xc9, 0xc8, 7, 0xb));
        draws.push_back(HallDraw::draw_wrapped_box(0, 0xdd, 0xdc, 0x10, 0x90, 0x80000437u));
        (void)measure_wrap_box(0, 0xdd, 0xdc, 0x10, 0x90, 0x80000437u);
        return draws;
    }

    hall_tooltip_45bcf0(cursor_x, cursor_y, resolve_string);
    if (command_bar.display_count != 0) {
        draws.push_back(HallDraw::move_cursor(0x6a, 0x183));
        if (command_bar.display_offset != 0) {
            draws.push_back(HallDraw::draw_string_id(static_cast<uint32_t>(command_bar.display_offset)));
        } else {
            draws.push_back(HallDraw::draw_text(read_cstr(command_bar.display_entries, 0, 0x5a)));
        }
        if (command_bar.display_count > 0) {
            command_bar.display_count -= 1;
            if (command_bar.display_count < 1) reset_hud_display();
        }
    }
    return draws;
}

} // namespace ww2
