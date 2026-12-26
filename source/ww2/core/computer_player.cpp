#include "world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

namespace ww2 {

// ===== AI block lifecycle =====

void MovementWorld::reset_computer_player(int32_t side) {
    if (side < 0 || side >= 12) return;
    if (side >= 1 && side <= 8) players.set_int32(side, 0x32e, players.int32(side, 0x32e) & ~2);
    size_t s = static_cast<size_t>(side);
    computer_player_mode[s] = 0;
    computer_player_side[s] = 0xff;
    computer_player_flags[s] = 0;
    ai_attack_ready[s] = 0;
    ai_slot_mask[s] = 0;
    ai_tech_mask[s] = 0;
    ai_enhance_mask[s] = 0;
    ai_target_03[s].fill(-1);
    ai_slot_disabled[s].fill(0);
    ai_slot_base_weight[s].fill(0);
    ai_slot_bonus_weight[s].fill(0);
    ai_slot_entities[s].fill(0);
    ai_build_plans[s].clear();
    ai_attack_enabled[s] = 0;
    ai_cyber_pending[s] = 0;
    ai_target_18[s].fill(-1);
}

void MovementWorld::init_computer_player(int32_t side, int32_t mode, int32_t flags, int32_t attack_enabled, bool apply_unit_stances) {
    if (side < 0 || side >= 12) return;
    size_t s = static_cast<size_t>(side);
    computer_player_side[s] = side;
    int32_t resolved_mode = init_computer_player_weights(side, mode);
    computer_player_mode[s] = resolved_mode;
    computer_player_flags[s] = flags;
    ai_slot_mask[s] = 0;
    ai_attack_ready[s] = 0;
    ai_cyber_pending[s] = 0;
    ai_target_03[s].fill(-1);
    ai_target_18[s].fill(-1);
    if ((side >= 1 && side <= 8) || (side >= 9 && side <= 11)) {
        players.set_int32(side, 0x32e, (players.int32(side, 0x32e) | 2) & ~1);
    }
    if (apply_unit_stances && side > 0) {
        int32_t u = players.int32(side, 0x39a), steps = 0;
        while (u != 0 && steps < 2048) {
            steps += 1;
            set_flag(u, 0x14e, 0x10, (flags & 0x10) != 0);
            set_flag(u, 0x14e, 0x08, (flags & 0x01) == 0);
            u = entities.int32(u, 0x76);
        }
    }
    ai_attack_enabled[s] = attack_enabled & 0xff;
}

int32_t MovementWorld::init_computer_player_weights(int32_t side, int32_t mode) {
    if (side <= 0 || side >= 12) return mode;
    int32_t faction = players.int32(side, 0x2a);
    if (mode != 0 && mode != 1) {
        int32_t leader = players.int32(side, 0x37e);
        if (leader != 0) entities.set_int32(leader, 0x17e, 0xf);
    }
    const ExecutableImage& image = tables.executable;
    if (faction >= 0 && faction <= 4) {
        int32_t start = image.int32(0x4cf08c + 4 * faction);
        int32_t end = image.int32(0x4cf09c + 4 * faction);
        if (start < end) {
            int32_t row_base = 30 * (faction + 4 * mode);
            for (int32_t i = 0; i < (end - start); ++i) {
                int32_t slot = start + i;
                if (slot >= 0 && slot < 160) {
                    ai_slot_base_weight[static_cast<size_t>(side)][static_cast<size_t>(slot)] = image.int32(0x4cd128 + 4 * (row_base + i));
                    ai_slot_bonus_weight[static_cast<size_t>(side)][static_cast<size_t>(slot)] = 0;
                }
            }
        }
    }
    if (side >= 1 && side <= 8) ensure_hq_plan(side);
    return mode;
}

void MovementWorld::ensure_hq_plan(int32_t side) {
    if (side <= 0 || side >= 12) return;
    int32_t hq_type = -1;
    switch (players.int32(side, 0x2a)) {
    case 1: hq_type = 0x01; break;
    case 2: hq_type = 0x0b; break;
    case 3: hq_type = 0x16; break;
    case 4: hq_type = 0x20; break;
    default: return;
    }
    if (!has_building_of_kind(side, hq_type, true)) ai_slot_mask[static_cast<size_t>(side)] |= 2;
}

void MovementWorld::computer_players_frame() {
    for (int32_t i = 0; i < 12; ++i) {
        int32_t side = computer_player_side[static_cast<size_t>(i)];
        if (side >= 0 && side < 12) computer_player_frame(side);
    }
}

void MovementWorld::computer_player_frame(int32_t side) {
    if (side < 0 || side >= 12) return;
    switch (computer_player_mode[static_cast<size_t>(side)]) {
    case 0:
        if (side > 0 && (players.int32(side, 0x32e) & 2) != 0) {
            ai_attack_coordinator(side);
            ai_tactical(side);
        }
        break;
    case 1: ai_wildlife(side); break;
    case 2: ai_tactical(side); break;
    case 3: case 4: case 5: case 6: case 7:
        ai_attack_coordinator(side);
        ai_production_pass(side);
        ai_tactical(side);
        break;
    case 8: ai_wander_engage(side); break;
    default: break;
    }
}

// ===== Line-crossing helpers =====

bool MovementWorld::line_crosses_void(Cell from, Cell to) const {
    if (terrain_class(to.x, to.y) == 0) return true;
    Cell p = from;
    int32_t steps = 0;
    while ((p.x != to.x || p.y != to.y) && steps < 512) {
        steps += 1;
        if (terrain_class(p.x, p.y) == 0) return true;
        int32_t dir = Direction::choose(p.x, p.y, to.x, to.y);
        p = Cell(static_cast<int16_t>(p.x + kDirectionDeltas[dir].first),
                 static_cast<int16_t>(p.y + kDirectionDeltas[dir].second));
    }
    return false;
}

// ===== Mode 8 & Mode 1 wildlife =====

void MovementWorld::ai_wander_engage(int32_t side) {
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 4096) {
        steps += 1;
        int32_t next = entities.int32(e, 0x96);
        if (entities.category(e) == 1 && entities.int32(e, 0x4a) == side) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7) {
                if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                if ((entities.int32(e, 0x14e) & 8) == 0 && (entities.flags(e) & 2) == 0) {
                    (void)auto_engage_target(e);
                }
            }
        }
        e = next;
    }
}

int32_t MovementWorld::find_nearest_wildlife_resource(int32_t e) const {
    int32_t cat = entities.category(e);
    int32_t ux = entities.x(e), uy = entities.y(e);
    int32_t best_dist = 0xf423f, best_cell = 0xf423f;
    for (int32_t cy = uy - 4; cy <= uy + 5; ++cy) {
        for (int32_t cx = ux - 4; cx <= ux + 5; ++cx) {
            if (occupant(cat, cx, cy) == e) continue;
            if (!is_gather_cell(cx, cy, 0xb)) continue;
            int32_t d = Direction::distance(cx, cy, ux, uy);
            if (d < best_dist) { best_dist = d; best_cell = cy * 128 + cx; }
        }
    }
    return best_cell == 0xf423f ? -1 : best_cell;
}

void MovementWorld::wildlife_steal_influence(int32_t e, int32_t radius) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) return;
    int32_t ux = entities.x(e), uy = entities.y(e);
    for (int32_t cy = uy - radius; cy <= uy + radius; ++cy) {
        for (int32_t cx = ux - radius; cx <= ux + radius; ++cx) {
            int32_t b = occupant(3, cx, cy);
            if (b == 0) continue;
            int32_t owner = entities.int32(b, 0x4a);
            if (owner <= 0 || owner >= PlayerTable::kCount || (players.int32(owner, 0x32e) & 1) == 0) continue;
            int32_t inf = players.int32(owner, 0x326);
            if (inf >= 5) {
                players.set_int32(owner, 0x326, inf - 5);
                return;
            }
        }
    }
}

void MovementWorld::wildlife_detect_ambush(int32_t e, int32_t radius) {
    int32_t m = entities.mode(e);
    if (m == 6 || m == 7) return;
    int32_t ux = entities.x(e), uy = entities.y(e);
    int32_t target = 0;
    for (int32_t cy = uy - radius; cy <= uy + radius && target == 0; ++cy) {
        for (int32_t cx = ux - radius; cx <= ux + radius; ++cx) {
            int32_t u = occupant(1, cx, cy);
            if (u == 0 || u == e) continue;
            int32_t owner = entities.int32(u, 0x4a);
            if (owner <= 0 || owner >= PlayerTable::kCount || (players.int32(owner, 0x32e) & 1) == 0) continue;
            target = u;
            break;
        }
    }
    if (target == 0) return;
    int32_t e_owner = entities.int32(e, 0x4a);
    int32_t stealth = stealth_level(target);
    bool detected = visibility.detects(e_owner - 1, stealth, entities.x(target) / 2, entities.y(target) / 2);
    bool trigger = detected || ((entities.flags(target) & 0x800) != 0);
    if (!trigger) {
        int32_t table[5] = {1, 1, 1, 0, 0};
        if (e_owner > 0 && e_owner < PlayerTable::kCount && (players.int32(e_owner, 0x32e) & 2) != 0) {
            table[1] = 1; table[2] = 1;
        }
        int32_t idx = ((entities.flags(target) & 0x800) != 0) ? 0 : stealth;
        if (idx >= 0 && idx < 5 && table[idx] != 0) trigger = true;
    }
    if (trigger) {
        set_order_mode(e, 0x64);
        entities.set_int32(e, 0x1e4, 0);
        entities.set_int32(e, 8, 0);
    }
}

