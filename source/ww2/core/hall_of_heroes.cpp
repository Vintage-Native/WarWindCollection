#include "hall_of_heroes.hpp"
#include "world.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ww2 {

namespace {

struct HallLevelFile {
    const std::vector<uint8_t>& data;
    size_t position = 0;
    bool failed = false;

    explicit HallLevelFile(const std::vector<uint8_t>& d) : data(d) {}

    std::optional<std::vector<uint8_t>> read(size_t n) {
        if (position + n > data.size()) {
            if (position < data.size()) position = data.size();
            return std::nullopt;
        }
        std::vector<uint8_t> out(data.begin() + static_cast<ptrdiff_t>(position),
                                 data.begin() + static_cast<ptrdiff_t>(position + n));
        position += n;
        return out;
    }
    std::optional<int32_t> u32() {
        auto b = read(4);
        if (!b.has_value()) { failed = true; return std::nullopt; }
        uint32_t v = static_cast<uint32_t>((*b)[0]) |
                     (static_cast<uint32_t>((*b)[1]) << 8) |
                     (static_cast<uint32_t>((*b)[2]) << 16) |
                     (static_cast<uint32_t>((*b)[3]) << 24);
        return static_cast<int32_t>(v);
    }
    bool seek(int64_t offset, bool relative) {
        int64_t target = relative ? (static_cast<int64_t>(position) + offset) : offset;
        if (target < 0) return false;
        position = static_cast<size_t>(target);
        return true;
    }
    bool block_47e2e0(WarsavMemory& m, uint32_t a, size_t element, size_t count) {
        auto fe = u32();
        if (!fe.has_value() || static_cast<uint32_t>(element) < static_cast<uint32_t>(*fe)) return false;
        auto fc = u32();
        if (!fc.has_value() || static_cast<uint32_t>(count) < static_cast<uint32_t>(*fc)) return false;
        uint64_t total = static_cast<uint64_t>(static_cast<uint32_t>(*fe)) * static_cast<uint64_t>(static_cast<uint32_t>(*fc));
        uint64_t off = 0;
        while (off < total) {
            auto b = read(element);
            if (!b.has_value()) return false;
            m.set_bytes(a + static_cast<uint32_t>(off), *b);
            off += static_cast<uint64_t>(static_cast<uint32_t>(*fe));
        }
        return true;
    }
};

} // namespace

// ===== HallOfHeroes =====

void MovementWorld::hall_setup_1402(const std::vector<uint8_t>& levels) {
    if (static_cast<int16_t>(mission_flag_6184) != 0) return;
    auto h8 = [&](int32_t a) -> int32_t { return static_cast<int32_t>(hall_memory.u8(static_cast<uint32_t>(a))); };
    auto h32 = [&](int32_t a) -> int32_t { return hall_memory.i32(static_cast<uint32_t>(a)); };
    auto set8h = [&](int32_t a, int32_t v) { hall_memory.set8(static_cast<uint32_t>(a), static_cast<uint8_t>(v)); };
    auto set32h = [&](int32_t a, int32_t v) { hall_memory.set32(static_cast<uint32_t>(a), static_cast<uint32_t>(v)); };
    auto zeroh = [&](int32_t a, size_t n) { hall_memory.zero(static_cast<uint32_t>(a), n); };

    int32_t mission = mission_index;
    set32h(0x4c558c, mission);
    if (save_kind != 3) {
        int32_t level = campaign_death_script(player_i32(1, 0x2a), mission) & 0xff;
        set8h(0x4c4824, level);
        int32_t local = local_player;
        auto dialog = [&](int32_t index) {
            set32h(0x4c481c, index);
            hall_dialog_requests.push_back(index);
            set32h(0x4c4828, 1);
        };
        switch (level) {
        case 5:
            if (mission_branch_4b3040 != 5) { campaign_latch_8eea6e = 1; mission += 1; mission_index = mission; }
            break;
        case 6: case 9: case 28: case 31: case 41: case 43:
            mission += 1; mission_index = mission;
            break;
        case 8: dialog(0); break;
        case 10: if ((player_flags(local) & 0x400) != 0) { mission += 1; mission_index = mission; } break;
        case 19: if ((scenario_byte_4c5e9c & 0xff) != 0) dialog(3); break;
        case 20: dialog(6); break;
        case 21: mission += 2; mission_index = mission; break;
        case 27:
            if ((scenario_byte_4c5e9c & 0xff) != 0) dialog(0xc);
            else { mission += 1; mission_index = mission; }
            break;
        case 30: if ((kill_tally_4c5ea4 & 0xff) >= 1) dialog(0xf); break;
        case 34: dialog(0x12); break;
        case 39: dialog(9); break;
        case 40: mission += ((player_flags(local) & 0x200) != 0) ? 1 : 2; mission_index = mission; break;
        case 42: mission += (mission_branch_4b3040 == 0x2a) ? 1 : 2; mission_index = mission; break;
        case 44: if (mission_flag_4b3044 == 0) { mission += 1; mission_index = mission; } break;
        default: break;
        }
    }
    set32h(0x4c6d40, dword_4c6d3c);
    set32h(0x4c4688, 0); set32h(0x4c47dc, 0); set32h(0x4c47e0, 0); set8h(0x4c4698, 0);
    for (int32_t a : {0x4c468c, 0x4c4690, 0x4c4800, 0x4c4810, 0x4c4818}) set32h(a, -1);
    set8h(0x4c5584, 0); set32h(0x4c47d0, 0);
    dword_4c6d3c = 4;
    if (save_kind != 3) { zeroh(0x76c210, 0x2000); zeroh(0x8b3430, 0x2000); zeroh(0x4c4700, 0x20); }
    zeroh(0x4c4780, 0x20); zeroh(0x8af630, 0x1400); zeroh(0x743940, 0x3c00);
    int32_t fresh = h8(0x4c4838);
    if (mission_index == 0 || fresh != 0) {
        if (save_kind != 3) { zeroh(0x76e210, 0x1420); zeroh(0x768600, 0x3c00); }
        if (fresh != 0) set8h(0x4c4838, 0);
    }
    hall_reset_458f60();
    if (h32(0x4c4828) == 0 || save_kind == 3) {
        int32_t next = campaign_death_script(player_i32(1, 0x2a), mission_index);
        if (save_kind == 3) next -= 1;
        load_next_level_4595c0(next, levels);
        hall_hero_choices_45a600();
        save_hero_roster_45afe0();
        carry_army_459170();
        leader_type_4c5588 = 0;
    }
}

void MovementWorld::hall_carry_in_480622(Cell marker, bool flag_4c5fb8) {
    if (dword_4c6d3c == 8 || session_mode == 1) return;
    if (mission_index != 0) {
        if (!tutorial_mode && !flag_4c5fb8) {
            rebuild_live_list_47dd30();
            rebuild_occupants_47ddd0();
            if (reload_flag_4bbdc4 != 0) {
                const auto& raw = entities.raw_bytes();
                std::vector<uint8_t> copy(0x140000, 0);
                std::memcpy(copy.data(), raw.data(), std::min<size_t>(raw.size(), 0x140000));
                hall_memory.set_bytes(0x76f630, copy);
                reload_flag_4bbdc4 = 0;
            }
            apply_carried_units_459900();
            cleanup_carry_markers_480240();
        } else if (!tutorial_mode) {
            cleanup_carry_markers_480240();
        }
    }
    int32_t leader = player_i32(local_player, 0x37e);
    int32_t mx = static_cast<int16_t>(marker.x), my = static_cast<int16_t>(marker.y);
    if (mx != 0xc8 && my != 0xc8) {
        entities.set_int16(leader, 0x4e, mx); entities.set_int16(leader, 0x50, my);
    } else {
        entities.set_int16(leader, 0x4e, 0); entities.set_int16(leader, 0x50, 0);
    }
}

void MovementWorld::rebuild_live_list_47dd30() {
    live_entity_head = 0;
    int32_t prev = 0;
    int32_t limit = std::min<int32_t>(2048, static_cast<int32_t>(entities.count()));
    for (int32_t id = 1; id < limit; ++id) {
        for (size_t off : {0x96u, 0x7eu, 0x76u, 0x6eu, 0x92u, 0x7au, 0x72u, 0x6au}) entities.set_int32(id, off, 0);
        if (entities.category(id) == 0) continue;
        if ((entities.flags(id) & 0x20) == 0) {
            if (entities.x(id) >= WarMap::kSide || entities.y(id) >= WarMap::kSide) continue;
        }
        if (live_entity_head == 0) {
            live_entity_head = id;
        } else {
            entities.set_int32(prev, 0x96, id);
            entities.set_int32(id, 0x92, prev);
            entities.set_int32(id, 0x96, 0);
        }
        prev = id;
    }
}

