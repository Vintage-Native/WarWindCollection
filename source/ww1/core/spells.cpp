#include "core/main_menu.hpp"
#include "core/carry_over.hpp"
#include "core/mission_start.hpp"
#include "core/passability.hpp"
#include "core/things.hpp"
#include "core/unit_route.hpp"
#include <algorithm>
#include <array>

namespace ww1 {
namespace {
unsigned take(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}
}

// 0x42caa4, AX target, DX old player index, BX new player index, plain RET.
// Callers here pass owner bytes. Owner zero corresponds to index -1.
void MainMenu::transfer_unit(unsigned target, unsigned old, unsigned owner) {
    auto& m = memory;
    const auto victim = 0x5044a0 + 124 * target;
    const auto slot = 0x4ea7a0 + 120 * m.u16(victim + 2, 0x42ce7e);
    const auto local = m.u8(0x4b342c, 0x42cdcf);
    const auto player = 257 * (owner - 1);
    const auto category = m.u8(0x4b3c38 + 32 * m.u8(victim, 0x42cac0), 0x42cac9);
    auto unlink = [&](unsigned head, unsigned back) {
        const auto prev = m.u16(victim + back, 0x42cb05);
        const auto next = m.u16(victim + back + 2, 0x42cb05);
        if (m.u16(head, 0x42cafb) == target) m.w16(head, next, 0x42cb0b);
        if (m.u16(head + 2, 0x42cb1c) == target) m.w16(head + 2, prev, 0x42cb43);
        if (prev) m.w16(0x5044a0 + 124 * prev + back + 2, next, 0x42cb89);
        if (next) m.w16(0x5044a0 + 124 * next + back, prev, 0x42cbcf);
    };
    if (old != owner && old && old <= 12) {
        const auto prior = 257 * (old - 1);
        unlink(0x5441a5 + prior, 0x3b);
        unlink(0x5441a9 + prior + 4 * category, 0x3f);
    }
    auto append = [&](unsigned head, unsigned back) {
        if (m.u16(head, 0x42ccfd)) {
            const auto tail = m.u16(head + 2, 0x42cd09);
            m.w16(0x5044a0 + 124 * tail + back + 2, target, 0x42cd1c);
            m.w16(victim + back, tail, 0x42cd32);
            m.w16(head + 2, target, 0x42cd3a);
            m.w16(victim + back + 2, 0, 0x42cd43);
        } else {
            m.w16(head, target, 0x42cd4d);
            m.w16(head + 2, target, 0x42cd54);
        }
    };
    if (old != owner && owner && owner <= 12) {
        append(0x5441a5 + player, 0x3b);
        append(0x5441a9 + player + 4 * category, 0x3f);
    }
    const bool visible = owner == local ||
        ((m.u8(0x544194 + player, 0x42cde1) & 8) && m.u8(0x61254c, 0x42cdeb));
    take(flag_op(m, victim + 16, 0x80000000, visible ? 1 : 2));
    const auto ai = m.u8(0x580a88 + 0x7628 * owner, 0x42ce40);
    take(flag_op(m, slot + 35, 0x400, category != 2 && (ai & 16) ? 1 : 2));
    take(flag_op(m, slot + 35, 0x100, ai & 1 ? 2 : 1));
}

// 0x451970, EAX Thing ID, plain RET. Effect 5 cancels event 19
// on the raw ID before the table lookup for the high ID.
void MainMenu::remove_spell(unsigned id) {
    auto& m = memory;
    const auto t = 0x5044a0 + 124 * id;
    const auto effect = m.u8(t + 27, 0x45197f);
    if (effect == 2 || effect == 6) {
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x45199a);
        m.w8(u + 29, m.u8(u + 29, 0x4519a8) - 2, 0x4519a8);
        if (effect == 2) m.w8(u + 27, m.u8(u + 27, 0x4519b0) - 3, 0x4519b0);
        else m.w8(u + 28, m.u8(u + 28, 0x451a00) - 4, 0x451a00);
    } else if (effect == 5) {
        take(cancel_events(m, id, 19));
        take(flag_op(m, t + 20, 0x80000, 2));
    }
    take(cancel_events(m, id + 2048, m.u8(0x4b6550 + 2 * effect, 0x451a1e)));
    m.w8(t + 27, 0, 0x451a3a);
    m.w8(t + 38, 0, 0x451a40);
}

