#include "core/hud.hpp"
#include "core/ai_block.hpp"
#include "core/unit_route.hpp"
#include "core/cars.hpp"
#include "core/carry_over.hpp"
#include "core/pass_maps.hpp"
#include "core/main_menu.hpp"
#include "core/mission_start.hpp"
#include "core/script.hpp"
#include "core/lists.hpp"
#include <string>
#include "core/things.hpp"
#include "core/world_draw.hpp"
#include <algorithm>
#include <cmath>

namespace ww1 {
void MainMenu::set_clip(ClipBounds bounds) {
    auto& m = memory;
    draw.clip = bounds;
    m.w32(0x4c2128, bounds.y_min, 0x414a83);
    m.w32(0x4c2120, bounds.x_min, 0x414a8a);
    m.w32(0x4c212c, bounds.y_max, 0x414a91);
    m.w32(0x4c2124, bounds.x_max, 0x414a97);
}

namespace {
void fill(Memory& m, unsigned base, unsigned size, unsigned value, unsigned at) {
    for (unsigned i = 0; i < size; ++i) m.w8(base + i, value, at);
}

void reset_visibility(Memory& m) {
    if (!m.u8(0x4b266d, 0x41a8ea)) fill(m, 0x545190, 0x480, 0xff, 0x42a42c);
    if (!m.u8(0x4b3c2c, 0x42aa64)) {
        fill(m, 0x545610, 0xb400, 0xff, 0x42aa64);
        m.w8(0x4b3c2c, 1, 0x42aa64);
    }
}

void reset_lists(Memory& m) {
    auto init_list = [&](unsigned capacity, unsigned count, unsigned header) {
        m.w32(header + 8, 0, 0x4443e0);
        m.w32(header, capacity, 0x4443e0);
        m.w32(header + 4, count, 0x4443e0);
        fill(m, m.u32(header + 12, 0x4443e0), capacity * 8, 0, 0x4443e0);
        fill(m, m.u32(header + 16, 0x4443e0), count * 36, 0, 0x4443e0);
    };
    init_list(1024, 2000, 0x5425a0);
    init_list(5, 1500, 0x5424a4);
}

}  // namespace

// 0x422598 with BX excluded owner or zero. Search the published bank from front to back.
unsigned sprite_at(const Memory& m, int x, int y, unsigned exclude) {
    const auto bank = m.u32(0x4b33ac, 0x4225a5);
    auto count = m.u16(0x4b33b0 + 4 * bank, 0x4225bb);
    while (count) {
        const auto rect = 0x4c2de8 + bank * 0xa00 + 10 * --count;
        auto edge = [&](unsigned d) { return static_cast<std::int16_t>(m.u16(rect + d, 0x4225f5)); };
        if (y < edge(2) || y > edge(6) || x < edge(4) || x > edge(8)) continue;
        const auto id = m.u16(rect, 0x422678);
        if (exclude) {
            const auto t = 0x5044a0 + 124 * id;
            const auto type = m.u8(t + 1, 0x42262d), owner = m.u8(t + 24, 0x422652);
            if (type == 1 && m.u8(t, 0x422641) >= 24) continue;
            if (owner == exclude || ((type == 1 || type == 3) && !owner)) continue;
        }
        return id;
    }
    return 0;
}

// 0x4288b5..0x428968. Return a pointer into the thing table, or zero
// when the group has no unit capable of leading a formation.
unsigned MainMenu::formation_anchor(unsigned id, unsigned x, unsigned y) {
    auto& m = memory;
    const auto next = [&](unsigned n) { return m.u16(0x5044e5 + 124 * n, 0x428936); };
    // 0x428764, no arguments, EAX boolean, RET.
    bool leader = false;
    for (unsigned n = id; n; n = next(n)) {
        const auto t = 0x5044a0 + 124 * n;
        if (m.u8(t + 1, 0x428779) != 2) continue;
        const auto c = m.u8(0x4b3c38 + 32 * m.u8(t, 0x428782), 0x428791);
        if (c == 1 || c == 6 || c == 8) {
            leader = true;
            break;
        }
    }
    if (!leader) return 0;

    // 0x442ff4 returns the distance in ST(0). The comparison
    // uses the previous single-precision minimum at 0x42891b.
    float best = 9999.0f;
    unsigned anchor = 0x5044a4;
    for (unsigned n = id; n; n = next(n)) {
        const auto pos = 0x5044a4 + 124 * n;
        const int dx = static_cast<std::int16_t>(m.u16(pos, 0x42890c)) - static_cast<std::int16_t>(x);
        const int dy = static_cast<std::int16_t>(m.u16(pos + 2, 0x42890c)) - static_cast<std::int16_t>(y);
        const auto distance = std::sqrt(static_cast<double>(dx * dx + dy * dy));
        if (distance < best) {
            best = static_cast<float>(distance);
            anchor = pos;
        }
    }
    // Retain the address even if 0x41cb5c removes that member.
    trim_formation();
    return anchor;
}

// 0x427ba8, no arguments, plain RET.
void MainMenu::trim_formation() {
    auto& m = memory;
    const auto id = m.u16(0x4b2640, 0x427bad);
    const auto next = [&](unsigned n) { return m.u16(0x5044e5 + 124 * n, 0x427c17); };
    const auto category = [&](unsigned n) {
        const auto sub = m.u8(0x5044a0 + 124 * n, 0x427bd0);
        return m.u8(0x4b3c38 + 32 * sub, 0x427bde);
    };
    unsigned count = 0, limit = 0;
    for (unsigned n = id; n; n = next(n)) {
        ++count;
        if (m.u8(0x5044a1 + 124 * n, 0x427bc7) != 2) continue;
        const auto c = category(n);
        if (c == 1) limit += 3;
        if (c == 6 || c == 8) limit += 4;
    }
    for (unsigned n = id; count > limit;) {
        if (!n) throw Unmapped{0x427c43};
        const auto after = next(n);
        const auto c = category(n);
        if (c != 1 && c != 6 && c != 8 && !(m.u8(0x5044b0 + 124 * n, 0x427c79) & 4)) {
            clear_unit_command(n);
            --count;
        }
        n = after;
    }
}

// Shared movement tail of 0x48a684 from 0x48d0ec, RET 4.
void MainMenu::move_to_cell(unsigned id, unsigned state, unsigned col, unsigned row, unsigned target) {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto take = [](Passage result) {
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    };
    take(set_unit_state(m, id, state));
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x48d11a);
    m.w16(u + 2, target, 0x48d130);
    // 0x48ce2d increments only the stacked cell. The route uses the original coordinates.
    m.w16(t + 25, row * 192 + col + (state == 70 || state == 72), 0x48d140);
    take(flag_op(m, t + 16, 16, 2));
    const auto from = take(thing_position(m, id));
    if (state == 71) {
        // 0x48ce46..0x48cece. Only the route endpoint moves to the shore.
        const auto cell = 0x4f1f28 + 2 * (row * 192 + col);
        const bool upper = (m.u16(cell, 0x48ce5a) & 0xf800) == 0xf000;
        const bool lower = (m.u16(cell + 384, 0x48ceb6) & 0xf800) == 0xf000;
        if (upper == lower) col += upper ? 2 : -1;
        else row += upper ? 2 : -1;
    }
    // 0x48cef3: CX can name the previous bridge segment's approach
    // cell. The stacked cell stored at thing +25 is still the new site.
    if (state == 73) {
        if (target) {
            col = target % 192;
            row = target / 192;
        } else {
            const auto water = [&](unsigned x, unsigned y) {
                return (m.u16(0x4f1f28 + 2 * (192 * y + x), 0x48cf38) & 0xf800) == 0xf000;
            };
            if (water(col, row)) {
                if (!water(col, row + 1)) ++row;
                else if (!water(col + 1, row)) ++col;
                else if (take(thing_at(m, 4, col, row - 1))) --row;
                else if (take(thing_at(m, 4, col - 1, row))) --col;
                else if (take(thing_at(m, 4, col, row + 2))) row += 2;
                else col += 2;
            }
        }
    }
    const unsigned to = target && state != 49 && state != 73 ? vehicle_goal(m, m.u32(0x5044a4 + 124 * target, 0x48d036)) : (row << 16) | (col & 0xffff);
    m.w32(u + 84, to, 0x48d172);
    if (take(unit_route(m, heap, id, from, to, 0x42da38, maps)) && !(m.u8(t + 16, 0x48d19a) & 2))
        take(start_unit_move(m, maps, id));
}

// 0x45e2e0, AX id, EDX thing, BX command, ECX column, stacked row, RET 4.
void MainMenu::launch_type_eight(unsigned id, unsigned t, int x, int y) {
    auto& m = memory;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x45e2f1);
    clear_unit_command(id);
    const auto subtype = m.u8(t, 0x45e314);
    if (subtype > 1) return;
    const int col = static_cast<std::int16_t>(m.u16(t + 4, 0x45e33f));
    const int row = static_cast<std::int16_t>(m.u16(t + 6, 0x45e33f));
    const int distance = std::max(std::abs(x - col), std::abs(y - row));
    // 0x41cf94, EAX origin, EDX point, BX limit, plain RET.
    const int limit = subtype ? 96 : 48;
    const auto clipped = [&](int delta) { return clipped_delta(delta, distance, limit); };
    const auto pack = [](int a, int b) { return unsigned(a) | (unsigned(b) << 16); };
    const auto allocate = [&] {
        const auto p = calloc_41056c(m, heap, 12);
        if (p.unported) throw Unmapped{p.unported};
        return p.value;
    };
    unsigned head;
    if (!subtype) {
        head = allocate();
        m.w32(head, pack(col + clipped(x - col), row + clipped(y - row)), 0x45e328);
    } else {
        // 0x45e1cc takes two pointers in EAX and EDX. Its larger
        // axis wins the thirds comparison, with ties going to X.
        const int dx = clipped(x - col), dy = clipped(y - row);
        const unsigned dir = std::abs(dy) > std::abs(dx) ? (dy > 0 ? 4 : 0) : (dx > 0 ? 2 : 6);
        m.w32(u + 84, pack(x, y), 0x45e3f4);
        head = allocate();
        const auto middle = allocate(), tail = allocate();
        // 0x45e15c, EAX direction, EDX x, EBX y, ECX x output,
        // stacked y output and distance, RET 8. Use the unclipped distance.
        const auto bend = [&](int a, int b, unsigned direction) {
            const auto delta = 0x4b3ac4 + 4 * (direction & 7);
            a += static_cast<std::int16_t>(m.u16(delta, 0x45e161)) * (distance / 3);
            b += static_cast<std::int16_t>(m.u16(delta + 2, 0x45e16b)) * (distance / 3);
            return pack(std::clamp(a, 0, 191), std::clamp(b, 0, 191));
        };
        m.w32(head, bend(col, row, dir + 7), 0x45e458);
        m.w32(head + 8, middle, 0x45e467);
        m.w32(middle, bend(x, y, dir + 3), 0x45e49d);
        m.w32(middle + 8, tail, 0x45e4ad);
        m.w32(tail, pack(x, y), 0x45e4bb);
    }
    replace_route(m, heap, u, head);
    if (auto p = set_unit_state(m, id, 1); p.unported) throw Unmapped{p.unported};
    unit_sound(t, false, 0x8002006b + subtype);
    if (!subtype) m.w32(u + 84, m.u32(head, 0x45e373), 0x45e376);
    m.w8(t + 8, 2, 0x45e4ef);
}


