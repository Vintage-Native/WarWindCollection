#include "core/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ww2 {

void WallMaps::load_from_map(const WarMap& map) {
    defensive.fill(0);
    offensive.fill(0);
    type1f.fill(0);
    type20.fill(0);
    ruin_walls.fill(0);
    paths_bitmap.fill(0);

    const auto& bytes = map.bytes();
    size_t offset = map.records_end() + 5;
    int run = 0;
    size_t ruin_start = 0, paths_start = 0, offensive_start = 0, defensive_start = 0, start_1f = 0;
    while (offset + 8 <= bytes.size()) {
        size_t sz = read_u32(bytes, offset);
        size_t cnt = read_u32(bytes, offset + 4);
        offset += 8;
        if (cnt != 0 && sz > (bytes.size() - offset) / cnt) break;
        if (sz == 1 && cnt == 1024) run = 1;
        else if (run > 0 && sz == 1 && cnt == 16384) ++run;
        else run = 0;
        if (run == 2) ruin_start = offset;
        if (run == 3) paths_start = offset;
        if (run == 4) offensive_start = offset;
        if (run == 5) defensive_start = offset;
        if (run == 6) start_1f = offset;
        offset += sz * cnt;
        if (run == 7) {
            std::memcpy(ruin_walls.data(), bytes.data() + ruin_start, 16384);
            std::memcpy(paths_bitmap.data(), bytes.data() + paths_start, 16384);
            std::memcpy(offensive.data(), bytes.data() + offensive_start, 16384);
            std::memcpy(defensive.data(), bytes.data() + defensive_start, 16384);
            std::memcpy(type1f.data(), bytes.data() + start_1f, 16384);
            std::memcpy(type20.data(), bytes.data() + (offset - 16384), 16384);
            return;
        }
    }
}

std::vector<NetworkOrder> NetworkOrderQueue::take_due_orders() {
    if (!receiving()) return {};
    std::vector<NetworkOrder> due;
    for (int slot = 0; slot < 4; ++slot) {
        auto& vec = pending[static_cast<size_t>(slot)];
        auto it = vec.begin();
        while (it != vec.end()) {
            if (it->tick <= tick) {
                due.push_back(*it);
                it = vec.erase(it);
            } else {
                ++it;
            }
        }
    }
    return due;
}

bool NetworkOrderQueue::enqueue(const NetworkOrder& order, int32_t slot) {
    size_t total = 0;
    for (const auto& v : pending) total += v.size();
    if (total >= 1280 || slot < 0 || slot >= 8) return false;
    pending[static_cast<size_t>(slot)].push_back(order);
    if (slot == local_slot) {
        size_t idx = outgoing_count;
        if (idx == outgoing.size()) outgoing.push_back(order);
        else if (idx < outgoing.size()) outgoing[idx] = order;
        outgoing_count = static_cast<uint8_t>(outgoing_count + 1);
    }
    return true;
}

