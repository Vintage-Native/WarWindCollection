#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>

namespace ww2 {

// --- AreaDamage ---
int32_t MovementWorld::roll_range(int32_t lo, int32_t hi) {
    return lo + rand_next() % (hi - lo) + 1;
}

int32_t MovementWorld::weapon_class(int32_t e) const {
    return tables.exe->i32(0x4bc548u + 184u * static_cast<uint32_t>(entities.type(e)));
}

void MovementWorld::area_damage(Cell cell, int32_t s, int32_t kind) {
    int32_t x = cell.x, y = cell.y;
    for (int32_t Y = y - 1; Y <= y + 1; ++Y) {
        if (Y < 0 || Y >= kHeight) continue;
        for (int32_t X = x - 1; X <= x + 1; ++X) {
            if (X < 0 || X >= kWidth) continue;
            int32_t idx = Y * kWidth + X;
            int32_t o = occupants[static_cast<size_t>(idx)] & 0xffff;
            int32_t w = (X == x && Y == y) ? 1 : 2;
            if (w == 1) {
                int32_t n = spawn_entity(0x1b, 8, s).value_or(0);
                entities.set_i16(n, 0x4e, static_cast<int16_t>(X));
                entities.set_i16(n, 0x50, static_cast<int16_t>(Y));
                entities.set_i32(n, 0x52, static_cast<int32_t>(0x80010353u));
                entities.set_i32(n, 8, 0);
                if (terrain_class(X, Y) == 1) {
                    int32_t t = scenery(idx);
                    if (t == 0x172) scenery_changes[idx] = roll_range(0x3f, 0x43);
                    else if (t >= 0x3f && t <= 0x44) scenery_changes[idx] = roll_range(0x3c, 0x3e);
                }
            }
            while (o != 0) {
                o = tower_redirect(s, o);
                if (o == 0) break;
                int32_t next = (entities.category(o) == 3) ? 0 : (entities.next_occupant(o, X, Y) & 0xffff);
                if (entities.category(o) == 6 && (entities.type(o) == 0x10 || entities.type(o) == 0x11) && entities.i32(o, 0x62) != -1) {
                    barrel_explosion(o);
                }
                int32_t m = entities.mode(o);
                if (m == 6 || m == 7 || (entities.flags(o) & 0x20) != 0) {
                    o = entities.next_occupant(o, X, Y) & 0xffff;
                    continue;
                }
                mark_fighting(o);
                int32_t d = blast_roll(s, kind, w);
                if ((entities.u8(s, 0x48) & 8) != 0) {
                    d += 3;
                } else {
                    d -= entities.i32(o, 0xf2);
                    if (weapon_class(o) == 3) d -= 3;
                }
                d = damage_bonus(d, s, o);
                if (damage(s, o, d, false, true)) {
                    if (s != o && entities.i32(s, 0xb6) == o) {
                        set_flag(s, 0x56, 0x8000, false);
                        entities.set_i32(s, 0x1e4, 0);
                    }
                    if (entities.type(s) == 9) {
                        int32_t div = tables.exe->i32(0x4bcb4c);
                        int32_t r1 = rand_next();
                        if (entities.i32(s, 0xca) + r1 % div > entity_value(s)) {
                            entities.set_i32(s, 0xca, entity_value(s));
                        } else {
                            entities.set_i32(s, 0xca, entities.i32(s, 0xca) + rand_next() % div);
                        }
                        if ((entities.flags(s) & 1) != 0) selection.refresh_flags |= 4;
                    }
                } else if (entities.type(o) == 1) {
                    remove_status(o, 6);
                    set_flag(o, 0x14e, 0x400, true);
                    set_flag(o, 0x5a, 4, true);
                    add_status(o, 0x50, 6);
                    entities.set_i32(o, 0xb6, s);
                    set_order_mode(o, 0);
                    retaliate(o, s, 0);
                } else if (entities.category(o) <= 3) {
                    retaliate(o, s, 0);
                }
                o = next;
            }
        }
    }
}

uint32_t MovementWorld::cell_distance(Cell a, Cell b) const {
    int32_t dx = wrap_sub(a.x, b.x), dy = wrap_sub(a.y, b.y);
    uint32_t n = static_cast<uint32_t>(wrap_add(wrap_mul(dx, dx), wrap_mul(dy, dy)));
    uint32_t r = static_cast<uint32_t>(std::sqrt(static_cast<double>(n)));
    while (static_cast<uint64_t>(r) * r > n) --r;
    while (static_cast<uint64_t>(r + 1) * (r + 1) <= n) ++r;
    return r;
}

void MovementWorld::chase_target(int32_t e, int32_t t) {
    if (garrison_building(e) != 0 && (entities.flags(e) & 0x200000) == 0 && entities.mode(e) != 0xad) {
        cancel_target_order(e, 1);
        return;
    }
    set_flag(e, 0x56, 0x40, false);
    Cell own(entities.x(e), entities.y(e));
    Cell cell = (t != 0) ? Cell(entities.x(t), entities.y(t)) : Cell(entities.i32(e, 0x146), entities.i32(e, 0x142));
    const auto* img = tables.exe;
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e));
    int32_t m = entities.mode(e);
    bool ok = true;

    auto chase = [&](bool vehicle) {
        auto pit = paths.find(e);
        bool has_path = pit != paths.end() && !pit->second.empty();
        if (!vehicle && entities.i16(e, 0xe2) == cell.x && entities.i16(e, 0xe4) == cell.y && has_path) return;
        if (vehicle && entities.i16(e, 0xe2) == cell.x && entities.i16(e, 0xe4) == cell.y) return;
        entities.set_i16(e, 0xe2, static_cast<int16_t>(cell.x));
        entities.set_i16(e, 0xe4, static_cast<int16_t>(cell.y));
        if (vehicle) release_cell(entities.x(e), entities.y(e));
        PathQueue queue = pending_requests;
        int32_t r = route_or_queue(e, own, cell, PathHandler::Replace, queue);
        pending_requests = std::move(queue);
        if (r == 0) return;
        auto pit2 = paths.find(e);
        if (pit2 == paths.end() || pit2->second.empty()) {
            set_flag(e, 0x56, 0x40000, true);
            cancel_target_order(e, 1);
            if (!vehicle && (entities.i32(e, 0x14e) & 0x80) != 0) entities.set_i32(e, 0x17e, 5);
            return;
        }
        if ((entities.flags(e) & 2) != 0) return;
        if (!vehicle && (entities.i32(e, 0x5a) & 4) != 0) return;
        path_set(e);
        set_flag(e, 0x56, 0x40, false);
    };

    switch (entities.category(e)) {
        case 1: {
            if ((entities.i32(e, 0x14e) & 0x2000) != 0) return;
            if ((entities.flags(e) & 0x10) != 0 && cell_distance(own, cell) > static_cast<uint32_t>(img->i32(d0 + 0x34) + 7)) {
                ok = false;
                deliver(e, std::nullopt, PathHandler::Replace);
                set_order_mode(e, 0);
                entities.set_i32(e, 0xb6, 0);
            }
            if ((hud_order_mode == 0xae || hud_order_mode == 0xad) && within_order_range(e, cell, 0x10) == 0) ok = false;
            int32_t uf = img->i32(d0 + 8);
            if ((entities.flags(e) & 0x200000) == 0 && m != 0x66 && m != 0xab && !((uf & 8) != 0 && (uf & 1) != 0) && (uf & 0x20) == 0) {
                if (!can_reach(cell.x, cell.y, own.x, own.y)) ok = false;
            }
            if (ok) {
                int32_t mode = entities.mode(e);
                if ((entities.i32(e, 0x14e) & 0x10) == 0 || (mode >= 1 && mode <= 5)) {
                    chase(false);
                    return;
                }
            }
            entities.set_i32(e, 0xb6, 0);
            set_flag(e, 0x56, 0x10, false);
            int32_t mode = entities.mode(e);
            if (mode != 6 && mode != 7) {
                set_order_mode(e, 0);
                if ((entities.i32(e, 0x14e) & 0x80) != 0) entities.set_i32(e, 0x17e, 5);
                set_flag(e, 0x14e, 0x80, false);
                stop_unit(e);
                entities.set_i32(e, 8, 0);
            }
            set_flag(e, 0x56, 0x40, false);
            break;
        }
        case 2: {
            if ((entities.flags(e) & 0x10) != 0 && cell_distance(own, cell) > static_cast<uint32_t>(img->i32(d0 + 0x34) + 7)) {
                ok = false;
                deliver(e, std::nullopt, PathHandler::Replace);
            }
            if ((entities.flags(e) & 0x200000) == 0 && m != 0xae && m != 0xad && m != 0x66 && m != 0xab) {
                if (!can_reach(cell.x, cell.y, own.x, own.y)) ok = false;
            }
            if (ok) { chase(true); return; }
            entities.set_i32(e, 0xb6, 0);
            set_flag(e, 0x56, 0x10, false);
            if (entities.i32(e, 0xca) != 0) {
                set_order_mode(e, 0);
                stop_unit(e);
            }
            break;
        }
        default: break;
    }
}