// Mode 1 at 0x428104..0x428132, before dispatch.
OrderTarget order_target(const Memory& m, unsigned x, unsigned y, unsigned pixels) {
    const auto take = [](Passage result) {
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    };
    const auto player = m.u8(0x4b342c, 0x428972);
    const auto px = static_cast<std::int16_t>(pixels), py = static_cast<std::int16_t>(pixels >> 16);
    // 0x427aec, AX/DX pixel x/y, BX column, CX row, plain RET.
    // A local sprite yields to the tile under it. Even an ignored
    // kind 5 suppresses the kind 4 search at 0x427b46.
    const unsigned hit = sprite_at(m, px, py);
    unsigned tile = take(thing_at(m, 5, x, y));
    if (tile) {
        const auto subtype = m.u8(0x5044a0 + 124 * tile, 0x427b32);
        if (subtype != 1 && subtype != 2) tile = 0;
    } else {
        tile = take(thing_at(m, 4, x, y));
    }
    unsigned target = hit, mode = 1;
    if (!hit || (tile && m.u8(0x5044b8 + 124 * hit, 0x427b67) == player)) target = tile;
    const auto record = 0x5044a0 + 124 * target;
    if (m.u8(record + 1, 0x427b8c) == 1 && m.u8(record, 0x427b95) >= 24) target = 0;
    if (!target) mode = 0;
    else if (m.u8(0x4b2770, 0x42811d)) mode = 0x72;
    return {target, mode};
}

unsigned MainMenu::house_center(unsigned house) const {
    const auto& m = memory;
    const auto t = 0x5044a0 + 124 * house;
    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x48cbeb);
    const auto col = static_cast<std::int16_t>(m.u16(t + 4, 0x48cc0d)) + m.u8(type + 8, 0x48cbfd) / 2;
    const auto row = static_cast<std::int16_t>(m.u16(t + 6, 0x48cc2b)) + m.u8(type + 7, 0x48cc19) / 2;
    return (col & 65535u) | (static_cast<unsigned>(row) << 16);
}

// 0x4287ec and 0x428004, EAX row, EDX column, EBX owner or command,
// ECX packed pixels, RET. Only 0x4287ec infers a command from the tile.
// The explicit M command passes zero in EBX to 0x428004.
void MainMenu::script_ground_order(unsigned id, unsigned x, unsigned y, unsigned pixels,
                                 std::optional<unsigned> requested) {
    auto& m = memory;
    auto mode = requested.value_or(0);
    unsigned head = 0x5044a0 + 124 * id, anchor = 0, target = 0;
    const auto next = [&](unsigned n) { return m.u16(0x5044e5 + 124 * n, 0x428d8e); };
    const auto take = [](Passage result) {
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    };
    const auto player = m.u8(0x4b342c, 0x428972);
    const auto px = static_cast<std::int16_t>(pixels), py = static_cast<std::int16_t>(pixels >> 16);
    const bool building = mode >= 11 && mode <= 16;
    const bool construction = building || (mode >= 70 && mode <= 80);
    const bool ordinary_click = !requested;
    // 0x42864c passes the command word through BX. Above the last
    // special case at 0x48a765, dispatch falls through 0x48b15b to
    // the common movement tail. Level 7 can put a row in this word.
    const bool default_order = static_cast<std::uint16_t>(mode) > 0x9c;
    unsigned gather = 0, delivery = 0, formation_command = 0;
    bool implicit_target = false;
    const bool launch = m.u8(head + 1, 0x428614) == 8 && mode <= 1;
    if (construction) {
        // 0x42804a or 0x42804f -> 0x428326. No target lookup for construction.
        if (m.u8(head + 1, 0x4283e2) != 2) throw Unmapped{0x428453};
    } else if (mode == 49) {
        // 0x428187 searches for a vehicle first, even on a house cell.
        target = take(thing_at(m, 3, x, y));
        const bool car = target != 0;
        if (!car) target = take(thing_at(m, 1, x, y));
        if (!target) return;
        const auto h = 0x5044a0 + 124 * target;
        const auto subtype = m.u8(h, 0x428187);
        const auto slot = m.u16(h + 2, 0x428187);
        if (car) {
            if (subtype == 3 || m.u8(0x4e9815 + 40 * slot, 0x428187) ==
                                m.u16(0x4b4804 + 28 * subtype, 0x428187)) return;
        } else if (m.u16(0x503f2a + 7 * slot, 0x428187) == m.u16(0x4b5e4d + 24 * subtype, 0x428187)) return;
        if (take(worker_on(m, target))) return;
    } else if (mode == 7) {
        // 0x428137..0x428182 changes the explicit order only on cliffs.
        const auto cell = 0x4f1f28 + 2 * (192 * (y & 65535) + (x & 65535));
        const auto terrain = m.u16(cell, 0x428150) & 0xf800;
        gather = terrain == 0x3000 || terrain == 0x3800 ? 8 : 7;
    } else if (mode == 107) {
        // 0x4282d3 uses the first flagged member, if any.
        for (unsigned n = id; n; n = next(n)) {
            if (m.u8(0x5044b0 + 124 * n, 0x4282e6) & 8) {
                anchor = 0x5044a4 + 124 * n;
                break;
            }
        }
        trim_formation();
        id = m.u16(0x4b2640, 0x428328);
        head = 0x5044a0 + 124 * id;
    } else if (!ordinary_click || launch) {
        if (mode > 1 && mode != 17 && mode != 18 && mode != 101 && mode != 137 && mode != 147 &&
            !(mode >= 50 && mode < 70) && !default_order) throw Unmapped{0x42802b};
        if (mode == 1) {
            const auto choice = order_target(m, x, y, pixels);
            target = choice.id;
            mode = choice.command;
        }
        if (launch && next(id)) throw Unmapped{0x428462};
    } else {
        const auto terrain = m.u16(0x4f1f28 + 2 * (192 * (y & 65535) + (x & 65535)), 0x42883b) & 0xf800;
        // 0x42885a and 0x4288a8 jump past formation setup.
        if (terrain <= 0x800) gather = 7;
        else if (terrain == 0x3000 || terrain == 0x3800) gather = 8;
        else if (m.u8(0x4b276c, 0x4288b5)) {
            anchor = formation_anchor(id, x, y);
            if (anchor) formation_command = 0x6b;  // 0x4288f2
            id = m.u16(0x4b2640, 0x428c4d);
            head = 0x5044a0 + 124 * id;
        }
        if (const auto hit = sprite_at(m, px, py, player)) {
            const auto other = 0x5044a0 + 124 * hit;
            gather = 0;
            const auto kind = m.u8(other + 1, 0x4289a5);
            if (kind == 2 || kind == 8) {
                // 0x4289c2..0x428a2d, ordinary click on another player's unit.
                if (m.u8(other + 24, 0x4289d5) < 9) {
                    const auto slot = m.u16(other + 2, 0x4289ea);
                    const auto state = m.u8(0x4ea7b5 + 120 * slot, 0x4289fb);
                    if (state != 2 && state != 3) target = hit;
                }
            } else if (kind == 1) {
                if (take(house_health(m, hit)) != 4 && !take(house_lets_through(m, hit, x, y)) &&
                    m.u8(other + 24, 0x428a73) < 9) target = hit;
            } else if (kind == 3) {
                target = hit;  // 0x428a32
            }
            implicit_target = target != 0;
        } else if (const auto item = take(thing_at(m, 5, x, y))) {
            // 0x428ab2 clears the terrain order even for a non-targetable item.
            gather = 0;
            const auto sub = m.u8(0x5044a0 + 124 * item, 0x428ac8);
            if (sub == 1 || sub == 2) {
                target = item;
                implicit_target = true;
            }
        } else if (const auto hit = sprite_at(m, px, py)) {
            const auto t = 0x5044a0 + 124 * hit;
            const auto kind = m.u8(t + 1, 0x428b1b);
            if (kind == 1) {
                // 0x428b9e. A ruin without a worker redirects to its center.
                gather = 0;
                if (!take(worker_on(m, hit))) {
                    const auto type = 0x4b5e4c + 24 * m.u8(t, 0x428bc0);
                    if (take(house_health(m, hit)) == 4) {
                        const auto goal = house_center(hit);
                        x = goal & 65535;
                        y = goal >> 16;
                    } else if (!m.u8(type, 0x428c28)) {
                        delivery = target = hit; // 0x428c32, BX 9 and CX house
                    }
                }
            } else if (kind == 3) {
                // 0x428b35 resets the command while retaining the
                // formation anchor at [esp+14] for each member's cell.
                formation_command = gather = 0;
                const auto subtype = m.u8(t, 0x428b39);
                if (subtype == 5) {
                    // 0x428b44 goes through the per-member pursuit test.
                    target = hit;
                    implicit_target = true;
                } else {
                    const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0x428b58);
                    if (m.u8(car + 21, 0x428b68) && !(subtype == 3 && (m.u8(t + 16, 0x428b7b) & 2)))
                        target = hit;
                }
            }
        }
    }
    const auto head_owner = m.u8(head + 24, 0x428c72);
    if (!(m.u8(head + 18, 0x428c63) & 2) && player == head_owner) {
        // At 0x428376 a friendly target gets the ground marker.
        if (target && (!mode || m.u8(0x5044b8 + 124 * target, 0x428376) != player)) {
            m.w16(0x4b265a, target, 0x428c88);
            m.w16(0x4b265c, 20, 0x428c8f);
        } else {
            m.w16(0x5424b8, x, 0x428ca1);
            m.w32(0x4b33b8, 1, 0x428caa);
            m.w16(0x5424ba, y, 0x428cb0);
        }
    }
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto skip = [](unsigned state) {
        return (state >= 0x13 && state <= 0x30) || state == 0x5f || state == 0x31 ||
               (state >= 11 && state <= 16) || (state >= 0x46 && state <= 0x50);
    };
    const auto record = [&](unsigned t) { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x428cdb); };
    const auto local = [&](unsigned t, unsigned u) {
        if (!m.u32(0x4ba4b4, 0x428fe6)) throw Unmapped{0x489144};
        m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
        if (m.u8(t + 1, 0x48a7b1) != 2) return;
        m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
    };
    // 0x42849a and 0x428d84 send 0x79 with the previous eligible id and raw next link.
    unsigned previous = 0;
    for (unsigned n = id; n; n = next(n)) {
        const unsigned t = 0x5044a0 + 124 * n;
        const auto kind = m.u8(t + 1, 0x428ccc);
        if (!launch && kind != 2 && !(kind == 3 && (mode <= 1 || mode == 0x72 || mode == 18)))
            throw Unmapped{0x428453};
        const auto u = record(t);
        if (kind == 2) {
            const auto state = m.u8(u + 21, 0x428ce5);
            if (skip(state) || state == 0x55) continue;
        }
        if (previous || next(n)) {
            local(t, u);
            m.w16(t + 71, previous, 0x48afeb);
            m.w16(t + 73, next(n), 0x48aff2);
        }
        previous = n;
    }
    for (unsigned n = id; n; n = next(n)) {
        const unsigned t = 0x5044a0 + 124 * n, u = record(t);
        const bool vehicle = m.u8(t + 1, 0x428dbf) == 3;
        const unsigned state = vehicle ? 0 : m.u8(u + 21, 0x428dd9);
        if (launch) {
            local(t, u);
            if (!mode) m.w8(t + 37, 0, 0x48d8c6);
            launch_type_eight(n, t, x, y);
            continue;
        }
        if (skip(state) || (m.u8(t + 24, 0x428ead) != player && !(m.u8(t + 17, 0x428eb5) & 8)) ||
            (ordinary_click && !vehicle && !(m.u8(t + 16, 0x428fbe) & 128))) continue;
        // 0x428db7 and 0x428dc5 reload both values for each member.
        unsigned command = mode, member_target = target;
        const auto offset = [&](unsigned axis) {
            if (!anchor) return 0;
            return static_cast<std::int16_t>(m.u16(t + 4 + axis, 0x428ecc)) -
                   static_cast<std::int16_t>(m.u16(anchor + axis, 0x428ed6));
        };
        const auto col = std::clamp(static_cast<std::int16_t>(x) + offset(0), 0, 191);
        const auto row = std::clamp(static_cast<std::int16_t>(y) + offset(2), 0, 191);
        if (implicit_target) {
            // 0x428e35..0x428e8e. The marker precedes the eligibility check.
            const auto subtype = m.u8(t, 0x428e49);
            if ((subtype >= 64 && subtype < 67) || !pursuit_eligible(m, t, 0x5044a0 + 124 * target))
                member_target = 0;
            else command = m.u8(0x4b2770, 0x428e35) ? 0x72 : 1;
        }
        if (vehicle) {
            // 0x4286c4 or 0x429075 -> 0x48a684, EAX local mode, DX actor, BX command,
            // CX target, stacked cell, RET 4. Subtype 3 ignores the click.
            if (m.u8(t, 0x429028) == 3) continue;
            const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0x429041);
            if (!m.u8(c + 21, 0x42904b)) continue;
            local(t, c);
            if (command == 1 || command == 0x72) {
                vehicle_attack_order(n, command, member_target, row * 192 + col);
            } else {
                if (gather) command = gather;
                else if (member_target) command = delivery ? 9 : 6;
                if (command) take(flag_op(m, t + 16, 0x60000, 2));
                else m.w8(t + 37, 0, 0x48d35d);
                vehicle_move_order(n, command, member_target, row * 192 + col, true);
            }
        } else if (state != 0x55 && command >= 50 && command < 70) {
            local_spell_command(n, command, row * 192 + col);
        } else if (state != 0x55 && command == 101) {
            // 0x42865c passes the member ID in DX. 0x48ae2c uses it
            // as a vehicle subtype before the ordinary unit flag clears.
            if (!m.u32(0x4ba4b4, 0x42865c)) throw Unmapped{0x489144};
            place_vehicle_command(n, row * 192 + col);
        } else if (state != 0x55 && command == 137) {
            ability_move_command(n, member_target, 192 * row + col);
        } else if (state != 0x55 && command == 147) {
            // 0x48a7a2 precedes the ordinary command flag clears.
            // 0x48a8fe -> 0x421a50, EAX 0xf7e, plain RET.
            if (!m.u32(0x4ba4b4, 0x42865c)) throw Unmapped{0x489144};
            const bool all = m.u32(0x4b66ec, 0x421a61) == 1;
            const unsigned first = all ? 0 : player - 1;
            for (unsigned k = first; k < first + (all ? 7u : 1u); ++k) {
                const unsigned a = 0x544124 + 257 * k;
                const auto left = m.u32(a, all ? 0x421aa9 : 0x421a78);
                const auto right = m.u32(a + 4, all ? 0x421aaf : 0x421a7f);
                m.w32(a, left + 5000, all ? 0x421abe : 0x421a92);
                m.w32(a + 4, right + 5000, all ? 0x421ac4 : 0x421a99);
            }
            m.w8(0x4b264c, m.u8(0x4b264c, 0x421ad1) | 1, 0x421ad1);
        } else if (state != 0x55 && delivery) {
            delivery_command(n, delivery, col, row);
        } else if (state != 0x55 && (command == 49 || default_order)) {
            local(t, u);
            if (!restricted_unit(m, t, state)) {
                take(flag_op(m, t + 16, 0x60000, 2));
                move_to_cell(n, static_cast<std::uint16_t>(command), col, row, member_target);
            }
        } else if (state != 0x55 && member_target && command) {
            // 0x42865c or 0x428ffd, BX command, CX target, stacked cell.
            take(unit_target_order(m, heap, maps, n, member_target, 192 * row + col, command));
        } else if (state != 0x55 && gather && !target) {
            local(t, u);
            if (!restricted_unit(m, t, state)) gather_order(n, t, u, gather, col, row);
        } else if (state != 0x55) {
            local(t, u);
            // 0x48b002 and 0x48b012 return to the caller. It still
            // reserves the existing endpoint for the next member.
            if (!restricted_unit(m, t, state)) {
                // Construction joins the movement tail at 0x48d07f.
                if (building && (m.u8(0x544194 + 257 * (m.u8(t + 24, 0x48d08d) - 1), 0x48d096) & 8))
                    m.w32(u + 97, 18, 0x48d0be);
                if (mode >= 70 && mode <= 73) {
                    m.w8(t + 37, 0, mode == 71 ? 0x48ced4 : 0x48ce1f);
                    if (state != mode) m.w8(t + 8, 0, mode == 71 ? 0x48ceea : 0x48ce3d);
                }
                unsigned movement = 0;
                if (member_target) movement = 6;
                else if (construction || mode == 17 || mode == 18 || mode == 107) movement = mode;
                else if (!implicit_target) movement = formation_command;
                if (movement) take(flag_op(m, t + 16, 0x60000, 2));
                else m.w8(t + 37, 0, 0x48b494);
                move_to_cell(n, movement, col, row, member_target);
            }
        }
        // 0x76 -> 0x427cb4 (EAX column, EDX row, RET). Reserve the
        // route endpoint while later members search for their routes.
        if (!next(n)) continue;
        local(t, u);
        const auto tail = vehicle ? m.u32(0x4e9808 + 40 * m.u16(t + 2, 0x48d1c1), 0x48d228)
                                  : m.u32(u + 8, 0x48af6b);
        if (!tail) continue;
        const int tail_col = static_cast<std::int16_t>(m.u16(tail, 0x48af78));
        const int tail_row = static_cast<std::int16_t>(m.u16(tail + 2, 0x48af76));
        reserve_endpoint(m, maps, tail_col, tail_row);
    }
    // 0x428748 or 0x429118 issues 0x75 even if the movement order was skipped.
    for (unsigned n = id; n; n = next(n)) {
        const unsigned t = 0x5044a0 + 124 * n, u = record(t);
        local(t, u);
        const bool vehicle = m.u8(t + 1, 0x48d1b6) == 3;
        if (const auto tail = vehicle ? m.u32(0x4e9808 + 40 * m.u16(t + 2, 0x48d1c1), 0x48d24d)
                                      : m.u32(u + 8, 0x48afa7)) {
            const auto col = m.u16(tail, 0x48afb2), row = m.u16(tail + 2, 0x48afb2);
            take(refresh_cell(m, maps, col, row));
            for (auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2, FootprintMap::mover_minus3})
                take(refresh_footprints(m, maps, map, col, row));
        }
    }
}

