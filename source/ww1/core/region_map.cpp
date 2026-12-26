#include "core/region_map.hpp"

#include <algorithm>
#include <vector>

namespace ww1 {
namespace {

constexpr std::uint32_t kThingMap = 0x4f1f28, kThings = 0x5044a0;
constexpr std::uint32_t kLabels = 0x605dd0, kComponents = 0x5e1dd0, kSpans = 0x60edd0;
constexpr std::uint32_t kWaterFill = 0x612480, kSpanCount = 0x612484, kComponentCount = 0x612488,
                        kLastLabel = 0x61248c, kMergeList = 0x4ba48c;

std::uint32_t value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

std::uint16_t ground(const Memory& m, std::int32_t x, std::int32_t y, std::uint32_t at) {
    return m.u16(static_cast<std::uint32_t>(static_cast<std::int32_t>(kThingMap) + 0x180 * y + 2 * x), at) & 0xf800;
}

struct Regions {
    Memory& m;
    std::vector<std::uint32_t> merges;  // the list at [0x4ba48c], most recent first

    std::uint32_t water_fill() const { return m.u32(kWaterFill, 0x480936); }
    std::uint8_t label(std::int32_t x, std::int32_t y, std::uint32_t at) const {
        return m.u8(static_cast<std::uint32_t>(static_cast<std::int32_t>(kLabels) + 0xc0 * y + x), at);
    }
    void set_label(std::int32_t x, std::int32_t y, std::uint8_t v, std::uint32_t at) {
        m.w8(static_cast<std::uint32_t>(static_cast<std::int32_t>(kLabels) + 0xc0 * y + x), v, at);
    }
    bool rough(std::int32_t x, std::int32_t y) const {
        return value(rough_ground(m, static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(y))) != 0;
    }
    // the test the fill applies to a cell before looking at its label
    bool fillable(std::int32_t x, std::int32_t y, std::uint32_t at) const {
        if ((ground(m, x, y, at) == 0xf000 ? 1u : 0u) != water_fill()) return false;
        if (ground(m, x, y, at) == 0xe000) return false;
        return !rough(x, y);
    }
    // 0x45ea84 / 0x45ea50: a label met that is not L joins the list once
    void note(std::uint32_t v, std::uint32_t L) {
        if (v == L) return;
        if (std::find(merges.begin(), merges.end(), v) == merges.end()) merges.insert(merges.begin(), v);
    }

    // 0x4808c8 (dir -1) and 0x4809bc (dir +1): extend the span from *x; *x = the last cell written
    void extend(std::int32_t y, std::int32_t& x, std::uint32_t L, int dir) {
        std::int32_t c = x + dir;
        for (;; c += dir) {
            if (c < 0 || c > 0xbf) break;
            if (!fillable(c, y, 0x480915)) break;
            const std::uint8_t v = label(c, y, 0x480969);
            if (v != 0) {
                note(v, L);
                break;
            }
            set_label(c, y, static_cast<std::uint8_t>(L), 0x4809a6);
        }
        x = c - dir;
    }

    // one row of 0x480ab0's three passes: lo..hi on row ny, recursing with dy2
    void row(std::int32_t ny, std::int32_t lo, std::int32_t hi, std::int32_t dy2, std::int32_t xL, std::int32_t xR,
             std::int32_t depth, std::uint32_t L) {
        for (std::int32_t cx = lo; cx <= hi; ++cx) {
            if (!fillable(cx, ny, 0x480b86)) continue;
            const std::uint8_t v = label(cx, ny, 0x480bf1);
            if (v == 0) cx = fill(ny, cx, dy2, xL, xR, depth + 1, L);
            else note(v, L);
        }
    }

    // 0x480ab0: EAX y, EDX x, EBX dy, ECX pL; stack pR, depth, L. Returns the span's right end.
    std::int32_t fill(std::int32_t y, std::int32_t x, std::int32_t dy, std::int32_t pL, std::int32_t pR,
                      std::int32_t depth, std::uint32_t L) {
        if (y < 0 || y > 0xc0) return x;
        if (depth >= 200) return x;
        set_label(x, y, static_cast<std::uint8_t>(L), 0x480aff);
        std::int32_t xL = x, xR = x;
        extend(y, xL, L, -1);  // 0x480b0b
        extend(y, xR, L, +1);  // 0x480b1b
        const std::int32_t ny = y + dy;
        if (clamp_cell(ny) == ny) row(ny, clamp_cell(xL - 1), clamp_cell(xR + 1), dy, xL, xR, depth, L);
        const std::int32_t by = y - dy;
        if (clamp_cell(by) != by) return xR;
        row(by, clamp_cell(xL - 1), clamp_cell(pL + 1), -dy, xL, xR, depth, L);  // 0x480c59
        row(by, clamp_cell(pR - 1), clamp_cell(xR + 1), -dy, xL, xR, depth, L);  // 0x480d9d
        return xR;
    }