void MovementWorld::ai_wildlife(int32_t side) {
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 4096) {
        steps += 1;
        int32_t next = entities.int32(e, 0x96);
        if (entities.category(e) == 1 && entities.int32(e, 0x4a) == side) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7) {
                int32_t t = entities.type(e);
                bool skip_engage = false;
                switch (t) {
                case 0:
                    set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x10, false); set_flag(e, 0x14e, 0x20, false);
                    entities.set_int16(e, 0x1ec, 2);
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                    break;
                case 1:
                    if ((entities.int32(e, 0x14e) & 0x400) != 0) { skip_engage = true; break; }
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, true, std::nullopt);
                    break;
                case 2:
                    set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x10, false); set_flag(e, 0x14e, 0x20, false);
                    entities.set_int16(e, 0x1ec, 2);
                    if ((entities.flags(e) & 2) == 0 && m == 0) {
                        int32_t cell = find_nearest_wildlife_resource(e);
                        if (cell != -1) {
                            post(e, 0x0b, 0, (cell / 128) * 128 + (cell % 128), false);
                        } else {
                            wander(e, false, std::nullopt);
                        }
                    }
                    break;
                case 3:
                    if ((entities.int32(e, 0x5a) & 0x100) != 0) {
                        wildlife_steal_influence(e, 1);
                        set_flag(e, 0x5a, 0x100, false);
                    }
                    if (status_index(e, 8) == 0) add_status(e, 0xa, 8);
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                    entities.set_int16(e, 0x1ec, 3);
                    set_flag(e, 0x14e, 0x20, true); set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x10, true);
                    break;
                case 4:
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                    entities.set_int16(e, 0x1ec, 0);
                    set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, 0x08, false); set_flag(e, 0x14e, 0x10, false);
                    break;
                case 5:
                    entities.set_int16(e, 0x1ec, 2);
                    set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x10, false);
                    break;
                case 6: case 7:
                    if ((entities.int32(e, 0x14e) & 0x200) != 0) {
                        if (m != 0x64) wildlife_detect_ambush(e, 1);
                        skip_engage = true;
                    } else if (m == 0x64) {
                        skip_engage = true;
                    }
                    break;
                case 8:
                    if (entities.int32(e, 0x17e) == 0 && !(m >= 1 && m <= 5)) {
                        int32_t best_dist = 0x1869f, best_bldg = 0;
                        for (int32_t s = 1; s <= 8; ++s) {
                            if ((players.int32(s, 0x32e) & 2) != 0) continue;
                            int32_t hq_kind = -1;
                            switch (players.int32(s, 0x2a)) {
                            case 1: hq_kind = 0x01; break;
                            case 2: hq_kind = 0x0b; break;
                            case 3: hq_kind = 0x16; break;
                            case 4: hq_kind = 0x20; break;
                            default: continue;
                            }
                            int32_t b = nearest_building_of_kind(hq_kind, entities.x(e), entities.y(e), s);
                            if (b != 0) {
                                int32_t d = euclidean_dist(entities.x(e), entities.y(e), entities.x(b), entities.y(b));
                                if (d < best_dist) { best_dist = d; best_bldg = b; }
                            }
                        }
                        if (best_bldg != 0) {
                            entities.set_int32(e, 0x17e, 4);
                            entities.set_int32(e, 0x182, best_bldg);
                            entities.set_int16(e, 0xde, entities.x(e));
                            entities.set_int16(e, 0xe0, entities.y(e));
                        }
                        entities.set_int16(e, 0x1ec, 2);
                        set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, 0x08, true); set_flag(e, 0x14e, 0x10, false);
                    }
                    break;
                case 9:
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                    entities.set_int16(e, 0x1ec, 0);
                    set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, 0x08, false); set_flag(e, 0x14e, 0x10, false);
                    break;
                case 10:
                    if ((entities.flags(e) & 2) == 0 && m == 0) wander(e, false, std::nullopt);
                    break;
                case 11: {
                    entities.set_int16(e, 0x1ec, 0);
                    set_flag(e, 0x14e, 0x20, false); set_flag(e, 0x14e, 0x08, false); set_flag(e, 0x14e, 0x10, false);
                    if ((entities.flags(e) & 2) == 0 && m == 0) {
                        auto it = shared_unit_lists.find(e);
                        bool has_group = (it != shared_unit_lists.end() && !it->second.empty());
                        wander(e, !has_group, std::nullopt);
                    }
                    break;
                }
                default: break;
                }
                if (!skip_engage && (entities.int32(e, 0x14e) & 8) == 0) (void)auto_engage_target(e);
            }
        }
        e = next;
    }
}

// ===== Tactical manager 0x406a10 =====

void MovementWorld::ai_tactical(int32_t side) {
    if (side <= 0 || side >= 12) return;
    int32_t mode = computer_player_mode[static_cast<size_t>(side)];
    const ExecutableImage& img = tables.executable;
    int32_t u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        int32_t next = entities.int32(u, 0x76);
        int32_t m = entities.mode(u);
        if (m != 6 && m != 7 && (entities.flags(u) & 0x20) == 0) {
            if (mode == 2) {
                wander_hook(u);
            } else if (entities.int32(u, 0x17e) == 0) {
                int32_t t = entities.type(u);
                if (t >= 0xc && t <= 0x67) {
                    int32_t idx = img.byte(0x407230 + (t - 0xc));
                    int32_t target = img.int32(0x4071ac + 4 * idx);
                    switch (target) {
                    case 0x406ad0: if (mode != 0) entities.set_int32(u, 0x17e, 0xf); break;
                    case 0x406afd: if (mode != 0) entities.set_int32(u, 0x17e, 0x28); break;
                    case 0x406b14:
                        if (m == 0xa && (entities.int32(u, 0x14e) & 0x8000) == 0) {
                            int32_t veh = entities.int32(u, 0xb6);
                            if (entities.int32(veh, 0x4a) != 0 || entities.category(veh) != 2 || entities.int32(veh, 0xca) <= 0) {
                                set_flag(u, 0x14e, 0x8000, true);
                                if ((entities.flags(u) & static_cast<int32_t>(0x80000000u)) != 0) {
                                    post(u, 0x69, 0, 0, false);
                                }
                            }
                        }
                        break;
                    case 0x406cd7: assign_transport_driver(u); break;
                    default: break;
                    }
                }
                if (entities.int32(u, 0x17e) == 0 && mode != 2) wander_hook(u);
            }
        }
        u = next;
    }

    int32_t v = players.int32(side, 0x38a);
    steps = 0;
    while (v != 0 && steps < 2048) {
        steps += 1;
        int32_t next = entities.int32(v, 0x76);
        if (entities.int32(v, 0xca) > 0 && (entities.flags(v) & 0x20) == 0) {
            if (mode == 2) {
                wander_hook(v);
            } else if (entities.int32(v, 0x17e) == 0) {
                int32_t t = entities.type(v);
                if (t >= 0x19 && t <= 0x67) {
                    int32_t idx = img.byte(0x4072b4 + (t - 0x19));
                    if (img.int32(0x40729c + 4 * idx) == 0x406f8f) assign_transport_driver(v);
                }
                if (entities.int32(v, 0x17e) == 0 && mode != 2) wander_hook(v);
            }
        }
        v = next;
    }
}

void MovementWorld::assign_transport_driver(int32_t carrier) {
    const ExecutableImage& img = tables.executable;
    int32_t p[4] = {
        entities.int32(carrier, 0xba), entities.int32(carrier, 0xbe),
        entities.int32(carrier, 0xc2), entities.int32(carrier, 0xc6)
    };
    bool any = false;
    for (int32_t id : p) {
        if (id != 0) any = true;
        if (entities.int32(id, 0x17e) == 0x16) return;
    }
    if (!any) return;
    int32_t best_idx = -1, best_prio = 0;
    for (int32_t i = 0; i < 4; ++i) {
        if (p[i] == 0) continue;
        int32_t prio = img.byte(0x4b70e0 + entities.type(p[i]));
        if (best_idx == -1 || prio > best_prio) {
            best_idx = i;
            best_prio = prio;
            entities.set_int32(p[i], 0x17e, 0);
        }
    }
    if (best_idx >= 0) entities.set_int32(p[best_idx], 0x17e, 0x16);
}

// ===== Attack / patrol coordinator =====

bool MovementWorld::is_ai_combatant(int32_t e) const {
    int32_t t = entities.type(e);
    if (t < 0 || t > 0x55) return false;
    int32_t idx = tables.executable.byte(0x4981b0 + t);
    return tables.executable.int32(0x498170 + 4 * idx) == 0x498167;
}

int32_t MovementWorld::garrison_building_at(int32_t e) const {
    int32_t b = occupant(3, entities.x(e), entities.y(e));
    int32_t t = entities.type(b);
    if (t == 4 || t == 0xe || t == 0x19 || (t == 0x23 && entities.int32(b, 0xca) > 0)) return b;
    return 0;
}

int32_t MovementWorld::count_ai_combatants(int32_t side, bool all) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t count = 0, u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        if (is_ai_combatant(u)) {
            if (all) {
                count += 1;
            } else {
                int32_t so = entities.int32(u, 0x17e);
                bool ok_so = (so == 0 || so == 5);
                bool ok_garrison = (garrison_building_at(u) == 0 || (entities.int32(u, 0x14e) & 0x10) == 0);
                if (ok_so && ok_garrison && entities.mode(u) == 0) count += 1;
            }
        }
        u = entities.int32(u, 0x76);
    }
    return count;
}

int32_t MovementWorld::count_patrol_units(int32_t side) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t count = 0, u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        if (entities.int32(u, 0x17e) == 5) count += 1;
        u = entities.int32(u, 0x76);
    }
    return count;
}

int32_t MovementWorld::euclidean_dist(int32_t ax, int32_t ay, int32_t bx, int32_t by) const {
    int64_t dx = static_cast<int64_t>(ax) - bx;
    int64_t dy = static_cast<int64_t>(ay) - by;
    int64_t sq = dx * dx + dy * dy;
    return sq <= 0 ? 0 : static_cast<int32_t>(std::trunc(std::sqrt(static_cast<double>(sq))));
}

std::optional<Cell> MovementWorld::pick_patrol_destination(int32_t /*side*/, int32_t leader) {
    int32_t dir = entities.int32(leader, 0x182);
    if (dir < 0 || dir > 7) return std::nullopt;
    auto d = kDirectionDeltas[dir];
    int32_t cx = static_cast<int16_t>(entities.x(leader) + d.first);
    int32_t cy = static_cast<int16_t>(entities.y(leader) + d.second);
    int32_t count = 0;
    while (count < 8) {
        if (cx < 0 || cx > 127 || cy < 0 || cy > 127) break;
        if (!step_passable(leader, Cell(cx, cy))) break;
        count += 1;
        cx = static_cast<int16_t>(cx + d.first);
        cy = static_cast<int16_t>(cy + d.second);
    }
    if (count == 0) {
        entities.set_int32(leader, 0x18a, dir);
        entities.set_int32(leader, 0x182, rand() % 8);
        return std::nullopt;
    }
    int32_t out_x = (count < 8) ? static_cast<int16_t>(cx - d.first) : cx;
    int32_t out_y = (count < 8) ? static_cast<int16_t>(cy - d.second) : cy;
    if (!step_passable(leader, Cell(out_x, out_y))) {
        out_x = static_cast<int16_t>(cx - d.first);
        out_y = static_cast<int16_t>(cy - d.second);
    }
    return Cell(out_x, out_y);
}

void MovementWorld::dispatch_patrol_squad(int32_t side, int32_t unit_head, int32_t leader, int32_t count) {
    auto dest = pick_patrol_destination(side, leader);
    std::vector<int32_t> squad;
    int32_t remaining = count, u = unit_head, steps = 0;
    while (remaining != 0 && u != 0 && steps < 2048) {
        steps += 1;
        auto sit = shared_unit_lists.find(u);
        bool no_shared = (sit == shared_unit_lists.end() || sit->second.empty());
        if (is_ai_combatant(u) && no_shared) {
            bool ok_garrison = (garrison_building_at(u) == 0 || (entities.int32(u, 0x14e) & 0x10) == 0);
            int32_t so = entities.int32(u, 0x17e);
            if (ok_garrison && (so == 0 || so == 5) && entities.mode(u) == 0) {
                bool near = true;
                if (!squad.empty()) {
                    int32_t first = squad.front();
                    if (std::abs(entities.x(first) - entities.x(u)) > 5 || std::abs(entities.y(first) - entities.y(u)) > 5) {
                        near = false;
                    }
                }
                if (near) {
                    squad.insert(squad.begin(), u);
                    remaining -= 1;
                }
            }
        }
        u = entities.int32(u, 0x76);
    }
    if (!dest || !(remaining == 0 || remaining < 3) || squad.empty()) return;
    if (squad.size() > 1) {
        std::vector<int32_t> copy(squad.rbegin(), squad.rend());
        for (int32_t m : squad) shared_unit_lists[m] = copy;
    }
    for (int32_t member : squad) {
        int32_t b = bitmap_index(member);
        bool can_cross_water = (b != 0 && b != 3);
        Cell start(entities.x(member), entities.y(member));
        if ((!line_crosses_water(start, *dest) || can_cross_water) &&
            (!line_crosses_void(start, *dest) || (entities.flags(member) & 0x200000) != 0)) {
            entities.set_int16(member, 0xe2, dest->x);
            entities.set_int16(member, 0xe4, dest->y);
            route_and_set(member, start, *dest);
        }
        entities.set_int32(member, 0x17e, entities.int32(member, 0x186));
        set_flag(member, 0x14e, 8, false);
        if ((entities.flags(member) & static_cast<int32_t>(0x80000000u)) != 0) {
            post(member, 0xe5, entities.int32(member, 0xea), 5, false);
        }
    }
}