void MovementWorld::rebuild_occupants_47ddd0() {
    occupants.fill(0);
    int32_t cur = live_entity_head, steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        for (int32_t k = 0; k < 4; ++k) entities.set_int32(cur, 0x1ee + 4 * k, 0);
        cur = entities.int32(cur, 0x96);
    }
    live_entity_count_4cf954 = 0;
    cur = live_entity_head; steps = 0;
    while (cur != 0 && steps < 2048) {
        steps += 1;
        if ((entities.flags(cur) & 0x20) == 0) {
            int32_t cat = entities.category(cur), x = entities.x(cur), y = entities.y(cur);
            auto block = [&]() {
                insert_occupant(cur, x, y); insert_occupant(cur, x + 1, y);
                insert_occupant(cur, x, y + 1); insert_occupant(cur, x + 1, y + 1);
            };
            switch (cat) {
            case 1: case 2:
                if ((entities.int32(cur, 0x4a) >= 0x5a && cat == 1) || tables.unit_class(entities.type(cur)) == 1)
                    insert_occupant(cur, x, y);
                else block();
                break;
            case 3: place_building_492580(cur, x, y); break;
            case 4: case 5: block(); break;
            case 6: case 7: case 8: insert_occupant(cur, x, y); break;
            default: break;
            }
        }
        cur = entities.int32(cur, 0x96);
    }
}

void MovementWorld::apply_carried_units_459900() {
    auto shadow32 = [&](int32_t id, int32_t off) -> int32_t {
        return hall_memory.i32(static_cast<uint32_t>(0x76f630 + 640 * id + off));
    };
    auto shadow16 = [&](int32_t id, int32_t off) -> int32_t {
        return hall_memory.i16(static_cast<uint32_t>(0x76f630 + 640 * id + off));
    };
    int32_t carry_index = 0;
    for (int32_t id = 0; id < 2048; ++id) {
        if (shadow32(id, 4) != 1) continue;
        int32_t shadow_owner = shadow32(id, 0x4a);
        if (shadow_owner < 0x5a || shadow_owner > 0x63) continue;
        int32_t ci = carry_index++;
        uint32_t src_base = 0x8af630u + 640u * static_cast<uint32_t>(ci);
        if (ci >= 8 || hall_memory.i32(src_base + 0x4au) == 0) continue;
        int32_t lx = entities.x(id), ly = entities.y(id);
        std::array<int32_t, 4> chains{};
        for (int32_t k = 0; k < 4; ++k) {
            chains[static_cast<size_t>(k)] = entities.int32(id, 0x1ee + 4 * k);
            hall_memory.set32(static_cast<uint32_t>(0x76f630 + 640 * id + 0x1ee + 4 * k), static_cast<uint32_t>(chains[static_cast<size_t>(k)]));
        }
        entities.ensure_record(id);
        auto src_bytes = hall_memory.bytes(src_base, 640);
        entities.set_record(id, src_bytes);
        for (int32_t k = 0; k < 4; ++k) entities.set_int32(id, 0x1ee + 4 * k, chains[static_cast<size_t>(k)]);
        entities.set_int16(id, 0x4e, lx); entities.set_int16(id, 0x50, ly);
        int32_t sx = shadow16(id, 0x4e), sy = shadow16(id, 0x50);
        set_flag(id, 0x56, 0x20, occupant(2, sx, sy) != 0);
        for (int32_t slot = 0; slot < 3; ++slot) {
            if (hall_memory.i32(src_base + 0xbau + 4u * static_cast<uint32_t>(slot)) == 0) continue;
            uint32_t item_base = 0x743940u + 0x780u * static_cast<uint32_t>(ci) + 640u * static_cast<uint32_t>(slot);
            int32_t item_id = make_item(hall_memory.i32(item_base), hall_memory.i32(item_base + 0x62u), Cell{0, 0}).value_or(0);
            entities.set_int32(id, 0xba + 4 * slot, item_id);
            set_flag(item_id, 0x56, 0x20, true);
        }
        entities.set_int16(id, 0x4e, sx); entities.set_int16(id, 0x50, sy);
        for (size_t off : {0x08u, 0x0cu, 0x18u, 0x1cu, 0x20u, 0x24u, 0x28u, 0x2cu, 0x30u, 0x34u, 0x38u, 0x3cu, 0x40u, 0x44u}) {
            entities.set_int32(id, off, 0);
        }
        for (int32_t k = 0; k < 4; ++k) {
            entities.set_int32(id, 0x1ee + 4 * k, shadow32(id, 0x1ee + 4 * k));
        }
        int32_t f56 = (entities.int32(id, 0x56) | static_cast<int32_t>(0x80000040u)) & ~0x230001;
        entities.set_int32(id, 0x56, f56);
        for (size_t off : {0x5au, 0x62u, 0x6au, 0x6eu, 0x7au, 0x7eu, 0x82u, 0x86u, 0x8au, 0x8eu, 0x92u, 0x96u,
                           0xb6u, 0xd6u, 0xdau, 0x13au, 0x13eu, 0x142u, 0x146u, 0x14au, 0x1feu, 0x202u, 0x206u}) {
            entities.set_int32(id, off, 0);
        }
        entities.set_int8(id, 0x17b, 0);
        entities.set_int32(id, 0x14e, entities.int32(id, 0x14e) & ~0x140);
        entities.set_int32(id, 0xca, entity_value(id));
        entities.set_int32(id, 0xe6, tables.executable.int32(0x4bc518 + 184 * entities.type(id)));
    }
}

void MovementWorld::cleanup_carry_markers_480240() {
    for (int32_t id = 1; id < 2048; ++id) {
        if (entities.category(id) != 2) continue;
        for (int32_t slot = 0; slot < 4; ++slot) {
            int32_t p = entities.int32(id, 0xba + 4 * slot);
            if (entities.int32(p, 0x4a) >= 0x5a) entities.set_int32(id, 0xba + 4 * slot, 0);
            if (entities.category(p) == 1 && entities.type(p) != 0x68) {
                entities.set_int32(id, 0x4a, entities.int32(p, 0x4a));
            }
        }
        if (entities.int32(id, 0x4a) >= 0x5a) entities.set_int32(id, 0x4a, 0);
    }
    std::array<uint8_t, EntityTable::kStride> zeros{};
    int32_t limit = std::min<int32_t>(2048, static_cast<int32_t>(entities.count()));
    for (int32_t id = 0; id < limit; ++id) {
        int32_t owner = entities.int32(id, 0x4a);
        if (owner >= 0x5a) {
            remove_occupant(id, entities.x(id), entities.y(id));
            entities.set_record(id, zeros);
        } else if (owner == 1) {
            set_flag(id, 0x56, static_cast<int32_t>(0x80000000u), true);
        }
    }
}

