#include "core/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace ww2 {

// --- Spells ---
bool MovementWorld::pay(int32_t side, int32_t a, int32_t b, int32_t c, int32_t d) {
    if (side == 0) return true;
    auto bal = [&](size_t off) { return players.i32(side, off); };
    auto refuse = [&](uint32_t msg) {
        if (side == local_player && on_movement_notice) on_movement_notice(msg, 160);
        return false;
    };
    if (a > bal(0x2f2)) return refuse(0x800003e8u);
    bool excess = (side_flags(side) & 2) != 0;
    int32_t b2 = excess ? std::min(bal(0x326), b) : b;
    int32_t d2 = excess ? std::min(bal(0x31e), d) : d;
    if (bal(0x326) < b2) return refuse(0x800003e9u);
    if (c != 0 && alternate_resource_rules && bal(0x30a) < c) return refuse(0x800003bcu);
    if (bal(0x31e) < d2) return refuse(0x800003bdu);
    players.add_i32(side, 0x2f2, -a);
    players.add_i32(side, 0x326, -b2);
    players.add_i32(side, 0x31e, -d2);
    if (alternate_resource_rules) players.add_i32(side, 0x30a, -c);
    selection.refresh_flags |= 5;
    return true;
}

void MovementWorld::cast_arrival(int32_t e) {
    int32_t mode = entities.mode(e);
    struct Entry { int32_t mode, kind, sub; uint32_t table; };
    static constexpr std::array<Entry, 9> kArr = {{
        {0x50, 4, 0, 0x4c43d0u}, {0x51, 5, 0, 0x4c43e8u}, {0x52, 7, 4, 0x4c4400u},
        {0x53, 6, 0x10, 0x4c4400u}, {0x54, 6, 0x11, 0x4c4430u}, {0x55, 6, 0x12, 0x4c4448u},
        {0x56, 6, 0x1d, 0x4c4460u}, {0x57, 6, 0x1e, 0x4c4478u}, {0x58, 6, 0x1f, 0x4c4490u},
    }};
    for (const auto& a : kArr) {
        if (a.mode == mode) {
            if (mode >= 0x56 && entities.i32(e, 0x62) == -1) { set_order_mode(e, 0); return; }
            start_cast(e, a.kind, a.sub, a.table);
            return;
        }
    }
}

std::optional<bool> MovementWorld::cast_block_clear(int32_t x, int32_t y) const {
    for (int32_t cx = x; cx < x + 2; ++cx) {
        for (int32_t cy = y; cy < y + 2; ++cy) {
            if (cx >= 0x80 || cy >= 0x80) return false;
        }
    }
    if (x < 0 || y < 0) return std::nullopt;
    for (int32_t cx = x; cx < x + 2; ++cx) {
        for (int32_t cy = y; cy < y + 2; ++cy) {
            int32_t cell = cy * 128 + cx;
            if (map.tile((cy / 4) * 32 + (cx / 4)).second != 0 || occupants[static_cast<size_t>(cell)] != 0) return false;
            int32_t s = scenery(cell);
            if (s < 0x1b || !tables.scenery_allows_movement(s)) return false;
        }
    }
    return true;
}

void MovementWorld::start_cast(int32_t e, int32_t kind, int32_t sub, uint32_t table) {
    int32_t target = entities.i32(e, 0x62);
    int32_t x = static_cast<int16_t>(target % 128), y = static_cast<int16_t>(target / 128);
    int32_t ex = entities.x(e), ey = entities.y(e);
    bool ok = true;
    switch (kind) {
        case 4: case 5: {
            auto clr = cast_block_clear(x, y);
            if (!clr) { diagnostics.emplace_back(0x4122a0, e); return; }
            if (!*clr) ok = false;
            break;
        }
        case 6:
            if (ey != y && ex != x && !passable(-4, x, y, true)) ok = false;
            if (sub == 0x1f || sub == 0x20) {
                static constexpr std::array<std::pair<int32_t, int32_t>, 8> kN = {{
                    {-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}
                }};
                for (auto [dx, dy] : kN) {
                    int32_t cx = std::clamp(x + dx, 0, 0x7f), cy = std::clamp(y + dy, 0, 0x7f);
                    if (cx - x == dx && cy - y == dy && terrain_class(x + dx, y + dy) == 2) { ok = false; break; }
                }
            }
            break;
        case 7:
            if (!passable(-4, x, y, true)) ok = false;
            break;
        default: break;
    }
    if (kind >= 4 && kind <= 7 && (std::abs(ey - y) > 2 || std::abs(ex - x) > 2)) ok = false;
    const auto* img = tables.exe;
    int32_t owner = entities.i32(e, 0x4a);
    if (!ok || !pay(owner, img->i32(table), 0, img->i32(table + 4), img->i32(table + 8))) {
        cancel_target_order(e, 2);
        return;
    }
    remove_status(e, 0xc);
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x1000);
    int32_t time = scaled_timer(img->i32(table + 0x10));
    if (fast_repair) add_status(e, 1, 0xc);
    else if (owner != 0 && (side_flags(owner) & 0x40000000) != 0) add_status(e, time / 2, 0xc);
    else add_status(e, time, 0xc);
}

