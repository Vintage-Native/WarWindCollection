#include "core/mission_startup.hpp"

#include "core/boarding.hpp"
#include "core/cars.hpp"
#include "core/carry_over.hpp"
#include "core/cell_chains.hpp"
#include "core/things.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kCars = 0x4e9800, kHouses = 0x503f28,
                        kUnitTypes = 0x4b3c38, kHouseTypes = 0x4b5e4c, kPlayers = 0x544122, kNetwork = 0x4b66ec, kMission = 0x4b66e8,
                        kLocalPlayer = 0x4b342c, kLocalSide = 0x4b342e, kSlots = 0x61a150, kOwnerRemap = 0x4b48c8;

// frame offsets (esp-relative in 0x447058)
constexpr std::int64_t kSeenThings = 0, kSeenUnits = 0x800, kSeenHouses = 0x900, kSeenCars = 0x9c8,
                       kSide = 0xa28, kTaken = 0xa60;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }
std::uint32_t player(std::uint32_t owner) { return kPlayers + (owner - 1) * 0x101; }  // owner 1..12

std::uint32_t value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

void fill(Memory& memory, std::uint32_t address, std::uint32_t size, std::uint32_t at) {
    for (std::uint32_t k = 0; k < size; ++k) memory.w8(address + k, 0, at);
}

}  // namespace

