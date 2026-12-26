#include "core/hud.hpp"
#include "core/main_menu.hpp"
#include "core/mission_start.hpp"
#include "core/ai_block.hpp"
#include "core/passability.hpp"
#include "core/things.hpp"
#include "core/world_draw.hpp"

#include "core/carry_over.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <string>

namespace ww1 {
namespace {
unsigned take(Passage p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

unsigned thing(unsigned id) { return 0x5044a0 + 124 * id; }
unsigned unit(const Memory& m, unsigned t) { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x44ce1f); }

// 0x450ea4, AX class and EDX player, plain RET.
unsigned available_upgrades(const Memory& m, unsigned category, unsigned player) {
    if (!m.u8(player + 0x40, 0x450ea8) || category > 10 || category == 4) return 0;
    const auto bits = m.u32(player + 0x90, 0x450edf);
    switch (m.u8(player + 0x2a, 0x450ec9)) {
    case 0: return bits & 0xf800;
    case 1: return (bits & 0x3800) | 0x200 | (m.u8(player + 0x61, 0x450f15) ? 0x400 : 0);
    case 2: return (bits & 0xe00) | 0x3000;
    case 3: return m.u8(player + 0x3f, 0x450f21) ? bits & 0x3e00 : 0;
    default: return 0;
    }
}

// 0x450f48, AX thing, DX class and EBX player. Dispatch uses the
// player's leader race, while the mask above uses the player side.
unsigned upgrades(const Memory& m, unsigned id, unsigned category, unsigned player) {
    const auto t = thing(id), u = unit(m, t);
    auto mask = available_upgrades(m, m.u8(t, 0x450f7c) == 57 ? 12 : category, player);
    const auto race = take(race_of(m, m.u16(player + 0x9a, 0x450f9a)));
    if (race > 3) return mask;
    const auto flags = m.u8(u + 35, 0x450fd9);
    const unsigned shift = race ? 9 : 11;
    constexpr unsigned learned[] = {8, 2, 4, 1, 16};
    for (unsigned i = 0; i < 5; ++i)
        if (flags & learned[i]) mask &= ~(1u << (shift + i));
    if (m.u8(u + 30, 0x4510a4) == 4) mask &= ~(2u << shift);
    return mask;
}

// 0x4514c8, AX class and EDX player. Temporarily account for queued
// transformations before testing prerequisites. Restore all 71 counts.
unsigned transformations(Memory& m, unsigned category, unsigned player) {
    std::array<std::uint8_t, 71> counts{};
    for (unsigned i = 0; i < counts.size(); ++i) counts[i] = m.u8(player + 73 + i, 0x4514e2);
    const unsigned base = 12 + 10 * m.u8(player + 42, 0x4515ee);
    for (auto id = m.u16(player + 173, 0x4514e9); id; id = m.u16(thing(id) + 61, 0x4515cf)) {
        const auto t = thing(id), u = unit(m, t);
        if (!take(find_event(m, id, 12)) && m.u32(u + 97, 0x45151e) != 19) continue;
        const auto state = m.u8(u + 21, 0x45153a);
        if (state < 25 || state > 28) continue;
        const unsigned sub = m.u8(t, 0x45155c);
        const unsigned next[] = {sub + 1, base + 4, base + 6, base + 8};
        const auto from = player + 73 + sub, to = player + 73 + next[state - 25];
        m.w8(from, m.u8(from, 0x451562) - 1, 0x451562);
        m.w8(to, m.u8(to, 0x451571) + 1, 0x451571);
    }
    unsigned mask = 0;
    const auto check = [&](unsigned index, unsigned bit) {
        if (!take(type_requirements(m, player, base + index, 0))) mask |= bit;
    };
    if (category == 2) {
        check(2, 8);
        check(4, 2);
        check(6, 1);
        check(8, 4);
    } else if (category == 5 || category == 7 || category == 9) check(category, 0x10000);
    for (unsigned i = 0; i < counts.size(); ++i) m.w8(player + 73 + i, counts[i], 0x4516c0);
    return mask;
}

// 0x4513bc, AX thing and EDX player.
bool advanced(const Memory& m, unsigned t, unsigned player) {
    if (m.u32(0x4b66ec, 0x4513c1) != 1 && !m.u32(0x4b66e8, 0x4513ca)) return false;
    if (!m.u8(player + 64, 0x4513d7) || (m.u32(unit(m, t) + 35, 0x4513fe) & 31) != 31) return false;
    const auto bits = m.u32(player + 144, 0x45141a);
    switch (m.u8(t, 0x451411)) {
    case 17: return (bits & 0x10000) && m.u8(player + 65, 0x451423);
    case 29: return (bits & 0x4000) && m.u8(player + 65, 0x45144f);
    case 34: return bits & 0x4000;
    case 51: return (bits & 0x4000) && m.u8(player + 63, 0x4514a1);
    default: return false;
    }
}

// 0x44ce00, EAX descriptor, DX thing, plain RET. ESI counts additions,
// including duplicates. The outer routine counts distinct bits on success.
void member_commands(Memory& m, unsigned row, unsigned id) {
    const auto t = thing(id), u = unit(m, t);
    const unsigned sub = m.u8(t, 0x44ce3d);
    const auto type = 0x4b3c38 + 32 * sub;
    const unsigned owner = m.u8(t + 24, 0x44ce53);
    const auto player = 0x5440f8 + 257 * (owner - 1);
    const unsigned kind = m.u8(type, 0x44ce71);
    const unsigned category = sub == 57 || sub == 32 ? 2 : kind;
    m.w16(row + 8, 0, 0x44ce95);
    m.w32(row + 2, 0, 0x44ce9e);
    const auto state = m.u8(u + 21, 0x44cea9);
    if (state == 0x55) return;
    const auto x = m.u8(t + 4, 0x44cecc), y = m.u8(t + 6, 0x44cec6);
    const auto house = house_type(m, x, y);
    unsigned count = 0;
    auto add = [&](unsigned bits) {
        m.w32(row + 2, m.u32(row + 2, 0x424209) | bits, 0x424209);
        ++count;
    };
    const auto flags = m.u8(t + 16, 0x44cf59);
    switch (m.u8(t + 1, 0x44cedc)) {
    case 8:
        if (sub < 2) add(sub ? 1 : 2);
        m.w16(row + 8, 1, 0x44d6da);
        return;
    case 3: {
        const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0x44d5e1);
        if (sub == 3 || !m.u8(car + 21, 0x44d5f4)) return;
        add(1);
        add(2);
        if (m.u16(car + 12, 0x44d633) || m.u16(car + 14, 0x44d63f) ||
            m.u16(car + 16, 0x44d646) || m.u16(car + 18, 0x44d64d)) add(0x20);
        if ((flags & 2) || m.u8(car + 20, 0x44d608)) add(4);
        m.w16(row + 8, count, 0x44d6da);
        return;
    }
    case 2: break;
    default: return;
    }
    if (owner == 11 || owner == 12) {
        add(0x40000);
        m.w16(row + 8, 1, 0x44cf4c);
        return;
    }
    if (!(flags & 0x80)) {
        if (owner != 9 && owner != 10) {
            add(0x20000);
            add(0x40000);
            m.w16(row + 8, 2, 0x44cf9f);
        }
        return;
    }
    if (state && state != 1 && state != 7 && state != 8) {
        add(4);
        return; // 0x44cfdc stores zero, despite the nonzero mask.
    }
    add(1);
    if (sub < 64 || sub >= 67) add(2);
    if (sub == 67 && m.u16(0x4b274c, 0x44d045) <= 2048) add(0x400000);
    if (kind == 6 || kind == 8 || kind == 1) add(0x40);
    if (sub == 63) add(0x100);
    const auto building = house ? m.u8(0x4b5e4c + 24 * (house - 1), 0x44d0e2) : -1;
    if (building == 4 && m.u16(u + 16, 0x44d0f4) < m.u16(type + 1, 0x44d0f8)) add(0x80000);
    const auto first = m.u16(u + 22, 0x44d415), second = m.u16(u + 24, 0x44d4a4);
    if (category == 2 || category == 3) {
        add(0x400);
        add(8);
        add(0x800);
        if (building == 0 && (!first || !second)) {
            const auto h = take(thing_at(m, 1, x, y));
            const auto other = m.u8(thing(h) + 24, 0x44d1d9);
            if (other >= 1 && other <= 8 && m.u32(0x544124 + 257 * (other - 1), 0x44d1f5)) add(0x1000);
        }
    }
    if (static_cast<std::int32_t>(take(race_of(m, id))) >= 0) {
        if (m.u32(player + 52, 0x44d227) >= 2500 &&
            take(available_research(m, static_cast<std::int16_t>(house - 1), category, player)) && sub != 57) {
            const auto race = m.u8(player + 42, 0x44d272);
            const auto price = static_cast<std::int16_t>(m.u16(0x4b61ac + 10 * (house - 4) + 2 * race, 0x44d277));
            if (static_cast<unsigned>(price) <= m.u32(player + 44, 0x44d27e)) add(0x4000);
        }
        if (upgrades(m, id, category, player)) add(0x8000);
        if (transformations(m, kind, player)) add(0x10000);
        if (advanced(m, t, player)) add(0x10000);
        if (take(available_abilities(m, kind, id, player))) add(0x1000000);
        if (kind >= 3 && kind <= 10 && kind != 4 &&
            m.u8(0x544138 + 257 * (m.u8(0x4b342c, 0x44d366) - 1), 0x44d373)) add(0x100000);
    }
    if (!(m.u8(player + 156, 0x44d3ac) & 2) && m.u8(t + 27, 0x44d3b6) != 2 &&
        m.u8(u + 39, 0x44d3c3) && m.u8(u + 18, 0x44d3c9)) add(0x80);
    if ((flags & 2) || state) add(4);
    const auto usable = [&](unsigned item) {
        const auto s = m.u8(thing(item), 0x44d44c);
        return (s >= 1 && s <= 5) || s == 14;
    };
    if (first) {
        add(0x10);
        if (usable(first) && kind != 4 && kind != 13) add(0x2000);
    }
    if ((category == 2 || category == 3) && second) {
        if (!first) add(0x10);
        if (usable(second) && !(m.u8(row + 3, 0x44d52e) & 0x20)) add(0x2000);
    }
    if (kind == 1) {
        add(0x200000);
        if (m.u8(player + 61, 0x44d564)) add(0x800000);
        const auto balance = m.u32(player + 52, 0x44d587);
        if (m.u32(player + 44, 0x44d57e) >= 1000 && balance < 5000) add(0x200);
        if (balance >= 5000) add(0x100);
    }
    m.w16(row + 8, count, 0x44d6da);
}
}  // namespace