    // 0x480ed4: EAX c, EDX r, both clamped first
    std::uint8_t neighbour(std::int32_t c, std::int32_t r) {
        c = clamp_cell(c);
        r = clamp_cell(r);
        if ((ground(m, c, r, 0x480ef4) == 0xf000 ? 1u : 0u) != m.u32(kWaterFill, 0x480f08)) return 0;
        if (ground(m, c, r, 0x480f27) == 0xe000) return 0;
        if (rough(c, r)) return 0;
        return label(c, r, 0x480f5c);
    }

    // 0x480fc4: EAX x, EDX y
    void seed(std::int32_t x, std::int32_t y) {
        m.w32(kWaterFill, ground(m, x, y, 0x480fdb) == 0xf000 ? 1 : 0, 0x480ff6);
        std::uint32_t L = 0;
        for (std::int32_t r = y - 1; r <= y + 1 && L == 0; ++r)  // 0x480f6c
            for (std::int32_t c = x - 1; c <= x + 1 && L == 0; ++c)
                if (!(r == y && c == x)) L = neighbour(c, r);
        if (L == 0) {
            const std::uint8_t last = m.u8(kLastLabel, 0x481008);
            if (last == 0xff) {
                L = 1;
            } else {
                m.w8(kLastLabel, static_cast<std::uint8_t>(last + 1), 0x48101e);
                L = static_cast<std::uint8_t>(last + 1);
            }
        }
        fill(y, x, 1, x, x, 1, L);  // 0x481036
        for (const std::uint32_t old : merges)  // 0x480850 for each node, most recent first
            for (std::uint32_t i = 0; i < 0x9000; ++i)
                if (m.u8(kLabels + i, 0x48085a) == old) m.w8(kLabels + i, static_cast<std::uint8_t>(L), 0x480864);
        merges.clear();
        m.w32(kMergeList, 0, 0x481060);
    }
};

struct Components {
    Memory& m;
    // 0x481544 refills only the old component. Startup uses unlabeled terrain.
    std::uint32_t previous = 0;

    bool eligible(int x, int y, unsigned test, unsigned read) const {
        if (previous) return id(x, y, read) == previous;
        return obstacle(x, y, test) && !id(x, y, read);
    }