void MovementWorld::ai_attack_coordinator(int32_t side) {
    if (side <= 0 || side >= 12) return;
    size_t s_idx = static_cast<size_t>(side);
    if (ai_attack_enabled[s_idx] == 0) return;
    int32_t idle_combatants = count_ai_combatants(side, false);
    int32_t patrolling = count_patrol_units(side);
    int32_t leader = players.int32(side, 0x37e);
    int32_t lx = entities.x(leader), ly = entities.y(leader);

    int32_t v = players.int32(side, 0x38a), steps = 0;
    while (v != 0 && steps < 2048) {
        steps += 1;
        if (entities.int32(v, 0x17e) == 0) entities.set_int32(v, 0x17e, 5);
        v = entities.int32(v, 0x76);
    }

    int32_t unit_head = players.int32(side, 0x39a);

    int32_t best_dist = 0x3e7, best_target_side = 0;
    for (int32_t s = 0; s < 12; ++s) {
        if ((players.int32(s, 0x32e) & 1) == 0) continue;
        int32_t cell = ai_target_03[s_idx][static_cast<size_t>(s)];
        if (cell == -1) continue;
        int32_t d = euclidean_dist(cell % 128, cell / 128, lx, ly);
        if (d < best_dist) { best_dist = d; best_target_side = s; }
    }
    if (best_dist != 0x3e7 && ai_attack_ready[s_idx] != 0) {
        int32_t cell = ai_target_03[s_idx][static_cast<size_t>(best_target_side)];
        int32_t tx = cell % 128, ty = cell / 128;
        int32_t u = unit_head; steps = 0;
        while (u != 0 && steps < 2048) {
            steps += 1;
            if (is_ai_combatant(u) && entities.mode(u) == 0 && entities.int32(u, 0x17e) != 3 &&
                can_reach(tx, ty, entities.x(u), entities.y(u)) &&
                (entities.flags(u) & static_cast<int32_t>(0x80000000u)) != 0) {
                post(u, 0xe5, 3, best_target_side, false);
                post(u, 0, 0, cell, false);
            }
            u = entities.int32(u, 0x76);
        }
        return;
    }

    best_dist = 0x3e7; best_target_side = 0;
    for (int32_t s = 0; s < 12; ++s) {
        if ((players.int32(s, 0x32e) & 1) == 0) continue;
        int32_t cell = ai_target_18[s_idx][static_cast<size_t>(s)];
        if (cell == -1) continue;
        int32_t d = euclidean_dist(cell % 128, cell / 128, lx, ly);
        if (d < best_dist) { best_dist = d; best_target_side = s; }
    }
    if (best_dist != 0x3e7 && ai_attack_ready[s_idx] != 0) {
        int32_t cell = ai_target_18[s_idx][static_cast<size_t>(best_target_side)];
        int32_t tx = cell % 128, ty = cell / 128;
        int32_t u = unit_head; steps = 0;
        while (u != 0 && steps < 2048) {
            steps += 1;
            int32_t so = entities.int32(u, 0x17e);
            if (is_ai_combatant(u) && so != 0x18 && entities.mode(u) == 0 && so != 3 &&
                can_reach(tx, ty, entities.x(u), entities.y(u)) &&
                (entities.flags(u) & static_cast<int32_t>(0x80000000u)) != 0) {
                post(u, 0xe5, 0x18, best_target_side, false);
                post(u, 0, 0, cell, false);
            }
            u = entities.int32(u, 0x76);
        }
        return;
    }

    if (idle_combatants > 3) {
        int32_t total_units = players.int32(side, 0x36e);
        if (computer_player_mode[s_idx] == 0 || patrolling < total_units / 2) {
            dispatch_patrol_squad(side, unit_head, leader, 3);
        }
    }
}

// ===== Build / train / research / enhance planner =====

static int32_t bit_index_u32(int32_t mask) {
    uint32_t c = static_cast<uint32_t>(mask);
    int32_t r = 0;
    while (c > 1u) { c >>= 1; r += 1; }
    return r;
}

static bool is_recruit_slot(int32_t slot) {
    switch (slot) {
    case 0: case 1: case 9: case 0xa: case 0x1b: case 0x1c:
    case 0x22: case 0x23: case 0x36: case 0x37: case 0x4e: case 0x4f: return true;
    default: return false;
    }
}

bool MovementWorld::is_unit_available_for_ai(int32_t u) const {
    int32_t owner = entities.int32(u, 0x4a);
    if (entities.mode(u) == 0x84) return false;
    if ((entities.int32(u, 0x14e) & 0x20000) != 0) return false;
    int32_t so = entities.int32(u, 0x17e);
    if (so != 0 && so != 7 && so != 0x28) return false;
    if (owner >= 0 && owner < 12) {
        for (int32_t s = 0; s < 160; ++s) {
            if (ai_slot_entities[static_cast<size_t>(owner)][static_cast<size_t>(s)] == u) return false;
        }
    }
    return true;
}

int32_t MovementWorld::find_skilled_unit(int32_t side, int32_t skill_index, int32_t min_level, bool available_only) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        if (entities.int32(u, 0x102 + 4 * skill_index) >= min_level && (!available_only || is_unit_available_for_ai(u))) {
            return u;
        }
        u = entities.int32(u, 0x76);
    }
    return 0;
}

int32_t MovementWorld::find_unit_of_type(int32_t side, int32_t unit_type, bool available_only) const {
    if (side <= 0 || unit_type == -1 || side >= 12) return 0;
    int32_t u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        if (entities.type(u) == unit_type && (!available_only || is_unit_available_for_ai(u))) return u;
        u = entities.int32(u, 0x76);
    }
    return 0;
}

bool MovementWorld::has_building_of_kind(int32_t side, int32_t kind, bool include_busy) const {
    if (side <= 0 || kind == -1 || side >= 12) return false;
    int32_t b = players.int32(side, 0x392), steps = 0;
    while (b != 0 && steps < 2048) {
        steps += 1;
        if (building_kind_matches(entities.type(b), kind)) {
            bool busy = ((entities.int32(b, 0x14e) & 0x80000) != 0) || (entities.mode(b) != 0);
            if (damage_stage(b) != 0 && (include_busy || !busy)) return true;
        }
        b = entities.int32(b, 0x76);
    }
    return false;
}

bool MovementWorld::has_live_type_zero_unit() const {
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 4096) {
        steps += 1;
        if (entities.category(e) == 1 && entities.type(e) == 0) return true;
        e = entities.int32(e, 0x96);
    }
    return false;
}

bool MovementWorld::can_obtain_unit_type(int32_t side, int32_t unit_type) const {
    const ExecutableImage& img = tables.executable;
    int32_t req = img.int32(0x4bc530 + 184 * unit_type);
    int32_t guard_steps = 0;
    while (req != 0 && guard_steps < 32) {
        guard_steps += 1;
        if (req >= 0x56) {
            return players.int32(11, 0x106 + 4 * req) > 0 && players.int32(11, 0x3a2 + 8 * req) != 0;
        }
        if (side != 0 && players.int32(side, 0x106 + 4 * req) > 0) {
            if (unit_type == 0x18) return has_live_type_zero_unit();
            return true;
        }
        req = img.int32(0x4bc530 + 184 * req);
    }
    return false;
}

int32_t MovementWorld::count_available_workers(int32_t side) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t count = 0, u = players.int32(side, 0x39a), steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        bool is_worker = unit_build_skill(u) >= 0 || unit_tech_skill(u) >= 0 || entities.type(u) == 0x53;
        int32_t m = entities.mode(u);
        if (is_worker && m != 6 && m != 7 && is_unit_available_for_ai(u)) count += 1;
        u = entities.int32(u, 0x76);
    }
    return count;
}

bool MovementWorld::side_owns_ai_slot_entity(int32_t slot, int32_t side) const {
    if (side <= 0 || slot < 0 || slot > 0x66 || side >= 12) return false;
    const ExecutableImage& img = tables.executable;
    int32_t cat = img.int32(0x4cc7a4 + 16 * slot);
    int32_t type = img.int32(0x4cc7a8 + 16 * slot);
    int32_t off = (cat == 3 ? 0x36 : 0x106) + 4 * type;
    return static_cast<uint32_t>(players.int32(side, off)) >= 1u;
}

int32_t MovementWorld::ai_slot_score_numerator(int32_t slot, int32_t side) const {
    const ExecutableImage& img = tables.executable;
    int32_t faction = players.int32(side, 0x2a);
    size_t s = static_cast<size_t>(side);
    int32_t extra = 1;
    if (is_recruit_slot(slot)) {
        int32_t unit_type = img.int32(0x4cc7a8 + 16 * slot);
        int32_t req = img.int32(0x4bc530 + 184 * unit_type);
        if (players.int32(11, 0x106 + 4 * req) == 0) {
            return extra + ai_slot_base_weight[s][static_cast<size_t>(slot)] + ai_slot_bonus_weight[s][static_cast<size_t>(slot)];
        }
    }
    if (!side_owns_ai_slot_entity(slot, side) && faction >= 0 && faction <= 4) {
        int32_t start = img.int32(0x4cf08c + 4 * faction);
        int32_t row = (faction * 30 - start + slot) * 30;
        for (int32_t j = 0; j < 30; ++j) {
            if (img.byte(0x4cdefc + row + j) != 0 && ai_slot_disabled[s][static_cast<size_t>(j)] == 0) {
                extra += ai_slot_base_weight[s][static_cast<size_t>(j)] + ai_slot_bonus_weight[s][static_cast<size_t>(j)] + 1;
            }
        }
    }
    return extra + ai_slot_base_weight[s][static_cast<size_t>(slot)] + ai_slot_bonus_weight[s][static_cast<size_t>(slot)];
}

int32_t MovementWorld::ai_slot_cost(int32_t enabled, int32_t category, int32_t type) const {
    if (enabled == 0) return 0;
    const ExecutableImage& img = tables.executable;
    if (category == 1 || category == 2) {
        switch (type) {
        case 0xe: case 0xf: case 0x10: case 0x11: case 0x21: case 0x22:
        case 0x23: case 0x24: case 0x34: case 0x35: case 0x46: case 0x47:
            return 0x5dc;
        default:
            return img.int32(0x4bc51c + 184 * type);
        }
    }
    if (category == 3) return img.int32(building_descriptor(type) + 0x18);
    return 0;
}