std::optional<int32_t> MovementWorld::spawn_entity(int32_t type, int32_t category, int32_t quantity) {
    auto id_opt = entities.allocate_slot(category);
    if (!id_opt) return std::nullopt;
    int32_t id = *id_opt;
    paths.erase(id);
    entities.set_i32(id, 0x96, live_entity_head);
    entities.set_i32(live_entity_head, 0x92, id);
    live_entity_head = id;
    entities.set_i32(id, 0, type);
    entities.set_i32(id, 0x62, quantity);
    entities.set_i32(id, 0xca, quantity);
    return id;
}

int32_t MovementWorld::caster_level(int32_t e) const {
    int32_t type = entities.type(e);
    if (entities.category(e) == 3) {
        if (type >= 0x28) return 0;
        if (type >= 0x1f) return 4;
        if (type >= 0x15) return 3;
        return type >= 0xa ? 2 : 1;
    }
    if (type <= 0xb) return 0;
    if (type <= 0x1e) return 1;
    if (type <= 0x30) return 2;
    if (type <= 0x41) return 3;
    if (type <= 0x55) return 4;
    if (type == 0x57 || type == 0x58 || type == 0x5c || type == 0x5d) return 1;
    if (type == 0x59 || type == 0x5a || type == 0x5e || type == 0x5f) return 2;
    if (type == 0x56 || type == 0x5b) return 3;
    return 0;
}

void MovementWorld::cast_idle(int32_t e) {
    animate(e);
    animated_this_frame = true;
    if (entities.mode(e) >= 0x52 && entities.i32(e, 8) == 3) emit_action_sound(e);
    cast_effect(e);
}

void MovementWorld::cast_effect(int32_t e) {
    if ((entities.i32(e, 0x5a) & 0x1000) == 0) return;
    entities.set_i32(e, 0x5a, entities.i32(e, 0x5a) & ~0x1000);
    int32_t mode = entities.mode(e), owner = entities.i32(e, 0x4a);
    int32_t target = entities.i32(e, 0x62);
    int32_t x = static_cast<int16_t>(target % 128), y = static_cast<int16_t>(target / 128);
    bool failed = false;
    if (mode == 0x50 || mode == 0x51) {
        auto clr = cast_block_clear(x, y);
        if (!clr) { diagnostics.emplace_back(0x4122a0, e); return; }
        if (!*clr || std::abs(entities.y(e) - y) > 2 || std::abs(entities.x(e) - x) > 2) failed = true;
    } else if (mode >= 0x52 && mode <= 0x55) {
        int32_t f = entities.i32(e, 0xea);
        if (f < 0 || f > 7) { diagnostics.emplace_back(0x42c81d, e); return; }
        x = static_cast<int16_t>(entities.x(e) + tables.exe->i16(0x4b7d70u + 4u * static_cast<uint32_t>(f)));
        y = static_cast<int16_t>(entities.y(e) + tables.exe->i16(0x4b7d72u + 4u * static_cast<uint32_t>(f)));
    } else if (mode == 0x56 || mode == 0x57) {
        if (!passable(-4, x, y, false) && occupant(1, x, y) != e) failed = true;
    }
    if (failed) {
        set_order_mode(e, 0);
        entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
        return;
    }
    if (x < 0 || x >= 128 || y < 0 || y >= 128 || ((mode == 0x50 || mode == 0x51) && (x >= 127 || y >= 127))) {
        diagnostics.emplace_back(0x42c740, e);
        return;
    }
    if (mode != 0x53) mark_fighting(e);
    int32_t found = occupant(6, x, y);
    auto table_full = [&]() { if (owner == local_player && on_movement_notice) on_movement_notice(0x80000431u, 160); };
    switch (mode) {
        case 0x50: case 0x51: {
            auto o = spawn_entity(0, mode == 0x50 ? 4 : 5, 0x32);
            if (!o) { table_full(); break; }
            entities.set_i16(*o, 0x50, static_cast<int16_t>(y));
            entities.set_i16(*o, 0x4e, static_cast<int16_t>(x));
            entities.set_i32(*o, 0x52, static_cast<int32_t>(mode == 0x50 ? 0x80010375u : 0x80010374u));
            entities.set_i32(*o, 0x4a, owner);
            entities.set_i32(*o, 8, mode == 0x50 ? 0 : 1);
            entities.set_i32(*o, 0xca, mode == 0x50 ? 100 : 200);
            insert_occupant(*o, x, y); insert_occupant(*o, x, y + 1);
            insert_occupant(*o, x + 1, y); insert_occupant(*o, x + 1, y + 1);
            register_bridge(*o, true);
            if (found == 0) found = occupant(6, x, y + 1);
            if (found == 0) found = occupant(6, x + 1, y);
            if (found == 0) found = occupant(6, x + 1, y + 1);
            break;
        }
        case 0x52:
            if (auto o = spawn_entity(4, 7, 0)) {
                entities.set_i16(*o, 0x50, static_cast<int16_t>(y));
                entities.set_i16(*o, 0x4e, static_cast<int16_t>(x));
                entities.set_i32(*o, 0x52, static_cast<int32_t>(0x8001034eu));
                entities.set_i32(*o, 8, entities.type(*o));
                entities.set_i32(*o, 0x56, entities.flags(*o) & ~0x20);
                insert_occupant(*o, x, y);
            } else { table_full(); }
            entities.set_i32(e, 0x17e, 0);
            break;
        case 0x53: case 0x54: case 0x55:
            if (auto o = spawn_entity(mode - 0x53 + 0x10, 6, e)) {
                entities.set_i16(*o, 0x50, static_cast<int16_t>(y));
                entities.set_i16(*o, 0x4e, static_cast<int16_t>(x));
                entities.set_i32(*o, 0x52, static_cast<int32_t>(0x8001034eu));
                entities.set_i32(*o, 0x4a, owner);
                entities.set_i32(*o, 8, mode - 0x53 + 0x10);
                insert_occupant(*o, x, y);
            } else { table_full(); }
            entities.set_i32(e, 0x17e, 0);
            break;
        case 0x56: case 0x57:
            build_wall(x, y, mode == 0x56 ? 0x1d : 0x1e, owner);
            break;
        case 0x58: {
            int32_t cl = caster_level(e);
            if (cl == 1 || cl == 2) build_barrier(x, y, 0x20, owner);
            else if (cl == 3 || cl == 4) build_barrier(x, y, 0x1f, owner);
            break;
        }
        default: break;
    }
    if (found != 0 && entities.type(found) == 0x10 && entities.i32(found, 0x4a) != owner && entities.i32(found, 8) == 0) {
        barrel_explosion(found);
        if (entities.mode(e) == 6 || entities.mode(e) == 7) return;
    }
    set_order_mode(e, 0);
    if (mode >= 0x56 && mode <= 0x58 && owner != 0 && (side_flags(owner) & 2) == 0) {
        int32_t origin = entities.i32(e, 0x182);
        if (origin % 128 == x || origin / 128 == y) continue_line(e, mode, x, y);
    }
    entities.set_i32(e, 0x14e, entities.i32(e, 0x14e) & ~0x80);
}

