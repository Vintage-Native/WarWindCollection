#include "core/world_draw.hpp"
#include "core/main_menu.hpp"
#include "core/ai_block.hpp"
#include "core/things.hpp"
#include <algorithm>

namespace ww1 {
// 0x42e1dc and 0x42e24c, AX id, DL column, BL row. Both
// callers consume the low word of the resulting pixel coordinate.
int unit_pixel(const Memory& m, unsigned t, bool y) {
    const int tile = m.u8(t + (y ? 6 : 4), 0x420707);
    const int origin = m.u8(y ? 0x5440e4 : 0x5440e5, 0x42e1e2);
    int pixel = 24 * (tile - origin) - (y ? 88 : 147);
    const auto phase = m.u8(t + 9, 0x42e21d);
    if ((m.u8(t + 16, 0x42e217) & 2) && phase) {
        // 0x423200, AX unit, DL direction, BL one-based phase.
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x423239);
        // 0x42321e and 0x423226 use the default table for kinds 3 and 8,
        // even though the caller fetched direction from the unit slot.
        const auto speed = m.u8(t + 1, 0x423214) == 2 ? m.u8(u + 89, 0x42324d) : 0;
        const auto table = speed < 4 || speed >= 20 ? 0x4b3910 : speed < 6 ? 0x4b3590 :
                           speed < 8 ? 0x4b3670 : speed < 10 ? 0x4b3750 : 0x4b3830;
        const auto entry = table + 28 * m.u8(u + 20, 0x42e210) + 4 * (phase - 1);
        pixel += m.u16(entry + (y ? 2 : 0), y ? 0x42e2ad : 0x42e23b);
    }
    return static_cast<std::int16_t>(pixel);
}

// 0x42a494, AX and DX are the coarse coordinates.
bool fog_at(const Memory& m, unsigned x, unsigned y) {
    return (m.u32(0x545190 + 4 * (3 * y + x / 32), 0x42a4cc) &
            m.u32(0x4b3bac + 4 * (x & 31), 0x42a4d3)) != 0;
}

// Shared by the terrain copy and the foreground pass at 0x419753.
unsigned ground_frame(unsigned frame, bool fog) {
    if (fog && (frame == 2 || frame == 3 || frame == 8 || frame == 9)) return frame - 2;
    if (frame >= 3 && frame <= 5) return 2;
    if (frame >= 9 && frame <= 11) return 8;
    return frame;
}

// 0x42aa9c. The highest cleared plane determines the mask.
unsigned spell_mask(const Memory& m, int player, unsigned tier, unsigned x, unsigned y) {
    if (player == -1) return 0;
    const auto bit = m.u32(0x4b3bac + 4 * (x & 31), 0x42aad9);
    const auto base = 0x545610 + 0x1680 * player + 4 * (3 * y + x / 32);
    int level = 5;
    while (level && (m.u32(base + (level - 1) * 0x480, 0x42ab10) & bit)) --level;
    return ((1u << (level + 1)) - 1) & static_cast<std::uint16_t>(1u << (tier & 31));
}

namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

int word(const Memory& m, unsigned a) { return static_cast<std::int16_t>(m.u16(a, 0x429134)); }
unsigned thing(unsigned id) { return 0x5044a0 + 124 * id; }
unsigned unit(const Memory& m, unsigned t) { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x42d34c); }

}  // namespace

// 0x423830, EAX thing pointer, EDX selects the local spell check.
unsigned unit_status(const Memory& m, unsigned t, bool check) {
    unsigned level = 0;
    if (!(m.u8(t + 17, 0x423835) & 16)) {
        if (m.u8(t + 27, 0x42383f) == 1) {
            if (m.u8(t + 38, 0x423845) != m.u8(0x4b342c, 0x423848)) return 4;
        } else if (m.u8(t + 1, 0x42385a) == 2 && m.u8(t + 24, 0x423860) < 9) {
            level = std::min<unsigned>(4, m.u8(unit(m, t) + 30, 0x423873));
        }
    }
    if (check && spell_mask(m, m.u8(0x4b342c, 0x4238b3) - 1, level,
                            (word(m,t + 4) / 2) & 0xffff, (word(m,t + 6) / 2) & 0xffff)) return 0;
    return level;
}

namespace {
// 0x44af98. The upper bounds exclude the coarse cell at (origin + size) / 2.
bool house_fog(const Memory& m, unsigned type, unsigned x, unsigned y) {
    const unsigned right = std::min(96u, (x + m.u8(type + 8, 0x44afd9)) / 2);
    const unsigned bottom = std::min(96u, (y + m.u8(type + 7, 0x44b005)) / 2);
    for (unsigned row = y / 2; row < bottom; ++row)
        for (unsigned col = x / 2; col < right; ++col)
            if (!fog_at(m, col, row)) return false;
    return true;
}
}  // namespace