    bool obstacle(std::int32_t x, std::int32_t y, std::uint32_t at) const {
        if (ground(m, x, y, at) == 0xe000) return true;
        const auto ux = static_cast<std::uint16_t>(x), uy = static_cast<std::uint16_t>(y);
        return value(cliff_ground(m, ux, uy)) != 0 || value(rough_ground(m, ux, uy)) != 0;
    }
    std::uint32_t id(std::int32_t x, std::int32_t y, std::uint32_t at) const {
        return m.u32(static_cast<std::uint32_t>(static_cast<std::int32_t>(kComponents) + 4 * (0xc0 * y + x)), at);
    }
    void set_id(std::int32_t x, std::int32_t y, std::uint32_t at) {
        m.w32(static_cast<std::uint32_t>(static_cast<std::int32_t>(kComponents) + 4 * (0xc0 * y + x)),
              m.u32(kComponentCount, at), at);
    }
    // 0x48106c (dir -1) and 0x481130 (dir +1)
    void extend(std::int32_t y, std::int32_t& x, int dir) {
        std::int32_t c = x + dir;
        for (;; c += dir) {
            if (c < 0 || c > 0xbf) break;
            if (!eligible(c, y, 0x4810c3, 0x481107)) break;
            set_id(c, y, 0x481115);
        }
        x = c - dir;
    }
    void row(std::int32_t ny, std::int32_t lo, std::int32_t hi, std::int32_t dy2, std::int32_t xL, std::int32_t xR) {
        for (std::int32_t cx = lo; cx <= hi; ++cx)
            if (eligible(cx, ny, 0x481291, 0x4812d1)) cx = fill(ny, cx, dy2, xL, xR);
    }
    // 0x481544 also takes the previous ID above pR on the stack, RET 8.
    // 0x4811f4: EAX y, EDX x, EBX dy, ECX pL; stack pR. Returns the span's right end.
    std::int32_t fill(std::int32_t y, std::int32_t x, std::int32_t dy, std::int32_t pL, std::int32_t pR) {
        if (y < 0 || y > 0xc0) return x;
        set_id(x, y, 0x48122f);
        std::int32_t xL = x, xR = x;
        extend(y, xL, -1);  // 0x48123c
        extend(y, xR, +1);  // 0x481247
        const std::int32_t ny = y + dy;
        if (clamp_cell(ny) == ny) row(ny, xL, xR, dy, xL, xR);
        const std::int32_t by = y - dy;
        if (clamp_cell(by) != by) return xR;
        row(by, xL, pL, -dy, xL, xR);  // 0x48130d
        row(by, pR, xR, -dy, xL, xR);  // 0x4813ae
        return xR;
    }
};

// 0x47fb80
void bridge_spans(Memory& m) {
    for (std::uint32_t k = 0; k < 0x36b0; ++k) m.w8(kSpans + k, 0, 0x47fb95);
    m.w32(kSpanCount, 0, 0x47fb9c);
    const auto lb = [&](std::int32_t x, std::int32_t y, std::uint32_t at) -> std::uint8_t {
        if (clamp_cell(x) != x || clamp_cell(y) != y) return 0;
        return m.u8(static_cast<std::uint32_t>(static_cast<std::int32_t>(kLabels) + 0xc0 * y + x), at);
    };
    const auto water = [&](std::int32_t x, std::int32_t y, std::uint32_t at) -> std::uint8_t {
        return ground(m, x, y, at) == 0xf000 ? 1 : 0;
    };
    for (std::int32_t y = 0; y < 0xc0; ++y)
        for (std::int32_t x = 0; x < 0xc0; ++x) {
            const auto t = static_cast<std::uint16_t>(value(
                thing_at(m, 4, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y))));  // 0x47fbbb
            if (t == 0) continue;
            const std::uint32_t T = kThings + 0x7cu * t;
            const auto tx = static_cast<std::int16_t>(m.u16(T + 4, 0x47fbd5));
            const auto ty = static_cast<std::int16_t>(m.u16(T + 6, 0x47fbde));
            std::uint8_t a = lb(tx, ty, 0x47fc15), b = lb(tx + 1, ty, 0x47fc48), c = lb(tx, ty + 1, 0x47fc78),
                         d = lb(tx + 1, ty + 1, 0x47fcb1);
            std::uint8_t w0 = water(tx, ty, 0x47fcc9), w1 = water(tx + 1, ty, 0x47fcd1),
                         w2 = water(tx, ty + 1, 0x47fcf0), w3 = water(tx + 1, ty + 1, 0x47fd15);
            const std::uint8_t h = m.u8(T + 8, 0x47fd3c) > 2 ? 1 : 0;
            if (h == 0) {
                if (w0) { a = lb(tx, ty - 1, 0x47fd7b); w0 = water(tx, ty - 1, 0x47fd8f); }
                if (w1) { b = lb(tx + 1, ty - 1, 0x47fdd9); w1 = water(tx + 1, ty - 1, 0x47fdf0); }
                if (w2) { c = lb(tx, ty + 2, 0x47fe34); w2 = water(tx, ty + 2, 0x47fe4a); }
                if (w3) { d = lb(tx + 1, ty + 2, 0x47fe9a); w3 = water(tx + 1, ty + 2, 0x47feb4); }
            } else {
                if (w0) { a = lb(tx - 1, ty, 0x47fee8); w0 = water(tx - 1, ty, 0x47fef9); }
                if (w1) { b = lb(tx + 2, ty, 0x47ff3d); w1 = water(tx + 2, ty, 0x47ff52); }
                if (w2) { c = lb(tx - 1, ty + 1, 0x47ff9a); w2 = water(tx - 1, ty + 1, 0x47ffad); }
                if (w3) { d = lb(tx + 2, ty + 1, 0x47fff7); w3 = water(tx + 2, ty + 1, 0x48000e); }
            }
            if (!w0 && a == b && a == c && a == d) continue;  // 0x480026
            // the label of the first corner that is not water, if any
            const auto land = [&](std::uint8_t& out) {
                if (!w0) out = a;
                else if (!w1) out = b;
                else if (!w2) out = c;
                else if (!w3) out = d;
                else return false;
                return true;
            };
            const std::int32_t count = static_cast<std::int32_t>(m.u32(kSpanCount, 0x48004f));
            bool found = false;
            for (std::int32_t i = 0; i < count && !found; ++i) {
                const std::uint32_t R = kSpans + 14u * static_cast<std::uint32_t>(i);
                if (m.u32(R + 0xa, 0x48006f) != h) continue;
                const std::int32_t x0 = m.u16(R, 0x480096), y0 = m.u16(R + 2, 0x480136),
                                   x1 = m.u16(R + 4, 0x48012b), y1 = m.u16(R + 6, 0x48008b);
                const bool open_end = m.u8(R + 9, 0x48009d) == 0;
                if (h == 0 && ty == y1 + 1 && tx == x0 && open_end) {
                    m.w16(R + 6, static_cast<std::uint16_t>(ty + 1), 0x4800a7);
                    std::uint8_t v = 0;
                    if (land(v)) m.w8(R + 9, v, 0x4800e1);
                    found = true;
                } else if (h == 1 && tx == x1 + 1 && ty == y0 && open_end) {
                    m.w16(R + 4, static_cast<std::uint16_t>(tx + 1), 0x48014c);
                    std::uint8_t v = 0;
                    if (land(v)) m.w8(R + 9, v, 0x48017f);
                    found = true;
                } else if (tx >= x0 && ty >= y0 && tx <= x1 && ty <= y1) {
                    found = true;
                }
            }
            if (found) continue;
            const std::uint32_t R = kSpans + 14u * static_cast<std::uint32_t>(count);  // 0x4801d9, no bound
            m.w16(R, static_cast<std::uint16_t>(tx), 0x4801e8);
            m.w16(R + 2, static_cast<std::uint16_t>(ty), 0x4801ef);
            m.w16(R + 4, static_cast<std::uint16_t>(tx + 1), 0x4801f3);
            m.w16(R + 6, static_cast<std::uint16_t>(ty + 1), 0x4801fb);
            m.w32(kSpanCount, static_cast<std::uint32_t>(count + 1), 0x480208);
            m.w32(R + 0xa, h, 0x48020e);
            std::uint8_t v = 0;
            if (!land(v)) v = a ? a : b ? b : c ? c : d;
            m.w8(R + 8, v, 0x480224);
        }
}

// 0x47f9ac
void footprint_labels(Memory& m) {
    for (std::int32_t y = 0; y < 0xc0; ++y)
        for (std::int32_t x = 0; x < 0xc0; ++x) {
            const auto t = static_cast<std::uint16_t>(
                value(typed_thing_at(m, 5, 5, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y))));
            if (t == 0) continue;
            if (ground(m, x, y, 0x47f9ee) == 0xf000) continue;
            const std::uint8_t v = m.u8(static_cast<std::uint32_t>(kLabels + 0xc0 * y + x), 0x47fa08);
            const std::uint32_t T = kThings + 0x7cu * t;
            const std::int32_t tx = static_cast<std::int16_t>(m.u16(T + 4, 0x47fa26));
            const std::int32_t ty = static_cast<std::int16_t>(m.u16(T + 6, 0x47fa17));
            const auto at = [&](std::int32_t cx, std::int32_t cy) {
                return static_cast<std::uint32_t>(static_cast<std::int32_t>(kLabels) + 0xc0 * cy + cx);
            };
            m.w8(at(tx, ty), v, 0x47fa38);
            m.w8(at(tx + 1, ty), v, 0x47fa3f);
            m.w8(at(tx, ty + 1), v, 0x47fa46);
            m.w8(at(tx + 1, ty + 1), v, 0x47fa4d);
        }
}

}  // namespace

