#include "world.hpp"

#include <algorithm>
#include <cstdlib>

namespace ww2 {

int32_t MovementWorld::unit_role_class(int32_t e) const {
    int32_t w = tables.executable.int16(0x4bc586 + 184 * entities.type(e));
    if ((w & 0x80) != 0) return 0;
    if ((w & 0x100) != 0) return 2;
    if ((w & 0x200) != 0) return 3;
    return (w & 0x40) != 0 ? 1 : 4;
}

int32_t MovementWorld::unit_stealth_tier(int32_t e) const {
    int32_t v = entities.int32(e, 0x126);
    if (v == 5) return 5;
    int32_t f14e = entities.int32(e, 0x14e);
    if ((f14e & 5) != 0) v += 1;
    if ((f14e & 0x1000000) != 0) v = 1;
    if ((entities.int8(e, 0x48) & 4) != 0) v = 3;
    return std::min<int32_t>(v, 4);
}

bool MovementWorld::is_carried_in_vehicle(int32_t e) const {
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(cur) == 2) {
            for (int32_t slot = 0; slot < 4; ++slot) {
                if (entities.int32(cur, 0xba + 4 * slot) == e) return true;
            }
        }
        cur = entities.int32(cur, 0x96);
    }
    return false;
}

bool MovementWorld::no_enemy_of_role(int32_t role, int32_t side) const {
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(cur) == 1 && unit_role_class(cur) == role) {
            int32_t owner = entities.int32(cur, 0x4a);
            if (owner != side && owner >= 1 && owner <= 8) {
                if ((entities.flags(cur) & 0x20) != 0) {
                    if (is_carried_in_vehicle(cur)) return false;
                } else if (unit_stealth_tier(cur) != 4 || (entities.flags(cur) & 0x800) != 0) {
                    return false;
                }
            }
        }
        cur = entities.int32(cur, 0x96);
    }
    return true;
}

bool MovementWorld::no_enemy_of_caster_level(int32_t level, int32_t side) const {
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(cur) == 1 && caster_level(cur) == level) {
            int32_t owner = entities.int32(cur, 0x4a);
            if (owner != side && owner >= 1 && owner <= 8) {
                if ((entities.flags(cur) & 0x20) != 0) {
                    if (is_carried_in_vehicle(cur)) return false;
                } else if (unit_stealth_tier(cur) != 4 || (entities.flags(cur) & 0x800) != 0) {
                    return false;
                }
            }
        }
        cur = entities.int32(cur, 0x96);
    }
    return true;
}

bool MovementWorld::no_wild_units_remain() const {
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(cur) == 1 && entities.type(cur) < 0xc) {
            if ((entities.flags(cur) & 0x20) == 0) {
                if (unit_stealth_tier(cur) != 4 || (entities.flags(cur) & 0x800) != 0) return false;
            }
        }
        cur = entities.int32(cur, 0x96);
    }
    return true;
}

bool MovementWorld::side_has_no_entities(int32_t side) const {
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        int32_t c = entities.category(cur);
        if (c >= 1 && c <= 3 && entities.int32(cur, 0x4a) == side) return false;
        cur = entities.int32(cur, 0x96);
    }
    return true;
}

bool MovementWorld::leader_at_level_goal(int32_t side) const {
    int32_t leader = players.int32(side, 0x37e) & 0xffff;
    if (leader == 0) return false;
    return std::abs(entities.x(leader) - level_goal_cell.x) <= 2 &&
           std::abs(entities.y(leader) - level_goal_cell.y) <= 2;
}