// 0x44c674, AL and DL tile coordinates. Return the house id only at
// its origin and only after testing the door and all interior cells.
unsigned house_cover(const Memory& m, std::uint8_t x, std::uint8_t y) {
    const auto id = take(thing_at(m, 1, x, y));
    if (!id) return 0;
    const auto t = thing(id);
    if (x != word(m, t + 4) || y != word(m, t + 6) || take(house_health(m, id)) == 4) return 0;
    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x44c6dc);
    const auto local = m.u8(0x4b342c, 0x44c744);
    auto occupied = [&](int col, int row, bool inside) {
        const bool ours = inside && m.u8(t + 24, 0x44c859) == local;
        if (const auto hit = take(thing_at(m, 2, col, row))) {
            const auto other = thing(hit);
            if (m.u8(unit(m, other) + 21, 0x44c83e) != 0x55 &&
                (ours || m.u8(other + 24, 0x44c84d) == local)) return true;
        }
        if (const auto car = take(thing_at(m, 3, col, row))) {
            const auto owner = m.u8(thing(car) + 24, 0x44c88e);
            return owner == local || ours || (inside && !owner);
        }
        return false;
    };
    if (occupied(x + m.u8(type + 3, 0x44c710), y + m.u8(type + 5, 0x44c713), false)) return 0;
    for (int col = x + 1; col < x + m.u8(type + 8, 0x44c900) - 1; ++col)
        for (int row = y + 1; row < y + m.u8(type + 7, 0x44c8d1) - 1; ++row)
            if (spell_mask(m, local - 1, 5, col / 2, row / 2) || occupied(col, row, true)) return 0;
    return id;
}

// 0x4443a0 appends a 36-byte node, preserving order within each bucket.
static unsigned append_node(Memory& m, unsigned header, int index) {
    const auto count = m.u32(header + 8, 0x4443a4);
    m.w32(header + 8, count + 1, 0x4443b1);
    const auto node = m.u32(header + 16, 0x4443b7) + 36 * count;
    const auto bucket = m.u32(header + 12, 0x4443bf) + 8 * index;
    if (!m.u32(bucket, 0x4443c7)) m.w32(bucket, node, 0x4443cc);
    else m.w32(m.u32(bucket + 4, 0x4443d0), node, 0x4443d3);
    m.w32(bucket + 4, node, 0x4443d5);
    return node;
}

// 0x4214c0 takes EAX thing. On frame multiples of 15 the forward
// byte copies propagate the first entry before restoring the saved last.
void queue_marker(Memory& m, unsigned t) {
    if (static_cast<std::int32_t>(m.u32(0x542530, 0x4214cb)) % 15 == 0) {
        const auto last = m.u8(0x4b341f, 0x4214e0);
        for (unsigned i = 1; i <= 12; ++i)
            m.w8(0x4b3413 + i, m.u8(0x4b3412 + i, 0x4214e9), 0x4214ef);
        m.w8(0x4b3413, last, 0x4214fa);
    }
    auto tier = unit_status(m, t, true);
    const auto owner = m.u8(t + 24, 0x42150c);
    const auto local = m.u8(0x4b342c, 0x42150f);
    const auto kind = m.u8(t + 1, 0x421541);
    if (owner == local) tier = 0;
    if (tier == 4 || (kind == 2 && tier && tier != 2)) return;
    int width = 1, height = 1;
    if (kind == 1) {
        const auto type = 0x4b5e4c + 24 * m.u8(t, 0x4215de);
        width = m.u8(type + 8, 0x421670);
        height = m.u8(type + 7, 0x42165b);
    } else if (kind == 3) width = height = 2;
    else if (kind != 2) return;
    const auto priority = m.u8(0x4b3413 + owner, 0x42158f);
    const auto color = m.u8(0x4b3406 + (kind == 2 && tier == 2 ? local : owner), 0x42156c);
    for (int col = 0; col < width; ++col) {
        for (int row = 0; row < height; ++row) {
            // 0x444570, AX x, DX y, BX color, CX priority, stack list.
            const auto node = append_node(m, 0x5424a4, priority);
            m.w16(node + 4, 4, 0x44458a);
            m.w16(node + 6, 530 + (word(m, t + 4) + col) / 2, 0x44458f);
            m.w16(node + 8, 136 + (word(m, t + 6) + row) / 2, 0x444592);
            m.w16(node + 10, color, 0x444596);
        }
    }
}

// 0x444478 with the main list as the seventh stack argument.
void queue_sprite(Memory& m, unsigned resource, unsigned frame, int x, int y, unsigned flags,
                  int priority, unsigned id, unsigned kind, unsigned key, unsigned owner) {
    const auto index = static_cast<std::int16_t>(priority);
    if (index < 0) return;
    const auto node = append_node(m, 0x5425a0, index);
    m.w16(node + 4, 1, 0x444496);
    m.w16(node + 6, x, 0x44449b);
    m.w16(node + 8, y, 0x44449e);
    m.w32(node + 10, resource, 0x4444a2);
    m.w16(node + 14, frame, 0x4444a9);
    m.w16(node + 16, flags, 0x4444ad);
    m.w16(node + 26, id, 0x4444b5);
    m.w16(node + 18, kind, 0x4444bd);
    m.w32(node + 20, key, 0x4444c5);
    m.w16(node + 24, owner, 0x4444cc);
}