int32_t MovementWorld::pick_best_ai_unit_slot(int32_t side) const {
    if (side <= 0 || side >= 12) return -1;
    const ExecutableImage& img = tables.executable;
    int32_t faction = players.int32(side, 0x2a);
    if (faction < 0 || faction > 4) return -1;
    int32_t start = img.int32(0x4cf08c + 4 * faction);
    int32_t end = img.int32(0x4cf09c + 4 * faction);
    int32_t best_slot = -1, best_num = 0;
    float best_ratio = -1.0f;
    for (int32_t slot = start; slot <= end; ++slot) {
        int32_t base = 0x4cc7a0 + 16 * slot;
        int32_t enabled = img.int32(base);
        int32_t cat = img.int32(base + 4);
        int32_t type = img.int32(base + 8);
        if (enabled == 0 || cat != 1 || slot == 4) continue;
        if (!can_obtain_unit_type(side, type)) continue;
        int32_t num = ai_slot_score_numerator(slot, side);
        int32_t cost = ai_slot_cost(enabled, cat, type);
        float ratio = (cost == 0) ? 9999.0f : static_cast<float>(static_cast<double>(num) / static_cast<double>(cost));
        if (ratio > best_ratio || (ratio == best_ratio && num > best_num)) {
            best_ratio = ratio; best_num = num; best_slot = slot;
        }
    }
    return best_slot;
}

void MovementWorld::request_ai_unit_slot(int32_t side, int32_t slot) {
    if (slot < 0 || slot > 0x66 || side < 0 || side >= 12) return;
    const ExecutableImage& img = tables.executable;
    int32_t bit = img.int32(0x4cc7ac + 16 * slot);
    if (img.byte(0x48feb4 + slot) != 63) ai_slot_mask[static_cast<size_t>(side)] |= bit;
}

int32_t MovementWorld::missing_tech_to_ai_mask(int32_t side, int32_t missing) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t cyber = players.int32(side, 0x34e);
    int32_t research = players.int32(side, 0x34a);
    int32_t out = 0;
    for (int32_t i = 0; i < 6; ++i) if ((missing & (1 << i)) != 0 && cyber < i + 1) out |= (0x1000 << i);
    for (int32_t i = 0; i < 6; ++i) if ((missing & (0x40 << i)) != 0 && research < i + 1) out |= (0x40000 << i);
    for (int32_t i = 0; i < 6; ++i) if ((missing & (0x1000 << i)) != 0 && research < i + 1) out |= (0x400 << i);
    for (int32_t i = 0; i < 4; ++i) if ((missing & (0x40000 << i)) != 0 && cyber < i + 1) out |= (0x10000 << i);
    if (((missing & 0x400000) != 0 || (missing & 0x800000) != 0) && research < 1) out |= 0x100;
    if (((missing & 0x1000000) != 0 || (missing & 0x2000000) != 0) && research < 2) out |= 0x200;
    if ((missing & 0x4000000) != 0 && research < 3) out |= 0x400;
    if ((missing & 0x8000000) != 0 && research < 4) out |= 0x800;
    if ((missing & 0x10000000) != 0 && research < 5) out |= 0x1000;
    if ((missing & 0x20000000) != 0 && research < 6) out |= 0x2000;
    return out;
}

void MovementWorld::evaluate_ai_goals(int32_t side) {
    int32_t best = pick_best_ai_unit_slot(side);
    if (best != -1) request_ai_unit_slot(side, best);
    size_t s = static_cast<size_t>(side);
    int32_t faction = players.int32(side, 0x2a);
    int32_t bldg_mask = (faction >= 0 && faction <= 4) ? tables.executable.int32(0x4ca59c + 4 * faction) : 0;
    if (count_available_workers(side) < 2 || (ai_slot_mask[s] & bldg_mask) == 0) {
        switch (faction) {
        case 1:
            if (can_obtain_unit_type(side, 0xf)) ai_slot_mask[s] |= 0x800;
            else if (can_obtain_unit_type(side, 0xe)) ai_slot_mask[s] |= 0x400;
            else if (can_obtain_unit_type(side, 0x11)) ai_slot_mask[s] |= 0x2000;
            else if (can_obtain_unit_type(side, 0x10)) ai_slot_mask[s] |= 0x1000;
            break;
        case 2:
            if (can_obtain_unit_type(side, 0x24)) ai_slot_mask[s] |= 0x4000;
            else if (can_obtain_unit_type(side, 0x23)) ai_slot_mask[s] |= 0x2000;
            break;
        case 3:
            if (can_obtain_unit_type(side, 0x35)) ai_slot_mask[s] |= 0x800;
            else if (can_obtain_unit_type(side, 0x34)) ai_slot_mask[s] |= 0x400;
            break;
        case 4:
            if (can_obtain_unit_type(side, 0x47)) ai_slot_mask[s] |= 0x400;
            else if (can_obtain_unit_type(side, 0x46)) ai_slot_mask[s] |= 0x200;
            break;
        default: break;
        }
    }
    int32_t tech = players.int32(side, 0x32a);
    switch (faction) {
    case 1:
        if ((~tech & 0xfc0) != 0) ai_tech_mask[s] |= missing_tech_to_ai_mask(side, ~tech & 0xfc0);
        if ((~tech & 0x3f) != 0) ai_tech_mask[s] |= missing_tech_to_ai_mask(side, ~tech & 0x3f);
        break;
    case 2:
        if ((~tech & 0x3f000) != 0) ai_tech_mask[s] |= missing_tech_to_ai_mask(side, ~tech & 0x3f000);
        if ((~tech & 0x3c0000) != 0) ai_tech_mask[s] |= missing_tech_to_ai_mask(side, ~tech & 0x3c0000);
        break;
    case 3: case 4:
        if ((~tech & 0x3fc00000) != 0) ai_tech_mask[s] |= missing_tech_to_ai_mask(side, ~tech & 0x3fc00000);
        break;
    default: break;
    }
}

bool MovementWorld::is_ai_train_slot(int32_t slot) const {
    if (slot < 2 || slot > 0x55) return false;
    int32_t idx = tables.executable.byte(0x49ae14 + (slot - 2));
    return tables.executable.int32(0x49adf4 + 4 * idx) == 0x49adee;
}

int32_t MovementWorld::unit_building_prereq_mask(int32_t side, int32_t unit_type, int32_t base_mask) const {
    if (!order_costs_enforced || side == 0) return 0;
    int32_t req = tables.executable.int32(0x4bc538 + 184 * unit_type);
    int32_t m = base_mask;
    auto z = [&](int32_t off) { return players.int32(side, off) == 0; };
    if ((req & 0x1) != 0 && z(0x4a) && z(0x4e)) m |= 0x1;
    if ((req & 0x2) != 0 && z(0x52) && z(0x56)) m |= 0x2;
    if ((req & 0x4) != 0 && z(0x72) && z(0x76)) m |= 0x4;
    if ((req & 0x8) != 0 && z(0x76)) m |= 0x8;
    if ((req & 0x10) != 0 && z(0x8e) && z(0x92)) m |= 0x10;
    if ((req & 0x20) != 0 && z(0xa2)) m |= 0x20;
    if ((req & 0x40) != 0 && z(0x92)) m |= 0x40;
    if ((req & 0x80) != 0 && z(0xca)) m |= 0x80;
    if ((req & 0x100) != 0 && z(0xb6) && z(0xba)) m |= 0x100;
    if ((req & 0x200) != 0 && z(0xc6)) m |= 0x200;
    if ((req & 0x400) != 0 && z(0xd2)) m |= 0x400;
    if ((req & 0x800) != 0 && z(0xce)) m |= 0x800;
    if ((req & 0x40000) != 0 && z(0x9e)) m |= 0x40000;
    if ((req & 0x80000) != 0 && z(0xa6)) m |= 0x80000;
    if ((req & 0x100000) != 0 && z(0x7e)) m |= 0x100000;
    return m;
}

int32_t MovementWorld::building_prereq_mask(int32_t side, int32_t building_type, bool check_in_flight) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t req = tables.executable.int32(0x4cb920 + 4 * building_type);
    if (req == 0) return 0;
    int32_t faction = players.int32(side, 0x2a);
    int32_t out = 0;
    auto check_bldg = [&](int32_t bit, int32_t b_type) {
        if ((req & bit) == 0) return;
        if (has_building_of_kind(side, b_type, true)) return;
        if (check_in_flight) {
            int32_t slot = ai_slot_index(b_type, 3);
            if (slot >= 0 && ai_slot_entities[static_cast<size_t>(side)][static_cast<size_t>(slot)] != 0) return;
        }
        out |= bit;
    };
    check_bldg(0x000001, 0x1f); check_bldg(0x000002, 0x20); check_bldg(0x000004, 0x25);
    check_bldg(0x000008, 0x24); check_bldg(0x000010, 0x21);
    if ((req & 0x20) != 0) {
        int32_t tower = -1;
        if (faction == 1) tower = 0x04;
        else if (faction == 2) tower = 0x0e;
        else if (faction == 3) tower = 0x19;
        else if (faction == 4) tower = 0x23;
        if (tower >= 0) check_bldg(0x20, tower);
    }
    check_bldg(0x000040, 0x1d); check_bldg(0x000080, 0x17); check_bldg(0x000100, 0x15);
    check_bldg(0x000200, 0x16); check_bldg(0x000400, 0x1b); check_bldg(0x000800, 0x0f);
    check_bldg(0x001000, 0x11); check_bldg(0x002000, 0x0b); check_bldg(0x004000, 0x0a);
    check_bldg(0x008000, 0x0c); check_bldg(0x010000, 0x05); check_bldg(0x020000, 0x07);
    check_bldg(0x040000, 0x01); check_bldg(0x080000, 0x00); check_bldg(0x100000, 0x02);
    check_bldg(0x200000, 0x26);
    if ((req & 0x00400000) != 0 && find_skilled_unit(side, 2, 1, true) == 0) out |= 0x00400000;
    if ((req & 0x00800000) != 0 && find_skilled_unit(side, 2, 2, true) == 0) out |= 0x00800000;
    if ((req & 0x01000000) != 0 && find_skilled_unit(side, 3, 1, true) == 0) out |= 0x01000000;
    if ((req & 0x02000000) != 0 && find_skilled_unit(side, 3, 2, true) == 0) out |= 0x02000000;
    if ((req & 0x04000000) != 0 && find_skilled_unit(side, 3, 3, true) == 0) out |= 0x04000000;
    return out;
}