// 0x41b868. The panel compares only the resource. Map cursors also
// compare the animation byte before replacing both saved backgrounds.
Passage MainMenu::resolve_cursor() {
    auto& m = memory;
    const int x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x413ea0));
    const int y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x413ea0));
    const auto current = m.u32(0x4c2c2d, 0x4157f1);
    const int mode = static_cast<std::int16_t>(m.u16(0x4b60ee, 0x41b88a));
    if (x >= 517 || mode == 2) {
        const auto id = 0x800100b9u + m.u8(0x4b342e, 0x41b896);
        if (current == id) return {};
        return show_notice(m, resources, id, 0, 0, 0xffffffff, 0, &display);
    }
    const auto hit = sprite_at(m, x, y);
    const int col = x / 24 + m.u8(0x5440e5, 0x41b909);
    const int row = y / 24 + m.u8(0x5440e4, 0x41b8e8);
    const auto house = thing_at(m, 1, col, row);
    if (house.unported) return house;
    bool animate = false;
    if (hit && !fog_at(m, (col >> 1) & 0xffff, (row >> 1) & 0xffff)) {
        const auto t = 0x5044a0 + 124 * hit;
        switch (m.u8(t + 1, 0x41b98c)) {
        case 1: {
            const auto interior = house_lets_through(m, house.value, col, row);
            if (interior.unported) return interior;
            animate = !interior.value;
            break;
        }
        case 2:
            if (house.value && house_cover(m, col, row)) break;
            animate = !(m.u8(0x4ea7c5 + 120 * m.u16(t + 2, 0x41ba01), 0x41ba13) & 1);
            break;
        default:
            animate = true;
        }
    }
    const auto id = mode > 2 ? 0x80010114u : 0x800100beu;
    animate |= mode > 2;
    if (current == id && m.u8(0x4c2d65, 0x415814) == animate) return {};
    return show_notice(m, resources, id, 0, 3, 0xffffffff, animate, &display);
}

void MainMenu::game_keys(std::array<bool, 4> keys) {
    constexpr unsigned key_bytes[] = {0x4b276c, 0x4b276e, 0x4b276d, 0x4b2770};
    for (unsigned i = 0; i < keys.size(); ++i) memory.w8(key_bytes[i], keys[i], 0x41fd58);
}

void MainMenu::prepare_game_storage() {
    if (tables) return;
    auto& m = memory;
    tables = std::make_unique<LevelTables>();
    map_surface = {128, 96, std::vector<std::uint8_t>(0x3000)};
    game_bss.resize(0x61a1f0 - 0x4c0000);
    auto bytes = [&](unsigned first, unsigned end) {
        return std::span(game_bss).subspan(first - 0x4c0000, end - first);
    };
    constexpr unsigned ranges[][2] = {
        {0x4c2db0,0x4d5b78}, {0x4da4f8,0x4e97fc}, {0x5424a0,0x5425b8},
        {0x544070,0x5440f4}, {0x544123,0x5568a4},
        {0x5568b0,0x556978},  // 50 exit-search positions, 0x43ce70
        {0x556980,0x55698c}, {0x57a990,0x57f190}, {0x57f1a4,0x57f1a8},
        {0x57f1ac,0x580a80},  // includes 30 active rows at 0x57f220 and 30 inn IDs at 0x580a08
        {0x580a80,0x6124a1}, {0x6124bc,0x612b03}, {0x61a150,0x61a1e0}, {0x61a1e4,0x61a1f0}
    };
    for (auto [first,end] : ranges) m.map(first, bytes(first,end));
    map_level_storage(m, *tables);
}