namespace {
// 0x4194c8, AX thing, plain RET. Vehicles extend both exclusive bounds by one at 0x419537.
void foreground(Memory& m, unsigned kind, unsigned type, int x, int y, int left, int top) {
    const bool house = kind == 1;
    const int start = std::clamp(x - left - (house ? 1 : 2), 0, 191);
    const int first = std::clamp(y - top, 0, 191);
    const int extent = kind == 3 ? 4 : 3;
    const int end = std::clamp(x - left + extent + (house ? m.u8(type + 8, 0x41951a) : 0), 0, 191);
    const int bottom = std::clamp(y - top + extent + (house ? m.u8(type + 7, 0x41952a) : 0), 0, 191);
    for (int row = first; row < bottom && row <= 24 && row + top < 192; ++row) {
        for (int col = start; col < end && col <= 26 && col + left < 192; ++col) {
            const auto cell = 0x4f1f28 + 2 * ((row + top) * 192 + col + left);
            const auto frame = ground_frame(m.u16(cell, 0x41971d) >> 11,
                                            fog_at(m, (col + left) / 2, (row + top) / 2));
            if (frame >= 27 || frame == 2 || frame == 8) continue;
            const int priority = 600 - 22 * row - col + (frame < 12 ? 2 : 0);
            if (!priority) continue;
            unsigned flags = col == end - 2 ? 0x20 : col == end - 1 ? 0x100 : 0;
            if (row == bottom - 2) flags |= 0x10;
            if (row == bottom - 1) flags |= 0x80;
            queue_sprite(m, m.u32(0x4b2768, 0x419832), frame, col * 24 - 147, row * 24 - 88,
                         flags, priority, 0, 0, 0, 0);
        }
    }
}

}  // namespace

// 0x42d344, EAX thing pointer. The unit record points back to the thing.
unsigned unit_frame(const Memory& m, unsigned t) {
    const auto id = m.u16(unit(m, t), 0x42d357);
    const auto u = unit(m, thing(id));
    const auto sub = m.u8(t, 0x42d37d);
    const int direction = m.u8(u + 20, 0x42d37f);
    if (sub == 0x42) return 44;  // 0x42d392
    if (sub == 0x3c) return m.u8(t + 8, 0x42d39e);
    const auto state = m.u8(u + 21, 0x42d385);
    const int face = direction < 5 ? direction : 8 - direction;
    if (!m.u8(t + 24, 0x42d3a8)) {
        const auto flags = m.u8(u + 37, 0x42d3b2);
        const bool alive = state != 2 && state != 3;
        if ((flags & 2) && alive) return m.u8(t + 8, 0x42d3d8) ? 44 : 4 * face;
        if (sub == 10 || sub == 7) {
            // 0x42d57f and 0x42d685. Phase 4 maps to -31 + 44.
            if ((flags & 1) && alive) return 44;
            if (state == (sub == 10 ? 0x52 : 0x54)) {
                const auto phase = m.u8(t + 8, sub == 10 ? 0x42d5b4 : 0x42d6ba);
                return phase == 4 ? 13 : (44 + phase) & 255;
            }
        } else if (sub == 8 || sub == 9) {
            return m.u8(t + 8, 0x42d416);
        } else if (sub == 2) {
            const auto phase = m.u8(t + 8, 0x42d424);
            return phase <= 8 ? phase : 0;
        } else if (sub == 4) {
            const int phase = m.u8(t + 8, 0x42d456);
            // 0x42d456..0x42d500. The final four phases run backwards.
            if (state == 1 || state == 0x72)
                return (4 * face + (phase < 4 ? phase : phase < 8 ? phase + 16 : 11 - phase)) & 255;
            return (4 * face + (state == 0x68 ? 3 - phase : 0)) & 255;
        } else if (sub == 6) {
            const int phase = m.u8(t + 8, 0x42d5e1);
            if (state == 2) return (20 + phase) & 255;
            if (m.u8(t + 16, 0x42d5ed) & 2) return (2 * face + phase) & 255;
            if (state == 3) return 21;
            return (10 + 2 * face + phase) & 255;
        }
    }
    // 0x42d735..0x42d743 also use walking frames for stationary
    // units in states 19 through 48, including workers inside a house.
    const bool walking_state = state >= 19 && state <= 48;
    if (state == 0x55) return 34 + face;  // 0x42d6d7..0x42d701
    const auto flags = m.u8(thing(id) + 16, 0x42d72b);
    if (m.u8(0x4b3c38 + 32 * sub, 0x42d709) == 4 && !(flags & 128)) return 44;
    const int stride = sub == 0x45 || sub == 0x43 ? 2 : 4;
    const int phase = m.u8(t + 8, 0x42d98a);
    if ((flags & 2) || walking_state) {
        if (stride == 2) return face * 2 + phase;
    } else {
        if ((flags & 64) || take(find_event(m, id, 0)))
            return face * stride + m.u8(0x4b3c49 + 32 * sub, 0x42d828);
        if (state == 2 || state == 3) {
            const int base = stride == 2 ? 30 : sub == 5 ? 32 : sub == 64 || sub == 65 ? 20 : 40;
            // 0x42d93e holds the last sprite throughout state 3.
            return state == 3 ? base + 3 : (base + phase) & 255;
        }
        // 0x42d83c..0x42d876. State 19 already took the walking branch.
        // Pending requests at 0x42d8a0 and other states fall through to idle.
        const bool action = state == 1 || state == 0x72 || (state >= 11 && state <= 16) ||
                            (state >= 49 && state <= 80) || state == 7 || state == 8;
        if (action && !(m.u8(u + 37, 0x42d8a0) & 32)) {
            return 5 * stride + face * (sub == 5 ? 2 : 4) + phase;
        }
    }
    return (face * stride + (phase <= 3 ? phase : 6 - phase)) & 255;
}

