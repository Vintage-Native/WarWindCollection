#pragma once
#include "core/world.hpp"
#include <map>
#include <deque>
#include <limits>
#include <memory>

namespace ww2 {
// Enhanced-only order state; original entity fields and update handlers are unchanged.
class EnhancedOrders {
    struct Travel { Cell goal; int32_t type; int32_t target = 0; };
    std::map<int32_t, Travel> travel;
    enum class Kind { Context, AttackMove, Pickup, AttackGround, GroupMove };
    struct Formation { std::vector<int32_t> members; };
    struct Command { Cell goal; int target; Kind kind; std::shared_ptr<const Formation> formation{}; };
    std::map<int32_t, Command> pickups;
    struct Drop { Cell goal; int slot; int item; };
    std::map<int32_t, Drop> drops;
    struct Context { int mode; int target; Cell goal; };
    std::map<int32_t, std::deque<Command>> queued;
    std::map<int32_t, Context> contexts;
    bool busy(const MovementWorld& w, int id) const {
        auto p = w.paths.find(id);
        return w.entities.mode(id) != 0 || (p != w.paths.end() && !p->second.empty()) ||
            (w.entities.int32(id, 0x14e) & 0x2000) != 0;
    }
    static bool can_move(const MovementWorld& w, int unit) {
        const auto& entities = w.entities;
        const int category = entities.category(unit), mode = entities.mode(unit);
        return (category == 1 || category == 2) && entities.int32(unit, 0x4a) == w.local_player &&
            entities.int32(unit, 0xca) > 0 && mode != 6 && mode != 7 && (entities.flags(unit) & 0x20) == 0;
    }
    static bool can_carry(const MovementWorld& w, int unit) {
        const auto& entities = w.entities;
        const int mode = entities.mode(unit);
        if (entities.category(unit) != 1 || entities.int32(unit, 0x4a) != w.local_player ||
            entities.int32(unit, 0xca) <= 0 || mode == 6 || mode == 7 || mode == 0xad ||
            mode == 0xae || mode == 0xaf || (entities.flags(unit) & 0x300020) != 0 ||
            (entities.int32(unit, 0x14e) & 0x40200) != 0) return false;
        for (int slot = 0; slot < w.cargo_slot_count(unit); ++slot)
            if (!entities.int32(unit, 0xba + 4 * slot)) return true;
        return false;
    }
    static bool resource_at(const MovementWorld& w, int item, Cell cell) {
        const auto& entities = w.entities;
        if (entities.category(item) != 7 || (entities.flags(item) & 0x40000020) != 0 ||
            entities.x(item) != cell.x || entities.y(item) != cell.y) return false;
        const int type = entities.type(item);
        return type == 0 || type == 9 || type == 14 || type == 15;
    }
    void start_pickup(MovementWorld& w, int unit, const Command& command) {
        if (!can_carry(w, unit) || !resource_at(w, command.target, command.goal)) return;
        w.order_move(unit, command.goal);
        pickups[unit] = command;
    }
    void start_ground_attack(MovementWorld& w, int unit, Cell goal) {
        if (!can_attack_ground(w, unit)) return;
        w.post(unit, 1, 0, goal.index());
        contexts[unit] = {w.entities.mode(unit), w.entities.int32(unit, 0xb6), goal};
    }
    void cancel_unit(int unit) {
        travel.erase(unit);
        queued.erase(unit);
        contexts.erase(unit);
        pickups.erase(unit);
        drops.erase(unit);
    }
    static bool can_drop_at(MovementWorld& w, int unit, Cell goal) {
        if (!goal.in_bounds() || goal.x >= w.width || goal.y >= w.height || !w.passable(unit, goal.x, goal.y)) return false;
        const int occupant = w.occupants[static_cast<size_t>(goal.index())];
        return occupant == 0 || (occupant == unit && w.entities.next_occupant(unit, goal.x, goal.y) == 0);
    }
    static bool carries(const MovementWorld& w, int unit, const Drop& drop) {
        return can_move(w, unit) && w.entities.category(unit) == 1 &&
            drop.slot >= 0 && drop.slot < w.cargo_slot_count(unit) && w.entities.category(drop.item) == 7 &&
            w.entities.int32(unit, 0xba + 4 * drop.slot) == drop.item;
    }
    static void place_drop(MovementWorld& w, int unit, const Drop& drop) {
        w.place_cargo(unit, 0xba + 4 * drop.slot, drop.goal);
        if (w.entities.type(drop.item) == 10) w.update_unload_counter(unit);
        w.notify_cargo_unloaded(unit);
        w.recalculate_carrier_stats(unit);
        w.selection.refresh_flags |= 4;
    }
    void single_context(MovementWorld& w, int id, const Command& c) {
        auto selection = w.selection;
        int next = w.entities.int32(id, 0x86), prev = w.entities.int32(id, 0x82);
        w.entities.set_int32(id, 0x86, 0); w.entities.set_int32(id, 0x82, 0);
        w.selection.head = w.selection.portrait = id;
        w.selection.count = 1;
        int target = c.target;
        if (target && (w.entities.int32(target, 0xca) <= 0 || w.entities.mode(target) == 6 || w.entities.mode(target) == 7)) target = 0;
        w.ground_order(c.goal, w.local_player, target);
        contexts[id] = {w.entities.mode(id), w.entities.int32(id, 0xb6), c.goal};
        int refresh = w.selection.refresh_flags;
        w.selection = selection; w.selection.refresh_flags |= refresh;
        w.entities.set_int32(id, 0x86, next); w.entities.set_int32(id, 0x82, prev);
    }
    void enqueue(MovementWorld& w, int id, Command c) {
        if (!travel.contains(id) && !pickups.contains(id) && !drops.contains(id) && !contexts.contains(id) && busy(w, id))
            contexts[id] = {w.entities.mode(id), w.entities.int32(id, 0xb6), Cell(w.entities.int32(id, 0x62) % 128, w.entities.int32(id, 0x62) / 128)};
        queued[id].push_back(c);
    }
    bool issue_context(MovementWorld& w, Cell goal, int hit, bool formation) {
        const bool saved = w.formation_modifier;
        w.formation_modifier = formation || saved;
        const bool issued = w.selection.head && w.ground_order(goal, w.local_player, hit);
        w.formation_modifier = saved;
        if (issued) for (int unit : w.selected_entities())
            if (w.entities.int32(unit, 0x4a) == w.local_player)
                contexts[unit] = {w.entities.mode(unit), w.entities.int32(unit, 0xb6), goal};
        return issued;
    }
    void start_queued_formation(MovementWorld& w, Command command) {
        std::vector<int32_t> members;
        for (int unit : command.formation->members) {
            const auto it = queued.find(unit);
            if (it == queued.end() || !can_move(w, unit)) continue;
            const auto& queue = it->second;
            if (std::none_of(queue.begin(), queue.end(), [&](const Command& order) {
                return order.formation == command.formation;
            })) continue;
            if (queue.front().formation != command.formation || travel.contains(unit) ||
                pickups.contains(unit) || drops.contains(unit) || contexts.contains(unit)) return;
            members.push_back(unit);
        }
        if (members.empty()) return;

        // Earlier orders may finish after the player has selected a different group.
        const auto selection = w.selection;
        std::vector<std::pair<int, int>> selection_links;
        for (size_t i = 0; i < members.size(); ++i) {
            const int unit = members[i];
            queued.at(unit).pop_front();
            selection_links.emplace_back(w.entities.int32(unit, 0x82), w.entities.int32(unit, 0x86));
            w.entities.set_int32(unit, 0x82, i == 0 ? 0 : members[i - 1]);
            w.entities.set_int32(unit, 0x86, i + 1 == members.size() ? 0 : members[i + 1]);
        }
        w.selection.head = members.front();
        w.selection.portrait = members.size() == 1 ? members.front() : 0x801;
        w.selection.count = static_cast<int32_t>(members.size());
        issue_context(w, command.goal, 0, true);
        const int refresh = w.selection.refresh_flags;
        w.selection = selection;
        w.selection.refresh_flags |= refresh;
        for (size_t i = 0; i < members.size(); ++i) {
            w.entities.set_int32(members[i], 0x82, selection_links[i].first);
            w.entities.set_int32(members[i], 0x86, selection_links[i].second);
        }
    }
public:
    void clear() { travel.clear(); queued.clear(); contexts.clear(); pickups.clear(); drops.clear(); }
    void cancel_selected(const MovementWorld& w) {
        for (int id : w.selected_entities()) cancel_unit(id);
    }
    static bool can_attack_ground(const MovementWorld& w, int unit) {
        const auto& entities = w.entities;
        const int category = entities.category(unit);
        const int mode = entities.mode(unit);
        if ((category != 1 && category != 2) || entities.int32(unit, 0x4a) != w.local_player ||
            entities.int32(unit, 0xca) <= 0 || mode == 6 || mode == 7 ||
            (entities.flags(unit) & 0x20) || (entities.int32(unit, 0x14e) & 0x40200)) return false;
        // Blast projectiles, close-range blast, and line attacks can damage a tile without an entity target.
        switch (w.weapon_class(unit)) {
        case 3: case 4: case 5: case 8: case 12: return true;
        default: return false;
        }
    }
    void attack_ground(MovementWorld& w, Cell goal, bool append) {
        if (goal.x < 0 || goal.y < 0 || goal.x >= w.width || goal.y >= w.height) return;
        for (int unit : w.selected_entities()) {
            if (!can_attack_ground(w, unit)) continue;
            if (append) enqueue(w, unit, {goal, 0, Kind::AttackGround});
            else {
                cancel_unit(unit);
                start_ground_attack(w, unit, goal);
            }
        }
    }
    // Returns true when the click was on a visible loose resource, even if no
    // selected carrier can take it. That keeps the rest of the group in place.
    bool pickup_resource(MovementWorld& w, Cell cell, int hit, bool append) {
        const int item = hit ? hit : w.occupant(7, cell.x, cell.y);
        const Cell goal{w.entities.x(item), w.entities.y(item)};
        if (!resource_at(w, item, goal) || w.sight_hidden(goal.x / 2, goal.y / 2)) return false;

        int nearest = 0;
        int best_distance = std::numeric_limits<int>::max();
        for (int unit : w.selected_entities()) {
            if (!can_carry(w, unit)) continue;
            const int x = w.entities.x(unit), y = w.entities.y(unit);
            const int dx = x - goal.x, dy = y - goal.y;
            const int distance = dx * dx + dy * dy;
            if (distance >= best_distance) continue;
            if (distance && (!w.can_reach(x, y, goal.x, goal.y) || !w.passable(unit, goal.x, goal.y)))
                continue;
            nearest = unit;
            best_distance = distance;
        }
        if (nearest) {
            const Command command{goal, item, Kind::Pickup};
            if (append) enqueue(w, nearest, command);
            else {
                cancel_unit(nearest);
                start_pickup(w, nearest, command);
            }
        }
        return true;
    }
    int pending_drop_item(int unit) const {
        const auto it = drops.find(unit);
        return it == drops.end() ? 0 : it->second.item;
    }
    bool drop_inventory_item(MovementWorld& w, int unit, int slot, int item, Cell goal) {
        const Drop drop{goal, slot, item};
        if (!carries(w, unit, drop) || !can_drop_at(w, unit, goal)) return false;
        const Cell origin{w.entities.x(unit), w.entities.y(unit)};
        if (!(origin == goal) && !w.can_reach(origin.x, origin.y, goal.x, goal.y)) return false;
        cancel_unit(unit);
        if (origin == goal && !busy(w, unit) && (w.entities.flags(unit) & 2) == 0) place_drop(w, unit, drop);
        else {
            w.order_move(unit, goal);
            drops[unit] = drop;
        }
        return true;
    }
    bool attack_move(MovementWorld& w, Cell goal, bool append = false) {
        if (goal.x < 0 || goal.y < 0 || goal.x >= w.width || goal.y >= w.height) return false;
        bool issued = false;
        for (int id : w.selected_entities()) {
            int cat = w.entities.category(id), mode = w.entities.mode(id);
            if ((cat != 1 && cat != 2) || w.entities.int32(id, 0x4a) != w.local_player ||
                mode == 6 || mode == 7 || w.entities.int32(id, 0xca) <= 0 ||
                (w.entities.int32(id, 0x14e) & 0x40200) != 0) continue;
            if (append) { enqueue(w, id, {goal, 0, Kind::AttackMove}); issued = true; continue; }
            cancel_unit(id);
            w.post(id, 0, 0, goal.index());
            travel[id] = {goal, w.entities.type(id), 0};
            issued = true;
        }
        return issued;
    }
    bool context(MovementWorld& w, Cell cell, int hit, bool append, bool formation = false) {
        if (!append) {
            cancel_selected(w);
            return issue_context(w, cell, hit, formation);
        }
        if (formation) {
            auto members = w.selected_entities();
            std::erase_if(members, [&](int unit) { return !can_move(w, unit); });
            if (members.empty()) return false;
            const auto group = std::make_shared<Formation>(Formation{std::move(members)});
            for (int unit : group->members) enqueue(w, unit, {cell, 0, Kind::GroupMove, group});
            return true;
        }
        bool issued = false;
        for (int id : w.selected_entities()) {
            int cat = w.entities.category(id);
            if ((cat == 1 || cat == 2) && w.entities.int32(id, 0x4a) == w.local_player) {
                enqueue(w, id, {cell, hit, Kind::Context}); issued = true;
            }
        }
        return issued;
    }
    size_t pending(int id) const { auto it = queued.find(id); return it == queued.end() ? 0 : it->second.size(); }
    void tick(MovementWorld& w) {
        for (auto it = travel.begin(); it != travel.end();) {
            int id = it->first;
            auto& order = it->second;
            auto& t = w.entities;
            int mode = t.mode(id);
            if (t.type(id) != order.type || t.int32(id, 0x4a) != w.local_player ||
                t.int32(id, 0xca) <= 0 || mode == 6 || mode == 7 || (mode != 0 && mode != 1) ||
                (t.int32(id, 0x14e) & 0x40200) != 0) { it = travel.erase(it); continue; }
            if (order.target) {
                if (mode == 1 && t.int32(id, 0xb6) == order.target && w.can_engage(id, order.target, true)) {
                    ++it; continue;
                }
                order.target = 0;
                w.post(id, 0, 0, order.goal.index());
            }
            int target = w.auto_engage_target(id).value_or(0);
            if (target) {
                order.target = target;
                w.post(id, 1, target, Cell(t.x(target), t.y(target)).index());
            } else if ((t.x(id) == order.goal.x && t.y(id) == order.goal.y) || !busy(w, id)) {
                it = travel.erase(it); continue;
            }
            ++it;
        }
        for (auto it = pickups.begin(); it != pickups.end();) {
            const int unit = it->first;
            const auto& order = it->second;
            const auto& entities = w.entities;
            if (!can_carry(w, unit) || !resource_at(w, order.target, order.goal) ||
                entities.mode(unit) != 0) {
                it = pickups.erase(it);
            } else if (entities.x(unit) == order.goal.x && entities.y(unit) == order.goal.y) {
                w.pick_up_item(unit, order.target);
                it = pickups.erase(it);
            } else if (!busy(w, unit) && (entities.flags(unit) & 2) == 0) {
                it = pickups.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = drops.begin(); it != drops.end();) {
            const auto& [unit, drop] = *it;
            const auto& entities = w.entities;
            if (!carries(w, unit, drop) || entities.mode(unit) != 0 || entities.int32(unit, 0x62) != drop.goal.index()) {
                it = drops.erase(it);
            } else if (!busy(w, unit) && (entities.flags(unit) & 2) == 0) {
                // A still-moving carrier automatically picks up items underfoot.
                if (Cell{entities.x(unit), entities.y(unit)} == drop.goal && can_drop_at(w, unit, drop.goal))
                    place_drop(w, unit, drop);
                it = drops.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = contexts.begin(); it != contexts.end();) {
            int id = it->first;
            const auto& c = it->second;
            bool dead_target = c.target && (w.entities.mode(c.target) == 6 || w.entities.mode(c.target) == 7 || w.entities.int32(c.target, 0xca) <= 0);
            if (!busy(w, id) || (c.mode == 1 && dead_target)) it = contexts.erase(it);
            else ++it;
        }
        for (auto it = queued.begin(); it != queued.end();) {
            int id = it->first;
            if (w.entities.int32(id, 0x4a) != w.local_player || w.entities.int32(id, 0xca) <= 0 ||
                w.entities.mode(id) == 6 || w.entities.mode(id) == 7) {
                contexts.erase(id); it = queued.erase(it); continue;
            }
            if (!travel.contains(id) && !pickups.contains(id) && !drops.contains(id) && !contexts.contains(id) && !it->second.empty()) {
                auto c = it->second.front();
                if (c.kind == Kind::GroupMove) {
                    if (can_move(w, id)) start_queued_formation(w, std::move(c));
                    else it->second.pop_front();
                    if (it->second.empty()) it = queued.erase(it); else ++it;
                    continue;
                }
                it->second.pop_front();
                if (c.kind == Kind::AttackMove) {
                    w.post(id, 0, 0, c.goal.index());
                    travel[id] = {c.goal, w.entities.type(id), 0};
                } else if (c.kind == Kind::Pickup) start_pickup(w, id, c);
                else if (c.kind == Kind::AttackGround) start_ground_attack(w, id, c.goal);
                else single_context(w, id, c);
            }
            if (it->second.empty()) it = queued.erase(it); else ++it;
        }
    }
};
} // namespace ww2
