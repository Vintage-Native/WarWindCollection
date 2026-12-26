#include "core/visibility.hpp"
#include "core/world.hpp"

#include <algorithm>
#include <array>

namespace ww2 {

void VisibilityMemory::restore_words(std::span<const uint32_t> saved) {
    if (saved.size() == kCount) {
        std::copy(saved.begin(), saved.end(), words.begin());
    }
}

bool VisibilityMemory::is_high_ground_cell(std::span<const uint8_t> level, int32_t cell) {
    if (cell < 0) return false;
    size_t off = 8723u + 6u * static_cast<size_t>(cell) + 2u;
    if (off + 4 > level.size()) return false;
    int32_t val = read_i32(level, off);
    return val >= 0 && val < 9;
}

void VisibilityMemory::build_high_ground(std::span<const uint8_t> level) {
    for (int32_t i = 0; i < 0x80; ++i) set(kHighGround + i, 0);
    for (int32_t y = 0; y < 64; ++y) {
        for (int32_t x = 0; x < 64; ++x) {
            const std::array<int32_t, 4> cells = {
                (2 * y) * 128 + (2 * x),
                (2 * y) * 128 + (2 * x + 1),
                (2 * y + 1) * 128 + (2 * x + 1),
                (2 * y + 1) * 128 + (2 * x),
            };
            bool any = false;
            for (int32_t c : cells) {
                if (is_high_ground_cell(level, c)) { any = true; break; }
            }
            if (any) {
                int32_t slot = kHighGround + 2 * y + x / 32;
                set(slot, get(slot) | bit(x));
            }
        }
    }
}

void VisibilityMemory::reset_detection() {
    for (int32_t i = kDetection + 32; i < kDetection + 32 + 0x500; ++i) {
        set(i, 0xffffffffu);
    }
}

void VisibilityMemory::clear_cell(int32_t side, int32_t level, int32_t x, int32_t y) {
    int32_t slot = kDetection + (5 * side + level) * 32 + x / 32 + y;
    set(slot, get(slot) & ~bit(x));
}

void VisibilityMemory::clear_row(int32_t side, int32_t level, int32_t row, int32_t x0, int32_t x1, int32_t mode) {
    if (level <= 0 || side < 0) return;
    int32_t layer = kDetection + (5 * side + level) * 32 + row;
    int32_t mask = kHighGround + row;
    uint32_t start = 0xffffffffu >> static_cast<uint32_t>(x0 & 31);
    uint32_t end = 0x7fffffffu >> static_cast<uint32_t>(x1 & 31);
    auto clear_word = [&](int32_t w, uint32_t bits) {
        if (mode == 1) set(layer + w, get(layer + w) & ~(get(mask + w) & bits));
        else if (mode == 2) set(layer + w, get(layer + w) & (get(mask + w) | ~bits));
        else set(layer + w, get(layer + w) & ~bits);
    };
    int32_t w = x0 / 32;
    if (x1 / 32 == w) { clear_word(w, start & ~end); return; }
    clear_word(w, start);
    ++w;
    if (x0 + 32 < x1) {
        int32_t n = (x1 - (x0 + 32) + 31) >> 5;
        for (int32_t i = w; i < w + n; ++i) {
            if (mode == 1) set(layer + i, get(layer + i) & ~get(mask + i));
            else if (mode == 2) set(layer + i, get(layer + i) & get(mask + i));
            else set(layer + i, 0);
        }
        w += n;
    }
    if (mode == 1) set(layer + w, get(layer + w) & (~get(mask + w) | end));
    else if (mode == 2) set(layer + w, get(layer + w) & (get(mask + w) | end));
    else set(layer + w, get(layer + w) & end);
}

bool VisibilityMemory::detects(int32_t side, int32_t mode, int32_t x, int32_t y) const {
    if (side == -1) return false;
    int32_t result = 0;
    static constexpr std::array<std::pair<int32_t, int32_t>, 5> kLevels = {{
        {5, 0x3f}, {4, 0x1f}, {3, 0x0f}, {2, 7}, {1, 3}
    }};
    for (auto [lvl, val] : kLevels) {
        if ((get(kDetection + (5 * side + lvl) * 32 + 2 * y + x / 32) & bit(x)) == 0) {
            result = val;
            break;
        }
    }
    int32_t shift = std::max<int32_t>(0, mode);
    if (shift >= 31) return false;
    return ((result | 1) & (1 << shift)) != 0;
}

void VisibilityMemory::reset_sight_grid() {
    for (int32_t i = 0; i < 0x80; ++i) set(i, 0xffffffffu);
}

void VisibilityMemory::clear_sight_row(int32_t row, int32_t x0, int32_t x1, int32_t mode) {
    if (row < 0 || row >= 64 || x0 > x1) return;
    int32_t lo = std::max<int32_t>(0, x0);
    int32_t hi = std::min<int32_t>(63, x1);
    for (int32_t col = lo; col <= hi; ++col) {
        if (mode == 0 || is_high_ground(col, row) == (mode == 1)) {
            int32_t slot = 2 * row + col / 32;
            set(slot, get(slot) & ~bit(col));
        }
    }
}

std::vector<SightSpan> sight_spans(int32_t x, int32_t y, int32_t radius) {
    int32_t left = (x - radius) / 2, right = (x + radius) / 2;
    int32_t top = (y - radius) / 2, bottom = (y + radius) / 2;
    std::vector<SightSpan> spans;
    int32_t lo_y = std::max<int32_t>(0, top), hi_y = std::min<int32_t>(63, bottom);
    if (lo_y > hi_y) return spans;
    for (int32_t row = lo_y; row <= hi_y; ++row) {
        bool trim = (row == top || row == bottom);
        int32_t first = std::max<int32_t>(0, left + (trim && left >= 0 ? 1 : 0));
        int32_t last = std::min<int32_t>(63, right - (trim && right < 64 ? 1 : 0));
        if (first <= last) spans.push_back({row, first, last});
    }
    return spans;
}

std::vector<SightSpan> vehicle_sight_spans(int32_t x, int32_t y, int32_t radius) {
    int32_t left = (x - radius) / 2, right = (x + radius + 1) / 2;
    int32_t top = (y - radius) / 2, bottom = (y + radius + 1) / 2;
    bool lc = left < 0, tc = top < 0, rc = right >= 64, bc = bottom >= 64;
    int32_t lo_x = std::max<int32_t>(0, left), hi_x = std::min<int32_t>(63, right);
    int32_t lo_y = std::max<int32_t>(0, top), hi_y = std::min<int32_t>(63, bottom);
    std::vector<SightSpan> spans;
    if (lo_y > hi_y) return spans;
    for (int32_t row = lo_y; row <= hi_y; ++row) {
        bool trim = (row == lo_y && !tc) || (row == hi_y && !bc);
        int32_t first = lo_x + (trim && !lc ? 1 : 0);
        int32_t last = hi_x - (trim && !rc ? 1 : 0);
        if (first <= last) spans.push_back({row, first, last});
    }
    return spans;
}

std::vector<SightSpan> building_sight_spans(int32_t x, int32_t y, int32_t width, int32_t height, int32_t radius) {
    int32_t left = (x - radius) / 2, right = (x + width + radius - 1) / 2;
    int32_t top = (y - radius) / 2, bottom = (y + height + radius - 1) / 2;
    bool lc = left < 0, tc = top < 0, rc = right >= 64, bc = bottom >= 64;
    int32_t lo_x = std::max<int32_t>(0, left), hi_x = std::min<int32_t>(63, right);
    int32_t lo_y = std::max<int32_t>(0, top), hi_y = std::min<int32_t>(63, bottom);
    std::vector<SightSpan> spans;
    if (lo_y > hi_y) return spans;
    for (int32_t row = lo_y; row <= hi_y; ++row) {
        bool trim = (row == lo_y && !tc) || (row == hi_y && !bc);
        int32_t first = lo_x + (trim && !lc ? 1 : 0);
        int32_t last = hi_x - (trim && !rc ? 1 : 0);
        if (first <= last) spans.push_back({row, first, last});
    }
    return spans;
}

int32_t edge_mode(std::span<const uint8_t> level, int32_t x, int32_t y, int32_t special) {
    int32_t flags = (y == 0 ? 1 : 0) | (128 - y == 1 ? 2 : 0) | (x == 0 ? 4 : 0) | (128 - x == 1 ? 8 : 0);
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> p1 = {{{1, 0}, {-1, 1}, {0, 1}, {1, 1}}};
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> p2 = {{{-1, 0}, {-1, 1}, {0, 1}, {1, 1}}};
    static constexpr std::array<std::pair<int32_t, int32_t>, 4> p3 = {{{0, -1}, {1, -1}, {1, 0}, {1, 1}}};
    static constexpr std::array<std::pair<int32_t, int32_t>, 8> p4 = {{{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}}};

    std::span<const std::pair<int32_t, int32_t>> probes;
    if (flags & 5) probes = p1;
    else if (flags & 9) probes = p2;
    else if (flags & 6) probes = p3;
    else probes = p4;

    int32_t count = 0;
    for (auto [dx, dy] : probes) {
        if (VisibilityMemory::is_high_ground_cell(level, (y + dy) * 128 + x + dx)) ++count;
    }
    if (special == 0x66) return 0;
    return count == static_cast<int32_t>(probes.size()) ? 1 : (count == 0 ? 2 : 0);
}

std::unordered_set<int32_t> MovementWorld::update_sight_40cb50(std::unordered_set<int32_t>& explored, bool reset_detection) {
    visibility.reset_sight_grid();
    if (reset_detection) visibility.reset_detection();
    std::unordered_set<int32_t> visible;
    std::span<const uint8_t> level_bytes = map.bytes();
    int32_t id = live_entity_head;
    int32_t steps = 0;
    while (id != 0 && steps < 2048) {
        ++steps;
        int32_t cat = entities.category(id);
        int32_t owner = entities.i32(id, 0x4a);
        int32_t fl = entities.flags(id);
        int32_t special = entities.mode(id);
        int32_t x = entities.x(id), y = entities.y(id);
        switch (cat) {
            case 1:
                if ((fl & 0x20) == 0 && special != 0xad && special != 7) {
                    int32_t r = std::clamp<int32_t>(entities.i32(id, 0xf6), 0, 128);
                    int32_t mode = edge_mode(level_bytes, x, y, special);
                    auto spans = sight_spans(x, y, r);
                    int32_t detect = 0;
                    if (entities.i32(id, 0x116) > 0) {
                        int32_t tier = unit_stealth_tier(id);
                        if (tier > 0) detect = std::min<int32_t>(tier, 4);
                    }
                    if (detect > 0 && owner - 1 < 8) {
                        int32_t side = owner - 1;
                        visibility.clear_cell(side, detect, x / 2, y / 2);
                        for (const auto& sp : spans) {
                            visibility.clear_row(side, detect, sp.row, sp.first, sp.last, mode);
                        }
                    }
                    if (owner == local_player) {
                        for (const auto& sp : spans) {
                            visibility.clear_sight_row(sp.row, sp.first, sp.last, mode);
                            for (int32_t col = sp.first; col <= sp.last; ++col) {
                                int32_t key = sp.row * 64 + col;
                                if (mode == 0 || visibility.is_high_ground(col, sp.row) == (mode == 1)) {
                                    visible.insert(key);
                                }
                                explored.insert(key);
                            }
                        }
                    }
                }
                break;
            case 2:
                if ((fl & 0x20) == 0 && special != 0xad && owner == local_player) {
                    int32_t r = entities.i32(id, 0xf6);
                    if (r == 0) {
                        for (int32_t slot = 0; slot < 4; ++slot) {
                            int32_t p = entities.i32(id, 0xba + 4 * size_t(slot));
                            if (p != 0) r = std::max(r, entities.i32(p, 0xf6));
                        }
                    }
                    bool flying = (fl & 0x200000) != 0;
                    if (flying) r += 4;
                    r = std::clamp<int32_t>(r, 0, 128);
                    if (r > 0) {
                        int32_t mode = flying ? 0 : edge_mode(level_bytes, x, y, special);
                        for (const auto& sp : vehicle_sight_spans(x, y, r)) {
                            visibility.clear_sight_row(sp.row, sp.first, sp.last, mode);
                            for (int32_t col = sp.first; col <= sp.last; ++col) {
                                int32_t key = sp.row * 64 + col;
                                if (mode == 0 || visibility.is_high_ground(col, sp.row) == (mode == 1)) {
                                    visible.insert(key);
                                }
                                explored.insert(key);
                            }
                        }
                    }
                }
                break;
            case 3:
                if (owner == local_player) {
                    int32_t btype = entities.type(id);
                    int32_t stage = damage_stage(id);
                    int32_t r = std::clamp<int32_t>(tables.exe->i32(0x4ca600u + 110u * static_cast<uint32_t>(btype) - 4u * static_cast<uint32_t>(stage / 2)), 0, 128);
                    auto [w, h] = tables.building_size(btype);
                    for (const auto& sp : building_sight_spans(x, y, w, h, r)) {
                        visibility.clear_sight_row(sp.row, sp.first, sp.last, 0);
                        for (int32_t col = sp.first; col <= sp.last; ++col) {
                            int32_t key = sp.row * 64 + col;
                            visible.insert(key);
                            explored.insert(key);
                        }
                    }
                }
                break;
            default:
                break;
        }
        id = entities.i32(id, 0x96);
    }
    return visible;
}

} // namespace ww2