namespace {
// 0x44c940, AX house, AL rubble variant, plain RET. Both drawing
// paths add the variant to the same resource base.
unsigned rubble_resource(const Memory& m, unsigned sub, unsigned pc = 0x44c95f) {
    constexpr unsigned variants[] = {2, 3, 0, 1, 1, 1};
    const auto group = m.u8(0x4b5e4c + 24 * sub, pc);
    return 0x800100a4u + (group < std::size(variants) ? variants[group] : 0);
}

// 0x422148, EAX thing pointer, RET. Both kinds use unit coordinates.
// Vehicles select frame set 4 at 0x422197 without a race lookup.
void queue_trail(Memory& m, unsigned t, unsigned id, bool vehicle) {
    const auto indicator = m.u8(t + 37, vehicle ? 0x420cbb : 0x420a62);
    if (!indicator || indicator >= 8 || (m.u8(t + 16, vehicle ? 0x420cc7 : 0x420a6e) & 4)) return;
    const int px = unit_pixel(m, t, false), py = unit_pixel(m, t, true);
    const auto race = vehicle ? 4 : std::max(0, static_cast<int>(take(race_of(m, id))));
    const int dx = static_cast<std::int16_t>(m.u16(t + 29, 0x42234f));
    const int dy = static_cast<std::int16_t>(m.u16(t + 33, 0x42233c));
    for (int i = std::max(1, indicator - 3); i <= std::min(4, int(indicator)); ++i)
        queue_sprite(m, 0x8001010au + race, indicator - i, px + i * dx, py + i * dy, 0, 1, 0, 0, 0, 0);
}

// 0x42128e and 0x47c0fb omit the second layer for these three houses.
bool single_layer_house(unsigned sub) {
    return sub == 24 || sub == 26 || sub == 27;
}

// 0x4204e1 and 0x47be19 use the signed tile offset and add one to
// the unit priority. Other houses go in the fixed background bucket.
int house_priority(unsigned sub, int col, int row) {
    return single_layer_house(sub) ? 601 - 22 * row - col : 0x3fd;
}

// 0x42048c, EAX kind, EDX thing, EBX id, ECX zero, plain RET.
void draw_entity(Memory& m, unsigned kind, unsigned t, unsigned id, int x, int y, int left, int top) {
    const auto sub = m.u8(t, 0x4204c4);
    const auto owner = m.u8(t + 24, 0x4205b1);
    const bool local = owner == m.u8(0x4b342c, 0x4205b4);
    const bool fog = fog_at(m, x >> 1, y >> 1);
    int priority = 600 - 22 * (y - top) - (x - left);
    if (kind == 1) priority = house_priority(sub, x - left, y - top);
    unsigned tier = unit_status(m, t, true);
    if (local) tier = 0;
    const auto action = m.u8(t + 27, 0x4205be);
    if (action == 1 && m.u8(t + 38, 0x4205c9) != m.u8(0x4b342c, 0x4205c4)) return;
    if (tier == 4) return;
    auto resource = m.u32(t + 10, 0x421025);
    int px = 24 * (x - left) - 147, py = 24 * (y - top) - 88;
    const auto key = 192 * x + y;
    unsigned frame = 0, flags = 0;
    const auto outline = [&](int height, int width, int dx) {
        // 0x4444d8, AX/DX origin, BX/CX extents, stack colour,
        // two zero words in dword slots, priority and list, RET 20.
        const auto pulse = m.u8(0x5440d9, 0x420a1b);
        const auto colour = m.u16(0x4b265a, 0x420a07) == id ? 77 : 8 + (pulse < 7 ? pulse : 14 - pulse);
        if (priority >= 0) {
            const auto node = append_node(m, 0x5425a0, priority);
            m.w16(node + 4, 3, 0x4444f6);
            m.w16(node + 6, px + dx, 0x4444fb);
            m.w16(node + 8, py + 88, 0x4444fe);
            m.w16(node + 10, height, 0x444502);
            m.w16(node + 12, width, 0x44450a);
            m.w16(node + 14, colour, 0x44450e);
            m.w32(node + 16, 0, 0x444516);
        }
    };
    if (kind == 4) {
        // 0x420ef1 keeps the default sprite offset and the 0x420535 priority.
        priority = 0x3fc;
        frame = m.u8(t + 8, 0x420ef3);
        if (fog && !local) flags = 64;
    } else if (kind == 6) {
        // 0x420f64 uses the tile origin without the unit sprite offset.
        priority = 0x3fc;  // 0x420535
        frame = m.u8(t + 8, 0x420f66);
        px = 24 * (x - left);
        py = 24 * (y - top);
        if (fog && !local) flags = 64;
    } else if (kind == 5 || kind == 7) {
        // The type-5 jump lands at 0x420fd6, past the type-7 priority override.
        priority = kind == 7 ? 4 : (sub == 3 || sub == 4) ? 0x3fe : 0x3fc;
        frame = m.u8(t + 8, 0x42101f);
        // 0x47ba20 takes the signed tile key in EAX and returns a signed remainder.
        if ((sub == 3 || sub == 4) && frame <= 1)
            frame = ((29 * key + 0x1af) % 2048) % 500 % 2;
        if (fog && !local) flags = 64;
    } else if (kind == 1) {
        frame = take(house_health(m, id));
        if (frame == 4) {
            resource = rubble_resource(m, sub);
            frame = 0;
        }
        if (house_fog(m, 0x4b5e4c + 24 * sub, x, y)) flags = 64;
        if ((m.u8(t + 16, 0x420e28) & 1) ||
            (m.u16(0x4b265a, 0x420e2e) == id && !(m.u16(0x4b265c, 0x420e3d) & 2))) {
            const auto type = 0x4b5e4c + 24 * sub;
            outline(24 * m.u8(type + 7, 0x420ebc) + 5, 24 * m.u8(type + 8, 0x420eac) + 5, 144);
        }
    } else if (kind == 2 || kind == 8) {
        if (kind == 8 && sub > 1 && sub != 8 && sub != 9) throw Unmapped{0x4205f0};
        const auto u = unit(m, t);
        if (fog && ((sub != 10 && sub != 7) || !(m.u8(u + 0x25, 0x420616) & 1))) return;
        if (kind == 8) {
            const auto state = m.u8(u + 21, 0x420681);
            if (sub >= 8) priority = 3;  // 0x4206a8
            else if (state) priority = 4;  // 0x420693
            // 0x45d790 takes EAX thing and returns AL with plain RET.
            frame = sub <= 1 && !state ? m.u16(u + 16, 0x45d7b7) < 40 : m.u8(t + 8, 0x45d7cb);
        } else frame = unit_frame(m, t);
        if (m.u8(u + 21, 0x4206e4) == 0x55) priority = 4;
        py = unit_pixel(m, t, true);
        px = unit_pixel(m, t, false);
        flags = 2 | (sub != 2 && m.u8(u + 20, 0x42075f) >= 5);
        if (tier == 2) {
            // 0x42079c -> 0x42b2b8, AX thing, plain RET.
            const auto player = m.u8(0x4b342c, 0x42b2bf);
            const auto side = m.u8(0x544122 + 257 * (player - 1), 0x42b2cf);
            const unsigned variant = (id & 65535) % 9 + 2;
            const auto type = 12 + 10 * side + (variant == 4 ? 2 : variant);
            resource = m.u32(0x4b3c2b + 32 * type, 0x42b307);
        }
        if (tier == 3) flags |= 8;
        if (m.u8(u + 0x25, 0x4207c1) & 4) {
            flags |= 8;
            if (sub == 3 && take(thing_at(m, 1, x, y))) flags &= ~8u;
        }
        if (m.u8(0x4b76b9, 0x4207fb) && kind != 8 && !fog &&
            !(m.u8(u + 37, 0x42085f) & 0x24) && m.u8(u + 21, 0x42085f) == 1 &&
            !(m.u8(t + 16, 0x42085f) & 2) && !(m.u8(t + 20, 0x42085f) & 1) &&
            !take(thing_at(m, 1, x, y))) {
            const auto maximum = m.u16(0x4b3c39 + 32 * sub, 0x420939);
            if (!maximum) throw Unmapped{0x420939};
            const auto width = (20 * m.u16(u + 16, 0x420939) + maximum / 2) / maximum;
            const auto node = append_node(m, 0x5425a0, 6);
            m.w16(node + 4, 3, 0x4444f6);
            m.w16(node + 6, px + 154, 0x4444fb);
            m.w16(node + 8, py + 121, 0x4444fe);
            m.w16(node + 10, 3, 0x444502);
            m.w16(node + 12, width, 0x44450a);
            m.w16(node + 14, local ? 77 : 10, 0x44450e);
            m.w16(node + 16, 1, 0x444516);
            m.w16(node + 18, 20, 0x444516);
        }
        if ((m.u8(t + 16, 0x42095c) & 1) ||
            (m.u16(0x4b265a, 0x420962) == id && !(m.u16(0x4b265c, 0x420971) & 2))) {
            const int size = sub == 2 ? 60 : 31;
            outline(size, size, 147);
        }
        queue_trail(m, t, id, false);
        if (sub == 5 || (m.u8(t + 17, 0x420a80) & 64)) {
            const int tick = static_cast<std::int32_t>(m.u32(0x542530, 0x420aca));
            queue_sprite(m, 0x80010111, (tick % 8) >> 1, px, py, 0, priority, id, kind, key, owner);
        }
    } else if (kind == 3) {
        // 0x43f784, EAX vehicle pointer, RET. All four corners must be fogged.
        const int right = std::min(96, (x + 1) / 2), bottom = std::min(96, (y + 1) / 2);
        if (fog && fog_at(m, x / 2, bottom) && fog_at(m, right, y / 2) && fog_at(m, right, bottom)) return;
        priority = 600 - 22 * (y - top + 2) - (x - left + 1);
        // 0x43c2d4, EAX vehicle pointer, AL frame, plain RET.
        const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x43c2dc);
        const auto dir = m.u8(c + 23, 0x43c2f0);
        frame = m.u8(t + 8, 0x43c4c0);
        const auto face = dir < 5 ? dir : 8 - dir;
        if (sub == 4) {
            frame = m.u8(c + 21, 0x43c3a4) ? static_cast<std::uint8_t>(2 * face + frame) : 10;
        } else if (sub == 5) {
            const auto action = m.u8(c + 20, 0x43c448);
            if (m.u8(t + 17, 0x43c3ec) & 32) frame = 2 * face + 11;
            else if (action == 1) frame = 2 * face;
            else if (action == 2 || action == 3) frame = static_cast<std::uint8_t>(frame + 20);
            else frame = static_cast<std::uint8_t>(2 * face + frame);
        } else if (m.u8(c + 21, 0x43c4b7)) {
            const auto bits = m.u8(t + 16, 0x43c4f4);
            // 0x43c320..0x43c389 pairs adjacent facings in strips of three.
            if (sub == 3) frame = static_cast<std::uint8_t>(3 * (face / 2) + ((bits & 64) ? 2 : frame));
            else if (m.u8(t + 17, 0x43c4c8) & 32) frame = 4 * face + 3;
            else if (!(bits & 2) && ((bits & 64) || (m.u8(t + 20, 0x43c532) & 1))) frame = 4 * face;
            else frame = 4 * face + (frame & 3);
        }
        const auto phase = m.u8(t + 9, 0x43ca7b);
        if ((m.u8(t + 16, 0x43ca75) & 2) && phase) {
            const auto offset = 0x4b3910 + 28 * dir + 4 * (phase - 1);
            px += static_cast<std::int16_t>(m.u16(offset, 0x423305));
            py += static_cast<std::int16_t>(m.u16(offset + 2, 0x423305));
        }
        flags = 4 | (dir >= 5);
        // 0x420bba..0x420c1b enqueue the owner frame before the vehicle.
        if (owner && sub != 4 && sub != 5) queue_sprite(m, 0x800100ad + (sub == 1), owner - 1, px, py, 0, priority, id, kind, key, owner);
        if ((m.u8(t + 16, 0x420c20) & 1) ||
            (m.u16(0x4b265a, 0x420c26) == id && !(m.u16(0x4b265c, 0x420c35) & 2)))
            outline(60, 60, 144);
        queue_trail(m, t, id, true);
        if (m.u8(t + 17, 0x420cd4) & 64) {
            // 0x420d46 queues the effect at the vehicle's priority before its body.
            const int tick = static_cast<std::int32_t>(m.u32(0x542530, 0x420d1e));
            queue_sprite(m, 0x80010111, (tick % 8) >> 1, px, py, 0, priority, id, kind, key, owner);
        }
    } else throw Unmapped{0x4205e8};