bool MovementWorld::evaluate_objective(int32_t side_index, int32_t obj) {
    const ExecutableImage& image = tables.executable;
    int32_t side = side_index + 1;
    mission_branch_4b3040 = 0;
    mission_flag_4b3044 = 0;
    int32_t script = death_script;

    if (script == 9 && mission_flag_5ea0 == 0) return false;

    uint32_t req_res = static_cast<uint32_t>(image.int32(obj));
    uint32_t cur_res = static_cast<uint32_t>(players.int32(side, 0x2f2));
    if (cur_res < req_res) return false;

    for (int32_t b = 0; b < 0x2d; ++b) {
        int32_t req = image.byte(obj + 4 + b);
        if (req > players.int32(side, 0x36 + 4 * b)) return false;
    }

    for (int32_t i = 0; i < 4; ++i) {
        uint8_t r = image.byte(obj + 0x31 + i);
        if (r != 0xff && !no_enemy_of_role(r, side)) return false;
    }

    for (int32_t i = 0; i < 3; ++i) {
        uint8_t l = image.byte(obj + 0x35 + i);
        if (l != 0xff && !no_enemy_of_caster_level(l, side)) {
            mission_branch_4b3040 = 0;
            return false;
        }
    }

    if (image.byte(obj + 0x104) != 0 && !no_wild_units_remain()) return false;

    for (int32_t t = 0; t < 0x68; ++t) {
        int32_t req = image.byte(obj + 0x38 + t);
        int32_t cur = players.int32(side, 0x106 + 4 * t);
        if (req > cur && cur >= 0 && req != 0) return false;
    }

    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        int32_t cat = entities.category(cur), typ = entities.type(cur);
        if (cat == image.byte(obj + 0xa0) && typ == image.byte(obj + 0xa1)) {
            if (script == 0x1c) {
                script_entity_4d2778 = cur;
                if (entities.int32(cur, 0x4a) == 0 && entities.int32(cur, 0xca) == 0 && (entities.flags(cur) & 0x20) == 0) {
                    return true;
                }
            }
            if (script == 0x2e && entities.int32(cur, 0x4a) == local_player && entities.int32(cur, 0xca) > 0) {
                return true;
            }
            if ((entities.flags(cur) & 0x20) == 0 || is_carried_in_vehicle(cur)) return false;
        } else if (script == 0x1c && script_entity_4d2778 != 0) {
            if (entities.type(script_entity_4d2778) == 0 && entities.int32(script_entity_4d2778, 0x4a) == 0) {
                mission_flag_6180 = 1;
                return false;
            }
        }
        if (cat == image.byte(obj + 0xa2) && typ == image.byte(obj + 0xa3)) {
            if ((entities.flags(cur) & 0x20) == 0 || is_carried_in_vehicle(cur)) return false;
        }
        if (cat == image.byte(obj + 0xa4) && typ == image.byte(obj + 0xa5)) {
            if ((entities.flags(cur) & 0x20) == 0 || is_carried_in_vehicle(cur)) return false;
        }
        cur = entities.int32(cur, 0x96);
    }

    if (image.byte(obj + 0xa6) != 0) {
        int32_t leader = players.int32(side, 0x37e);
        int32_t lx = entities.x(leader), ly = entities.y(leader);
        bool reached = false;
        switch (script) {
        case 5: reached = (lx >= 1 && lx <= 4 && ly >= 0x31 && ly <= 0x35); break;
        case 0x2a: reached = (lx >= 0x78 && lx <= 0x7b && ly >= 0x14 && ly <= 0x17); break;
        case 0x2c: if (lx >= 0x78 && lx <= 0x7b && ly >= 0x38 && ly <= 0x3a) reached = true; break;
        case 0x30: reached = (lx >= 0x61 && lx <= 0x66 && ly >= 0x63 && ly <= 0x68); break;
        default: reached = leader_at_level_goal(side); break;
        }
        if (!reached) {
            mission_branch_4b3040 = 0;
            mission_flag_4b3044 = 0;
            return false;
        }
        if (script == 5 || script == 0x2a || script == 0x2c) {
            uint8_t b = image.byte(obj + 0x106);
            if (b != 0) mission_branch_4b3040 = b;
            if (mission_flag_4b3044 != 0) mission_branch_4b3040 = static_cast<uint8_t>(mission_branch_4b3040 + 1);
        }
    }

    for (int32_t ebp = 0; ebp < 3; ++ebp) {
        uint8_t target_level = image.byte(obj + 0x101 + ebp);
        if (target_level == 0xff) continue;
        int32_t enemy_side = ebp + 2;
        int32_t leader = players.int32(enemy_side, 0x37e);
        int32_t level = tutorial_mode ? 2 : caster_level(leader);
        bool skip_other = !tutorial_mode && level == 0 && players.int32(enemy_side, 0x2a) == 0;
        auto check_enemy_side = [&]() -> bool {
            if (players.int32(enemy_side, 0x376) != 0) {
                mission_branch_4b3040 = 0;
                return false;
            }
            if (script == 0xf) {
                int32_t c = live_entity_head, st = 0;
                while (c != 0 && st < 2048) {
                    st += 1;
                    if (entities.category(c) == 3 && entities.type(c) == 0) return false;
                    c = entities.int32(c, 0x96);
                }
            } else if (script == 0x2a) {
                uint8_t b = image.byte(obj + 0x106);
                if (b != 0) mission_branch_4b3040 = static_cast<uint8_t>(b + 1);
            }
            return true;
        };
        if (static_cast<int32_t>(target_level) == level) {
            if (!check_enemy_side()) return false;
        } else if (!skip_other) {
            for (int32_t j = 0; j < 3; ++j) {
                if (static_cast<int32_t>(image.byte(obj + 0x101 + j)) == level) {
                    if (!check_enemy_side()) return false;
                }
            }
        }
    }

    for (int32_t i = 0; i < 10; ++i) {
        int32_t base = obj + 0xa7 + 9 * i;
        uint8_t kind = image.byte(base);
        if (kind == 0xff) continue;
        int32_t want_type = image.byte(base + 1);
        int32_t cx = -50, cy = -50;
        if (image.byte(base + 7) != 0) {
            cx = level_goal_cell.x; cy = level_goal_cell.y;
        } else {
            int32_t a_cat = image.int16(base + 2), a_type = image.int16(base + 4);
            int32_t c = live_entity_head, st = 0;
            while (c != 0 && st < 2048) {
                st += 1;
                if (entities.category(c) == a_cat && entities.type(c) == a_type) {
                    cx = entities.x(c); cy = entities.y(c);
                    if (entities.category(c) == 3) {
                        auto sz = tables.building_size(entities.type(c));
                        cx += sz.width / 2; cy += sz.height / 2;
                    }
                    break;
                }
                c = entities.int32(c, 0x96);
            }
        }
        int32_t r = image.byte(base + 8);
        int32_t x0 = cx - r, y0 = cy - r, span = 2 * r;
        int32_t count = 0;
        if (span > 0) {
            for (int32_t dy = span; dy >= 1; --dy) {
                int32_t py = y0 + dy;
                if (py < 0 || py > height - 1) continue;
                for (int32_t dx = span; dx >= 1; --dx) {
                    int32_t px = x0 + dx;
                    if (px < 0 || px > width - 1) continue;
                    int32_t e = occupants[static_cast<size_t>(py * 128 + px)], st = 0;
                    while (e != 0 && st < 2048) {
                        st += 1;
                        int32_t ec = entities.category(e);
                        switch (kind) {
                        case 1:
                            if (ec == 1 && entities.type(e) == want_type) {
                                count += 1;
                            } else if (ec == 2) {
                                for (int32_t slot = 0; slot < 4; ++slot) {
                                    int32_t p = entities.int32(e, 0xba + 4 * slot);
                                    if (entities.type(p) == want_type) count += 1;
                                }
                            }
                            break;
                        case 2:
                            if (ec == 2 && entities.type(e) == want_type) count += 1;
                            break;
                        case 3:
                            if (ec == 3 && entities.type(e) == want_type) count += 1;
                            break;
                        case 6: case 7:
                            if ((ec == 6 || ec == 7) && entities.type(e) == want_type) {
                                count += 1;
                            } else if (ec == 1) {
                                for (int32_t slot = 0; slot < 4; ++slot) {
                                    if (entities.type(entities.int32(e, 0xba + 4 * slot)) == want_type) count += 1;
                                }
                            } else if (ec == 2) {
                                for (int32_t slot = 0; slot < 4; ++slot) {
                                    int32_t p = entities.int32(e, 0xba + 4 * slot);
                                    for (int32_t s2 = 0; s2 < 4; ++s2) {
                                        if (entities.type(entities.int32(p, 0xba + 4 * s2)) == want_type) count += 1;
                                    }
                                }
                            }
                            break;
                        default: break;
                        }
                        e = entities.next_occupant(e, px, py);
                    }
                }
            }
        }
        if (static_cast<int32_t>(image.byte(base + 6)) > count) {
            mission_branch_4b3040 = 0;
            return false;
        }
        if (script == 5) {
            uint8_t b = image.byte(obj + 0x106);
            if (b != 0) mission_branch_4b3040 = static_cast<uint8_t>(b + 1);
        }
    }

    if (image.byte(obj + 0x105) != 0xff) {
        int32_t c = live_entity_head, st = 0;
        while (c != 0 && st < 2048) {
            st += 1;
            if (entities.category(c) != 0 && entities.int32(c, 0x4a) == 10) {
                bool vis = (entities.flags(c) & 0x20) == 0;
                if (script == 6) {
                    if (entities.type(c) == 0x62 && vis) return false;
                } else if (script == 0x27) {
                    if (entities.type(c) == 0x61 && vis) return false;
                } else if (vis) {
                    return false;
                }
            }
            c = entities.int32(c, 0x96);
        }
    }
    return true;
}

} // namespace ww2