bool MovementWorld::can_execute_ai_slot(int32_t side, int32_t slot) const {
    if (side <= 0 || side >= 12 || slot < 0 || slot >= 160) return false;
    const ExecutableImage& img = tables.executable;
    int32_t item_type = img.int32(0x4cc7a8 + 16 * slot);
    if (is_recruit_slot(slot)) {
        int32_t req = img.int32(0x4bc530 + 184 * item_type);
        if (players.int32(11, 0x106 + 4 * req) <= 0) return false;
        return unit_train_restrictions(side, item_type) == 0;
    }
    if ((slot >= 0xd && slot <= 0x16) || (slot >= 0x27 && slot <= 0x31) ||
        (slot >= 0x40 && slot <= 0x49) || (slot >= 0x56 && slot <= 0x5e)) {
        if (building_prereq_mask(side, item_type, false) != 0) return false;
        return img.int32(building_descriptor(item_type) + 0x18) <= players.int32(side, 0x2f2);
    }
    if (slot >= 0x89 && slot <= 0x90) {
        int32_t hq_kind = -1;
        switch (players.int32(side, 0x2a)) {
        case 1: hq_kind = 0x01; break;
        case 2: hq_kind = 0x0b; break;
        case 3: hq_kind = 0x16; break;
        case 4: hq_kind = 0x20; break;
        default: return false;
        }
        return has_building_of_kind(side, hq_kind, false) && find_skilled_unit(side, item_type, 0, true) != 0;
    }
    if (is_ai_train_slot(slot)) {
        if (slot == 0x26 && find_unit_of_type(side, 0x28, true) != 0 &&
            find_unit_of_type(side, 0x2a, true) != 0 && has_building_of_kind(side, 0xd, false)) {
            return true;
        }
        int32_t prereq = img.int32(0x4bc530 + 184 * item_type);
        int32_t bldg_kind = img.int32(0x4cbd70 + 4 * item_type);
        return find_unit_of_type(side, prereq, true) != 0 && has_building_of_kind(side, bldg_kind, false);
    }
    if ((slot >= 0x91 && slot <= 0x9f) || (slot >= 0x67 && slot <= 0x88)) {
        return has_building_of_kind(side, item_type, false);
    }
    if (slot == 0x4d) return unit_train_restrictions(side, item_type) == 0;
    return false;
}

void MovementWorld::add_enhance_prereqs(int32_t side, int32_t /*slot*/, int32_t& m0) const {
    int32_t faction = players.int32(side, 0x2a);
    int32_t hq_kind = -1, hq_slot = -1;
    switch (faction) {
    case 1: hq_kind = 0x01; hq_slot = 0x0e; break;
    case 2: hq_kind = 0x0b; hq_slot = 0x28; break;
    case 3: hq_kind = 0x16; hq_slot = 0x41; break;
    case 4: hq_kind = 0x20; hq_slot = 0x57; break;
    default: return;
    }
    if (!has_building_of_kind(side, hq_kind, true) && ai_slot_entities[static_cast<size_t>(side)][static_cast<size_t>(hq_slot)] == 0) {
        m0 |= 2;
    }
}

void MovementWorld::add_building_prereqs(int32_t side, int32_t missing, int32_t& m0, int32_t& m2) const {
    if ((missing & 0x20000000) != 0) m0 |= 0x10000000;
    if ((missing & 0x00000001) != 0) m0 |= 0x01;
    if ((missing & 0x00000002) != 0) m0 |= 0x02;
    if ((missing & 0x00000004) != 0) m0 |= 0x40;
    if ((missing & 0x00000008) != 0) m0 |= 0x20;
    if ((missing & 0x00000010) != 0) m0 |= 0x04;
    if ((missing & 0x00000040) != 0) m0 |= 0x100;
    if ((missing & 0x00000080) != 0) m0 |= 0x04;
    if ((missing & 0x00000100) != 0) m0 |= 0x01;
    if ((missing & 0x00000200) != 0) m0 |= 0x02;
    if ((missing & 0x00000400) != 0) m0 |= 0x40;
    if ((missing & 0x00000800) != 0) m0 |= 0x20;
    if ((missing & 0x00001000) != 0) m0 |= 0x80;
    if ((missing & 0x00002000) != 0) m0 |= 0x02;
    if ((missing & 0x00004000) != 0) m0 |= 0x01;
    if ((missing & 0x00008000) != 0) m0 |= 0x04;
    if ((missing & 0x00010000) != 0) m0 |= 0x20;
    if ((missing & 0x00020000) != 0) m0 |= 0x80;
    if ((missing & 0x00040000) != 0) m0 |= 0x02;
    if ((missing & 0x00080000) != 0) m0 |= 0x01;
    if ((missing & 0x00100000) != 0) m0 |= 0x04;
    if ((missing & 0x00200000) != 0) m0 |= 0x80;
    int32_t fac = players.int32(side, 0x2a);
    if ((missing & 0x00000020) != 0 && fac >= 1 && fac <= 4) m0 |= 0x10;
    if ((missing & 0x00400000) != 0) m2 |= 0x01;
    if ((missing & 0x00800000) != 0) m2 |= 0x02;
    if ((missing & 0x01000000) != 0) m2 |= 0x08;
    if ((missing & 0x02000000) != 0) m2 |= 0x10;
    if ((missing & 0x04000000) != 0) m2 |= 0x20;
}

void MovementWorld::add_unit_prereqs(int32_t side, int32_t missing_bldg, int32_t missing_tech,
                                     int32_t& m0, int32_t& m1, int32_t& m2) const {
    if ((missing_bldg & 0x20000000) != 0) m0 |= 0x10000000;
    int32_t fac = players.int32(side, 0x2a);
    if ((missing_bldg & 0x40000000) != 0 && fac >= 1 && fac <= 4) m0 |= 1;
    static constexpr int32_t kBldgBits[12][3] = {
        {0x001, 0x05, 0x020}, {0x002, 0x07, 0x080}, {0x004, 0x0f, 0x020}, {0x008, 0x10, 0x040},
        {0x010, 0x16, 0x002}, {0x020, 0x1b, 0x040}, {0x040, 0x17, 0x004}, {0x080, 0x25, 0x040},
        {0x100, 0x20, 0x002}, {0x200, 0x21, 0x020}, {0x400, 0x27, 0x100}, {0x800, 0x26, 0x080}
    };
    for (const auto& row : kBldgBits) {
        if ((missing_bldg & row[0]) != 0) {
            int32_t slot = ai_slot_index(row[1], 3);
            if (slot < 0 || ai_slot_entities[static_cast<size_t>(side)][static_cast<size_t>(slot)] == 0) m0 |= row[2];
        }
    }
    if ((missing_bldg & 0x1000) != 0) m2 |= 0x02;
    if ((missing_bldg & 0x2000) != 0) m2 |= 0x04;
    if ((missing_bldg & 0x4000) != 0) m2 |= 0x08;
    if ((missing_bldg & 0x8000) != 0) m2 |= 0x10;
    if ((missing_bldg & 0x10000) != 0) m2 |= 0x20;
    if ((missing_bldg & 0x20000) != 0) m0 |= 0x100000;
    if ((missing_bldg & 0x40000) != 0) m0 |= 0x20;
    if ((missing_bldg & 0x80000) != 0) m0 |= 0x80;
    if ((missing_bldg & 0x100000) != 0) m0 |= 0x100;
    static constexpr int32_t kTechBits[15][2] = {
        {0x0001, 0x2000000}, {0x0002, 0x4000000}, {0x0004, 0x8000000},
        {0x0008, 0x2000000}, {0x0010, 0x4000000}, {0x0020, 0x8000000},
        {0x0040, 0x0800000}, {0x0080, 0x1000000}, {0x0100, 0x2000000},
        {0x0200, 0x4000000}, {0x0400, 0x8000000}, {0x1000, 0x1000000},
        {0x2000, 0x2000000}, {0x4000, 0x4000000}, {0x8000, 0x8000000}
    };
    for (const auto& row : kTechBits) {
        if ((missing_tech & row[0]) != 0) m1 |= row[1];
    }
}

int32_t MovementWorld::resolve_next_ai_slot(int32_t side) {
    const ExecutableImage& img = tables.executable;
    size_t s = static_cast<size_t>(side);
    int32_t m0 = ai_slot_mask[s], m1 = ai_tech_mask[s], m2 = ai_enhance_mask[s];
    int32_t faction = players.int32(side, 0x2a);
    if (players.int32(side, 0x302) - players.int32(side, 0x2fe) <= 0) {
        int32_t house_slot = -1;
        if (faction == 1) house_slot = 0x0d;
        else if (faction == 2) house_slot = 0x27;
        else if (faction == 3) house_slot = 0x40;
        else if (faction == 4) house_slot = 0x56;
        if (house_slot >= 0 && ai_slot_entities[s][static_cast<size_t>(house_slot)] == 0) m0 |= 1;
    }

    int32_t bldg_mask = (faction >= 0 && faction <= 4) ? img.int32(0x4ca59c + 4 * faction) : 0;
    if ((m0 & bldg_mask) != 0 && faction >= 1 && faction <= 4) {
        int32_t table_addr = 0x4c9b20 + 0x80 * (faction - 1);
        static constexpr int32_t kMaxBit[4] = {0x200, 0x400, 0x200, 0x100};
        int32_t max_bit = kMaxBit[faction - 1];
        for (int32_t bit = 1; bit <= max_bit; bit <<= 1) {
            if ((m0 & bit) == 0) continue;
            int32_t slot = img.int32(table_addr + 4 * bit_index_u32(bit));
            if (slot != -1 && ai_slot_entities[s][static_cast<size_t>(slot)] == 0) {
                if (can_execute_ai_slot(side, slot)) {
                    ai_slot_mask[s] = m0 & ~bit; ai_tech_mask[s] = m1; ai_enhance_mask[s] = m2;
                    return slot;
                }
                int32_t b_type = img.int32(0x4cc7a8 + 16 * slot);
                int32_t missing = building_prereq_mask(side, b_type, true);
                m0 = ai_slot_mask[s]; m1 = ai_tech_mask[s]; m2 = ai_enhance_mask[s];
                add_building_prereqs(side, missing, m0, m2);
                ai_slot_mask[s] |= m0; ai_tech_mask[s] |= m1; ai_enhance_mask[s] |= m2;
            }
        }
    }

    if ((m2 & 0x3f) != 0) {
        for (int32_t bit = 1; bit <= 0x20; bit <<= 1) {
            if ((m2 & bit) == 0) continue;
            int32_t slot = img.int32(0x4c9d20 + 4 * bit_index_u32(bit));
            if (slot != -1 && ai_slot_entities[s][static_cast<size_t>(slot)] == 0) {
                if (can_execute_ai_slot(side, slot)) {
                    ai_slot_mask[s] = m0; ai_tech_mask[s] = m1; ai_enhance_mask[s] = m2 & ~bit;
                    return slot;
                }
                m0 = ai_slot_mask[s]; m1 = ai_tech_mask[s]; m2 = ai_enhance_mask[s];
                add_enhance_prereqs(side, slot, m0);
                ai_slot_mask[s] |= m0; ai_tech_mask[s] |= m1; ai_enhance_mask[s] |= m2;
            }
        }
    }

    int32_t unit_mask = (faction >= 0 && faction <= 4) ? img.int32(0x4ca5ac + 4 * faction) : 0;
    if ((m0 & unit_mask) != 0 && faction >= 1 && faction <= 4) {
        int32_t table_addr = 0x4c9b20 + 0x80 * (faction - 1);
        static constexpr int32_t kStartBit[4] = {0x400, 0x800, 0x400, 0x200};
        static constexpr int32_t kEndBit[4] = {0x4000000, 0x4000000, 0x800000, 0x1000000};
        for (int32_t bit = kStartBit[faction - 1]; bit <= kEndBit[faction - 1]; bit <<= 1) {
            if ((m0 & bit) == 0) continue;
            int32_t slot = img.int32(table_addr + 4 * bit_index_u32(bit));
            if (slot != -1 && ai_slot_entities[s][static_cast<size_t>(slot)] == 0) {
                if (can_execute_ai_slot(side, slot)) {
                    ai_slot_mask[s] = m0 & ~bit; ai_tech_mask[s] = m1; ai_enhance_mask[s] = m2;
                    return slot;
                }
                int32_t u_type = img.int32(0x4cc7a8 + 16 * slot);
                int32_t missing_bldg = unit_building_prereq_mask(side, u_type, 0);
                int32_t missing_tech = ~players.int32(side, 0x32a) & img.int32(0x4bc534 + 184 * u_type);
                int32_t req_unit = img.int32(0x4bc530 + 184 * u_type);
                if (req_unit != 0 && find_unit_of_type(side, req_unit, true) == 0) {
                    request_ai_unit_slot(side, ai_slot_index(req_unit, 1));
                }
                m0 = ai_slot_mask[s]; m1 = ai_tech_mask[s]; m2 = ai_enhance_mask[s];
                add_unit_prereqs(side, missing_bldg, missing_tech, m0, m1, m2);
                ai_slot_mask[s] |= m0; ai_tech_mask[s] |= m1; ai_enhance_mask[s] |= m2;
            }
        }
    }

    if (m1 != 0 && faction >= 1 && faction <= 4) players.set_int32(side, 0x32a, -1);

    ai_slot_mask[s] = m0; ai_tech_mask[s] = m1; ai_enhance_mask[s] = m2;
    return -1;
}

