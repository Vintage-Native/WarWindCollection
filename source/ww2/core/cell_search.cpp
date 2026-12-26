#include "core/world.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace ww2 {

namespace {

struct SearchNode {
    Cell cell;
    int32_t cost = 0x0fffffff;
    SearchNode* next = nullptr;
    SearchNode* prev = nullptr;
    explicit SearchNode(Cell c) : cell(c) {}
};

struct SearchSegment {
    SearchNode* head_a = nullptr;
    SearchNode* tail_a = nullptr;
    SearchNode* head_b = nullptr;
    SearchNode* tail_b = nullptr;
    SearchSegment* next = nullptr;
};

struct NodePool {
    std::vector<std::unique_ptr<SearchNode>> nodes;
    std::vector<std::unique_ptr<SearchSegment>> segs;

    SearchNode* make_node(Cell c) {
        nodes.push_back(std::make_unique<SearchNode>(c));
        return nodes.back().get();
    }
    SearchSegment* make_seg(SearchNode* ha, SearchNode* ta, SearchNode* hb, SearchNode* tb) {
        segs.push_back(std::make_unique<SearchSegment>(SearchSegment{ha, ta, hb, tb, nullptr}));
        return segs.back().get();
    }
};

void link_nodes(SearchNode* a, SearchNode* b, int32_t cost) {
    int32_t old = b->cost;
    a->next = b;
    b->prev = a;
    b->cost = wrap_add(a->cost, cost);
    int32_t delta = wrap_sub(b->cost, old);
    for (SearchNode* n = b->next; n; n = n->next) n->cost = wrap_add(n->cost, delta);
}

std::pair<SearchNode*, SearchNode*> copy_list(NodePool& pool, SearchNode* src) {
    if (!src) return {nullptr, nullptr};
    SearchNode* first = pool.make_node(src->cell);
    first->cost = src->cost;
    SearchNode* last = first;
    for (SearchNode* s = src->next; s; s = s->next) {
        SearchNode* n = pool.make_node(s->cell);
        last->next = n;
        n->prev = last;
        n->cost = s->cost;
        last = n;
    }
    return {first, last};
}

std::pair<SearchNode*, SearchNode*> pick_cheaper(SearchNode* h1, SearchNode* t1, SearchNode* h2, SearchNode* t2) {
    if (!t1) return !t2 ? std::pair<SearchNode*, SearchNode*>{nullptr, nullptr} : std::pair<SearchNode*, SearchNode*>{h2, t2};
    if (!t2) return {h1, t1};
    return t2->cost < t1->cost ? std::pair<SearchNode*, SearchNode*>{h2, t2} : std::pair<SearchNode*, SearchNode*>{h1, t1};
}

std::optional<std::vector<Cell>> to_path(SearchNode* tail) {
    std::vector<Cell> cells;
    for (SearchNode* t = tail; t && t->prev; t = t->prev) {
        cells.push_back(t->cell);
    }
    if (cells.empty()) return std::nullopt;
    std::reverse(cells.begin(), cells.end());
    return cells;
}

struct WallFollowResult {
    int32_t code = 0;
    SearchNode* h_a = nullptr;
    SearchNode* t_a = nullptr;
    SearchNode* h_b = nullptr;
    SearchNode* t_b = nullptr;
    std::optional<int32_t> cell1;
    std::optional<int32_t> cell2;
};

} // namespace

bool MovementWorld::search_passable(int32_t e, Cell p) const {
    return tables.unit_class(entities.type(e)) == 2 ? fits(e, p.x, p.y, true) : passable(e, p.x, p.y, true);
}

int32_t MovementWorld::step_cost(Cell a, Cell b, int32_t e) const {
    int32_t d = Direction::distance(a, b);
    if (e > 0 && entities.category(e) != 1 && entities.category(e) != 2) return 0;
    int32_t o = occupant(6, a.x, a.y);
    if (o != 0) {
        if (entities.type(o) == 0x1e) return wrap_mul(d, 400);
        if (entities.type(o) == 0x10 && e > 0 && entities.i32(e, 0x4a) == entities.i32(o, 0x4a)) return wrap_mul(d, 300);
    }
    return d;
}

