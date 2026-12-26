#include "core/things.hpp"

#include "core/ai_block.hpp"
#include "core/cell_chains.hpp"
#include "core/world_draw.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kHouseTypes = 0x4b5e4c, kScriptTable = 0x4b6594,
                        kEvents = 0x5425b8, kEventCount = 0x4b3ae4;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }

template <typename F>
Passage guarded(F f) {
    try {
        return {f(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

void erase_event(Memory& m, unsigned i) {
    const auto entry = kEvents + 9 * i;
    // 0x427164 compacts in place, leaving the old last slot intact.
    const auto count = m.u32(kEventCount, 0x42718d);
    for (unsigned j = 0; j < 9 * (count - i); ++j)
        m.w8(entry + j, m.u8(entry + j + 9, 0x49a800), 0x49a800);
    m.w32(kEventCount, count - 1, 0x4271cf);
}

void check(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
}

}  // namespace

Passage pay_cost(Memory& m, unsigned cost, unsigned secondary, unsigned owner,
                 const std::function<void(unsigned)>& notify) {
    return guarded([&]() -> std::uint32_t {
        const auto p = 0x544122 + 257 * (owner - 1);
        const auto balance = m.u32(p + 2, 0x421855);
        if (cost > balance) {
            if (owner == m.u8(0x4b342c, 0x42185d)) {
                if (!notify) throw Unmapped{0x421873};
                notify(0x800003d8);
            }
            return 0;
        }
        const auto other = m.u32(p + 10, 0x4218a2);
        if ((m.u8(p + 0x72, 0x421883) & 8) && secondary >= other) secondary = other;
        if (secondary > other) {
            if (owner == m.u8(0x4b342c, 0x4218ac)) {
                if (!notify) throw Unmapped{0x4218c0};
                notify(0x800003d9);
            }
            return 0;
        }
        m.w8(0x4b264c, m.u8(0x4b264c, 0x4218d0) | 1, 0x4218d0);
        m.w32(p + 2, balance - cost, 0x4218e5);
        m.w32(p + 10, other - secondary, 0x4218f2);
        return 1;
    });
}

Passage link_2x2(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    return guarded([&] {
        for (std::uint16_t ix = x; static_cast<std::int16_t>(ix) < x + 2; ++ix)
            for (std::uint32_t iy = y; static_cast<std::int16_t>(iy) < y + 2; ++iy)
                check(link(memory, maps, t, static_cast<std::uint8_t>(ix), static_cast<std::uint8_t>(iy)));
        return 0U;
    });
}

Passage link_house(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t, std::uint16_t x, std::uint16_t y) {
    return guarded([&] {
        const auto house = [&] { return kHouseTypes + memory.u8(thing(t), 0x44b9d2) * 0x18u; };
        for (std::int32_t ix = x; memory.u8(house() + 8, 0x44ba11) + static_cast<std::int32_t>(x) > ix; ++ix)
            for (std::int32_t iy = y; iy < memory.u8(house() + 7, 0x44b9e1) + static_cast<std::int32_t>(y); ++iy)
                check(link(memory, maps, t, static_cast<std::uint8_t>(ix), static_cast<std::uint8_t>(iy)));
        return 0U;
    });
}

Passage unlink_house(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t) {
    return guarded([&] {
        const auto house = [&] { return kHouseTypes + memory.u8(thing(t), 0x44a7ba) * 0x18u; };
        for (std::int32_t row = 0; memory.u8(house() + 7, 0x44a7ec) > row; ++row)
            for (std::int32_t col = 0; col < memory.u8(house() + 8, 0x44a7c3); ++col) {
                const auto by = static_cast<std::uint8_t>(memory.u8(thing(t) + 6, 0x44a78d) + row);
                const auto bx = static_cast<std::uint8_t>(memory.u8(thing(t) + 4, 0x44a798) + col);
                check(unlink(memory, maps, t, bx, by));
            }
        return 0U;
    });
}

Passage race_of(const Memory& memory, std::uint16_t t) {
    return guarded([&]() -> std::uint32_t {
        const std::uint16_t s = memory.u8(thing(t), 0x42b3ce);
        if (s < 0xc) return 0xffffffffU;
        if (s < 0x34) return static_cast<std::uint32_t>((s - 0xc) / 10);
        if (s < 0x37) return 0;
        if (s < 0x3a) return 2;
        if (s < 0x3d) return 3;
        if (s < 0x40) return 1;
        if (s >= 0x43 && s < 0x47) return s - 0x43u;
        if (s == 0x42) return 0;  // 0x42b44a: 0x40-0x42 and 0x47 up
        if (s == 0x40) return 1;
        if (s == 0x41) return 2;
        return 0xffffffffU;
    });
}

// 0x4500b0. AX house subtype, DX worker class, EBX player record.
// EAX returns the mask after removing one candidate per reservation, plain RET.
Passage available_research(const Memory& m, std::int16_t subtype, std::uint16_t category, std::uint32_t p) {
    return guarded([&]() -> std::uint32_t {
        if (subtype == -1) return 0;
        const auto group = m.u8(kHouseTypes + 24 * subtype, 0x4500d3);
        const auto race = m.u8(p + 42, 0x4500da);
        const auto known = m.u32(p + 144, 0x450141);
        const bool network = m.u32(0x4b66ec, 0x4501d6) == 1;
        const auto mission = m.u32(0x4b66e8, 0x4501df);
        unsigned mask = 0;
        if (group == 3) {
            if (category == 5 && (race == 0 || race == 3)) mask = 1;
            if (category == 5 && race == 1) mask = 2;
            if (category == 7 && race == 0) mask = 2;
            if (category == 7 && race == 2) mask = 1;
            if (category == 7 && race == 3) mask = 4;
            if (category == 3 && race == 3) mask = 8;
        } else if (group == 4) {
            switch (race) {
            case 0:
                mask = 0xf800;
                if (category == 3) {
                    mask |= 0x10;
                    if (m.u8(p + 63, 0x4501a5)) mask |= 8;
                    if ((known & 0x10) && m.u8(p + 65, 0x4501cc))
                        mask |= network || mission ? 0x30020 : 0x20;
                }
                break;
            case 1:
                mask = 0x3800;
                if (category == 3) {
                    mask |= 8;
                    if ((known & 8) && m.u8(p + 64, 0x4502fa)) mask |= 0x10;
                    if (network || mission != 2) mask |= 1;
                    if ((network || mission) && (known & 8)) mask |= 0xc000;
                }
                break;
            case 2:
                mask = 0xe00;
                if (category == 3) mask |= network || mission ? 0xc004 : 4;
                break;
            case 3: {
                mask = category == 3 ? 0x50 : 0x40;
                // 0x45053a passes the zero-based index to a one-based lookup.
                // TEST AX accepts the absent-house sentinel 0xffff and rejects subtype zero.
                const auto index = static_cast<std::int32_t>(p - 0x5440f8) / 257;
                const auto h = house_of_category(m, 3, static_cast<std::uint8_t>(index));
                if (h.unported) throw Unmapped{h.unported};
                if ((h.value & 0xffff) && (network || mission != 1)) mask |= 0x3e00;
                break;
            }
            }
        } else if (group == 5 && race < 4) {
            constexpr unsigned class9[] = {0x3c4, 0x64, 0x7a, 0x80};
            constexpr unsigned class10[] = {0x7c0, 0x1e0, 0x1f8, 0x100};
            if (category == 9) mask = class9[race];
            if (category == 10) mask = class10[race];
            if ((category == 2 || category == 3) && race == 3) mask = 2;
        }
        mask &= ~known;
        unsigned reserved = 0;
        for (auto id = m.u16(p + 0xad, 0x4505da); id; id = m.u16(thing(id) + 61, 0x450654)) {
            const auto t = thing(id);
            const auto event = find_event(m, id, 11);
            if (event.unported) throw Unmapped{event.unported};
            if (event.value) {
                const auto type = house_type(m, m.u8(t + 4, 0x450613), m.u8(t + 6, 0x45060d));
                if (m.u8(kHouseTypes + 24 * (type - 1), 0x450628)) ++reserved;
            } else if (m.u32(kUnits + 120 * m.u16(t + 2, 0x450637) + 97, 0x450646) == 21) {
                ++reserved;
            }
        }
        while (reserved && mask) {
            mask &= mask - 1;
            --reserved;
        }
        return mask;
    });
}

// 0x455674. AX category, DX thing, EBX player, EAX mask, plain RET.
Passage available_abilities(const Memory& m, std::int16_t category, std::uint16_t id, std::uint32_t player) {
    return guarded([&]() -> std::uint32_t {
        if (category >= 11 || !m.u8(player + 65, 0x455691)) return 0;
        const auto t = thing(id);
        const auto subtype = m.u8(t, 0x4556aa);
        const auto type = 0x4b3c38 + 32 * subtype;
        const bool full = m.u8(type, 0x4556b3) == 10 || subtype == 12;
        const bool limited = category == 9 || subtype == 12;
        const auto race = m.u8(player + 42, 0x4556f5);
        const auto actor = race_of(m, id);
        if (actor.unported) throw Unmapped{actor.unported};
        if (actor.value != race) return 0;
        const auto eligible = [&](unsigned bit, unsigned entry, unsigned pc) {
            const auto u = kUnits + 120 * m.u16(t + 2, pc);
            return !(m.u8(u + 39, pc) & bit) && m.u8(type + 18, pc) >= m.u8(entry + 8, pc);
        };
        unsigned mask = 0;
        if (race == 3) {
            if (eligible(1, 0x4b63b2, 0x45573d)) mask |= 0x10000;
            if (eligible(2, 0x4b63bb, 0x455787)) mask |= 0x20000;
            if ((m.u8(player + 144, 0x4557b4) & 128) && eligible(8, 0x4b63cd, 0x4557de)) mask |= 128;
            if (!m.u8(player + 124, 0x45581b)) return mask;
            if (eligible(4, 0x4b63c4, 0x455842)) mask |= 0x40000;
            if ((m.u8(player + 145, 0x45586f) & 1) && eligible(16, 0x4b63d6, 0x45589d)) mask |= 256;
            return mask;
        }
        if (!limited && !full) return 0;
        for (unsigned i = 0; i < 6; ++i) {
            const auto entry = 0x4b6310 + 54 * race + 9 * i;
            if (limited && m.u8(entry + 7, 0x455904)) continue;
            const auto bits = m.u32(entry, 0x455911);
            if ((m.u32(player + 144, 0x455917) & bits) &&
                eligible(m.u8(entry + 6, 0x45593e), entry, limited ? 0x455931 : 0x4559cb))
                mask |= bits;
        }
        return mask;
    });
}

Passage scripted(const Memory& memory, std::uint32_t t) {
    return guarded([&]() -> std::uint32_t {
        for (std::uint32_t e = kScriptTable; e < kScriptTable + 0x8c; e += 10)
            if (memory.u16(e, 0x4562b5) == static_cast<std::uint16_t>(t) &&
                (memory.u8(e + 6, 0x4562be) != 0 || memory.u8(e + 7, 0x4562c7) != 0))
                return 1;
        return 0;
    });
}

Passage set_unit_state(Memory& memory, std::uint16_t t, std::uint16_t state) {
    return guarded([&] {
        const std::uint32_t unit = kUnits + memory.u16(thing(t) + 2, 0x42b361) * 0x78u;
        const std::uint8_t bits = memory.u8(thing(t) + 0x11, 0x42b37c);
        memory.w8(thing(t) + 0x11, state == 0x72 ? bits | 0x80 : bits & 0x7f, 0x42b37c);
        if (memory.u8(thing(t), 0x42b395) != 2)  // 0x42b3ae: a test whose result is not used
            (void)memory.u8(kUnits + memory.u16(thing(t) + 2, 0x42b3a0) * 0x78u + 0x25, 0x42b3ae);
        memory.w8(unit + 0x15, static_cast<std::uint8_t>(state), 0x42b3b6);
        memory.w8(unit + 0x28, static_cast<std::uint8_t>(state), 0x42b3b9);
        return 0U;
    });
}

// 0x42cf20, EAX thing address, plain RET. The sprite byte wraps before
// taking the remainder. Walking advances the separate +9 phase in the caller.
Passage advance_unit_frame(Memory& m, unsigned t) {
    return guarded([&]() -> unsigned {
        const auto slot = m.u16(t + 2, 0x42cf29);
        const auto id = m.u16(kUnits + 120 * slot, 0x42cf36);
        const auto u = kUnits + 120 * m.u16(thing(id) + 2, 0x42cf4c);
        const auto state = m.u8(u + 21, 0x42cf5d);
        const auto delay = find_event(m, id, 0);
        check(delay);
        if (delay.value || (m.u8(0x4b2672, 0x42cf76) && (m.u8(0x542530, 0x42cf7f) & 1))) return 0;

        const auto advance = [&](unsigned frames, unsigned at) {
            const auto next = static_cast<std::uint8_t>(m.u8(t + 8, at) + 1);
            m.w8(t + 8, next % frames, at);
            return next % frames;
        };
        const auto subtype = m.u8(t, 0x42cf96);
        if (!m.u8(t + 24, 0x42cf8c)) {
            const bool attacking = state == 1 || state == 0x72;
            switch (subtype) {
            case 6:
                // 0x42cfb3 falls through to the general increment at 0x42d194.
                advance(2, 0x42cfb3);
                break;
            case 4:
                if (!attacking) advance(4, 0x42d230);
                else if (advance(12, 0x42cfe1) == 0) check(flag_op(m, thing(id) + 16, 32, 1));
                return 0;
            case 5:
                if (attacking) advance(2, 0x42d230);
                else advance(4, 0x42d18b);
                return 0;
            case 2:
                if (state == 81) advance(8, 0x42d230);
                return 0;
            case 10:
                if (m.u8(u + 37, 0x42d090) & 1) return 0;
                if (state == 82) advance(5, 0x42d0c0);
                else advance(6, 0x42d213);
                return 0;
            case 7:
                if (m.u8(u + 37, 0x42d0ef) & 1) return 0;
                if (state == 84) advance(5, 0x42d11b);
                else if (m.u8(t + 16, 0x42d124) & 2) advance(6, 0x42d142);
                else advance(4, 0x42d163);
                return 0;
            case 8:
                advance(4, 0x42d18b);
                return 0;
            }
        }
        const bool moving = m.u8(t + 16, 0x42d1ed) & 2;
        if (subtype == 60) advance(8, 0x42d1b3);
        else if ((subtype == 69 || subtype == 67) && moving) advance(2, 0x42d1e4);
        else if (moving || (state >= 19 && state <= 48)) advance(6, 0x42d213);
        else advance(4, 0x42d230);
        return 0;
    });
}

Passage unlink_selection(Memory& m, std::uint16_t id) {
    return guarded([&] {
        const auto t = thing(id);
        const auto prev = m.u16(t + 67, 0x41c11a), next = m.u16(t + 69, 0x41c13b);
        if (prev) m.w16(thing(prev) + 69, next, 0x41c142);
        else m.w16(0x4b2640, next, 0x41c152);
        if (next) m.w16(thing(next) + 67, prev, 0x41c191);
        m.w16(t + 69, 0, 0x41c1a6);
        m.w16(t + 67, 0, 0x41c1ae);
        return 0U;
    });
}

Passage flag_op(Memory& memory, std::uint32_t address, std::uint32_t bits, std::uint8_t op) {
    return guarded([&] {
        const std::uint32_t v = memory.u32(address, 0x424204);
        memory.w32(address, op == 1 ? v | bits : op == 2 ? v & ~bits : v ^ bits, 0x424204);
        return 0U;
    });
}

// 0x44be14, AX house, DX old player index, BX new player index, RET.
// The caller owns the separate write to Thing +24.
Passage transfer_house(Memory& m, std::uint16_t id, int from, int to) {
    return guarded([&]() -> std::uint32_t {
        if (from == to) return 0;
        const auto h = thing(id);
        if (from >= 0 && from <= 11) {
            const auto list = 0x5441a1 + 257 * from;
            if (m.u16(list, 0x44be41) == id) m.w16(list, m.u16(h + 61, 0x44be56), 0x44be5e);
            if (m.u16(list + 2, 0x44be6f) == id) m.w16(list + 2, m.u16(h + 59, 0x44be87), 0x44be8f);
            if (const auto prev = m.u16(h + 59, 0x44bea9))
                m.w16(thing(prev) + 61, m.u16(h + 61, 0x44bec1), 0x44bec8);
            if (const auto next = m.u16(h + 61, 0x44bee3))
                m.w16(thing(next) + 59, m.u16(h + 59, 0x44bf04), 0x44bf0b);
        }
        m.w16(h + 61, 0, 0x44bf20);
        m.w16(h + 59, 0, 0x44bf2a);
        // Even -1 indexes the flags, with a second decrement at 0x44bf40.
        const bool visible = to == m.u8(0x4b342c, 0x44bf32) - 1 ||
            ((m.u8(0x544194 + 257 * (to - 1), 0x44bf48) & 8) && m.u32(0x61254c, 0x44bf52));
        if (const auto result = flag_op(m, h + 16, 0x80000000, visible ? 1 : 2); result.unported)
            throw Unmapped{result.unported};
        if (to >= 0 && to <= 11) {
            const auto list = 0x5441a1 + 257 * to;
            if (m.u16(list, 0x44bfac)) {
                const auto tail = m.u16(list + 2, 0x44bfb8);
                m.w16(thing(tail) + 61, id, 0x44bfcb);
                m.w16(h + 59, m.u16(list + 2, 0x44bfda), 0x44bfe1);
            } else m.w16(list, id, 0x44bfeb);
            m.w16(list + 2, id, 0x44bff2);
        }
        return 0;
    });
}

Passage add_event(Memory& memory, std::uint16_t t, std::uint16_t delay, std::uint8_t kind, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t count = memory.u32(kEventCount, 0x426f02);
        if (count == 0x2ee) return report(1, 0x80000449) ? 1 : 0;  // 0x426f10
        const std::uint32_t k = count + 1;
        memory.w32(kEventCount, k, 0x426f2a);
        const std::uint32_t entry = kEvents + 9 * k;
        memory.w16(entry, t, 0x426f3e);
        memory.w16(entry + 3, delay, 0x426f41);
        memory.w16(entry + 5, delay, 0x426f45);
        memory.w8(entry + 7, kind, 0x426f4c);
        return 0;
    });
}

// 0x4271dc, AX thing, DL kind, 255 matches all kinds, plain RET.
// Unlike 0x427864 this compares the entire thing word without an alias.
Passage cancel_events(Memory& m, std::uint16_t id, std::uint8_t kind, unsigned* last_removed) {
    return guarded([&]() -> std::uint32_t {
        for (unsigned i = 1; i <= m.u32(kEventCount, 0x427266);) {
            const auto e = kEvents + 9 * i;
            const auto event = m.u8(e + 7, 0x4271fd);
            if (m.u16(e, 0x4271f4) != id || (event != kind && kind != 255)) {
                ++i;
                continue;
            }
            if (event <= 1) {
                const auto flags = thing(id) + 20;
                m.w32(flags, m.u32(flags, 0x42724e) & ~(1u << event), 0x427256);
            }
            if (last_removed) *last_removed = i;  // EDX at 0x42725d before compaction
            erase_event(m, i);
        }
        return 0;
    });
}

// 0x4278d0, AX id, plain RET. Compare both IDs but use the raw
// event ID (including bit 11) to address the pending flags.
Passage cancel_spell_events(Memory& m, std::uint16_t id) {
    return guarded([&]() -> std::uint32_t {
        for (unsigned i = 1; i <= m.u32(kEventCount, 0x427958);) {
            const auto e = kEvents + 9 * i;
            const auto raw = m.u16(e, 0x4278e3);
            if (raw != id && raw != id + 2048) {
                ++i;
                continue;
            }
            const auto event = m.u8(e + 7, 0x42790b);
            if (event <= 1) {
                const auto flags = thing(raw) + 20;
                m.w32(flags, m.u32(flags, 0x427942) & ~(1u << event), 0x42794a);
            }
            erase_event(m, i);
        }
        return 0;
    });
}

// 0x427280, AX thing, DX previous state, plain RET. The event kind
// also indexes the pending bit in the dword at Thing +20.
Passage cancel_action_event(Memory& m, std::uint16_t id, std::uint16_t state) {
    std::uint8_t kind;
    if (state >= 29 && state <= 48) kind = 14;
    else if (state >= 70 && state <= 80) kind = 29;
    else if (state == 19) kind = 11;
    else if (state >= 20 && state <= 24) kind = 13;
    else if (state >= 25 && state <= 28) kind = 12;
    else if (state == 49) kind = 20;
    else if (state == 95) kind = 19;
    else if (state == 7 || state == 8) kind = state - 5;
    else if (state >= 11 && state <= 16) kind = 5;
    else return {};
    const auto result = cancel_events(m, id, kind);
    if (result.unported) return result;
    return guarded([&]() -> std::uint32_t {
        const auto address = thing(id) + 20 + kind / 8;
        m.w8(address, m.u8(address, 0x427280) & ~(1u << (kind % 8)), 0x427280);
        return 0;
    });
}

// 0x4276d4, AX id, EDX enables aliases, plain RET.
Passage remove_unit_events(Memory& m, unsigned id, bool aliases) {
    return guarded([&]() -> std::uint32_t {
        for (unsigned i = 1; i <= m.u32(kEventCount, 0x42784f);) {
            const auto e = kEvents + 9 * i;
            const auto raw = m.u16(e, 0x4276d4);
            // 0x45a1e2 passes EDX 1. The remainder at 0x42770a is
            // still in AX at 0x427773, including for high contact ids.
            const auto index = aliases ? raw & 2047u : raw;
            if (index != id) {
                // 0x427767 skips high contact ids when EDX was zero.
                if (index >= 2048) {
                    ++i;
                    continue;
                }
                const auto t = thing(index);
                const auto kind = m.u8(t + 1, 0x427779);
                const bool targets_id =
                    (kind == 2 && m.u16(kUnits + 120 * m.u16(t + 2, 0x427799) + 2, 0x4277a3) == id) ||
                    (kind == 3 && m.u16(0x4e9802 + 40 * m.u16(t + 2, 0x4277f4), 0x4277fe) == id);
                if (!targets_id) {
                    ++i;
                    continue;
                }
            }
            // 0x427735, 0x4277c8 and 0x42781b reload the unmasked word.
            const auto event = m.u8(e + 7, 0x42771d);
            if (event <= 1) {
                const auto flags = thing(raw) + 20;
                m.w32(flags, m.u32(flags, 0x4277e6) & ~(1u << event), 0x4277ee);
            }
            erase_event(m, i);
        }
        return 0;
    });
}

// 0x426f58, called before walking the active thing list.
Passage tick_events(Memory& m) {
    return guarded([&]() -> std::uint32_t {
        m.w32(0x5440f0, 0, 0x426f6b);
        for (int i = 1; i <= static_cast<std::int32_t>(m.u32(kEventCount, 0x426f65)); ++i) {
            const auto entry = kEvents + 9 * i;
            const auto t = thing(m.u16(entry, 0x426f83) % 0x800);
            const auto delay = m.u16(entry + 3, 0x426fa6);
            const auto kind = m.u8(entry + 7, 0x426fdd);
            if (!m.u32(0x5440f0, 0x426f96) && delay &&
                m.u8(t + 24, 0x426fbc) == m.u8(0x4b342c, 0x426fc2) && m.u8(t + 1, 0x426fce) == 2) {
                if (kind >= 11 && kind <= 14) m.w32(0x5440f0, 1, 0x427050);
                if (kind == 5) {
                    const auto house = thing_at(m, 1, m.u8(t + 4, 0x427013), m.u8(t + 6, 0x42700d));
                    check(house);
                    const auto index = m.u16(thing(house.value) + 2, 0x42702b);
                    if (!m.u16(0x503f2a + 7 * index, 0x42703a)) m.w32(0x5440f0, 1, 0x427044);
                }
            }
            if (m.u8(t + 16, 0x42705e) & 4) continue;
            const auto left = static_cast<std::uint16_t>(delay - 1);
            m.w16(entry + 3, left, 0x427073);
            if (left) continue;
            m.w32(t + 20, m.u32(t + 20, 0x42708e) ^ (1u << (kind & 31)), 0x42708e);
            if (kind == 15) {
                m.w16(entry + 3, m.u8(0x4b2661, 0x455f20) ? 30 : 384, 0x4270a4);
                continue;
            }
            erase_event(m, i);
            --i;
        }
        return 0;
    });
}

Passage remove_release_events(Memory& memory, std::uint16_t thing) {
    try {
        constexpr std::uint32_t kQueue = 0x5425b8;
        std::uint32_t count = memory.u32(0x4b3ae4, 0x4270d9);
        for (std::uint16_t i = 1; static_cast<std::uint32_t>(i) <= count; ++i) {  // 0x427148: index compared as a word
            const std::uint32_t e = kQueue + 9u * i;
            if (static_cast<std::uint32_t>(memory.u16(e, 0x4270ee) % 0x800) != thing) continue;
            if (memory.u8(e + 7, 0x42710b) != 0xf) continue;
            if (i != count) {
                const std::uint32_t n = 9 * (count - i);  // 0x49a800: forward copy, the source is above
                for (std::uint32_t k = 0; k < n; ++k) memory.w8(e + k, memory.u8(e + 9 + k, 0x49a800), 0x49a800);
            }
            --count;
            --i;  // the same index again
        }
        memory.w32(0x4b3ae4, count, 0x427151);
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