std::optional<Cell> MovementWorld::find_ai_build_site(int32_t worker, int32_t building_type) const {
    int32_t wx = entities.x(worker), wy = entities.y(worker);
    auto sz = tables.building_size(building_type);
    auto clamp_v = [](int32_t v) { return std::max<int32_t>(0, std::min<int32_t>(127, v)); };
    for (int32_t r = 0; r <= 20; ++r) {
        int32_t x0 = clamp_v(wx - r), x1 = clamp_v(wx + r);
        int32_t y0 = clamp_v(wy - r), y1 = clamp_v(wy + r);
        for (int32_t x = x0; x <= x1; ++x) {
            int32_t s_top = check_ai_build_site(worker, building_type, x - 1, y0 - 1);
            if (s_top == 0 || s_top == 1) {
                return Cell(static_cast<int16_t>(x - sz.width / 2), static_cast<int16_t>(y0 - sz.height / 2));
            }
            int32_t s_bot = check_ai_build_site(worker, building_type, x - 1, y1 - 1);
            if (s_bot == 0 || s_bot == 1) {
                return Cell(static_cast<int16_t>(x - sz.width / 2), static_cast<int16_t>(y1 - sz.height / 2));
            }
        }
        for (int32_t y = clamp_v(y0 + 1); y < y1; ++y) {
            int32_t s_left = check_ai_build_site(worker, building_type, x0 - 1, y - 1);
            if (s_left == 0 || s_left == 1) {
                return Cell(static_cast<int16_t>(x0 - sz.width / 2), static_cast<int16_t>(y - sz.height / 2));
            }
            int32_t s_right = check_ai_build_site(worker, building_type, x1 - 1, y - 1);
            if (s_right == 0 || s_right == 1) {
                return Cell(static_cast<int16_t>(x1 - sz.width / 2), static_cast<int16_t>(y - sz.height / 2));
            }
        }
    }
    return std::nullopt;
}

int32_t MovementWorld::find_nearest_neutral_recruit(int32_t side, int32_t recruit_type) const {
    int32_t u = players.int32(11, 0x3a2 + 8 * recruit_type);
    int32_t best = u, best_dist = 0x1869f, steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        int32_t d = 0x1869f;
        if (side != 0) {
            int32_t leader = players.int32(side, 0x37e);
            d = euclidean_dist(entities.x(leader), entities.y(leader), entities.x(u), entities.y(u));
        }
        if (d < best_dist) { best_dist = d; best = u; }
        u = entities.int32(u, 0x7e);
    }
    return best;
}

std::optional<Cell> MovementWorld::find_owned_building_origin(int32_t side, int32_t building_kind) const {
    if (side <= 0 || side >= 12) return std::nullopt;
    int32_t b = players.int32(side, 0x392), steps = 0;
    while (b != 0 && steps < 2048) {
        steps += 1;
        if (building_kind_matches(entities.type(b), building_kind)) return Cell(entities.x(b), entities.y(b));
        b = entities.int32(b, 0x76);
    }
    return std::nullopt;
}

int32_t MovementWorld::find_ai_trainee(int32_t side, int32_t unit_type, int32_t building_kind) const {
    if (side <= 0 || side >= 12) return 0;
    int32_t b = players.int32(side, 0x392), steps = 0;
    while (b != 0 && steps < 2048) {
        steps += 1;
        if (building_kind_matches(entities.type(b), building_kind)) break;
        b = entities.int32(b, 0x76);
    }
    if (b == 0) return 0;
    int32_t by = entities.y(b);
    auto entry = tables.building_entry(building_kind);
    int32_t gx = static_cast<int16_t>(entry.x + by);
    int32_t gy = static_cast<int16_t>(entry.y + by);
    int32_t u = players.int32(side, 0x3a2 + 8 * unit_type);
    int32_t best = 0, best_dist = 0x1869f;
    steps = 0;
    while (u != 0 && steps < 2048) {
        steps += 1;
        if (is_unit_available_for_ai(u)) {
            int32_t m = entities.mode(u);
            bool ok_mode = (m == 0 || ((m == 0xb || m == 0xf1) && (entities.flags(u) & 2) != 0));
            if (m != 6 && m != 7 && ok_mode) {
                int32_t d = euclidean_dist(entities.x(u), entities.y(u), gx, gy);
                if (static_cast<uint32_t>(d) < static_cast<uint32_t>(best_dist)) { best_dist = d; best = u; }
            }
        }
        u = entities.int32(u, 0x7e);
    }
    return best;
}

int32_t MovementWorld::ai_research_code_offset(int32_t slot) const {
    if (slot < 0x67 || slot > 0x9f) return 0;
    int32_t idx = tables.executable.byte(0x49a668 + (slot - 0x67));
    if (idx == 0 || idx == 2 || idx == 4 || idx == 5) return 0x15;
    if (idx == 1 || idx == 3) return 0x16;
    if (idx >= 6 && idx <= 16) return idx - 6;
    if (idx >= 17 && idx <= 20) return idx - 5;
    return 0;
}

int32_t MovementWorld::faction_hq_building(int32_t e) const {
    switch (entity_faction(e)) {
    case 1: return 0x01;
    case 2: return 0x0b;
    case 3: return 0x16;
    case 4: return 0x20;
    default: return -1;
    }
}

void MovementWorld::execute_ai_slot(int32_t side, int32_t slot) {
    if (side <= 0 || side >= 12 || slot < 0 || slot >= 160) return;
    size_t s = static_cast<size_t>(side);
    const ExecutableImage& img = tables.executable;
    int32_t handler_idx = img.byte(0x498098 + slot);
    int32_t target = img.int32(0x497fb8 + 4 * handler_idx);
    int32_t slot_mask = img.int32(0x4cc7ac + 16 * slot);
    int32_t slot_item = img.int32(0x4cc7a8 + 16 * slot);

    auto clear_bonus_if_traits = [&](int32_t unit_type) {
        for (int32_t k = 0; k < 12; ++k) {
            if (img.int32(0x4bc54c + 184 * unit_type + 4 * k) >= 0) {
                ai_slot_bonus_weight[s][static_cast<size_t>(slot)] = 0;
            }
        }
    };

    switch (target) {
    case 0x495b65: case 0x495c1b: case 0x495e42: case 0x495ef8: case 0x496571: case 0x49662f:
    case 0x4966e5: case 0x4967a3: case 0x496d36: case 0x496df4: case 0x497579: case 0x497637: {
        int32_t r_type = 0;
        switch (target) {
        case 0x495b65: r_type = 0x58; break; case 0x495c1b: r_type = 0x5d; break;
        case 0x495e42: r_type = 0x57; break; case 0x495ef8: r_type = 0x5c; break;
        case 0x496571: r_type = 0x59; break; case 0x49662f: r_type = 0x5e; break;
        case 0x4966e5: r_type = 0x5a; break; case 0x4967a3: r_type = 0x5f; break;
        case 0x496d36: r_type = 0x56; break; case 0x496df4: r_type = 0x5b; break;
        case 0x497579: r_type = 0x56; break; case 0x497637: r_type = 0x5b; break;
        default: break;
        }
        int32_t unit = find_nearest_neutral_recruit(side, r_type);
        ai_slot_entities[s][static_cast<size_t>(slot)] = unit;
        post(unit, 0x71, side, 0x5dc, false);
        ai_slot_mask[s] &= ~slot_mask;
        clear_bonus_if_traits(slot_item);
        break;
    }
    case 0x495cd1: {
        int32_t bldg_kind = img.int32(0x4cbd70 + 4 * slot_item);
        int32_t prereq_type = img.int32(0x4bc530 + 184 * slot_item);
        int32_t unit = find_ai_trainee(side, prereq_type, bldg_kind);
        if (unit == 0) return;
        int32_t m = entities.mode(unit);
        if (m == 6 || m == 7) return;
        auto origin = find_owned_building_origin(side, bldg_kind);
        if (!origin) return;
        int32_t tx = static_cast<int16_t>(origin->x + 1);
        int32_t ty = static_cast<int16_t>(origin->y + 1);
        ai_slot_entities[s][static_cast<size_t>(slot)] = unit;
        set_flag(unit, 0x14e, 0x8000, true);
        if ((entities.flags(unit) & static_cast<int32_t>(0x80000000u)) != 0) {
            post(unit, 0x1f, slot_item, ty * 128 + tx, false);
        }
        ai_slot_mask[s] &= ~slot_mask;
        clear_bonus_if_traits(slot_item);
        break;
    }
    case 0x495fb6: case 0x4960af: case 0x4961a8: case 0x49637f: case 0x496478: case 0x496859:
    case 0x496952: case 0x496a4b: case 0x496b44: case 0x496c3d: case 0x496eaa: case 0x496fa3:
    case 0x49709c: case 0x497195: case 0x49728e: case 0x497387: case 0x497480: case 0x4976ed:
    case 0x4977e6: case 0x4978df: case 0x4979d8: case 0x497ad1: case 0x497bca: case 0x497cc3: {
        int32_t bldg = 0, msg = 0, skill = 1, size_type = 0;
        switch (target) {
        case 0x495fb6: bldg = 0x00; msg = 0xb0; skill = 1; size_type = 0x00; break;
        case 0x4960af: bldg = 0x01; msg = 0xb1; skill = 1; size_type = 0x01; break;
        case 0x4961a8: bldg = 0x04; msg = 0xb4; skill = 1; size_type = 0x04; break;
        case 0x49637f: bldg = 0x06; msg = 0xb5; skill = 1; size_type = 0x05; break;
        case 0x496478: bldg = 0x08; msg = 0xb7; skill = 1; size_type = 0x07; break;
        case 0x496859: bldg = 0x0a; msg = 0xba; skill = 1; size_type = 0x0a; break;
        case 0x496952: bldg = 0x0b; msg = 0xbb; skill = 1; size_type = 0x0b; break;
        case 0x496a4b: bldg = 0x0e; msg = 0xbe; skill = 1; size_type = 0x0e; break;
        case 0x496b44: bldg = 0x10; msg = 0xbf; skill = 1; size_type = 0x0f; break;
        case 0x496c3d: bldg = 0x12; msg = 0xc1; skill = 1; size_type = 0x11; break;
        case 0x496eaa: bldg = 0x15; msg = 0xc5; skill = 1; size_type = 0x15; break;
        case 0x496fa3: bldg = 0x16; msg = 0xc6; skill = 1; size_type = 0x16; break;
        case 0x49709c: bldg = 0x19; msg = 0xc9; skill = 1; size_type = 0x19; break;
        case 0x497195: bldg = 0x1b; msg = 0xcb; skill = 1; size_type = 0x1b; break;
        case 0x49728e: bldg = 0x1a; msg = 0xca; skill = 2; size_type = 0x1a; break;
        case 0x497387: bldg = 0x1c; msg = 0xcc; skill = 2; size_type = 0x1c; break;
        case 0x497480: bldg = 0x1d; msg = 0xcd; skill = 1; size_type = 0x1d; break;
        case 0x4976ed: bldg = 0x1f; msg = 0xcf; skill = 1; size_type = 0x1f; break;
        case 0x4977e6: bldg = 0x20; msg = 0xd0; skill = 1; size_type = 0x20; break;
        case 0x4978df: bldg = 0x23; msg = 0xd3; skill = 1; size_type = 0x23; break;
        case 0x4979d8: bldg = 0x24; msg = 0xd4; skill = 2; size_type = 0x24; break;
        case 0x497ad1: bldg = 0x25; msg = 0xd5; skill = 1; size_type = 0x25; break;
        case 0x497bca: bldg = 0x26; msg = 0xd6; skill = 1; size_type = 0x26; break;
        case 0x497cc3: bldg = 0x27; msg = 0xd7; skill = 2; size_type = 0x25; break;
        default: break;
        }
        int32_t worker = find_skilled_unit(side, 2, skill, true);
        if (worker == 0) return;
        auto site = find_ai_build_site(worker, bldg);
        if (!site) return;
        auto sz = tables.building_size(size_type);
        int32_t tx = static_cast<int16_t>(site->x + sz.width / 2);
        int32_t ty = static_cast<int16_t>(site->y + sz.height / 2);
        set_flag(worker, 0x14e, 0x8000, true);
        if ((entities.flags(worker) & static_cast<int32_t>(0x80000000u)) != 0) {
            post(worker, msg, 0, ty * 128 + tx, false);
        }
        ai_slot_entities[s][static_cast<size_t>(slot)] = worker;
        ai_slot_mask[s] &= ~slot_mask;
        break;
    }
    case 0x4962a1: {
        auto pos = find_owned_building_origin(side, slot_item - 1);
        if (!pos) return;
        int32_t bldg = occupant(3, pos->x, pos->y);
        ai_slot_entities[s][static_cast<size_t>(slot)] = bldg;
        if ((entities.flags(bldg) & static_cast<int32_t>(0x80000000u)) != 0) {
            post(bldg, 0x78, slot_item, 0, false);
        }
        ai_slot_mask[s] &= ~slot_mask;
        break;
    }
    case 0x497dbc: {
        auto pos = find_owned_building_origin(side, slot_item - 1);
        if (!pos) return;
        int32_t bldg = occupant(3, pos->x, pos->y);
        ai_slot_entities[s][static_cast<size_t>(slot)] = bldg;
        if ((entities.flags(bldg) & static_cast<int32_t>(0x80000000u)) != 0) {
            int32_t code = ai_research_code_offset(slot) + 0x68;
            post(bldg, 0x77, code, slot, false);
        }
        ai_slot_mask[s] &= ~slot_mask;
        break;
    }
    case 0x497e86: {
        int32_t unit = 0;
        for (int32_t lvl = 5; lvl >= 0; --lvl) {
            unit = find_skilled_unit(side, slot_item, lvl, true);
            if (unit != 0) break;
        }
        if (unit == 0) return;
        int32_t m = entities.mode(unit);
        if (m == 6 || m == 7) return;
        auto pos = find_owned_building_origin(side, faction_hq_building(unit));
        if (!pos) return;
        int32_t tx = static_cast<int16_t>(pos->x + 1);
        int32_t ty = static_cast<int16_t>(pos->y + 1);
        ai_slot_entities[s][static_cast<size_t>(slot)] = unit;
        set_flag(unit, 0x14e, 0x8000, true);
        if ((entities.flags(unit) & static_cast<int32_t>(0x80000000u)) != 0) {
            post(unit, 0x20, slot_item, ty * 128 + tx, false);
        }
        ai_enhance_mask[s] &= ~slot_mask;
        break;
    }
    default: break;
    }
}