void MovementWorld::hall_reset_458f60() {
    auto set8h = [&](uint32_t a, int32_t v) { hall_memory.set8(a, static_cast<uint8_t>(v)); };
    auto set16h = [&](uint32_t a, int32_t v) { hall_memory.set16(a, static_cast<uint16_t>(v)); };
    auto set32h = [&](uint32_t a, int32_t v) { hall_memory.set32(a, static_cast<uint32_t>(v)); };
    for (uint32_t a : {0x749540u, 0x4c55acu, 0x749542u, 0x8b5430u, 0x4c55b4u, 0x4c55d4u, 0x76c200u,
                       0x4c55d0u, 0x4c55b8u, 0x4c55c0u, 0x4c55c4u, 0x4c55c8u, 0x4c55ccu}) set16h(a, 0);
    set16h(0x4c55bc, 1);
    for (uint32_t a : {0x4c5564u, 0x4c482cu, 0x4c47f8u, 0x4c47fcu}) set8h(a, 0);
    for (uint32_t a : {0x4c4830u, 0x4c4834u, 0x4c5570u, 0x4c5568u, 0x4c556cu, 0x4c557cu, 0x4c5574u, 0x4c5578u, 0x4c4680u}) set32h(a, 0);
    set32h(0x4c467c, 1); set32h(0x4c4684, 1);
    if (save_kind != 3) {
        hall_memory.zero(0x8b3430, 0x2000);
        if (hall_memory.u8(0x4c4820) == 0) hall_memory.zero(0x4c4700, 0x20);
        hall_memory.zero(0x76c210, 0x2000);
        set32h(0x4c5590, 0); set32h(0x4c5598, 0); set32h(0x4c55a0, 0);
    }
    set8h(0x4c55a8, 0);
    for (uint32_t a : {0x4c4800u, 0x4c4810u, 0x4c4814u, 0x4c4818u, 0x4c468cu, 0x4c4690u}) set32h(a, -1);
    for (uint32_t a : {0x4c4804u, 0x4c4808u, 0x4c480cu, 0x4c4688u, 0x4c4694u, 0x4c47d4u, 0x4c47dcu, 0x4c47e0u,
                       0x4c47a0u, 0x4c47a4u, 0x4c47a8u, 0x4c47acu, 0x4c47d8u}) set32h(a, 0);
    set8h(0x4c4698, 0);
    set32h(0x4c47a0, 1);
    for (uint32_t a : {0x4c46e0u, 0x4c4740u, 0x4c4760u, 0x4c4780u, 0x4c46a0u, 0x4c46c0u}) hall_memory.zero(a, 0x20);
    hall_memory.zero(0x4c47b0, 0x20);
}

void MovementWorld::load_next_level_4595c0(int32_t level, const std::vector<uint8_t>& levels) {
    HallLevelFile file(levels);
    auto fail = [&](int32_t site) { diagnostics.emplace_back(site, level); };
    auto count = file.u32();
    if (!count.has_value()) { fail(0x45960a); return; }
    if (*count < level) fail(0x459622);
    if (!file.seek(4LL * level, true)) { fail(0x459649); return; }
    auto entry = file.u32();
    if (!entry.has_value()) { fail(0x459649); return; }
    if (!file.seek(static_cast<int64_t>(*entry) + 0x220b, false) ||
        !file.block_47e2e0(hall_memory, 0x74f1e0, 6, WarMap::kSide * WarMap::kSide)) {
        fail(0x4596ac); return;
    }
    hall_memory.zero(0x76f630, 0x140000);
    int32_t things = file.u32().value_or(0);
    if (file.failed) fail(0x459735);
    if (things != 0) {
        int32_t guard_steps = 0;
        do {
            if (!file.block_47e2e0(hall_memory, 0x749550, 0x284, 1)) { fail(0x45975c); return; }
            int32_t slot = hall_memory.i32(0x7497d0);
            hall_memory.copy(0x749550, static_cast<uint32_t>(0x76f630 + 640 * slot), 640);
            guard_steps += 1;
            if (guard_steps > 0x10000) { fail(0x459784); return; }
        } while (hall_memory.i32(0x7495e6) != 0);
    }
    if (!file.seek(0, false)) { fail(0x4597be); return; }
    auto count2 = file.u32();
    if (!count2.has_value()) { fail(0x4597be); return; }
    if (*count2 < level + 1) fail(0x4597e0);
    if (!file.seek(4LL * (level + 1), true)) { fail(0x459807); return; }
    auto end = file.u32();
    if (!end.has_value()) { fail(0x459807); return; }
    if (!file.seek(static_cast<int64_t>(*end) - 0x97, false) ||
        !file.block_47e2e0(hall_memory, 0x743904, 4, 1)) {
        fail(0x45986a); return;
    }
    if (!file.seek(static_cast<int64_t>(*end) - 0x170, false)) { fail(0x4598bd); return; }
    if (auto b = file.read(1); b.has_value()) hall_memory.set8(0x4c47fc, (*b)[0]);
}

void MovementWorld::hall_hero_choices_45a600() {
    auto h8 = [&](uint32_t a) -> int32_t { return static_cast<int32_t>(hall_memory.u8(a)); };
    auto h32 = [&](uint32_t a) -> int32_t { return hall_memory.i32(a); };
    auto set8h = [&](uint32_t a, int32_t v) { hall_memory.set8(a, static_cast<uint8_t>(v)); };
    auto set32h = [&](uint32_t a, int32_t v) { hall_memory.set32(a, static_cast<uint32_t>(v)); };
    auto shadow32 = [&](int32_t id, int32_t off) -> int32_t {
        return hall_memory.i32(static_cast<uint32_t>(0x76f630 + 640 * id + off));
    };

    int32_t count = 0;
    switch (player_i32(local_player, 0x2a)) {
    case 1: set8h(0x4c5584, 0xc); count = 2; break;
    case 2: set8h(0x4c5584, 0x1f); count = 2; break;
    case 3: set8h(0x4c5584, 0x31); count = 3; break;
    case 4: set8h(0x4c5584, 0x42); count = 4; break;
    default: count = h32(0x4c47d8); break;
    }
    if (h8(0x4c4824) == 0x2a) {
        set32h(0x4c47d8, count);
        if (mission_branch_4b3040 == 0x2a) {
            set32h(0x4c47b0, static_cast<int32_t>(leader_type_4c5588));
            set32h(0x4c47d4, 1);
            return;
        }
    }
    set32h(0x4c47d8, count); set32h(0x4c47d4, count);
    int32_t id = shadow_occupant_45a8c0(1, hall_memory.i16(0x743904), hall_memory.i16(0x743906));
    if (id != 0) {
        int32_t type = shadow32(id, 0);
        if (is_hero_type_45a810(type, player_i32(local_player, 0x2a)) &&
            shadow32(id, 4) == 1 && shadow32(id, 0x4a) == local_player) {
            set32h(0x4c47b0, type); set32h(0x4c47d4, 1); set32h(0x4c47d0, id);
            return;
        }
    }
    int32_t n = h32(0x4c47d8), first = h8(0x4c5584);
    if (n > 0) {
        if (n > 0x10000) { diagnostics.emplace_back(0x45a752, n); return; }
        for (int32_t k = 0; k < n; ++k) set32h(0x4c47c0u + 4u * static_cast<uint32_t>(k), k + first);
    }
    for (int32_t slot = 0; slot < 2048; ++slot) {
        int32_t type = shadow32(slot, 0);
        int32_t left = h32(0x4c47d4);
        if (!is_hero_type_45a810(type, player_i32(local_player, 0x2a)) ||
            shadow32(slot, 4) != 1 || shadow32(slot, 0x4a) != local_player || left >= 4) continue;
        set32h(0x4c47d4, left - 1);
        set32h(0x4c47c0u + 4u * static_cast<uint32_t>(type - h8(0x4c5584)), 0);
    }
    uint32_t out = 0x4c47b0u;
    for (uint32_t a = 0x4c47c0u; a < 0x4c47d0u; a += 4u) {
        if (h32(a) != 0) { set32h(out, h32(a)); out += 4u; }
    }
}

int32_t MovementWorld::shadow_occupant_45a8c0(int32_t category, int32_t x, int32_t y) {
    if (x >= WarMap::kSide || y >= WarMap::kSide) return 0;
    auto shadow32 = [&](int32_t id, int32_t off) -> int32_t {
        return hall_memory.i32(static_cast<uint32_t>(0x76f630 + 640 * id + off));
    };
    auto shadow16 = [&](int32_t id, int32_t off) -> int32_t {
        return hall_memory.i16(static_cast<uint32_t>(0x76f630 + 640 * id + off));
    };
    int32_t cell = wrap_add(y << 7, x);
    int32_t id = static_cast<int32_t>(hall_memory.u16(static_cast<uint32_t>(0x74f1e0 + 6 * cell)));
    if (category == 11) {
        uint32_t c = static_cast<uint32_t>(0x76f630 + 640 * id + 4);
        int32_t cv = hall_memory.i32(c);
        if (cv != 0 && cv != 1) hall_memory.set32(c, 2);
    } else if (shadow32(id, 4) != 0) {
        int32_t steps = 0;
        while (shadow32(id, 4) != category) {
            id = shadow32(id, 0x1ee);
            if (shadow32(id, 4) == 0) break;
            steps += 1;
            if (steps > 0x10000) { diagnostics.emplace_back(0x45a921, id); return 0; }
        }
    }
    if (id == 0 || (shadow32(id, 0x56) & 0x20) != 0) return 0;
    int32_t ex = shadow16(id, 0x4e), ey = shadow16(id, 0x50);
    switch (shadow32(id, 4)) {
    case 1: case 7:
        if (tables.unit_class(shadow32(id, 0)) == 2) {
            return (x >= ex && ex + 2 > x && y >= ey && ey + 2 > y) ? id : 0;
        }
        return (ex == x && ey == y) ? id : 0;
    case 2: case 4: case 5:
        return (entities.int16(id, 0x4e) <= x && ex + 2 > x && entities.int16(id, 0x50) <= y && ey + 2 > y) ? id : 0;
    case 3: {
        auto size = tables.building_size(shadow32(id, 0));
        return (x >= ex && size.width + ex > x && y >= ey && size.height + ey > y) ? id : 0;
    }
    case 6: return id;
    default: return 0;
    }
}