MovementWorld::MovementWorld(const WarMap& map_in, const Executable& exe)
    : map(map_in) {
    tables.bind(&exe);
    // Original .data sentinel: -1 means no Hall control is pressed; 0 is Continue.
    hall_memory.set32(0x4c5560, static_cast<uint32_t>(exe.int32(0x4c5560)));
    computer_player_side.fill(0xff);
    for (auto& row : ai_target_03) row.fill(-1);
    for (auto& row : ai_target_18) row.fill(-1);
    game_speed_setting = exe.i32(0x4bbd64);
    speed_tables_465530 = game_speed_setting + 1;
    background_music_track = exe.i32(0x4bbd60);
    alternate_resource_rules = exe.i32(0x4bbd7c) != 0;
    restrictions = map.campaign_restrictions();
    restricted_race1.assign(restrictions.race1.begin(), restrictions.race1.end());
    restricted_race2.assign(restrictions.race2.begin(), restrictions.race2.end());
    restricted_race3.assign(restrictions.race3.begin(), restrictions.race3.end());
    restricted_race4.assign(restrictions.race4.begin(), restrictions.race4.end());
    for (int i = 0; i < 16384; ++i) {
        occupants[static_cast<size_t>(i)] = map.occupant(i);
    }
    entities.load_from_map(map);
    wall_maps.load_from_map(map);

    // 0x47dd30 links qualifying slots in ascending order.
    int32_t previous = 0;
    for (const auto& [id, off] : map.records()) {
        (void)off;
        if (id <= 0 || id >= 2048) continue;
        entities.set_i32(id, 0x92, 0);
        entities.set_i32(id, 0x96, 0);
        if (entities.category(id) == 0) continue;
        if ((entities.flags(id) & 0x20) == 0 && (entities.x(id) >= kWidth || entities.y(id) >= kHeight)) continue;
        if (previous == 0) live_entity_head = id;
        else entities.set_i32(previous, 0x96, id);
        entities.set_i32(id, 0x92, previous);
        previous = id;
    }

    // Load full 1,762-byte player records directly from runtime block 5 (no sparse dict).
    if (auto blk = map.runtime_block(5); blk && blk->size >= 0x31a) {
        size_t cnt = std::min<size_t>(12, blk->count);
        size_t copy_len = std::min<size_t>(blk->size, PlayerTable::kStride);
        const auto& mb = map.bytes();
        for (size_t i = 0; i < cnt; ++i) {
            size_t rec_off = blk->start + i * blk->size;
            if (rec_off + copy_len <= mb.size()) {
                auto dst = players.record(static_cast<int>(i + 1));
                std::memcpy(dst.data(), mb.data() + rec_off, copy_len);
            }
        }
    }

    if (map.bytes().size() > 353 && map.bytes()[353] == 0xff) {
        if (auto head = map.runtime_block(49); head && head->size == 2 && head->count == 1) {
            ionic_brakus_head = map.word(head->start);
        }
    } else {
        for (const auto& [id, off] : map.records()) {
            (void)off;
            if (id <= 0 || entities.type(id) != 10) continue;
            int32_t cat = entities.category(id);
            if (cat != 1 && cat != 2) continue;
            int32_t owner = entities.i32(id, 0x4a);
            if (owner >= 90 && owner <= 100) continue;
            entities.set_i32(id, 0x66, ionic_brakus_head);
            ionic_brakus_head = id;
        }
    }

    build_passability_bitmaps();
    build_region_map();
    for (int32_t cy = 0; cy < 64; ++cy) {
        for (int32_t cx = 0; cx < 64; ++cx) {
            update_coarse_resource_mask(2 * cx, 2 * cy);
        }
    }
    warsav_state.initialize(map, exe);
}

int32_t MovementWorld::scenery(int32_t cell) const {
    auto it = scenery_changes.find(cell);
    return it != scenery_changes.end() ? it->second : map.scenery(cell);
}

int32_t MovementWorld::rand_next() {
    if (movement_rng.has_value()) return movement_rng->next();
    return random_value;
}

int32_t MovementWorld::campaign_death_script(int32_t faction, int32_t mission) const {
    int32_t idx = 13 * faction + mission;
    if (idx < 0 || idx >= 65) return 0;
    return tables.exe->i32(0x4c617cu + 4u * static_cast<uint32_t>(idx));
}

void MovementWorld::remove_from_hotkey_groups(int32_t e) {
    int16_t id = static_cast<int16_t>(e & 0xffff);
    for (int g = 0; g < 10; ++g) {
        auto& grp = hotkey_groups[static_cast<size_t>(g)];
        for (size_t idx = 0; idx < 18; ++idx) {
            if (grp[idx] == id) {
                for (size_t j = idx; j < 17; ++j) grp[j] = grp[j + 1];
                grp[17] = 0;
                break;
            }
        }
    }
}