void MovementWorld::ai_production_pass(int32_t side) {
    if (side < 0 || side >= 12) return;
    if (ai_attack_ready[static_cast<size_t>(side)] != 0) return;
    evaluate_ai_goals(side);
    int32_t slot = resolve_next_ai_slot(side);
    if (slot != -1) execute_ai_slot(side, slot);
}

// ===== Per-frame economy ticks =====

void MovementWorld::economy_upkeep_tick() {
    if (alternate_resource_rules) {
        for (int32_t s = 1; s <= 4; ++s) {
            int32_t income = players.int32(s, 0x302);
            int32_t upkeep = players.int32(s, 0x2fe);
            int32_t cap = players.int32(s, 0x306);
            int32_t cur = players.int32(s, 0x30a);
            int32_t delta = income - upkeep;
            if (cur + delta > cap) delta = (cap < cur) ? (delta < 0 ? delta : 0) : (cap - cur);
            int32_t next = cur + delta;
            players.set_int32(s, 0x30a, next);
            players.set_int32(s, 0x30e, wrap_add(players.int32(s, 0x30e), income));
            if (next < 0) {
                players.set_int32(s, 0x30a, 0);
                players.set_int32(s, 0x32e, (players.int32(s, 0x32e) | 0x80) & 0x0fffffff);
                players.set_int32(s, 0x326, 0);
            } else {
                players.set_int32(s, 0x32e, players.int32(s, 0x32e) & ~0x80);
            }
        }
    }
    selection.refresh_flags |= 1;
}

void MovementWorld::economy_resource_tick() {
    for (int32_t s = 1; s <= 12; ++s) {
        int32_t income = players.int32(s, 0x316);
        int32_t upkeep = players.int32(s, 0x312);
        int32_t cap = players.int32(s, 0x31a);
        int32_t cur = players.int32(s, 0x31e);
        int32_t delta = income - upkeep;
        if (cur + delta > cap) delta = (cap < cur) ? (delta < 0 ? delta : 0) : (cap - cur);
        int32_t next = cur + delta;
        players.set_int32(s, 0x31e, next);
        players.set_int32(s, 0x322, wrap_add(players.int32(s, 0x322), income));
        if (next < 0) {
            players.set_int32(s, 0x31e, 0);
            players.set_int32(s, 0x32e, players.int32(s, 0x32e) | 0x100);
            if (players.int32(s, 0x326) >= 2500) players.set_int32(s, 0x326, 2500);
        } else {
            players.set_int32(s, 0x32e, players.int32(s, 0x32e) & ~0x100);
        }
    }
    selection.refresh_flags |= 1;
}

void MovementWorld::economy_influence_tick() {
    for (int32_t s = 1; s <= 12; ++s) {
        int32_t inf = players.int32(s, 0x326);
        if (inf < 5000) players.set_int32(s, 0x326, inf + 5);
    }
}

// ===== Live mission startup & full-loop frame tick =====

bool MovementWorld::is_leader_unit_type(int32_t type) const {
    if (type < 0x0c || type > 0x45) return false;
    return tables.executable.byte(0x464ca8 + (type - 0x0c)) < 4;
}

void MovementWorld::discover_leaders(int32_t min_side) {
    bool found[5] = {};
    for (int32_t id = 1; id < 2048; ++id) {
        if (entities.category(id) != 1) continue;
        int32_t owner = entities.int32(id, 0x4a);
        if (owner < min_side || owner > 4 || found[owner]) continue;
        if (!is_leader_unit_type(entities.type(id))) continue;
        found[owner] = true;
        players.set_int32(owner, 0x37e, id);
        int32_t fac = entity_faction(id);
        if (fac > 0) {
            players.set_int32(owner, 0x2a, fac);
            players.set_int32(owner, 0x2e, fac);
        }
    }
}