void MovementWorld::carry_army_459170() {
    std::array<uint8_t, EntityTable::kStride> zeros{};
    int32_t limit = std::min<int32_t>(2048, static_cast<int32_t>(entities.count()));
    for (int32_t id = 1; id < limit; ++id) {
        int32_t mode = entities.int32(id, 0x13a);
        if (mode == 6 || mode == 7) {
            entities.set_record(id, zeros);
            paths.erase(id);
            entities.held_cell.erase(id);
        }
        int32_t local = local_player;
        if (save_kind == 3 || entities.category(id) != 1 || player_i32(local, 0x37e) == id ||
            entities.int32(id, 0x4a) != local || is_hero_type_45a810(entities.type(id), player_i32(local, 0x2a))) {
            continue;
        }
        int32_t type = entities.type(id);
        if (type <= 0xb || type >= 0x56 || (tables.executable.byte(0x4bc586 + 0xb8 * type) & 0x10) != 0) continue;
        if (type == 0x18) {
            int32_t vehicle = entities.int32(id, 0x1e8);
            for (int32_t s = 0; s < 3; ++s) {
                int32_t c = entities.int32(id, 0xba + 4 * s);
                if (c != 0) { entities.ensure_record(vehicle); entities.set_int32(vehicle, 0xba + 4 * s, c); }
            }
        } else {
            clear_timed_effects(id, true);
            int32_t n = wrap_add(hall_memory.i32(0x4c55a0), 1);
            hall_memory.set32(0x4c55a0, static_cast<uint32_t>(n));
            hall_memory.set32(static_cast<uint32_t>(0x8b342c + 4 * n), 1);
            hall_memory.set32(static_cast<uint32_t>(0x76c20c + 4 * n), static_cast<uint32_t>(id));
        }
        auto is_scroll = [&](int32_t s) -> bool {
            int32_t item = entities.int32(id, 0xba + 4 * s);
            if (item == 0 || entities.int32(item, 4) != 7) return false;
            int32_t kind = entities.int32(item, 8);
            return kind >= 0x13 && kind <= 0x1c;
        };
        bool cleared = false;
        if (is_scroll(0)) { cleared = true; entities.set_int32(id, 0xba, 0); }
        if (is_scroll(1)) { entities.set_int32(id, 0xbe, 0); cleared = true; }
        if (is_scroll(2)) { entities.set_int32(id, 0xc2, 0); }
        if (cleared) {
            for (int32_t s = 0; s < 3; ++s) {
                if (entities.int32(id, 0xba + 4 * s) == 0) {
                    entities.set_int32(id, 0xba + 4 * s, entities.int32(id, 0xbe + 4 * s));
                    entities.set_int32(id, 0xbe + 4 * s, 0);
                }
            }
        }
    }
    if (save_kind == 3) {
        hall_memory.copy(0x7671e0, 0x76e210, 0x1420); hall_memory.copy(0x7497e0, 0x768600, 0x3c00);
        hall_memory.copy(0x4c4720, 0x4c4700, 0x20); hall_memory.copy(0x747540, 0x8b3430, 0x2000);
        hall_memory.copy(0x8b1430, 0x76c210, 0x2000);
        hall_memory.set32(0x4c55a0, hall_memory.u32(0x4c55a4));
        hall_memory.set32(0x4c5590, 0); hall_memory.set32(0x4c5598, 0);
    } else if (save_kind == 1) {
        hall_memory.copy(0x7671e0, 0x76e210, 0x1420); hall_memory.copy(0x7497e0, 0x768600, 0x3c00);
    } else {
        hall_memory.copy(0x76e210, 0x7671e0, 0x1420); hall_memory.copy(0x768600, 0x7497e0, 0x3c00);
        hall_memory.copy(0x4c4700, 0x4c4720, 0x20); hall_memory.copy(0x8b3430, 0x747540, 0x2000);
        hall_memory.copy(0x76c210, 0x8b1430, 0x2000);
        hall_memory.set32(0x4c55a4, hall_memory.u32(0x4c55a0));
        hall_memory.set32(0x4c5594, 0); hall_memory.set32(0x4c559c, 0);
    }
    for (uint32_t k = 0; k < 8; ++k) {
        uint32_t a = 0x76e38au + 0x284u * k;
        if (hall_memory.u8(a) != 1) continue;
        hall_memory.set32(0x4c4700u + 4u * k, 1);
        hall_memory.set32(0x4c46a0u + 4u * k, hall_memory.u32(a + 0x106u));
        hall_memory.set8(a, 0);
    }
}

// ===== HallOfHeroesInput =====

void MovementWorld::copy_live_to_hall(int32_t id, uint32_t dst) {
    std::array<uint8_t, 640> raw{};
    const auto& bytes = entities.raw_bytes();
    int64_t base = 640LL * id;
    if (base >= 0 && static_cast<size_t>(base + 640) <= bytes.size()) {
        std::memcpy(raw.data(), bytes.data() + base, 640);
    }
    hall_memory.set_bytes(dst, raw);
}

void MovementWorld::hall_scroll_and_draw_45ea50() {
    if (hall_memory.u16(0x4c55c0) != 0) {
        int32_t pressed = hall_memory.i32(0x4c5560);
        if (pressed == 0xe) {
            if (hall_memory.u16(0x4c55bc) != 0) {
                int32_t cur = hall_memory.i32(0x4c5570);
                if (cur > 0) hall_memory.set32(0x4c5570, static_cast<uint32_t>(cur - 1));
            } else {
                int32_t cur = hall_memory.i32(0x4c557c);
                if (cur > 0) hall_memory.set32(0x4c557c, static_cast<uint32_t>(cur - 1));
            }
        } else if (pressed == 0xf) {
            if (hall_memory.u16(0x4c55bc) != 0) {
                int32_t cur = hall_memory.i32(0x4c5570), lim = hall_memory.i32(0x4c556c);
                if (cur <= lim || hall_memory.i32(0x4c5568) > 0x10) hall_memory.set32(0x4c5570, static_cast<uint32_t>(cur + 1));
            } else {
                int32_t cur = hall_memory.i32(0x4c557c);
                if (cur <= 0x65 && hall_memory.i32(0x4c5574) > 0x10) hall_memory.set32(0x4c557c, static_cast<uint32_t>(cur + 1));
            }
        }
    }
    hall_effects.push_back(HallEffect::render());
}

void MovementWorld::hall_update_dialog_hover_45eb10(int16_t cursor_x, int16_t cursor_y) {
    int32_t px = cursor_x, py = cursor_y;
    if (hall_memory.u16(0x4c55ac) != 0) {
        if (px >= 0xe2 && px <= 0x102 && py >= 0xfa && py <= 0x10e) hall_memory.set16(0x749540, 1);
        else if (px >= 0x137 && px <= 0x14f && py >= 0xfa && py <= 0x10e) hall_memory.set16(0x749540, 2);
        else hall_memory.set16(0x749540, 0);
    }
    if (hall_memory.u16(0x4c55b4) != 0) {
        if (px >= 0xe2 && px <= 0x102 && py >= 0xfa && py <= 0x10e) hall_memory.set16(0x749542, 1);
        else if (px >= 0x137 && px <= 0x14f && py >= 0xfa && py <= 0x10e) hall_memory.set16(0x749542, 2);
        else hall_memory.set16(0x749542, 0);
    }
    if (hall_memory.u16(0x4c55d4) != 0) {
        if (px >= 0xf6 && px <= 0x116 && py >= 0x10e && py <= 0x122) hall_memory.set16(0x8b5430, 1);
        else if (px >= 0x14b && px <= 0x163 && py >= 0x10e && py <= 0x122) hall_memory.set16(0x8b5430, 2);
        else hall_memory.set16(0x8b5430, 0);
    }
    if (hall_memory.u16(0x4c55d0) != 0) {
        if (px >= 0xf6 && px <= 0x116 && py >= 0x10e && py <= 0x122) hall_memory.set16(0x76c200, 1);
        else if (px >= 0x14b && px <= 0x163 && py >= 0x10e && py <= 0x122) hall_memory.set16(0x76c200, 2);
        else hall_memory.set16(0x76c200, 0);
    }
    if (hall_memory.i32(0x4c4828) != 0) {
        int32_t base = wrap_add(hall_memory.i32(0x4c4834), wrap_mul(12, hall_memory.i32(0x4c4830)));
        if (px >= 0x9b && px <= 0x1e0 && py >= base + 0x1e && py <= base + 0x2d) hall_memory.set8(0x4c482c, 1);
        else if (px >= 0x9b && px <= 0x1e0 && py >= base + 0x37 && py <= base + 0x41) hall_memory.set8(0x4c482c, 2);
        else hall_memory.set8(0x4c482c, 0);
    }
    hall_dirty_4dc798 = 1;
}

