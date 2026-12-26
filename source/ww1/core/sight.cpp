#include "core/main_menu.hpp"
#include "core/ai_block.hpp"
#include "core/passability.hpp"
#include <algorithm>

namespace ww1 {
namespace {
struct Sight {
    Memory& m;
    Heap& heap;
    Surface8& map;
    MainMenu& screen;

    unsigned bit(int x) const { return m.u32(0x4b3bac + 4 * (x & 31), 0x42a4dc); }
    static unsigned offset(int x, int y) { return 12 * y + 4 * (x / 32); }

    void clear_center(unsigned base, int x, int y) {
        const auto a = base + offset(x / 2, y / 2);
        m.w32(a, m.u32(a, 0x42a4dc) & ~bit(x / 2), 0x42a4dc);
    }

    // 0x42a896 and 0x42ad50. The interior loop advances the unaligned x.
    void clear_row(unsigned base, int y, int left, int right, int mode) {
        auto pos = offset(left, y);
        auto apply = [&](unsigned mask) {
            if (mode == 1) mask &= m.u32(0x544d10 + pos, 0x42a896);
            if (mode == 2) mask &= ~m.u32(0x544d10 + pos, 0x42a896);
            m.w32(base + pos, m.u32(base + pos, 0x42a896) & ~mask, 0x42a896);
            pos += 4;
        };
        const auto first = m.u32(0x4b3b28 + 4 * (32 - (left & 31)), 0x42a896);
        const auto last = ~m.u32(0x4b3b28 + 4 * (31 - (right & 31)), 0x42a896);
        if (left / 32 == right / 32) return apply(first & last);
        apply(first);
        while ((left += 32) < right) apply(~0u);
        apply(last);
    }

    // 0x47bc68
    void invalidate(int left, int right, int y) {
        for (int x = left; x <= right; ++x) {
            const unsigned key = 192 * x + y;
            unsigned link = 0x4b9c1c + 4 * ((29 * key + 431) % 2048 % 500);
            while (auto node = m.u32(link, 0x47bcbe)) {
                if (m.u32(node, 0x47bcc8) == key) {
                    m.w32(link, m.u32(node + 16, 0x47bccc), 0x47bccf);
                    heap.free(node);
                    break;
                }
                link = node + 16;
            }
        }
    }

    // 0x42a578
    void reveal(int y, int left, int right, int mode) {
        invalidate(2 * left, 2 * right + 1, 2 * y);
        invalidate(2 * left, 2 * right + 1, 2 * y + 1);
        for (int x = 2 * left; x <= 2 * right + 1; ++x) {
            const unsigned ground = 0x4f1f28 + 768 * y + 2 * x;
            const auto a = 0x556410 + offset(x / 2, y);
            if (!(x & 1) && !(m.u32(a, 0x42a685) & bit(x / 2))) {
                const auto tile = m.u16(0x4d5b78 + 2 * (96 * y + x / 2), 0x42a685);
                auto color = m.u8(0x4b3c2d + m.u8(0x4da4e0 + ((tile >> 2) & 15), 0x42a685), 0x42a685);
                for (int delta : {0, 2, 384, 386})
                    if ((m.u16(ground + delta, 0x42a685) & 0xf800) == 0xe000) color = 0;
                map.pixels[y * map.width + x / 2] = color;
                m.w32(a, m.u32(a, 0x42a795) | bit(x / 2), 0x42a795);
            }
            for (auto cell : {ground, ground + 384}) {
                const auto value = m.u16(cell, 0x42a7d8);
                switch (value & 0xf800) {
                case 0x1000: case 0x1800: case 0x4000: case 0x4800:
                    m.w16(cell, value + 0x1000, 0x42a7d8);
                    screen.redraw_cell(x, 2 * y + (cell != ground));
                }
            }
        }
        clear_row(0x545190, y, left, right, mode);
    }

    int terrain_mode(int x, int y, bool vehicle) {
        const int last = vehicle ? 190 : 191;
        const int edge = (y == 0) | ((y == last) << 1) | ((x == 0) << 2) | ((x == last) << 3);
        auto classify = [&](std::initializer_list<int> offsets) {
            unsigned count = 0;
            for (int d : offsets)
                count += (m.u16(0x4f1f28 + 384 * y + 2 * x + d, vehicle ? 0x43f266 : 0x439e78) & 0xf800) < 0x1000;
            return count == offsets.size() ? 1 : count == 0 ? 2 : 0;
        };
        if (vehicle) {
            // 0x43f2cf..0x43f682. The first matching edge mask wins.
            // The interior scan ends on the second footprint row.
            if (edge & 5) return classify({4,388,766,768,770,772});
            if (edge & 9) return classify({-2,382,766,768,770,772});
            if (edge & 6) return classify({-384,-382,-380,4,388,772});
            if (edge & 10) return classify({-386,-384,-382,-2,382,766});
            return classify({-386,-384,-382,-380,-2,4,382,384,386,388});
        }
        if (edge & 5) return classify({2,382,384,386});
        if (edge & 9) return classify({-2,382,384,386});
        if (edge & 6) return classify({-384,-382,2,386});
        if (edge & 10) return classify({-386,-384,-2,382});
        return classify({-386,-384,-382,-2,2,382,384,386});
    }