void MovementWorld::continue_line(int32_t e, int32_t msg, int32_t x, int32_t y) {
    int32_t origin = entities.i32(e, 0x182);
    int32_t ox = origin % 128, oy = origin / 128;
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> kSteps = {{{1, 0}, {0, -1}, {-1, 0}, {0, 1}}};
    size_t i = (ox == x) ? (oy > y ? 3 : 1) : (oy == y ? (ox > x ? 0 : 2) : 1);
    int32_t nx = static_cast<int16_t>(x + kSteps[i].first);
    int32_t ny = static_cast<int16_t>(y + kSteps[i].second);
    int32_t cx = x, cy = y;
    bool ok = passable(-4, nx, ny, true) || occupant(1, nx, ny) == e;
    if (ok && (occupant(4, nx, ny) != 0 || occupant(5, nx, ny) != 0)) ok = false;
    if (ok) {
        if (ox == x) {
            if (oy > y) ++cy; else if (oy == y) ok = false; else --cy;
        } else if (oy == y) {
            if (ox > x) ++cx; else if (ox == x) ok = false; else --cx;
        }
    }
    if (!ok) entities.set_i32(e, 0x62, -1);
    if (entities.i32(e, 0x62) == -1) return;
    post(e, msg, 0, static_cast<int16_t>(cy) * 128 + static_cast<int16_t>(cx), false);
}

void MovementWorld::detector_frame(int32_t o) {
    int32_t frame = 0x12;
    int32_t ox = entities.x(o), oy = entities.y(o), owner = entities.i32(o, 0x4a);
    bool done = false;
    for (int32_t x = ox - 8; x <= ox + 8 && !done; ++x) {
        for (int32_t y = oy - 8; y <= oy + 8 && !done; ++y) {
            int32_t veh = occupant(2, x, y), unit = occupant(1, x, y);
            int32_t vo = entities.i32(veh, 0x4a), uo = entities.i32(unit, 0x4a);
            bool vhit = veh != 0 && vo != 0 && vo != owner && entities.i32(veh, 0xca) > 0;
            bool uhit = unit != 0 && uo <= 4 && uo != owner && entities.mode(unit) != 6 && entities.mode(unit) != 7;
            if (!vhit && !uhit) continue;
            if (unit != 0 && (entities.flags(unit) & 0x800) == 0) mark_fighting(unit);
            if (veh != 0 && (entities.flags(veh) & 0x800) == 0) mark_fighting(veh);
            if (entities.i32(o, 8) == 0x12) frame = 0x1d;
            done = true;
        }
    }
    entities.set_i32(o, 8, frame);
}