bool MovementWorld::fires_projectile(int32_t e, int32_t r) const {
    int32_t m = entities.mode(e);
    if (m == 4 || m == 5) return false;
    int32_t w = weapon_class(e);
    if (r == 1 && w == 3) return false;
    if (w < 0 || w > 12) return false;
    return tables.exe->byte(0x42dd1cu + static_cast<uint32_t>(w)) != 3;
}

void MovementWorld::direct_hit(int32_t e, int32_t t, int32_t r) {
    bool converted = false;
    int32_t m = entities.mode(e);
    if (m == 3 || m == 4) {
        Cell aim = (t != 0) ? Cell(entities.x(t), entities.y(t)) : Cell(entities.i32(e, 0x146), entities.i32(e, 0x142));
        if (m == 4) {
            if (!flee_instead(e, aim)) set_order_mode(e, 1);
            drop_armed_item(e, aim);
        } else {
            use_special_item(e, aim);
        }
        return;
    }
    if (m == 5) {
        if (t == 0 || entities.category(t) != 1 || entities.i32(t, 0x4a) != 0) {
            cancel_target_order(e, 1);
            return;
        }
        int32_t v = entities.i32(e, 0x102);
        if (30 * v - 30 >= rand_next() % 100 + 1) {
            converted = true;
            set_order_mode(t, 0);
            set_flag(t, 0x14e, 0x80, false);
            entities.set_i32(t, 0xb6, 0);
            int32_t o = entities.i32(e, 0x4a);
            if (local_player == o || (o != 0 && (side_flags(o) & 2) != 0 && network_game_active) || session_mode == 0) {
                set_flag(t, 0x56, static_cast<int32_t>(0x80000000u), true);
            }
            entities.set_i32(t, 0x4a, o);
            entities.set_i32(t, 0x56, 0x200);
            entities.set_i32(t, 0x5a, 0);
            if (o > 0 && o < 13) {
                players.add_i32(o, 0x106u + 4u * static_cast<size_t>(entities.type(e)), 1);
                players.add_i32(o, 0x36e, 1);
                players.add_i32(o, 0x36a, 1);
            }
            entities.set_i32(e, 0x1fe, entities.i32(e, 0x1fe) + 1);
            entities.set_i32(t, 0x1fe, e);
        }
    }
    switch (weapon_class(e)) {
        case 0: case 1: case 2: case 9: hit_roll(e, t, r, 1); break;
        case 3: class3_attack(e, r); break;
        case 4: case 5: case 7: case 12: (void)scatter_attack(e, t, r); break;
        case 6: case 10: case 11: melee_beam_attack(e, t, r); break;
        case 8:
            if (entities.type(e) == 0x3a) dual_line_attack(e);
            else line_attack(e, entities.y(e), entities.x(e));
            break;
        default: break;
    }
    if (converted) {
        entities.set_i32(t, 0x10, 5);
        cancel_target_order(e, 1);
    }
    int32_t m2 = entities.mode(e);
    if (m2 != 6 && m2 != 7 && entities.type(e) == 9 && (entities.flags(e) & 0x20) == 0) {
        entities.set_i32(e, 8, 0);
        set_order_mode(e, 0x7f);
        if ((entities.flags(e) & 1) != 0) deselect(e);
    }
}