void MainMenu::update_spell_area(unsigned t, unsigned id) {
    auto& m = memory;
    // 0x455e90 checks expiry before the recurring damage event.
    const auto flags = m.u8(t + 20, 0x455e9c);
    if (flags & 1) {
        take(cancel_spell_events(m, id));
        remove_item(id);
    } else if (flags & 2) {
        // 0x455d48, AX effect ID, DL column, BL row, plain RET.
        const auto col = m.u8(t + 4, 0x455ebc);
        const auto line = m.u8(t + 6, 0x455eb9);
        for (unsigned kind : {2, 3, 1}) {
            const auto hit = take(thing_at(m, kind, col, line));
            if (!hit) continue;
            apply_hit(m.u16(t + 25, 0x455dc6), hit, -int(8 + rng.next() % 13), true);
            break;
        }
        take(cancel_events(m, id + 2048, 1));
        take(flag_op(m, t + 20, 2, 2));
        take(add_event(m, id + 2048, 16, 1,
                       [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    }
}

// Indirect call from 0x455184. EAX caster, EDX column, EBX row,
// plain RET. A zero result requests the caller's order cleanup.
bool MainMenu::cast_target_spell(unsigned id, unsigned t, unsigned u, unsigned row,
                                 unsigned handler, int x, int y) {
    auto& m = memory;
    const auto target = m.u16(u + 2, handler);
    const auto victim = 0x5044a0 + 124 * target;
    const auto slot = 0x4ea7a0 + 120 * m.u16(victim + 2, handler);
    const auto owner = m.u8(t + 24, handler);
    const auto local = m.u8(0x4b342c, handler);
    const auto cost = m.u8(row + 4, handler);
    const auto mana = m.u8(u + 18, handler);
    const auto duration = static_cast<std::uint16_t>(m.u16(row + 6, handler) << 4);
    auto dying = [&](unsigned unit) {
        const auto status = m.u8(unit + 21, handler);
        return status == 2 || status == 3;
    };
    auto finish = [&] {
        take(set_unit_state(m, id, 0));
        m.w16(u + 2, 0, handler);
        take(flag_op(m, u + 35, 0x1000, 2));
    };
    auto dirty = [&](unsigned bits) { m.w8(0x4b264c, m.u8(0x4b264c, handler) | bits, handler); };
    auto charge = [&] {
        m.w8(u + 18, mana - cost, handler);
        if (m.u8(t + 16, handler) & 1) dirty(4);
    };
    auto add = [&](unsigned who, unsigned event, unsigned delay) {
        take(add_event(m, who + 2048, delay, event,
                       [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
    };
    auto schedule = [&](unsigned who, unsigned event, unsigned delay) {
        take(cancel_events(m, who + 2048, event));
        take(flag_op(m, 0x5044b4 + 124 * who, 1u << event, 2));
        add(who, event, delay);
    };
    auto effect = [&](unsigned sub, int col, int line) {
        const auto made = take(new_thing(m, 7));
        if (!made) {
            resource_message(0x80000448, 160);
            return;
        }
        const auto e = 0x5044a0 + 124 * made;
        m.w8(e, sub, 0x426b56);
        m.w16(e + 25, id, handler);
        if (sub == 3 || sub == 1) schedule(made, 0, duration);
        if (sub == 1) schedule(made, 1, 16);
        m.w8(e + 8, sub == 4 ? 0 : rng.next() % 4, handler);
        m.w16(e + 4, col, handler);
        m.w16(e + 6, line, handler);
        m.w8(e + 24, owner, handler);
        if (sub == 1) {
            m.w32(e + 10, rng.next() % 100 < 50 ? 0x80010105 : 0, 0x453dd8);
        } else if (sub == 3) {
            const auto image = rng.next() % 100 < 50 ? 0x800100ff + rng.next() % 2 : 0;
            m.w32(e + 10, image, 0x453039);
        } else {
            m.w32(e + 10, 0x80010104, 0x452bca);
            unit_sound(e, false, 0x800201d3);
        }
    };
    auto area = [&](int radius, auto visit) {
        for (int line = std::max(0, y - radius); line <= std::min(191, y + radius); ++line)
            for (int col = std::max(0, x - radius); col <= std::min(191, x + radius); ++col)
                visit(col, line);
    };
    switch (handler) {
    case 0x452420: {
        // 0x452458..0x4524ca uses the three positive values only
        // as a validity test. The cost itself comes from the spell row.
        const auto kind = m.u8(victim + 1, 0x452458);
        const bool valid = kind == 3 || (kind == 2 && !dying(slot)) ||
            (kind == 1 && m.u16(0x503f2a + 7 * m.u16(victim + 2, 0x452470), 0x452486));
        if (valid && mana >= cost) {
            charge();
            if (m.u8(victim + 24, 0x452531) == local) clear_unit_command(target);
            else command_87(target);
            if (m.u8(victim + 27, 0x452562)) remove_spell(target);
            m.w8(victim + 28, 9, 0x452594);
            m.w8(victim + 27, 1, 0x4525a3);
            m.w8(victim + 38, owner, 0x4525b3);
            schedule(target, 22, duration);
            unit_sound(victim, false, 0x800201d0);
        }
        finish();
        return true;
    }
    case 0x453ea8:
    case 0x45270c: {
        const bool convert = handler == 0x453ea8;
        if (convert) {
            bool success = false;
            if (!dying(slot)) {
                const int rank = std::min(int(mana) / 25 - 1, 3);
                m.w8(u + 18, std::max(0, int(mana) - 100), handler);
                dirty(4);
                success = int(rng.next() % 100) <= rank * 30;
            }
            if (!success) {
                resource_message(0x800003b1, 160);
                finish();
                return false;
            }
        } else {
            // 0x4527ed uses a signed comparison. Only a failed roll
            // passes through 0x452ae3 before the shared failure message.
            if (dying(slot)) {
                if (owner == local) resource_message(0x800003b1, 160);
                return false;
            }
            charge();
            if (int(rng.next() % 100) >= 100 - m.u16(slot + 16, handler) / 2) {
                finish();
                if (owner == local) resource_message(0x800003b1, 160);
                return false;
            }
        }
        const auto old = m.u8(victim + 24, 0x4527f9);
        if (old == local) clear_unit_command(target);
        const auto player = 257 * (owner - 1);
        const auto subtype = m.u8(victim, 0x42cac9);
        auto visibility = [&] {
            const bool visible = owner == local ||
                ((m.u8(0x544194 + player, 0x42cde1) & 8) && m.u8(0x61254c, 0x42cdeb));
            take(flag_op(m, victim + 16, 0x80000000, visible ? 1 : 2));
        };
        if (!convert && old != owner) transfer_unit(target, old, owner);
        take(cancel_events(m, id, 255));
        if (!convert) {
            for (unsigned event : {1u, 17u}) {
                take(cancel_events(m, id + 2048, event));
                add(id, event, m.u16(0x4b26a4, 0x452881));
                take(flag_op(m, t + 20, 1u << event, 1));
            }
        }
        take(set_unit_state(m, id, 0));
        take(flag_op(m, u + 35, 0x1000, 2));
        m.w16(u + 2, 0, 0x45291b);
        take(set_unit_state(m, target, 0));
        take(flag_op(m, slot + 35, 0x1000, 2));
        m.w16(slot + 2, 0, 0x452981);
        take(cancel_spell_events(m, target));
        if (!convert) {
            visibility();
            m.w8(victim + 28, 9, 0x452a22);
        }
        transfer_unit(target, old, owner);
        m.w8(victim + 24, owner, 0x452a65);
        m.w32(victim + 16, 0x280, 0x452a65);
        m.w32(victim + 20, 0, 0x452a65);
        if (convert) m.w8(victim + 28, 9, 0x454105);
        unit_sound(victim, false, convert ? 0x800201d7 : 0x800201d1);
        const auto counter = 0x544141 + player + subtype;
        m.w8(counter, m.u8(counter, 0x452aaf) + 1, 0x452aaf);
        m.w16(0x544190 + player, m.u16(0x544190 + player, 0x452ab6) + 1, 0x452ac6);
        m.w16(0x54418e + player, m.u16(0x54418e + player, 0x452abd) + 1, 0x452ad2);
        return true;
    }
    case 0x452b64:
        charge();
        effect(4, x, y);
        area(2, [&](int col, int line) {
            const auto hit = take(thing_at(m, 2, col, line));
            if (hit && !dying(0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * hit, 0x452cf3)))
                apply_hit(id, hit, -int(20 + rng.next() % 21), true);
        });
        if (!dying(u)) {
            take(set_unit_state(m, id, 0));
            m.w16(u + 2, 0, handler);
        }
        take(flag_op(m, u + 35, 0x1000, 2));
        return true;
    case 0x452dd0: {
        if (mana < cost) return false;
        charge();
        std::array<unsigned, 49> seen{};
        auto end = seen.begin();
        area(3, [&](int col, int line) {
            auto hit = take(thing_at(m, 1, col, line));
            if (!hit) hit = take(thing_at(m, 3, col, line));
            if (!hit) {
                hit = take(thing_at(m, 5, col, line));
                if (hit && m.u8(0x5044a0 + 124 * hit, 0x452efa) != 1) hit = 0;
            }
            if (hit && std::find(seen.begin(), end, hit) == end) {
                *end++ = hit;
                apply_hit(id, hit, -int(100 + rng.next() % 401), true);
            }
            effect(3, col, line);
        });
        return true;
    }
    case 0x453790:
        charge();
        area(2, [&](int col, int line) {
            const auto cell = 0x4f1f28 + 2 * (192 * line + col);
            const auto terrain = m.u16(cell, 0x453790);
            const auto kind = terrain & 0xf800;
            if (kind >= 0x1000 && kind <= 0x2800 && take(passable(m, -1, col, line, 1)) &&
                !take(thing_at(m, 1, col, line)))
                m.w16(cell, (terrain & 0x7ff) | ((rng.next() % 2) << 11), handler);
            const auto coarse = 0x544d10 + 4 * (3 * (line / 2) + col / 64);
            const auto mask = m.u32(0x4b3bac + 4 * ((col / 2) & 31), 0x42a3f6);
            const auto word = m.u32(coarse, 0x42a3fd);
            m.w32(coarse, take(coarse_open(m, col / 2, line / 2)) ? word | mask : word & ~mask, 0x42a3fd);
        });
        if (const int left = m.u8(0x5440e5, 0x47c232), top = m.u8(0x5440e4, 0x47c248);
            x >= left && x <= left + 22 && y >= top && y <= top + 20)
            tile_sound(x, y, false, 0x800201d8);
        finish();
        take(redraw_terrain());  // 0x45399b also saves the drawn camera words.
        return true;
    case 0x453148:
    case 0x453a30:
    case 0x4549e4:
        if (!dying(slot)) {
            charge();
            if (m.u8(victim + 27, handler)) remove_spell(target);
            if (handler == 0x4549e4) {
                if (m.u8(victim + 16, handler) & 1) dirty(4);
                unit_sound(victim, false, 0x800201de);
                m.w16(slot + 16, m.u16(0x4b3c39 + 32 * m.u8(victim, handler), handler), handler);
                m.w8(victim + 27, 6, handler);
                schedule(target, 27, duration);
                m.w8(victim + 28, 9, handler);
                m.w8(slot + 28, m.u8(slot + 28, handler) + 4, handler);
                m.w8(slot + 29, m.u8(slot + 29, handler) + 2, handler);
            } else if (handler == 0x453148) {
                m.w8(victim + 28, 9, handler);
                m.w8(victim + 27, 2, handler);
                schedule(target, 23, duration);
                m.w8(slot + 29, m.u8(slot + 29, handler) + 2, handler);
                m.w8(slot + 27, m.u8(slot + 27, handler) + 3, handler);
                unit_sound(victim, false, 0x800201d2);
            } else {
                m.w8(victim + 27, 5, handler);
                m.w8(victim + 28, 9, handler);
                schedule(target, 26, duration);
                schedule(target, 19, m.u16(0x4b26b2 + 2 * std::int16_t(m.u16(0x4b6290, handler)), handler));
            }
        } else if (handler != 0x4549e4) return true;
        finish();
        if (handler == 0x453a30) unit_sound(victim, false, 0x800201d6);
        return true;
    case 0x453bd0: {
        if (mana < cost) return false;
        charge();
        // 0x453c0a copies six bytes from 0x4516d0 to the stack.
        constexpr int sizes[] = {2, 3, 4, 5, 7, 9};
        const auto index = rng.next() % 6;
        const int height = sizes[index], width = sizes[5 - index];
        const int top = y - height / 2, left = x - width / 2;
        for (int line = top; line < top + height; ++line) {
            if (line < 0 || line >= 192) continue;
            for (int col = left; col < left + width; ++col)
                if (col >= 0 && col < 192) effect(1, col, line);
        }
        return true;
    }
    case 0x454524: {
        const auto stop = [&](unsigned frame_base, unsigned clear_at) {
            m.w16(u + 2, 0, clear_at);
            take(set_unit_state(m, id, 0));
            take(flag_op(m, u + 35, 0x1000, 2));
            m.w8(t + 8, m.u8(frame_base + 17, 0x4547ab), 0x4547ae);
            take(flag_op(m, t + 16, 64, 2));
            return true;
        };
        // 0x45474f leaves EAX pointing at the caster flags after 0x424204.
        // Only the full-health and low-mana exit reloads the type at 0x454749.
        if (dying(slot)) return stop(u + 35, 0x45476d);
        const auto type = 0x4b3c38 + 32 * m.u8(t, 0x4545cc);
        const auto target_type = 0x4b3c38 + 32 * m.u8(victim, 0x454603);
        const auto hp = m.u16(slot + 16, 0x454610);
        const auto limit = m.u16(target_type + 1, 0x454618);
        if (hp >= limit || mana < cost) return stop(type, 0x45470b);
        charge();
        m.w16(slot + 16, std::min<int>(limit, hp + 10), handler);
        m.w8(victim + 28, 9, handler);
        m.w8(u + 42, m.u8(victim + 4, handler), handler);
        m.w8(u + 41, m.u8(victim + 6, handler), handler);
        unit_sound(victim, false, 0x800201dd);
        if (m.u8(victim + 16, handler) & 1) dirty(4);
        if (target == m.u16(0x544192 + 257 * (local - 1), handler)) dirty(1);
        return true;
    }
    default: throw Unmapped{handler};
    }
}
} // namespace ww1