void MovementWorld::hall_tick_1401(uint32_t now, int16_t cursor_x, int16_t cursor_y) {
    uint8_t dirty = hall_dirty_4dc798;
    if (dirty == 0) {
        hall_scroll_and_draw_45ea50();
        dirty = 1;
    }
    hall_dirty_4dc798 = dirty;
    if (hall_frame_deadline_4c6154 <= now && dirty != 0) {
        uint32_t next_deadline = now + 0x3eu;
        hall_update_dialog_hover_45eb10(cursor_x, cursor_y);
        hall_effects.push_back(HallEffect::present());
        hall_dirty_4dc798 = 0;
        hall_frame_deadline_4c6154 = next_deadline;
    }
}

void MovementWorld::hall_select_hero_45ab90(int32_t slot) {
    int32_t already = hall_memory.i32(0x4c47a0u + 4u * static_cast<uint32_t>(slot));
    bool allowed = (already == 0 && hall_memory.i32(0x4c47d4) > slot) || slot == 0;
    if (!allowed) return;
    int32_t prev = hall_memory.i32(0x4c4694);
    hall_memory.set32(0x4c4694, static_cast<uint32_t>(slot));
    hall_memory.set32(0x4c47a0u + 4u * static_cast<uint32_t>(prev), 0);
    hall_memory.set32(0x4c47a0u + 4u * static_cast<uint32_t>(slot), 1);
    leader_type_4c5588 = hall_memory.u8(0x4c47b0u + 4u * static_cast<uint32_t>(slot));
}

void MovementWorld::hall_advance_army_forward() {
    int32_t cur = hall_memory.i32(0x4c5590);
    int32_t next_flag = hall_memory.i32(static_cast<uint32_t>(0x8b3434 + 4 * cur));
    cur = wrap_add(cur, 1);
    if (next_flag == 0) cur = wrap_add(cur, 1);
    hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
    if (cur > 0x7ff) cur = 0;
    hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
    for (int i = 0; i < 4096; ++i) {
        if (cur > 0x7ff) cur = 0;
        if (hall_memory.i32(static_cast<uint32_t>(0x8b3430 + 4 * cur)) == 1) {
            hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
            return;
        }
        cur = wrap_add(cur, 1);
    }
}