void MovementWorld::remove_from_teams(int32_t e) {
    auto it = entity_teams.find(e);
    if (it == entity_teams.end()) return;
    auto list = std::move(it->second);
    entity_teams.erase(it);
    for (int32_t slot : list) {
        if (slot < 0 || slot >= 50) {
            diagnostics.emplace_back(0x42267c, e);
            continue;
        }
        auto& tslot = teams[static_cast<size_t>(slot)];
        if (!tslot.has_value()) continue;
        auto& mem = tslot->members;
        auto mit = std::find(mem.begin(), mem.end(), e);
        if (mit != mem.end()) mem.erase(mit);
        if (mem.empty()) tslot.reset();
    }
}

void MovementWorld::prune_shared_unit_list(int32_t e) {
    auto it = shared_unit_lists.find(e);
    if (it == shared_unit_lists.end()) return;
    auto& list = it->second;
    list.erase(std::remove_if(list.begin(), list.end(), [&](int32_t id) {
        int32_t m = entities.mode(id);
        return m == 6 || m == 7;
    }), list.end());
    if (list.empty()) shared_unit_lists.erase(it);
}

void MovementWorld::set_flag(int32_t e, size_t offset, int32_t mask, bool on) {
    int32_t v = entities.i32(e, offset);
    entities.set_i32(e, offset, on ? (v | mask) : (v & ~mask));
}

int32_t MovementWorld::terrain_class(int32_t x, int32_t y) const {
    if (!in_map(x, y)) return 0;
    auto [tile_id, bank] = map.tile((y / 4) * 32 + (x / 4));
    int32_t value = tables.subcell_class(bank, tile_id, (y % 4) * 4 + (x % 4));
    if (value == 0) return 0;
    int32_t sc = scenery(y * kWidth + x);
    if (sc < 0x172 && !tables.scenery_allows_movement(sc)) return 0;
    return value;
}

int32_t MovementWorld::occupant(int32_t category, int32_t x, int32_t y) const {
    if (!in_map(x, y)) return 0;
    int32_t id = occupants[static_cast<size_t>(y * kWidth + x)];
    int32_t steps = 0;
    if (category == 11 || category == 12) {
        while (entities.category(id) != 0 && steps < 2048) {
            ++steps;
            int32_t c = entities.category(id);
            if (c == 1 || c == 2 || (category == 12 && (entities.type(id) == 0x10 || entities.type(id) == 0x11))) break;
            id = entities.next_occupant(id, x, y);
        }
    } else {
        while (entities.category(id) != 0 && entities.category(id) != category && steps < 2048) {
            ++steps;
            id = entities.next_occupant(id, x, y);
        }
    }
    if (id == 0 || steps >= 2048) return 0;
    if ((entities.flags(id) & 0x20) != 0 && !(entities.category(id) == 1 && entities.type(id) == 9)) return 0;
    int32_t ex = entities.x(id), ey = entities.y(id);
    auto covers = [&](int32_t w, int32_t h) { return x >= ex && x < ex + w && y >= ey && y < ey + h; };
    switch (entities.category(id)) {
        case 1:
        case 2:
            if (tables.unit_class(entities.type(id)) == 2) return covers(2, 2) ? id : 0;
            return (x == ex && y == ey) ? id : 0;
        case 3: {
            auto [w, h] = tables.building_size(entities.type(id));
            return covers(w, h) ? id : 0;
        }
        case 4:
        case 5:
            return covers(2, 2) ? id : 0;
        case 6:
            return id;
        case 7:
            return (x == ex && y == ey) ? id : 0;
        default:
            return 0;
    }
}