    queue_sprite(m, resource, frame, px, py, flags, priority, id, kind, key, owner);
    const auto queue_badge = [&] {
        // 0x4201b8, EAX Thing, DX id, EBX x, ECX y, stack priority
        // and badge-only flag, RET 8. 0x420272 uses the base priority.
        const auto badge = m.u8(0x4b267e + 2 * action, 0x4201d5);
        if (badge != 255)
            queue_sprite(m, 0x80010101, badge, px - 8, py - 4, 0, priority, id, kind, key, owner);
        return badge;
    };
    if (local || m.u8(0x4b2675, 0x421102)) {
        const auto badge = queue_badge();
        if (m.u8(t + 17, 0x420287) & 6) {
            // 0x420277 advances the first badge's x by 12 if it was drawn.
            queue_sprite(m, 0x80010101, 1, px + (badge == 255 ? 0 : 4),
                         py - (badge == 255 ? 0 : 4), 0, priority, id, kind, key, owner);
        }
        if (kind == 2) {
            const auto category = m.u8(0x4b3c38 + 32 * sub, 0x42032e);
            if (category == 3 || category == 6 || category == 8 || category == 10)
                // 0x4203b6 selects the race frame before the status badge.
                queue_sprite(m, 0x8001010f, take(race_of(m, id)), px, py, 0, priority, id, kind, key, owner);
        }
        if (auto level = unit_status(m, t, false))
            queue_sprite(m, 0x80010110, level - 1, px + 2, py + 2, 0, priority + 2, id, kind, key, owner);
    }
    // 0x421147 repeats the badge even after the local status pass.
    if (action == 1 && m.u8(t + 38, 0x42112f) == m.u8(0x4b342c, 0x421129)) queue_badge();
    const auto hit = m.u8(t + 28, 0x42114c);
    // 0x42114c, 0x4211b0 and 0x42121a select four frames each.
    if (hit >= 1 && hit <= 12) {
        constexpr unsigned images[] = {0x80010106, 0x80010102, 0x80010103};
        queue_sprite(m, images[(hit - 1) / 4], (hit - 1) % 4, px, py, 0, priority - 1, id, kind, key, owner);
    }
    if (kind == 1 && !single_layer_house(sub) && house_cover(m, x, y)) {
        if (!m.u8(0x4b2673, 0x4212c3))
            queue_sprite(m, resource, frame + 1, px, py, flags, 5, id, kind, key, owner);
        const auto h = 0x503f28 + 7 * m.u16(t + 2, 0x421326);
        if (m.u16(h + 5, 0x421333) > m.u16(h + 2, 0x42133a)) {
            if (!fog_at(m, x >> 1, y >> 1))
                queue_sprite(m, 0x80010107, m.u8(h + 4, 0x4213bd), px, py, 0, 4, id, kind, key, owner);
            if (static_cast<std::int32_t>(m.u32(0x542530, 0x4213cd)) % 6 == 0)
                m.w8(h + 4, (m.u8(h + 4, 0x4213ef) + 1) & 3, 0x4213fa);
        }
    }
}
}  // namespace

