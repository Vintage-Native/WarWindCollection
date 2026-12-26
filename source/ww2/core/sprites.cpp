#include "world.hpp"

#include <algorithm>
#include <cstdlib>

namespace ww2 {

// ===== SpriteHitTable =====

void SpriteHitTable::begin_frame() {
    size_t start = static_cast<size_t>(read_bank) * 256u;
    for (size_t i = start; i < start + 256u; ++i) entries[i] = Entry{};
    read_bank ^= 1;
}

int32_t SpriteHitTable::bucket(int32_t x, int32_t y) {
    return (((x - 8) / 48 + 1) * ((y - 25) / 24 + 1)) % 256;
}

bool SpriteHitTable::submit(int32_t id, int32_t sprite_x, int32_t sprite_y,
                            const EntityTable& entities, const MovementTables& tables) {
    int32_t type = entities.type(id);
    int32_t w = 0, h = 0;
    switch (entities.category(id)) {
    case 1: case 2:
        w = 31 * tables.unit_class(type);
        h = w;
        break;
    case 3: {
        auto sz = tables.building_size(type);
        w = 24 * sz.width + 5;
        h = 24 * sz.height + 5;
        break;
    }
    default: return true;
    }
    int32_t margin = (entities.flags(id) & 2) == 0 ? 0 : 10;
    auto word = [](int32_t v) -> int32_t { return static_cast<int16_t>(v); };
    int32_t x = word(sprite_x + 147 - margin);
    int32_t y = word(sprite_y + 88 - margin);
    int32_t hash = bucket(x, y);
    int32_t slot = hash > 0 ? hash : 255;
    int32_t index = (read_bank ^ 1) * 256 + slot;
    for (int32_t attempt = 0; attempt < 512; ++attempt) {
        if (entries[static_cast<size_t>(index)].entity == 0) {
            entries[static_cast<size_t>(index)] = Entry{
                id, y - 10, x - 10,
                word(sprite_y + 88 + h + margin),
                word(sprite_x + 147 + w + margin)
            };
            return true;
        }
        if (slot == 0) {
            slot = 255;
            index = read_bank * 256 + slot;
        }
        slot -= 1;
        index -= 1;
    }
    return false;
}

std::optional<int32_t> SpriteHitTable::hit(int32_t x, int32_t y, Cell camera,
                                           const EntityTable& entities,
                                           const std::array<int32_t, 16384>& occupants) const {
    if (x < 8 || y < 25) return 0;
    int32_t cx = (x - 8) / 24 + camera.x;
    int32_t cy = (y - 25) / 24 + camera.y;
    int32_t hash = bucket(x, y);
    int32_t slot = hash > 0 ? hash : 256;
    int32_t stop = (slot + 236) % 256;
    int32_t candidate = 0;
    while (slot != stop) {
        int32_t index = read_bank * 256 + slot;
        if (index < 0 || index >= static_cast<int32_t>(entries.size())) {
            int32_t next = entities.next_occupant(candidate, cx, cy);
            if (entities.category(next) == 6 && entities.type(next) == 0x11) return std::nullopt;
            slot = (slot > 0 ? slot : 256) - 1;
            continue;
        }
        const auto& row = entries[static_cast<size_t>(index)];
        if (y >= row.top && y <= row.bottom && x >= row.left && x <= row.right) {
            int32_t next = entities.next_occupant(candidate, cx, cy);
            if (row.entity != 0) candidate = row.entity;
            if (entities.category(next) == 6 && entities.type(next) == 0x11) return next;
            int32_t category = entities.category(candidate), mode = entities.mode(candidate);
            if ((category == 1 || category == 2) && mode != 6 && mode != 7) return candidate;
        }
        slot = (slot > 0 ? slot : 256) - 1;
    }
    if (candidate != 0) return candidate;
    if (cx < 0 || cx >= 128 || cy < 0 || cy >= 128) return std::nullopt;
    return occupants[static_cast<size_t>(cy * 128 + cx)];
}

// ===== WorldSprites =====

bool MovementWorld::sight_hidden(int32_t x, int32_t y) const {
    int32_t index = wrap_add(wrap_mul(2, y), x / 32);
    if (index < 0 || index >= 128) return true;
    return (visibility.get(static_cast<size_t>(index)) & VisibilityMemory::bit(x)) != 0;
}

void MovementWorld::set_sight_grid(const std::unordered_set<int32_t>& visible) {
    for (int32_t row = 0; row < 64; ++row) {
        uint32_t words[2] = {0xffffffffu, 0xffffffffu};
        for (int32_t col = 0; col < 64; ++col) {
            if (visible.count(row * 64 + col)) words[col / 32] &= ~VisibilityMemory::bit(col);
        }
        visibility.set(static_cast<size_t>(2 * row), words[0]);
        visibility.set(static_cast<size_t>(2 * row + 1), words[1]);
    }
}

bool MovementWorld::unit_corners_hidden(int32_t id) const {
    int32_t x = entities.x(id), y = entities.y(id);
    int32_t a = static_cast<int16_t>(x / 2), b = static_cast<int16_t>(y / 2);
    int32_t c = static_cast<int16_t>(std::min((x + 1) / 2, 0x40));
    int32_t d = static_cast<int16_t>(std::min((y + 1) / 2, 0x40));
    return sight_hidden(a, b) && sight_hidden(a, d) && sight_hidden(c, b) && sight_hidden(c, d);
}

bool MovementWorld::building_footprint_hidden(int32_t x, int32_t y, int32_t type) const {
    if (type == 0x2b) return false;
    int32_t d = 0x4ca5c8 + 110 * type;
    int32_t x0 = static_cast<int16_t>(x / 2), y0 = static_cast<int16_t>(y / 2);
    int32_t x1 = static_cast<int16_t>(std::min((tables.executable.int32(d + 0x10) + x) / 2, 0x3f));
    if (x1 == x0) x1 = static_cast<int16_t>(x1 + 1);
    int32_t y1 = static_cast<int16_t>(std::min((tables.executable.int32(d + 0xc) + y) / 2, 0x3f));
    for (int32_t cy = y0; cy < y1; ++cy) {
        for (int32_t cx = x0; cx < x1; ++cx) {
            if (!sight_hidden(cx, cy)) return false;
        }
    }
    return true;
}

bool MovementWorld::is_leader_marker_type(int32_t type) {
    switch (type) {
    case 0xf: case 0x11: case 0x13: case 0x15: case 0x17:
    case 0x22: case 0x24: case 0x26: case 0x28: case 0x2a:
    case 0x35: case 0x37: case 0x39: case 0x47: case 0x49:
    case 0x4b: case 0x4d: return true;
    default: return false;
    }
}

int32_t MovementWorld::status_timer(int32_t id, int32_t kind) const {
    for (const auto& entry : status_entries) {
        if (entry.entity == id && entry.kind == kind) return entry.timer;
    }
    return static_cast<int32_t>(status_entries.size());
}

int32_t MovementWorld::visibility_mode(int32_t id) const {
    int32_t mode = 0;
    if ((entities.flags(id) & 0x800) == 0 && entities.category(id) == 1 && entities.int32(id, 0x4a) <= 8) {
        mode = unit_stealth_tier(id);
    }
    if (mode >= 5) mode = 1;
    int32_t cx = static_cast<int16_t>(entities.x(id) / 2);
    int32_t cy = static_cast<int16_t>(entities.y(id) / 2);
    if (visibility.detects(local_player - 1, mode, cx, cy)) mode = 0;
    if (mode == 4 && (entities.int8(id, 0x214) & 0xff) == 0) mode = 3;
    return mode;
}

int32_t MovementWorld::disguise_sprite(int32_t id) {
    int32_t word = tables.executable.int16(0x4bc586 + 184 * entities.type(id)) & 0xffff;
    int32_t cls = (word & 0x80) ? 0 : ((word & 0x100) ? 2 : ((word & 0x200) ? 3 : ((word & 0x40) ? 1 : 4)));
    static constexpr int32_t kBase[5] = {0x57, 0x58, 0x59, 0x5a, 0x56};
    int32_t table = (boarding_sprite(id, entities.int32(id, 0x4a)) != 0) ? 0x4c5f90 : 0x4c5f80;
    return wrap_add(tables.executable.int32(table + 4 * wall_sprite_option), kBase[cls]);
}

std::pair<int32_t, int32_t> MovementWorld::step_offset(int32_t id, int32_t facing, int32_t phase) const {
    const Executable& exe = tables.executable;
    int32_t s = entities.int8(id, 0x17c);
    int32_t p = phase;
    if (phase >= exe.int32(0x4b7ae0 + 4 * s)) p = phase - exe.int32(0x4b7b40 + 4 * s);
    int32_t step = exe.int16(0x4b7a80 + 4 * s);
    return {
        static_cast<int16_t>(wrap_mul(wrap_mul(exe.int16(0x4b7d70 + 4 * facing), step), p)),
        static_cast<int16_t>(wrap_mul(wrap_mul(exe.int16(0x4b7d72 + 4 * facing), step), p))
    };
}

std::pair<int32_t, int32_t> MovementWorld::hover_offset(int32_t id) {
    if ((entities.int32(id, 0x14e) & 0x40200) != 0) return {0, 0};
    int32_t mode = entities.mode(id);
    if (mode >= 1 && mode <= 5) return {0, 0};
    int32_t s = entities.int32(id, 0x21d);
    int32_t r9 = (s / 10000) % 9;
    int32_t s1 = wrap_sub(s, 10000 * r9);
    int32_t a = static_cast<int16_t>((s1 / 100) % 5 - 2);
    int32_t b = wrap_sub(s1, 100 * a) % 5 - 2;
    int32_t c = 0, v = 0;
    if (r9 >= 0 && r9 <= 8) { c = r9 / 3 - 1; v = r9 % 3 - 1; }
    else { c = a & 0xffff; v = a & 0xffff; }
    if ((entities.int8(id, 0x20e) & 0xff) == 0) {
        if ((entities.int8(id, 0x20f) & 0xff) == 0) c = (entities.int8(id, 0x210) & 0xff) - 1;
        else v = (entities.int8(id, 0x211) & 0xff) - 1;
    }
    if (std::abs(a) == 2) c = ((entities.int8(id, 0x212) & 0xff) == 0) ? -(a / 2) : 0;
    int32_t b16 = static_cast<int16_t>(b);
    if (std::abs(b16) == 2) v = ((entities.int8(id, 0x213) & 0xff) == 0) ? -(b16 / 2) : 0;
    int32_t new_b = static_cast<int16_t>(wrap_add(b, v));
    int32_t new_a = static_cast<int16_t>(wrap_add(a, c));
    entities.set_int32(id, 0x21d,
        wrap_add(wrap_add(wrap_add(wrap_mul(10000, wrap_add(wrap_mul(3, c), v)), wrap_mul(100, new_a)), new_b), 0x9d0a));
    return {new_a, new_b};
}

std::pair<int32_t, int32_t> MovementWorld::sprite_origin(int32_t id) {
    int32_t px = static_cast<int16_t>(wrap_add(wrap_mul(entities.x(id) - (camera_cell.x & 0xffff), 24), 8));
    int32_t py = static_cast<int16_t>(wrap_add(wrap_mul(entities.y(id) - (camera_cell.y & 0xffff), 24), 0x19));
    int32_t flags = entities.flags(id), phase = (entities.int8(id, 0xc) & 0xff);
    if ((flags & 2) != 0 && phase != 0) {
        auto [rx, ry] = step_offset(id, entities.int8(id, 0xea) & 0xff, phase);
        px = static_cast<int16_t>(px + rx);
        py = static_cast<int16_t>(py + ry);
    } else {
        int32_t mode = entities.mode(id);
        if (mode != 6 && mode != 7) {
            bool hover = ((flags & 0x200000) != 0 && mode == 0 && entities.int32(id, 0xd6) == 0) ||
                         ((tables.executable.int32(0x4bc4d8 + 184 * entities.type(id)) & 0x20) != 0 &&
                          entities.int32(id, 0x4a) != 0 && entities.int32(id, 0xd6) == 0) ||
                         entities.type(id) == 0x42;
            if (hover) {
                auto [rx, ry] = hover_offset(id);
                px = static_cast<int16_t>(px + rx);
                py = static_cast<int16_t>(py + ry);
            }
        }
    }
    return {static_cast<int16_t>(px - 0x93), static_cast<int16_t>(py - 0x58)};
}

int32_t MovementWorld::roof_building(int32_t x, int32_t y) const {
    int32_t b = occupant(3, x, y);
    if (b == 0 || entities.x(b) != x || entities.y(b) != y) return 0;
    int32_t d = 0x4ca5c8 + 110 * entities.type(b);
    const Executable& exe = tables.executable;
    if (damage_stage(b) == 0 || exe.int32(d) != 0) return 0;
    int32_t local = local_player, b_owner = entities.int32(b, 0x4a);
    int32_t door_x = exe.int16(d + 8) + entities.x(b), door_y = exe.int16(d + 0xa) + entities.y(b);
    int32_t u = occupant(1, door_x, door_y);
    if (u != 0 && (entities.flags(u) & 0x200000) == 0 && entities.int32(u, 0x4a) == local && entities.mode(u) != 0x66) return 0;
    int32_t v = occupant(2, door_x, door_y);
    if (v != 0 && (entities.flags(v) & 0x200000) == 0 && entities.int32(v, 0x4a) == local) return 0;
    int32_t w = exe.int32(d + 0x10), h = exe.int32(d + 0xc);
    for (int32_t xi = entities.x(b) + 1; xi < w + entities.x(b) - 1; ++xi) {
        for (int32_t yi = entities.y(b) + 1; yi < h + entities.y(b) - 1; ++yi) {
            if (visibility.detects(local - 1, 4, xi / 2, yi / 2)) return 0;
            int32_t iu = occupant(1, xi, yi);
            if (iu != 0 && (entities.flags(iu) & 0x200000) == 0 && entities.mode(iu) != 0x66 &&
                (entities.int32(iu, 0x4a) == local || b_owner == local)) return 0;
            int32_t iv = occupant(2, xi, yi);
            if (iv != 0 && (entities.flags(iv) & 0x200000) == 0) {
                int32_t o = entities.int32(iv, 0x4a);
                if (o == local || o == 0 || b_owner == local) return 0;
            }
        }
    }
    return b;
}

std::vector<WorldSubmission> MovementWorld::dispatch_world_sprite(int32_t cat, int32_t id, const WorldDrawOptions& options) {
    int32_t x = entities.x(id), y = entities.y(id);
    if ((cat == 6 || cat == 7) && sight_hidden(static_cast<int16_t>(x >> 1), static_cast<int16_t>(y >> 1))) return {};
    std::optional<int32_t> store;
    if (cat == 3 && !building_footprint_hidden(x, y, entities.type(id))) {
        store = damage_stage(id);
    } else if (cat == 6) {
        store = entities.int32(id, 8);
    } else if (cat == 4 || cat == 5) {
        if (!sight_hidden(static_cast<int16_t>(x >> 1), static_cast<int16_t>(y >> 1)) &&
            !sight_hidden((x + 1) >> 1, static_cast<int16_t>(y >> 1))) {
            store = entities.int32(id, 8);
        }
    }
    if (store) entities.set_int32(id, 0x9a, wrap_add(*store, 1));
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    bool in_window = (y >= cam_y - 1 && cam_y + 0x15 >= y && !(cam_x - 1 > x) && cam_x + 0x19 >= x);
    if (!in_window) {
        if (entities.category(id) != 3) return {};
        int32_t d = 0x4ca5c8 + 110 * entities.type(id);
        int32_t right = tables.executable.int32(d + 0x10) + x;
        int32_t bottom = tables.executable.int32(d + 0xc) + y;
        if (!(bottom >= cam_y - 1 && cam_y + 0x15 >= y && !(cam_x - 1 > right) && cam_x + 0x19 >= x)) return {};
    }
    bool hidden = sight_hidden(static_cast<int16_t>(x >> 1), static_cast<int16_t>(y >> 1));
    if (cat == 1 && hidden) return {};
    return submit_world_sprite(hidden, id, options);
}

std::vector<WorldSubmission> MovementWorld::submit_world_sprite(bool hidden, int32_t id, const WorldDrawOptions& options) {
    std::vector<WorldSubmission> out;
    auto sprite = [&](int32_t site, std::initializer_list<int32_t> a) {
        out.push_back(WorldSubmission{WorldSubmission::Kind::Sprite, site, std::vector<int32_t>(a)});
    };
    auto overlay = [&](int32_t site, std::initializer_list<int32_t> a) {
        out.push_back(WorldSubmission{WorldSubmission::Kind::Overlay, site, std::vector<int32_t>(a)});
    };
    const Executable& exe = tables.executable;
    int32_t cat = entities.category(id), type = entities.type(id);
    int32_t cam_x = camera_cell.x, cam_y = camera_cell.y;
    int32_t x = entities.x(id), y = entities.y(id);
    int32_t dx = x - cam_x, dy = y - cam_y;
    int32_t local = local_player;
    int32_t layer = 0;
    switch (cat) {
    case 3: layer = 0x28a - 24 * dy - dx; break;
    case 7: layer = 0x289 - 24 * dy - dx; break;
    case 4: case 5: layer = 0x3fc; break;
    case 6: layer = (type == 0x1f || type == 0x20) ? 0x3fe : 0x3fc; break;
    default: layer = 24 * (0x19 - dy) - dx; break;
    }
    int32_t px = dx, py = dy;
    int32_t flags = 0, frame = 0, graphic = 0;
    int32_t vmode = visibility_mode(id);
    int32_t owner = entities.int32(id, 0x4a);
    if (local == owner) vmode = 0;
    if (vmode == 4) return out;
    int32_t cls = tables.unit_class(type);
    int32_t cell = x * 128 + y;
    int32_t al = options.pulse;
    int32_t pulse = ((al >= 7 ? 14 - al : al) + 8) & 0xff;
    auto selected = [&]() -> std::pair<bool, int32_t> {
        bool flash = (target_marker == id && (target_marker_timer / 2) % 2 == 0);
        return {(entities.flags(id) & 1) != 0 || flash, target_marker == id ? 0x4d : pulse};
    };
    auto hp_bar = [&](bool building_check) {
        if (options.health_bars == 0 || sight_hidden(static_cast<int16_t>(x >> 1), static_cast<int16_t>(y >> 1)) ||
            (entities.int32(id, 0x14e) & 0x800) != 0 || entities.mode(id) != 1 ||
            (entities.flags(id) & 2) != 0 || (entities.int32(id, 0x5a) & 1) != 0 ||
            (entities.int32(id, 0x14e) & 0x2000) != 0) return;
        if (building_check) {
            int32_t b = occupant(3, x, y);
            if (b != 0 && exe.int32(0x4ca5c8 + 110 * entities.type(b)) != 2) return;
        }
        int32_t m = entity_value(id);
        if (m == 0) return;
        int32_t colour = (owner == local) ? 0x4d : 0x0a;
        int32_t hp = entities.int32(id, 0xca);
        int32_t site = (cat == 1) ? 0x477c2a : 0x477fd4;
        switch (tables.unit_class(entities.type(id))) {
        case 1: overlay(site, {px + 0x9a, py + 0x79, 3, wrap_add(m >> 1, wrap_mul(20, hp)) / m, colour, 0x14, 1, 6}); break;
        case 2: overlay(site, {px + 0x9a, py + 0x91, 3, wrap_add(m >> 1, wrap_mul(40, hp)) / m, colour, 0x28, 1, 6}); break;
        default: break;
        }
    };

    switch (cat) {
    case 1: {
        if (cls == 1) { if (hidden) return out; } else if (unit_corners_hidden(id)) return out;
        int32_t mode = entities.mode(id);
        if (entities.int32(id, 8) >= 9 && mode != 6 && mode != 0x43 && mode != 0x44) {
            out.push_back(WorldSubmission{WorldSubmission::Kind::Error, 0x4286c9, {1}});
        }
        frame = unit_animation_frame(id);
        if (mode != 6 && entities.int32(id, 8) >= 9 && mode != 0x43 && mode != 0x44) {
            out.push_back(WorldSubmission{WorldSubmission::Kind::Error, 0x4777e3, {1}});
        }
        bool occupied = false;
        if (mode == 6 && frame > 0x2b) { frame = 0x2b; occupied = true; }
        else if (mode == 6 || mode == 7) occupied = true;
        if (occupied) {
            if (occupant(4, x, y) != 0 || occupant(5, x, y) != 0) layer = 0x3fb;
            else if (occupant(3, x, y) != 0) layer = 0x25b - 24 * dy - dx;
            else layer = 0x3fd;
        }
        if ((entities.flags(id) & 0x200000) != 0) layer = 4;
        std::tie(px, py) = sprite_origin(id);
        flags = (entities.int32(id, 0xea) >= 5 ? 1 : 0) | (cls == 1 ? 2 : 4);
        graphic = entities.int32(id, 0x52);
        if (vmode == 2) graphic = disguise_sprite(id);
        if (vmode == 3) flags |= 8;
        if ((entities.int32(id, 0x14e) & 0x800) != 0) {
            flags |= 8;
            if (type == 8 && occupant(3, x, y) != 0) flags &= ~8;
        }
        int32_t w48 = entities.int16(id, 0x48) & 0xffff;
        if ((w48 & 0x400) != 0) {
            overlay(0x477c2a, {px + 0x9a, py + 0x79, 3, wrap_add(wrap_mul(20, status_timer(id, 0x11)), 125) / 250, 0x3c, 0x14, 1, 6});
        } else if ((entities.int32(id, 0x14e) & 0x40000) != 0) {
            int32_t m = entities.int32(id, 0x62);
            if (m != 0) overlay(0x477c2a, {px + 0x9a, py + 0x79, 3, wrap_add(wrap_mul(20, status_timer(id, 2)), m >> 1) / m, 0x77, 0x14, 1, 6});
        } else if ((w48 & 0x800) != 0) {
            overlay(0x477c2a, {px + 0x9a, py + 0x79, 3, wrap_add(wrap_mul(20, status_timer(id, 0x11)), 125) / 250, 0x3c, 0x14, 1, 6});
        } else {
            hp_bar(true);
        }
        auto [sel_draw, sel_col] = selected();
        if (sel_draw) {
            int32_t s = (cls == 1) ? 0x1f : 0x3c;
            overlay(0x477d23, {px + 0x93, py + 0x58, s, s, sel_col, 0, 0, layer});
        }
        if (owner == local && is_leader_marker_type(type)) {
            sprite(0x477d8e, {static_cast<int32_t>(0x80010372u), 0, px, py, flags, std::max(layer - 4, 0), id, cat, cell, owner});
        }
        break;
    }
    case 2: {
        if (cls == 1) { if (hidden) return out; } else if (unit_corners_hidden(id)) return out;
        layer = 24 * (0x19 - dy) - dx;
        frame = vehicle_animation_frame(id);
        std::tie(px, py) = sprite_origin(id);
        flags = (entities.int32(id, 0xea) >= 5 ? 1 : 0) | (cls == 1 ? 2 : 4);
        graphic = entities.int32(id, 0x52);
        if ((entities.flags(id) & 0x200000) != 0) layer = 4;
        hp_bar(false);
        auto [sel_draw, sel_col] = selected();
        if (sel_draw) {
            int32_t s = (cls == 1) ? 0x1f : 0x3c;
            overlay(cls == 1 ? 0x478086 : 0x4780e6, {px + 0x90, py + 0x58, s, s, sel_col, 0, 0, layer});
        }
        break;
    }
    case 3: {
        int32_t d = 0x4ca5c8 + 110 * type;
        frame = damage_stage(id);
        graphic = entities.int32(id, 0x52);
        py = 24 * dy - 0x3f;
        px = 24 * dx - 0x8b;
        flags = building_footprint_hidden(x, y, type) ? 0x40 : 0;
        auto [sel_draw, sel_col] = selected();
        if (sel_draw) {
            overlay(0x47821a, {px + 0x90, py + 0x58, 24 * exe.int32(d + 0xc) + 5, 24 * exe.int32(d + 0x10) + 5, sel_col, 0, 0, layer});
        }
        if ((entities.int32(id, 0x14e) & 0x10000000) != 0) flags |= 0x201;
        break;
    }
    case 4: case 5: case 6: case 7: case 8:
        frame = entities.int32(id, 8);
        graphic = entities.int32(id, 0x52);
        flags = (hidden && local != owner) ? 0x40 : 0;
        if (cat == 4 || cat == 5) { py = 24 * dy - 0x3f; px = 24 * dx - 0x8b; }
        else if (cat == 6) { py = 24 * dy + 0x19; px = 24 * dx + 8; }
        else if (cat == 7) {
            py = 24 * dy + 0x19; px = 24 * dx + 8;
            if ((entities.flags(id) & 0x40000000) != 0) {
                int32_t m = entities.int32(id, 0x62);
                if (m != 0) overlay(0x4783fa, {px + 5, py + 0xa, 3, wrap_add(wrap_mul(20, status_timer(id, 2)), m >> 1) / m, 0x77, 0x14, 1, 6});
            }
        } else { py = 24 * dy - 0x3f; px = 24 * dx - 0x8b; layer = 4; }
        break;
    default:
        if (hidden && local != owner) flags = 0x40;
        break;
    }

    sprite(0x4784a5, {graphic, frame, px, py, flags, layer, id, cat, cell, owner});

    if (exe.int32(0x4bc548 + 184 * type) == 8 && entities.mode(id) == 1) {
        int32_t flash_layer = std::max<int32_t>(5, layer - 0x64);
        if (cat == 1) {
            if (frame >= 0x14 && frame < 0x28 && (entities.int32(id, 0x14e) & 0x40000) == 0) {
                sprite(0x47864c, {static_cast<int32_t>(0x8001034fu), frame - 0x14, px, py, flags, flash_layer, id, 1, cell, owner});
            }
        } else if (cat == 2 && frame >= 0xa && frame < 0x14) {
            int32_t f = entities.int32(id, 0xea);
            int32_t fr = 2 * frame - 0x14;
            sprite(0x4785d7, {static_cast<int32_t>(0x8001034fu), fr, px + exe.int16(0x4b7db0 + 8 * f), py + exe.int16(0x4b7db2 + 8 * f), flags, flash_layer, id, 2, cell, owner});
            int32_t dyo = exe.int16(0x4b7db6 + 8 * f);
            int32_t q = static_cast<int16_t>(dyo / 24);
            sprite(0x47864c, {static_cast<int32_t>(0x8001034fu), fr, px + exe.int16(0x4b7db4 + 8 * f), py + dyo, flags, flash_layer, id, 2, cell + 129 * q, owner});
        }
    }

    if (cat == 3 && options.roofs_hidden == 0 && roof_building(x, y) != 0 &&
        exe.int32(0x4ca5c8 + 110 * type) == 0 && frame > 0) {
        sprite(0x4786db, {graphic, frame + 2, px, py, flags, 5, id, cat, cell, owner});
    }

    int32_t w48 = entities.int16(id, 0x48) & 0xffff;
    if (owner == local && w48 != 0) {
        int32_t c = tables.unit_class(type);
        int32_t x0 = px + 0x93 + 4 * c - 4, iy = py + 0x58;
        int32_t n = -1;
        for (int32_t bit = 0; bit <= 8; ++bit) {
            if ((w48 & (1 << bit)) != 0) {
                n += 1;
                sprite(0x4775f3, {static_cast<int32_t>(0x80010371u), bit, x0 + 18 * c * n, iy - 0x10, 0, layer, id,
                                  entities.category(id), entities.x(id) * 128 + entities.y(id), entities.int32(id, 0x4a)});
                if (n >= 1) break;
            }
        }
    }

    int32_t k = entities.int32(id, 0x10);
    auto hit_origin = [&]() -> std::pair<int32_t, int32_t> {
        int32_t s = entities.int32(id, 0x14);
        if (s != 0) return {24 * (s / 1000 - cam_x) - 0x8b, 24 * (s % 1000 - cam_y) - 0x3f};
        return {24 * dx - 0x8b, 24 * dy - 0x3f};
    };
    if (k >= 1 && k <= 4 && (entities.flags(id) & 0x20) == 0) {
        auto [hx, hy] = hit_origin();
        sprite(0x4787f2, {static_cast<int32_t>(0x80010352u), k - 1, hx, hy, 0, 4, id, cat, cell, owner});
    } else if (k >= 5 && k <= 8) {
        auto [hx, hy] = hit_origin();
        sprite(0x4788d9, {static_cast<int32_t>(0x80010357u), k - 5, hx, hy, 0, layer - 1, id, cat, cell, owner});
    } else if (k >= 9 && k <= 12) {
        if (cat == 6) {
            sprite(0x478938, {static_cast<int32_t>(0x80010392u), k - 9, px - 0xc, py - 0xc, 0, layer - 1, id, 6, cell, owner});
        } else {
            sprite(0x478977, {static_cast<int32_t>(0x80010392u), k - 9, px + 0x89, py + 0x50, 0, layer - 1, id, cat, cell, owner});
        }
    }
    return out;
}

std::vector<int32_t> MovementWorld::building_sight_cells(int32_t x, int32_t y, int32_t w, int32_t h) {
    int32_t x0 = x / 2, y0 = y / 2;
    int32_t x1 = std::min((x + w) / 2, 63);
    if (x1 == x0) x1 += 1;
    int32_t y1 = std::min((y + h) / 2, 63);
    if (x0 >= x1 || y0 >= y1) return {};
    std::vector<int32_t> out;
    for (int32_t row = y0; row < y1; ++row) {
        for (int32_t col = x0; col < x1; ++col) out.push_back(row * 64 + col);
    }
    return out;
}

void MovementWorld::start_recording_world_draws() {
    records_world_draws = true;
    world_draws.clear();
    sprite_hits = SpriteHitTable{};
    hit_frame_recorded = false;
    hit_frame_available = true;
}

void MovementWorld::queue_world_draw(int32_t category, int32_t id) {
    if (!records_world_draws) return;
    auto subs = dispatch_world_sprite(category, id, world_draw_options);
    world_draws.insert(world_draws.end(), subs.begin(), subs.end());
}

void MovementWorld::queue_timed_object_draw(int32_t id) {
    if (!records_world_draws) return;
    int32_t x = entities.x(id), y = entities.y(id), cam_x = camera_cell.x, cam_y = camera_cell.y;
    if (y < cam_y || cam_y + 0x14 < y || x < cam_x || cam_x + 0x18 < x) return;
    int32_t owner = entities.int32(id, 0x4a);
    if (owner == local_player || (players.int32(local_player, 0x32e) & 0x8000000) != 0) {
        queue_world_draw(6, id);
        return;
    }
    int32_t timer = entities.int32(id, 0x10);
    if (timer == 0) return;
    int32_t px = 0, py = 0;
    int32_t target = entities.int32(id, 0x14);
    if (target != 0) {
        px = 24 * (target / 1000 - cam_x) - 0x8b;
        py = 24 * (target % 1000 - cam_y) - 0x3f;
    } else {
        px = 24 * (x - cam_x) + 8;
        py = 24 * (y - cam_y) + 0x19;
    }
    int32_t site = 0, frame = 0;
    uint32_t graphic = 0;
    if (timer >= 5 && timer <= 8) {
        site = 0x40d461; graphic = 0x80010357u; frame = timer - 5; px += 0x93; py += 0x63;
    } else if (timer >= 9 && timer <= 13) {
        site = 0x40d4af; graphic = 0x80010392u; frame = timer - 9; px -= 0x12; py -= 0x12;
    } else {
        return;
    }
    world_draws.push_back(WorldSubmission{
        WorldSubmission::Kind::Sprite, site,
        {static_cast<int32_t>(graphic), frame, px, py, 0, 6, id, 6, (x << 7) + y, owner}
    });
}

void MovementWorld::flush_world_hits() {
    std::vector<std::vector<WorldSubmission>> layers(0x400);
    for (const auto& draw : world_draws) {
        if (draw.kind == WorldSubmission::Kind::Error) continue;
        int32_t layer = (draw.kind == WorldSubmission::Kind::Sprite) ? draw.args[5] : draw.args[7];
        if (layer < 0) continue;
        layers[static_cast<size_t>(std::min<int32_t>(layer, 0x3ff))].push_back(draw);
    }
    auto word = [](int32_t v) -> int32_t { return static_cast<int16_t>(v); };
    for (int32_t l = 0x3ff; l >= 0; --l) {
        for (const auto& draw : layers[static_cast<size_t>(l)]) {
            if (draw.kind != WorldSubmission::Kind::Sprite) continue;
            const auto& a = draw.args;
            if ((a[4] & 0x40) != 0 || word(a[7]) == 0 || (a[6] & 0xffff) == 0) continue;
            (void)sprite_hits.submit(a[6] & 0xffff, word(a[2]), word(a[3]), entities, tables);
        }
    }
}

void MovementWorld::begin_hit_frame() {
    sprite_hits.begin_frame();
    hit_frame_available = hit_frame_recorded;
    hit_frame_recorded = false;
}

} // namespace ww2