    // 0x429bc8, AL x, DL y, AL result, plain RET. A zero kind
    // terminates the cell chain. Only the head is masked to eleven bits.
    unsigned occupants(std::uint8_t x, std::uint8_t y) const {
        if (x >= 192 || y >= 192) return 0;
        unsigned id = m.u16(0x4f1f28 + 2 * (192 * y + x), 0x429bf1) & 0x7ff;
        unsigned mask = 0;
        for (;;) {
            const auto thing = 0x5044a0 + 124 * id;
            if (!m.u8(thing + 1, 0x429c06)) return mask;
            const auto flags = m.u8(thing + 16, 0x429c0e);
            const auto player = m.u8(thing + 24, 0x429c14);
            if (!(flags & 0x20) && player && player <= 8) mask |= 1u << (player - 1);
            id = m.u16(thing + 14, 0x429c3b);
        }
    }

    // 0x429c4c, EAX and EDX coarse corners, EBX fine position,
    // CX one-based player. Plain RET. Update the exploration bits
    // before checking whether the four visit stamps are current.
    void ai_rect(unsigned owner, int l, int t, int r, int b, int fine_x, int fine_y) {
        const unsigned base = 0x580a80 + 0x7628 * owner;
        for (int y = t; y <= b; ++y)
            for (int x = l; x <= r; ++x) {
                const auto a = base + 0x6c09 + offset(x, y);
                m.w32(a, m.u32(a, 0x429c4c) | bit(x), 0x429c4c);
            }
        const auto stamp = m.u16(0x556890, 0x429dd9);
        const auto current = [&](int x, int y) {
            return m.u16(base + 9 + 2 * (x + 96 * y), 0x429bbd) == stamp;
        };
        if (current(l,t) && current(l,b) && current(r,t) && current(r,b)) return;

        const auto house = [&](int x, int y) {
            const auto result = thing_at(m, 1, x, y);
            if (result.unported) throw Unmapped{result.unported};
            return result.value;
        };
        const auto mask = owner && owner <= 8 ? 1u << (owner - 1) : 0;
        const auto origin = house(fine_x, fine_y);
        for (int y = t; y <= b; ++y) {
            for (int x = l; x <= r; ++x) {
                const auto cell = 96 * y + x;
                const auto building = house(2 * x, 2 * y);
                if (!building || building == origin) m.w16(base + 9 + 2 * cell, stamp, 0x429f54);
                // A different building suppresses only the stamp. The
                // occupants are replaced for every 2x2 block in the scan.
                auto players = mask | occupants(2 * x, 2 * y);
                players |= occupants(2 * x, 2 * y + 1);
                players |= occupants(2 * x + 1, 2 * y);
                players |= occupants(2 * x + 1, 2 * y + 1);
                m.w8(base + 0x4809 + cell, players, 0x429fce);
            }
        }
    }

    void spell(unsigned thing) {
        const auto owner = m.u8(thing + 24, 0x455ca8);
        const bool local = owner == m.u8(0x4b342c, 0x455ca2);
        // 0x455be0, EAX thing, DX x, BX y, CX radius. Plain RET.
        const int x = static_cast<std::int16_t>(m.u16(thing + 4, 0x455e80));
        const int y = static_cast<std::int16_t>(m.u16(thing + 6, 0x455e7d));
        const auto upper = [](int v) { return (v + 11) / 2 > 96 ? 95 : (v + 11) / 2; };
        const int top = std::max(0, (y - 10) / 2), bottom = upper(y);
        const int left = std::max(0, (x - 10) / 2), right = upper(x);
        for (int row = top; row <= bottom; ++row) {
            const int cut = row == top || row == bottom;
            if (local) reveal(row, left + cut, right - cut, 0);
            if (owner) {
                m.w8(0x4b3c2c, 0, 0x42adaa);
                clear_row(0x545610 + 0x1680 * (owner - 1) + 4 * 0x480, row, left + cut, right - cut, 0);
            }
        }
    }