void MovementWorld::hit_roll(int32_t e, int32_t t, int32_t r, int32_t a4) {
    const auto* img = tables.exe;
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e));
    int32_t k2 = (a4 == 0) ? 2 : 1;
    int32_t chance = 65;
    if (session_mode != 1) {
        chance = (entities.i32(e, 0x4a) == local_player)
            ? img->i32(0x4c3be0u + 4u * static_cast<uint32_t>(difficulty))
            : img->i32(0x4c3bc8u + 4u * static_cast<uint32_t>(difficulty));
    }
    set_flag(e, 0x56, 0x10, true);
    int32_t n = 0;
    if (r != 1 && img->i32(d0 + 0x78) != 9) n = img->i32(d0 + 0x24);
    else { r = 0; n = img->i32(d0 + 0x18); }
    if (r == 1) chance += 15;
    if (garrison_building(e) != 0) chance += 15;
    auto less = [&](int32_t v) { chance = (chance - v > 0) ? (chance - v) : 0; };
    int32_t o = entities.i32(e, 0x4a);
    if (o != 0) {
        int32_t f = side_flags(o);
        if ((f & 0x20000000) != 0) chance += 10;
        if ((f & 0x80) != 0 && cargo_resource_value(e) > 0) less(30);
        if ((f & 0x100) != 0 && entity_capacity(e) > 0) less(30);
    }
    if ((entities.i32(e, 0x14e) & 2) != 0) chance += 30;
    chance += img->i32(d0 + 0x30);
    if (t != 0) {
        if ((entities.flags(t) & 2) != 0) less(10);
        if ((entities.flags(t) & 0x200000) != 0) less(20);
        if (entities.category(t) == 2) chance += 10;
        if ((img->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(t))) & 2) != 0) less(10);
        if (entities.category(t) == 3) chance += 30;
        int32_t ot = entities.i32(t, 0x4a);
        if (ot != 0 && (side_flags(ot) & 0x10000000) != 0) less(30);
    }
    mark_fighting(e);
    if (t != 0) mark_fighting(t);
    if (t == 0) return;
    int32_t armor = entities.i32(t, 0xf2);
    int32_t total = 0;
    for (int32_t i = n; i > 0; --i) {
        if (rand_next() % 100 < chance) {
            int32_t d = blast_roll(e, r, k2);
            d = ((entities.u8(e, 0x48) & 8) != 0) ? (d + 3) : (d - armor);
            if (d < 0) d = 0;
            total += d;
        }
    }
    total = damage_bonus(total, e, t);
    if (damage(e, t, total, false, img->i32(d0 + 0x20) != 0)) {
        if (entities.type(e) == 9) {
            int32_t div = img->i32(0x4bcb4c);
            int32_t v = entities.i32(e, 0xca) + rand_next() % div;
            if (v > entity_value(e)) entities.set_i32(e, 0xca, entity_value(e));
            else entities.set_i32(e, 0xca, entities.i32(e, 0xca) + rand_next() % div);
            if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
        }
        return;
    }
    if (entities.type(t) == 1) {
        remove_status(t, 6);
        set_flag(t, 0x14e, 0x400, true);
        set_flag(t, 0x5a, 4, true);
        add_status(t, 0x50, 6);
        entities.set_i32(t, 0xb6, e);
        set_order_mode(t, 0);
        retaliate(t, e, 0);
        return;
    }
    if (entities.category(t) <= 3) retaliate(t, e, 0);
}

int32_t MovementWorld::blast_roll(int32_t s, int32_t kind, int32_t w) {
    if (entities.category(s) == 6 && entities.type(s) == 0x10) return 60 / w;
    uint32_t d = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(s));
    const auto* img = tables.exe;
    return (kind > 1) ? roll_range(img->i32(d + 0x1c), img->i32(d + 0x20))
                      : roll_range(img->i32(d + 0x10), img->i32(d + 0x14));
}

int32_t MovementWorld::side_flags(int32_t side) const {
    return (side > 0 && side < 13) ? players.i32(side, 0x32e) : 0;
}

int32_t MovementWorld::weapon_level(int32_t s) const {
    if (entities.i32(s, 0x112) == -1) return -1;
    int32_t n = entities.i32(s, 0x112);
    for (int32_t slot = 0; slot < 4; ++slot) {
        if (entities.type(entities.i32(s, 0xba + 4 * size_t(slot))) == 0xd) ++n;
    }
    int32_t bs = entities.i32(entities.type(s), 0x4a);
    if ((side_flags(bs) & 0x40000000) != 0) n = wrap_add(n, n);
    return n;
}

int32_t MovementWorld::damage_bonus(int32_t d, int32_t s, int32_t t) const {
    int32_t v = d;
    if (t != 0 && (entities.flags(t) & 0x200000) != 0 && (weapon_class(s) == 3 || weapon_class(s) == 0xc)) v = d / 2;
    int32_t k = weapon_level(s);
    if (k >= 1 && t != 0 && (entities.category(t) == 3
        || (tables.exe->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(t))) & 4) != 0
        || (entities.category(t) == 6 && (entities.type(t) == 0x1e || entities.type(t) == 0x1d)))) {
        v = wrap_mul(k + 1, v);
    }
    if ((entities.i32(s, 0x14e) & 4) != 0) v = wrap_add(v, 10);
    int32_t q = side_flags(entities.i32(entities.type(s), 0x4a));
    if ((q & 0x20000000) != 0) v = wrap_add(v, 5);
    if ((q & static_cast<int32_t>(0x80000000u)) != 0) {
        if ((entities.u8(s, 0x48) & 8) != 0) v = wrap_add(v, 3);
        if (tables.exe->i32(0x4bc518u + 184u * static_cast<uint32_t>(entities.type(s))) != 0) v = wrap_add(v, v);
    }
    if ((entities.i16(s, 0x48) & 0x400) != 0) v = wrap_add(v, v);
    if ((entities.i16(s, 0x48) & 0x800) != 0) v = wrap_add(v, v);
    return v;
}

void MovementWorld::class3_attack(int32_t e, int32_t r) {
    set_flag(e, 0x56, 0x10, true);
    mark_fighting(e);
    int32_t facing = entities.i32(e, 0xea);
    int32_t k = (r == 1) ? ((facing % 2 == 0) ? 1 : 2)
                         : tables.exe->i32(0x4bc504u + 184u * static_cast<uint32_t>(entities.type(e)));
    int16_t x = static_cast<int16_t>(entities.x(e)), y = static_cast<int16_t>(entities.y(e));
    int16_t kk = static_cast<int16_t>(k), km1 = static_cast<int16_t>(kk - 1);
    switch (facing) {
        case 0: y = static_cast<int16_t>(y - kk); break;
        case 1: x = static_cast<int16_t>(x + km1); y = static_cast<int16_t>(y + 1 - kk); break;
        case 2: x = static_cast<int16_t>(x + kk); break;
        case 3: x = static_cast<int16_t>(x + km1); y = static_cast<int16_t>(y + km1); break;
        case 4: y = static_cast<int16_t>(y + kk); break;
        case 5: x = static_cast<int16_t>(x + 1 - kk); y = static_cast<int16_t>(y + km1); break;
        case 6: x = static_cast<int16_t>(x - kk); break;
        case 7: x = static_cast<int16_t>(x + 1 - kk); y = static_cast<int16_t>(y + 1 - kk); break;
        default: break;
    }
    area_damage(Cell(std::clamp<int32_t>(x, 0, 127), std::clamp<int32_t>(y, 0, 127)), e, 2);
}