bool MovementWorld::building_admits(int32_t id, int32_t x, int32_t y) const {
    if (id == 0) return false;
    int32_t t = entities.type(id);
    int32_t kind = tables.building_kind(t);
    if (kind == 1) return false;
    if (kind == 2) return true;
    int32_t dx = x - entities.x(id);
    int32_t dy = y - entities.y(id);
    if ((t == 1 || t == 0xb || t == 0x16 || t == 0x20) && dx == 2 && dy == 2) return false;
    if ((t == 8 && (dx < 2 || dx > 4)) || (t == 6 && dx >= 2) || (t == 0x12 && dx >= 3) || (t == 0x10 && dx <= 1)) return false;
    Cell entry = tables.building_entry(t);
    if (dx == entry.x && dy == entry.y) return true;
    auto [w, h] = tables.building_size(t);
    return dx > 0 && dx < w - 1 && dy > 0 && dy < h - 1;
}

int32_t MovementWorld::status_index(int32_t entity, int32_t kind) const {
    for (size_t i = 0; i < status_entries.size(); ++i) {
        const auto& e = status_entries[i];
        if ((e.entity == entity || e.entity - entity == 0x800) && e.kind == kind) {
            return static_cast<int32_t>(i + 1);
        }
    }
    return 0;
}

bool MovementWorld::flyer_blocks(int32_t mover, int32_t x, int32_t y) const {
    int32_t id = occupants[static_cast<size_t>(y * kWidth + x)];
    while (id != 0) {
        int32_t cat = entities.category(id);
        if (id != mover && (cat == 1 || cat == 2) && (entities.flags(id) & 0x200000) != 0) return true;
        id = entities.next_occupant(id, x, y);
    }
    return false;
}

bool MovementWorld::passable(int32_t mover, int32_t x, int32_t y, bool check) const {
    if (!in_map(x, y)) return false;
    int32_t mask = 0;
    bool flying = false;
    bool holding = false;
    switch (mover) {
        case -2: case -5: case -8: mask = 8; break;
        case -3: mask = 0x20; break;
        case -7: flying = true; break;
        default: break;
    }
    if (mover > 0) {
        mask = tables.unit_flags(entities.type(mover));
        flying = (entities.flags(mover) & 0x200000) != 0;
        int32_t m = entities.mode(mover);
        holding = (m == 0xad || m == 0xaf);
    }
    if (flying) return !flyer_blocks(mover, x, y);
    if (holding) {
        auto it = entities.held_cell.find(mover);
        if (it != entities.held_cell.end() && !(it->second.x == x && it->second.y == y)) return true;
    }
    int32_t structure = occupant(5, x, y);
    bool crossing = occupant(4, x, y) != 0 || (structure != 0 && entities.i32(structure, 8) == 1);
    switch (terrain_class(x, y)) {
        case 0: return false;
        case 1: if (mask == 8) return false; break;
        case 2:
            if (crossing) { if (mask == 8) return false; }
            else if ((mask & 0x28) == 0) return false;
            break;
        default: break;
    }
    int32_t id = occupants[static_cast<size_t>(y * kWidth + x)];
    while (id != 0) {
        if (id != mover) {
            switch (entities.category(id)) {
                case 1:
                case 2: {
                    int32_t mode = entities.mode(id);
                    if (mode == 0xaf) return false;
                    auto hit = (mode == 0xad) ? entities.held_cell.find(id) : entities.held_cell.end();
                    if (hit != entities.held_cell.end()) {
                        if (hit->second.x == x && hit->second.y == y) return false;
                    } else if (!(mode == 6 || mode == 7 || (entities.flags(id) & 0x200000) != 0
                                 || (check && (entities.flags(id) & 2) != 0 && status_index(id, 0) == 0)
                                 || (entities.type(id) == 0x18 && entities.i32(id, 0xca) <= 0 && mode == 0xe1))) {
                        return false;
                    }
                    break;
                }
                case 3:
                    if (mover == -4 || !building_admits(id, x, y)) return false;
                    if (mover > 0 && tables.building_kind(entities.type(id)) != 2
                        && (tables.unit_class(entities.type(mover)) == 2 || entities.category(mover) == 2)) {
                        return false;
                    }
                    break;
                case 6: {
                    int32_t t = entities.type(id);
                    if (t == 0x1d || (mover == -4 && t != 0x20 && t != 0x1f)) return false;
                    break;
                }
                default: break;
            }
        }
        id = entities.next_occupant(id, x, y);
    }
    return true;
}