// 0x48a684, EAX mode, DX member, BX 92, CX and stacked cell zero, RET 4.
void MainMenu::withdraw_command(unsigned id) {
    auto& m = memory;
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    const auto t = thing(id);
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x48a820);
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & 127, 0x48a7df);
    const auto state = m.u8(u + 21, 0x48a837);
    if (state == 2 || state == 3 || (m.u8(t + 18, 0x48a847) & 32)) return;

    // 0x48bf11 consumes the draw before looking up the house or checking funds.
    const unsigned amount = 100 + rng.next() % 900;
    const auto house = take(thing_at(m, 1, m.u8(t + 4, 0x48bf31), m.u8(t + 6, 0x48bf2e)));
    const auto owner = m.u8(thing(house) + 24, 0x48bf47);
    const auto funds = 0x544124 + 257 * (owner - 1);
    const auto balance = m.u32(funds, 0x48bf5b);
    const auto taken = std::min(balance, amount);
    m.w32(funds, balance - taken, 0x48bfbd);
    if (owner == m.u8(0x4b342c, 0x48bfb7)) m.w8(0x4b264c, m.u8(0x4b264c, 0x48bfc8) | 1, 0x48bfc8);
    if (m.u8(t + 16, 0x48bfdc) & 1) m.w8(0x4b264c, m.u8(0x4b264c, 0x48bfe6) | 4, 0x48bfe6);
    if (const auto item = take(new_item(m, 3, 0, 0, taken))) {
        take(flag_op(m, thing(item) + 16, 32, 1));
        if (!m.u16(u + 22, 0x48c030)) m.w16(u + 22, item, 0x48c037);
        else m.w16(u + 24, item, 0x48c03d);
    } else resource_message(0x80000448, 160);
    m.w8(t + 37, 0, 0x48c057);
}