Cell MovementWorld::scatter_attack(int32_t e, int32_t t, int32_t r) {
    const auto* img = tables.exe;
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e));
    int32_t chance = 65;
    if (session_mode != 1) {
        chance = (entities.i32(e, 0x4a) == local_player)
            ? img->i32(0x4c3be0u + 4u * static_cast<uint32_t>(difficulty))
            : img->i32(0x4c3bc8u + 4u * static_cast<uint32_t>(difficulty));
    }
    set_flag(e, 0x56, 0x10, true);
    if (r == 1 || img->i32(d0 + 0x78) == 9) r = 0;
    if (r == 1) chance += 15;
    auto less = [&](int32_t v) { chance = (chance - v > 0) ? (chance - v) : 0; };
    int32_t o = entities.i32(e, 0x4a);
    if (o != 0) {
        int32_t f = side_flags(o);
        if ((f & 0x20000000) != 0) chance += 10;
        if ((f & 0x80) != 0 && cargo_resource_value(e) > 0) less(30);
        if ((f & 0x100) != 0 && entity_capacity(e) != 0) less(30);
    }
    if ((entities.i32(e, 0x14e) & 2) != 0) chance += 30;
    chance += img->i32(d0 + 0x30);
    if (t != 0) {
        if ((entities.flags(t) & 2) != 0) less(10);
        if ((entities.flags(t) & 0x200000) != 0) less(20);
        uint8_t tb = img->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(t)));
        if ((tb & 1) != 0) chance += 10;
        if ((tb & 2) != 0) less(10);
        if (entities.category(t) == 3) chance += 30;
        int32_t ot = entities.i32(t, 0x4a);
        if (ot != 0 && (side_flags(ot) & 0x10000000) != 0) less(30);
    }
    int16_t ax = 0, ay = 0;
    if (t != 0) {
        ax = static_cast<int16_t>(entities.x(t));
        ay = static_cast<int16_t>(entities.y(t));
        mark_fighting(t);
    } else {
        ax = static_cast<int16_t>(entities.i32(e, 0x146));
        ay = static_cast<int16_t>(entities.i32(e, 0x142));
    }
    mark_fighting(e);
    if (rand_next() % 101 >= chance) {
        ax = static_cast<int16_t>(ax + (rand_next() % 3 - 1));
        ay = static_cast<int16_t>(ay + (rand_next() % 3 - 1));
    }
    Cell aim(ax, ay);
    if (r <= 1) area_damage(aim, e, r);
    return aim;
}

void MovementWorld::emit_beam_lines(int32_t sx, int32_t sy, int32_t tx, int32_t ty, int32_t facing,
                                    const std::array<std::pair<int32_t, int32_t>, 8>& orig,
                                    uint8_t outer_color, uint8_t core_color, bool core_first) {
    static constexpr std::array<std::pair<int32_t, int32_t>, 8> kSideA = {{
        {-1, 0}, {0, -1}, {0, -1}, {1, 0}, {1, 0}, {0, 1}, {0, 1}, {-1, 0}
    }};
    static constexpr std::array<std::pair<int32_t, int32_t>, 8> kSideB = {{
        {1, 0}, {1, 0}, {0, 1}, {0, 1}, {-1, 0}, {-1, 0}, {0, -1}, {0, -1}
    }};
    size_t f = static_cast<size_t>(facing & 7);
    size_t opp = (f + 4) & 7;
    int32_t x0 = 24 * sx + orig[f].first, y0 = 24 * sy + orig[f].second;
    int32_t x1 = 24 * tx + orig[opp].first, y1 = 24 * ty + orig[opp].second;
    BeamLine outer1{x0 + kSideA[f].first, y0 + kSideA[f].second, x1 + kSideB[opp].first, y1 + kSideB[opp].second, outer_color, 7};
    BeamLine outer2{x0 + kSideB[f].first, y0 + kSideB[f].second, x1 + kSideA[opp].first, y1 + kSideA[opp].second, outer_color, 7};
    BeamLine core{x0, y0, x1, y1, core_color, 6};
    if (core_first) {
        drawn_beams.push_back(core);
        drawn_beams.push_back(outer1);
        drawn_beams.push_back(outer2);
    } else {
        drawn_beams.push_back(outer1);
        drawn_beams.push_back(outer2);
        drawn_beams.push_back(core);
    }
}

void MovementWorld::melee_beam_attack(int32_t e, int32_t t, int32_t r) {
    if (t != 0 && (entities.flags(t) & 0x200000) != 0) return;
    const auto* img = tables.exe;
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e));
    int32_t wclass = img->i32(d0 + 0x78);
    if (wclass == 0xa || wclass == 0xb || wclass == 6) {
        int32_t sx = entities.x(e), sy = entities.y(e);
        int32_t tx = static_cast<int16_t>(entities.i32(e, 0x146));
        int32_t ty = static_cast<int16_t>(entities.i32(e, 0x142));
        int32_t f = entities.i32(e, 0xea);
        if (wclass == 6) {
            static constexpr std::array<std::pair<int32_t, int32_t>, 8> kOrig6 = {{
                {11, -9}, {19, -5}, {22, 0}, {21, 4}, {12, 5}, {3, 4}, {2, 0}, {5, -5}
            }};
            emit_beam_lines(sx, sy, tx, ty, f, kOrig6, 0x1c, 0x0f, false);
        } else {
            static constexpr std::array<std::pair<int32_t, int32_t>, 8> kOrigAB = {{
                {12, -6}, {24, -6}, {24, 6}, {24, 17}, {12, 17}, {0, 17}, {0, 6}, {0, -6}
            }};
            emit_beam_lines(sx, sy, tx, ty, f, kOrigAB, wclass == 0xa ? 0x74 : 0x3c, wclass == 0xa ? 0x77 : 0x3f, false);
        }
    }
    set_flag(e, 0x56, 0x10, true);
    int32_t n = 0;
    if (r != 1 && wclass != 9) n = img->i32(d0 + 0x24);
    else { r = 0; n = img->i32(d0 + 0x18); }
    mark_fighting(e);
    if (t != 0) mark_fighting(t);
    int32_t cost = img->i32(d0 + 0xa4);
    if (cost != -1) {
        int32_t rem = wrap_sub(entities.i32(e, 0xe6), cost);
        if (rem < 0) return;
        entities.set_i32(e, 0xe6, rem);
    }
    if (t == 0) return;
    int32_t armor = entities.i32(t, 0xf2);
    int32_t total = 0;
    for (int32_t i = n; i > 0; --i) {
        int32_t d = blast_roll(e, r, 1);
        d = ((entities.u8(e, 0x48) & 8) != 0) ? (d + 3) : (d - armor);
        if (d < 0) d = 0;
        total += d;
    }
    total = damage_bonus(total, e, t);
    if (damage(e, t, total, false, false)) return;
    if (entities.type(t) == 1) {
        remove_status(t, 6);
        set_flag(t, 0x14e, 0x400, true);
        set_flag(t, 0x5a, 4, true);
        add_status(t, 0x50, 6);
        entities.set_i32(t, 0xb6, e);
        set_order_mode(t, 0);
        retaliate(t, e, 0);
        return;
    }
    if (weapon_class(e) == 0xa && entities.category(t) == 1) {
        if (img->i32(d0 + 0xac) > 1) return;
        int32_t s = reload_time(t, 2);
        int32_t v = static_cast<int32_t>(static_cast<double>(s) * 1.5);
        set_flag(t, 0x14e, 0x40000, true);
        remove_status(t, 2);
        set_flag(t, 0x5a, 4, true);
        add_status(t, v, 2);
        entities.set_i32(t, 0x62, v);
        deliver(t, std::nullopt, PathHandler::Replace);
        retaliate(t, e, 0);
        deselect(t);
        return;
    }
    if (entities.category(t) <= 3) retaliate(t, e, 0);
}