bool MovementWorld::fits(int32_t mover, int32_t x, int32_t y, bool check) const {
    bool flying = mover > 0 && (entities.flags(mover) & 0x200000) != 0;
    int32_t count = 4;
    for (int32_t dx = 0; dx < 2; ++dx) {
        int32_t px = x + dx;
        if (px >= kWidth) return false;
        for (int32_t dy = 0; dy < 2; ++dy) {
            int32_t py = y + dy;
            if (py >= kHeight) return false;
            if (!passable(mover, px, py, check)) --count;
            if (flying || !(mover == -2 || mover == -5 || mover == -8 || mover > 0)) continue;
            int32_t id = (px >= 0 && py >= 0) ? occupants[static_cast<size_t>(py * kWidth + px)] : 0;
            while (id != 0) {
                switch (entities.category(id)) {
                    case 3:
                        if (mover <= 0 || tables.building_kind(entities.type(id)) != 2) return false;
                        if (mover == -5 || mover == -8) return false;
                        break;
                    case 4:
                        if (mover == -5 || mover == -8) return false;
                        break;
                    case 5:
                        if ((mover == -5 || mover == -8) && entities.i32(id, 8) == 0) return false;
                        break;
                    default: break;
                }
                id = entities.next_occupant(id, px, py);
            }
            if (terrain_class(px, py) == 0) return false;
        }
    }
    if (mover == -8) return false;
    if (mover == -5) return count == 2;
    return count == 4;
}

void MovementWorld::build_passability_bitmaps() {
    static constexpr std::array<std::tuple<int32_t, int32_t, bool>, 8> kFills = {{
        {0, -1, false}, {3, -6, true}, {7, -2, false}, {6, -2, true},
        {5, -3, false}, {4, -3, true}, {2, -7, false}, {1, -7, true},
    }};
    for (auto& bm : bitmaps) bm.fill(0);
    for (int32_t y = 0; y < kHeight; ++y) {
        for (int32_t x = 0; x < kWidth; ++x) {
            int32_t cell = y * 128 + x;
            uint8_t bit = static_cast<uint8_t>(0x80u >> (cell & 7));
            for (auto [bm, mover, large] : kFills) {
                if (large ? fits(mover, x, y) : passable(mover, x, y)) {
                    bitmaps[static_cast<size_t>(bm)][static_cast<size_t>(cell / 8)] |= bit;
                }
            }
        }
    }
}

void MovementWorld::set_bitmap_bit(int32_t bitmap, int32_t x, int32_t y, bool value) {
    int32_t cell = y * 128 + x;
    if (cell < 0 || cell >= 16384) return;
    uint8_t bit = static_cast<uint8_t>(0x80u >> (cell & 7));
    if (value) bitmaps[static_cast<size_t>(bitmap)][static_cast<size_t>(cell / 8)] |= bit;
    else bitmaps[static_cast<size_t>(bitmap)][static_cast<size_t>(cell / 8)] &= static_cast<uint8_t>(~bit);
}