// 0x44e7cc, no arguments, EAX success, plain RET.
bool build_command_row(Memory& m) {
    constexpr unsigned row = 0x4b60f4;
    const auto previous = static_cast<std::int16_t>(m.u16(0x4b6168, 0x44e7d5));
    m.w32(row + 2 + 14 * previous, 0, 0x44e7f1);
    const auto head = m.u16(0x4b2640, 0x44e7fa);
    m.w16(0x4b6168, 0, 0x44e801);
    if (!head) return false;
    unsigned members = 0, mask = 0xffffffff;
    for (auto id = head; id; id = m.u16(thing(id) + 69, 0x44e90e)) {
        const auto t = thing(id);
        const auto owner = m.u8(t + 24, 0x44e829);
        if (owner != m.u8(0x4b342c, 0x44e82f) && owner != 11 && owner != 12) return false;
        if (m.u8(t + 22, 0x44e84c) & 2) return false;
        member_commands(m, row, id);
        const auto bits = m.u32(row + 2, 0x44e897);
        const auto previous_bits = id == head ? 0 : mask;
        mask = (mask & bits) | ((previous_bits | bits) & 0x40);
        const auto type = m.u8(t + 1, 0x44e8c5);
        if (type == 2) {
            const auto u = unit(m, t);
            m.w8(u + 40, m.u8(u + 21, 0x44e8e3), 0x44e8e9);
        } else if (type == 3) {
            const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0x44e8f3);
            m.w8(car + 24, m.u8(car + 20, 0x44e8fd), 0x44e903);
        }
        ++members;
    }
    if (members > 1) mask &= 0xfefe7f77;
    if (!mask) return false;
    m.w16(row + 8, std::popcount(mask), 0x44e97c);
    m.w16(row + 12, 0, 0x44e9a8);
    m.w16(row + 10, 0, 0x44e9af);
    m.w16(0x4b6156, 0, 0x44e9b6);
    m.w16(row + 6, 0, 0x44e9bd);
    m.w16(row, 0, 0x44e9c7);
    m.w32(row + 2, mask, 0x44e9d5);
    m.w16(0x4b6168, 1, 0x44e9e1);
    return true;
}

// 0x44fa1c, EAX spell bit, DX member, plain RET. The actual casters
// come from the selection, saving the successor before each call.
void MainMenu::spell_key(unsigned bit) {
    auto& m = memory;
    m.w16(0x4b60ec, 0, 0x44fa2d);
    m.w16(0x4b60ee, 1, 0x44fa34);
    m.w16(0x4b6168, 0, 0x44fa3b);
    auto id = m.u16(0x4b2640, 0x44fa42);
    m.w16(0x4b60f0, 4, 0x44fa49);
    while (id) {
        const auto t = thing(id), u = unit(m, t);
        const auto next = m.u16(t + 69, 0x44fa62);
        // 0x4555f4, AX bit, DX caster, plain RET.
        const auto row = 0x4b63ea + 18 * bit;
        if (m.u8(u + 18, 0x45562b) < m.u8(row + 4, 0x455631)) {
            resource_message(0x800003dc, 160);
            play_effect(0x800201e2, false, 0);
        } else {
            // 0x454d98, AX caster, DX command, plain RET.
            const auto command = m.u16(row, 0x45563b);
            const bool ahead = command == 58 || command == 69;
            if (!ahead && command != 52 && command != 59 && command != 67) {
                m.w16(0x4b60ec, command, 0x454e50);
                m.w16(0x4b60ee, 5, 0x454e57);
            } else {
                int x = static_cast<std::int16_t>(m.u16(t + 4, 0x454db0));
                int y = static_cast<std::int16_t>(m.u16(t + 6, 0x454db7));
                if (ahead) {
                    const auto d = 0x4b3ac4 + 4 * m.u8(u + 20, 0x454e17);
                    x += static_cast<std::int16_t>(m.u16(d, 0x454e23));
                    y += static_cast<std::int16_t>(m.u16(d + 2, 0x454e2a));
                }
                m.w16(0x4b60ee, 1, 0x454e63);
                m.w16(0x4b60ec, 0, 0x454e78);
                const auto state = m.u8(u + 21, 0x454e99);
                if (state != 2 && state != 3) {
                    take(set_unit_state(m, id, 0));
                    m.w16(u + 2, 0, 0x454ec4);
                }
                close_commands(m);
                local_spell_command(id, command, static_cast<std::uint16_t>(192 * y + x));
                command_87(id);
            }
        }
        id = next;
    }
}

// 0x44c994, no arguments, plain RET.
void close_commands(Memory& m) {
    m.w16(0x4b6156, 0, 0x44c997);
    m.w16(0x4b6168, 0, 0x44c99e);
    take(reset_44_globals(m));
    m.w8(0x4b264c, m.u8(0x4b264c, 0x44c9aa) | 15, 0x44c9aa);
}

// 0x44ed50 -> 0x44d714, EAX descriptor, DX thing, plain RET.
void MainMenu::build_menu(unsigned t) {
    auto& m = memory;
    const auto index = m.u16(0x4b6168, 0x44ed50);
    const auto row = 0x4b60f4 + 14 * index;
    const auto owner = m.u8(t + 24, 0x44d76f);
    const auto sub = m.u8(t, 0x44d73e);
    const unsigned builder = sub == 57 ? 34 : sub;
    m.w16(row + 8, 0, 0x44d724);
    m.w32(row + 2, 0, 0x44d72d);
    unsigned count = 0;
    for (unsigned action : {0, 1, 2, 3, 4, 5, 6, 7, 8, 15, 16, 9, 10, 11, 12, 13, 14}) {
        const bool enabled = action < 6 ? !take(build_blocked(m, owner, action, builder))
                                        : !take(build_extra_blocked(m, owner, action, builder));
        if (enabled) {
            m.w16(row + 8, ++count, 0x44d792);
            take(flag_op(m, row + 2, 1u << action, 1));
        }
    }
    if (!count) {
        resource_message(0x8000039e, 160);
        m.w16(0x4b60ee, 1, 0x44edac);
        m.w16(0x4b6168, 0, 0x44edb3);
        m.w16(0x4b60f0, 0, 0x44edba);
        return;
    }
    m.w16(row + 6, 0, 0x44eddd);
    m.w16(row + 12, m.u16(0x4b616a, 0x44edcb) - m.u16(0x4b6170, 0x44edd2), 0x44edeb);
    m.w16(row, 1, 0x44edf9);
    m.w16(row + 10, m.u16(0x4b616c, 0x44edf2) + 24 - m.u16(0x4b6172, 0x44ede4), 0x44ee0e);
    m.w16(0x4b6156, index, 0x44f80b);
    m.w16(0x4b60f0, 19, 0x44f811);
    m.w16(0x4b6168, index + 1, 0x44f81d);
    m.w16(0x4b60ee, 2, 0x44f824);
}