Passage MainMenu::initialize_game_lists(unsigned now) {
    auto& m = memory;
    // 0x41f380 and 0x4443e0 (EAX capacity, EDX count, EBX header).
    m.w8(0x4b33c0, 1, 0x41f39b);
    m.w32(0x5425ac, 0x4e77e8, 0x41f3a1);
    m.w32(0x5425b0, 0x4c4238, 0x41f3a7);
    m.w32(0x5424b0, 0x4c2dc0, 0x41f3ad);
    m.w32(0x5424b4, 0x4da4f8, 0x41f3c2);
    reset_lists(m);
    m.w32(0x4b48c0, 0x4227fc, 0x444470);

    // 0x412ea8 selects the next 64 KiB boundary even for aligned allocations.
    if (!m.u32(0x4c2b20, 0x412ea8)) {
        const auto block = calloc_41056c(m, heap, 0x20000);
        if (block.unported) return block;
        m.w32(0x4c2b20, block.value, 0x412ea8);
        m.w32(0x4c2b24, (block.value & 0xffff0000) + 0x10000, 0x412ea8);
    }
    const auto lookup = resources.entry(0x80010002);
    if (lookup.size() < 65536) return {0, 0x412ea8};
    draw.blend_memory = &m;
    const auto target = m.u32(0x4c2b24, 0x412ea8);
    for (unsigned i = 0; i < 65536; ++i) m.w8(target + i, lookup[i], 0x412ea8);
    fill(m, 0x4c2de8, 0x1400, 0, 0x41f380);
    for (auto a : {0x4b33b4,0x4b33b0,0x4b33ac}) m.w32(a, 0, 0x41f380);
    rng.seed(now);
    resources.entry(0x80010019);
    m.w32(0x542530, 0, 0x41f380);
    return {1, 0};
}

// 0x41fd58, message 0x1402 after a movie, scenario briefing or restart.
Passage MainMenu::enter_game(std::span<const std::uint8_t> levels, unsigned now,
                             std::array<bool, 4> keys, const std::function<void()>& pump,
                             std::optional<unsigned> tips) {
    try {
        auto& m = memory;
        if (m.u32(0x4b6e84, 0x41fd58) != (restart_pending() ? 5u : 4u) || m.u16(0x4b26ca, 0x41fd58))
            return {0, 0x41fd58};
        if (scenario_pending()) {
            // 0x46b8bd and 0x46b6c6 dispatch directly via 0x414048.
            m.w32(0x4b2638, 1, 0x414059);
            if (auto clear = reset_44_globals(m); clear.unported) return clear;
            m.w32(0x4b25a4, 0x41fd58, 0x41406c);
            pending_launch = Launch::none;
        }
        prepare_game_storage();
        m.w32(0x4c29ec, now, 0x41fd58);
        game_keys(keys);
        m.w8(0x4b264c, 0xff, 0x41ff67);
        m.w8(0x5440dd, 0, 0x41ff67);

        if (auto init = initialize_game_lists(now); init.unported) return init;
        if (m.u8(0x4b266d, 0x41ff94)) return {0, 0x42a450};
        reset_visibility(m);
        if (auto clear = clear_556410(m); clear.unported) return clear;
        for (auto a : {0x5440e4,0x5440e2,0x5440e5,0x5440e3}) m.w8(a, 0, 0x41ff94);
        const auto index = 44 * m.u8(0x544122, 0x42000a) + 4 * m.u32(0x4b66e8, 0x42000a);
        MissionStart mission{
            .memory = m, .tables = *tables, .resources = resources, .heap = heap,
            .maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800), .rand = rng, .screen = &display, .minimap = &map_surface,
            .level_file = levels, .level = static_cast<std::uint8_t>(m.u32(0x4b2774 + index, 0x420003)), .pump = pump,
            .report = [](int, unsigned) -> bool { throw Unmapped{0x41051c}; }, .missing = {},
            .level_error = [](int, const std::string&) -> bool { throw Unmapped{0x41051c}; }
        };
        const auto result = start_mission(mission, false);
        if (result.unported || result.quit) return {0, result.unported};
        // 0x48dd1c calls 0x478a6c("tips", 1). Failed open and failed query
        // both return the default. A zero setting leaves the previous flag alone.
        if (m.u32(0x4b66ec, 0x48dd1d) != 1) {
            m.w32(0x4ba514, tips.value_or(1), 0x48dd35);
            if (m.u32(0x4ba514, 0x48dd3a)) m.w32(0x4b2648, 1, 0x420018);
        }
        m.w32(0x4b2638, 0, 0x41407e);
        if (restart_pending()) {
            pending_launch = Launch::none;
            set_effects_volume(m.u8(0x4b76b0, 0x46c671) ? 20 * m.u8(0x4b76b2, 0x46c67c) - 1280 : -10000);
            finish_confirmation();
            return {1, 0};
        }
        // Return to 0x46b6dc (confirmed) or 0x46b8d3 (first orders).
        m.w32(0x4b74b8, 0xffffffff, 0x46b6e8);
        m.w16(0x4b74cc, 0, 0x46b6ed);
        m.w16(0x5e1d00, 0, 0x46b6f4);
        m.w32(0x4b6e84, 5, 0x46b6fb);
        return {1, 0};
    } catch (Unmapped u) {
        return {0, u.address};
    }
}

// 0x4185f0, EAX fine x, EDX fine y, plain RET. The original clips
// from -12 to +60 relative to the tile origin, with exclusive upper bounds.
void MainMenu::redraw_cell(int x, int y) {
    const int left = memory.u8(0x5440e5, 0x4185fc);
    const int top = memory.u8(0x5440e4, 0x418618);
    if (x < left || x >= left + 22 || y < top || y >= top + 20) return;
    const auto saved = draw.clip;
    const int px = 24 * (x - left - left % 2);
    const int py = 24 * (y - top - top % 2);
    set_clip({std::clamp(px - 12, 0, 517), std::clamp(px + 59, 0, 517),
              std::clamp(py - 12, 0, 452), std::clamp(py + 59, 0, 452)});
    const auto result = view_redraw(memory, display, 2);
    set_clip(saved);
    if (result.unported) throw Unmapped{result.unported};
}

// 0x41913c, flag 1 sets a viewport clip and flag 2 retains the caller's clip.
void MainMenu::Display::draw_view(Memory& m, unsigned flag) {
    if (flag > 2) throw Unmapped{0x41913c};
    if (flag == 1) terrain = {640, 480, std::vector<std::uint8_t>(640 * 480)};
    const auto saved = menu.draw.clip;
    const bool skip = menu.draw.skip_drawing;
    menu.draw.skip_drawing = false;
    // 0x414a54 converts the exclusive bounds to inclusive clipping limits.
    if (flag == 1) menu.set_clip({0, 517, 0, 452});
    const int x0 = -24 * (m.u8(0x5440e5, 0x419186) % 2);
    const int y0 = -24 * (m.u8(0x5440e4, 0x4191a8) % 2);
    const int left = m.u8(0x5440e3, 0x4191cb);
    const int top = m.u8(0x5440e2, 0x4191e3);
    const auto paint = [&](unsigned id, int frame, int x, int y, int key) {
        const auto result = draw_frame(menu.blitter, menu.draw, menu.frames, resources.entry(id),
                                       id, frame, x, y, 0, &terrain, nullptr, key);
        if (result.unported) throw Unmapped{result.unported};
        m.w32(0x4c2c1c, menu.draw.last_result, 0x4138b0);
    };
    const auto paint_view = [&](int r, int rows, int c, int cols) {
        for (int row = top + r, y = y0 + 48 * r; row < top + rows && row < 96; ++row, y += 48) {
            for (int col = left + c, x = x0 + 48 * c; col < left + cols && col < 96; ++col, x += 48) {
                const auto tile = m.u16(0x4d5b78 + 2 * (96 * row + col), 0x419267);
                paint(0x80010003 + m.u8(0x4da4e0 + ((tile >> 2) & 15), 0x41928d), tile & 3, x, y, -1);
                if (tile < 0x8000)
                    paint(0x8001000d + m.u8(0x4da4f0 + (tile >> 12), 0x4192db), (tile >> 6) & 63, x, y, 0);
            }
        }

        // 0x419880. The neighbour uses the next word but tests the next *row*
        // of visibility. Preserve that mismatch and the separate first-column test.
        if (!m.u8(0x4b2677, 0x419889)) {
            const int first = m.u8(0x5440e5, 0x4198b6);
            const int start = m.u8(0x5440e4, 0x419898);
            const auto overlay = [&](unsigned cell, int col, int row, int x, int y, bool higher, bool edge) {
                const bool fog = fog_at(m, col / 2, row / 2);
                const auto frame = ground_frame(m.u16(cell, 0x41990b) >> 11, fog);
                const bool special = frame == 2 || frame == 8;
                if (higher ? special || (frame >= 12 && frame < 27 && !(edge && fog))
                           : !special && frame < 12)
                    paint(m.u32(0x4b2768, 0x4199ab), frame, x, y, 0);
            };
            for (int row = start, y = -88; row < start + 24 && row < 192; ++row, y += 24) {
                unsigned cell = 0x4f1f28 + 2 * (192 * row + first);
                int x = -147;
                overlay(cell, first, row, x, y, true, true);
                for (int col = first; col < first + 26 && col < 192; ++col, cell += 2, x += 24) {
                    overlay(cell + 2, col, row + 1, x + 24, y, true, false);
                    overlay(cell, col, row, x, y, false, false);
                }
            }
        }
    };
    if (flag) {
        paint_view(0, 12, 0, 12);
    } else {
        // 0x419345 shifts the terrain vertically first, then horizontally.
        const auto shift = [&](Rect src, Rect dst) {
            const auto result = blit(menu.blitter, menu.draw, terrain, src, &terrain, dst, 0, false);
            if (result.unported) throw Unmapped{result.unported};
        };
        const int dy = m.u8(0x5440e4, 0x419345) - static_cast<std::int16_t>(m.u16(0x4b272c, 0x419345));
        const int dx = m.u8(0x5440e5, 0x419345) - static_cast<std::int16_t>(m.u16(0x4b272a, 0x419345));
        if (dy) {
            const int n = std::abs(dy), d = n * 24;
            if (dy < 0) {
                shift({0, 0, 518, 453 - d}, {0, d, 518, 453});
                menu.set_clip({0, 517, 0, d + 11});
                paint_view(0, n / 2 + 1, 0, 12);
            } else {
                shift({0, d, 518, 453}, {0, 0, 518, 453 - d});
                menu.set_clip({0, 517, 453 - d, 452});
                paint_view(8 - n / 2, 11, 0, 12);
            }
            menu.set_clip(saved);
        }
        if (dx) {
            const int n = std::abs(dx), d = n * 24;
            if (dx < 0) {
                shift({0, 0, 518 - d, 453}, {d, 0, 518, 453});
                menu.set_clip({0, d + 23, 0, 452});
                paint_view(0, 11, 0, n / 2 + 1);
            } else {
                shift({d, 0, 518, 453}, {0, 0, 518 - d, 453});
                menu.set_clip({518 - d, 517, 0, 452});
                paint_view(0, 11, 9 - n / 2, 12);
            }
        }
    }
    menu.set_clip(saved);
    menu.draw.skip_drawing = skip;
}