int32_t MovementWorld::line_cost(int32_t e, Cell a, Cell b) const {
    int32_t sum = 0;
    Cell from = a;
    Cell cur = a.step(Direction::choose(a, b));
    if (!search_passable(e, cur)) return 0;
    while (true) {
        sum = wrap_add(sum, step_cost(from, cur, e));
        if (cur == b) return sum;
        from = cur;
        cur = cur.step(Direction::choose(cur, b));
        if (!search_passable(e, cur)) return 0;
    }
}

bool MovementWorld::holds_type_1d(Cell p) const {
    int32_t o = occupant(6, p.x, p.y);
    return o != 0 && entities.type(o) == 0x1d;
}

bool MovementWorld::holds_blocking_unit(Cell p) const {
    int32_t o1 = occupant(1, p.x, p.y);
    if (o1 != 0 && ((entities.flags(o1) & 2) != 0 || (entities.i32(o1, 0x14e) & 0x2000) != 0)) return true;
    int32_t o2 = occupant(2, p.x, p.y);
    return o2 != 0 && (entities.flags(o2) & 2) != 0;
}

int32_t MovementWorld::closed_building(Cell p) const {
    int32_t o = occupant(3, p.x, p.y);
    return tables.building_kind(entities.type(o)) == 2 ? 0 : o;
}

Cell MovementWorld::anchor(int32_t o) const {
    Cell entry = tables.building_entry(entities.type(o));
    return Cell(entities.x(o) + entry.x, entities.y(o) + entry.y);
}