    void visit(unsigned id, unsigned thing) {
        const auto kind = m.u8(thing + 1, 0x429409);
        const auto sub = m.u8(thing, 0x429481);
        const auto flags = m.u8(thing + 16, 0x429445);
        const auto owner = m.u8(thing + 24, 0x4294c6);
        const bool local = owner == m.u8(0x4b342c, 0x4294c0);
        // 0x43f848, AX vehicle, DX x, BX y, CL 2, RET. The owner
        // check at 0x43f22f precedes either visibility update.
        if (kind != 1 && ((kind != 2 && kind != 3 && !(kind == 8 && local)) || (flags & 32))) return;
        const int x = static_cast<std::int16_t>(m.u16(thing + 4, 0x42942d));
        const int y = static_cast<std::int16_t>(m.u16(thing + 6, 0x42942a));
        int radius, w = 1, h = 1;
        unsigned spell = 0, state = 0;
        if (kind == 3) {
            // 0x43f900 -> 0x43f1a4. EAX/EDX bounds, EBX position,
            // CL edge bits, owner on stack, RET 4.
            radius = 5;
            w = h = 2;
        } else if (kind == 1) {
            const auto type = 0x4b5e4c + 24 * sub;
            const auto health = house_health(m, id);
            if (health.unported) throw Unmapped{health.unported};
            radius = m.u8(type + 0x17 - health.value / 2, 0x44b070);
            w = m.u8(type + 8, 0x44b070);
            h = m.u8(type + 7, 0x44b070);
        } else {
            const auto unit = 0x4ea7a0 + 120 * m.u16(thing + 2, 0x429451);
            const auto action = m.u8(thing + 0x1b, 0x429472);
            if (kind == 2) {
                spell = m.u8(unit + 0x1e, 0x429458);
                if (action == 6 || action == 3 || m.u8(0x4b3c38 + 32 * sub, 0x429488) == 1) spell = 4;
                spell = std::min(4u, spell + ((m.u8(unit + 0x23, 0x4294a6) & 4) != 0));
            }
            radius = action == 3 ? 12 : m.u8(unit + 0x1c, 0x43a4c8);
            state = m.u8(unit + 0x15, 0x43a4c8);
            if (kind == 8 && ((flags & 2) || state == 5)) state = 0x55;
        }
        const int l = (x - radius) / 2, t = (y - radius) / 2;
        const int r = (x + radius + w - 1) / 2, b = (y + radius + h - 1) / 2;
        const int left = std::max(l, 0), top = std::max(t, 0);
        const int right = std::min(r, 95), bottom = std::min(b, 95);
        if (local && kind != 1) clear_center(0x545190, x, y);
        // Only 0x439f52 checks owner - 1 against 8. Houses at
        // 0x44b1fa and vehicles at 0x43f22f accept any nonzero owner.
        const auto check = kind == 1 ? 0x44b210 : kind == 3 ? 0x43f244 : 0x439f62;
        if (!local && owner && (owner <= 8 || kind == 1 || kind == 3) &&
            (m.u8(0x544194 + 257 * (owner - 1), check) & 8))
            ai_rect(owner, left, top, right, bottom, x, y);
        if (!local && kind == 3) return;
        const unsigned plane = spell && owner && owner <= 8 ?
            0x545610 + 0x1680 * (owner - 1) + 0x480 * (spell - 1) : 0;
        if (plane) {
            clear_center(plane, x, y);
            m.w8(0x4b3c2c, 0, 0x42adaa);
        }
        const int mode = kind == 1 || state == 0x55 ? 0 : terrain_mode(x, y, kind == 3);
        for (int row = top; row <= bottom; ++row) {
            const bool cut = row == t || row == b;
            const int first = left + (cut && l >= 0), last = right - (cut && r <= 95);
            if (local) reveal(row, first, last, mode);
            if (plane) clear_row(plane, row, first, last, mode);
        }
    }
};
}  // namespace

void MainMenu::update_sight() {
    Sight sight{memory, heap, map_surface, *this};
    for (auto id = memory.u16(0x4b26d0, 0x4293f2); id;) {
        const unsigned thing = 0x5044a0 + 124 * id;
        // 0x455e44, EAX thing, DX id. Subtypes 0 and 2 share 0x455e70.
        const auto sub = memory.u8(thing, 0x429523);
        if (memory.u8(thing + 1, 0x429409) == 7 && (sub == 0 || sub == 2)) {
            if (memory.u8(thing + 20, 0x455e70) & 1) remove_item(id);
            else sight.spell(thing);
            if (!(memory.u8(0x542530, 0x455edc) & 1))
                memory.w8(thing + 8, (memory.u8(thing + 8, 0x455ee5) + 1) & 3, 0x455eec);
        } else sight.visit(id, thing);
        id = memory.u16(thing + 0x4d, 0x42956a);
    }
}
}  // namespace ww1