void MovementWorld::refresh_blocks(int32_t bitmap, int32_t mover, int32_t x, int32_t y) {
    auto p = [&](int32_t px, int32_t py) { return passable(mover, px, py, true); };
    if (!p(x, y)) {
        set_bitmap_bit(bitmap, x, y, false);
        if (x != 0) {
            if (y != 0) set_bitmap_bit(bitmap, x - 1, y - 1, false);
            set_bitmap_bit(bitmap, x - 1, y, false);
        }
        if (y != 0) set_bitmap_bit(bitmap, x, y - 1, false);
        return;
    }
    if (x < 127 && y < 127 && p(x + 1, y) && p(x + 1, y + 1) && p(x, y + 1)) set_bitmap_bit(bitmap, x, y, true);
    if (x < 127 && y != 0 && p(x + 1, y) && p(x + 1, y - 1) && p(x, y - 1)) set_bitmap_bit(bitmap, x, y - 1, true);
    if (x != 0 && y != 0 && p(x - 1, y) && p(x - 1, y - 1) && p(x, y - 1)) set_bitmap_bit(bitmap, x - 1, y - 1, true);
    if (x != 0 && y < 127 && p(x - 1, y) && p(x - 1, y + 1) && p(x, y + 1)) set_bitmap_bit(bitmap, x - 1, y, true);
}

void MovementWorld::refresh_cell(int32_t x, int32_t y) {
    static constexpr std::array<std::tuple<int32_t, int32_t, bool>, 8> kFills = {{
        {0, -1, false}, {3, -6, true}, {7, -2, false}, {6, -2, true},
        {5, -3, false}, {4, -3, true}, {2, -7, false}, {1, -7, true},
    }};
    for (auto [bm, mover, large] : kFills) {
        if (large) refresh_blocks(bm, mover, x, y);
        else set_bitmap_bit(bm, x, y, passable(mover, x, y, true));
    }
}

void MovementWorld::release(int32_t entity, int32_t flag) {
    if (flag == 0) return;
    entities.set_i32(entity, 0x56, entities.flags(entity) & ~2);
    int32_t x = entities.x(entity), y = entities.y(entity);
    refresh_cell(x, y);
    refresh_cell(x + 1, y);
    refresh_cell(x + 1, y + 1);
    refresh_cell(x, y + 1);
}

bool MovementWorld::is_set(const std::array<uint8_t, 0x800>& bitmap, int32_t x, int32_t y) {
    int32_t cell = y * 128 + x;
    if (cell < 0 || cell >= 16384) return false;
    return (bitmap[static_cast<size_t>(cell / 8)] & static_cast<uint8_t>(0x80u >> (cell & 7))) != 0;
}

bool MovementWorld::clear_line(Cell a, Cell b, int32_t bitmap) const {
    if (a == b) return true;
    Cell p = a;
    do {
        p = p.step(Direction::choose(p, b));
        if (!is_set(bitmaps[static_cast<size_t>(bitmap)], p.x, p.y)) return false;
    } while (!(p == b));
    return true;
}

int32_t MovementWorld::bitmap_index(int32_t id) const {
    int32_t type = entities.type(id);
    bool land = tables.unit_class(type) == 1;
    if ((entities.flags(id) & 0x200000) != 0) return land ? 2 : 1;
    int32_t fl = tables.unit_flags(type);
    if ((fl & 0x20) != 0 || (fl != 8 && (fl & 8) != 0)) return land ? 5 : 4;
    if (fl == 8) return land ? 7 : 6;
    return land ? 0 : 3;
}

std::optional<Cell> MovementWorld::waypoint(int32_t entity, Cell start, Cell goal) const {
    int32_t first = Direction::choose(start, goal);
    int32_t goal_building = occupant(3, goal.x, goal.y);
    const auto& bm = bitmaps[static_cast<size_t>(bitmap_index(entity))];
    Cell first_cell = start.step(first);
    int32_t last = first;
    Cell p = first_cell;
    while (true) {
        bool open = is_set(bm, p.x, p.y);
        int32_t bld = occupant(3, p.x, p.y);
        if (p == goal || !open || (bld != 0 && bld != goal_building)) break;
        last = Direction::choose(p, goal);
        p = p.step(last);
    }
    if (!(p == first_cell)) return p.back(last);
    int32_t steps = Direction::distance(start, goal) / 400;
    if (steps <= 200) return std::nullopt;
    p = p.step(Direction::choose(p, goal));
    int32_t walked = 0;
    while (walked < steps && !(p == goal)) {
        ++walked;
        p = p.step(Direction::choose(p, goal));
    }
    while (true) {
        int32_t bld = occupant(3, p.x, p.y);
        if (bld == 0 || bld == goal_building || p == goal) break;
        p = p.step(Direction::choose(p, goal));
    }
    return p;
}