// --- SpecialAttacks ---
int32_t MovementWorld::can_cast_special(int32_t idx, int32_t e) const {
    int32_t cur = e;
    while (entities.mode(cur) == 6 || entities.mode(cur) == 7) {
        int32_t next = entities.i32(cur, 0x219);
        if (next == 0) break;
        cur = next;
    }
    while (entities.mode(cur) == 6 || entities.mode(cur) == 7) {
        int32_t prev = entities.i32(cur, 0x215);
        if (prev == 0) break;
        cur = prev;
    }
    if (entities.mode(cur) == 6 || entities.mode(cur) == 7) return 0;
    int32_t head = cur;
    while (entities.i32(head, 0x215) != 0) head = entities.i32(head, 0x215);
    int32_t total_mana = 0;
    for (int32_t p = head; p != 0; p = entities.i32(p, 0x219)) {
        total_mana = wrap_add(total_mana, entities.i32(p, 0xe6));
    }
    const auto* img = tables.exe;
    int32_t cost = 0;
    if (idx == 0x15) {
        int32_t count = 0;
        for (int32_t q = head; q != 0; q = entities.i32(q, 0x219)) {
            int32_t last = cargo_slot_count(q);
            for (int32_t s = 0; s <= last; ++s) {
                if (entities.i32(q, 0xba + 4 * size_t(s)) != 0) ++count;
            }
            cost = wrap_mul(img->i32(0x4c9664u + 36u * static_cast<uint32_t>(idx)), count);
        }
    } else {
        cost = img->i32(0x4c9664u + 36u * static_cast<uint32_t>(idx));
    }
    int32_t owner = entities.i32(cur, 0x4a);
    if (owner != 0 && (side_flags(owner) & static_cast<int32_t>(0x80000000u)) != 0) cost /= 2;
    return total_mana >= cost ? cur : 0;
}

int32_t MovementWorld::spell_range(int32_t e, Cell target, int32_t range) const {
    int32_t f = entities.i32(e, 0xea);
    int32_t bonus = (!(f >= 2 && f <= 4) && tables.unit_class(entities.type(e)) == 2) ? 1 : 0;
    int32_t dx = target.x - entities.x(e), dy = target.y - entities.y(e);
    int32_t d = static_cast<int32_t>(std::trunc(std::sqrt(static_cast<double>(dx * dx + dy * dy))));
    return d <= range + bonus ? d : 0;
}

void MovementWorld::spend_spell_mana(int32_t e, int32_t raw_cost) {
    const auto* img = tables.exe;
    int32_t cost = raw_cost;
    int32_t owner = entities.i32(e, 0x4a);
    if (owner != 0 && (side_flags(owner) & static_cast<int32_t>(0x80000000u)) != 0) cost /= 2;
    int32_t count = 0;
    for (int32_t p = e; p != 0; p = entities.i32(p, 0x219)) {
        if (img->i32(0x4bc518u + 184u * static_cast<uint32_t>(entities.type(p))) > 0) ++count;
    }
    int32_t head = e;
    for (int32_t prev = entities.i32(e, 0x215); prev != 0; prev = entities.i32(prev, 0x215)) {
        head = prev;
        if (img->i32(0x4bc518u + 184u * static_cast<uint32_t>(entities.type(prev))) > 0) ++count;
    }
    if (count <= 0) return;
    int32_t share = cost / count, rem = cost % count;
    for (int32_t q = head; q != 0; ) {
        int32_t next = entities.i32(q, 0x219);
        if (img->i32(0x4bc518u + 184u * static_cast<uint32_t>(entities.type(q))) > 0) {
            int32_t cur = entities.i32(q, 0xe6);
            if (cur - share < 0) { rem = wrap_add(wrap_sub(rem, cur), share); entities.set_i32(q, 0xe6, 0); }
            else { entities.set_i32(q, 0xe6, cur - share); }
            int32_t after = entities.i32(q, 0xe6);
            if (after - rem < 0) { rem = wrap_sub(rem, after); entities.set_i32(q, 0xe6, 0); }
            else { entities.set_i32(q, 0xe6, after - rem); rem = 0; }
        }
        entities.set_i32(q, 0x219, 0);
        entities.set_i32(q, 0x215, 0);
        q = next;
    }
    if ((entities.flags(e) & 1) != 0) selection.refresh_flags |= 4;
}