namespace {
// 0x44ff1c, EAX bit number and EDX compact slot. Unlike pointer
// selection, keyboard activation writes only the chosen anchor.
void set_keyboard_anchor(MainMenu& menu, unsigned slot, unsigned row) {
    auto& m = menu.memory;
    const auto id = command_member(m);
    const auto t = thing(id);
    const auto camera = m.u8(0x5440e5, 0x44ff44);
    const int dir = static_cast<std::uint8_t>(m.u8(t + 4, 0x44ff3d) - camera) < 12 ? 1 : -1;
    const auto base = 0x4b60f4 + 14 * row;
    m.w16(base + 6, slot, 0x44ff73);
    int x = 24 * (static_cast<std::int16_t>(m.u16(t + 4, 0x44ff89)) + dir - camera);
    int y = 24 * (static_cast<std::int16_t>(m.u16(t + 6, 0x44ffad)) - m.u8(0x5440e4, 0x44ffb3));
    if (static_cast<std::int16_t>(row) > 0) {
        x = static_cast<std::int16_t>(m.u16(0x4b616a, 0x44ffda)) - 43 * dir;
        y = static_cast<std::int16_t>(m.u16(0x4b616c, 0x44fff5)) + 24;
    }
    m.w16(0x4b616c, y, 0x450013);
    m.w16(0x4b616a, x + (24 * static_cast<int>(slot) + 4) * dir, 0x45004b);
}

// 0x44ef4a -> 0x44e530. EAX destination row, DX actor, plain RET.
void spell_menu(Memory& m, unsigned id) {
    const auto index = m.u16(0x4b6168, 0x44ef4a);
    const auto row = 0x4b60f4 + 14 * index;
    m.w16(row + 8, 0, 0x44e538);
    m.w32(row + 2, 0, 0x44e541);
    const auto flags = m.u8(unit(m, thing(id)) + 39, 0x44e568);
    // 0x44e520 switches on the actor's race. The fourth branch
    // visits bits 3 and 2 in reverse order but keeps their positions.
    unsigned mask = 0;
    switch (take(race_of(m, id))) {
    case 0: mask = flags & 0x1f; break;
    case 1: mask = (flags & 0x0f) << 5; break;
    case 2: mask = (flags & 0x3f) << 9; break;
    case 3: mask = (flags & 0x1f) << 15; break;
    }
    m.w32(row + 2, mask, 0x44e7c4);
    m.w16(row + 8, std::popcount(mask), 0x44e7c4);
    m.w16(row + 12, m.u16(0x4b616a, 0x44ef7b) - m.u16(0x4b6170, 0x44ef89), 0x44ef96);
    m.w16(row + 6, 0, 0x44efa5);
    m.w16(row, 2, 0x44efb7);
    m.w16(0x4b60ee, 2, 0x44efc1);
    m.w16(row + 10, m.u16(0x4b616c, 0x44ef9e) + 24 - m.u16(0x4b6172, 0x44efad), 0x44efc8);
    m.w16(0x4b6156, index, 0x44efdd);
    m.w16(0x4b6168, index + 1, 0x44efe9);
    m.w16(0x4b60f0, 19, 0x44eff0);
}

// 0x44f246 -> 0x44dc2c, EAX destination row, DX actor, plain RET.
void upgrade_menu(Memory& m, unsigned id) {
    const auto index = m.u16(0x4b6168, 0x44f24b);
    const auto row = 0x4b60f4 + 14 * index;
    const auto t = thing(id);
    const auto player = 0x5440f8 + 257 * (m.u8(t + 24, 0x44dc4a) - 1);
    const auto leader = m.u16(player + 0x9a, 0x44dc58);
    m.w16(row + 8, 0, 0x44dc60);
    m.w32(row + 2, 0, 0x44dc6a);
    const auto sub = m.u8(t, 0x44dc73);
    const auto category = sub == 57 ? 3 : m.u8(0x4b3c38 + 32 * sub, 0x44dc7f);
    const auto available = upgrades(m, id, category, player);
    const auto race = take(race_of(m, leader));
    unsigned mask = 0;
    if (race <= 3) {
        // 0x44dc1c. The five technology bits map to R, E, V, S, P.
        constexpr unsigned choices[] = {16, 2, 4, 1, 8};
        const auto bits = available >> (race ? 9 : 11);
        for (unsigned i = 0; i < 5; ++i)
            if (bits & (1u << i)) mask |= choices[i];
    }
    m.w32(row + 2, mask, 0x44df94);
    m.w16(row + 8, std::popcount(mask), 0x44df94);
    m.w16(row + 12, m.u16(0x4b616a, 0x44f26b) - m.u16(0x4b6170, 0x44f272), 0x44f297);
    m.w16(row + 6, 0, 0x44f2a6);
    m.w16(row, 3, 0x44f2b8);
    m.w16(0x4b60ee, 2, 0x44f2c2);
    m.w16(row + 10, m.u16(0x4b616c, 0x44f29f) + 24 - m.u16(0x4b6172, 0x44f2ae), 0x44f2c9);
    m.w16(0x4b6156, index, 0x44f2de);
    m.w16(0x4b6168, index + 1, 0x44f2ea);
    m.w16(0x4b60f0, 19, 0x44f2f1);
}

// 0x44f6a5 -> 0x44e250. EAX destination row, DX actor, plain RET.
void ability_menu(Memory& m, unsigned id) {
    const auto index = m.u16(0x4b6168, 0x44f6aa);
    const auto row = 0x4b60f4 + 14 * index;
    m.w16(row + 8, 0, 0x44e25f);
    m.w32(row + 2, 0, 0x44e267);
    const auto t = thing(id);
    const auto player = 0x5440f8 + 257 * (m.u8(t + 24, 0x44e27d) - 1);
    const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x44e288), 0x44e2a0);
    const auto abilities = take(available_abilities(m, category, id, player));
    // 0x44e240 indexes by actor race. Race 3 tests bit 7 before bit 18.
    unsigned mask = 0;
    switch (take(race_of(m, id))) {
    case 0: mask = (abilities & 0x7c0) >> 6; break;
    case 1: mask = abilities & 0x1e0; break;
    case 2: mask = (abilities & 0x1f8) << 6; break;
    case 3: mask = ((abilities & 0x70000) >> 1) | ((abilities & 0x180) << 11); break;
    }
    m.w32(row + 2, mask, 0x44e515);
    m.w16(row + 8, std::popcount(mask), 0x44e515);
    m.w16(row + 12, m.u16(0x4b616a, 0x44f6ca) - m.u16(0x4b6170, 0x44f6d1), 0x44f6f6);
    m.w16(row + 6, 0, 0x44f705);
    m.w16(row, 5, 0x44f717);
    m.w16(0x4b60ee, 2, 0x44f721);
    m.w16(row + 10, m.u16(0x4b616c, 0x44f6fe) + 24 - m.u16(0x4b6172, 0x44f70d), 0x44f728);
    m.w16(0x4b6156, index, 0x44f73d);
    m.w16(0x4b6168, index + 1, 0x44f749);
    m.w16(0x4b60f0, 19, 0x44f750);
}