bool MovementWorld::burnable_scenery(int32_t x, int32_t y) const {
    int32_t s = scenery(y * kWidth + x);
    return s <= 0x23 || (s >= 0x4c && s <= 0x4d) || (s >= 0x78 && s <= 0x7b)
        || (s >= 0xd0 && s <= 0xdb) || (s >= 0xe8 && s <= 0xf3);
}

void MovementWorld::line_attack(int32_t e, int32_t y, int32_t x) {
    bool killed = false;
    int32_t facing = entities.i32(e, 0xea);
    if ((entities.flags(e) & 0x40) != 0) set_flag(e, 0x56, 0x40, false);
    int32_t dx = (facing >= 0 && facing < 8) ? kDirectionDeltas[static_cast<size_t>(facing)].first : 0;
    int32_t dy = (facing >= 0 && facing < 8) ? kDirectionDeltas[static_cast<size_t>(facing)].second : 0;
    set_flag(e, 0x56, 0x10, true);
    int32_t kind = 0;

    auto hit_cell = [&](int32_t cx, int32_t cy, int32_t w, int32_t flag_mask) {
        if (cx < 0 || cx >= kWidth || cy < 0 || cy >= kHeight) return;
        int32_t idx = cy * kWidth + cx;
        if (burnable_scenery(cx, cy)) {
            int32_t tick = static_cast<int32_t>(network_orders ? network_orders->tick : 0u);
            int32_t rem = wrap_add(wrap_add(tick, cx), cy) % 5;
            scenery_changes[idx] = 4 * rem + 0x98;
            update_coarse_resource_mask(cx, cy);
        }
        int32_t o = occupants[static_cast<size_t>(idx)] & 0xffff;
        while (o != 0) {
            int32_t t = tower_redirect(e, o);
            int32_t next = (entities.category(t) == 3) ? 0 : (entities.next_occupant(t, cx, cy) & 0xffff);
            int32_t m = entities.mode(t);
            if (m == 6 || m == 7 || (entities.flags(t) & 0x200020) != 0 || e == t) {
                o = entities.next_occupant(t, cx, cy) & 0xffff;
                continue;
            }
            int32_t d = blast_roll(e, kind, w);
            if ((entities.u8(e, 0x48) & flag_mask) != 0) d += 3;
            else { d -= entities.i32(t, 0xf2); if (d <= 0) d = 0; }
            d = damage_bonus(d, e, t);
            if (damage(e, t, d, false, true)) {
                killed = true;
                if (e != t && entities.i32(e, 0xb6) == t) {
                    set_order_mode(e, 0);
                    set_flag(e, 0x14e, 0x80, false);
                    entities.set_i32(e, 0xb6, 0);
                }
            }
            if (!killed) {
                if (entities.type(t) == 1) {
                    remove_status(t, 6);
                    set_flag(t, 0x14e, 0x400, true);
                    set_flag(t, 0x5a, 4, true);
                    add_status(t, 0x50, 6);
                    entities.set_i32(t, 0xb6, e);
                    set_order_mode(t, 0);
                    retaliate(t, e, 0);
                } else if (entities.category(t) <= 3) {
                    retaliate(t, e, 0);
                }
            }
            o = next;
        }
    };

    int32_t cx = x, cy = y;
    for (int32_t i = 0; i < 3; ++i) {
        cx += dx; cy += dy;
        hit_cell(cx, cy, 1, 8);
        kind = 1;
    }
    const auto* img = tables.exe;
    for (int32_t k = 0; k < 7; ++k) {
        uint32_t entry = 0x4c3a08u + 56u * static_cast<uint32_t>(facing) + 8u * static_cast<uint32_t>(k);
        hit_cell(x + img->i16(entry), y + img->i16(entry + 2), img->i32(entry + 4), 6);
        kind = 1;
    }
}

void MovementWorld::dual_line_attack(int32_t e) {
    uint32_t base = 0x4c39c8u + 8u * static_cast<uint32_t>(entities.i32(e, 0xea));
    const auto* img = tables.exe;
    line_attack(e, entities.y(e) + img->i16(base + 2), entities.x(e) + img->i16(base));
    line_attack(e, entities.y(e) + img->i16(base + 6), entities.x(e) + img->i16(base + 4));
}

int32_t MovementWorld::within_order_range(int32_t e, Cell cell, int32_t r) const {
    int32_t facing = entities.i32(e, 0xea);
    int32_t bonus = ((facing < 2 || facing > 4) && tables.exe->i32(0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e)) + 0xacu) == 2) ? 1 : 0;
    int32_t dx = wrap_sub(static_cast<int16_t>(cell.x), static_cast<int16_t>(entities.x(e)));
    int32_t dy = wrap_sub(static_cast<int16_t>(cell.y), static_cast<int16_t>(entities.y(e)));
    int32_t d = static_cast<int32_t>(std::trunc(std::abs(std::sqrt(static_cast<double>(wrap_add(wrap_mul(dx, dx), wrap_mul(dy, dy)))))));
    return (r + bonus < d) ? 0 : d;
}

void MovementWorld::barrel_explosion(int32_t o) {
    if (entities.i32(o, 0x62) == -1) return;
    entities.set_i32(o, 0x62, -1);
    area_damage(Cell(entities.x(o), entities.y(o)), o, 0);
    delete_entity(o);
}

// --- Retaliation ---
void MovementWorld::offset_behind_aggressor(int32_t t, int32_t a, bool always) {
    int32_t d = Direction::choose(Cell(entities.x(t), entities.y(t)), Cell(entities.x(a), entities.y(a)));
    if (d >= 2 && d <= 4) return;
    if (!always && tables.unit_class(entities.type(a)) != 2 && entities.category(a) != 3) return;
    auto [dx, dy] = kDirectionDeltas[static_cast<size_t>((d + 4) % 8)];
    entities.set_i32(t, 0x146, entities.x(a) + dx);
    entities.set_i32(t, 0x142, entities.y(a) + dy);
}