// 0x47bbd8, EAX x, EDX y, plain RET. Only a head match returns immediately.
void forget_house(Memory& m, Heap& heap, unsigned x, unsigned y) {
    const auto key = 192 * x + y;
    const auto bucket = 0x4b9c1c + 4 * ((29 * key + 431) % 2048 % 500);
    auto node = m.u32(bucket, 0x47bc1d);
    if (!node) return;
    if (m.u32(node, 0x47bc27) == key) {
        m.w32(bucket, m.u32(node + 16, 0x47bc2b), 0x47bc2e);
        heap.free(node);
        return;
    }
    while (const auto next = m.u32(node + 16, 0x47bc40)) {
        if (m.u32(next, 0x47bc49) == key) {
            m.w32(node + 16, m.u32(next + 16, 0x47bc51), 0x47bc54);
            heap.free(next);
        }
        node = next;
    }
}

namespace {
// 0x47bdb8, EAX cache node, plain RET. Cached images can outlive the thing.
// Houses use draw kind 9 and all remembered sprites use ID zero.
bool queue_remembered_sprite(Memory& m, unsigned node) {
    const auto key = m.u32(node, 0x47bdd1);
    const int x = key / 192, y = key % 192;
    const auto kind = m.u16(node + 4, 0x47bdeb);
    const auto sub = m.u16(node + 6, 0x47bdf7);
    if (kind != 1) {
        // 0x47bd98 dispatches kinds 4, 5 and 6 to single sprites.
        // Only kind 6 uses the tile origin. All three use ID and kind zero.
        if (!kind || kind > 8) throw Unmapped{0x47c07c};
        if (kind != 4 && kind != 5 && kind != 6) return true;
        const auto priority = kind != 5 ? 0x3fd : (sub == 3 || sub == 4) ? 0x3fe : 0x3fc;
        const int left = 24 * (x - m.u8(0x5440e5, 0x47c054)) - (kind == 6 ? 0 : 147);
        const int top = 24 * (y - m.u8(0x5440e4, 0x47c038)) - (kind == 6 ? 0 : 88);
        queue_sprite(m, m.u32(node + 12, 0x47c035), m.u16(node + 10, 0x47c02c),
                     left, top, 0, priority, 0, 0, key, m.u16(node + 8, 0x47c07c));
        return true;
    }
    const auto frame = m.u16(node + 10, 0x47bef0);
    // 0x47c178 uses AX subtype and the same variants as 0x44c940.
    const auto resource = frame == 4 ? rubble_resource(m, sub, 0x47c187) : m.u32(node + 12, 0x47bf02);
    if (!house_fog(m, 0x4b5e4c + 24 * sub, x, y)) return false;
    const int col = x - m.u8(0x5440e5, 0x47bf71), row = y - m.u8(0x5440e4, 0x47bf58);
    const int left = 24 * col - 147, top = 24 * row - 88;
    queue_sprite(m, resource, frame == 4 ? 0 : frame, left, top, 0, house_priority(sub, col, row),
                 0, 9, key, m.u16(node + 8, 0x47c07c));
    if (frame != 4 && !single_layer_house(sub))
        queue_sprite(m, resource, frame + 1, left, top, 0, 5, 0, 9, key, m.u16(node + 8, 0x47c112));
    return true;
}
}  // namespace