// 0x429248, AX kind, EDX thing, BX id, RET. Units precede cars in each cell.
// Signed endpoints are narrowed to bytes for the map lookup.
Passage MainMenu::check_neighbors(unsigned t) {
    auto& m = memory;
    const auto kind = m.u8(t + 1, 0x429255);
    const bool house = kind == 1;
    const auto subtype = m.u8(t, 0x429281);
    if (kind == 2 && m.u8(0x4b3c38 + 32 * subtype, 0x42928b) == 1) return {};
    const int height = house ? m.u8(0x4b5e53 + 24 * subtype, 0x4292da) : 0;
    const int width = house ? m.u8(0x4b5e54 + 24 * subtype, 0x4292eb) : 0;
    const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x429298));
    const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x4292a5));
    for (int row = y - 1; row <= y + height + 1; ++row) {
        for (int col = x - 1; col <= x + width + 1; ++col) {
            auto hit = thing_at(m, 2, col, row);
            if (hit.unported) return hit;
            if (!hit.value) {
                hit = thing_at(m, 3, col, row);
                if (hit.unported) return hit;
                if (!hit.value || !m.u8(0x5044b8 + 124 * hit.value, 0x429355)) continue;
            }
            const auto owner = m.u8(0x5044b8 + 124 * hit.value, 0x429371);
            const auto old = m.u8(t + 24, 0x42936e);
            if (owner == old || owner != m.u8(0x4b342c, 0x42937b)) continue;
            // 0x429396 -> 0x48a684, EAX local mode, DX neighbor, BX 108,
            // CX neutral thing, stack zero, RET 4.
            if (!m.u32(0x4ba4b4, 0x48a69d)) return {0, 0x489144};
            const auto actor = 0x5044a0 + 124 * hit.value;
            m.w8(actor + 18, m.u8(actor + 18, 0x48a7ad) & ~16, 0x48a7ad);
            if (m.u8(actor + 1, 0x48a7b1) != 2) return {0, 0x48d1b6};
            const auto u = 0x4ea7a0 + 120 * m.u16(actor + 2, 0x48a7bf);
            m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & 127, 0x48a7df);
            const auto state = m.u8(u + 21, 0x48a837);
            if (state == 2 || state == 3 || (m.u8(actor + 18, 0x48a847) & 32)) return {};
            const auto id = (t - 0x5044a0) / 124;
            const auto p = 257 * (owner - 1);
            switch (m.u8(t + 1, 0x48bafd)) {
            case 2: {
                const auto count = 0x544141 + p + m.u8(t, 0x48bb2c);
                m.w8(count, m.u8(count, 0x48bb2e) + 1, 0x48bb2e);
                m.w16(0x544190 + p, m.u16(0x544190 + p, 0x48bb42) + 1, 0x48bb42);
                m.w16(0x54418e + p, m.u16(0x54418e + p, 0x48bb57) + 1, 0x48bb57);
                m.w16(0x5441e5 + p, m.u16(0x5441e5 + p, 0x48bb6a) + 1, 0x48bb6a);
                transfer_unit(id, old, owner);
                break;
            }
            case 1: {
                const auto count = 0x544134 + p + m.u8(0x4b5e4c + 24 * subtype, 0x48bbaf);
                m.w8(count, m.u8(count, 0x48bbbb) + 1, 0x48bbbb);
                m.w16(0x5441e1 + p, m.u16(0x5441e1 + p, 0x48bbcf) + 1, 0x48bbcf);
                m.w16(0x5441e3 + p, m.u16(0x5441e3 + p, 0x48bbe4) + 1, 0x48bbe4);
                // 0x48bc04 calls 0x44be14, AX house, DX old and BX new
                // zero-based player indices, plain RET.
                const auto r = transfer_house(m, id, int(old) - 1, int(owner) - 1);
                if (r.unported) return r;
                break;
            }
            case 8:
                m.w8(0x5044b8 + 124 * id, owner, 0x48bc22);
                break;
            }
            m.w8(t + 24, owner, 0x48bc2e);
            if (hit.value == m.u16(0x4b274c, 0x48bc31))
                m.w8(0x4b264c, m.u8(0x4b264c, 0x48bc3a) | 4, 0x48bc3a);
            if (auto r = flag_op(m, t + 16, 128, 1); r.unported) return r;
            return owner_sound(actor, 0x800201f0);
        }
    }
    return {};
}

Passage MainMenu::owner_sound(unsigned t, unsigned resource) {
    auto& m = memory;
    if (unit_trace) unit_trace->sounds.push_back({t, 0, resource});
    // 0x47c92c, EAX Thing, EDX resource, plain RET. Only the
    // local owner requests the sound, regardless of the camera.
    const auto owner = m.u8(t + 24, 0x47c930);
    if (owner == m.u8(0x4b342c, 0x47c933)) {
        const int volume = m.u8(0x4b76b0, 0x47c93b)
            ? 20 * m.u8(0x4b76b2, 0x47c946) - 1280 : -10000;
        if (unit_trace) unit_trace->training_sound = {resource, 0, unsigned(volume)};
        play_effect(resource, false, volume);
    }
    return {};
}

// 0x47c264, EAX thing pointer, EDX loop flag, EBX resource, plain RET.
MainMenu::SoundResult MainMenu::unit_sound(unsigned t, bool loop, unsigned resource) {
    auto& m = memory;
    if (unit_trace) unit_trace->sounds.push_back({t, loop, resource});
    const int col = static_cast<std::int16_t>(m.u16(t + 4, 0x47c269));
    const int row = static_cast<std::int16_t>(m.u16(t + 6, 0x47c28e));
    const int left = m.u8(0x5440e5, 0x47c26d), top = m.u8(0x5440e4, 0x47c292);
    const bool in_view = (col >= left && col <= left + 22 && row >= top && row <= top + 20) ||
                         (m.u8(t + 16, 0x47c2b2) & 1);
    if (!loop && unit_trace && !unit_trace->pursuit[0]) unit_trace->pursuit = {t, loop, resource, in_view};
    if (!in_view) return {SoundPath::outside, resource};
    return tile_sound(col, row, loop, resource);
}

// 0x47c1b0, AX column, DX row, EBX loop flag, ECX resource.
MainMenu::SoundResult MainMenu::tile_sound(int col, int row, bool loop, unsigned resource) {
    auto& m = memory;
    if (fog_at(m, (col & 65535) / 2, (row & 65535) / 2)) return {SoundPath::hidden, unsigned(loop)};
    if (loop) {
        const auto slot = resource - 0x80020056u;
        m.w32(0x5e1db0, m.u32(0x5e1db0, 0x47c216) | (1u << (slot & 31)), 0x47c220);
        return {SoundPath::loop_request, 1};
    }
    return {SoundPath::one_shot, play_one_shot(resource).ebx};
}

// 0x47ba54, AX thing, plain RET. Colliding keys retain insertion order.
void MainMenu::remember_image(unsigned id) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    if (const auto frame = m.u16(t + 79, 0x47ba6e)) {
        const int x = static_cast<std::int16_t>(m.u16(t + 4, 0x47ba79));
        const int y = static_cast<std::int16_t>(m.u16(t + 6, 0x47ba86));
        const int key = 192 * x + y;
        const auto allocation = calloc_41056c(m, heap, 20);
        if (allocation.unported) throw Unmapped{allocation.unported};
        const auto node = allocation.value;
        m.w32(node, key, 0x47baa1);
        m.w16(node + 4, m.u8(t + 1, 0x47baa5), 0x47baa8);
        m.w16(node + 6, m.u8(t, 0x47baac), 0x47baae);
        m.w16(node + 8, m.u8(t + 24, 0x47bab2), 0x47bab5);
        m.w32(node + 12, m.u32(t + 10, 0x47bab9), 0x47babc);
        m.w16(node + 10, frame - 1, 0x47bac4);
        m.w32(node + 16, 0, 0x47bafb);
        const unsigned bucket = 0x4b9c1c + 4 * ((29 * key + 431) % 2048 % 500);
        unsigned link = bucket;
        while (const auto old = m.u32(link, 0x47bb02)) link = old + 16;
        m.w32(link, node, link == bucket ? 0x47bb0c : 0x47bb29);
    }
}

// 0x44a808, AX house, plain RET. Event 10 leaves an unowned ruin.
// Relocation at 0x42be86 also removes owned buildings and foundations.
void MainMenu::remove_ruin(unsigned id) {
    if (!id) return;
    auto& m = memory;
    const auto take = [](Passage result) {
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    };
    const auto t = 0x5044a0 + 124 * id;
    remember_image(id);
    const auto player = m.u8(t + 24, 0x44a832);
    if (player >= 1 && player <= 8 && m.u16(0x503f2a + 7 * m.u16(t + 2, 0x44a844), 0x44a854)) {
        const auto category = m.u8(0x4b5e4c + 24 * m.u8(t, 0x44a86e), 0x44a885);
        const auto count = 0x544134 + 257 * (player - 1) + category;
        m.w8(count, m.u8(count, 0x44a891) - 1, 0x44a891);
    }
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    take(unlink_house(m, maps, id));
    detach_pursuers(id);
    if (const auto owner = m.u8(t + 24, 0x44a8b7)) {
        const auto head = 0x5441a1 + 257 * (owner - 1);
        if (m.u16(head, 0x44a8cf) == id) m.w16(head, m.u16(t + 61, 0x44a8d8), 0x44a8df);
        if (m.u16(head + 2, 0x44a8ee) == id) m.w16(head + 2, m.u16(t + 59, 0x44a906), 0x44a90e);
        if (const auto back = m.u16(t + 59, 0x44a928))
            m.w16(0x5044dd + 124 * back, m.u16(t + 61, 0x44a947), 0x44a94e);
        if (const auto forward = m.u16(t + 61, 0x44a968))
            m.w16(0x5044db + 124 * forward, m.u16(t + 59, 0x44a989), 0x44a990);
        m.w16(t + 61, 0, 0x44a9a5);
        m.w16(t + 59, 0, 0x44a9ad);
    }
    const auto prev = m.u16(t + 75, 0x44a9ed), next = m.u16(t + 77, 0x44aa2f);
    if (m.u16(0x4b26d0, 0x44a9b5) == id) m.w16(0x4b26d0, next, 0x44a9d4);
    if (prev) m.w16(0x5044ed + 124 * prev, next, 0x44aa15);
    if (next) m.w16(0x5044eb + 124 * next, prev, 0x44aa4e);
    m.w16(t + 77, 0, 0x44aa6d);
    const auto slot = m.u16(t + 2, 0x44aa74);
    m.w16(t + 75, 0, 0x44aa7b);
    fill(m, 0x503f28 + 7 * slot, 7, 0, 0x44aa9e);
    fill(m, t, 124, 0, 0x44aaba);
}