Passage kind_list_skips(const Memory& memory, std::uint16_t i) {
    try {
        const std::uint8_t sub = memory.u8(thing(i), 0x45192e);
        if (sub == 4 || sub == 2 || sub == 6 || sub == 8 || sub == 9) return {1, 0};
        return {(memory.u8(thing(i) + 0x10, 0x451959) & 0x80) ? 0u : 1u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage list_kinds(Memory& memory) {
    constexpr std::uint32_t kCount = 0x4b48c4, kKinds = 0x57f1b0;
    try {
        memory.w32(kCount, 0, 0x448fef);
        for (std::uint32_t i = 0; i < 0x800; ++i) {  // 0x448ffa
            if (i != 0 && static_cast<std::int32_t>(memory.u32(kCount, 0x449081)) >= 0xb) break;
            const std::uint32_t T = thing(i);
            if (memory.u8(T + 1, 0x448ffa) != 2) continue;
            if (memory.u8(kUnitTypes + memory.u8(T, 0x449009) * 0x20u, 0x449012) != 0xb) continue;
            if (value(kind_list_skips(memory, static_cast<std::uint16_t>(i))) != 0) continue;  // 0x449020
            const auto count = static_cast<std::int32_t>(memory.u32(kCount, 0x449029));
            bool found = false;
            for (std::int32_t k = 0; k < count; ++k)  // 0x449043
                if (memory.u8(T, 0x44903d) == memory.u32(kKinds + 4u * static_cast<std::uint32_t>(k), 0x449043))
                    found = true;
            if (found) continue;
            const std::uint32_t sub = memory.u8(T, 0x44905d);
            const auto next = static_cast<std::uint32_t>(memory.u32(kCount, 0x449063) + 1);
            memory.w32(0x57f1ac + 4 * next, sub, 0x449069);
            memory.w32(kCount, next, 0x449070);
        }
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

void StartupFrame::w8(std::int64_t offset, std::uint8_t value, std::uint32_t at) {
    if (offset < 0 || offset >= static_cast<std::int64_t>(kSize)) throw Unmapped{at};
    bytes_[static_cast<std::size_t>(offset)] = value;
    known_[static_cast<std::size_t>(offset)] = true;
}

void StartupFrame::w32(std::int64_t offset, std::uint32_t value, std::uint32_t at) {
    for (int k = 0; k < 4; ++k) w8(offset + k, static_cast<std::uint8_t>(value >> 8 * k), at);
}

std::uint8_t StartupFrame::u8(std::int64_t offset, std::uint32_t at) const {
    if (offset < 0 || offset >= static_cast<std::int64_t>(kSize) || !known_[static_cast<std::size_t>(offset)])
        throw Unmapped{at};
    return bytes_[static_cast<std::size_t>(offset)];
}

std::uint32_t StartupFrame::u32(std::int64_t offset, std::uint32_t at) const {
    std::uint32_t v = 0;
    for (int k = 0; k < 4; ++k) v |= static_cast<std::uint32_t>(u8(offset + k, at)) << 8 * k;
    return v;
}

MissionStartup::MissionStartup(Memory& memory, std::span<std::uint8_t> maps, WatcomRand& rand,
                               std::function<void()> pump)
    : m_(memory), maps_(maps), rand_(rand), pump_(std::move(pump)) {}

void MissionStartup::phase_0_and_1() {
    for (int k = 0; k < 16; ++k) frame_.w8(kTaken + k, m_.u8(0x4445a0 + k, 0x447075), 0x447075);  // 0 bytes
    for (int k = 0; k < 0xff; ++k) frame_.w8(kSeenUnits + k, 0, 0x447087);
    for (int k = 0; k < 0x64; ++k) frame_.w8(kSeenCars + k, 0, 0x4470a3);
    for (int k = 0; k < 0xc8; ++k) frame_.w8(kSeenHouses + k, 0, 0x4470c1);
    for (int k = 0; k < 0x800; ++k) frame_.w8(kSeenThings + k, 0, 0x4470df);
    for (std::uint32_t k = 1; k <= 12; ++k) m_.w8(player(k) + 1, static_cast<std::uint8_t>(k), 0x447107);
    for (std::uint32_t u = 1; u < 0xff; ++u) {  // 0x44712a
        const std::uint16_t owner = m_.u16(kUnits + u * 0x78, 0x44712c);
        if (m_.u16(thing(owner) + 2, 0x447136) != u) fill(m_, kUnits + u * 0x78, 0x78, 0x447159);
    }
}

void MissionStartup::phase_2(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    const bool network = m_.u32(kNetwork, 0x44719b) == 1;
    if (network && m_.u8(T, 0x4471b1) == 3 && m_.u8(T + 1, 0x4471b7) == 2) {
        const std::uint16_t u = m_.u16(T + 2, 0x4471bd);
        if (u != 0 && u < 0xff) fill(m_, kUnits + u * 0x78u, 0x78, 0x4471e8);
        value(unlink(m_, maps_, i, m_.u8(T + 4, 0x447207), m_.u8(T + 6, 0x447204)));
        fill(m_, T, 0x7c, 0x447218);
        return;
    }
    const std::uint8_t owner = m_.u8(T + 0x18, 0x447226);
    if (owner < 0xd) m_.w8(T + 0x18, m_.u8(kOwnerRemap + 2u * owner, 0x447232), 0x447239);
    if (value(in_cell(m_, i, m_.u8(T + 4, 0x44724a), m_.u8(T + 6, 0x447247))) == 0) {  // 0x44724d
        const std::uint8_t type = m_.u8(T + 1, 0x44725a);
        if (type == 2) {
            const std::uint16_t u = m_.u16(T + 2, 0x447279);
            if (u != 0 && u < 0xff) fill(m_, kUnits + u * 0x78u, 0x78, 0x44729d);
            fill(m_, T, 0x7c, 0x4472ab);
            return;
        }
        if (type == 3) {
            const std::uint16_t c = m_.u16(T + 2, 0x4472b5);
            if (c != 0 && c < 0x64) fill(m_, kCars + c * 0x28u, 0x28, 0x4472d8);
            fill(m_, T, 0x7c, 0x4472e6);
            return;
        }
        if (type == 1) {
            const std::uint16_t h = m_.u16(T + 2, 0x4472f0);
            if (h != 0 && h < 0xc8) fill(m_, kHouses + h * 7u, 7, 0x447314);
            fill(m_, T, 0x7c, 0x447322);
            return;
        }
    }
    if (m_.u8(T + 1, 0x44732c) != 2) return;
    if (m_.u8(T, 0x447336) == 6) {  // a unit of subtype 6 becomes a car of subtype 5
        m_.w8(T + 1, 3, 0x44733c);
        m_.w8(T, 5, 0x447340);
        const auto car = static_cast<std::uint16_t>(value(free_car(m_)));  // 0x447346
        value(make_car(m_, maps_, rand_, i, car));                         // 0x447358
        frame_.w8(kSeenCars + m_.u16(T + 2, 0x44735f), 1, 0x447363);       // past 0x63: into side[]
        return;
    }
    const std::uint32_t U = kUnits + m_.u16(T + 2, 0x447372) * 0x78u;
    m_.w8(U + 0x53, 0, 0x44737b);
    const std::uint8_t unit_class = m_.u8(kUnitTypes + m_.u8(T, 0x447383) * 0x20u, 0x447389);
    if (unit_class != 1) return;
    const std::uint8_t o = m_.u8(T + 0x18, 0x447398);
    if (o < 1 || o > 8) return;
    m_.w16(player(o) + 0x70, i, 0x4473be);
    frame_.w32(kSide + 4 * o, value(race_of(m_, i)), 0x4473d4);  // 0x4473cc
    if (m_.u32(kNetwork, 0x4473db) == 1) {
        const std::uint8_t b = m_.u8(kSlots + (o - 1) * 0xeu + 9, 0x4473ef);
        if (b != 4) frame_.w32(kSide + 4 * o, b, 0x447401);
    }
    m_.w8(player(o), frame_.u8(kSide + 4 * o, 0x44741b), 0x447422);
    const auto side = static_cast<std::int32_t>(frame_.u32(kSide + 4 * o, 0x44742d));
    if (frame_.u32(kTaken + 4 * static_cast<std::int64_t>(side), 0x447434) != 0)
        m_.w8(player(o) + 0x72, m_.u8(player(o) + 0x72, 0x447445) | 0x20, 0x447445);
    frame_.w32(kTaken + 4 * static_cast<std::int64_t>(side), 1, 0x447458);
    const std::uint8_t local = m_.u8(kLocalPlayer, 0x447463);
    if (local != o) return;
    if (m_.u32(kNetwork, 0x447472) == 0 && m_.u32(kMission, 0x44747b) != 0)
        value(restore_unit(m_, 0xffffffffU, i, 1));  // 0x447498
    m_.w8(kLocalSide, frame_.u8(kSide + 4 * m_.u8(kLocalPlayer, 0x44749f), 0x4474a4), 0x4474ab);
    const auto clamp = [](std::int32_t v, std::int32_t high) { return v < 0 ? 0 : v >= high ? high : v; };
    const auto x = static_cast<std::int16_t>(m_.u16(T + 4, 0x4474b0));
    const auto y = static_cast<std::int16_t>(m_.u16(T + 6, 0x4474e1));
    const auto cx = static_cast<std::uint8_t>(clamp(x - 0xb, 0xaa));
    const auto cy = static_cast<std::uint8_t>(clamp(y - 0xa, 0xac));
    m_.w8(0x5440e5, cx, 0x4474dc);
    m_.w8(0x5440e4, cy, 0x447515);
    m_.w8(0x5440e3, static_cast<std::uint8_t>(m_.u8(0x5440e5, 0x44750f) / 2), 0x44752b);
    m_.w8(0x5440e2, static_cast<std::uint8_t>(m_.u8(0x5440e4, 0x447525) / 2), 0x447539);
}

void MissionStartup::zero_unit(std::uint32_t u, std::uint32_t at) { fill(m_, kUnits + u * 0x78u, 0x78, at); }

void MissionStartup::flag(std::uint32_t address, std::uint32_t bits, std::uint8_t op) {
    value(flag_op(m_, address, bits, op));
}

std::uint32_t MissionStartup::unit_of(std::uint32_t T, std::uint32_t at) const {
    return kUnits + m_.u16(T + 2, at) * 0x78u;
}

// 0x447681: a unit thing (type 2). Returns false when the thing was deleted (0x4485ea follows).
bool MissionStartup::phase_3_unit(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    std::uint32_t type = kUnitTypes + m_.u8(T, 0x447683) * 0x20u;  // ESI
    const std::uint32_t U = unit_of(T, 0x447692);                   // EDI
    bool init = true;                                                // ECX
    if (m_.u16(T + 2, 0x4476a0) >= 0xff) {
        value(unlink(m_, maps_, i, m_.u8(T + 4, 0x4476c5), m_.u8(T + 6, 0x4476c2)));  // 0x4476ca
        fill(m_, T, 0x7c, 0x4476d6);
        return false;
    }
    if (m_.u32(kNetwork, 0x4476e4) != 1) {
        const std::uint8_t sub = m_.u8(T, 0x4476ec);
        if (sub >= 0x34 && sub < 0x43) {
            frame_.w32(0xa7c, i, 0x447703);
            if (value(scripted(m_, i)) != 0) {  // 0x44770a
                value(unlink(m_, maps_, static_cast<std::uint16_t>(frame_.u32(0xa7c, 0x447713)),
                             m_.u8(T + 4, 0x447721), m_.u8(T + 6, 0x44771e)));  // 0x447729
                fill(m_, U, 0x78, 0x447735);
                fill(m_, T, 0x7c, 0x44774c);
                return false;
            }
        }
    }
    m_.w8(T + 8, m_.u8(type + 0x11, 0x44775a), 0x447761);
    m_.w8(T + 9, 0, 0x44775d);
    m_.w32(T + 0xa, m_.u32(type + 0x13, 0x447764), 0x447767);
    if (m_.u8(U + 0x53, 0x44776a) == 0) {
        m_.w32(T + 0x10, 0, 0x447781);
        flag(frame_.u32(0xa88, 0x44777a), 0x80, 1);  // 0x447788
        m_.w32(T + 0x14, 0, 0x44778d);
        m_.w16(T + 0x19, 0, 0x447794);
    }
    const auto flags = [&](std::uint32_t at) { return unit_of(thing(i), at) + 0x23; };
    if (m_.u8(T, 0x44779a) == 0) {
        flag(flags(0x4477a9), 0x200, 2);
        flag(flags(0x4477d3), 0x100, 1);
    }
    if (m_.u8(T, 0x4477f4) == 3) {
        flag(flags(0x447803), 0x40000, 1);
        flag(flags(0x44782d), 0x100, 1);
    }
    if (m_.u8(T, 0x44784e) == 4) {
        flag(frame_.u32(0xa88, 0x44785e), 0x20, 1);
        flag(flags(0x447873), 0x200, 2);
        flag(flags(0x44789d), 0x100, 2);
    }
    const std::uint8_t sub89 = m_.u8(T, 0x4478be);
    if (sub89 == 8 || sub89 == 9) {
        const auto x = m_.u16(T + 4, 0x4478cb);
        m_.w8(T + 1, 8, 0x4478d1);
        const auto y = m_.u16(T + 6, 0x4478d5);
        m_.w8(T + 8, 0, 0x4478d9);
        m_.w16(T + 0x19, static_cast<std::uint16_t>(x * 0xc0 + y), 0x4478e6);
        flag(flags(0x4478ec), 0x40000, 1);
        const std::int32_t r = rand_.next();  // 0x44790d
        const auto delay = static_cast<std::uint16_t>((r % 10 + 1) * 0xa0);
        value(add_event(m_, i, delay, 8, [](int, std::uint32_t) -> bool { throw Unmapped{0x41051c}; }));  // 0x44793a
    }
    if (m_.u8(T, 0x44793f) == 5) {
        m_.w16(T + 0x35, m_.u16(0x4b4800, 0x447945), 0x44794b);
        m_.w16(0x4b4800, static_cast<std::uint16_t>(frame_.u32(0xa78, 0x44794f)), 0x447956);
    }
    if (m_.u32(kNetwork, 0x44795c) == 1) {
        const std::uint8_t o = m_.u8(T + 0x18, 0x447969);
        if (o >= 1 && o <= 8) {
            if (m_.u8(kSlots + (o - 1) * 0xeu, 0x447987) == 2) {
                value(unlink(m_, maps_, i, m_.u8(T + 4, 0x4479a1), m_.u8(T + 6, 0x44799e)));  // 0x4479a4
                zero_unit(m_.u16(T + 2, 0x4479ab), 0x4479c5);
                fill(m_, T, 0x7c, 0x4479dc);
                return false;
            }
            const std::uint8_t cls = m_.u8(kUnitTypes + m_.u8(T, 0x4479f3) * 0x20u, 0x4479fc);
            if (cls == 0xd) {
                m_.w8(T, static_cast<std::uint8_t>(frame_.u8(kSide + 4 * o, 0x447a0d) + 0x43), 0x447a35);
                type = kUnitTypes + m_.u8(T, 0x447a3a) * 0x20u;
            } else if (cls != 0xb && cls != 0xc) {
                m_.w8(T, static_cast<std::uint8_t>(frame_.u8(kSide + 4 * o, 0x447a24) * 10 + 0xc + cls - 1), 0x447a35);
                type = kUnitTypes + m_.u8(T, 0x447a3a) * 0x20u;
            }
            m_.w8(T + 8, m_.u8(type + 0x11, 0x447a47), 0x447a4a);
            m_.w32(T + 0xa, m_.u32(type + 0x13, 0x447a4d), 0x447a50);
        }
    }
    const std::uint8_t o = m_.u8(T + 0x18, 0x447a53);
    if (o >= 1 && o <= 8) {
        const std::uint32_t P = player(o);
        const std::uint32_t count = P + 0x1f + m_.u8(T, 0x447a75);
        m_.w8(count, static_cast<std::uint8_t>(m_.u8(count, 0x447a78) + 1), 0x447a78);
        m_.w16(P + 0x6c, static_cast<std::uint16_t>(m_.u16(P + 0x6c, 0x447a8b) + 1), 0x447a95);
        const std::uint8_t cls = m_.u8(kUnitTypes + m_.u8(T, 0x447aaf) * 0x20u, 0x447ab8);
        m_.w16(P + 0x6e, static_cast<std::uint16_t>(m_.u16(P + 0x6e, 0x447abe) + 1), 0x447abe);
        if ((m_.u8(P + 0x72, 0x447ad1) & 0x20) && cls != 0xb && cls != 0xc && cls != 0xd)
            m_.w32(T + 0xa, m_.u32(type + 0x13, 0x447af0) + 0x2a, 0x447af6);
    }
    if (m_.u8(T, 0x447af9) == 2) m_.w8(unit_of(T, 0x447b08) + 0x14, 0, 0x447b14);
    for (const std::uint32_t at : {0x447b1au, 0x447b64u}) {  // subtypes 10 and 7
        if (m_.u8(T, at) != (at == 0x447b1a ? 0xa : 7)) continue;
        flag(flags(at + 0xf), 0x10000, 1);
        m_.w8(unit_of(T, at + 0x39) + 0x14, 3, at + 0x43);
    }
    if (m_.u32(kNetwork, 0x447bae) == 0) {
        if (m_.u8(U + 0x53, 0x447bb7) != 0) init = false;
        if (m_.u32(kMission, 0x447bbf) != 0 && m_.u8(type, 0x447bc8) == 1 &&
            m_.u8(kLocalPlayer, 0x447bcd) == m_.u8(T + 0x18, 0x447bd3))
            init = false;
    }
    if (m_.u32(kNetwork, 0x447bda) == 1 && m_.u8(T, 0x447be3) == 0x42) m_.w8(T, 0x34, 0x447be9);
    if (init) {
        m_.w16(U + 2, 0, 0x447bf5);
        m_.w32(U + 4, 0, 0x447bfb);
        m_.w32(U + 8, 0, 0x447c02);
        m_.w16(U + 0xc, 0, 0x447c09);
        m_.w16(U + 0xe, 0, 0x447c16);
        m_.w16(U, static_cast<std::uint16_t>(frame_.u32(0xa78, 0x447c0f)), 0x447c1c);
        m_.w16(U + 0x10, m_.u8(T, 0x447c1f) == 0x42 ? 6 : m_.u16(type + 1, 0x447c2d), 0x447c25);
        m_.w8(U + 0x12, m_.u8(type + 0x12, 0x447c35), 0x447c38);
        m_.w8(U + 0x13, m_.u8(type + 0xa, 0x447c3b), 0x447c3e);
        const std::int32_t r = rand_.next();  // 0x447c41
        m_.w8(U + 0x15, 0, 0x447c52);
        m_.w16(U + 0x16, 0, 0x447c56);
        m_.w16(U + 0x18, 0, 0x447c5c);
        m_.w8(U + 0x1a, 0, 0x447c62);
        m_.w8(U + 0x14, static_cast<std::uint8_t>(r % 8), 0x447c66);
        m_.w8(U + 0x1b, m_.u8(type + 0x10, 0x447c69), 0x447c6c);
        m_.w8(U + 0x1c, m_.u8(type + 0xf, 0x447c6f), 0x447c72);
        m_.w8(U + 0x1d, m_.u8(type + 3, 0x447c75), 0x447c78);
    }
    m_.w16(U + 0xe, 0xc0, 0x447c7b);
    m_.w16(U + 0xc, 0xc0, 0x447c81);
    if (!init) return true;
    const auto bump = [&](std::uint32_t field, int by, std::uint32_t at) {
        m_.w8(U + field, static_cast<std::uint8_t>(m_.u8(U + field, at) + by), at);
    };
    const auto lower_1d = [&](std::uint32_t at) {  // max(U.+0x1d - 2, 0)
        const std::int32_t v = m_.u8(U + 0x1d, at) - 2;
        return static_cast<std::uint8_t>(v > 0 ? v : 0);
    };
    const std::uint8_t sub = m_.u8(T, 0x447c8f);
    if (sub >= 0x43 && sub <= 0x46) {
        m_.w8(U + 0x23, m_.u8(U + 0x23, 0x447c9c) | 0x1f, 0x447caa);
        bump(0x1a, 1, 0x447c9f);
        bump(0x1b, 1, 0x447ca2);
        bump(0x1e, 1, 0x447cb5);
        bump(0x1c, 4, 0x447cb8);
    }
    if (m_.u8(type, 0x447cc6) == 0xc && m_.u8(type + 0x12, 0x447ccb) > 0) m_.w8(U + 0x27, 0xff, 0x447cd1);
    m_.w8(U + 0x1e, m_.u8(T, 0x447cd5) == 0x42 ? 0 : m_.u8(type + 0xe, 0x447ce1), 0x447cdb);
    const std::uint8_t cls = m_.u8(type, 0x447ce7);
    if (cls == 3 || cls == 6 || cls == 8 || cls == 0xa) {
        for (int k = 0; k < 3; ++k) {  // 0x447d03
            const auto bit = static_cast<std::uint16_t>(1u << (rand_.next() % 5));
            const std::uint32_t have = m_.u32(U + 0x23, 0x447d22);
            if (have & bit) continue;
            m_.w32(U + 0x23, have | bit, 0x447d2f);
            if (bit == 1) bump(0x1a, 1, 0x447d5a);
            else if (bit == 2) bump(0x1e, 1, 0x447d5f);
            else if (bit == 4) bump(0x1c, 4, 0x447d64);
            else if (bit == 8) {
                bump(0x1b, 1, 0x447d6c);
                m_.w8(U + 0x1d, lower_1d(0x447d6f), 0x447d80);
            } else if (bit == 0x10) bump(0x1d, 2, 0x447d85);
        }
    } else if (cls == 0xd) {
        m_.w8(U + 0x23, m_.u8(U + 0x23, 0x447d99) | 0x1f, 0x447da7);
        bump(0x1a, 1, 0x447d9c);
        bump(0x1c, 4, 0x447d9f);
        bump(0x1e, 1, 0x447db3);
        bump(0x1b, 1, 0x447db6);
        m_.w8(U + 0x1d, static_cast<std::uint8_t>(lower_1d(0x447dbf) + 2), 0x447dd9);
    }
    if (m_.u8(type, 0x447ddc) == 0xa) {
        for (int k = 0; k < 2; ++k) {  // 0x447dec
            const auto race = static_cast<std::uint32_t>(value(race_of(m_, i)));  // 0x447df6
            if (race <= 3) {
                const std::int32_t n = race == 1 ? 4 : race == 2 ? 6 : 5;  // 0x447010
                const std::int32_t r = rand_.next();
                const auto bit = static_cast<std::uint16_t>(1u << (r % n));
                frame_.w8(0xa8c, static_cast<std::uint8_t>(bit), 0x447e3b);
                frame_.w8(0xa8d, static_cast<std::uint8_t>(bit >> 8), 0x447e3b);
            }
            m_.w8(U + 0x27, m_.u8(U + 0x27, 0x447e4a) | frame_.u8(0xa8c, 0x447e43), 0x447e50);
        }
    }
    return true;
}

// 0x447e85: a house thing (type 1). Returns false when deleted.
bool MissionStartup::phase_3_house(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    std::uint32_t type = kHouseTypes + m_.u8(T, 0x447e87) * 0x18u;
    const std::uint32_t H = kHouses + m_.u16(T + 2, 0x447e8f) * 7u;
    if (m_.u32(kNetwork, 0x447e9b) == 1) {
        const std::uint8_t o = m_.u8(T + 0x18, 0x447eb2);
        if (o >= 1 && o <= 8) {
            if (m_.u8(kSlots + (o - 1) * 0xeu, 0x447ecf) == 2) {
                value(unlink_house(m_, maps_, i));  // 0x447ee9
                fill(m_, kHouses + m_.u16(T + 2, 0x447eee) * 7u, 7, 0x447f03);
                fill(m_, T, 0x7c, 0x447f1a);
                return false;
            }
            m_.w8(T, static_cast<std::uint8_t>(frame_.u8(kSide + 4 * o, 0x447f2c) * 6 + m_.u8(type, 0x447f37)),
                  0x447f3b);
            type = kHouseTypes + m_.u8(T, 0x447f40) * 0x18u;
        }
    }
    m_.w8(T + 9, 0, 0x447f4d);
    const std::uint32_t look = m_.u32(type + 0xa, 0x447f51);
    m_.w32(T + 0x10, 0, 0x447f54);
    m_.w32(T + 0x14, 0, 0x447f5b);
    m_.w16(T + 0x19, 0, 0x447f62);
    m_.w32(T + 0xa, look, 0x447f68);
    m_.w16(H, static_cast<std::uint16_t>(frame_.u32(0xa78, 0x447f6b)), 0x447f72);
    m_.w16(H + 2, m_.u16(type + 1, 0x447f75), 0x447f79);
    const std::uint8_t o = m_.u8(T + 0x18, 0x447f7d);
    if (o >= 1 && o <= 8) {
        const std::uint32_t P = player(o);
        const std::uint8_t kind = m_.u8(type, 0x447f97);
        m_.w8(P + 0x12 + kind, static_cast<std::uint8_t>(m_.u8(P + 0x12 + kind, 0x447f99) + 1), 0x447f99);
        m_.w16(P + 0xbf, static_cast<std::uint16_t>(m_.u16(P + 0xbf, 0x447fac) + 1), 0x447fac);
        m_.w16(P + 0xc1, static_cast<std::uint16_t>(m_.u16(P + 0xc1, 0x447fbf) + 1), 0x447fbf);
        if (m_.u8(type, 0x447fc6) != 6 && (m_.u8(P + 0x72, 0x447fd7) & 0x20))
            m_.w32(T + 0xa, m_.u32(type + 0xa, 0x447fe0) + 0x1c, 0x447fe6);
    }
    frame_.w8(kSeenHouses + m_.u16(T + 2, 0x447feb), 1, 0x447fef);
    return true;
}

// 0x448024: type 6.
void MissionStartup::phase_3_type6(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    m_.w8(T + 9, 0, 0x448024);
    m_.w32(T + 0xa, 0x800100e2, 0x448028);
    m_.w32(T + 0x10, 0, 0x44802f);
    m_.w32(T + 0x14, 0, 0x448036);
    const std::uint8_t kind = m_.u8(T + 8, 0x44803d);
    m_.w8(T + 0x18, 0, 0x448040);
    m_.w8(T, static_cast<std::uint8_t>(kind + 3), 0x448046);
    const std::uint8_t again = m_.u8(T + 8, 0x448049);
    m_.w16(T + 0x19, 0, 0x44804c);
    if (again == 0) m_.w16(T + 0x19, static_cast<std::uint16_t>(rand_.next() % 200 + 100), 0x448084);
    else if (again == 2) m_.w16(T + 0x19, static_cast<std::uint16_t>(rand_.next() % 2 + 1), 0x448084);
    if (m_.u8(T, 0x448088) != 8) return;
    const auto mission_level = [&](std::uint32_t at) {  // dword 0x4b2774[P[1].+0][mission]
        return m_.u32(0x4b2774 + m_.u8(kPlayers, at) * 0x2cu + 4 * m_.u32(kMission, at + 9), at + 0xf);
    };
    bool grow = true;
    if (mission_level(0x448094) == 0xb && m_.u16(T + 4, 0x4480b4) == 0x17 && m_.u16(T + 6, 0x4480bb) == 0xb3)
        grow = false;
    if (mission_level(0x4480c7) == 0x38 && m_.u16(T + 4, 0x4480e0) == 1 && m_.u16(T + 6, 0x4480e7) == 0x49)
        grow = false;
    if (m_.u32(kNetwork, 0x4480f0) == 1 && m_.u8(0x612765, 0x4480f9) == 2) grow = false;
    if (grow) m_.w8(T, static_cast<std::uint8_t>((rand_.next() % 100 > 0x32 ? 1 : 0) + 0xc), 0x448125);
}

// 0x4481b1: type 8 gets a unit record.
void MissionStartup::phase_3_type8(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    m_.w16(T + 2, static_cast<std::uint16_t>(value(free_unit(m_))), 0x4481b6);  // 0x4481b1
    const std::uint32_t U = unit_of(T, 0x4481bc);
    m_.w8(T + 9, 0, 0x4481c3);
    m_.w32(T + 0x10, 0x80, 0x4481c7);
    m_.w32(T + 0x14, 0, 0x4481ce);
    m_.w16(T + 0x19, 0, 0x4481d5);
    const std::uint8_t sub = m_.u8(T, 0x4481db);
    if (sub <= 1) {
        m_.w32(T + 0xa, sub == 0 ? 0x8001006a : 0x8001006b, 0x4481ee);
        m_.w16(U + 0x10, 0x50, 0x4481fe);
    }
    m_.w16(U + 2, 0, 0x448204);
    m_.w32(U + 4, 0, 0x44820a);
    m_.w32(U + 8, 0, 0x448211);
    m_.w16(U + 0xc, 0, 0x448218);
    m_.w16(U + 0xe, 0, 0x44821e);
    m_.w8(U + 0x15, 0, 0x448224);
    m_.w8(U + 0x1c, 8, 0x448228);
    m_.w8(U + 0x1d, 0xb, 0x44822c);
    m_.w16(U + 0x16, 0, 0x448230);
    m_.w16(U + 0x18, 0, 0x44823d);
    m_.w16(U, static_cast<std::uint16_t>(frame_.u32(0xa78, 0x448236)), 0x448243);
}

// Appends thing i to the list whose head and tail words are at `head`, `head + 2`; the previous tail's
// `next` field and i's `back` field are thing offsets.
void MissionStartup::append(std::uint32_t head, std::uint16_t i, std::uint32_t next, std::uint32_t back,
                            std::uint32_t at) {
    if (m_.u16(head, at) != 0) {
        const std::uint16_t tail = m_.u16(head + 2, at + 0xa);
        m_.w16(thing(tail) + next, i, at + 0x1a);
        m_.w16(thing(i) + back, m_.u16(head + 2, at + 0x33), at + 0x3a);
    } else {
        m_.w16(head, i, at + 0x40);
    }
    m_.w16(head + 2, i, at + 0x4e);
}

void MissionStartup::phase_3(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    const std::uint8_t owner = m_.u8(T + 0x18, 0x4475ca);
    if (owner >= 0x5a && owner <= 0x64) {
        value(unlink(m_, maps_, i, m_.u8(T + 4, 0x4475e8), m_.u8(T + 6, 0x4475e5)));  // 0x4475eb
        const std::uint16_t u = m_.u16(T + 2, 0x4475f0);
        if (u < 0xff) zero_unit(u, 0x447616);
        fill(m_, T, 0x7c, 0x44762d);
        return;
    }
    m_.w16(T + 0x4d, 0, 0x44763b);
    m_.w16(T + 0x4b, 0, 0x447641);
    for (const std::uint32_t f : {0x41u, 0x3du, 0x39u}) m_.w16(T + f, 0, 0x44764b);
    for (const std::uint32_t f : {0x3fu, 0x3bu, 0x37u}) m_.w16(T + f, 0, 0x44765b);
    const std::uint8_t type = m_.u8(T + 1, 0x447667);
    bool linked = true;  // false: deleted, straight to 0x4485ea
    bool seen_unit = false;
    switch (type) {  // 0x446ff0
    case 1: linked = phase_3_house(i); break;
    case 2: linked = seen_unit = phase_3_unit(i); break;
    case 3:
        value(make_car(m_, maps_, rand_, i, m_.u16(T + 2, 0x447e69)));  // 0x447e6d
        frame_.w8(kSeenCars + m_.u16(T + 2, 0x447e74), 1, 0x447e78);
        break;
    case 4:
        m_.w8(T + 9, 0, 0x447ffc);
        m_.w32(T + 0xa, 0x800100af, 0x448000);
        m_.w32(T + 0x10, 0, 0x448007);
        m_.w32(T + 0x14, 0, 0x44800e);
        m_.w8(T + 0x18, 0, 0x448015);
        m_.w16(T + 0x19, 0x32, 0x448019);
        break;
    case 5: {
        m_.w8(T + 9, 0, 0x44812d);
        m_.w32(T + 0x10, 0, 0x448131);
        m_.w32(T + 0x14, 0, 0x448138);
        const std::uint8_t sub = m_.u8(T, 0x44813f);
        m_.w16(T + 0x19, 0, 0x448142);
        static constexpr std::uint32_t looks[6] = {0x800100b5, 0x800100b7, 0x800100b6,
                                                   0x80010108, 0x80010109, 0x800100b1};  // 0x447020
        if (sub <= 5) {
            m_.w32(T + 0xa, looks[sub], 0x44815d);
            if (sub == 1 || sub == 2) m_.w16(T + 0x19, 0x3c, 0x448170);
        }
        break;
    }
    case 6: phase_3_type6(i); break;
    case 8:
        phase_3_type8(i);
        seen_unit = true;
        break;
    default: break;  // 7, and 0 or past 8 (0x44766e)
    }
    if (!linked) return;
    if (seen_unit) frame_.w8(kSeenUnits + m_.u16(T + 2, 0x448248), 1, 0x44824c);  // 0x448246
    if (m_.u8(T + 1, 0x448254) != 0) {
        frame_.w8(kSeenThings + static_cast<std::int64_t>(frame_.u32(0xa78, 0x44825e)), 1, 0x448265);
        if (m_.u16(0x4b26d0, 0x448269) == 0) {
            m_.w16(0x4b26d0, i, 0x44827a);
        } else {
            const std::uint32_t prev = frame_.u32(0xa70, 0x448289);
            m_.w16(kThings + prev * 0x7c + 0x4d, i, 0x448298);
            m_.w16(T + 0x4b, static_cast<std::uint16_t>(frame_.u32(0xa70, 0x44829f)), 0x4482a6);
            m_.w16(T + 0x4d, 0, 0x4482b1);
        }
        frame_.w32(0xa70, i, 0x4482b7);
        bool mark = true;
        if (m_.u32(kNetwork, 0x4482be) == 1) {
            const std::uint8_t o = m_.u8(T + 0x18, 0x4482cc);
            if (o == m_.u8(kLocalPlayer, 0x4482cf)) mark = true;
            else if (o < 1 || o > 8) mark = m_.u32(0x61254c, 0x4482ea) != 0;
            else mark = m_.u8(kSlots + (o - 1) * 0xeu, 0x44830c) == 1 && m_.u32(0x61254c, 0x448315) != 0;
        }
        if (mark) flag(T + 0x10, 0x80000000, 1);  // 0x448331
    }
    const std::uint8_t o = m_.u8(T + 0x18, 0x448336);
    if (o < 1 || o > 12) return;
    const std::uint32_t P = player(o);
    append(P + 0x77, i, 0x39, 0x37, 0x448356);
    switch (m_.u8(T + 1, 0x4483b7)) {
    case 2: {
        const std::uint8_t cls = m_.u8(kUnitTypes + m_.u8(T, 0x4483e3) * 0x20u, 0x4483ee);
        append(P + 0x83, i, 0x3d, 0x3b, 0x448400);
        append(P + 0x87 + 4u * cls, i, 0x41, 0x3f, 0x448476);
        break;
    }
    case 1: append(P + 0x7f, i, 0x3d, 0x3b, 0x448504); break;
    case 3: append(P + 0x7b, i, 0x3d, 0x3b, 0x448589); break;
    default: break;
    }
}

Passage MissionStartup::phases_0_to_3() {
    const Passage first = phases_0_to_2();
    if (first.unported) return first;
    try {
        m_.w16(0x4b4800, 0, 0x447588);
        m_.w16(0x4b26d0, 0, 0x44758f);
        const auto locals = [&](std::uint32_t i, std::uint32_t at) {  // [esp+0xa78], +0xa80, +0xa88
            frame_.w32(0xa78, i, at);
            frame_.w32(0xa80, i * 0x7cu, at);
            frame_.w32(0xa88, thing(i) + 0x10, at);
        };
        locals(1, 0x447596);
        frame_.w32(0xa70, 0, 0x4475b2);
        for (std::uint32_t i = 1; i < 0x800; ++i) {  // 0x4475b9
            if (pump_) pump_();                        // 0x4475c5
            phase_3(static_cast<std::uint16_t>(i));
            locals(i + 1, 0x448614);                   // 0x4485ea
        }
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x448638: thing i (type 2) gets into a car on its cell, then its carried things are marked off the map.
void MissionStartup::phase_4(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    if (m_.u8(T + 1, 0x448638) != 2) return;
    if (m_.u8(kUnitTypes + m_.u8(T, 0x448647) * 0x20u, 0x448650) != 0xb) {
        const auto r = static_cast<std::uint16_t>(
            value(thing_at(m_, 3, m_.u8(T + 4, 0x44866c), m_.u8(T + 6, 0x448666))));  // 0x448672
        frame_.w32(0xa74, r, 0x44867c);
        if (r != 0 && value(board(m_, maps_, r, i)) != 0) {  // 0x4486a1
            const std::uint32_t R = thing(r);
            value(unlink(m_, maps_, i, m_.u8(T + 4, 0x4486ba), m_.u8(T + 6, 0x4486b4)));  // 0x4486c0
            flag(T + 0x10, 0x20, 1);                                                      // 0x4486d9
            const auto to = static_cast<std::int16_t>(m_.u8(T + 0x18, 0x4486e0) - 1);
            const auto from = static_cast<std::int16_t>(m_.u8(R + 0x18, 0x4486f4) - 1);
            value(change_owner(m_, r, from, to));  // 0x448700
            m_.w8(R + 0x18, m_.u8(T + 0x18, 0x448705), 0x44870b);
            const std::uint32_t count = player(m_.u8(T + 0x18, 0x448713)) + 0x19 + m_.u8(R, 0x448722);
            m_.w8(count, static_cast<std::uint8_t>(m_.u8(count, 0x448728) + 1), 0x448728);
            value(set_unit_state(m_, i, 0));                    // 0x448733
            flag(unit_of(T, 0x44873a) + 0x23, 0x1000, 2);        // 0x448756
            m_.w8(R + 8, 1, 0x44875b);
        }
    }
    const std::uint32_t U = unit_of(T, 0x448764);  // 0x448762
    if (const std::uint16_t a = m_.u16(U + 0x16, 0x44876e); a != 0) flag(thing(a) + 0x10, 0x20, 1);  // 0x448796
    if (const std::uint16_t b = m_.u16(U + 0x18, 0x4487a7); b != 0) flag(thing(b) + 0x10, 0x20, 1);  // 0x4487cf
}

// 0x44887d: thing i on the global list goes back into the cell chains, unless it is off the map.
void MissionStartup::phase_7(std::uint16_t i) {
    const std::uint32_t T = thing(i);
    if (m_.u8(T + 0x10, 0x448885) & 0x20) return;
    const std::uint8_t type = m_.u8(T + 1, 0x448892);
    const auto bytes = [&](std::uint32_t at) {  // 0x425210(i, x, y), byte coordinates
        value(link(m_, maps_, i, m_.u8(T + 4, at), m_.u8(T + 6, at)));
    };
    const auto two_by_two = [&](std::uint32_t at) {  // 0x43b77c(i, x, y): DL, BL of the words
        value(link_2x2(m_, maps_, i, static_cast<std::uint8_t>(m_.u16(T + 4, at)),
                       static_cast<std::uint8_t>(m_.u16(T + 6, at))));
    };
    switch (type) {  // 0x447038
    case 1: value(link_house(m_, maps_, i, m_.u16(T + 4, 0x4488bc), m_.u16(T + 6, 0x4488b5))); break;  // 0x4488cd
    case 2:
        if (m_.u8(T, 0x4488e1) == 2) two_by_two(0x448945);
        else bytes(0x448904);
        break;
    case 3:
    case 4: two_by_two(0x448945); break;
    case 5:
        if (m_.u8(T, 0x448938) == 5) two_by_two(0x448945);
        else bytes(0x448904);
        break;
    case 6:
    case 7:
    case 8: bytes(0x448931); break;
    default: break;  // 0 or past 8
    }
}

Passage MissionStartup::phases_0_to_7() {
    const Passage first = phases_0_to_3();
    if (first.unported) return first;
    try {
        for (std::uint32_t i = 1; i < 0x800; ++i) {  // 0x448638
            frame_.w32(0xa78, i, i == 1 ? 0x448631 : 0x4487df);
            phase_4(static_cast<std::uint16_t>(i));
        }
        frame_.w32(0xa78, 0x800, 0x4487df);
        for (std::uint32_t k = 0; k < 0x12000; k += 2)  // 0x4487f2: every thing-map word &= 0xf800
            m_.w16(0x4f1f28 + k, static_cast<std::uint16_t>(m_.u16(0x4f1f28 + k, 0x448801) & 0xf800), 0x448811);
        const auto walk = [&](std::uint32_t at, auto&& body) {  // the global list, from [0x4b26d0]
            std::uint32_t i = m_.u16(0x4b26d0, at);
            frame_.w32(0xa78, i, at + 6);
            while (i != 0) {
                body(static_cast<std::uint16_t>(i));
                i = m_.u16(thing(i) + 0x4d, at + 0x20);
                frame_.w32(0xa78, i, at + 0x2e);
            }
        };
        walk(0x44882d, [&](std::uint16_t i) { m_.w16(thing(i) + 0xe, 0, 0x448848); });  // phase 6
        walk(0x448868, [&](std::uint16_t i) { phase_7(i); });                          // phase 7
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage MissionStartup::phases_0_to_2() {
    try {
        phase_0_and_1();
        for (std::uint16_t i = 1; i < 0x800; ++i) {  // 0x447196
            if (pump_) pump_();                        // 0x4157a4
            phase_2(i);
        }
        if (m_.u32(kNetwork, 0x447569) != 1) value(place_carried(m_, maps_));  // 0x447572
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