void MovementWorld::retaliate(int32_t t, int32_t a, int32_t flag) {
    if (t == 0) return;
    int32_t o = entities.i32(t, 0x4a);
    if (entities.i32(a, 0x4a) == o) return;
    if (entities.type(t) == 1 && entities.category(a) == 3 && (entities.i32(t, 0x14e) & 0x400) == 0) {
        entities.set_i32(t, 0xb6, a);
        set_order_mode(t, 1);
        set_flag(a, 0x56, 0x10, false);
        remove_status(t, 0);
        add_status(t, 2, 0);
        set_flag(t, 0x5a, 1, true);
        offset_behind_aggressor(t, a, true);
    }
    if (o == 0) { ai_hit_reaction(t, a, flag); return; }
    int32_t leader = players.i32(o, 0x37e);
    int32_t fl = side_flags(o);
    if ((fl & 1) == 0 && leader != 0 && entities.mode(leader) != 6 && entities.mode(leader) != 7 && entities.category(t) != 3) {
        ai_hit_reaction(t, a, flag);
    } else {
        group_alarm(t, a, flag != 0 ? 2 : 0);
    }
}

void MovementWorld::ai_hit_reaction(int32_t t, int32_t a, int32_t flag) {
    if (entities.mode(t) == 1 && entities.i32(t, 0xb6) != 0) return;
    if ((entities.i32(t, 0x14e) & 0x8000) != 0) return;
    int32_t c = entities.category(t);
    if (c != 1 && c != 2) return;
    int32_t mode2 = (flag != 0) ? 2 : 0;
    if (c == 1) {
        int32_t type = entities.type(t);
        if (entities.i32(t, 0xe6) > 0 && entities.i32(t, 0x4a) != 0 && spell_reaction(t, a)) return;
        bool is_leader_type = (type == 0x0c || type == 0x0d || type == 0x1f || type == 0x20
            || (type >= 0x31 && type <= 0x33) || (type >= 0x42 && type <= 0x45));
        if (is_leader_type) {
            auto p = flee_cell(t, Cell(entities.x(a), entities.y(a)));
            if (p && entities.i32(t, 0xca) < tables.exe->i32(0x4bc4d4u + 184u * static_cast<uint32_t>(type)) / 2) {
                entities.set_i32(t, 0x17e, 0x10);
                entities.set_i32(t, 0x182, p->y * 128 + p->x);
                if (flag == 0) group_alarm(t, a, 1);
                return;
            }
            if (flag != 0) return;
            group_alarm(t, a, 0);
            int32_t o = entities.i32(t, 0x4a);
            if (o != 0 && (side_flags(o) & 0x20000000) == 0) activate_leader_ability(t, 0x6b);
            return;
        }
        group_alarm(t, a, mode2);
        return;
    }
    for (int32_t slot = 0; slot < 4; ++slot) {
        int32_t p = entities.i32(t, 0xba + 4 * size_t(slot));
        if (p == 0 || entities.i32(p, 0x17e) == 0x16) continue;
        if (other_slot_occupied(t, slot)) {
            (void)unload_passengers(t, slot, entities.x(t), entities.y(t));
            group_alarm(p, a, mode2);
        } else {
            entities.set_i32(p, 0x17e, 0x16);
        }
    }
    group_alarm(t, a, mode2);
}

bool MovementWorld::can_buff(int32_t e) const {
    return std::popcount(entities.u16(e, 0x48)) < 2;
}

int32_t MovementWorld::spell_school(int32_t e) const {
    int32_t type = entities.type(e);
    switch (caster_level(e)) {
        case 1: return (type == 0x0c || type == 0x10 || type == 0x11 || type == 0x16 || type == 0x17) ? 0 : 1;
        case 2: return (type == 0x23 || type == 0x24 || type == 0x27 || type == 0x28) ? 3 : 2;
        case 3: case 4: return 4;
        default: return 5;
    }
}

int32_t MovementWorld::wounded_ally(int32_t e, int32_t flag) const {
    int32_t r = (flag == 0x200) ? 3 : 0;
    int32_t ex = entities.x(e), ey = entities.y(e);
    int32_t x0 = std::clamp(ex - r, 0, 127), x1 = std::clamp(ex + r, 0, 127);
    int32_t y0 = std::clamp(ey - r, 0, 127), y1 = std::clamp(ey + r, 0, 127);
    int32_t owner = entities.i32(e, 0x4a);
    int32_t best = 0, best_deficit = 0;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            int32_t u = occupant(1, x, y);
            if (u == 0 || owner == 0) continue;
            int32_t uo = entities.i32(u, 0x4a);
            if (uo != owner) {
                int32_t mask = players.i32(owner, 0x2a6);
                if ((mask & (1 << ((uo - 1) & 31))) == 0) continue;
            }
            int32_t max_hp = entity_value(u), hp = entities.i32(u, 0xca);
            if (hp >= max_hp) continue;
            if ((entities.u8(u, 0x48) & 0x20) != 0 || !can_buff(u)) continue;
            if (uo != 0 && players.i32(uo, 0x37e) == u) return u;
            int32_t def = max_hp - hp;
            if (def > best_deficit) { best_deficit = def; best = u; }
        }
    }
    return best;
}

bool MovementWorld::no_friendly_in_box(int32_t e, int32_t owner, int32_t packed_cell, int32_t r) const {
    int32_t cx = packed_cell % 128, cy = packed_cell / 128;
    int32_t x0 = std::max<int32_t>(0, cx - r), x1 = std::min<int32_t>(kWidth, cx + r);
    int32_t y0 = std::max<int32_t>(0, cy - r), y1 = std::min<int32_t>(kWidth, cy + r);
    for (int32_t x = x0; x <= x1; ++x) {
        for (int32_t y = y0; y <= y1; ++y) {
            int32_t u = occupant(11, x, y);
            if (u != 0 && entities.i32(u, 0x4a) == owner && u != e) return false;
        }
    }
    return true;
}