// 0x4295a8. The timer sampled at entry travels in EBX to the unit step.
Passage MainMenu::update_entities(unsigned now) {
    auto& m = memory;
    if (world_clock) now = world_clock();
    if (const auto result = tick_events(m); result.unported) return result;
    if (m.u8(0x4b266e, 0x4295c1)) return {0, 0x410988};
    auto id = m.u16(0x4b26d0, 0x4295d7);
    m.w32(0x5e1db0, 0, 0x47c6ab);
    m.w32(0x5568a0, 0, 0x4295e3);

    // 0x421408 queues the end marker only inside the extended viewport.
    const int x = static_cast<std::int16_t>(m.u16(0x5440f4, 0x42140b));
    const int y = static_cast<std::int16_t>(m.u16(0x5440f6, 0x42141b));
    const int top = m.u8(0x5440e4, 0x421431);
    const int left = m.u8(0x5440e5, 0x421453);
    if (x && y && y >= top - 4 && y <= top + 24 && x >= left - 4 && x <= left + 26)
        queue_sprite(m, 0x80010112, 0, 24 * (x - left) - 147, 24 * (y - top) - 88, 0, 0x3fc, 0, 0, 0, 0);

    while (id) {
        const unsigned t = 0x5044a0 + 124 * id;
        const auto next = m.u16(t + 0x4d, 0x429603);
        if (auto phase = m.u8(t + 0x1c, 0x429600)) {
            ++phase;
            m.w8(t + 0x1c, phase == 5 || phase == 9 || phase == 13 ? 0 : phase, 0x429612);
        }
        const unsigned kind = m.u8(t + 1, 0x429628);
        if (kind == 6 && (m.u8(t + 16, 0x42975f) & 32)) {
            id = next;
            continue;
        }
        if (kind == 1 || kind == 4 || kind == 6 || (kind == 2 && !(m.u8(t + 16, 0x4296b6) & 32)) ||
            (kind == 5 && m.u8(t, 0x4297b8))) {
            if (unit_trace) unit_trace->draw.push_back({kind, t, id});
            queue_thing(m, kind, t, id);
            if (kind == 1 || kind == 2) queue_marker(m, t);
            if (kind == 1) {
                if (m.u8(t + 21, 0x429659) & 4) {
                    remove_ruin(id);
                    if (m.u16(0x4b274c, 0x42966b) == id)
                        m.w8(0x4b264c, m.u8(0x4b264c, 0x429679) | 4, 0x429679);
                    id = next;
                    continue;
                }
                if (m.u8(t + 22, 0x429685) & 64) {
                    m.w8(t + 22, m.u8(t + 22, 0x42968e) & ~64, 0x42968e);
                    m.w8(t + 27, 0, 0x429692);
                }
                if (m.u8(t + 24, 0x429696) > 8) {
                    if (auto r = check_neighbors(t); r.unported) return r;
                }
            }
            if (kind != 2) {
                id = next;
                continue;
            }
        }
        if (kind == 5) {
            // 0x4297b8, subtype zero. Test visibility before advancing the frame.
            const auto player = m.u8(0x4b342c, 0x4297c1);
            const auto frame = m.u8(t + 8, 0x4297cc);
            const auto half = [&](unsigned address) {
                return static_cast<std::uint16_t>(static_cast<std::int16_t>(m.u16(address, 0x4297e1)) / 2);
            };
            if (player == m.u8(t + 24, 0x4297c7) || frame || spell_mask(m, player - 1, 5, half(t + 4), half(t + 6))) {
                if (unit_trace) unit_trace->draw.push_back({kind, t, id});
                queue_thing(m, kind, t, id);
            }
            if (frame > 1) m.w8(t + 8, frame == 5 ? 1 : frame + 1, 0x429831);
            id = next;
            continue;
        }
        if (kind == 3) {
            if (!(m.u8(t + 16, 0x429706) & 32)) {
                queue_thing(m, kind, t, id);
                queue_marker(m, t);
            }
            const auto result = m.u8(t, 0x429723) == 3 ? tick_car_three(id) : tick_car(id);
            if (result.unported) return result;
            if (m.u8(t + 17, 0x47c735) & 64) unit_sound(t, true, 0x80020064);
            if (m.u8(t, 0x47c80e) <= 4 && (m.u8(t + 16, 0x47c814) & 2)) {
                // 0x47c4c0, EAX thing -> loop slot. Subtypes 0 and 4 share a handler.
                const auto sub = m.u8(t, 0x47c55a);
                unsigned slot = 13;
                if (sub != 3) {
                    const auto hp = m.u8(0x4e9815 + 40 * m.u16(t + 2, 0x47c615), 0x47c62e);
                    const auto half = m.u16(0x4b4804 + 28 * sub, 0x47c640) / 2;
                    slot = (hp < half ? 17 : 10) + (sub == 4 ? 0 : sub);
                }
                unit_sound(t, true, 0x80020056u + slot);
            }
            id = next;
            continue;
        }
        if (kind == 8) {
            if (!(m.u8(t + 16, 0x429851) & 32)) queue_thing(m, kind, t, id);
            const auto owner = m.u8(t + 24, 0x429867);
            if (owner == 9 || owner == 10) {
                if (auto result = check_neighbors(t); result.unported) return result;
            }
            tick_type_eight(id, t);
            if (m.u8(t + 17, 0x47c735) & 64) unit_sound(t, true, 0x80020064);
            if (m.u8(t + 16, 0x47c82f) & 2) unit_sound(t, true, 0x80020056);
            id = next;
            continue;
        }
        if (kind == 7) {
            if (m.u32(t + 10, 0x42977e)) {
                if (unit_trace) unit_trace->draw.push_back({kind, t, id});
                queue_thing(m, kind, t, id);
            }
            const auto sub = m.u8(t, 0x429794);
            if (sub == 1 || sub == 3 || sub == 4) {
                if (sub == 1) {
                    update_spell_area(t, id);
                } else if (sub == 3 ? (m.u8(t + 20, 0x455e64) & 1) : m.u8(t + 8, 0x455ecc) == 3)
                    remove_item(id);
                if (!(m.u8(0x542530, 0x455edc) & 1))
                    m.w8(t + 8, (m.u8(t + 8, 0x455eec) + 1) & 3, 0x455eec);
            } else if (sub != 0 && sub != 2) return {0, 0x455e44};
            if (m.u8(t, 0x47c730) == 3) unit_sound(t, true, 0x80020065);
            if (m.u8(t + 17, 0x47c735) & 64) unit_sound(t, true, 0x80020064);
            id = next;
            continue;
        }
        if (kind != 2) return {0, 0x42963a};
        const auto owner = m.u8(t + 24, 0x4296d3);
        if (owner == 9 || owner == 10) {
            if (unit_trace) unit_trace->nearby = {2, t, id};
            if (auto result = check_neighbors(t); result.unported) return result;
        }
        const bool on_map = !(m.u8(t + 16, 0x4296b6) & 32);
        if (unit_trace && on_map) unit_trace->on_map = {t, id, now};
        if (const auto step = update_unit(t, id, now); step.unported) return step;
        if (unit_trace && on_map && unit_trace->checkpoint == 0x47c730) return {0, 0x47c730};
        // 0x47c730, EAX thing.
        auto request = [&](unsigned slot) { unit_sound(t, true, 0x80020056u + slot); };
        if (m.u8(t + 17, 0x47c735) & 0x40) request(14);
        const auto sub = m.u8(t, 0x47c782);
        if (sub == 5) request(14);
        if (sub == 67) {
            if (m.u8(0x4ea7b5 + 120 * m.u16(t + 2, 0x47c7e7), 0x47c7f6) == 0x55)
                request(5);
        } else if (m.u8(t + 16, 0x47c814) & 2) {
            // 0x47c4c0, EAX thing -> loop slot.
            switch (sub) {
            case 68: request(4); break;
            case 15: request(6); break;
            case 25: request(7); break;
            case 35: request(8); break;
            case 45: request(9); break;
            case 70: request(20); break;
            }
        }
        id = next;
    }
    // 0x47c6b4 visits all 21 loop resources. 0x410f24 scans ten
    // channels for each inactive loop and stops any matching channel.
    for (unsigned slot = 0; slot < 21; ++slot) {
        if (m.u32(0x5e1db0, 0x47c6cd) & (1u << slot)) {
            if (check_channels(0x80020056u + slot)) continue;
            const int volume = m.u8(0x4b76b0, 0x47c6e4) ? 20 * m.u8(0x4b76b2, 0x47c6ef) - 1280 : -10000;
            play_effect(0x80020056u + slot, true, volume);
        } else stop_effects(0x80020056u + slot);
    }
    return {};
}

// 0x451768, EAX signed frame remainder modulo 420, plain RET.
static void recharge(Memory& m, int remainder) {
    for (auto id = m.u16(0x4b26d0, 0x451770); id;) {
        const auto t = 0x5044a0 + 124 * id;
        if (m.u8(t + 1, 0x451781) == 2) {
            const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x451790);
            const auto state = m.u8(u + 0x15, 0x4517a0);
            if (state != 2 && state != 3) {
                const auto sub = m.u8(t, 0x4517d9);
                const auto type = 0x4b3c38 + 32 * sub;
                const int cap = m.u8(type + 18, 0x4517e2);
                m.w8(u + 18, std::min(cap, m.u8(u + 18, 0x4517d1) + 1), 0x451808);
                auto heal = [&](unsigned at) {
                    const int limit = m.u16(type + 1, 0x451831);
                    m.w16(u + 16, std::min(limit, m.u16(u + 16, 0x451819) + 1), at);
                };
                if (sub == 6) heal(0x451858);
                if (m.u8(u + 0x23, 0x45186e) & 8) heal(0x4518bc);
                if (m.u8(t + 16, 0x4518c6) & 1)
                    m.w8(0x4b264c, m.u8(0x4b264c, 0x4518cf) | 4, 0x4518cf);
            }
        }
        id = m.u16(t + 0x4d, 0x4518d9);
    }
    if (!remainder) {
        for (unsigned offset = 0; offset < 0xc0c; offset += 257)
            if (m.u8(0x544194 + offset, 0x4518f1) & 8)
                m.w32(0x54412c + offset, 5000, 0x4518fa);
    }
}

Passage MainMenu::evaluate_triggers() {
    return tick_triggers(memory, heap, [this](unsigned id, unsigned args) { script_move(id, args); },
                         unit_trace ? &unit_trace->damage_selector : nullptr);
}