void MovementWorld::special_attack(int32_t e, int32_t mode, int32_t x, int32_t y, int32_t check_target) {
    int32_t owner = entities.i32(e, 0x4a);
    if (owner != 0) {
        int32_t pf = side_flags(owner);
        if ((pf & 0x30000000) != 0) return;
        if ((pf & 0x80) != 0 && cargo_resource_value(e) > 0) return;
    }
    const auto* img = tables.exe;
    int32_t idx = 0;
    while (idx < 0x1f && img->i32(0x4c9658u + 36u * static_cast<uint32_t>(idx)) != mode) ++idx;
    if ((entities.flags(e) & 0x10000000) == 0) { cancel_target_order(e, 1); return; }
    if (can_cast_special(idx, e) == 0) return;
    mark_fighting(e);
    uint32_t entry = 0x4c9658u + 36u * static_cast<uint32_t>(idx);
    if (img->i32(entry + 8) != 0) {
        if (run_spell_handler(idx, e, x, y) == 1) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7) {
                if (m != 0x64) set_order_mode(e, 0);
                set_flag(e, 0x14e, 0x80, false);
                set_flag(e, 0x14e, 0x1000, false);
                entities.set_i32(e, 0xb6, 0);
                set_flag(e, 0x56, 4, false);
                if (owner == local_player) selection.refresh_flags |= 0xff;
            }
        }
        return;
    }
    if (check_target == 1) {
        entities.set_i32(e, 0xb6, 0);
        set_flag(e, 0x14e, 0x1000, false);
    }
    int32_t rng = img->i32(entry + 0x10);
    int32_t d = spell_range(e, Cell(x, y), rng);
    bool in_range = (d != 0 && entities.i32(e, 0xf6) >= d) || (entities.x(e) == x && entities.y(e) == y);
    if (!in_range) {
        if (entities.i16(e, 0xe2) != x || entities.i16(e, 0xe4) != y || entities.mode(e) != mode) {
            entities.set_i16(e, 0xe2, static_cast<int16_t>(x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(y));
            entities.set_i32(e, 0x146, x);
            entities.set_i32(e, 0x142, y);
            route_and_set(e, Cell(entities.x(e), entities.y(e)), Cell(x, y));
            set_order_mode(e, mode);
        }
        recalculate_carrier_stats(e);
        return;
    }
    stop_unit(e);
    deliver(e, std::nullopt, PathHandler::Replace);
    pending_requests.remove_requests(e);
    entities.set_i32(e, 0x146, x);
    entities.set_i32(e, 0x142, y);
    int32_t r = run_spell_handler(idx, e, x, y);
    int32_t m = entities.mode(e);
    if (r == 0) {
        if (m != 6 && m != 7) {
            set_order_mode(e, 0);
            set_flag(e, 0x14e, 0x80, false);
            set_flag(e, 0x14e, 0x1000, false);
            entities.set_i32(e, 0xb6, 0);
            set_flag(e, 0x56, 4, false);
            if (owner == local_player) selection.refresh_flags |= 0xff;
        }
    } else if (m != 0x43) {
        entities.set_i32(e, 0xb6, 0);
        set_order_mode(e, 0);
        set_flag(e, 0x14e, 0x80, false);
        set_flag(e, 0x14e, 0x1000, false);
        entities.set_i32(e, 0xb6, 0);
    }
    recalculate_carrier_stats(e);
}