bool MovementWorld::spell_reaction(int32_t e, int32_t a) {
    int32_t school = spell_school(e);
    int32_t owner = entities.i32(e, 0x4a);
    if (owner == 0) return false;
    int32_t level = entities.i32(e, 0x11e);
    int32_t mana = entities.i32(e, 0xe6);
    const auto* img = tables.exe;
    int32_t a_cell = entities.y(a) * 128 + entities.x(a);
    uint8_t a_desc = img->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(a)));
    if (school == 1) {
        if (level < 1 || level > 6) return false;
        if (level >= 4 && mana >= img->i32(0x4c97a8)) {
            int32_t ally = wounded_ally(e, 0x200);
            if (ally != 0 && (a_desc & 4) == 0) {
                set_flag(e, 0x14e, 0x8000, true);
                post(e, 0x36, ally, entities.y(ally) * 128 + entities.x(ally), false);
                return true;
            }
        }
        if (level >= 2 && mana >= img->i32(0x4c9760) && (a_desc & 4) == 0 && can_buff(a)) {
            set_flag(e, 0x14e, 0x8000, true);
            post(e, 0x34, a, a_cell, false);
            return true;
        }
        if (mana >= img->i32(0x4c973c) && can_buff(e) && (entities.u8(e, 0x48) & 8) == 0
            && img->i32(0x4bc544u + 184u * static_cast<uint32_t>(entities.type(e))) <= 0 && (entities.i32(e, 0x14e) & 4) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            post(e, 0x33, e, entities.y(e) * 128 + entities.x(e), false);
            return true;
        }
        return false;
    }
    if (school == 2) {
        if (level < 3 || level > 6) return false;
        if (level >= 5 && mana >= img->i32(0x4c98a4) && entities.i32(a, 0x4a) == 0 && entities.type(a) >= 0 && entities.type(a) <= 0xb) {
            set_flag(e, 0x14e, 0x8000, true);
            post(e, 0x27, a, a_cell, false);
            return true;
        }
        if (level >= 4 && mana >= img->i32(0x4c9880) && no_friendly_in_box(e, owner, a_cell, 4)) {
            set_flag(e, 0x14e, 0x8000, true);
            post(e, 0x26, a, a_cell, false);
            return true;
        }
        if (mana >= img->i32(0x4c985c) && (a_desc & 0x20) == 0) {
            set_flag(e, 0x14e, 0x8000, true);
            post(e, 0x25, a, a_cell, false);
            return true;
        }
        return false;
    }
    return false;
}

bool MovementWorld::other_slot_occupied(int32_t v, int32_t s) const {
    for (int32_t i = 0; i < 4; ++i) {
        if (i != s && entities.i32(v, 0xba + 4 * size_t(i)) != 0) return true;
    }
    return false;
}

std::optional<Cell> MovementWorld::flee_cell(int32_t e, Cell a) const {
    int32_t d = Direction::choose(a, Cell(entities.x(e), entities.y(e)));
    auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(d & 7)];
    Cell p(entities.x(e) + dx, entities.y(e) + dy);
    for (int32_t n = 6; n != 0; --n) {
        if (!p.in_bounds()) return std::nullopt;
        if (!step_passable_for_arrival(e, p) && n <= 1) {
            return ring_search(p, entities.i32(e, 0xea), e, entities.x(e), entities.y(e));
        }
        p = Cell(p.x + dx, p.y + dy);
    }
    return Cell(p.x - dx, p.y - dy);
}

int32_t MovementWorld::garrison_building(int32_t e) const {
    int32_t o = occupant(3, entities.x(e), entities.y(e));
    switch (entities.type(o)) {
        case 4: case 0xe: case 0x19: return o;
        case 0x23: return entities.i32(o, 0xca) > 0 ? o : 0;
        default: return 0;
    }
}

int32_t MovementWorld::range_result(int32_t e, int32_t t, Cell aim) const {
    uint32_t d0 = 0x4bc4d0u + 184u * static_cast<uint32_t>(entities.type(e));
    const auto* img = tables.exe;
    int32_t maxr = img->i32(d0 + 0x34);
    int32_t tower = 0, a = 0;
    int32_t w = img->i32(d0 + 0x78);
    if (garrison_building(e) != 0 && w != 3 && w != 8 && w != 0xb && w != 0xa && w != 6) tower = 4;
    if ((entities.flags(e) & 0x4000) != 0) maxr = 1;
    int32_t facing = entities.i32(e, 0xea);
    if (facing >= 2 && facing <= 4 && tables.unit_class(entities.type(t)) == 2) a = 1;
    int32_t dy = wrap_sub(aim.y, entities.y(e)), dx = wrap_sub(aim.x, entities.x(e));
    int32_t sq = wrap_add(wrap_mul(dy, dy), wrap_mul(dx, dx));
    double dist = std::abs(std::sqrt(static_cast<double>(sq)));
    int32_t d = static_cast<int32_t>(std::ceil(dist));
    if (dist >= 1.0 && dist < 2.0) {
        int32_t m = entities.mode(e);
        if (m == 2 || m == 4 || w == 3 || w == 9) return 1;
    }
    int32_t minr = img->i32(d0 + 0x38);
    if (a + minr > d) return (d == 1) ? 1 : (d - minr - tower);
    return (a + tower + maxr < d) ? 0 : d;
}

int32_t MovementWorld::tower_redirect(int32_t u, int32_t a) const {
    if (u == 0 || a == 0) return 0;
    int32_t b = occupant(3, entities.x(a), entities.y(a));
    if (b != 0 && entities.i32(b, 0xca) > 0 && tables.building_kind(entities.type(b)) == 0
        && occupant(3, entities.x(u), entities.y(u)) != b) {
        return b;
    }
    return a;
}

bool MovementWorld::flee_instead(int32_t u, Cell a) {
    if ((entities.i32(u, 0x14e) & 0x200) != 0 && entities.mode(u) != 0x64) {
        set_order_mode(u, 0x64);
        return false;
    }
    auto p = flee_cell(u, a);
    if (!p) return false;
    entities.set_i32(u, 0x17e, 0x10);
    entities.set_i32(u, 0x182, p->y * 128 + p->x);
    set_flag(u, 0x56, 0x4000, true);
    return true;
}

Cell MovementWorld::aim_cell(int32_t e, int32_t t) const {
    int32_t ex = entities.x(e), ey = entities.y(e), tx = entities.x(t), ty = entities.y(t);
    int32_t dx = ex - tx, dy = ey - ty;
    if (entities.i32(t, 0xca) <= 0) return Cell(tx, ty);
    int32_t c = entities.category(t);
    auto clamp = [&](int32_t w, int32_t h) {
        int32_t rx = (dx >= 0 && dx <= w) ? ex : (ex < tx ? tx : tx + w);
        int32_t ry = (dy >= 0 && dy <= h) ? ey : (ey < ty ? ty : ty + h);
        return Cell(rx, ry);
    };
    if (c == 3 && occupant(3, ex, ey) != t) {
        auto [w, h] = tables.building_size(entities.type(t));
        return clamp(w - 1, h - 1);
    }
    if (c == 1 || c == 2) {
        int32_t n = tables.unit_class(entities.type(t));
        if (n >= 2 && occupant(0xb, entities.i32(t, 0x146), entities.i32(t, 0x142)) != e) return clamp(n - 1, n - 1);
    }
    if (c == 4 || c == 5) return Cell(entities.i32(e, 0x146), entities.i32(e, 0x142));
    return Cell(tx, ty);
}