void MovementWorld::update_coarse_resource_mask(int32_t x, int32_t y) {
    int32_t cx = x >> 1, cy = y >> 1;
    bool any = false;
    const std::array<std::pair<int32_t, int32_t>, 4> cells = {{
        {2 * cx, 2 * cy}, {2 * cx + 1, 2 * cy}, {2 * cx + 1, 2 * cy + 1}, {2 * cx, 2 * cy + 1}
    }};
    for (auto [fx, fy] : cells) {
        if (fx >= 0 && fx < 128 && fy >= 0 && fy < 128) {
            int32_t s = scenery(fy * 128 + fx);
            if (s >= 0 && s < 9) { any = true; break; }
        }
    }
    int32_t idx = cx / 32 + 2 * cy;
    if (idx < 0 || idx >= 0x80) return;
    int32_t slot = VisibilityMemory::kHighGround + idx;
    uint32_t b = VisibilityMemory::bit(cx);
    if (any) visibility.set(slot, visibility.get(slot) | b);
    else visibility.set(slot, visibility.get(slot) & ~b);
}

int32_t PathQueue::priority(int32_t entity, const MovementWorld& world) {
    int32_t type = world.entities.type(entity);
    int32_t mode = world.entities.mode(entity);
    switch (world.tables.unit_class(type)) {
        case 1: return world.tables.unit_flags(type) + (mode == 1 ? 0xff : 0);
        case 2: return mode == 1 ? 0x109 : 10;
        default: return 0;
    }
}

bool PathQueue::request(int32_t entity, Cell start, Cell goal, int32_t parameter, const MovementWorld& world) {
    if (start.x < 0 || start.x > 127 || start.y < 0 || start.y > 127 || goal.x < 0 || goal.x > 127 || goal.y > 127) {
        return false;
    }
    insert(PathRequest{entity, start, goal, parameter, priority(entity, world)});
    return true;
}

void PathQueue::insert(const PathRequest& req) {
    bool inserted = false;
    size_t i = 0;
    while (i < requests.size()) {
        if (!inserted && requests[i].priority < req.priority) {
            requests.insert(requests.begin() + static_cast<ptrdiff_t>(i), req);
            inserted = true;
            i += 2;
            continue;
        }
        if (requests[i].entity == req.entity) {
            if (inserted) {
                requests.erase(requests.begin() + static_cast<ptrdiff_t>(i));
            } else {
                requests[i].start = req.start;
                requests[i].goal = req.goal;
                requests[i].parameter = req.parameter;
            }
            return;
        }
        ++i;
    }
    if (!inserted) requests.push_back(req);
}

void PathQueue::remove_requests(int32_t entity) {
    int32_t target = entity & 0xffff;
    requests.erase(std::remove_if(requests.begin(), requests.end(),
        [target](const PathRequest& r) { return r.entity == target; }), requests.end());
}

std::optional<PathRequest> PathQueue::pop() {
    if (requests.empty()) return std::nullopt;
    PathRequest head = requests.front();
    requests.erase(requests.begin());
    for (auto& r : requests) r.priority += 0x32;
    return head;
}

KeyEffect KeyEffect::chat(const ChatEvaluation& ev, std::vector<ChatPacket> pkts) {
    KeyEffect e;
    e.kind = Kind::Chat;
    e.chat_eval = std::make_shared<ChatEvaluation>(ev);
    e.chat_packets = std::move(pkts);
    return e;
}

} // namespace ww2