int32_t MovementWorld::hall_hit_and_drop_45b470(uint16_t x, uint16_t y, int32_t sfx_attenuation) {
    hall_memory.set16(0x4c55d4, 0);
    const Executable& exe = tables.executable;
    int32_t src_slot = hall_memory.i32(0x4c4808);
    int32_t offer_count = hall_memory.i32(0x4c47d4);
    for (int32_t idx = 0; idx < 35; ++idx) {
        int32_t rec = 0x4c4840 + 42 * idx;
        uint16_t x0 = static_cast<uint16_t>(exe.int16(rec + 0x18));
        uint16_t y0 = static_cast<uint16_t>(exe.int16(rec + 0x1a));
        uint16_t x1 = static_cast<uint16_t>(exe.int16(rec + 0x1c));
        uint16_t y1 = static_cast<uint16_t>(exe.int16(rec + 0x1e));
        if (y < y0 || y > y1 || x < x0 || x > x1) continue;
        int32_t m98 = static_cast<int8_t>(hall_memory.u8(0x4c4698));
        int32_t enable_off = ((mission_index == 0) ? 0x4c4840 : 0x4c4846) + 42 * idx + 2 * m98;
        if (exe.int16(enable_off) == 0) continue;
        int32_t cid = static_cast<uint16_t>(exe.int16(rec + 0x20));

        if (hall_memory.u16(0x4c55c4) != 0) {
            if (cid < 1 || cid > 8) {
                hall_memory.set8(0x4c47f8, 0);
            } else if (!hall_left_held_4c67c0) {
                int32_t slot = idx - 1;
                int32_t occ = hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * slot));
                if (occ == 0) {
                    int32_t a_idx = hall_memory.i32(0x4c5590);
                    int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x76c210 + 4 * a_idx));
                    hall_memory.set32(static_cast<uint32_t>(0x4c46a0 + 4 * slot), static_cast<uint32_t>(ent_id));
                    uint32_t vet_base = static_cast<uint32_t>(0x76e210 + 0x284 * slot);
                    copy_live_to_hall(ent_id, vet_base);
                    int32_t c0 = entities.int32(ent_id, 0xba), c1 = entities.int32(ent_id, 0xbe), c2 = entities.int32(ent_id, 0xc2);
                    uint32_t cargo_base = static_cast<uint32_t>(0x768600 + 0x780 * slot);
                    copy_live_to_hall(c0, cargo_base);
                    copy_live_to_hall(c1, cargo_base + 0x280u);
                    copy_live_to_hall(c2, cargo_base + 0x500u);
                    int32_t f14e = entities.int32(ent_id, 0x14e);
                    if ((f14e & 2) != 0) hall_memory.set32(vet_base + 0x14eu, hall_memory.u32(vet_base + 0x14eu) | 2u);
                    else if ((f14e & 1) != 0) hall_memory.set32(vet_base + 0x14eu, hall_memory.u32(vet_base + 0x14eu) | 1u);
                    else if ((f14e & 4) != 0) hall_memory.set32(vet_base + 0x14eu, hall_memory.u32(vet_base + 0x14eu) | 4u);
                    int32_t cur_a_idx = hall_memory.i32(0x4c5590);
                    int32_t cur_ent = hall_memory.i32(static_cast<uint32_t>(0x76c210 + 4 * cur_a_idx));
                    hall_memory.set32(static_cast<uint32_t>(0x4c4700 + 4 * slot), 1);
                    hall_memory.set32(vet_base + 0x280u, static_cast<uint32_t>(cur_ent));
                    hall_memory.set8(0x4c47f8, 1);
                    hall_memory.set32(static_cast<uint32_t>(0x8b3430 + 4 * cur_a_idx), 0);
                    int32_t rem = wrap_sub(hall_memory.i32(0x4c55a0), 1);
                    hall_memory.set32(0x4c55a0, static_cast<uint32_t>(rem));
                    if (rem > 0) hall_advance_army_forward();
                    else hall_effects.push_back(HallEffect::fill_rect(0x127, 0x95, 0x32, 0x32, 0));
                    hall_effects.push_back(HallEffect::sound(0x800203edu, sfx_attenuation));
                    src_slot = hall_memory.i32(0x4c4808);
                    offer_count = hall_memory.i32(0x4c47d4);
                } else if (occ == 1) {
                    hall_memory.set16(0x4c55d4, 1);
                    hall_memory.set32(0x4c4804, static_cast<uint32_t>(slot));
                }
            }
            hall_memory.set16(0x4c55c4, 0);
        }

        if (hall_memory.u16(0x4c55c8) != 0) {
            if (cid >= 0x16 && cid <= 0x1d && !hall_left_held_4c67c0) {
                int32_t dst = idx - 0x16;
                if (hall_memory.i32(static_cast<uint32_t>(0x4c4740 + 4 * dst)) == 0 &&
                    (static_cast<int32_t>(hall_memory.u8(0x4c47fc)) - 0x5a) > dst) {
                    int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x4c46a0 + 4 * src_slot));
                    hall_memory.set32(static_cast<uint32_t>(0x4c4740 + 4 * dst), 1);
                    hall_memory.set32(static_cast<uint32_t>(0x4c46c0 + 4 * dst), static_cast<uint32_t>(ent_id));
                    hall_memory.set32(static_cast<uint32_t>(0x4c4700 + 4 * src_slot), 0);
                    uint32_t src_vet = static_cast<uint32_t>(0x76e210 + 0x284 * src_slot);
                    hall_memory.set8(src_vet + 0x17au, 0);
                    uint32_t dst_dep = static_cast<uint32_t>(0x8af630 + 0x280 * dst);
                    hall_memory.copy(src_vet, dst_dep, 0x280);
                    int32_t s2 = hall_memory.i32(0x4c4808);
                    uint32_t src_cargo = static_cast<uint32_t>(0x768600 + 0x780 * s2);
                    uint32_t dst_cargo = static_cast<uint32_t>(0x743940 + 0x780 * dst);
                    hall_memory.copy(src_cargo, dst_cargo, 0x280);
                    hall_memory.copy(src_cargo + 0x280u, dst_cargo + 0x280u, 0x280);
                    hall_memory.copy(src_cargo + 0x500u, dst_cargo + 0x500u, 0x280);
                    int32_t f14e = hall_memory.i32(static_cast<uint32_t>(0x76e210 + 0x284 * s2 + 0x14e));
                    if ((f14e & 2) != 0) hall_memory.set32(dst_dep + 0x14eu, hall_memory.u32(dst_dep + 0x14eu) | 2u);
                    else if ((f14e & 1) != 0) hall_memory.set32(dst_dep + 0x14eu, hall_memory.u32(dst_dep + 0x14eu) | 1u);
                    else if ((f14e & 4) != 0) hall_memory.set32(dst_dep + 0x14eu, hall_memory.u32(dst_dep + 0x14eu) | 4u);
                    int32_t s3 = hall_memory.i32(0x4c4808);
                    hall_memory.zero(static_cast<uint32_t>(0x76e210 + 0x284 * s3), 0x284);
                    hall_memory.zero(static_cast<uint32_t>(0x768600 + 0x780 * s3), 0x780);
                    hall_memory.set32(0x4c4808, 0);
                    hall_effects.push_back(HallEffect::sound(0x800203edu, sfx_attenuation));
                    src_slot = hall_memory.i32(0x4c4808);
                    offer_count = hall_memory.i32(0x4c47d4);
                }
            }
            hall_memory.set16(0x4c55c8, 0);
        }

        if (hall_memory.u16(0x4c55cc) != 0) {
            if (cid >= 1 && cid <= 8 && !hall_left_held_4c67c0) {
                int32_t dst = idx - 1;
                if (hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * dst)) == 0) {
                    int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x4c46c0 + 4 * src_slot));
                    hall_memory.set32(static_cast<uint32_t>(0x4c4740 + 4 * src_slot), 0);
                    hall_memory.set32(static_cast<uint32_t>(0x4c46a0 + 4 * dst), static_cast<uint32_t>(ent_id));
                    hall_memory.set32(static_cast<uint32_t>(0x4c4700 + 4 * dst), 1);
                    uint32_t dst_vet = static_cast<uint32_t>(0x76e210 + 0x284 * dst);
                    hall_memory.set8(dst_vet + 0x17au, 1);
                    hall_memory.set32(dst_vet + 0x280u, static_cast<uint32_t>(dst));
                    uint32_t src_dep = static_cast<uint32_t>(0x8af630 + 0x280 * src_slot);
                    hall_memory.copy(src_dep, dst_vet, 0x280);
                    int32_t s2 = hall_memory.i32(0x4c4808);
                    uint32_t src_cargo = static_cast<uint32_t>(0x743940 + 0x780 * s2);
                    uint32_t dst_cargo = static_cast<uint32_t>(0x768600 + 0x780 * dst);
                    hall_memory.copy(src_cargo, dst_cargo, 0x280);
                    hall_memory.copy(src_cargo + 0x280u, dst_cargo + 0x280u, 0x280);
                    hall_memory.copy(src_cargo + 0x500u, dst_cargo + 0x500u, 0x280);
                    int32_t s3 = hall_memory.i32(0x4c4808);
                    hall_memory.zero(static_cast<uint32_t>(0x8af630 + 0x280 * s3), 0x280);
                    hall_memory.zero(static_cast<uint32_t>(0x743940 + 0x280 * s3), 0x780);
                    hall_memory.set32(0x4c4808, 0);
                    hall_effects.push_back(HallEffect::sound(0x800203edu, sfx_attenuation));
                    src_slot = hall_memory.i32(0x4c4808);
                    offer_count = hall_memory.i32(0x4c47d4);
                }
            }
            hall_memory.set16(0x4c55cc, 0);
        }

        if (hall_right_held_4c67c4) {
            if (cid >= 1 && cid <= 8 && hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * (idx - 1))) == 0) continue;
            if (cid >= 0x16 && cid <= 0x1d) {
                int32_t slot = idx - 0x16;
                if (hall_memory.i32(static_cast<uint32_t>(0x4c4740 + 4 * slot)) == 0 &&
                    (static_cast<int32_t>(hall_memory.u8(0x4c47fc)) - 0x5a) > slot) continue;
            }
        }
        if (offer_count == 1 && cid >= 0x13 && cid <= 0x15) continue;
        if (offer_count == 2 && cid >= 0x14 && cid <= 0x15) continue;
        if (offer_count == 3 && cid == 0x15) continue;
        if ((hall_memory.i32(0x4c4684) == 2 || hall_memory.i32(0x4c55a0) < 1) && (cid == 0xa || cid == 0xb)) continue;
        if (hall_memory.u8(0x4c4698) == 2 && hall_memory.i32(0x4c5574) <= 0x10 && (cid == 0xe || cid == 0xf)) continue;
        return cid;
    }
    return -1;
}

