#include "core/world.hpp"

#include <algorithm>
#include <memory>

namespace ww2 {

namespace {

int32_t clamp_cell(int32_t v) { return v < 0 ? 0 : (v > 127 ? 127 : v); }

void sorted_insert(std::vector<int32_t>& list, int32_t value) {
    size_t i = 0;
    while (i < list.size() && list[i] < value) ++i;
    if (i < list.size() && list[i] == value) return;
    list.insert(list.begin() + static_cast<ptrdiff_t>(i), value);
}

bool contains_val(const std::vector<int32_t>& list, int32_t value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

struct AdjNode {
    int32_t region = 0;
    AdjNode* next = nullptr;
};

/// 0x43fd10(table, a, b): preserves original pred-not-reset cross-linking bug.
void add_adjacency(std::vector<AdjNode*>& table, std::vector<std::unique_ptr<AdjNode>>& pool, int32_t a, int32_t b) {
    if (b == a) return;
    pool.push_back(std::make_unique<AdjNode>(AdjNode{b & 0xff, nullptr}));
    AdjNode* nb = pool.back().get();
    pool.push_back(std::make_unique<AdjNode>(AdjNode{a & 0xff, nullptr}));
    AdjNode* na = pool.back().get();

    AdjNode* pred = nullptr;
    AdjNode* cur = table[static_cast<size_t>(a)];
    while (cur && cur->region < b) { pred = cur; cur = cur->next; }
    if (cur && cur->region == b) return;
    if (pred) pred->next = nb; else table[static_cast<size_t>(a)] = nb;
    nb->next = cur;

    cur = table[static_cast<size_t>(b)];
    while (cur && cur->region < a) { pred = cur; cur = cur->next; }
    if (cur && cur->region == a) return;
    if (pred) pred->next = na; else table[static_cast<size_t>(b)] = na;
    na->next = cur;
}

} // namespace

void MovementWorld::build_region_map() {
    regions = RegionMap{};
    for (int32_t y = 0; y < 128; ++y) {
        for (int32_t x = 0; x < 128; ++x) {
            int32_t tc = terrain_class(x, y);
            size_t idx = static_cast<size_t>(y * 128 + x);
            if (tc != 0 && regions.region[idx] == 0) fill_region(x, y);
            if (tc == 0 && regions.blocked[idx] == 0) {
                ++regions.blocked_count;
                (void)flood_blocked(y, x, 1, x, x);
            }
        }
    }
    build_bridge_records();
}

bool MovementWorld::same_class(int32_t x, int32_t y) const {
    int32_t t = terrain_class(x, y);
    return (t == 2) == regions.fill_is_water && t != 0;
}

void MovementWorld::add_merge(int32_t id) {
    if (!contains_val(regions.merges, id)) {
        regions.merges.insert(regions.merges.begin(), id);
    }
}

void MovementWorld::fill_region(int32_t x, int32_t y) {
    regions.fill_is_water = (terrain_class(x, y) == 2);
    int32_t id = 0;
    bool found = false;
    for (int32_t row = y - 1; row <= y + 1 && !found; ++row) {
        for (int32_t col = x - 1; col <= x + 1 && !found; ++col) {
            if (row == y && col == x) continue;
            int32_t cx = clamp_cell(col), cy = clamp_cell(row);
            uint8_t r = regions.region[static_cast<size_t>(cy * 128 + cx)];
            if (same_class(cx, cy) && r != 0) { id = r; found = true; }
        }
    }
    if (id == 0) {
        if (regions.count == 0xff) id = 1;
        else { ++regions.count; id = regions.count; }
    }
    (void)flood_span(y, x, 1, x, x, 1, id);
    for (int32_t old : regions.merges) {
        for (size_t i = 0; i < 16384; ++i) {
            if (regions.region[i] == old) regions.region[i] = static_cast<uint8_t>(id);
        }
    }
    regions.merges.clear();
}

int32_t MovementWorld::flood_span(int32_t y, int32_t x, int32_t dy, int32_t parent_left, int32_t parent_right, int32_t depth, int32_t id) {
    if (y < 0 || y > 127 || depth >= 200) return x;
    regions.region[static_cast<size_t>(y * 128 + x)] = static_cast<uint8_t>(id);
    int32_t left = x, right = x;
    auto extend = [&](int32_t step, int32_t& end) {
        int32_t cx = end + step;
        while (cx >= 0 && cx <= 127 && same_class(cx, y)) {
            int32_t b = regions.region[static_cast<size_t>(y * 128 + cx)];
            if (b != 0) {
                if (b != id) add_merge(b);
                break;
            }
            regions.region[static_cast<size_t>(y * 128 + cx)] = static_cast<uint8_t>(id);
            cx += step;
        }
        end = cx - step;
    };
    extend(-1, left);
    extend(1, right);
    auto scan = [&](int32_t ny, int32_t from, int32_t to, int32_t ndy) {
        int32_t cx = from;
        while (cx <= to) {
            if (same_class(cx, ny)) {
                int32_t b = regions.region[static_cast<size_t>(ny * 128 + cx)];
                if (b == 0) cx = flood_span(ny, cx, ndy, left, right, depth + 1, id);
                else if (b != id) add_merge(b);
            }
            ++cx;
        }
    };
    int32_t ny = y + dy;
    if (clamp_cell(ny) - dy == y) scan(ny, clamp_cell(left - 1), clamp_cell(right + 1), dy);
    ny = y - dy;
    if (clamp_cell(ny) + dy != y) return right;
    scan(ny, clamp_cell(left - 1), clamp_cell(parent_left + 1), -dy);
    scan(ny, clamp_cell(parent_right - 1), clamp_cell(right + 1), -dy);
    return right;
}

int32_t MovementWorld::flood_blocked(int32_t y, int32_t x, int32_t dy, int32_t parent_left, int32_t parent_right) {
    if (y < 0 || y > 127) return x;
    int32_t id = regions.blocked_count;
    regions.blocked[static_cast<size_t>(y * 128 + x)] = id;
    auto is_free = [&](int32_t cx, int32_t cy) {
        return terrain_class(cx, cy) == 0 && regions.blocked[static_cast<size_t>(cy * 128 + cx)] == 0;
    };
    int32_t left = x, right = x;
    int32_t cx = left - 1;
    while (cx >= 0 && cx <= 127 && is_free(cx, y)) { regions.blocked[static_cast<size_t>(y * 128 + cx)] = id; --cx; }
    left = cx + 1;
    cx = right + 1;
    while (cx >= 0 && cx <= 127 && is_free(cx, y)) { regions.blocked[static_cast<size_t>(y * 128 + cx)] = id; ++cx; }
    right = cx - 1;
    auto scan = [&](int32_t ny, int32_t from, int32_t to, int32_t ndy) {
        int32_t sx = from;
        while (sx <= to) {
            if (is_free(sx, ny)) sx = flood_blocked(ny, sx, ndy, left, right);
            ++sx;
        }
    };
    int32_t ny = y + dy;
    if (clamp_cell(ny) - dy == y) scan(ny, left, right, dy);
    ny = y - dy;
    if (clamp_cell(ny) + dy != y) return right;
    scan(ny, left, parent_left, -dy);
    scan(ny, parent_right, right, -dy);
    return right;
}

void MovementWorld::build_bridge_records() {
    for (auto& rec : regions.records) { rec.regions.clear(); rec.objects.clear(); }
    for (auto& b : regions.buckets) b.clear();
    for (int32_t y = 0; y < 128; ++y) {
        for (int32_t x = 0; x < 128; ++x) {
            int32_t o4 = occupant(4, x, y);
            if (o4 != 0) {
                if (regions.record_of(o4) == -1) register_bridge(o4, false);
            } else {
                int32_t o5 = occupant(5, x, y);
                if (o5 != 0 && regions.record_of(o5) == -1) register_bridge(o5, false);
            }
        }
    }
    compact_records();
}

void MovementWorld::compact_records() {
    regions.record_count = 0;
    for (int32_t i = 0; i < 500; ++i) {
        if (!regions.records[static_cast<size_t>(i)].objects.empty()) {
            ++regions.record_count;
            continue;
        }
        int32_t j = i + 1;
        while (j < 500 && regions.records[static_cast<size_t>(j)].objects.empty()) ++j;
        if (j >= 500) return;
        ++regions.record_count;
        regions.records[static_cast<size_t>(i)] = std::move(regions.records[static_cast<size_t>(j)]);
        regions.records[static_cast<size_t>(j)] = {};
        for (int32_t o : regions.records[static_cast<size_t>(i)].objects) {
            regions.set_record(o, i);
        }
    }
}

void MovementWorld::register_bridge(int32_t object, bool compact) {
    static constexpr std::array<int32_t, 12> kRingX = {-1, 0, 1, 2, 2, 2, 2, 1, 0, -1, -1, -1};
    static constexpr std::array<int32_t, 12> kRingY = {-1, -1, -1, -1, 0, 1, 2, 2, 2, 2, 1, 0};
    int32_t x = entities.x(object), y = entities.y(object);
    int32_t b3 = regions.region_at(x, y), b0 = regions.region_at(x + 1, y);
    int32_t b1 = regions.region_at(x, y + 1), b2 = regions.region_at(x + 1, y + 1);
    if (terrain_class(x, y) != 2 && b3 == b0 && b1 == b3 && b2 == b3) return;
    int32_t last = 0;
    std::vector<int32_t> free_regs;
    for (size_t i = 0; i < 12; ++i) {
        int32_t cx = x + kRingX[i], cy = y + kRingY[i];
        int32_t e = occupant(4, cx, cy);
        if (e == 0) e = occupant(5, cx, cy);
        bool joined = false;
        if (e != 0 && e != object) {
            int32_t target = -1;
            if (last == 0) {
                target = regions.record_of(e);
            } else {
                int32_t ke = regions.record_of(e), ka = regions.record_of(last);
                target = ke;
                if (last != e && target != -1 && ka != -1
                    && !contains_val(regions.records[static_cast<size_t>(ka)].objects, e)
                    && !contains_val(regions.records[static_cast<size_t>(target)].objects, last)) {
                    auto moved_regs = std::move(regions.records[static_cast<size_t>(ka)].regions);
                    auto moved_objs = std::move(regions.records[static_cast<size_t>(ka)].objects);
                    regions.records[static_cast<size_t>(ka)] = {};
                    for (int32_t v : moved_regs) {
                        if (!contains_val(regions.records[static_cast<size_t>(target)].regions, v)) {
                            sorted_insert(regions.records[static_cast<size_t>(target)].regions, v);
                        }
                    }
                    for (int32_t v : moved_objs) {
                        if (!contains_val(regions.records[static_cast<size_t>(target)].objects, v)) {
                            regions.set_record(v, ke);
                            sorted_insert(regions.records[static_cast<size_t>(target)].objects, v);
                        }
                    }
                }
            }
            if (target != -1) {
                auto& rec = regions.records[static_cast<size_t>(target)];
                sorted_insert(rec.objects, object);
                auto list = rec.regions;
                if (!contains_val(list, b3) && terrain_class(x, y) != 2) sorted_insert(rec.regions, b3);
                if (!contains_val(list, b0) && b3 != b0 && terrain_class(x + 1, y) != 2) sorted_insert(rec.regions, b0);
                if (!contains_val(list, b1) && b1 != b3 && b1 != b0 && terrain_class(x, y + 1) != 2) sorted_insert(rec.regions, b1);
                if (!contains_val(list, b2) && b2 != b3 && b2 != b0 && b2 != b1 && terrain_class(x + 1, y + 1) != 2) sorted_insert(rec.regions, b2);
                last = e;
                joined = true;
            }
        }
        if (!joined) {
            if (terrain_class(cx, cy) == 2 || regions.blocked_raw(cx, cy) != 0) continue;
            sorted_insert(free_regs, regions.region_at(cx, cy));
        }
    }
    int32_t index = 500;
    if (last == 0) {
        if (terrain_class(x, y) != 2) sorted_insert(free_regs, b3);
        if (terrain_class(x + 1, y) != 2) sorted_insert(free_regs, b0);
        if (terrain_class(x, y + 1) != 2) sorted_insert(free_regs, b1);
        if (terrain_class(x + 1, y + 1) != 2) sorted_insert(free_regs, b2);
        for (int32_t i = 0; i < 500; ++i) {
            if (regions.records[static_cast<size_t>(i)].objects.empty()) {
                regions.records[static_cast<size_t>(i)] = {free_regs, {object}};
                index = i;
                break;
            }
        }
    } else {
        index = regions.record_of(last);
        if (index != -1) {
            for (int32_t v : free_regs) sorted_insert(regions.records[static_cast<size_t>(index)].regions, v);
        }
    }
    int32_t h = RegionMap::hash(object);
    if (h >= 0 && h < 100) regions.buckets[static_cast<size_t>(h)].emplace_back(object, index);
    if (compact) compact_records();
}

bool MovementWorld::regions_connected(int32_t a, int32_t b) const {
    if (a == b) return true;
    if (a == 0 || b == 0) return false;
    int32_t n = regions.count;
    if (a > n || b > n) return false;
    std::vector<AdjNode*> table(static_cast<size_t>(n + 1), nullptr);
    std::vector<std::unique_ptr<AdjNode>> pool;
    std::vector<bool> visited(static_cast<size_t>(n + 1), false);
    for (int32_t r = 1; r <= n; ++r) {
        for (int32_t i = 0; i < std::max<int32_t>(regions.record_count, 0); ++i) {
            const auto& list = regions.records[static_cast<size_t>(i)].regions;
            for (int32_t e : list) {
                if (e != r) continue;
                for (int32_t o : list) {
                    if (o != r) add_adjacency(table, pool, r, o);
                }
            }
        }
    }
    visited[static_cast<size_t>(a)] = true;
    std::vector<int32_t> queue;
    for (AdjNode* nd = table[static_cast<size_t>(a)]; nd; nd = nd->next) queue.push_back(nd->region);
    size_t head = 0;
    if (head < queue.size()) {
        visited[static_cast<size_t>(queue[head])] = true;
        while (true) {
            if (visited[static_cast<size_t>(b)]) break;
            for (AdjNode* nd = table[static_cast<size_t>(queue[head])]; nd; nd = nd->next) {
                if (!visited[static_cast<size_t>(nd->region)]) queue.push_back(nd->region);
            }
            ++head;
            if (head >= queue.size()) break;
            while (visited[static_cast<size_t>(queue[head])]) {
                ++head;
                if (head >= queue.size()) return visited[static_cast<size_t>(b)];
            }
            visited[static_cast<size_t>(queue[head])] = true;
        }
    }
    return visited[static_cast<size_t>(b)];
}

bool MovementWorld::can_reach(int32_t x1, int32_t y1, int32_t x2, int32_t y2) const {
    int32_t unit = occupant(2, x1, y1);
    if (clamp_cell(x1) != x1 || clamp_cell(y1) != y1 || clamp_cell(x2) != x2 || clamp_cell(y2) != y2) return false;
    int32_t r2 = regions.region_at(x2, y2), r1 = regions.region_at(x1, y1);
    if (r1 == r2 && terrain_class(x2, y2) != 2) return true;
    int32_t s4 = occupant(4, x1, y1), s5 = occupant(5, x1, y1);
    int32_t d4 = occupant(4, x2, y2), d5 = occupant(5, x2, y2);
    auto first_region = [&](int32_t obj) -> std::optional<int32_t> {
        int32_t k = regions.record_of(obj);
        if (k == -1 || k >= 500 || regions.records[static_cast<size_t>(k)].regions.empty()) return std::nullopt;
        return regions.records[static_cast<size_t>(k)].regions.front();
    };
    int32_t src = s4 != 0 ? s4 : s5;
    int32_t dst = d4 != 0 ? d4 : d5;
    if (src != 0) {
        auto first = first_region(src);
        if (!first) return false;
        if (dst != 0) {
            auto second = first_region(dst);
            if (!second) return false;
            if (regions.blocked[static_cast<size_t>(y2 * 128 + x2)] != 0 || regions.blocked[static_cast<size_t>(y1 * 128 + x1)] != 0) return false;
            return regions_connected(*first, *second);
        }
        if (regions.blocked[static_cast<size_t>(y1 * 128 + x1)] != 0) return false;
        return regions_connected(r2, *first);
    }
    if (dst != 0) {
        auto second = first_region(dst);
        if (!second) return false;
        if (regions.blocked[static_cast<size_t>(y2 * 128 + x2)] != 0) return false;
        return regions_connected(*second, r1);
    }
    if (unit != 0) {
        int32_t ox = entities.x(unit), oy = entities.y(unit);
        int32_t sz = tables.unit_class(entities.type(unit));
        if (sz < -1) return false;
        for (int32_t dx = -1; dx <= sz; ++dx) {
            for (int32_t dy = -1; dy <= sz; ++dy) {
                int32_t r = regions.region_at(ox + dx, oy + dy);
                if (r != 0 && regions.blocked[static_cast<size_t>((oy + dy) * 128 + ox + dx)] == 0 && regions_connected(r2, r)) return true;
            }
        }
        return false;
    }
    if (regions.blocked[static_cast<size_t>(y1 * 128 + x1)] != 0) return false;
    return regions_connected(r2, r1);
}

Cell MovementWorld::clip_to_reachable(Cell from, Cell to) const {
    Cell best = from;
    Cell p = from.step(Direction::choose(from, to));
    while (!(p == to)) {
        if (can_reach(p.x, p.y, from.x, from.y)) best = p;
        p = p.step(Direction::choose(p, to));
    }
    return best;
}

} // namespace ww2