int32_t MovementWorld::run_spell_handler(int32_t idx, int32_t e, int32_t x, int32_t y) {
    const auto* img = tables.exe;
    uint32_t entry = 0x4c9658u + 36u * static_cast<uint32_t>(idx);
    int32_t mana = img->i32(entry + 0xc);
    int32_t dur = img->i32(entry + 0x14);
    int32_t tx = x & 0xffff, ty = y & 0xffff;
    switch (idx) {
        case 0: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || !can_buff(t)) return 0;
            entities.set_i32(t, 0x10, 5);
            entities.set_u8(t, 0x48, entities.u8(t, 0x48) | 1);
            remove_status(t, 7);
            set_flag(t, 0x5a, 0x80, true);
            add_status(t, dur << 4, 7);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 1:
            if (!can_buff(e)) return 0;
            entities.set_i32(e, 0x10, 5);
            entities.set_u8(e, 0x48, entities.u8(e, 0x48) | 2);
            remove_status(e, 0x12);
            set_flag(e, 0x5a, 0x40000, true);
            add_status(e, dur << 4, 0x12);
            spend_spell_mana(e, mana);
            return 1;
        case 2: {
            int32_t owner = entities.i32(e, 0x4a);
            if (owner == local_player && owner > 0 && owner < 13) {
                players.set_i32(owner, 0x32e, players.i32(owner, 0x32e) | 0x4000000);
                remove_status(e, 0x1a);
                set_flag(e, 0x5a, 0x4000000, true);
                add_status(e, dur << 4, 0x1a);
            }
            entities.set_i32(e, 0x10, 5);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 3:
            spend_spell_mana(e, mana);
            entities.set_i32(e, 0x10, 5);
            entities.set_u8(e, 0x48, entities.u8(e, 0x48) | 4);
            remove_status(e, 0x13);
            set_flag(e, 0x5a, 0x80000, true);
            add_status(e, dur << 4, 0x13);
            set_order_mode(e, 0x64);
            if (entities.i32(e, 0x4a) == local_player) selection.refresh_flags |= 0xff;
            return 1;
        case 4: {
            int32_t t = (ty >= 0 && ty < 128 && tx >= 0 && tx < 128) ? occupants[static_cast<size_t>(ty * 128 + tx)] : 0;
            while (t != 0 && entities.category(t) == 7) t = entities.next_occupant(t, tx, ty);
            if (t == 0) regrow_scenery(tx, ty);
            if (t != 0) {
                int32_t tm = entities.mode(t);
                if (tm == 6 || tm == 7) return 0;
                int32_t tc = entities.category(t);
                if (tc == 1 || tc == 2) entities.set_i32(t, 0xca, entity_value(t));
                else if (tc == 3) entities.set_i32(t, 0xca, img->i32(0x4ca5ccu + 110u * static_cast<uint32_t>(entities.type(t))));
            }
            spend_spell_mana(e, mana);
            return 1;
        }
        case 5: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || entities.mode(t) != 6 || entities.category(t) != 1) return 0;
            entities.set_i32(t, 0x10, 5);
            int32_t ut = entities.type(t), owner = entities.i32(e, 0x4a);
            remove_entity(t);
            spend_spell_mana(e, mana);
            auto sp = create_unit(ut, 1, 0, tx, ty, 4, owner);
            if (!sp) return 0;
            entities.set_i32(*sp, 0xca, entity_value(*sp));
            entities.set_i32(*sp, 0xe6, img->i32(0x4bc518u + 184u * static_cast<uint32_t>(entities.type(*sp))));
            return *sp;
        }
        case 6: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || img->i32(0x4bc544u + 184u * static_cast<uint32_t>(entities.type(t))) > 0
                || (entities.i32(t, 0x14e) & 4) != 0 || !can_buff(t)) return 0;
            entities.set_i32(t, 0x10, 5);
            entities.set_u8(t, 0x48, entities.u8(t, 0x48) | 8);
            set_flag(t, 0x5a, 0x100000, true);
            add_status(t, dur << 4, 0x14);
            int32_t mx = entity_value(t), hp = entities.i32(t, 0xca);
            entities.set_i32(t, 0xca, hp + 20 >= mx ? mx : hp + 20);
            entities.set_i32(t, 0x136, stat_speed(t));
            spend_spell_mana(e, mana);
            return 1;
        }
        case 7: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || !can_buff(t) || (img->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(t))) & 4) != 0) return 0;
            entities.set_i32(t, 0x10, 5);
            entities.set_u8(t, 0x48, entities.u8(t, 0x48) | 0x10);
            cancel_target_order(t, 2);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 8: {
            int32_t sc = scenery(ty * 128 + tx);
            if (sc >= 0xfc && sc < 0x100) {
                spend_spell_mana(e, mana);
                int32_t owner = entities.i32(e, 0x4a);
                if (owner > 0 && owner < 13) {
                    int32_t cur = players.i32(owner, 0x31e) + 5;
                    if (players.i32(owner, 0x31a) >= cur) {
                        players.set_i32(owner, 0x31e, cur);
                        players.add_i32(owner, 0x322, 5);
                    }
                }
                selection.refresh_flags = 0xff;
            }
            return 1;
        }
        case 9: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || (img->byte(0x4bc586u + 184u * static_cast<uint32_t>(entities.type(t))) & 4) != 0 || !can_buff(t)) return 0;
            entities.set_i32(t, 0x10, 5);
            entities.set_u8(t, 0x48, entities.u8(t, 0x48) | 0x20);
            remove_status(t, 0x17);
            set_flag(t, 0x5a, 0x800000, true);
            add_status(t, dur << 4, 0x15);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 10: {
            Cell dest(x, y);
            if (!search_passable(e, dest)) return 0;
            int32_t half = entities.i32(e, 0xca) / 2;
            entities.set_i32(e, 0xca, half > 0 ? half : 1);
            entities.set_i16(e, 0xe2, static_cast<int16_t>(dest.x));
            entities.set_i16(e, 0xe4, static_cast<int16_t>(dest.y));
            entities.set_i32(e, 0x10, 5);
            entities.set_i32(e, 8, 0x28);
            set_order_mode(e, 0x43);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 11: return random_summon(e, mana);
        case 12: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || !can_buff(t)) return 0;
            entities.set_i32(t, 0x10, 5);
            entities.set_u8(t, 0x48, entities.u8(t, 0x48) | 0x80);
            remove_status(t, 0x16);
            set_flag(t, 0x5a, 0x400000, true);
            add_status(t, dur << 4, 0x16);
            entities.set_i32(t, 0xf6, 1);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 13: {
            if (auto eff = spawn_entity(0xd, 8, e)) {
                entities.set_i16(*eff, 0x4e, static_cast<int16_t>(x));
                entities.set_i16(*eff, 0x50, static_cast<int16_t>(y));
                entities.set_i32(*eff, 0x62, 1);
            }
            auto found = area_search(static_cast<int16_t>(x), static_cast<int16_t>(y), 4, 0, 1, entities.i32(e, 0x4a), false);
            if (!found) return 0;
            for (int32_t u : *found) {
                clear_timed_effects(u, true);
                if (entities.type(u) < 0x31) entities.set_i32(u, 0xe6, 0);
            }
            spend_spell_mana(e, mana);
            return 1;
        }
        case 14: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || entities.i32(e, 0xca) <= 10) return 0;
            entities.set_i32(t, 0x10, 5);
            static constexpr std::array<std::pair<int32_t, int32_t>, 8> kOrigL = {{
                {12, 6}, {18, 6}, {18, 12}, {18, 18}, {12, 18}, {6, 18}, {6, 12}, {6, 6}
            }};
            emit_beam_lines(entities.x(e), entities.y(e), entities.x(t), entities.y(t), entities.i32(e, 0xea), kOrigL, 0x74, 0x77, true);
            if (damage(e, t, 20, false, false) && t != e) {
                set_order_mode(e, 0);
                set_flag(e, 0x14e, 0x80, false);
                entities.set_i32(e, 0xb6, 0);
            }
            spend_spell_mana(e, mana);
            return 1;
        }
        case 15: {
            auto found = area_search(static_cast<int16_t>(x), static_cast<int16_t>(y), 4, 0x20, 0xb, entities.i32(e, 0x4a), false);
            if (!found) return 0;
            for (int32_t u : *found) {
                if (u == e) continue;
                (void)damage(e, u, 5, false, false);
                entities.set_i32(u, 0x10, 5);
                entities.set_u8(u, 0x49, entities.u8(u, 0x49) | 2);
                remove_status(u, 0x18);
                set_flag(u, 0x5a, 0x1000000, true);
                add_status(u, dur << 4, 0x16);
                deselect(u);
            }
            spend_spell_mana(e, mana);
            return 1;
        }
        case 16: {
            int32_t t = occupant(1, tx, ty);
            if (t == 0 || entities.category(t) > 0xb || !can_buff(t)) return 0;
            int32_t tt = entities.type(t);
            if (tt >= 0xc && tt == 0x65) return 0;
            int32_t chance = entities.i32(e, 0xe6);
            if (chance < 0x14) return 0;
            if (chance >= 0x5a) chance = 0x5a;
            if (rand_next() % 100 <= chance) {
                entities.set_i32(t, 0x10, 5);
                entities.set_u8(t, 0x49, entities.u8(t, 0x49) | 1);
                remove_status(t, 0x19);
                set_flag(t, 0x5a, 0x2000000, true);
                add_status(t, dur, 0x19);
                set_order_mode(t, 0);
                set_flag(t, 0x14e, 0x80, false);
                entities.set_i32(t, 0xb6, 0);
                int32_t owner = entities.i32(e, 0x4a);
                if (owner == local_player || (owner != 0 && (side_flags(owner) & 2) != 0 && network_game_active) || session_mode == 0) {
                    set_flag(t, 0x56, static_cast<int32_t>(0x80000000u), true);
                }
                entities.set_i32(t, 0x10, 5);
                entities.set_i32(t, 0x4a, owner);
                entities.set_i32(t, 0x56, entities.flags(t) | 0x200);
                entities.set_i32(t, 0x5a, 0);
                if (owner > 0 && owner < 13) {
                    players.add_i32(owner, 0x106u + 4u * static_cast<size_t>(entities.type(e)), 1);
                    players.add_i32(owner, 0x36e, 1);
                    players.add_i32(owner, 0x36a, 1);
                }
                int32_t holder = entities.i32(t, 0x1fe);
                if (holder != 0) entities.set_i32(holder, 0x1fe, entities.i32(holder, 0x1fe) - 1);
            }
            spend_spell_mana(e, chance);
            return 1;
        }
        case 17: {
            int32_t owner = entities.i32(e, 0x4a);
            if (owner == local_player && owner > 0 && owner < 13) {
                players.set_i32(owner, 0x32e, players.i32(owner, 0x32e) | 0x8000000);
                remove_status(e, 0x1b);
                set_flag(e, 0x5a, 0x8000000, true);
                add_status(e, dur << 4, 0x1b);
            }
            entities.set_i32(e, 0x10, 5);
            spend_spell_mana(e, mana);
            return 1;
        }
        case 21: {
            int32_t count = 0;
            int32_t last = cargo_slot_count(e);
            for (int32_t s = 0; s <= last; ++s) {
                int32_t item = entities.i32(e, 0xba + 4 * size_t(s));
                if (item == 0) continue;
                if (entities.type(item) == 0xf) entities.set_i32(item, 0, 7);
                if (entities.type(item) == 0x9) entities.set_i32(item, 0, 0xa);
                if (entities.type(item) == 0xe) entities.set_i32(item, 0, 0xf);
                set_flag(item, 0x56, 0x2000000, true);
                ++count;
            }
            spend_spell_mana(e, wrap_mul(count, mana));
            return 1;
        }
        case 24: return 0;
        default: {
            int32_t item_type = -1;
            switch (idx) {
                case 18: item_type = 2; break; case 19: item_type = 3; break; case 20: item_type = 5; break;
                case 22: item_type = 0xa; break; case 23: item_type = 7; break; case 25: item_type = 6; break;
                case 26: item_type = 0xd; break; case 27: item_type = 4; break; case 28: item_type = 1; break;
                case 29: item_type = 8; break; case 30: item_type = 0xc; break;
                default: return 0;
            }
            int32_t last = cargo_slot_count(e), slot = -1;
            for (int32_t s = 0; s <= last; ++s) {
                if (entities.i32(e, 0xba + 4 * size_t(s)) == 0) { slot = s; break; }
            }
            if (slot < 0) return 0;
            if (auto item = spawn_entity(item_type, 7, 0)) {
                entities.set_i16(*item, 0x4e, 0);
                entities.set_i16(*item, 0x50, 0);
                entities.set_i32(*item, 0x52, static_cast<int32_t>(0x8001034eu));
                entities.set_i32(*item, 8, entities.type(*item));
                entities.set_i32(*item, 0x4a, entities.i32(e, 0x4a));
                set_flag(*item, 0x56, 0x20, true);
                entities.set_i32(e, 0xba + 4 * size_t(slot), *item);
                spend_spell_mana(e, mana);
            }
            return 1;
        }
    }
}