int32_t MovementWorld::hall_l_button_down_45f770(uint16_t x, uint16_t y, int32_t sfx_attenuation) {
    if (hall_memory.u16(0x4c55ac) != 0 || hall_memory.u16(0x4c55b0) != 0 || hall_memory.u16(0x4c55b4) != 0 ||
        hall_memory.u16(0x4c55d4) != 0 || hall_memory.u16(0x4c55d0) != 0 || hall_memory.u8(0x4c5564) != 0) {
        return 0;
    }
    int32_t hit = hall_hit_and_drop_45b470(x, y, sfx_attenuation);
    hall_memory.set16(0x4c55c0, (hit == 0xe || hit == 0xf) ? 1 : 0);

    if ((hit == 0xa || hit == 0xb) && hall_memory.i32(0x4c55a0) > 0) {
        if (hit == 0xa) {
            int32_t cur = hall_memory.i32(0x4c5590);
            int32_t prev_flag = hall_memory.i32(static_cast<uint32_t>(0x8b342c + 4 * cur));
            cur = wrap_sub(cur, 1);
            if (prev_flag == 0) cur = wrap_sub(cur, 1);
            hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
            if (cur < 0) cur = 0x7ff;
            hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
            for (int i = 0; i < 4096; ++i) {
                if (cur < 0) cur = 0x7ff;
                if (hall_memory.i32(static_cast<uint32_t>(0x8b3430 + 4 * cur)) == 1) {
                    hall_memory.set32(0x4c5590, static_cast<uint32_t>(cur));
                    break;
                }
                cur = wrap_sub(cur, 1);
            }
        } else {
            hall_advance_army_forward();
        }
    }

    if (hit >= 0x12 && hit <= 0x15) {
        hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
        hall_select_hero_45ab90(hit - 0x12);
        hit = hall_memory.i32(0x4c5560);
        hall_memory.set8(0x4c55a8, 1);
    } else {
        hall_memory.set8(0x4c55a8, 0);
    }

    int32_t phase = hall_memory.i32(0x4c4684);
    if (hit == 0x1e && phase == 1) {
        hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
        if (hall_memory.i32(0x4c55a0) > 0) {
            hall_memory.set16(0x4c55c4, 1);
            hall_memory.set32(0x4c480c, 1);
            possession_marker = 0x1b;
            hall_memory.set16(0x4c55c8, 0); hall_memory.set16(0x4c55cc, 0);
            hall_effects.push_back(HallEffect::update_cursor());
            hit = hall_memory.i32(0x4c5560); phase = hall_memory.i32(0x4c4684);
        }
    }
    if (hit >= 1 && hit <= 8 && phase == 2) {
        hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
        if (hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * (hit - 1))) != 0) {
            hall_memory.set16(0x4c55c8, 1);
            possession_marker = 0x1b;
            hall_memory.set16(0x4c55c4, 0); hall_memory.set16(0x4c55cc, 0);
            hall_effects.push_back(HallEffect::update_cursor());
            hit = hall_memory.i32(0x4c5560); phase = hall_memory.i32(0x4c4684);
        }
        hall_memory.set32(0x4c4814, 0);
        hall_memory.set32(0x4c4808, static_cast<uint32_t>(hit - 1));
    }
    if (hit >= 0x16 && hit <= 0x1d && phase == 2) {
        hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
        if (hall_memory.i32(static_cast<uint32_t>(0x4c4740 + 4 * (hit - 0x16))) != 0) {
            hall_memory.set16(0x4c55cc, 1);
            possession_marker = 0x1b;
            hall_memory.set16(0x4c55c8, 0); hall_memory.set16(0x4c55c4, 0);
            hall_effects.push_back(HallEffect::update_cursor());
            hit = hall_memory.i32(0x4c5560); phase = hall_memory.i32(0x4c4684);
            if (hit != -1) {
                uint32_t snd = static_cast<uint32_t>(tables.executable.int32(0x4c4866 + 42 * hit));
                if (snd != 0) {
                    hall_effects.push_back(HallEffect::sound(snd, sfx_attenuation));
                    hit = hall_memory.i32(0x4c5560); phase = hall_memory.i32(0x4c4684);
                }
            }
        }
        hall_memory.set32(0x4c4814, 0);
        hall_memory.set32(0x4c4808, static_cast<uint32_t>(hit - 0x16));
    }

    bool skip_sound = (hit >= 0x16 && hit <= 0x1d) ||
                      (hit == 0x1e && !(hall_memory.i32(0x4c55a0) > 0 && phase == 1)) ||
                      (hit >= 1 && hit <= 8 && hall_memory.i32(static_cast<uint32_t>(0x4c4700 + 4 * (hit - 1))) == 0) ||
                      hit == -1;
    if (!skip_sound) {
        hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
        uint32_t snd = static_cast<uint32_t>(tables.executable.int32(0x4c4866 + 42 * hit));
        if (snd != 0) {
            hall_effects.push_back(HallEffect::sound(snd, sfx_attenuation));
            hit = hall_memory.i32(0x4c5560);
        }
    }

    hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
    if (hit == 0x1f) {
        hall_memory.set8(0x4c5564, 1);
        hall_effects.push_back(HallEffect::fill_rect(0x11b, 0x5c, 0x48, 0x10, 0));
    }
    if (hall_memory.u8(0x4c4698) == 2) hall_memory.set32(0x4c5580, 2);
    return 1;
}

int32_t MovementWorld::hall_l_button_up_45ee10(uint16_t x, uint16_t y, const std::vector<uint8_t>& levels, int32_t sfx_attenuation) {
    hall_memory.set16(0x4c55c0, 0);
    hall_memory.set8(0x4c55a8, 0);
    hall_memory.set32(0x4c480c, 0);
    possession_marker = 2;
    hall_effects.push_back(HallEffect::update_cursor());

    if (hall_memory.u16(0x4c55ac) != 0) {
        uint16_t hover = hall_memory.u16(0x749540);
        if (hover == 1) {
            if (hall_memory.i32(0x4c4684) == 2) {
                if (leader_type_4c5588 == 0) leader_type_4c5588 = hall_memory.u8(0x4c5584);
                hall_effects.push_back(HallEffect::palette(0x80010002u));
                hall_memory.set32(0x4c6d40, 4);
                hall_effects.push_back(HallEffect::hide_cursor());
                hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
                hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
                hall_effects.push_back(HallEffect::show_cursor());
                hall_effects.push_back(HallEffect::reset_hud());
                hall_dirty_4dc798 = 1;
                hall_memory.set8(0x4c4698, static_cast<uint8_t>(hall_memory.u8(0x4c4698) + 1u));
                for (uint32_t k = 0; k < 8; ++k) {
                    if (hall_memory.i32(0x4c4700u + 4u * k) == 1) hall_memory.set8(0x76e210u + 0x284u * k + 0x17au, 1);
                }
                hall_reset_458f60();
                hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
                hall_effects.push_back(HallEffect::transition(0x476b40));
                dword_4c6d3c = 5;
            } else {
                hall_memory.set16(0x4c55ac, 0);
                hall_memory.set32(0x4c4684, 2);
                hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
                hall_memory.set16(0x749540, 0);
                hall_effects.push_back(HallEffect::sound(0x800203eeu, sfx_attenuation));
            }
        } else if (hover == 2) {
            hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
            hall_memory.set16(0x4c55ac, 0); hall_memory.set16(0x749540, 0);
        }
        return 1;
    }

    if (hall_memory.u16(0x4c55b0) != 0) { hall_memory.set16(0x4c55b0, 0); return 1; }

    if (hall_memory.i32(0x4c4828) != 0) {
        uint8_t choice = hall_memory.u8(0x4c482c);
        uint8_t level = hall_memory.u8(0x4c4824);
        if (choice == 1) {
            if (level == 8 || level == 19 || level == 20 || level == 30 || level == 39) mission_index = wrap_add(mission_index, 1);
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_memory.set8(0x4c482c, 0); hall_memory.set32(0x4c4828, 0);
        } else if (choice == 2) {
            if (level == 20) mission_index = wrap_add(mission_index, 2);
            else if (level == 27 || level == 34) mission_index = wrap_add(mission_index, 1);
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_memory.set8(0x4c482c, 0); hall_memory.set32(0x4c4828, 0);
        }
        hall_memory.set32(0x4c6d40, static_cast<uint32_t>(dword_4c6d3c));
        hall_memory.set8(0x4c5584, 0);
        hall_memory.set32(0x4c47d0, 0);
        hall_memory.set8(0x4c4820, 1);
        dword_4c6d3c = 4;
        hall_memory.zero(0x4c4780, 0x20); hall_memory.zero(0x8af630, 0x1400); hall_memory.zero(0x743940, 0x3c00);
        uint8_t fresh = hall_memory.u8(0x4c4838);
        if (mission_index == 0 || fresh != 0) {
            if (save_kind != 3) { hall_memory.zero(0x76e210, 0x1420); hall_memory.zero(0x768600, 0x3c00); }
            if (fresh != 0) hall_memory.set8(0x4c4838, 0);
        }
        hall_reset_458f60();
        int32_t next = wrap_sub(campaign_death_script(player_i32(1, 0x2a), mission_index), 1);
        load_next_level_4595c0(next, levels);
        hall_hero_choices_45a600();
        save_hero_roster_45afe0();
        carry_army_459170();
        leader_type_4c5588 = 0;
        hall_memory.set8(0x4c4820, 0);
        return 1;
    }

    if (hall_memory.u16(0x4c55b4) != 0) {
        uint16_t hover = hall_memory.u16(0x749542);
        if (hover == 1) {
            hall_effects.push_back(HallEffect::hide_cursor());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::close_app());
        } else if (hover == 2) {
            hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
            hall_memory.set16(0x4c55b4, 0); hall_memory.set16(0x749542, 0);
        }
        return 1;
    }

    if (hall_memory.u16(0x4c55d4) != 0) {
        uint16_t hover = hall_memory.u16(0x8b5430);
        if (hover == 1) {
            int32_t a_idx = hall_memory.i32(0x4c5590);
            int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x76c210 + 4 * a_idx));
            int32_t slot = hall_memory.i32(0x4c4804);
            uint32_t vet_base = static_cast<uint32_t>(0x76e210 + 0x284 * slot);
            copy_live_to_hall(ent_id, vet_base);
            int32_t c0 = entities.int32(ent_id, 0xba), c1 = entities.int32(ent_id, 0xbe), c2 = entities.int32(ent_id, 0xc2);
            uint32_t cargo_base = static_cast<uint32_t>(0x768600 + 0x780 * slot);
            copy_live_to_hall(c0, cargo_base);
            copy_live_to_hall(c1, cargo_base + 0x280u);
            copy_live_to_hall(c2, cargo_base + 0x500u);
            hall_memory.set32(static_cast<uint32_t>(0x4c46a0 + 4 * slot), static_cast<uint32_t>(ent_id));
            hall_memory.set32(static_cast<uint32_t>(0x4c4700 + 4 * slot), 1);
            hall_memory.set16(0x4c55d4, 0);
            hall_memory.set32(vet_base + 0x280u, static_cast<uint32_t>(a_idx));
            hall_memory.set16(0x8b5430, 0);
            hall_memory.set8(vet_base + 0x17au, 0);
            hall_memory.set32(static_cast<uint32_t>(0x8b3430 + 4 * a_idx), 0);
            hall_memory.set8(0x4c47f8, 1);
            int32_t rem = wrap_sub(hall_memory.i32(0x4c55a0), 1);
            hall_memory.set32(0x4c55a0, static_cast<uint32_t>(rem));
            if (rem > 0) hall_advance_army_forward();
            hall_effects.push_back(HallEffect::sound(0x800203edu, sfx_attenuation));
        } else if (hover == 2) {
            hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
            hall_memory.set16(0x4c55d4, 0); hall_memory.set8(0x4c47f8, 0); hall_memory.set16(0x8b5430, 0);
        }
        return 1;
    }

    if (hall_memory.u16(0x4c55d0) != 0) {
        uint16_t hover = hall_memory.u16(0x76c200);
        if (hover == 1) {
            hall_memory.set32(0x4c6d40, 4);
            hall_effects.push_back(HallEffect::reset_hud());
            hall_dirty_4dc798 = 0;
            hall_memory.set8(0x4c4698, static_cast<uint8_t>(hall_memory.u8(0x4c4698) - 1u));
            hall_reset_458f60();
            hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
            hall_effects.push_back(HallEffect::hide_cursor());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::fill_rect(0, 0, 0x280, 0x1e0, 0)); hall_effects.push_back(HallEffect::present());
            hall_effects.push_back(HallEffect::transition(0x424f00));
            dword_4c6d3c = 1;
            hall_effects.push_back(HallEffect::palette(0x80010002u));
            hall_effects.push_back(HallEffect::show_cursor());
        } else if (hover == 2) {
            hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
            hall_memory.set16(0x4c55d0, 0); hall_memory.set16(0x76c200, 0);
        }
        return 1;
    }

    (void)hall_hit_and_drop_45b470(x, y, sfx_attenuation);
    int32_t pressed = hall_memory.i32(0x4c5560);
    if (pressed >= 1 && pressed <= 8) {
        hall_memory.set32(0x4c4814, 1);
        hall_memory.set16(0x4c55d4, 0);
    } else if (pressed == 0x20) {
        if (hall_memory.u8(0x4c4698) == 0) hall_effects.push_back(HallEffect::load_game_dialog());
    } else if (pressed == 0x21) {
        if (hall_memory.u8(0x4c4698) == 0) hall_effects.push_back(HallEffect::save_game_dialog());
    }
    if (hall_memory.u8(0x4c4698) == 2) hall_memory.set32(0x4c5580, 2);
    hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1));
    return 1;
}