void queue_remembered_houses(Memory& m, Heap& heap) {
    // 0x47bb34 scans the visible tile cache, y outermost.
    const int left = m.u8(0x5440e5, 0x47bb5e), top = m.u8(0x5440e4, 0x47bb39);
    for (int y = std::max(0, top - 4); y < top + 24 && y < 192; ++y)
        for (int x = std::max(0, left - 4); x < left + 26 && x < 192; ++x) {
            const unsigned key = 192 * x + y;
            const auto bucket = (29 * key + 431) % 2048 % 500;
            for (auto node = m.u32(0x4b9c1c + 4 * bucket, 0x47bb84); node;
                 node = m.u32(node + 16, 0x47bba2))
                if (m.u32(node, 0x47bb93) == key && !queue_remembered_sprite(m, node)) {
                    forget_house(m, heap, x, y);
                    return;  // 0x47bba0 exits the whole scan after freeing the node.
                }
        }
}

// 0x429134 updates remembered frames even for things outside the viewport.
void queue_thing(Memory& m, unsigned kind, unsigned t, unsigned id) {
    const int x = word(m, t + 4), y = word(m, t + 6);
    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x42914f);
    if (kind == 1 && !house_fog(m, type, x & 65535, y & 65535))
        m.w16(t + 0x4f, take(house_health(m, id)) + 1, 0x4291f2);
    // 0x4291a0 checks both top corners of a bridge, even off screen.
    if ((kind == 5 || kind == 4) && !fog_at(m, (x >> 1) & 65535, (y >> 1) & 65535) &&
        (kind != 4 || !fog_at(m, ((x + 1) >> 1) & 65535, (y >> 1) & 65535)))
        m.w16(t + 0x4f, m.u8(t + 8, 0x4291ee) + 1, 0x4291f2);
    const int top = m.u8(0x5440e4, 0x4291f8), left = m.u8(0x5440e5, 0x429214);
    if (y < top - 4 || y > top + 24 || x < left - 4 || x > left + 26) return;
    draw_entity(m, kind, t, id, x, y, left, top);
    foreground(m, kind, type, x, y, left, top);
}

// 0x4226b4. AX thing, EDX sprite x, EBX sprite y. The records
// use y before x, with inclusive ends in the opposite hit bank.
static void record_hit(Memory& m, unsigned id, int x, int y) {
    const auto t = thing(id);
    const auto sub = m.u8(t, 0x4226fa);
    int width = 31, height = 31;
    switch (m.u8(t + 1, 0x4226c8)) {
    case 1:
        width = 24 * m.u8(0x4b5e54 + 24 * sub, 0x422738) + 5;
        height = 24 * m.u8(0x4b5e53 + 24 * sub, 0x42272e) + 5;
        break;
    case 2:
        if (sub == 2) width = height = 62;
        break;
    case 3: width = height = 62; break;
    case 8: break;
    default: return;
    }
    const int expand = (m.u8(t + 16, 0x42276c) & 2) ? 10 : 0;
    const auto bank = m.u32(0x4b33ac, 0x422784) ^ 1;
    const auto count = 0x4b33b0 + 4 * bank;
    const auto n = m.u32(count, 0x422799);
    const auto dst = 0x4c2de8 + 2560 * bank + 10 * n;
    m.w16(dst, id, 0x4227c8);
    m.w16(dst + 2, y + 88 - expand, 0x4227cb);
    m.w16(dst + 4, x + 147 - expand, 0x4227cf);
    m.w16(dst + 6, y + 88 + height + expand, 0x4227d3);
    m.w16(dst + 8, x + 147 + width + expand, 0x4227d7);
    m.w32(count, n + 1, 0x4227db);
}