void MovementWorld::regrow_scenery(int32_t x, int32_t y) {
    const auto* img = tables.exe;
    int32_t budget = 10;
    auto rand_range = [&](int32_t lo, int32_t hi) { return lo + rand_next() % (hi - lo + 1); };
    auto ring = [&](uint32_t start, uint32_t end, int32_t empty_chance, int32_t t1, std::optional<int32_t> t2) {
        for (uint32_t a = start; a <= end; a += 4) {
            int32_t cx = x + img->i16(a), cy = y + img->i16(a + 2);
            int32_t cell = cy * 128 + cx;
            if (cell < 0 || cell >= 16384) continue;
            int32_t s = scenery(cell);
            if (s == 0x172 && occupants[static_cast<size_t>(cell)] == 0) {
                if (empty_chance == 10 || rand_next() % 10 < empty_chance) scenery_changes[cell] = rand_range(9, 0x10);
            } else if (s >= 0x19 && s <= 0x1b) {
                int32_t r = rand_next() % 100;
                if (budget > 0) {
                    --budget;
                    if (r < t1) scenery_changes[cell] = rand_range(0, 2);
                    else if (t2 && r < *t2) scenery_changes[cell] = rand_range(3, 5);
                    else if (t2) scenery_changes[cell] = rand_range(5, 8);
                    else scenery_changes[cell] = rand_range(3, 5);
                }
            }
        }
    };
    ring(0x4b72a0u, 0x4b73c0u, 10, 0x41, 0x55);
    ring(0x4b79d8u, 0x4b7a24u, 6, 0x4b, 0x5f);
    ring(0x4b7a28u, 0x4b7a6cu, 2, 0x55, std::nullopt);
}