// 0x415e04, no arguments, plain RET. Preserve the live entities for
// 0x469090, but release their mission-owned lists before the result.
void MainMenu::cleanup_mission() {
    auto& m = memory;
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    m.w32(0x4b3ae4, 0, 0x415e10);
    if (m.u8(0x4b2663, 0x415e0a)) {
        for (unsigned t = 0x5044a0 + 124; t < 0x5044a0 + 124 * 2048; t += 124) {
            const auto type = m.u8(t + 1, 0x415e26);
            // 0x42da38 and 0x43c6a4 both clear the route at +4 and tail at +8.
            if (type == 2) replace_route(m, heap, 0x4ea7a0 + 120 * m.u16(t + 2, 0x42da50), 0);
            if (type == 3) replace_route(m, heap, 0x4e9800 + 40 * m.u16(t + 2, 0x43c6b9), 0);
            check(free_args(m, heap, m.u32(t + 45, 0x415e4c)));
            m.w32(t + 45, 0, 0x415e5b);
        }
    }
    const auto clear_lists = [&](unsigned offset, unsigned at) {
        for (unsigned t = 0x5044a0; t < 0x5044a0 + 124 * 2048; t += 124) {
            for (auto node = m.u32(t + offset, at); node;) {
                const auto next = m.u32(node + 4, at + 12);
                heap.free(node);
                node = next;
            }
            m.w32(t + offset, 0, at + 29);
        }
    };
    if (m.u8(0x4b2666, 0x415e69)) {
        check(free_triggers(m, heap));
        clear_lists(81, 0x415e7b);
    }
    if (m.u8(0x4b2663, 0x415ea6))
        for (unsigned k = 0; k < 13; ++k) check(reset_ai_block(m, k));
    clear_lists(49, 0x415ec2);

    // 0x47bd18 visits every coordinate, Y outermost.
    for (unsigned y = 0; y < 192; ++y)
        for (unsigned x = 0; x < 192; ++x)
            forget_house(m, heap, x, y);
    // 0x47dcdc detaches one request and ages the remaining queue per iteration.
    while (const auto head = m.u32(0x5e1dc0, 0x47dcdf)) {
        const auto next = m.u32(head + 26, 0x47dceb);
        m.w32(head + 26, 0, 0x47dcee);
        for (auto n = next; n; n = m.u32(n + 26, 0x47dcff))
            m.w32(n + 22, m.u32(n + 22, 0x47dcfb) + 50, 0x47dcfb);
        m.w32(0x5e1dc0, next, 0x47dd0e);
        heap.free(head);
    }
    fill(m, 0x5425b8, 0x1a5e, 0, 0x446a08);
    m.w8(0x4b3ae4, 0, 0x446a13);
    m.w16(0x4b60ee, 1, 0x415f03);
    m.w16(0x4b6168, 0, 0x44fed7);
    m.w16(0x4b274c, 0, 0x415f0f);
}

void MainMenu::end_mission() {
    auto& m = memory;
    cleanup_mission();
    clear_both_pages();
    m.w8(0x4c2d57, 1, 0x414034);
    const bool won = m.u16(0x4b274e, 0x41a855) || m.u16(0x4b2752, 0x41a85f);
    display.set_palette(m, (won ? 0x8004000f : 0x80040017) + m.u8(0x4b342e, 0x41a86b));
    m.w16(0x4b26ca, 1, 0x41a892);
}

// 0x41fdec -> 0x41a59e, then 0x46cc40 (EAX panel, EDX X) and
// 0x46cc4c (no arguments). Both helpers return with plain RET.
Passage MainMenu::draw_result() {
    auto& m = memory;
    stop_effects();
    const unsigned side = m.u8(0x4b342e, 0x41a5bf);
    const bool won = m.u16(0x4b274e, 0x41a5a3) || m.u16(0x4b2752, 0x41a5ad);
    sprite((won ? 0x80040013 : 0x8004001b) + side, 0, 0, 0);
    m.w32(0x5e1d78, 0x800100c5 + side, 0x46cc40);
    m.w32(0x4b7728, 112, 0x46cc45);
    set_font(resources, text, 0x800100e7 + 4 * side);
    const TextTarget target{blitter, draw, frames, &display.back};
    draw_centred(resources, text, target, 0, 154, 640, resources.entry(won ? 0x80000415 : 0x80000416));
    const unsigned p = 257 * (m.u8(0x4b342c, 0x46cca8) - 1);
    const auto total = static_cast<std::int16_t>(m.u16(0x54418e + p, 0x46ccfc));
    const auto left = static_cast<std::int16_t>(m.u16(0x544190 + p, 0x46cd47));
    const int stats[] = {static_cast<std::int32_t>(m.u32(0x544124 + p, 0x46ccb5)), total, left, total - left,
                         static_cast<std::int16_t>(m.u16(0x5441e1 + p, 0x46cde9)),
                         static_cast<std::int16_t>(m.u16(0x544130 + p, 0x46ce34))};
    for (unsigned i = 0; i < 6; ++i) {
        move_to(text, 144, 174 + 20 * i);
        const auto format = resources.entry(0x80000417 + i);
        for (unsigned j = 0; j < format.size() && format[j]; ++j) {
            if (format[j] != '%') draw_char(resources, text, target, format[j]);
            else {
                if (++j >= format.size() || format[j] != 'd') throw Unmapped{0x49a559};
                for (auto c : std::to_string(stats[i])) draw_char(resources, text, target, c);
            }
        }
    }
    set_font(resources, text, 0x800100e9 + 4 * side);
    return present_screen(m, display);
}

void MainMenu::begin_game_frame() {
    auto& m = memory;
    // 0x41a4c0 clears one of two 0xa00-byte buffers and toggles the low byte.
    const auto index = m.u32(0x4b33ac, 0x41a4cc);
    for (unsigned i = 0; i < 0xa00; i += 4) m.w32(0x4c2de8 + index * 0xa00 + i, 0, 0x41a4f1);
    m.w32(0x4b33b0 + 4 * index, 0, 0x41a501);
    m.w8(0x4b33ac, index ^ 1, 0x41a508);

    // 0x429ae0 compares AX after shifting the 0x488bc0 counter by eight.
    const auto epoch = static_cast<std::uint16_t>(m.u32(0x61a1ec, 0x488bc0) >> 8);
    if (epoch != m.u16(0x556890, 0x429ae6)) {
        m.w16(0x556890, epoch, 0x429af5);
        for (unsigned base = 0x580a80 + 0xbe31; base != 0x580a80 + 0x46f71; base += 0x7628)
            for (unsigned i = 0; i < 0x2400; i += 4) m.w32(base + i, 0, 0x47f5ff);
        m.w8(0x4ba488, 0, 0x47f60e);
    } else {
        m.w8(0x4ba488, 1, 0x47f616);
    }
}

// 0x419b84, shared by the live and paused viewport.
void MainMenu::draw_fog() {
    auto& m = memory;
    const int x0 = -147 - 24 * (m.u8(0x5440e5, 0x419b8f) % 2);
    const int y0 = -88 - 24 * (m.u8(0x5440e4, 0x419bb1) % 2);
    const int left = m.u8(0x5440e3, 0x419be8);
    const int top = m.u8(0x5440e2, 0x419c00);
    if (m.u8(0x4b33d0, 0x419c16)) {
        for (int row = top, y = y0; row < top + 12 && row < 96; ++row, y += 48) {
            for (int col = left, x = x0; col < left + 13 && col < 96;) {
                int width = 1;
                if (fog_at(m, col, row)) {
                    // 0x419c90 and 0x419cbb use the unclamped limit for lookahead.
                    while (width < 3 && col + width < left + 13 && fog_at(m, col + width, row)) ++width;
                    sprite(0x80010018 + width, 0, x, y);
                }
                x += 48 * width;
                col += width;
            }
        }
    }
}

// 0x41a524. Reuse the world list without ticking the simulation.
void MainMenu::draw_paused_game() {
    begin_game_frame();
    memory.w8(0x4b264c, 0xff, 0x41a532);
    if (memory.u32(0x4b33fc, 0x4193dd)) throw Unmapped{0x4193eb};
    constexpr Rect viewport{0, 0, 518, 453};
    const auto copy = blit(blitter, draw, display.terrain, viewport, &display.back, viewport, 0, false);
    if (copy.unported) throw Unmapped{copy.unported};
    const auto saved = draw.clip;
    set_clip({0, 517, 0, 452});
    draw_world_list(0x5425a0);
    set_clip(saved);
    draw_fog();
    draw_hud();
    hud_minimap();
}

// 0x41ae64, no arguments, plain RET. The original keeps pumping 0x41bb84
// until the spawned actor leaves state 81, before setting the campaign result.
void MainMenu::level28_sequence() {
    auto& m = memory;
    auto maps = std::span(game_bss).subspan(kPassMaps - 0x4c0000, kPassMapsSize);
    const auto actor = create_thing(m, maps, 60, 2, 0, 66, 32, 0, m.u8(0x4b342c, 0x41ae69));
    if (actor.unported) throw Unmapped{actor.unported};
    const auto t = 0x5044a0 + 124 * actor.value;
    m.w8(t + 8, 0, 0x41ae9b);
    m.w8(0x4ea7b5 + 120 * m.u16(t + 2, 0x41aea4), 81, 0x41aeb3);
    center_camera(actor.value);
    while (m.u8(0x4ea7b5 + 120 * m.u16(t + 2, 0x41aeca), 0x41aed9)) {
        if (!world_clock) throw Unmapped{0x41aee6};
        m.w32(0x4c29ec, world_clock(), 0x41aee6);
        const auto tick = game_tick();
        if (tick.unported) throw Unmapped{tick.unported};
        if (sequence_present && !m.u8(0x5440dd, 0x41bd87)) sequence_present();
    }
}