// 0x44f2fc, root U. Only category 2 opens group 4.
void transform_menu(MainMenu& menu, unsigned id) {
    auto& m = menu.memory;
    const auto t = thing(id);
    const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x44f303), 0x44f312);
    if (category != 2) {
        const bool ordinary = category == 5 || category == 7 || category == 9;
        menu.transform_command(id, ordinary ? category + 1 : 13, 25);
        m.w16(0x4b60ee, 1, 0x44f427);
        m.w16(0x4b6168, 0, 0x44f42e);
        m.w16(0x4b60f0, 14, 0x44f468);
        return;
    }

    // 0x44df9c, EAX row, DX actor, RET. Keep the four prerequisite bits in place.
    const auto index = m.u16(0x4b6168, 0x44f32f);
    const auto row = 0x4b60f4 + 14 * index;
    m.w16(row + 8, 0, 0x44dfa4);
    m.w32(row + 2, 0, 0x44dfad);
    const auto player = 0x5440f8 + 257 * (m.u8(t + 24, 0x44dfc6) - 1);
    const auto mask = transformations(m, category, player) & 15;
    m.w32(row + 2, mask, 0x44e057);
    m.w16(row + 8, std::popcount(mask), 0x44e05c);
    m.w16(row + 12, m.u16(0x4b616a, 0x44f358) - m.u16(0x4b6170, 0x44f362), 0x44f382);
    m.w16(row, 4, 0x44f394);
    m.w16(row + 10, m.u16(0x4b616c, 0x44f37b) + 24 - m.u16(0x4b6172, 0x44f370), 0x44f3a1);
    m.w16(0x4b60ee, 2, 0x44f3ab);
    m.w16(row + 6, 0, 0x44f3b2);
    m.w16(0x4b60f0, 19, 0x44f3c7);
    m.w16(0x4b6156, index, 0x44f3cf);
    m.w16(0x4b6168, index + 1, 0x44f3d5);
}

// 0x44fa88, EAX menu bit, DX actor, RET.
void choose_transformation(MainMenu& menu, unsigned id, unsigned bit) {
    auto& m = menu.memory;
    constexpr unsigned categories[] = {7, 5, 9, 3};
    constexpr unsigned states[] = {27, 26, 28, 25};
    if (bit < 4) {
        m.w16(0x4b60ec, 0, 0x44faa8);
        m.w16(0x4b60ee, 1, 0x44fabe);
        menu.transform_command(id, categories[bit], states[bit]);
    }
    m.w16(0x4b6156, 0, 0x44fb3e);
    m.w16(0x4b6168, 0, 0x44fb45);
    take(reset_44_globals(m));
    m.w8(0x4b264c, m.u8(0x4b264c, 0x44fb51) | 15, 0x44fb51);
}

// 0x48a684, EAX mode, DX actor, BX 102, CX local player, stacked zero,
// RET 4. 0x48aeb4 handles the request before the per-unit prelude.
void pause_order(MainMenu& menu, unsigned actor, unsigned player) {
    auto& m = menu.memory;
    if (!m.u32(0x4ba4b4, 0x48a69d)) throw Unmapped{0x489144};
    if (menu.unit_trace) menu.unit_trace->pause_actor = actor;
    m.w8(0x4b265e, player, 0x48aeb9);
}