CellSearchResult MovementWorld::cell_search(int32_t e, Cell from, Cell target) {
    NodePool pool;

    auto wall_follow = [&](Cell start, Cell goal, int32_t& iterations, int32_t previous) -> WallFollowResult {
        int32_t d0 = Direction::choose(start, goal);
        bool alive_a = true, alive_b = true;
        int32_t hit_a = -1, hit_a_from = -1, hit_b = -1, hit_b_from = -1;
        bool unit_a = false, unit_b = false;
        std::optional<Cell> first_a, first_b;
        int32_t loop_a = 0, loop_b = 0, turn_a = 0;

        auto fail = [&](bool unit, int32_t hit, int32_t from_c) -> WallFollowResult {
            if (unit) return {4, nullptr, nullptr, nullptr, nullptr, std::nullopt, std::nullopt};
            if (hit != -1) return {2, nullptr, nullptr, nullptr, nullptr, hit, from_c};
            return {1, nullptr, nullptr, nullptr, nullptr, std::nullopt, std::nullopt};
        };

        auto append_node = [&](SearchNode*& tail, Cell p) {
            SearchNode* n = pool.make_node(p);
            tail->next = n;
            n->prev = tail;
            n->cost = wrap_add(tail->cost, step_cost(tail->cell, p, e));
            tail = n;
        };

        SearchNode* head_a = pool.make_node(start);
        head_a->cost = 0;
        SearchNode* tail_a = head_a;
        Cell p_a = start.step(d0);
        if (holds_type_1d(p_a)) { hit_a = p_a.index(); hit_a_from = start.index(); }
        if (holds_blocking_unit(p_a)) unit_a = true;
        int32_t dir_a = (d0 + 7) % 8;
        while (true) {
            p_a = start.step(dir_a);
            if (!p_a.in_bounds() || search_passable(e, p_a)) break;
            if (hit_a == -1 && holds_type_1d(p_a)) { hit_a = p_a.index(); hit_a_from = start.index(); }
            if (!unit_a && holds_blocking_unit(p_a)) unit_a = true;
            dir_a = (dir_a + 7) % 8;
            if (dir_a == d0) return fail(unit_a, hit_a, hit_a_from);
        }
        if (!p_a.in_bounds()) alive_a = false;
        else { first_a = p_a; append_node(tail_a, p_a); }

        SearchNode* head_b = pool.make_node(start);
        head_b->cost = 0;
        SearchNode* tail_b = head_b;
        Cell p_b = start.step(d0);
        if (holds_type_1d(p_b)) { hit_b = p_b.index(); hit_b_from = start.index(); }
        if (holds_blocking_unit(p_b)) unit_b = true;
        int32_t dir_b = (d0 + 1) % 8;
        while (true) {
            p_b = start.step(dir_b);
            if (!p_b.in_bounds() || search_passable(e, p_b)) break;
            if (hit_b == -1 && holds_type_1d(p_b)) { hit_b = p_b.index(); hit_b_from = start.index(); }
            if (!unit_b && holds_blocking_unit(p_b)) unit_b = true;
            dir_b = (dir_b + 1) % 8;
            if (dir_b == d0) return fail(unit_a, hit_b, hit_b_from);
        }
        if (!p_b.in_bounds()) alive_b = false;
        else { first_b = p_b; append_node(tail_b, p_b); }

        while (true) {
            ++iterations;
            if (!alive_a && !alive_b) break;
            if (p_a == goal || p_b == goal) break;
            int32_t g_a = Direction::choose(p_a, goal);
            int32_t g_b = Direction::choose(p_b, goal);
            if (p_a == start || (first_a && p_a == *first_a)) ++loop_a;
            if (p_b == start || (first_b && p_b == *first_b)) ++loop_b;
            if (loop_a > 4) alive_a = false;
            if (loop_b > 4) alive_b = false;
            if (iterations > 0x200) {
                return (unit_a || unit_b)
                    ? WallFollowResult{4, nullptr, nullptr, nullptr, nullptr, std::nullopt, std::nullopt}
                    : WallFollowResult{1, nullptr, nullptr, nullptr, nullptr, std::nullopt, std::nullopt};
            }
            if (alive_a) {
                Cell base = p_a, c = p_a.step(g_a);
                if (c == goal) {
                    p_a = c;
                } else {
                    int32_t old = dir_a;
                    dir_a = (dir_a + (dir_a % 2 == 0 ? 1 : 2)) % 8;
                    int32_t sentinel = dir_a;
                    while (true) {
                        p_a = base.step(dir_a);
                        if (!p_a.in_bounds() || search_passable(e, p_a)) break;
                        if (hit_a == -1 && holds_type_1d(p_a)) { hit_a = p_a.index(); hit_a_from = base.index(); }
                        if (!unit_a && holds_blocking_unit(p_a)) unit_a = true;
                        dir_a = (dir_a + 7) % 8;
                        if (dir_a == sentinel) return fail(unit_a, hit_a, hit_a_from);
                    }
                    if (!p_a.in_bounds()) alive_a = false;
                    int32_t t = dir_a - old;
                    if (t > 3) t -= 8; else if (t < -4) t += 8;
                    turn_a += t;
                }
                if (alive_a) append_node(tail_a, p_a);
            }
            if (alive_b) {
                Cell base = p_b, c = p_b.step(g_b);
                if (c == goal) {
                    p_b = c;
                } else {
                    dir_b = (dir_b + (dir_b % 2 == 0 ? 7 : 6)) % 8;
                    int32_t sentinel = dir_b;
                    while (true) {
                        p_b = base.step(dir_b);
                        if (!p_b.in_bounds() || search_passable(e, p_b)) break;
                        if (hit_b == -1 && holds_type_1d(p_b)) { hit_b = p_b.index(); hit_b_from = base.index(); }
                        if (!unit_b && holds_blocking_unit(p_b)) unit_b = true;
                        dir_b = (dir_b + 1) % 8;
                        if (dir_b == sentinel) return fail(unit_b, hit_b, hit_b_from);
                    }
                    if (!p_b.in_bounds()) alive_b = false;
                }
                if (alive_b) append_node(tail_b, p_b);
            }
        }

        SearchNode* out_ha = nullptr;
        SearchNode* out_ta = nullptr;
        SearchNode* out_hb = nullptr;
        SearchNode* out_tb = nullptr;
        if (tail_a->cell == goal) { out_ha = head_a; out_ta = tail_a; } else if (hit_a != -1) alive_a = false;
        if (tail_b->cell == goal) { out_hb = head_b; out_tb = tail_b; } else if (hit_b != -1) alive_b = false;

        auto make_res = [&](int32_t code, std::optional<int32_t> c1 = std::nullopt, std::optional<int32_t> c2 = std::nullopt) -> WallFollowResult {
            return {code, out_ha, out_ta, out_hb, out_tb, c1, c2};
        };

        if (alive_a) return make_res(0);
        if (loop_a > 4) {
            if (turn_a < 0) {
                if (unit_a || unit_b) return make_res(4);
                if (hit_a != -1) return make_res(2, hit_a, hit_a_from);
                if (hit_b != -1) return make_res(2, hit_b, hit_b_from);
                return make_res(1);
            }
            if (previous == 3) {
                if (hit_a != -1) return make_res(2, hit_a, hit_a_from);
                if (hit_b != -1) return make_res(2, hit_b, hit_b_from);
            }
            return make_res(3, std::nullopt, first_a ? std::optional<int32_t>(first_a->index()) : std::nullopt);
        }
        if (alive_b) return make_res(0);
        if (unit_a || unit_b) return make_res(4);
        if (hit_a != -1) return make_res(2, hit_a, hit_a_from);
        if (hit_b != -1) return make_res(2, hit_b, hit_b_from);
        return make_res(0);
    };

    auto advance_exit = [&](Cell& p, Cell to_c, int32_t component) {
        Cell best = p;
        int32_t tgt = closed_building(to_c) & 0xffff;
        while (true) {
            if (p == to_c) break;
            if (p.in_bounds() && !search_passable(e, p)) {
                bool hit = regions.blocked[static_cast<size_t>(p.index())] == component;
                while (true) {
                    p = p.step(Direction::choose(p, to_c));
                    int32_t o = closed_building(p);
                    if (!p.in_bounds()) break;
                    if (search_passable(e, p) && (o == 0 || tgt == o)) break;
                }
                if (!p.in_bounds()) break;
                if (hit) best = p;
            }
            if (!p.in_bounds()) break;
            if (p == to_c) continue;
            p = p.step(Direction::choose(p, to_c));
        }
        p = best;
    };

    auto attach_ends = [&](SearchNode* start, SearchNode* head, SearchNode* end) -> SearchNode* {
        SearchNode* n = head;
        if (end->prev != nullptr) {
            n = end;
        } else if (head != nullptr) {
            SearchNode* x = head;
            while (x) {
                int32_t r = line_cost(e, x->cell, end->cell);
                if (r != 0) { link_nodes(x, end, r); break; }
                x = x->next;
            }
            n = x;
        }
        if (!start) return head;
        if (!n) return start;
        while (n) {
            int32_t r = line_cost(e, start->cell, n->cell);
            if (r != 0) { link_nodes(start, n, r); return start; }
            n = n->prev;
        }
        return start;
    };

    auto smooth = [&](SearchNode* head, SearchNode* tail) {
        if (!head || !tail) return;
        int32_t tests = 0;
        for (SearchNode* a = head; a; a = a->next) {
            for (SearchNode* b = tail; b && b != a && a->next != b; ) {
                ++tests;
                if (tests == 0x200) return;
                int32_t r = (a->next != b) ? line_cost(e, a->cell, b->cell) : 0;
                if (r != 0) {
                    a->next = b;
                    b->prev = a;
                    int32_t delta = wrap_sub(wrap_sub(b->cost, a->cost), r);
                    for (SearchNode* n = b; n; n = n->next) n->cost = wrap_add(n->cost, delta);
                } else {
                    b = b->prev;
                }
            }
        }
    };

    auto join_segments = [&](SearchSegment* s1, SearchSegment* s2) -> SearchSegment* {
        SearchNode* a1 = s1->head_a;
        SearchNode* a2 = s1->head_b;
        SearchNode* c1 = copy_list(pool, s1->head_a).first;
        SearchNode* c2 = copy_list(pool, s1->head_b).first;
        auto [d1, d1t] = copy_list(pool, s2->head_a);
        auto [d2, d2t] = copy_list(pool, s2->head_b);
        (void)d1; (void)d2;
        auto join = [&](SearchNode* fr, SearchNode* to_n) -> bool {
            for (SearchNode* a = fr; a; a = a->next) {
                for (SearchNode* b = to_n; b; b = b->prev) {
                    int32_t r = line_cost(e, a->cell, b->cell);
                    if (r != 0) { link_nodes(a, b, r); return true; }
                }
            }
            return false;
        };
        if (join(a1, s2->tail_a)) s2->head_a = nullptr; else s2->tail_a = nullptr;
        if (join(c1, s2->tail_b)) s2->head_b = nullptr; else s2->tail_b = nullptr;
        if (join(a2, d1t)) d1 = nullptr; else d1t = nullptr;
        if (join(c2, d2t)) d2 = nullptr; else d2t = nullptr;
        SearchSegment* n = pool.make_seg(nullptr, nullptr, nullptr, nullptr);
        std::tie(n->head_a, n->tail_a) = pick_cheaper(a1, s2->tail_a, c1, s2->tail_b);
        std::tie(n->head_b, n->tail_b) = pick_cheaper(a2, d1t, c2, d2t);
        return n;
    };

    Cell to = target;
    SearchSegment* seg_head = nullptr;
    SearchSegment* seg_tail = nullptr;
    int32_t occ_to = closed_building(to);
    int32_t occ_from = closed_building(from);
    int32_t iterations = 0, previous = 0, prev_result = 0;
    bool start_shift = false;
    Cell anchor_to = occ_to != 0 ? anchor(occ_to) : Cell(0, 0);
    Cell anchor_from = from;
    Cell cur;
    if (occ_from != 0 && occ_from != occ_to) {
        anchor_from = anchor(occ_from);
        cur = anchor_from;
        if (!(anchor_from == from)) {
            if (!search_passable(e, anchor_from)) return {0, false, std::nullopt};
            start_shift = true;
        }
    } else {
        cur = from;
    }

    auto open_cell = [&](Cell p, int32_t o) {
        return o == 0 || (o == occ_to && (p == anchor_to || line_cost(e, p, anchor_to) != 0));
    };
    auto append_seg = [&](SearchSegment* s) {
        if (seg_tail) { seg_tail->next = s; seg_tail = s; }
        else { seg_tail = s; seg_head = s; }
    };

    int32_t d = Direction::choose(cur, to);
    cur = cur.step(d);
    while (true) {
        if (cur == to) break;
        int32_t o = closed_building(cur);
        bool blocked = false;
        if (cur.in_bounds()) blocked = !(search_passable(e, cur) && open_cell(cur, o));
        if (blocked) {
            int32_t component = regions.blocked[static_cast<size_t>(cur.index())];
            Cell prev = cur.back(d);
            while (true) {
                d = Direction::choose(cur, to);
                cur = cur.step(d);
                int32_t co = closed_building(cur);
                bool exit_ok = !cur.in_bounds() || (search_passable(e, cur) && open_cell(cur, co));
                if (exit_ok && (can_reach(from.x, from.y, cur.x, cur.y) || (entities.flags(e) & 0x200000) != 0)) break;
                if (cur == to) return {0, false, std::nullopt};
            }
            if (!cur.in_bounds()) break;
            if (component != 0) advance_exit(cur, to, component);
            auto r = wall_follow(prev, cur, iterations, previous);
            previous = r.code & 0xff;
            switch (r.code) {
                case 0: {
                    bool all_null = !r.h_a && !r.t_a && !r.h_b && !r.t_b;
                    append_seg(all_null ? nullptr : pool.make_seg(r.h_a, r.t_a, r.h_b, r.t_b));
                    break;
                }
                case 1:
                    return {0, false, std::nullopt};
                case 2:
                    if (entities.i32(e, 0x17e) != 0xb) {
                        entities.set_i32(e, 0x14a, entities.i32(e, 0x13a));
                        entities.set_i32(e, 0xce, entities.i32(e, 0xb6));
                        entities.set_i32(e, 0x186, entities.i32(e, 0x17e));
                        entities.set_i32(e, 0x18a, entities.i32(e, 0x182));
                        Cell t(entities.i16(e, 0xe2), entities.i16(e, 0xe4));
                        entities.set_i32(e, 0x18e, t.in_bounds() ? t.index() : 0x807f);
                    }
                    entities.set_i16(e, 0xe2, static_cast<int16_t>(to.x));
                    entities.set_i16(e, 0xe4, static_cast<int16_t>(to.y));
                    entities.set_i32(e, 0x17e, 0xb);
                    entities.set_i32(e, 0x182, r.cell1.value_or(0));
                    return {0, false, std::nullopt};
                case 3:
                    if (prev_result == 3) {
                        if (!seg_tail || !seg_tail->head_a) return {0, false, std::nullopt};
                        to = seg_tail->head_a->cell;
                        cur = seg_tail->head_a->cell;
                        if (seg_head == seg_tail) {
                            seg_head = nullptr;
                        } else {
                            for (SearchSegment* s = seg_head; s; s = s->next) {
                                if (s->next == seg_tail) { s->next = nullptr; break; }
                            }
                        }
                        seg_tail = nullptr;
                    } else {
                        int32_t c2 = r.cell2.value_or(0);
                        cur = Cell(c2 % 128, c2 / 128);
                        SearchNode* ha = pool.make_node(prev); ha->cost = 0;
                        SearchNode* ta = pool.make_node(cur); ha->next = ta; ta->prev = ha;
                        ta->cost = step_cost(prev, cur, e);
                        append_seg(pool.make_seg(ha, ta, nullptr, nullptr));
                    }
                    break;
                case 4:
                    return {1, false, std::nullopt};
                default:
                    break;
            }
            prev_result = r.code;
        }
        if (!cur.in_bounds()) break;
        if (!(cur == to)) {
            d = Direction::choose(cur, to);
            cur = cur.step(d);
        }
    }

    if (!seg_head) {
        if (start_shift) return {1, true, std::vector<Cell>{anchor_from, to}};
        if (to == from) return {1, true, std::nullopt};
        return {1, true, std::vector<Cell>{to}};
    }

    SearchSegment* head = seg_head;
    while (head->next) {
        SearchSegment* second = head->next;
        SearchSegment* rest = second->next;
        SearchSegment* n = join_segments(head, second);
        n->next = rest;
        head = n;
    }

    auto finish = [&](SearchNode* h, SearchNode* t) -> std::pair<SearchNode*, SearchNode*> {
        if (!h || !t) return {nullptr, nullptr};
        SearchNode* s = nullptr;
        if (!(h->cell == from)) { s = pool.make_node(start_shift ? anchor_from : from); s->cost = 0; }
        SearchNode* end = !(t->cell == to) ? pool.make_node(to) : t;
        SearchNode* res = (h != s || t != end) ? attach_ends(s, h, end) : h;
        smooth(res, end);
        if (start_shift && res) link_nodes(pool.make_node(from), res, 0);
        return {res, end};
    };

    auto [res_a, end_a] = finish(head->head_a, head->tail_a);
    auto [res_b, end_b] = finish(head->head_b, head->tail_b);
    if (res_a && end_a) {
        if (res_b && end_b && end_b->cost < end_a->cost) {
            return {1, true, to_path(end_b)};
        }
        return {1, true, to_path(end_a)};
    }
    if (res_b && end_b) return {1, true, to_path(end_b)};
    return {1, false, std::nullopt};
}

} // namespace ww2