int32_t MovementWorld::random_summon(int32_t e, int32_t mana) {
    const auto* img = tables.exe;
    int32_t u_type = rand_next() % 0x68;
    int32_t owner = entities.i32(e, 0x4a);
    int32_t cat = img->i32(0x4bc4d0u + 184u * static_cast<uint32_t>(u_type));
    auto sp_opt = create_unit(u_type, cat, 0, 0, 0, 0, owner);
    if (!sp_opt) return 0;
    int32_t spawned = *sp_opt;
    entities.set_i32(spawned, 0x10, 5);
    entities.set_i32(spawned, 0xca, img->i32(0x4bc4d4u + 184u * static_cast<uint32_t>(u_type)));
    bool placed = false;
    int32_t tries = 0, water_hits = 0, px = 0, py = 0;
    while (!placed) {
        if (tries >= 500) { remove_entity(spawned); return 0; }
        px = static_cast<int16_t>(camera_cell.x + rand_next() % 0x16);
        py = static_cast<int16_t>(camera_cell.y + rand_next() % 0x16);
        if (step_passable(spawned, Cell(px, py))) placed = true;
        ++tries;
        if (tries >= 20 && tables.unit_flags(entities.type(spawned)) == 8) {
            remove_entity(spawned);
            int32_t t2 = rand_next() % 0x800;
            auto s2 = create_unit(t2, img->i32(0x4bc4d0u + 184u * static_cast<uint32_t>(t2)), 0, px, py, 0, owner);
            if (!s2) return 0;
            spawned = *s2; placed = true; tries = 0x801;
        }
        if (terrain_class(px, py) == 2) ++water_hits;
        if (water_hits >= 4) {
            remove_entity(spawned);
            bool found = false;
            for (int32_t t3 = 0; t3 <= 0x800; ++t3) {
                int32_t tt = entities.type(t3);
                if (tables.unit_flags(tt) == 8) {
                    auto s3 = create_unit(tt, img->i32(0x4bc4d0u + 184u * static_cast<uint32_t>(tt)), 0, px, py, 0, owner);
                    if (!s3) return 0;
                    spawned = *s3; placed = true; found = true; break;
                }
            }
            if (!found) return 0;
        }
    }
    int32_t ox = entities.x(spawned), oy = entities.y(spawned);
    remove_occupant(spawned, ox, oy);
    if (tables.unit_class(entities.type(spawned)) == 2) {
        remove_occupant(spawned, ox + 1, oy);
        remove_occupant(spawned, ox, oy + 1);
        remove_occupant(spawned, ox + 1, oy + 1);
    }
    entities.set_i16(spawned, 0x4e, static_cast<int16_t>(px));
    entities.set_i16(spawned, 0x50, static_cast<int16_t>(py));
    insert_occupant(spawned, px, py);
    if (tables.unit_class(entities.type(spawned)) == 2) {
        insert_occupant(spawned, px + 1, py);
        insert_occupant(spawned, px, py + 1);
        insert_occupant(spawned, px + 1, py + 1);
    }
    spend_spell_mana(e, mana);
    return 1;
}

} // namespace ww2