void dispatch(MainMenu& menu, unsigned bit, unsigned row) {
    auto& m = menu.memory;
    const auto base = 0x4b60f4 + 14 * row;
    const auto member_id = command_member(m);
    const auto t = thing(member_id);
    const auto group = static_cast<std::int16_t>(m.u16(base, 0x45003a));
    const auto target = m.u32(0x4b6174 + 4 * group, 0x450052);
    if (target == 0x44f874) {
        // 0x44f830 indexes the original branches by bit, independent of slot.
        constexpr unsigned commands[] = {11, 12, 13, 14, 15, 16, 74, 75, 76, 78, 77, 70, 71, 72, 73, 79, 80};
        constexpr unsigned modes[] =    { 6,  6,  6,  6,  6,  6, 10, 10, 10, 11, 11,  7,  8,  7,  9, 10, 10};
        m.w16(0x4b60f0, 8, 0x44f889);
        if (bit >= std::size(commands)) throw Unmapped{m.u32(0x44f830 + 4 * bit, 0x44f899)};
        m.w16(0x4b60ee, modes[bit], 0x44fa08);
        m.w16(0x4b60ec, commands[bit], 0x44fa0f);
        return;
    }
    if (target == 0x44fdcc) return menu.choose_player_mode(bit);
    if (target == 0x44fa88) return choose_transformation(menu, member_id, bit);
    if (target == 0x44fa1c) return menu.spell_key(bit);
    if (target == 0x44fc94) return menu.upgrade_command(member_id, bit);
    if (target == 0x44fb60) return menu.ability_command(member_id, bit);
    if (target != 0x44ed10) throw Unmapped{target};
    // 0x44ed10, EAX action, DX thing. Root commands.
    if (bit == 22) {
        m.w16(0x4b60ec, 85, 0x44ed36);
        m.w16(0x4b60ee, 5, 0x44ed3d);
        m.w16(0x4b60f0, 3, 0x44ed44);
        return;
    }
    if (bit == 23) {
        const auto index = static_cast<std::int16_t>(m.u16(0x4b6168, 0x44f75b));
        const auto next = 0x4b60f4 + 14 * index;
        m.w16(next + 8, 0, 0x44f779);
        m.w32(next + 2, 0, 0x44f784);
        m.w16(next + 8, 4, 0x44f78e);
        take(flag_op(m, next + 2, 15, 1));
        m.w16(next + 12, m.u16(0x4b616a, 0x44f79b) - m.u16(0x4b6170, 0x44f7a1), 0x44f7c5);
        m.w16(next + 6, 0, 0x44f7d4);
        m.w16(next, 6, 0x44f7e3);
        m.w16(next + 10, m.u16(0x4b616c, 0x44f7dc) + 24 - m.u16(0x4b6172, 0x44f7cd), 0x44f7f8);
        m.w16(0x4b6156, index, 0x44f80b);
        m.w16(0x4b60f0, 19, 0x44f811);
        m.w16(0x4b6168, index + 1, 0x44f81d);
        m.w16(0x4b60ee, 2, 0x44f824);
        return;
    }
    if (bit == 2) {
        m.w16(0x4b60ec, 0, 0x44ee70);
        m.w16(0x4b60ee, 1, 0x44ee76);
        m.w16(0x4b6168, 0, 0x44ee7d);
        auto member = m.u16(0x4b2640, 0x44ee83);
        m.w16(0x4b60f0, 19, 0x44ee89);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44eea7);
            if (!m.u32(0x4ba4b4, 0x44eeb5)) throw Unmapped{0x489144};
            menu.stop_unit_command(member);
            member = next;
        }
        return;
    }
    if (bit == 3) return menu.build_menu(t);
    if (bit == 7) return spell_menu(m, member_id);
    if (bit == 8) {
        m.w16(0x4b60ec, 0, 0x44f00b);
        m.w16(0x4b60f0, 5, 0x44f011);
        menu.leader_command(member_id, 90);
        m.w16(0x4b60ee, 1, 0x44f02e);
        m.w16(0x4b6156, 0, 0x44f035);
        m.w16(0x4b6168, 0, 0x44f03c);
        take(reset_44_globals(m));
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44f048) | 15, 0x44f048);
        return;
    }
    if (bit == 9) {
        m.w16(0x4b60ec, 0, 0x44f061);
        menu.leader_command(member_id, 91);
        m.w16(0x4b6168, 0, 0x44f07c);
        m.w16(0x4b60ee, 1, 0x44f083);
        return;
    }
    if (bit == 10) {
        m.w16(0x4b60ec, 7, 0x44f099);
        m.w16(0x4b60ee, 5, 0x44f0a0);
        m.w16(0x4b60f0, 7, 0x44f0a6);
        return;
    }
    if (bit == 11) {
        m.w16(0x4b60ec, 49, 0x44f0c1);
        m.w16(0x4b60ee, 5, 0x44f0c8);
        m.w16(0x4b60f0, 9, 0x44f0cf);
        return;
    }
    if (bit == 12 || bit == 13) {
        // 0x44f0db (T) and 0x44f15c (N) walk the selection in link order.
        const bool deposit = bit == 13;
        auto member = m.u16(0x4b2640, 0x44f0e7);
        m.w16(0x4b60ec, 0, 0x44f0ed);
        m.w16(0x4b60ee, 1, 0x44f0f4);
        m.w16(0x4b6168, 0, 0x44f0fb);
        m.w16(0x4b60f0, deposit ? 11 : 10, deposit ? 0x44f181 : 0x44f102);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44f128);
            if (deposit) menu.delivery_command(member, 0, 0, 0);
            else menu.withdraw_command(member);
            member = next;
        }
        m.w16(0x4b6156, 0, 0x44f13d);
        m.w16(0x4b6168, 0, 0x44f144);
        take(reset_44_globals(m));
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44f150) | 15, 0x44f150);
        return;
    }
    if (bit == 17) {
        auto member = m.u16(0x4b2640, 0x44f475);
        m.w16(0x4b60ec, 0, 0x44f47b);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44f495);
            if (!(m.u8(thing(member) + 16, 0x44f48f) & 128)) menu.dismiss_command(member);
            member = next;
        }
        m.w16(0x4b60ee, 1, 0x44f4cc);
        m.w16(0x4b6168, 0, 0x44f4d3);
        m.w16(0x4b60f0, 15, 0x44f4da);
        return;
    }
    if (bit == 16) return transform_menu(menu, member_id);
    if (bit == 15) return upgrade_menu(m, member_id);
    if (bit == 24) return ability_menu(m, member_id);
    if (bit == 14) {
        m.w16(0x4b60ec, 0, 0x44f1ef);
        m.w16(0x4b60f0, 12, 0x44f1f6);
        m.w16(0x4b60ee, 1, 0x44f1fd);
        m.w16(0x4b6168, 0, 0x44f204);
        return menu.research_command();
    }
    if (bit == 18) {
        m.w16(0x4b6156, 0, 0x44f4e9);
        m.w16(0x4b6168, 0, 0x44f4f0);
        take(reset_44_globals(m));
        auto member = m.u16(0x4b2640, 0x44f506);
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44f4fb) | 15, 0x44f50c);
        m.w16(0x4b60ec, 0, 0x44f517);
        m.w16(0x4b60ee, 1, 0x44f51e);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44f53f);
            menu.hire_command(member, m.u8(0x4b342c, 0x44f548));
            member = next;
        }
        return;
    }
    if (bit == 21) {
        const auto player = m.u8(0x4b342c, 0x44f66b);
        m.w16(0x4b60ee, 1, 0x44f671);
        pause_order(menu, member_id, player);
        m.w16(0x4b6156, 0, 0x44f686);
        m.w16(0x4b6168, 0, 0x44f68d);
        take(reset_44_globals(m));
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44f699) | 15, 0x44f699);
        return;
    }
    if (bit == 20) {
        auto member = m.u16(0x4b2640, 0x44f5ee);
        m.w16(0x4b60ee, 1, 0x44f5f7);
        m.w16(0x4b6168, 0, 0x44f5fe);
        m.w16(0x4b60f0, 18, 0x44f605);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44f61a);
            // 0x44f625 reloads DI (the command actor) for each member in DX.
            const auto race = take(race_of(m, member_id));
            menu.worker_command(member, static_cast<std::uint16_t>(10 * race + 13));
            member = next;
        }
        return;
    }
    if (bit == 19) {
        // 0x44f567, root T. Command 95 removes each member from
        // the selection, so 0x44f5cc saves the successor first.
        m.w16(0x4b6156, 0, 0x44f573);
        m.w16(0x4b6168, 0, 0x44f57a);
        take(reset_44_globals(m));
        auto member = m.u16(0x4b2640, 0x44f58c);
        m.w16(0x4b60ee, 1, 0x44f592);
        m.w16(0x4b60f0, 17, 0x44f59c);
        m.w8(0x4b264c, m.u8(0x4b264c, 0x44f586) | 15, 0x44f5a3);
        while (member) {
            const auto next = m.u16(thing(member) + 69, 0x44f5cc);
            menu.heal_unit_command(member);
            member = next;
        }
        return;
    }
    if (bit == 6) {
        m.w16(0x4b60ec, 107, 0x44ef2b);
        m.w16(0x4b60ee, 5, 0x44ef32);
        m.w16(0x4b60f0, 2, 0x44ef39);
        return menu.trim_formation();
    }
    // 0x44eecb (D) and 0x44eef4 (U) share the targeting mode.
    if (bit == 4 || bit == 5) {
        m.w16(0x4b60ec, bit == 4 ? 17 : 18, 0x44eeda);
        m.w16(0x4b60ee, 5, 0x44eee1);
        m.w16(0x4b60f0, 3, 0x44eee8);
        return;
    }
    if (bit > 1) throw Unmapped{m.u32(0x44ec8c + 4 * bit, 0x44ed1f)};
    m.w16(0x4b60ec, bit, 0x44ee4a);
    m.w16(0x4b60ee, 5, 0x44ee51);
    m.w16(0x4b60f0, 2 - bit, 0x44ee58);
}