// 0x4227fc, type 1. EDX points past the link and type word.
void MainMenu::draw_world_sprite(unsigned p) {
    auto& m = memory;
    const auto id = m.u16(p + 20, 0x42282d);
    const auto flags = m.u16(p + 10, 0x422833);
    const auto x = word(m, p), y = word(m, p + 2);
    if (flags & 6) {
        draw.mirror_axis = flags & 2 ? 162 : 174;
        m.w16(0x4b25a8, draw.mirror_axis, 0x411730);
    }
    const auto saved = draw.clip;
    if (flags & 0x1b0) {
        const int right = flags & 32 ? x + 171 : flags & 256 ? x + 147 : 518;
        const int bottom = flags & 16 ? y + 112 : flags & 128 ? y + 88 : 453;
        set_clip({0, std::clamp(right, 0, 518) - 1, 0, std::clamp(bottom, 0, 453) - 1});
    }
    const unsigned mode = (flags & 1 ? 2u : 0u) | (flags & 8 ? 0x90000000u : 0u);
    if (flags & 64) {
        if (!id) return;
        const auto frame = m.u16(thing(id) + 0x4f, 0x422bc2);
        if (!frame) return;
        // Fog overlays return without hit recording or clip restoration.
        const auto overlay = [&](unsigned resource, unsigned index) {
            const auto result = draw_frame(blitter, draw, frames, resources.entry(resource), resource,
                                           index, x, y, mode, &display.back, nullptr, 0);
            if (unit_trace) unit_trace->overlays.push_back({id, resource, index, unsigned(x), unsigned(y), mode});
            if (result.unported) throw Unmapped{result.unported};
        };
        const auto t = thing(id);
        if (m.u8(t + 1, 0x422bcf) != 1) {
            overlay(m.u32(p + 4, 0x422c9a), frame - 1);
        } else {
            const auto sub = m.u8(t, 0x422bd9);
            if (single_layer_house(sub)) {
                overlay(m.u32(t + 10, 0x422bf1), frame - 1);
            } else if (frame == 5) {
                overlay(rubble_resource(m, sub), 0);
            } else {
                // 0x422c2a and 0x422c45 draw adjacent frames at the same origin.
                overlay(m.u32(t + 10, 0x422c1f), frame - 1);
                overlay(m.u32(t + 10, 0x422c35), m.u16(t + 79, 0x422c3e));
            }
        }
        return;
    }
    const auto kind = m.u16(p + 12, 0x422cab);
    if (kind == 8) {
        const auto t = thing(id);
        if (m.u8(t, 0x422ccf) <= 1 && !m.u8(unit(m, t) + 21, 0x422cfd) && id)
            record_hit(m, id, x, y);
    } else if (kind && id) record_hit(m, id, x, y);
    const auto resource = m.u32(p + 4, 0x422d2d);
    const auto result = draw_frame(blitter, draw, frames, resources.entry(resource), resource,
                                   word(m, p + 8), x, y, mode, &display.back, nullptr, 0);
    if (result.unported) throw Unmapped{result.unported};
    if (flags & 0x1b0) set_clip(saved);
}

// 0x44442c, EAX list header. Walk links in insertion order.
void MainMenu::draw_world_list(unsigned header) {
    auto& m = memory;
    for (int i = static_cast<int>(m.u32(header, 0x444433)); i > 0; --i) {
        const auto bucket = m.u32(header + 12, 0x444441) + 8 * (i - 1);
        for (auto node = m.u32(bucket, 0x444444); node; node = m.u32(node, 0x44445a)) {
            if (m.u8(0x4b2671, 0x422806)) continue;
            const int type = word(m, node + 4);
            if (type == 1) draw_world_sprite(node + 6);
            else if (type == 4) {
                // 0x422ecd tests fog in minimap coordinates. 0x4149ec
                // writes BL to the locked backbuffer at AX, DX.
                const int x = word(m, node + 6), y = word(m, node + 8);
                if (!fog_at(m, (x - 530) & 65535, (y - 136) & 65535)) {
                    display.back.pixels[640 * y + x] = m.u8(node + 10, 0x422efd);
                    m.w32(0x4c2c1c, 0, 0x414a45);
                }
            } else if (type == 3) {
                const int x = word(m, node + 6), y = word(m, node + 8);
                const int height = word(m, node + 10), width = word(m, node + 12);
                const auto colour = m.u8(node + 14, 0x422e65);
                if (const int full = word(m, node + 18)) {
                    if (x + full + 2 >= 0 && x - 1 <= 518 && y + height + 2 >= 0 && y - 1 <= 453) {
                        const auto saved = draw.clip;
                        set_clip({0, 517, 0, 452});
                        fill_rectangle(x - 1, y - 1, full + 2, height + 2, 0);
                        if (width > 0) fill_rectangle(x, y, width, height, colour);
                        set_clip(saved);
                    }
                } else outline(x, y, x + width, y + height, colour);
            } else if (type == 2) throw Unmapped{0x422823};
        }
    }
}
}  // namespace ww1