Passage rough_ground(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    try {
        const std::uint16_t g = memory.u16(kThingMap + 0x180u * y + 2u * x, 0x424f62) & 0xf800;
        return {g >= 0x6000 && g <= 0xd800 ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage cliff_ground(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    try {
        const std::uint16_t g = memory.u16(kThingMap + 0x180u * y + 2u * x, 0x424f22) & 0xf800;
        return {g == 0x3000 || g == 0x3800 ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage typed_thing_at(const Memory& memory, std::uint8_t type, std::uint8_t subtype, std::uint8_t x, std::uint8_t y) {
    try {
        if (x >= 0xc0 || y >= 0xc0) return {0, 0};
        std::uint16_t i = memory.u16(kThingMap + 0x180u * y + 2u * x, 0x424059) & 0x7ff;
        for (;;) {  // 0x424068
            const std::uint32_t T = kThings + 0x7cu * i;
            const std::uint8_t t = memory.u8(T + 1, 0x424070);
            if (t == 0) break;
            if (t == type && memory.u8(T, 0x42407e) == subtype) break;
            i = memory.u16(T + 0xe, 0x424092);
        }
        if (i == 0) return {0, 0};
        if (memory.u8(kThings + 0x7cu * i + 0x10, 0x4240b7) & 0x20) return {0, 0};
        if (static_cast<std::uint8_t>(type - 1) > 7) return {0, 0};
        if (type != 5) throw Unmapped{0x4240d7};  // the other branches are not ported
        return {i, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

namespace {

std::uint8_t span_label(Memory& m, std::uint32_t point, std::uint32_t field, std::uint32_t base) {
    const std::int32_t n = static_cast<std::int32_t>(m.u32(kSpanCount, base + 0x7));
    const std::int32_t x = static_cast<std::int16_t>(point), y = static_cast<std::int16_t>(point >> 16);
    std::uint8_t label = 0;
    for (std::int32_t i = 0; i < n; ++i) {
        const std::uint32_t s = kSpans + 0xe * static_cast<std::uint32_t>(i);
        if (x < m.u16(s, base + 0x24) || x > m.u16(s + 4, base + 0x2d)) continue;
        if (y < m.u16(s + 2, base + 0x3d) || y > m.u16(s + 6, base + 0x47)) continue;
        label = m.u8(s + field, base + 0x4f);
        break;
    }
    m.w32(kSpanCount, static_cast<std::uint32_t>(n), base + 0x5e);
    return label;
}

// 0x48034c: the edge entries {label, span} of each node, kept ascending.
struct Edge {
    std::uint8_t label;
    std::uint32_t span;
};

void add_edge(std::vector<std::vector<Edge>>& nodes, std::uint8_t a, std::uint8_t b, std::uint32_t i) {
    if (b == a) return;  // 0x48037a: both blocks freed
    auto& first = nodes[a];
    auto at = std::find_if(first.begin(), first.end(), [&](const Edge& e) { return b <= e.label; });
    if (at != first.end() && at->label == b) return;  // 0x4803cf: the duplicate is dropped
    if (b >= nodes.size()) throw Unmapped{0x480456};  // n1 is linked; b's node is past the array
    first.insert(at, Edge{b, i});
    auto& second = nodes[b];
    auto at2 = std::find_if(second.begin(), second.end(), [&](const Edge& e) { return a <= e.label; });
    if (at2 != second.end() && at2->label == a) throw Unmapped{0x48047b};  // n1 left dangling
    second.insert(at2, Edge{a, i});
}

}  // namespace

Passage span_start_label(Memory& memory, std::uint32_t point) {
    try {
        return {span_label(memory, point, 8, 0x47faa8), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage span_end_label(Memory& memory, std::uint32_t point) {
    try {
        return {span_label(memory, point, 9, 0x47fb14), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage regions_linked(const Memory& memory, std::uint8_t a, std::uint8_t b) {
    try {
        if (a == b) return {1, 0};
        if (a == 0 || b == 0) return {0, 0};
        const std::uint8_t n = memory.u8(kLastLabel, 0x48052e);
        if (a > n || b > n) return {0, 0};
        std::vector<std::vector<Edge>> nodes(n + 1u);
        std::vector<std::uint32_t> visited(n + 1u, 0);
        for (std::uint32_t r = 1; static_cast<std::int32_t>(r) <= memory.u8(kLastLabel, 0x480642); ++r) {
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(memory.u32(kSpanCount, 0x48061b)); ++i) {
                const std::uint32_t s = kSpans + 0xe * static_cast<std::uint32_t>(i);
                const std::uint8_t start = memory.u8(s + 8, 0x4805de);
                if (start == r) {
                    add_edge(nodes, static_cast<std::uint8_t>(r), memory.u8(s + 9, 0x4805f6), static_cast<std::uint32_t>(i));
                } else if (memory.u8(s + 9, 0x480600) == r) {
                    add_edge(nodes, static_cast<std::uint8_t>(r), start, static_cast<std::uint32_t>(i));
                }
            }
        }
        // The queue marks a label visited when it reaches the head, so duplicates can wait in it.
        std::vector<std::uint32_t> queue;
        std::size_t head = 0;
        visited[a] = 1;
        for (const Edge& e : nodes[a]) queue.push_back(e.label);
        if (head < queue.size()) visited[queue[head]] = 1;
        while (head < queue.size() && visited[b] == 0) {
            for (const Edge& e : nodes[queue[head]])
                if (visited[e.label] == 0) queue.push_back(e.label);
            ++head;
            while (head < queue.size() && visited[queue[head]] != 0) ++head;
            if (head < queue.size()) visited[queue[head]] = 1;
        }
        return {visited[b] != 0 ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage cells_connected(Memory& memory, std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) {
    try {
        Memory& m = memory;
        if (clamp_cell(x0) != x0 || clamp_cell(y0) != y0 || clamp_cell(x1) != x1 || clamp_cell(y1) != y1)
            return {0, 0};
        const auto R = [&](std::int32_t x, std::int32_t y, std::uint32_t at) -> std::uint8_t {
            if (clamp_cell(x) != x || clamp_cell(y) != y) return 0;
            return m.u8(static_cast<std::uint32_t>(static_cast<std::int32_t>(kLabels) + 0xc0 * y + x), at);
        };
        const auto B = [&](std::int32_t x, std::int32_t y, std::uint32_t at) {
            return m.u32(static_cast<std::uint32_t>(static_cast<std::int32_t>(kComponents) + 4 * (0xc0 * y + x)), at) != 0;
        };
        const auto bfs = [&](std::uint8_t a, std::uint8_t b) { return value(regions_linked(m, a, b)) != 0; };
        const auto label = [&](Passage p) { return static_cast<std::uint8_t>(value(p)); };
        const auto thing = [&](std::uint8_t type, std::int32_t x, std::int32_t y) {
            return static_cast<std::uint16_t>(
                value(thing_at(m, type, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y))));
        };
        const auto pack = [](std::int32_t x, std::int32_t y) {
            return (static_cast<std::uint32_t>(x) & 0xffff) | (static_cast<std::uint32_t>(y) << 16);
        };
        const std::uint32_t p0 = pack(x0, y0), p1 = pack(x1, y1);
        const std::uint8_t r1 = R(x1, y1, 0x481a20), r0 = R(x0, y0, 0x481a60);
        if (r0 == r1) return {1, 0};
        if (thing(4, x0, y0) != 0) {  // 0x481ab7: P0 on a bridge
            const std::uint8_t e0a = label(span_start_label(m, p0)), e0b = label(span_end_label(m, p0));
            if (thing(4, x1, y1) != 0) {
                const std::uint8_t e1a = label(span_start_label(m, p1)), e1b = label(span_end_label(m, p1));
                if (B(x1, y1, 0x481b20) || B(x0, y0, 0x481b30)) return {0, 0};
                if (e1a && e0a && !bfs(e1a, e0a)) return {0, 0};
                if (e1a && e0b && !bfs(e1a, e0b)) return {0, 0};
                if (e1b && e0a && !bfs(e1b, e0a)) return {0, 0};
                if (!e1b || !e0b) return {1, 0};
                return {bfs(e1b, e0b) ? 1u : 0u, 0};
            }
            if (B(x0, y0, 0x481bc6)) return {0, 0};
            if (e0a && !bfs(r1, e0a)) return {0, 0};
            if (!e0b) return {1, 0};
            return {bfs(r1, e0b) ? 1u : 0u, 0};
        }
        if (thing(4, x1, y1) != 0) {  // 0x481c2a: only P1 on a bridge
            const std::uint8_t e1a = label(span_start_label(m, p1)), e1b = label(span_end_label(m, p1));
            if (B(x1, y1, 0x481c40)) return {0, 0};
            if (e1a && !bfs(e1a, r0)) return {0, 0};
            if (!e1b) return {1, 0};
            return {bfs(e1b, r0) ? 1u : 0u, 0};
        }
        const auto where = [&](std::uint16_t h, std::uint32_t at) {
            const std::uint32_t T = kThings + 0x7cu * h;
            return std::pair<std::int32_t, std::int32_t>{static_cast<std::int16_t>(m.u16(T + 4, at)),
                                                         static_cast<std::int16_t>(m.u16(T + 6, at + 0xa))};
        };
        if (thing(3, x0, y0) != 0) {  // 0x481ca0: a car at P0; looked up again
            const auto [X, Y] = where(thing(3, x0, y0), 0x481cba);
            for (std::int32_t cx = X - 1; cx <= X + 2; ++cx)
                for (std::int32_t cy = Y - 1; cy <= Y + 2; ++cy) {
                    const std::uint8_t lab = R(cx, cy, 0x481d00);
                    if (lab != 0 && bfs(r1, lab)) return {1, 0};
                }
            return {0, 0};
        }
        const std::uint16_t f = thing(5, x0, y0);
        if (f != 0 && m.u8(kThings + 0x7cu * f, 0x481d61) == 5) {  // 0x481d6e: a type-5 subtype-5 footprint
            const auto [X, Y] = where(f, 0x481d6e);
            const std::uint8_t l00 = R(X, Y, 0x481da2), l10 = R(X + 1, Y, 0x481df5), l01 = R(X, Y + 1, 0x481e48),
                               l11 = R(X + 1, Y + 1, 0x481e9c);
            return {(bfs(r1, l00) || bfs(r1, l10) || bfs(r1, l01) || bfs(r1, l11)) ? 1u : 0u, 0};
        }
        if (B(x0, y0, 0x481f10)) return {0, 0};
        return {bfs(r1, r0) ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage remove_obstacle(Memory& memory, int x, int y) {
    try {
        Components components{memory};
        components.previous = components.id(x, y, 0x4816c6);
        memory.w32(kComponents + 4 * (192 * y + x), 0, 0x4816d1);
        if (!components.previous) return {0, 0};
        bool first = true;
        for (unsigned dir = 0; dir < 8; dir += 2) {
            const int nx = x + static_cast<std::int16_t>(memory.u16(0x4b3ac4 + 4 * dir, 0x4816eb));
            const int ny = y + static_cast<std::int16_t>(memory.u16(0x4b3ac6 + 4 * dir, 0x4816fa));
            if (clamp_cell(nx) != nx || clamp_cell(ny) != ny ||
                components.id(nx, ny, 0x481724) != components.previous) continue;
            // The first neighbor keeps its label, even if a later fill reaches it.
            if (first) {
                first = false;
                continue;
            }
            memory.w32(kComponentCount, memory.u32(kComponentCount, 0x481736) + 1, 0x481746);
            components.fill(ny, nx, 1, nx, nx);
        }
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage build_region_maps(Memory& memory) {
    try {
        memory.w8(kLastLabel, 0, 0x48178a);
        memory.w32(kComponentCount, 0, 0x481795);
        for (std::uint32_t k = 0; k < 0x9000; ++k) memory.w8(kLabels + k, 0, 0x48179b);
        for (std::uint32_t k = 0; k < 0x24000; ++k) memory.w8(kComponents + k, 0, 0x4817ae);
        Regions regions{memory, {}};
        Components components{memory};
        for (std::int32_t y = 0; y < 0xc0; ++y)
            for (std::int32_t x = 0; x < 0xc0; ++x) {
                const auto ux = static_cast<std::uint16_t>(x), uy = static_cast<std::uint16_t>(y);
                if (ground(memory, x, y, 0x4817cb) != 0xe000 && value(rough_ground(memory, ux, uy)) == 0 &&
                    memory.u8(static_cast<std::uint32_t>(kLabels + 0xc0 * y + x), 0x4817fb) == 0)
                    regions.seed(x, y);  // 0x481809
                const bool obstacle = ground(memory, x, y, 0x48180e) == 0xe000 ||
                                      value(cliff_ground(memory, ux, uy)) != 0 ||
                                      value(rough_ground(memory, ux, uy)) != 0;
                if (obstacle && memory.u32(static_cast<std::uint32_t>(kComponents + 4 * (0xc0 * y + x)), 0x481848) == 0) {
                    memory.w32(kComponentCount, memory.u32(kComponentCount, 0x481856) + 1, 0x481862);
                    components.fill(y, x, 1, x, x);  // 0x48186a
                }
            }
        bridge_spans(memory);       // 0x481897
        footprint_labels(memory);   // 0x48189c
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