int32_t MovementWorld::hall_r_button_down_45fb90(uint16_t x, uint16_t y) {
    hall_memory.set8(0x4c5564, 0);
    int32_t hit = hall_hit_and_drop_45b470(x, y);
    if (hit >= 1 && hit <= 8) hall_memory.set32(0x4c4810, static_cast<uint32_t>(hit - 1));
    else if (hit >= 0x16 && hit <= 0x1d) hall_memory.set32(0x4c4818, static_cast<uint32_t>(hit - 0x16));
    else if (hit == 0x1e) { hall_memory.set32(0x4c4810, static_cast<uint32_t>(-1)); hall_memory.set32(0x4c4818, static_cast<uint32_t>(-1)); }
    else if (hit != 0x1f) { hit = 0; hall_memory.set32(0x4c4810, static_cast<uint32_t>(-1)); hall_memory.set32(0x4c4818, static_cast<uint32_t>(-1)); }
    if (hit != 0) hall_memory.set32(0x4c5560, static_cast<uint32_t>(hit));
    if (hall_memory.u16(0x4c55b4) != 0) { hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1)); hall_memory.set16(0x4c55b4, 0); hall_memory.set16(0x749542, 0); }
    if (hall_memory.u16(0x4c55ac) != 0) { hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1)); hall_memory.set16(0x4c55ac, 0); hall_memory.set16(0x749540, 0); }
    if (hall_memory.u16(0x4c55d4) != 0) { hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1)); hall_memory.set16(0x4c55d4, 0); hall_memory.set16(0x8b5430, 0); }
    if (hall_memory.u16(0x4c55d0) != 0) { hall_memory.set32(0x4c5560, static_cast<uint32_t>(-1)); hall_memory.set16(0x4c55d0, 0); hall_memory.set16(0x76c200, 0); }
    return 1;
}

int32_t MovementWorld::hall_r_button_up_45fb70() {
    hall_memory.set32(0x4c4800, static_cast<uint32_t>(-1));
    hall_memory.set32(0x4c4810, static_cast<uint32_t>(-1));
    hall_memory.set32(0x4c4818, static_cast<uint32_t>(-1));
    return 1;
}

void MovementWorld::hall_rename_backspace_45fcc0() {
    if (hall_right_held_4c67c4 || hall_memory.u8(0x4c5564) == 0) return;
    int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x76c210 + 4 * hall_memory.i32(0x4c5590)));
    if (entities.int8(ent_id, 0x152) == 0) return;
    int32_t len = 0;
    while (len < 40 && entities.int8(ent_id, 0x152 + len) != 0) len += 1;
    if (len > 0) entities.set_int8(ent_id, 0x152 + len - 1, 0);
}

void MovementWorld::hall_rename_char_45fd10(
    uint8_t ch, const std::function<int32_t(uint8_t)>& char_width,
    const std::function<int32_t(const std::vector<uint8_t>&)>& string_width) {
    if (hall_right_held_4c67c4 || hall_memory.u8(0x4c5564) == 0) return;
    int32_t ent_id = hall_memory.i32(static_cast<uint32_t>(0x76c210 + 4 * hall_memory.i32(0x4c5590)));
    if (ent_id < 0 || ent_id > 0x800) { diagnostics.emplace_back(0x45fd52, ent_id); return; }
    std::vector<uint8_t> name;
    while (name.size() < 40) {
        uint8_t b = static_cast<uint8_t>(entities.int8(ent_id, 0x152 + name.size()));
        if (b == 0) break;
        name.push_back(b);
    }
    if (name.size() >= 0x27) return;
    if (wrap_add(char_width(ch), string_width(name)) >= 0x42) return;
    entities.set_int8(ent_id, 0x152 + name.size(), static_cast<int8_t>(ch));
    entities.set_int8(ent_id, 0x152 + name.size() + 1, 0);
    entities.set_int32(ent_id, 0x13a, 0x3e7);
}

int32_t MovementWorld::hall_key_down_45fdf0(
    int32_t vk, bool shift,
    const std::function<int32_t(uint8_t)>& char_width,
    const std::function<int32_t(const std::vector<uint8_t>&)>& string_width) {
    if (vk == 0x08) { hall_rename_backspace_45fcc0(); return 1; }
    if (vk == 0x0d) { if (hall_memory.u8(0x4c5564) != 0) hall_memory.set8(0x4c5564, 0); return 1; }
    if (vk == 0x78) { hall_effects.push_back(HallEffect::screenshot()); return 1; }
    uint8_t ch = key_character(vk, shift);
    bool is_alnum = (ch >= 0x30 && ch <= 0x39) || (ch >= 0x41 && ch <= 0x5a) || (ch >= 0x61 && ch <= 0x7a);
    bool is_space = (ch == 0x20) || (ch >= 0x09 && ch <= 0x0d);
    if (is_alnum || is_space) hall_rename_char_45fd10(ch, char_width, string_width);
    return 1;
}

void MovementWorld::hall_teardown_1403() {
    if (save_kind != 1 && save_kind != 3) {
        hall_memory.zero(0x7671e0, 0x1420); hall_memory.copy(0x76e210, 0x7671e0, 0x1420);
        hall_memory.zero(0x7497e0, 0x3c00); hall_memory.copy(0x768600, 0x7497e0, 0x3c00);
    }
    dialog_4c5e68 = 1;
    hall_effects.push_back(HallEffect::reset_hud());
}

} // namespace ww2
