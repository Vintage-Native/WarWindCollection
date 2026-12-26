#include "world.hpp"

#include <algorithm>

namespace ww2 {

// ===== MapTriggers =====

int32_t MovementWorld::trigger_callback(int32_t a) {
    switch (a) {
    case 1: return 2;
    case 2: return 3;
    case 3: return 4;
    case 6: return 9;
    case 7: return 0xb;
    default: return 0;
    }
}

void MovementWorld::compile_triggers(const std::vector<uint8_t>& records) {
    teams.assign(50, std::nullopt);
    if (records.size() < 200u * 0x732u || records[0] == 0) return;
    auto byte_at = [&](size_t o) -> int32_t { return static_cast<int32_t>(records[o]); };
    auto dword_at = [&](size_t o) -> int32_t { return read_i32_le(records.data() + o); };
    auto word_at = [&](size_t o) -> int16_t { return read_i16_le(records.data() + o); };

    size_t r = 0;
    while (r < 0x59f10u) {
        std::vector<int32_t> members;
        int32_t k = 0;
        while (k < 150 && dword_at(r + 0x4da + static_cast<size_t>(4 * k)) != 0) {
            members.insert(members.begin(), dword_at(r + 0x4da + static_cast<size_t>(4 * k)));
            k += 1;
        }
        std::vector<ScriptValue> action;
        switch (byte_at(r + 0x4d2)) {
        case 1: {
            int32_t flag = byte_at(r + 0x4d3);
            action = {
                ScriptValue::make_op(flag == 1 ? 1 : 2),
                ScriptValue::make_int(word_at(r + 0x4d4)),
                ScriptValue::make_int(word_at(r + 0x4d6)),
                ScriptValue::make_int(flag)
            };
            break;
        }
        case 2: action = {ScriptValue::make_op(2)}; break;
        case 3: action = {ScriptValue::make_op(3)}; break;
        case 4: break;
        case 5: action = {ScriptValue::make_op(5)}; break;
        case 6: {
            int32_t b = byte_at(r + 0x4d8);
            action = {ScriptValue::make_op(4), ScriptValue::make_int(8), ScriptValue::make_int((b == 1 || b == 3) ? 2 : 1)};
            break;
        }
        case 7: action = {ScriptValue::make_op(8), ScriptValue::make_int(byte_at(r + 0x4d9))}; break;
        default: diagnostics.push_back({0x4bc328, static_cast<int32_t>(r / 0x732)}); break;
        }

        int32_t c = byte_at(r);
        std::vector<ScriptValue> condition;
        switch (c) {
        case 1: {
            int32_t category = byte_at(r + 1);
            int32_t t = dword_at(r + 4);
            std::optional<int32_t> any_val;
            switch (category) {
            case 1: case 2: any_val = 0x68; break;
            case 3: any_val = 0x2d; break;
            case 6: any_val = 0; break;
            case 7: any_val = 0x10; break;
            default: break;
            }
            int32_t type = (any_val && t == *any_val) ? 0xff : (any_val ? t : 0xff);
            condition = {
                ScriptValue::make_int(category),
                ScriptValue::make_int(byte_at(r + 2)),
                ScriptValue::make_int(byte_at(r + 3)),
                ScriptValue::make_int(type)
            };
            break;
        }
        case 3:
            if (dword_at(r + 8) != 0) {
                std::vector<int32_t> list;
                size_t j = 0;
                while (dword_at(r + 8 + 4 * j) != 0) {
                    list.insert(list.begin(), dword_at(r + 8 + 4 * j));
                    j += 1;
                }
                condition = {ScriptValue::make_entities(std::move(list))};
            }
            break;
        case 4: case 8: break;
        case 5:
            condition = {ScriptValue::make_int(dword_at(r + 0x260)), ScriptValue::make_int(dword_at(r + 0x264))};
            break;
        case 7:
            condition = {
                ScriptValue::make_int(byte_at(r + 0x4c0)),
                ScriptValue::make_cell(static_cast<int16_t>(dword_at(r + 0x4c1)), static_cast<int16_t>(dword_at(r + 0x4c5))),
                ScriptValue::make_cell(static_cast<int16_t>(dword_at(r + 0x4c9)), static_cast<int16_t>(dword_at(r + 0x4cd)))
            };
            break;
        case 9:
            condition = {ScriptValue::make_int(byte_at(r + 0x4d1))};
            break;
        case 2: case 6:
            unported_calls.push_back({c == 2 ? 0x423b70 : 0x423c70, static_cast<int32_t>(r / 0x732)});
            break;
        default:
            diagnostics.push_back({0x4bc300, static_cast<int32_t>(r / 0x732)});
            break;
        }
        std::vector<ScriptValue> payload = std::move(condition);
        payload.insert(payload.end(), action.begin(), action.end());
        allocate_team(c == 9 ? 0xb : c, trigger_callback(byte_at(r + 0x4d2)),
                      std::move(payload), std::move(members), 1, 1);
        r += 0x732;
        if (r >= records.size() || byte_at(r) == 0) break;
    }
}

void MovementWorld::allocate_team(int32_t condition, int32_t action, std::vector<ScriptValue> payload,
                                  std::vector<int32_t> members, uint8_t one_shot, int32_t deferred) {
    if (members.empty()) return;
    int32_t slot = 50;
    for (int32_t i = 0; i < 50; ++i) {
        if (!teams[static_cast<size_t>(i)].has_value()) {
            slot = i;
            teams[static_cast<size_t>(i)] = ScriptTeam{condition, action, std::move(payload), members, one_shot, deferred};
            break;
        }
    }
    if (slot == 50) diagnostics.push_back({0x422960, 0});
    for (int32_t m : members) {
        auto& list = entity_teams[m];
        list.insert(list.begin(), slot);
        entities.set_int32(m, 0xa6, action);
        unit_callback_payloads.erase(m);
        set_flag(m, 0x56, 0x400, false);
    }
}

void MovementWorld::trigger_tick() {
    for (int32_t slot = 0; slot < 50; ++slot) {
        if (!teams[static_cast<size_t>(slot)].has_value()) continue;
        if (!evaluate_trigger_condition(slot)) continue;
        if (!teams[static_cast<size_t>(slot)].has_value()) continue;
        ScriptTeam team = *teams[static_cast<size_t>(slot)];
        if (!team.members.empty()) {
            if (team.deferred == 0) {
                int32_t first = team.members.front();
                run_script_callback(first, team.action);
                set_flag(first, 0x56, 0x400, false);
                entities.set_int32(first, 0xa6, 0);
                unit_callback_payloads.erase(first);
                entities.set_int32(first, 0xaa, 0);
                if (team.one_shot != 0) unlink_team_slot(slot, first);
            } else {
                for (int32_t m : team.members) {
                    set_flag(m, 0x56, 0x400, true);
                    entities.set_int32(m, 0xa6, team.action);
                    if (team.one_shot != 0) unlink_team_slot(slot, m);
                }
            }
        }
        if (team.one_shot != 0) teams[static_cast<size_t>(slot)].reset();
    }
}

void MovementWorld::unlink_team_slot(int32_t slot, int32_t e) {
    auto it = entity_teams.find(e);
    if (it == entity_teams.end()) return;
    auto& list = it->second;
    auto pos = std::find(list.begin(), list.end(), slot);
    if (pos == list.end()) return;
    list.erase(pos);
    if (list.empty()) entity_teams.erase(it);
}

std::optional<int32_t> MovementWorld::op_node(const std::vector<ScriptValue>& payload, size_t index) {
    if (index < payload.size() && payload[index].kind == 2) return payload[index].int_val;
    return std::nullopt;
}

void MovementWorld::distribute_tail(ScriptTeam& team, size_t index) {
    auto op = op_node(team.payload, index);
    if (!op) { diagnostics.push_back({0x4bc280, -1}); return; }
    std::vector<ScriptValue> tail(team.payload.begin() + static_cast<ptrdiff_t>(index + 1), team.payload.end());
    distribute(*op, tail, team.members, team.deferred);
    team.payload.resize(index + 1);
    team.payload.insert(team.payload.end(), tail.begin(), tail.end());
}

bool MovementWorld::evaluate_trigger_condition(int32_t slot) {
    ScriptTeam team = *teams[static_cast<size_t>(slot)];
    bool result = false;
    switch (team.condition) {
    case 1: result = count_condition(team); break;
    case 3: result = engage_condition(team); break;
    case 5: result = countdown_condition(team); break;
    case 7: result = area_condition(team); break;
    case 2: case 4: case 6: case 8: case 9: case 0xa: case 0xb:
        unported_calls.push_back({0x4bc240, team.condition});
        result = false;
        break;
    default:
        diagnostics.push_back({0x4bc240, team.condition});
        result = false;
        break;
    }
    if (teams[static_cast<size_t>(slot)].has_value()) {
        teams[static_cast<size_t>(slot)]->payload = std::move(team.payload);
    }
    return result;
}

bool MovementWorld::count_condition(ScriptTeam& team) {
    const auto& p = team.payload;
    if (p.size() < 5 || !p[0].integer() || !p[1].integer() || !p[2].integer() || !p[3].integer()) {
        diagnostics.push_back({0x421410, 0});
        return false;
    }
    auto op = op_node(p, 4);
    if (!op) { diagnostics.push_back({0x421410, 0}); return false; }
    int32_t category = *p[0].integer(), owner = *p[1].integer(), count = *p[2].integer(), type = *p[3].integer();
    int32_t n = 0, e = live_entity_head;
    while (e != 0) {
        int32_t c = entities.category(e);
        if (c == category && entities.int32(e, 0x4a) == owner &&
            (type == 0xff || entities.type(e) == type) &&
            (category != 3 || entities.int32(e, 0xca) > 0) && category != 1) {
            int32_t m = entities.mode(e);
            if (m != 6 && m != 7) {
                if (wrap_sub(n, count) == -1) {
                    if (*op == 1) {
                        std::vector<ScriptValue> local = {ScriptValue::make_int(entities.x(e)), ScriptValue::make_int(entities.y(e))};
                        distribute(1, local, team.members, team.deferred);
                    } else {
                        distribute_tail(team, 4);
                    }
                    return true;
                }
                n = wrap_add(n, 1);
            }
        }
        e = entities.int32(e, 0x96);
    }
    return false;
}

bool MovementWorld::engage_condition(ScriptTeam& team) {
    int32_t engaged = 0;
    for (int32_t m : team.members) {
        if (entities.mode(m) == 1) {
            int32_t t = entities.int32(m, 0xb6);
            if (t != 0) { engaged = t; break; }
        }
    }
    if (team.payload.empty()) { diagnostics.push_back({0x4216a9, 0}); return false; }
    const auto& head = team.payload.front();
    size_t op_index = 0;
    int32_t damaged = 0;
    if (head.kind != 2) {
        op_index = 1;
        if (engaged == 0 && head.kind == 1) {
            for (int32_t w : head.entities_val) {
                if (damaged != 0) break;
                switch (entities.category(w)) {
                case 3: {
                    int32_t maximum = tables.executable.int32(0x4ca5cc + 110 * entities.type(w));
                    if (maximum != entities.int32(w, 0xca)) damaged = w;
                    break;
                }
                case 6:
                    if (entities.type(w) == 0x1d && entities.int32(w, 0x62) != 0x3c) damaged = w;
                    break;
                default: break;
                }
            }
        } else if (engaged == 0) {
            diagnostics.push_back({0x4216c7, head.kind});
            return false;
        }
    }
    if (engaged == 0 && damaged == 0) return false;
    auto op = op_node(team.payload, op_index);
    if (!op) { diagnostics.push_back({0x421740, 0}); return false; }
    std::vector<ScriptValue> local(team.payload.begin() + static_cast<ptrdiff_t>(op_index + 1), team.payload.end());
    if (damaged != 0) {
        int32_t e = live_entity_head & 0xffff;
        while (e != 0) {
            if (entities.int32(e, 0xb6) == damaged) { engaged = e; break; }
            e = entities.int32(e, 0x96) & 0xffff;
        }
    }
    if (engaged == 0) return false;
    local.insert(local.begin(), ScriptValue::make_cell(static_cast<int16_t>(entities.x(engaged)),
                                                       static_cast<int16_t>(entities.y(engaged))));
    distribute(*op, local, team.members, team.deferred);
    return true;
}

bool MovementWorld::countdown_condition(ScriptTeam& team) {
    if (team.payload.size() < 3 || !team.payload[0].integer() || !team.payload[1].integer()) {
        diagnostics.push_back({0x421870, 0});
        return false;
    }
    int32_t counter = *team.payload[0].integer();
    int32_t reload = *team.payload[1].integer();
    if (counter != 0) {
        team.payload[0] = ScriptValue::make_int(wrap_sub(counter, 1));
        return false;
    }
    distribute_tail(team, 2);
    team.payload[0] = ScriptValue::make_int(reload);
    return true;
}

bool MovementWorld::area_condition(ScriptTeam& team) {
    if (team.payload.size() < 4 || !team.payload[0].integer() ||
        team.payload[1].kind != 4 || team.payload[2].kind != 4) {
        diagnostics.push_back({0x421970, 0});
        return false;
    }
    auto op = op_node(team.payload, 3);
    if (!op) { diagnostics.push_back({0x421970, 0}); return false; }
    int32_t side = *team.payload[0].integer();
    int32_t x1 = team.payload[1].cell_x, y1 = team.payload[1].cell_y;
    int32_t x2 = team.payload[2].cell_x, y2 = team.payload[2].cell_y;
    auto fire = [&](int32_t unit, int32_t x, int32_t y) {
        if (team.payload.size() > 4) {
            distribute_tail(team, 3);
        } else {
            std::vector<ScriptValue> local = {ScriptValue::make_int(unit), ScriptValue::make_int(x), ScriptValue::make_int(y)};
            distribute(*op, local, team.members, team.deferred);
        }
    };
    auto hit = [&](int32_t x, int32_t y) -> int32_t {
        int32_t u = occupant(0xb, x, y);
        return (u != 0 && entities.int32(u, 0x4a) == side) ? u : 0;
    };
    for (int32_t x = x1; x <= x2; ++x) {
        if (int32_t u = hit(x, y1)) { fire(u, x, y1); return true; }
        if (int32_t u = hit(x, y2)) { fire(u, x, y2); return true; }
    }
    for (int32_t y = y1 + 1; y <= y2 - 1; ++y) {
        if (int32_t u = hit(x1, y)) { fire(u, x1, y); return true; }
        if (int32_t u = hit(x2, y)) { fire(u, x2, y); return true; }
    }
    return false;
}

void MovementWorld::distribute(int32_t op, std::vector<ScriptValue>& args, const std::vector<int32_t>& members, int32_t deferred) {
    std::vector<ScriptValue> copy;
    switch (op) {
    case 1:
        if (args.empty()) { diagnostics.push_back({0x420b1d, 0}); return; }
        args.push_back(ScriptValue::make_int(1));
        copy = args;
        break;
    case 2: case 5: case 7: case 8: copy = args; break;
    case 3: break;
    case 4: {
        size_t i = 0;
        while (i < args.size() && args[i].kind != 0) ++i;
        copy.assign(args.begin() + static_cast<ptrdiff_t>(i), args.end());
        break;
    }
    case 6: unported_calls.push_back({0x420d60, 0}); return;
    default: diagnostics.push_back({0x4bc280, op}); return;
    }
    size_t n = (deferred != 0) ? members.size() : std::min<size_t>(1, members.size());
    for (size_t i = 0; i < n; ++i) {
        if (copy.empty()) unit_callback_payloads.erase(members[i]);
        else unit_callback_payloads[members[i]] = copy;
    }
}

// ===== ScriptCallbacks =====

bool MovementWorld::run_unit_callback(int32_t e) {
    int32_t index = entities.int32(e, 0xa6);
    if (index != 0) {
        run_script_callback(e, index);
        int32_t m = entities.mode(e);
        if (m == 6 || m == 7) return true;
    }
    entities.set_int32(e, 0x56, entities.flags(e) & ~0x400);
    entities.set_int32(e, 0xa6, 0);
    entities.set_int32(e, 0xaa, 0);
    unit_callback_payloads.erase(e);
    return false;
}

void MovementWorld::run_script_callback(int32_t e, int32_t index) {
    std::vector<ScriptValue> payload;
    if (auto it = unit_callback_payloads.find(e); it != unit_callback_payloads.end()) payload = it->second;
    switch (index) {
    case 0: case 5: case 6: return;
    case 1: {
        if (payload.size() < 5 || payload[0].kind != 1 || !payload[1].integer() ||
            !payload[2].integer() || !payload[3].integer() || !payload[4].integer()) {
            unported_calls.push_back({0x421f10, e});
            return;
        }
        std::vector<int32_t> rev(payload[0].entities_val.rbegin(), payload[0].entities_val.rend());
        std::vector<ScriptValue> rest(payload.begin() + 5, payload.end());
        allocate_team(*payload[1].integer(), *payload[2].integer(), std::move(rest), std::move(rev),
                      static_cast<uint8_t>(*payload[3].integer()),
                      static_cast<int32_t>(static_cast<uint8_t>(*payload[4].integer())));
        break;
    }
    case 2: scripted_click(e, payload); break;
    case 3: {
        if (payload.empty() || !payload[0].integer()) { unported_calls.push_back({0x422210, e}); return; }
        int32_t m = entities.mode(e);
        if (m != 6 && m != 7) {
            entities.set_int32(e, 0xb6, *payload[0].integer());
            set_order_mode(e, 8);
        }
        break;
    }
    case 4:
        post(e, 0xe5, rand() & 7, 5, false);
        if (shared_unit_lists.find(e) == shared_unit_lists.end()) {
            if (entities.int32(e, 0xae) != 0) diagnostics.push_back({0x422286, e});
            else shared_unit_lists[e] = {e};
        }
        break;
    case 8: {
        if (payload.empty()) return;
        if (!payload[0].integer()) { unported_calls.push_back({0x422400, e}); return; }
        if (*payload[0].integer() != e) return;
        int32_t x = entities.x(e), y = entities.y(e);
        remove_occupant(e, x, y);
        if (tables.unit_class(entities.type(e)) == 2) {
            remove_occupant(e, x + 1, y);
            remove_occupant(e, x, y + 1);
            remove_occupant(e, x + 1, y + 1);
        }
        set_flag(e, 0x56, 0x20, true);
        kill_unit(e, false);
        remove_entity(e);
        break;
    }
    case 9: {
        size_t i = 0;
        while (i < payload.size() && payload[i].kind != 0) ++i;
        if (i + 1 >= payload.size() || !payload[i].integer() || !payload[i + 1].integer()) {
            unported_calls.push_back({0x4224d0, e});
            return;
        }
        apply_bits(e, 0x14e, *payload[i].integer(), *payload[i + 1].integer());
        int32_t f = entities.int32(e, 0x14e);
        bool b10 = (f & 0x10) != 0, b08 = (f & 0x08) != 0;
        set_flag(e, 0x14e, 0x20, b10 && b08);
        entities.set_int16(e, 0x1ec, b10 ? (b08 ? 3 : 1) : (b08 ? 2 : 0));
        break;
    }
    case 11: {
        if (payload.empty() || !payload[0].integer()) { unported_calls.push_back({0x4225c0, e}); return; }
        int32_t order = *payload[0].integer();
        entities.set_int32(e, 0x17e, order);
        if (order == 3 && session_mode == 0) {
            entities.set_int32(e, 0x182, local_player);
            int32_t leader = players.int32(local_player, 0x37e);
            int32_t packed = entities.y(leader) * 128 + entities.x(leader);
            int32_t owner = entities.int32(e, 0x4a);
            if (owner >= 0 && owner < static_cast<int32_t>(ai_target_03.size()) &&
                local_player >= 0 && local_player < static_cast<int32_t>(ai_target_03[static_cast<size_t>(owner)].size())) {
                ai_target_03[static_cast<size_t>(owner)][static_cast<size_t>(local_player)] = packed;
            }
        }
        break;
    }
    default:
        unported_calls.push_back({0x4bc2c0, e});
        break;
    }
}

void MovementWorld::scripted_click(int32_t e, const std::vector<ScriptValue>& payload) {
    if (payload.empty()) { unported_calls.push_back({0x421f80, e}); return; }
    int32_t x = 0, y = 0;
    size_t flag_index = 0;
    if (payload[0].kind == 0) {
        if (payload.size() < 3 || !payload[0].integer() || !payload[1].integer()) {
            unported_calls.push_back({0x421f80, e});
            return;
        }
        x = *payload[0].integer();
        y = *payload[1].integer();
        flag_index = 2;
    } else {
        if (payload.size() < 2 || payload[0].kind != 4) {
            unported_calls.push_back({0x421f80, e});
            return;
        }
        x = payload[0].cell_x;
        y = payload[0].cell_y;
        flag_index = 1;
    }
    if (!payload[flag_index].integer()) { unported_calls.push_back({0x421f80, e}); return; }
    int32_t flag = *payload[flag_index].integer();
    int32_t sx = static_cast<int16_t>(wrap_add(wrap_mul(x - camera_cell.x, 24), 0x25));
    int32_t sy = static_cast<int16_t>(wrap_add(wrap_mul(y - camera_cell.y, 24), 0x14));
    if (x < 0 || x >= width || y < 0 || y >= height || flag == 3 || flag == 4 || flag == 0xa || flag == 0xc) {
        unported_calls.push_back({0x421f80, e});
        return;
    }
    int32_t hit = 0;
    if (flag == 0 || flag == 1 || flag == 5) {
        auto h = script_screen_hit(sx, sy);
        if (!h) { unported_calls.push_back({0x421f80, e}); return; }
        hit = *h;
    }
    std::vector<int32_t> saved;
    int32_t s = selection.head;
    while (s != 0) {
        int32_t next = entities.int32(s, 0x86);
        saved.insert(saved.begin(), s);
        deselect(s);
        s = next;
    }
    select_add(e, false, false, entities.int32(e, 0x4a));
    selection.head = e;
    entities.set_int32(e, 0x82, 0);
    entities.set_int32(e, 0x86, 0);
    if (flag == 0) {
        std::optional<std::vector<int32_t>> old_list;
        if (auto it = shared_unit_lists.find(e); it != shared_unit_lists.end()) old_list = it->second;
        if (!old_list && entities.int32(e, 0xae) != 0) diagnostics.push_back({0x422038, e});
        if (entities.category(e) == 1 && (entities.type(e) == 7 || entities.type(e) == 6)) {
            entities.set_int32(0, 0x14e, entities.int32(0, 0x14e) & ~0x200);
            entities.set_int32(0, 8, 0);
        }
        ground_click_core(x, y, hit);
        if (old_list) {
            if (old_list->size() > 1) {
                for (int32_t m : *old_list) {
                    if (m == e) continue;
                    auto it = shared_unit_lists.find(m);
                    if (it == shared_unit_lists.end()) { diagnostics.push_back({0x420f00, m}); continue; }
                    auto pos = std::find(it->second.begin(), it->second.end(), e);
                    if (pos == it->second.end()) { diagnostics.push_back({0x420f00, m}); continue; }
                    it->second.erase(pos);
                    if (it->second.empty()) shared_unit_lists.erase(it);
                }
            }
            shared_unit_lists.erase(e);
        }
    } else {
        targeted_order(Cell(x, y), flag, sx, sy, hit, shift_key_state);
    }
    set_flag(e, 0x14e, 0x80, true);
    deselect(e);
    selection.head = saved.empty() ? 0 : saved.front();
    for (int32_t id : saved) select_add(id, false, false, local_player);
}

std::optional<int32_t> MovementWorld::script_screen_hit(int32_t sx, int32_t sy) const {
    if (sx < 8 || sy < 25) return 0;
    if (!hit_frame_available) return std::nullopt;
    return sprite_hits.hit(sx, sy, camera_cell, entities, occupants);
}

} // namespace ww2