void MovementWorld::rebuild_fresh_mission_lists() {
    for (int32_t s = 1; s <= 12; ++s) {
        players.set_int32(s, 0x382, 0); players.set_int32(s, 0x386, 0);
        players.set_int32(s, 0x38a, 0); players.set_int32(s, 0x38e, 0);
        players.set_int32(s, 0x392, 0); players.set_int32(s, 0x396, 0);
        players.set_int32(s, 0x39a, 0); players.set_int32(s, 0x39e, 0);
        players.set_int32(s, 0x362, 0); players.set_int32(s, 0x366, 0);
        players.set_int32(s, 0x36a, 0); players.set_int32(s, 0x36e, 0);
        players.set_int32(s, 0x372, 0); players.set_int32(s, 0x376, 0);
        players.set_int32(s, 0x37a, 0);
        if (s != local_player) players.set_int32(s, 0x2a, 0);
        players.set_int32(s, 0x2e, 0);
        for (int32_t t = 0; t < 0x68; ++t) {
            players.set_int32(s, 0x106 + 4 * t, 0);
            players.set_int32(s, 0x3a2 + 8 * t, 0);
            players.set_int32(s, 0x3a6 + 8 * t, 0);
        }
        for (int32_t b = 0; b < 0x2d; ++b) players.set_int32(s, 0x36 + 4 * b, 0);
    }
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        int32_t cat = entities.category(e), type = entities.type(e);
        int32_t owner = entities.int32(e, 0x4a);
        if (cat == 2 && owner != 0) {
            int32_t count = cargo_slot_count(e);
            bool has_passenger = false;
            for (int32_t i = 0; i < count; ++i) {
                int32_t p = entities.int32(e, 0xba + 4 * i);
                if (p == -0x32) { entities.set_int32(e, 0xba + 4 * i, 0); continue; }
                if (p != 0) {
                    if (entities.category(p) != 0) has_passenger = true;
                    else entities.set_int32(e, 0xba + 4 * i, 0);
                }
            }
            if (!has_passenger) { entities.set_int32(e, 0x4a, 0); owner = 0; }
        }
        set_flag(e, 0x56, static_cast<int32_t>(0x80000000u), true);
        if ((cat == 1 || cat == 2) && type >= 0 && type < 0x68) {
            int32_t max_hp = tables.executable.int32(0x4bc4d4 + 184 * type);
            int32_t hp = entities.int32(e, 0xca);
            if (hp < 0 || hp > max_hp) entities.set_int32(e, 0xca, max_hp);
        }
        if (cat == 3 && type >= 0 && type < 0x2d) {
            bool can_flip = tables.executable.byte(0x4ca604 + 110 * type) != 0;
            bool flip = can_flip && ((movement_rng ? movement_rng->next() : 0) % 10 < 5);
            set_flag(e, 0x14e, 0x10000000, flip);
        }
        entities.set_int32(e, 0x6a, 0); entities.set_int32(e, 0x6e, 0);
        entities.set_int32(e, 0x72, 0); entities.set_int32(e, 0x76, 0);
        entities.set_int32(e, 0x7a, 0); entities.set_int32(e, 0x7e, 0);
        if (owner >= 1 && owner <= 11) {
            int32_t all_tail = players.int32(owner, 0x386);
            if (all_tail == 0) players.set_int32(owner, 0x382, e);
            else { entities.set_int32(all_tail, 0x6e, e); entities.set_int32(e, 0x6a, all_tail); }
            players.set_int32(owner, 0x386, e);
            if (cat == 1) {
                int32_t u_tail = players.int32(owner, 0x39e);
                if (u_tail == 0) players.set_int32(owner, 0x39a, e);
                else { entities.set_int32(u_tail, 0x76, e); entities.set_int32(e, 0x72, u_tail); }
                players.set_int32(owner, 0x39e, e);
                players.set_int32(owner, 0x36a, wrap_add(players.int32(owner, 0x36a), 1));
                players.set_int32(owner, 0x36e, wrap_add(players.int32(owner, 0x36e), 1));
                if (type >= 0 && type < 0x68) {
                    players.set_int32(owner, 0x106 + 4 * type, wrap_add(players.int32(owner, 0x106 + 4 * type), 1));
                    int32_t t_tail = players.int32(owner, 0x3a6 + 8 * type);
                    if (t_tail == 0) players.set_int32(owner, 0x3a2 + 8 * type, e);
                    else { entities.set_int32(t_tail, 0x7e, e); entities.set_int32(e, 0x7a, t_tail); }
                    players.set_int32(owner, 0x3a6 + 8 * type, e);
                }
            } else if (cat == 2) {
                int32_t v_tail = players.int32(owner, 0x38e);
                if (v_tail == 0) players.set_int32(owner, 0x38a, e);
                else { entities.set_int32(v_tail, 0x76, e); entities.set_int32(e, 0x72, v_tail); }
                players.set_int32(owner, 0x38e, e);
                players.set_int32(owner, 0x36a, wrap_add(players.int32(owner, 0x36a), 1));
                players.set_int32(owner, 0x36e, wrap_add(players.int32(owner, 0x36e), 1));
                if (type >= 0 && type < 0x68) {
                    players.set_int32(owner, 0x106 + 4 * type, wrap_add(players.int32(owner, 0x106 + 4 * type), 1));
                    int32_t t_tail = players.int32(owner, 0x3a6 + 8 * type);
                    if (t_tail == 0) players.set_int32(owner, 0x3a2 + 8 * type, e);
                    else { entities.set_int32(t_tail, 0x7e, e); entities.set_int32(e, 0x7a, t_tail); }
                    players.set_int32(owner, 0x3a6 + 8 * type, e);
                }
            } else if (cat == 3) {
                int32_t b_tail = players.int32(owner, 0x396);
                if (b_tail == 0) players.set_int32(owner, 0x392, e);
                else { entities.set_int32(b_tail, 0x76, e); entities.set_int32(e, 0x72, b_tail); }
                players.set_int32(owner, 0x396, e);
                if (type >= 0 && type < 0x2d && entities.int32(e, 0xca) > 0) {
                    players.set_int32(owner, 0x36 + 4 * type, wrap_add(players.int32(owner, 0x36 + 4 * type), 1));
                    players.set_int32(owner, 0x372, wrap_add(players.int32(owner, 0x372), 1));
                    players.set_int32(owner, 0x376, wrap_add(players.int32(owner, 0x376), 1));
                }
            }
        }
        e = entities.int32(e, 0x96);
    }
}

void MovementWorld::init_mission_ai_422a80(bool skirmish) {
    bool apply_stances = (session_mode == 1);
    for (int32_t s = 1; s <= 11; ++s) {
        if (players.int32(s, 0x37e) != 0 && s != local_player) {
            init_computer_player(s, 4, 0, 0, apply_stances);
        } else {
            init_computer_player(s, 0, 1, 0, apply_stances);
        }
    }
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(e) == 1 && entities.int32(e, 0x4a) == 10) set_flag(e, 0x14e, 8, true);
        e = entities.int32(e, 0x96);
    }
    if (custom_scenario_4c6174 || skirmish) {
        for (int32_t s = 1; s <= 11; ++s) {
            if (players.int32(s, 0x37e) != 0 && s != local_player) {
                init_computer_player(s, 4, 0, 1, apply_stances);
            }
        }
        return;
    }
    if ((session_mode != 0 && session_mode != 2) || death_script < 1 || death_script > 48) return;
    auto ai = [&](int32_t side, int32_t mode, int32_t flags, int32_t atk) {
        init_computer_player(side, mode, flags, atk, apply_stances);
    };
    auto setup_s24_s28_side2 = [&]() {
        for (int32_t cat : {1, 2}) {
            for (int32_t y = 0; y < 128; ++y) {
                for (int32_t x = 0; x < 128; ++x) {
                    int32_t u = occupant(cat, x, y);
                    if (u == 0 || entities.int32(u, 0x4a) != 2) continue;
                    entities.set_int16(u, 0xe2, 0xff);
                    entities.set_int16(u, 0xe4, 0xff);
                    entities.set_int32(u, 0x17e, 0x2f);
                    entities.set_int32(u, 0x182, 1);
                    entities.set_int32(u, 0x62, 0);
                    set_flag(u, 0x14e, 0x08, false);
                    set_flag(u, 0x14e, 0x10, false);
                    set_flag(u, 0x14e, 0x20, false);
                    entities.set_int16(u, 0x1ec, 0);
                }
            }
        }
    };
    ai(0, 1, 1, 0);
    switch (death_script) {
    case 1: case 2: case 4: case 6: case 19: case 25: case 35: case 37: case 38: case 44:
        ai(2, 0, 1, 0); break;
    case 3: case 7: case 11: case 13: case 15: case 16: case 17: case 20: case 22: case 27:
    case 39: case 42: case 45: case 48:
        ai(2, 0, 1, 0); ai(3, 0, 1, 0); break;
    case 5: case 30: case 32:
        ai(2, 0, 1, 0); ai(3, 0, 1, 1); break;
    case 8:
        ai(2, 0, 1, 0); ai(3, 4, 0, 1); ai(4, 4, 0, 1); break;
    case 9: case 46:
        ai(2, 4, 0, 1); ai(3, 4, 0, 1); break;
    case 10: case 29:
        ai(2, 4, 0, 1); break;
    case 12: case 34: case 41:
        ai(2, 0, 1, 1); break;
    case 14: case 18: case 21:
        ai(2, 0, 1, 0); ai(3, 0, 1, 0); ai(4, 3, 1, 0); break;
    case 23:
        ai(2, 0, 1, 1); ai(3, 0, 1, 0); break;
    case 24: case 28:
        ai(2, 0, 1, 0); setup_s24_s28_side2(); break;
    case 26:
        ai(2, 0, 1, 0); ai(4, 3, 1, 0); break;
    case 31:
        ai(3, 0, 1, 0); break;
    case 33:
        ai(2, 0, 1, 1); ai(4, 3, 1, 0); break;
    case 36: case 43: break;
    case 40:
        ai(2, 4, 0, 1); ai(3, 0, 1, 1); ai(4, 3, 1, 0); break;
    case 47:
        ai(2, 0, 1, 0); ai(3, 4, 0, 1); break;
    default: break;
    }
}

void MovementWorld::mana_regen_tick() {
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        if (entities.category(e) == 1) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7) {
                int32_t max_mana = tables.executable.int32(0x4bc518 + 184 * entities.type(e));
                int32_t cur = entities.int32(e, 0xe6);
                if (cur < max_mana) entities.set_int32(e, 0xe6, std::min(max_mana, cur + 1));
            }
        }
        e = entities.int32(e, 0x96);
    }
}

bool MovementWorld::live_game_frame(int32_t frame) {
    if (session_mode != 1) trigger_tick();
    if (records_world_draws) {
        sprite_hits.begin_frame();
        hit_frame_available = true;
    }
    mission_win_check(frame, custom_scenario_4c6174);
    if (mission_outcome_flags() != MissionOutcome::Ongoing) return true;
    if (frame > 0) {
        if (frame % 28 == 0) mana_regen_tick();
        if (frame % 720 == 0) economy_upkeep_tick();
        if (frame % 1200 == 0) economy_resource_tick();
        if (frame % 16 == 0) economy_influence_tick();
    }
    movement_frame(frame);
    return false;
}

void MovementWorld::start_live_mission(
    int32_t faction, int32_t mission_idx, bool tutorial, bool skirmish,
    std::optional<uint32_t> seed, uint8_t leader_type,
    const std::optional<std::pair<std::array<uint8_t, 0xa00>, std::array<uint8_t, 0x1e00>>>& hero_roster,
    const std::optional<WarsavMemory>& hall_carry) {
    if (mission_idx > 0 && leader_type == 0 && !tutorial && !skirmish) {
        constexpr std::array<uint8_t, 5> kDefaultLeaders{0, 0xc, 0x1f, 0x31, 0x42};
        leader_type_4c5588 = (faction >= 1 && faction <= 4) ? kDefaultLeaders[static_cast<size_t>(faction)] : 0;
    } else {
        leader_type_4c5588 = leader_type;
    }
    if (hero_roster.has_value()) {
        hero_roster_8b0a30 = hero_roster->first;
        hero_cargo_74d3e0 = hero_roster->second;
    }
    campaign_faction = faction;
    mission_index = mission_idx;
    campaign_mission = campaign_death_script(faction, mission_idx);
    tutorial_mode = tutorial;
    live_mission_mode = true;
    local_player = 1;
    if (faction >= 1 && faction <= 4) players.set_int32(local_player, 0x2a, faction);
    session_mode = skirmish ? 2 : 0;
    if (auto recs = map.trigger_records(); recs.has_value()) compile_triggers(*recs);
    death_script = (tutorial || skirmish) ? 0 : campaign_death_script(faction, mission_idx);
    movement_rng = CRand(seed.value_or(1u));
    auto start_marker = Warsav::level_start_marker(map.bytes());
    if (!skirmish && !tutorial && !custom_scenario_4c6174 && mission_idx != 0) {
        if (hall_carry.has_value()) {
            hall_memory = *hall_carry;
            hall_carry_in_480622(start_marker.value_or(Cell{0, 0}));
        } else {
            cleanup_carry_markers_480240();
        }
        rebuild_live_list_47dd30();
        rebuild_occupants_47ddd0();
    }
    if (map.bytes().size() > 353 && map.bytes()[353] != 0xff) {
        rebuild_fresh_mission_lists();
        discover_leaders((skirmish || tutorial || custom_scenario_4c6174) ? 1 : 2);
    }
    if (!skirmish && !custom_scenario_4c6174 && start_marker.has_value()) {
        place_mission_leader(start_marker->x, start_marker->y, mission_idx);
    }
    had_initial_leader = (players.int32(1, 0x37e) != 0);
    init_mission_ai_422a80(skirmish);
    bool apply_stances = (session_mode == 1);
    init_computer_player(0, 1, 1, 0, apply_stances);
    init_computer_player(11, 8, 1, 0, apply_stances);
    set_player_flags(1, (player_flags(1) | 1) & ~2);
    if (faction == 3) players.set_int32(1, 0x32a, players.int32(1, 0x32a) | 0x10000);
}

} // namespace ww2