// 0x41bb84 entered via 0x42002c, before the first single-player presentation.
Passage MainMenu::game_tick() {
    auto& m = memory;
    const auto now = m.u32(0x4c29ec, 0x41bb89);
    if (m.u16(0x4b26ca, 0x41fdab)) {
        begin_game_frame();
        return draw_result();
    }
    if (m.u8(0x4b265e, 0x41bb90)) {
        if (m.u32(0x4b66ec, 0x41bacd) == 1) return {0, 0x41bad6};
        if (m.u32(0x4b6e84, 0x471322) != 5) return {0, 0x41bacc};
        m.w32(0x4b2638, 1, 0x414059);
        m.w32(0x4b25a4, 0x4713e8, 0x41406c);
        enter_options();
        m.w32(0x4b2638, 0, 0x41407e);
        m.w8(0x4b265e, 0, 0x41bb19);
        set_effects_volume(-10000);
        return present_game(now);
    }
    if (m.u8(0x4b265f, 0x41bba3)) {
        if (m.u32(0x4b66ec, 0x41bb29) == 1) return {0, 0x41bb32};
        m.w32(0x4b2638, 1, 0x414059);
        m.w32(0x4b25a4, 0x47f240, 0x41406c);
        help_screen(0x1402);
        m.w32(0x4b2638, 0, 0x41407e);
        m.w8(0x4b265f, 0, 0x41bb75);
        set_effects_volume(-10000);
        return present_game(now);
    }
    if (m.u8(0x5440dd, 0x41bbb6) || m.u8(0x4b267c, 0x41bbc3)) return present_game(now);
    const auto screen_mode = m.u32(0x4b6e84, 0x41bbd0);
    if ((screen_mode != 4 && screen_mode != 5) || m.u32(0x4b66ec, 0x41bbea) == 1) return {0, 0x41bb84};
    if (m.u8(0x4b2666, 0x41bcd1)) {
        const auto step = evaluate_triggers();
        if (step.unported) return step;
    }

    begin_game_frame();
    const bool tips = m.u32(0x4b2648, 0x41a60e) != 0;
    std::int32_t frame = 0;
    if (tips) {
        m.w8(0x4b264c, 0xff, 0x41a617);
    } else {
        frame = static_cast<std::int32_t>(m.u32(0x542530, 0x41a659) + 1u);
        m.w32(0x542530, frame, 0x41a659);
        const auto mode = m.u32(0x4b66ec, 0x41a670);
        const bool scenario = mode == 2;
        if ((!mode || scenario) && m.u32(0x4b66e8, scenario ? 0x41a716 : 0x41a780) != 0xffffffff &&
            !(frame % 160) && !m.u8(0x4b2667, scenario ? 0x41a72b : 0x41a791)) {
            const auto maps = std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800);
            const auto result = poll_objectives(m, scenario, maps, objective_trace, {[this](unsigned id, unsigned kind) {
                // 0x4230b6, jump table at 0x423020. The removal calls take AX id, plain RET.
                switch (kind) {
                case 1: remove_ruin(id); break;
                case 2: begin_death(id, false); remove_unit(id); break;
                case 3: destroy_vehicle(id); remove_vehicle(id); break;
                case 4: case 5: case 6: case 8: remove_item(id); break;
                default: throw Unmapped{0x423097};
                }
            }, [this] { level28_sequence(); }});
            if (result.unported) return result;
        }
        for (auto a : {0x4b274e, 0x4b2750, 0x4b2752})
            if (m.u16(a, 0x41a7f0)) {
                end_mission();
                return finish_game_frame(now, false);
            }
    }

    // 0x4193d4 copies the terrain into the viewport before 0x419b84 draws fog.
    if (m.u32(0x4b33fc, 0x4193dd)) return {0, 0x4193eb};
    constexpr Rect viewport{0, 0, 518, 453};
    const auto copy_view = [&]() {
        return blit(blitter, draw, display.terrain, viewport, &display.back, viewport, 0, false);
    };
    if (const auto copy = copy_view(); copy.unported) return {0, copy.unported};
    if (!tips) {
        reset_lists(m);
        if (!(frame % 16)) reset_visibility(m);
        if (!(frame % 28)) recharge(m, frame % 420);
        update_sight();
        if (auto cursor = resolve_cursor(); cursor.unported) return cursor;
        if (m.u8(0x4b266f, 0x41a950)) {
            const auto before = m.u32(0x5568a0, 0x456ea4);
            const auto other = m.u32(0x5440f0, 0x456eac);
            if (auto step = update_entities(now); step.unported) return step;
            if (before != m.u32(0x5568a0, 0x456ea4) || other != m.u32(0x5440f0, 0x456eac))
                m.w8(0x4b264c, m.u8(0x4b264c, 0x41a97e) | 2, 0x41a97e);
        }
        if (m.u8(0x4b33c0, 0x41a985)) {
            if (auto redraw = redraw_terrain(); redraw.unported) return redraw;
            if (const auto copy = copy_view(); copy.unported) return {0, copy.unported};
            m.w8(0x4b33c0, 0, 0x41a99f);
        }
        if (m.u8(0x4b2668, 0x41a9a5)) return {0, 0x419d80};
        queue_remembered_houses(m, heap);
        if (unit_trace && unit_trace->checkpoint == 0x41a9b8) return {0, 0x41a9b8};
    }
    const auto saved = draw.clip;
    set_clip({0, 517, 0, 452});
    if (!tips) {
        if (m.u8(0x4b2679, 0x41a9d3)) return {0, 0x419e3c};
        draw_world_list(0x5425a0);
        const auto timer = m.u16(0x4b265c, 0x41a9eb);
        if (timer && timer <= 20) m.w16(0x4b265c, timer - 1, 0x41aa00);
        else {
            m.w16(0x4b265c, 0, 0x41aa0b);
            m.w16(0x4b265a, 0, 0x41aa11);
        }
        const auto count = static_cast<std::int32_t>(m.u32(0x4b33b8, 0x41aa17));
        if (count > 0 && count <= 8) {
            const int dx = static_cast<std::int16_t>(m.u16(0x5424b8, 0x41aa30)) - m.u8(0x5440e5, 0x41aa37);
            const int dy = static_cast<std::int16_t>(m.u16(0x5424ba, 0x41aa5b)) - m.u8(0x5440e4, 0x41aa62);
            if (dx >= 0 && dx <= 26 && dy >= 0 && dy <= 24)
                sprite(0x800100c0, count - 1, 24 * dx - 147, 24 * dy - 88);
            m.w32(0x4b33b8, count == 8 ? 0 : count + 1, 0x41aac0);
        }
        if (unit_trace && unit_trace->checkpoint == 0x41aad3) return {0, 0x41aad3};
    }
    draw_fog();
    if (!tips) {
        if (unit_trace && unit_trace->checkpoint == 0x41aae1) return {0, 0x41aae1};
        draw_route_overlay();
        const auto selected = m.u16(0x4b274c, 0x41aae6);
        if (selected && selected <= 0x800 &&
            m.u8(0x5044b8 + 124 * selected, 0x41ab0e) != m.u8(0x4b342c, 0x41ab08)) {
            const auto half = [&](unsigned address) {
                return static_cast<std::uint16_t>(static_cast<std::int16_t>(m.u16(address, 0x41ab16)) / 2);
            };
            if (fog_at(m, half(0x5044a4 + 124 * selected), half(0x5044a6 + 124 * selected)))
                clear_unit_command(selected);
        }
        const bool held = m.u32(0x4b33c4, 0x41ab5c) != 0;
        if ((held || m.u32(0x4b2748, 0x41ab65)) && !m.u32(0x4b2644, 0x41ab6e)) {
            const int phase = m.u8(0x5440d9, 0x41ab80);
            const auto colour = held ? 8 + (phase < 7 ? phase : 14 - phase) : m.u16(0x544072, 0x41aba9);
            const auto edge = [&](unsigned addr) { return static_cast<std::int32_t>(m.u32(addr, 0x41abd3)); };
            outline(edge(0x4c2db0), edge(0x4c2db4), edge(0x4c2db8), edge(0x4c2dbc), colour & 255);
        }
    }
    set_clip(saved);
    draw_hud();
    if (!tips && m.u32(0x4b2644, 0x41ac00)) activity_panel(-1);
    else hud_minimap();
    if (tips) draw_tips();
    else {
        if (unit_trace && unit_trace->checkpoint == 0x41ac1a) return {0, 0x41ac1a};
        if (m.u16(0x4b60ee, 0x41ac1a) == 2) command_overlay();
        const auto phase = static_cast<std::uint8_t>(m.u8(0x5440d9, 0x41ac29) + 1);
        m.w8(0x5440d9, phase % 14, 0x41ac47);
        if (m.u32(0x4b2764, 0x41ac4d)) return {0, 0x41ac56};
        if (m.u8(0x4b2662, 0x41ac79)) return {0, 0x41ac86};
        if (m.u8(0x4b266c, 0x41ad9e)) return {0, 0x41adab};
    }
    return finish_game_frame(now, !tips);
}

Passage MainMenu::finish_game_frame(unsigned now, bool minimap_outline) {
    auto& m = memory;
    if (m.u8(0x4b2663, 0x41bce4)) {
        const auto result = opening_ai(minimap_outline);
        if (result.unported) return result;
    }
    const auto route = consume_route(m, heap, std::span(game_bss).subspan(0x57a990 - 0x4c0000, 0x4800),
                                     ai_trace ? &ai_trace->solver : nullptr);
    if (route.unported) return route;
    m.w8(0x5440dd, 1, 0x41bd0d);
    return present_game(now);
}

// 0x41bd14. Pending frames skip triggers, drawing and AI until their deadline.
Passage MainMenu::present_game(unsigned now) {
    auto& m = memory;
    if (now < m.u32(0x4b2744, 0x41bd14)) return {1, 0};
    if (m.u8(0x612564, 0x489680)) return {0, 0x489689};
    if (m.u8(0x5440dd, 0x41bd33)) {
        if (m.u32(0x4b2730, 0x41bd40)) return {0, 0x413eb8};
        if (m.u32(0x4b2648, 0x41af11)) {
            tips_hint();
        } else {
            const int x = static_cast<std::int16_t>(m.u16(0x4c2c25, 0x41af24));
            const int y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x41af24));
            if (m.u32(0x4b33c8, 0x41af2b)) {
                if (x >= 530 && x <= 626 && y >= 136 && y <= 232) {
                    if (auto camera = minimap_camera(x, y, true); camera.unported) return camera;
                }
            } else {
                if (!m.u32(0x4b33c4, 0x41b02a)) {
                    const int left = m.u8(0x5440e5, 0x41b02a);
                    if ((x < 1 && left > 0) || (x > 638 && left < 170)) {
                        if (auto camera = scroll_camera(true, x > 638); camera.unported) return camera;
                    }
                    const int top = m.u8(0x5440e4, 0x41b02a);
                    if ((y < 1 && top > 0) || (y > 478 && top < 173)) {
                        if (auto camera = scroll_camera(false, y > 478); camera.unported) return camera;
                    }
                }
                const bool preview = m.u32(0x4b2748, 0x41b1d3) != 0;
                if (preview) {
                    construction_preview(x, y);
                }
                const int sx = static_cast<std::int16_t>(m.u16(0x4b33cc, 0x41b7ec));
                const int sy = static_cast<std::int16_t>(m.u16(0x4b33ce, 0x41b7ec));
                if (!preview && sx >= 0 && sx <= 528 && sy <= 480) {
                    m.w32(0x4c2db0, sx, 0x41b7ec);
                    m.w32(0x4c2db4, sy, 0x41b7ec);
                    m.w32(0x4c2db8, std::min(x, 504), 0x41b7ec);
                    m.w32(0x4c2dbc, std::min(y, 480), 0x41b7ec);
                }
            }
        }
        const auto result = present_screen(m, display);
        if (result.unported) return result;
        // 0x489524 also tests 0x612564 and returns immediately in single player.
        m.w8(0x5440dd, 0, 0x41bd87);
    }
    m.w32(0x4b2744, now + 62, 0x41be14);
    return {1, 0};
}

}  // namespace ww1