void finish_command(MainMenu& menu, NoticeScreen& screen) {
    auto& m = menu.memory;
    // 0x41d0b8 after pointer or keyboard dispatch.
    menu.command_sound();
    const auto mode = static_cast<std::int16_t>(m.u16(0x4b60ee, 0x41d244));
    if (mode == 2) return;
    // Modes below 2 skip 0x44c994 but still send 0x57 at 0x41d33d.
    if (mode > 2) close_commands(m);
    for (auto id = m.u16(0x4b2640, 0x41d25c); id; id = m.u16(thing(id) + 69, 0x41d2ac))
        if (m.u8(thing(id) + 16, 0x41d26f) & 4) {
            const auto kind = m.u8(thing(id) + 1, 0x48a7b1);
            if ((kind != 2 && kind != 3 && kind != 8) || m.u32(0x4ba4b4, 0x41d298) != 1)
                throw Unmapped{0x48a684};
            if (m.u16(0x4b60ec, 0x41d275) == 107) take(flag_op(m, thing(id) + 16, 8, 1));
            menu.command_87(id);
        }
    if (mode > 2 && static_cast<std::int16_t>(m.u16(0x4b60ee, 0x41d2bb)) >= 6) {
        m.w32(0x4b2748, 1, 0x41d2d5);
        if (mode == 6) m.w16(0x544070, m.u16(0x4b60ec, 0x41d2c7) - 11, 0x41d2db);
        take(hide_notice(m, &screen));
        m.w8(0x4c2d57, 1, 0x414034);
    }
}

// 0x47af28, AL character, returns EAX handled, plain RET.
bool match_command(MainMenu& menu, unsigned key, NoticeScreen& screen) {
    auto& m = menu.memory;
    const auto row = m.u16(0x4b6156, 0x44fee1);
    const auto base = 0x4b60f4 + 14 * row;
    const auto mask = m.u32(base + 2, 0x44fef3);
    const auto group = static_cast<std::int16_t>(m.u16(base, 0x44fec9));
    unsigned slot = 0;
    for (unsigned bit = 0; bit < 32; ++bit) {
        if (!(mask & (1u << bit))) continue;
        if (key == m.u8(0x4b9b48 + group * 30 + bit, 0x47af65)) {
            set_keyboard_anchor(menu, slot, row);
            dispatch(menu, bit, row);
            finish_command(menu, screen);
            return true;
        }
        ++slot;
    }
    return false;
}
}  // namespace

// 0x44fe38, plain RET. The row stores a compact slot among the set bits.
void MainMenu::choose_command() {
    auto& m = memory;
    const auto row = m.u16(0x4b6156, 0x44fe40);
    const auto base = 0x4b60f4 + 14 * row;
    const auto mask = m.u32(base + 2, 0x44fe57);
    const auto selected = m.u16(base + 6, 0x44fe64);
    unsigned slot = 0;
    for (unsigned bit = 0; bit < 25; ++bit) {
        if ((mask & (1u << bit)) && slot++ == selected) {
            dispatch(*this, bit, row);
            break;
        }
    }
    finish_command(*this, display);
}

