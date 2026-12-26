#include "core/script.hpp"

namespace ww1 {
namespace {

unsigned value(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

struct Trigger {
    Memory& m;
    Heap& heap;
    unsigned slot, record, args, members;
    std::uint8_t deferred;
    std::array<unsigned, 3>* damage_selector;

    unsigned thing(unsigned node) const { return 0x5044a0 + 124 * m.u32(node, 0x4602bd); }
    unsigned unit(unsigned t) const { return 0x4ea7a0 + 120 * m.u16(t + 2, 0x45f301); }
    unsigned next(unsigned arg) const { return m.u32(arg + 8, 0x45f09d); }

    // 0x4b6e04 table. EAX argument chain, EDX members, BL distribution flag.
    void assign(unsigned selector, unsigned chain, unsigned edi, unsigned ebp) {
        const auto target = m.u32(0x4b6e04 + 4 * m.u32(selector, 0x45f1e0), 0x45f1e9);
        if (target == 0x45e784) {
            unsigned tail = chain;
            while (next(tail)) tail = next(tail);
            m.w32(tail + 8, value(new_arg(m, heap, 1, 0)), 0x45e7be);
        } else if (target == 0x45e828) {
            for (unsigned n = members; n; n = m.u32(n + 4, 0x45e83e)) {
                m.w32(thing(n) + 45, 0, 0x45e834);
                if (!deferred) break;
            }
            return;
        } else if (target == 0x45e850) {
            while (chain && m.u32(chain + 4, 0x45e865)) chain = next(chain);
        } else if (target != 0x45e898 && target != 0x45e7f0) throw Unmapped{target ? target : 0x45f1e9};
        for (unsigned n = members; n; n = m.u32(n + 4, 0x45e7db)) {
            const auto copy = value(copy_args(m, heap, chain, edi, ebp));
            m.w32(thing(n) + 0x2d, copy, 0x45e7cf);
            if (!deferred) break;
        }
    }

    // 0x45f08c finds the Nth matching live thing in global list order.
    bool count() {
        const auto kind = m.u8(args, 0x45f09b);
        unsigned a = next(args);
        const auto owner = m.u8(a, 0x45f0a4);
        a = next(a);
        const auto wanted = m.u32(a, 0x45f0b5);
        a = next(a);
        const auto subtype = m.u16(a, 0x45f0c5);
        const auto selector = next(a);
        unsigned matches = 0;
        for (unsigned i = m.u16(0x4b26d0, 0x45f0d1); i; i = m.u16(0x5044ed + 124 * i, 0x45f1ff)) {
            const auto t = 0x5044a0 + 124 * i;
            if (kind != m.u8(t + 1, 0x45f107) || owner != m.u8(t + 24, 0x45f113)) continue;
            if (subtype != 255 && subtype != m.u8(t, 0x45f12a)) continue;
            if (kind == 1 && !m.u16(0x503f2a + 7 * m.u16(t + 2, 0x45f0ed), 0x45f148)) continue;
            if (kind == 2) {
                if (!(m.u8(t + 16, 0x45f15b) & 128)) continue;
                const auto state = m.u8(unit(t) + 21, 0x45f178);
                if (state == 2 || state == 3) continue;
            }
            if (++matches != wanted) continue;
            const auto y = value(new_arg(m, heap, static_cast<std::int16_t>(m.u16(t + 6, 0x45f1a8)), 0));
            const auto x = value(new_arg(m, heap, static_cast<std::int16_t>(m.u16(t + 4, 0x45f1c1)), 0));
            m.w32(x + 8, y, 0x45f1d1);
            assign(selector, x, x, m.u32(selector, 0x45f1e0));
            value(free_args(m, heap, x));
            return true;
        }
        return false;
    }

    // 0x45f2e4, EAX arguments, EDX members, BL distribution, AL result, RET.
    bool damage() {
        unsigned target = 0, damaged = 0, selector = args;
        for (unsigned n = members; n && !target; n = m.u32(n + 4, 0x45f326)) {
            const auto u = unit(thing(n));
            if (m.u8(u + 21, 0x45f311) == 1) target = m.u16(u + 2, 0x45f31a);
        }
        if (args && m.u32(args + 4, 0x45f335) != 2) {
            selector = next(args);
            for (unsigned n = m.u32(args, 0x45f33f); n && !target && !damaged; n = m.u32(n + 4, 0x45f3b9)) {
                const auto t = thing(n);
                const auto kind = m.u8(t + 1, 0x45f35f);
                if (kind == 1) {
                    const auto hp = m.u16(0x503f2a + 7 * m.u16(t + 2, 0x45f37a), 0x45f38f);
                    if (hp != m.u16(0x4b5e4d + 24 * m.u8(t, 0x45f386), 0x45f396)) damaged = m.u16(n, 0x45f3b6);
                } else if (kind == 5 && m.u8(t, 0x45f3a1) == 1 && m.u16(t + 25, 0x45f3ac) != 60)
                    damaged = m.u16(n, 0x45f3b6);
            }
        }
        if (!target && !damaged) return false;
        auto chain = value(copy_args(m, heap, next(selector), selector, args));
        if (damaged) {
            // No kind filter at 0x45f3ed. Every slot indexes the unit table.
            for (unsigned i = m.u16(0x4b26d0, 0x45f3e2); i; i = m.u16(0x5044ed + 124 * i, 0x45f40e)) {
                if (m.u16(unit(0x5044a0 + 124 * i) + 2, 0x45f401) == damaged) {
                    target = i;
                    break;
                }
            }
        }
        if (target) {
            const auto xy = value(calloc_41056c(m, heap, 4));
            const auto t = 0x5044a0 + 124 * target;
            m.w16(xy + 2, m.u16(t + 6, 0x45f437), 0x45f43f);
            m.w16(xy, m.u16(t + 4, 0x45f443), 0x45f450);
            const auto head = value(new_arg(m, heap, xy, 4));
            m.w32(head + 8, chain, 0x45f45c);
            chain = head;
            if (damage_selector)
                *damage_selector = {(*damage_selector)[0] + 1, target, m.u32(xy, 0x45f46e)};
            assign(selector, chain, m.u32(selector, 0x45f464), chain);
        }
        value(free_args(m, heap, chain));
        return target != 0;
    }

    // 0x45f5f8, EAX arguments, EDX members, BL distribution, AL result, RET.
    // Scan top and bottom first, then the sides excluding the corners.
    bool perimeter() {
        const auto owner = m.u32(args, 0x45f606);
        const auto a = m.u32(next(args), 0x45f60f);
        const auto b = m.u32(next(next(args)), 0x45f618);
        const auto word = [&](unsigned address) { return static_cast<std::int16_t>(m.u16(address, 0x45f61d)); };
        const auto selector = next(next(next(args)));
        const auto check = [&](int x, int y, bool second, bool vertical) {
            const auto index = value(thing_at(m, 2, x, y));
            if (!index || m.u8(0x5044b8 + index * 124, 0x45f64d) != owner) return false;
            const auto chain = next(selector);
            if (chain) {
                assign(selector, chain, second ? chain : owner, a);
                return true;
            }
            // 0x45f66c and its three counterparts synthesize index, x, y
            // in reverse order. Detach any selector extension before freeing.
            const auto tail = value(new_arg(m, heap, y, 0));
            const auto middle = value(new_arg(m, heap, x, 0));
            const auto head = value(new_arg(m, heap, index, 0));
            m.w32(middle + 8, tail, 0x45f695);
            m.w32(head + 8, middle, 0x45f6a5);
            assign(selector, head, second ? head : tail, second && vertical ? tail : a);
            m.w32(tail + 8, 0, 0x45f6c4);
            value(free_args(m, heap, head));
            return true;
        };
        for (int x = word(a); x <= word(b); ++x) {
            if (check(x, word(a + 2), false, false) || check(x, word(b + 2), true, false)) return true;
        }
        for (int y = word(a + 2) + 1; y < word(b + 2); ++y) {
            if (check(word(a), y, false, true) || check(word(b), y, true, true)) return true;
        }
        return false;
    }

    bool evaluate() {
        const auto target = m.u32(0x4b6dc4 + 4 * m.u32(record, 0x4601e9), 0x4601f6);
        switch (target) {
        case 0x45f08c: return count();
        case 0x45f2e4: return damage();
        case 0x45f494: {
            const auto t = thing(members);
            if (m.u16(unit(t) + 16, 0x45f4c3) > m.u16(0x4b3c39 + 32 * m.u8(t, 0x45f4cd), 0x45f4d8) / 2)
                return false;
            assign(args, next(args), m.u32(args, 0x45f4ee), slot * 4);
            return true;
        }
        case 0x45f50c: {
            const auto remaining = m.u32(args, 0x45f517);
            const auto reload = m.u32(next(args), 0x45f51c);
            const auto selector = next(next(args));
            if (remaining) {
                m.w32(args, remaining - 1, 0x45f53d);
                return false;
            }
            assign(selector, next(selector), reload, slot * 4);
            m.w32(args, reload, 0x45f536);
            return true;
        }
        // 0x4601f6 passes EAX arguments, EDX members and BL distribution.
        // 0x45f548 returns AL, plain RET. Cache the first matching position.
        case 0x45f548: {
            auto node = m.u32(args, 0x45f555);
            while (node && !(m.u8(thing(node) + 16, 0x45f567) & 0x20))
                node = m.u32(node + 4, 0x45f564);
            if (!node) return false;
            auto selector = args;
            while (selector && m.u32(selector + 4, 0x45f57d) != 2) selector = next(selector);
            if (!selector) return false;
            const auto original = next(selector);
            if (!original) {
                const auto t = thing(node);
                const auto xy = value(calloc_41056c(m, heap, 4));
                m.w16(xy, m.u16(t + 4, 0x45f5a6), 0x45f5ae);
                m.w16(xy + 2, m.u16(t + 6, 0x45f5b1), 0x45f5b9);
                m.w32(selector + 8, value(new_arg(m, heap, xy, 4)), 0x45f5d3);
            }
            assign(selector, next(selector), original, slot * 4);
            return true;
        }
        case 0x45f5f8: return perimeter();
        // 0x4601f6 supplies EAX args, EDX members, BL distribution.
        // 0x45f970 returns AL, plain RET. No kind or visibility filter.
        case 0x45f970: {
            const auto local = m.u8(0x4b342c, 0x45f973);
            for (auto id = m.u16(0x4b26d0, 0x45f981); id;) {
                const auto t = 0x5044a0 + 124 * id;
                if (m.u8(t + 24, 0x45f992) == local && (m.u8(unit(t) + 36, 0x45f9a8) & 8)) {
                    auto chain = next(args);
                    if (!chain) {
                        const auto xy = value(calloc_41056c(m, heap, 4));
                        m.w16(xy, m.u16(t + 4, 0x45f9c8), 0x45f9cf);
                        m.w16(xy + 2, m.u16(t + 6, 0x45f9d2), 0x45f9d9);
                        chain = value(new_arg(m, heap, xy, 4));
                        m.w32(chain + 8, 0, 0x45f9e7);
                    }
                    assign(args, chain, members, slot * 4);
                    return true;
                }
                id = m.u16(t + 77, 0x45fa08);
            }
            return false;
        }
        case 0x45fa30: {
            const unsigned offset = (m.u32(args, 0x45fa32) - 1) * 257;
            if (m.u32(0x544124 + offset, 0x45fa3f) == m.u32(0x544128 + offset, 0x45fa45)) return false;
            assign(next(args), next(next(args)), record, slot * 4);
            return true;
        }
        default: throw Unmapped{target ? target : 0x4601f6};
        }
    }

    void fire(const ScriptMove& move) {
        const bool discard = m.u8(record + 16, 0x460205) != 0;
        for (unsigned n = members; n; n = m.u32(n + 4, 0x46031f)) {
            const auto t = thing(n);
            const auto action = m.u32(record + 4, 0x4602d7);
            if (!deferred) {
                const auto target = m.u32(0x4b6e44 + 4 * action, 0x460232);
                // 0x460232 issues the order before clearing the first member's arguments.
                if (target == 0x45fad4 && move) move(m.u16(n, 0x46022f), m.u32(t + 45, 0x460229));
                else if (target == 0x45fe68) value(script_action4(m, heap, m.u16(n, 0x46022f)));
                else if (target == 0x45ff98)
                    value(script_unit_flags(m, m.u16(n, 0x46022f), m.u32(t + 45, 0x460229)));
                else throw Unmapped{target ? target : 0x460232};
                value(flag_op(m, t + 16, 0x800, 2));
                m.w32(t + 41, 0, 0x460258);
                value(free_args(m, heap, m.u32(t + 45, 0x460261)));
                m.w32(t + 45, 0, 0x460275);
                if (!discard) break;
            } else {
                value(flag_op(m, t + 16, 0x800, 1));
                m.w32(t + 41, action, 0x4602e1);
                if (!discard) continue;
            }
            // 0x45eadc on the local copy of the thing's group head.
            unsigned link = t + 81;
            auto node = m.u32(link, 0x4602ee);
            while (node && m.u32(node, 0x4602fe) != slot) {
                link = node + 4;
                node = m.u32(link, 0x460302);
            }
            const auto after = m.u32(node + 4, 0x45eae5);
            m.w32(link, after, 0x45eae8);
            value(free_4105a8(heap, node));
            if (!deferred) break;
        }
        if (!discard) return;
        value(free_args(m, heap, args));
        m.w32(record + 8, 0, 0x460336);
        value(free_list(m, heap, members));
        m.w32(record + 12, 0, 0x46034f);
        m.w32(0x5e0ae0 + 4 * slot, 0, 0x46035a);
        value(free_4105a8(heap, record));
    }
};
}  // namespace

// 0x45ff98, AX member, EDX argument chain, plain RET.
Passage script_unit_flags(Memory& m, unsigned id, unsigned args) {
    try {
        while (args && m.u32(args + 4, 0x45ffa7)) args = m.u32(args + 8, 0x45ffad);
        const auto mask = m.u32(args, 0x45ffb4);
        const auto op = m.u32(m.u32(args + 8, 0x45ffb6), 0x45ffb9);
        const auto flags = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * id, 0x46003c) + 35;
        if (mask == 0x100 && op == 2) {
            value(flag_op(m, flags, 0x400, 1));
            value(flag_op(m, flags, 0x2000, 1));
        }
        return flag_op(m, flags, mask, static_cast<std::uint8_t>(op));
    } catch (Unmapped error) {
        return {0, error.address};
    }
}

// 0x45fe68, AX member, EDX unused argument chain, plain RET.
Passage script_action4(Memory& m, Heap& heap, unsigned id) {
    try {
        const auto t = 0x5044a0 + 124 * id;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x45fe81);
        value(flag_op(m, u + 35, 0x400, 1));
        if (!m.u32(t + 49, 0x45fea9)) {
            // 0x45ea50 pushes onto an empty stack-local list.
            const auto node = value(calloc_41056c(m, heap, 8));
            m.w32(node, id, 0x45ea64);
            m.w32(node + 4, 0, 0x45ea68);
            value(group_things(m, heap, node));
        }
        return {};
    } catch (Unmapped error) {
        return {0, error.address};
    }
}

Passage tick_triggers(Memory& m, Heap& heap, const ScriptMove& move, std::array<unsigned, 3>* damage_selector) {
    try {
        for (unsigned i = 0; i < 50; ++i) {
            const auto r = m.u32(0x5e0ae0 + 4 * i, 0x4601db);
            if (!r) continue;
            Trigger trigger{m, heap, i, r, m.u32(r + 8, 0x4601f0), m.u32(r + 12, 0x4601eb),
                            m.u8(r + 17, 0x4601f3), damage_selector};
            if (trigger.evaluate()) trigger.fire(move);
        }
        return {};
    } catch (Unmapped u) {
        return {0, u.address};
    }
}
}  // namespace ww1