void MovementWorld::group_alarm(int32_t t, int32_t a, int32_t mode) {
    int32_t x = entities.x(t), y = entities.y(t);
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    switch (entities.category(t)) {
        case 1: {
            int32_t n = stat_f6(t);
            int32_t c = (n > 6) ? stat_f6(t) : 6;
            int32_t h = c / 2;
            x0 = x - h; y0 = y - h; x1 = x0 + c; y1 = y0 + c;
            break;
        }
        case 2:
            x0 = x - 2; x1 = x + 3; y0 = y - 2; y1 = y + 3;
            break;
        case 3: {
            int32_t type = entities.type(t);
            int32_t D = tables.exe->i32(0x4ca600u + 110u * static_cast<uint32_t>(type) - 4u * static_cast<uint32_t>(damage_stage(t) / 2));
            y0 = y - D; x0 = x - D;
            y1 = tables.exe->i32(0x4ca5d4u + 110u * static_cast<uint32_t>(type)) + 2 * D + y0;
            x1 = tables.exe->i32(0x4ca5d8u + 110u * static_cast<uint32_t>(type)) + 2 * D + x0;
            break;
        }
        case 7:
            return;
        default:
            diagnostics.emplace_back(0x450ed0, t);
            return;
    }
    if (y0 > y1 || x0 > x1) return;
    for (int32_t Y = y0; Y <= y1; ++Y) {
        if (Y < 0 || Y >= kHeight) continue;
        for (int32_t X = x0; X <= x1; ++X) {
            if (X < 0 || X >= kWidth) continue;
            int32_t u = occupant(0xb, X, Y);
            if (u == 0) continue;
            if (mode == 1 && u == t) continue;
            if (mode == 2 && u != t) continue;
            if (entities.i32(u, 0x4a) != entities.i32(t, 0x4a)) continue;
            int32_t m = entities.mode(u), tu = entities.i32(u, 0xb6), ty = entities.type(u), cu = entities.category(u);
            if (cu > 2) continue;
            if (entities.category(a) == 1 && (entities.type(a) == 0x1c || entities.type(a) == 0x1d)) continue;
            if (m == 6 || m == 7) continue;
            if ((entities.flags(u) & 0x20) != 0 && ty != 9 && cu == 1) continue;
            if (ty == 0x54 || ty == 0x1d) continue;
            if (entities.i32(u, 0x4a) == 0 && cu == 2) { cancel_target_order(u, 1); continue; }
            bool engage = false;
            if ((entities.i16(u, 0x48) & 0x14) != 0) {
                if (mode != 0) continue;
                entities.set_i16(t, 0x48, 0);
                engage = true;
            }
            if (!engage) {
                if (cu == 1 && entities.type(t) <= 0xb && entities.i32(tu, 0xb6) != u && entities.i32(a, 0x102) >= 1) continue;
                if ((entities.flags(a) & 0x200000) != 0) {
                    if (tables.exe->i32(0x4bc548u + 184u * static_cast<uint32_t>(ty)) >= 8) continue;
                    if ((entities.flags(u) & 0x4000) != 0) continue;
                }
                int32_t s = entities.i32(u, 0x14e);
                if ((s & 0x200) != 0) { set_order_mode(u, 0x64); entities.set_i32(u, 0x1e4, 0); continue; }
                if ((entities.i16(t, 0x48) & 0x200) != 0 || (entities.i32(t, 0x14e) & 0x40000) != 0) {
                    if (tu == 0) { entities.set_i32(u, 0xb6, a); set_order_mode(u, 1); }
                    continue;
                }
                if ((s & 0x10) != 0 && mode > 0) continue;
                if (m == 8 || m == 6 || m == 7) continue;
                if ((m >= 0xb0 && m <= 0xd7) || (m >= 0x50 && m <= 0x62) || (m >= 0xe6 && m <= 0xef)) {
                    if (m >= 0xb0 && m <= 0xd7 && t == u) engage = true;
                    else continue;
                }
                if (!engage) {
                    if (m >= 0x23 && m < 0x4d) continue;
                    if (m >= 1 && m <= 5 && tu != 0 && entities.category(tu) < 3) continue;
                    if (m >= 0x11 && m <= 0x22) continue;
                    if (entities.i32(a, 0x4a) == entities.i32(t, 0x4a) && t != u) continue;
                    if (ty == 1) continue;
                    if (entities.i32(t, 0x4a) == 0) { if (entities.type(t) == ty) engage = true; else continue; }
                    if (!engage && m == 0x64) continue;
                }
            }
            if (ty == 8 || entities.i32(u, 0x17e) == 5) {
                entities.set_i32(u, 0x186, entities.i32(u, 0x17e));
                entities.set_i32(u, 0x18a, entities.i32(u, 0x182));
                entities.set_i32(u, 0x17e, 0);
            } else {
                if ((entities.flags(u) & 2) != 0 && (entities.flags(u) & 0x10000) == 0) continue;
                if ((entities.i32(u, 0x14e) & 0x2000) != 0) {
                    if ((entities.i32(u, 0x14e) & 0x10) == 0) pending_requests.remove_requests(u);
                    continue;
                }
            }
            if (t != u) {
                if (entities.category(a) <= 3) retaliate(u, a, 1);
                continue;
            }
            if ((entities.i32(u, 0x14e) & 0x20) != 0) {
                if (tower_redirect(u, a) == 0 && flee_instead(u, Cell(entities.x(a), entities.y(a)))) continue;
            }
            if ((entities.i32(u, 0x14e) & 0x10) != 0 && range_result(u, a, Cell(entities.x(a), entities.y(a))) < 1) continue;
            int32_t v = tower_redirect(u, a);
            if (v == 0) continue;
            int32_t target = a;
            if (entities.i32(v, 0x4a) != entities.i32(u, 0x4a)) {
                Cell r = aim_cell(u, v);
                entities.set_i32(t, 0x142, r.y);
                entities.set_i32(t, 0x146, r.x);
                target = v;
            } else {
                set_order_mode(u, 2);
            }
            entities.set_i32(u, 0xb6, target);
            set_order_mode(u, 1);
            set_flag(u, 0x56, 0x10, false);
            set_flag(u, 0x14e, static_cast<int32_t>(0x80000000u), true);
            remove_status(u, 0);
            add_status(u, 2, 0);
            set_flag(u, 0x5a, 1, true);
            offset_behind_aggressor(t, a, false);
        }
    }
}

} // namespace ww2