// 0x41f00c and 0x47b280, EAX virtual key, plain RET.
Passage MainMenu::command_key(unsigned key) {
    auto& m = memory;
    if (m.u8(0x5440da, 0x41f1b5)) return {0, 0x41f2a8};
    if (key == 0x1b || key == 0x23 || key == 0x24) {
        if (key == 0x1b) {
            // 0x41f1d6 uses signed JG. Escape is consumed in all modes.
            if (static_cast<std::int16_t>(m.u16(0x4b60ee, 0x41f1d6)) <= 1) {
                const auto player = m.u8(0x4b342c, 0x41f1e2);
                pause_order(*this, m.u16(0x544192 + 257 * (player - 1), 0x41f1fb), player);
            }
        } else {
            // 0x47b2d7 and 0x47b301 pass the upper portrait's first
            // pixel in EAX and the button in DL, independent of the cursor.
            portrait_camera(531, 27, key == 0x24);
        }
        if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
        return {1, 0};
    }
    const auto c = key_character(key);
    if (!c) return {};  // 0x47b4d3 skips command lookup for a modifier alone.
    const unsigned upper = c >= 'a' && c <= 'z' ? c - 32 : c;
    const bool faster = c == '=' || c == '+', slower = c == '-' || c == '_';
    const bool previous = c == ',' || c == '<', next = c == '.' || c == '>';
    if (faster || slower || previous || next) {
        const bool speed = faster || slower;
        const bool blocked = (speed && m.u32(0x4b66ec, 0x47b6d7) == 1) || m.u16(0x4b6168, 0x44fea9);
        if (!blocked && speed) {
            // 0x47b707 and 0x47b748 reach 0x41595c even at the limits.
            const auto current = m.u8(0x4b76b5, faster ? 0x47b6f2 : 0x47b735);
            if (faster && current < 5) m.w8(0x4b76b5, current + 1, 0x47b701);
            if (slower && current) m.w8(0x4b76b5, current - 1, 0x47b742);
            update_speed();
        } else if (!blocked) {
            // Both 0x47b548 and 0x47b678 stop the current track before
            // selecting the new slot. Reload the byte after each call.
            const auto track = m.u8(0x4b76b4, previous ? 0x47b558 : 0x47b688);
            m.w8(0x4b76b4, (track + (previous ? 9 : 1)) % 10, previous ? 0x47b572 : 0x47b6a0);
            display.sound(m, 0xffffffff);
            display.sound(m, m.u8(0x4b76b4, previous ? 0x47b57f : 0x47b6ad));
            if (!write_setting) return {0, 0x4789ec};
            write_setting(sound_settings[4], m.u8(0x4b76b4, previous ? 0x47b590 : 0x47b6be));
        }
        if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
        return {blocked ? 0u : 1u, 0};
    }
    if ((c == '[' || c == ']') && !m.u16(0x4b6168, 0x44fea9)) {
        // 0x47b627 and 0x47b5be reuse the buttons below the minimap.
        show_activity_panel(c == '[');
        return {1, 0};
    }
    bool handled = false;
    if (upper == 'S' && m.u8(0x4b276c, 0x47b763) && !m.u8(0x4b276d, 0x47b76c)) {
        // 0x47b775 returns one without dispatching a command, even on file errors.
        if (const auto capture = capture_screen(); capture.unported) return capture;
        handled = true;
    } else if (m.u16(0x4b6168, 0x44fea9)) {
        handled = match_command(*this, upper, display);
    } else if (const auto id = m.u16(0x4b2640, 0x47b7bb);
               id && m.u8(thing(id) + 24, 0x47b7dd) == m.u8(0x4b342c, 0x47b7d7)) {
        if (m.u8(0x4b2748, 0x47b7ea)) {
            // 0x44fed4 clears only the row count. 0x47b80b resumes
            // the cursor and leaves the byte at 0x4c2d57 set.
            m.w16(0x4b60ee, 1, 0x47b7fa);
            m.w16(0x4b6168, 0, 0x44fed7);
            m.w8(0x4b2748, 0, 0x47b805);
            if (auto cursor = resume_notice(m, &display); cursor.unported) return cursor;
        }
        if (build_command_row(m)) {
            m.w16(0x4b60ee, 2, 0x47b830);
            if (!match_command(*this, upper, display)) {
                m.w16(0x4b60ee, 1, 0x47b84e);
                close_commands(m);
            } else handled = true;
        } else handled = true;
    }
    if (!handled && upper == 'V') {
        std::string version;
        for (auto a = m.u32(0x4b270c, 0x41f293); auto c = m.u8(a, 0x41f298); ++a)
            version += static_cast<char>(c);
        timed_message(version, 160);
        handled = true;
    }
    if (m.u32(0x4b2764, 0x420044)) return {0, 0x420050};
    return {handled ? 1u : 0u, 0};
}
// 0x44fdcc, EAX bit, RET. Only the command row maps the bit and closes.
void MainMenu::choose_player_mode(unsigned bit) {
    auto& m = memory;
    player_mode_order(m.u8(0x44c990 + bit, 0x44fdcc));
    m.w16(0x4b60ee, 1, 0x44fe10);
    close_commands(m);
}

// 0x48a684, EAX mode, DX designated actor, BX 123, CX value,
// stacked zero, RET 4. The keyboard caller is 0x47b3ed.
void MainMenu::player_mode_order(unsigned value) {
    auto& m = memory;
    const auto local = m.u8(0x4b342c, 0x44fdcc);
    const auto t = thing(m.u16(0x544192 + 257 * (local - 1), 0x44fdcc));
    if (!m.u32(0x4ba4b4, 0x44fdcc)) throw Unmapped{0x489144};
    m.w8(t + 18, m.u8(t + 18, 0x48a7ad) & ~16, 0x48a7ad);
    if (m.u8(t + 1, 0x48a7ad) != 2) throw Unmapped{0x48d1b6};
    const auto u = unit(m, t);
    m.w8(u + 37, m.u8(u + 37, 0x48a7d9) & ~128, 0x48a7df);
    const auto state = m.u8(u + 21, 0x48a820);
    if (state != 2 && state != 3 && !(m.u8(t + 18, 0x48a820) & 32)) {
        const auto owner = m.u8(t + 24, 0x48bc67);
        m.w32(0x4b6560 + 4 * owner, value, 0x48bc67);
        if (owner == local) resource_message(0x800003b2 + value, 160);
    }
}

}  // namespace ww1
