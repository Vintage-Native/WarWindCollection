#include "core/ai_block.hpp"

#include "core/carry_over.hpp"
#include "core/cell_chains.hpp"

#include <cstdlib>

#include "core/mission_start.hpp"
#include "core/region_map.hpp"
#include "core/things.hpp"
#include "core/walk_cost.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kQ = 0x5440f8;       // Q[k] = kQ + 0x101 (k - 1)
constexpr std::uint32_t kRecords = 0x587b4b;  // A[k][i] = kRecords + 0x7628 k + 11 i
constexpr std::uint32_t kRows = 0x4b7acc;     // ROW[i] = kRows + 16 i
constexpr std::uint32_t kThings = 0x5044a0;
constexpr std::uint32_t kUnits = 0x4ea7a0;

std::uint32_t q_of(std::uint32_t k) { return kQ + 0x101 * (k - 1); }
std::uint32_t thing_at(std::uint32_t t) { return kThings + 0x7c * t; }
// a signed word read as the original does: sar 16 of the dword two bytes lower
std::uint32_t sword(const Memory& m, std::uint32_t address, std::uint32_t at) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(m.u32(address - 2, at)) >> 16);
}
std::uint32_t unit_of(const Memory& m, std::uint32_t t, std::uint32_t at) {
    return kUnits + 0x78 * static_cast<std::uint32_t>(m.u16(thing_at(t) + 2, at));
}

std::uint32_t value_of(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

template <class F>
Passage guarded(F&& body) {
    try {
        return {body(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

std::uint32_t cost(const Memory& m, std::uint32_t a, std::uint32_t b, std::uint32_t s, std::uint32_t c1) {
    if (a == 0) {  // 0x478fd7
        if (b != 2) return 0;
        switch (c1 + 1) {  // 0x478ebc
        case 0: return sword(m, 0x4b61b6 + 2 * s, 0x478fea);
        case 1: case 4: return sword(m, 0x4b61ac + 2 * s, 0x478ff6);
        case 2: case 3: return sword(m, 0x4b61c0 + 2 * s, 0x479002);
        default: return 0;
        }
    }
    switch (b - 1) {  // 0x478e84
    case 0: return sword(m, 0x4b5e5a + 0x18 * c1, 0x478f58);
    case 1: {
        const std::uint32_t c = c1 + 1;
        if (c == 4 || c == 2 || c == 12) {
            const std::uint32_t type = m.u32(0x4b79f0 + 4 * c1 + 0x38 * s, 0x478f0b);
            return sword(m, 0x4b3c4f + (type << 5), 0x478f15);
        }
        return sword(m, 0x4b61fc + 10 * c1 + 2 * s, 0x478f2a);
    }
    case 2: return m.u16(0x4b480c + 28 * c1 + 2 * s, 0x478f40);
    case 3: return sword(m, 0x4b629c + 2 * s, 0x478fb5);
    case 4:
        switch (c1) {  // 0x478ea4
        case 0: return sword(m, 0x4b62a6 + 2 * s, 0x478f75);
        case 1: return sword(m, 0x4b62b0 + 2 * s, 0x478f81);
        case 2: return sword(m, 0x4b62ba + 2 * s, 0x478f8d);
        case 3: return sword(m, 0x4b62ce + 2 * s, 0x478f99);
        case 4: return sword(m, 0x4b62c4 + 2 * s, 0x478fa5);
        default: return 0;  // 5: xor eax, ebx with eax = ebx; above 5: 0
        }
    case 7: return sword(m, 0x4b62d8 + 10 * c1 + 2 * s, 0x478fcb);
    default: return 0;  // 5, 6: xor eax, ebx; others out of the table
    }
}

std::uint32_t requirements(const Memory& m, std::uint32_t q, std::uint32_t type, std::uint32_t ebx) {
    const std::uint32_t ut = 0x4b3c38 + (static_cast<std::uint32_t>(static_cast<std::uint16_t>(type)) << 5);
    const std::uint32_t need = m.u32(ut + 0x1c, 0x42b969);
    const std::uint16_t count = m.u8(ut + 0x19, 0x42b96f);
    const std::uint16_t granted = m.u16(ut + 0x1a, 0x42b977);
    const std::uint32_t base = 10u * m.u8(q + 0x2a, 0x42b984) + 0xc;
    const std::uint16_t t16 = static_cast<std::uint16_t>(type);
    if (m.u32(0x4b66ec, 0x42b98e) != 1 && (m.u8(q + 0x9c, 0x42b99c) & 4)) {
        const std::uint8_t side = m.u8(0x4b342e, 0x42b9a5);
        if (side == 0 && t16 == 0xe && m.u32(0x4b66e8, 0x42b9b4) == 1) return 0xffffffffu;
        if (m.u8(0x4b342e, 0x42b9c7) == 1 && t16 == 0x1f && m.u32(0x4b66e8, 0x42b9d6) == 2) return 0xffffffffu;
    }
    const std::uint8_t dl = static_cast<std::uint8_t>(need), dh = static_cast<std::uint8_t>(need >> 8);
    const std::uint32_t low[] = {0x2, 0x4, 0x10, 0x20, 0x40}, at_low[] = {0x3c, 0x3d, 0x3f, 0x40, 0x41};
    const std::uint32_t pc_low[] = {0x42b9ee, 0x42b9fc, 0x42ba0a, 0x42ba18, 0x42ba26};
    for (int n = 0; n < 5; ++n)
        if ((dl & low[n]) && m.u8(q + at_low[n], pc_low[n]) == 0) ebx |= low[n];
    const std::uint32_t with80 = ebx | 0x80;  // edi = ebx; or di, 0x80
    // the type counts: bit 0x80 of dl, then bits 1..0x40 of dh (bytes Q + base + 0x4a, 0x4b, 0x4d..0x52)
    const std::uint32_t at_high[] = {0x4b, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52};
    const std::uint32_t pc1[] = {0x42ba61, 0x42ba73, 0x42ba85, 0x42ba97, 0x42baa9, 0x42babb, 0x42bad1};
    const std::uint32_t pcn[] = {0x42bb24, 0x42bb4b, 0x42bb72, 0x42bba1, 0x42bbd6, 0x42bbfd, 0x42bc2b};
    const std::uint32_t pch[] = {0x42bb13, 0x42bb3a, 0x42bb61, 0x42bb88, 0x42bbbd, 0x42bbec, 0x42bc13};
    const auto bs = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(base)));
    if (count == 1) {
        if ((dl & 0x80) && m.u8(q + bs + 0x4a, 0x42ba4e) == 0) ebx = with80;
        for (int n = 0; n < 7; ++n)
            if ((dh & (1u << n)) && m.u8(q + bs + at_high[n], pc1[n]) == 0) ebx |= (1u << n) << 8;
    } else {
        const auto limit = [&](std::uint32_t pc) {
            return static_cast<std::int32_t>((m.u8(q + t16 + 0x49, pc) + 1u) * count);
        };
        if ((dl & 0x80) && static_cast<std::int32_t>(m.u8(q + bs + 0x4a, 0x42bafc)) < limit(0x42baeb)) ebx = with80;
        for (int n = 0; n < 7; ++n) {
            if (!(dh & (1u << n))) continue;
            const std::int32_t lim = limit(pch[n]);
            if (static_cast<std::int32_t>(m.u8(q + bs + at_high[n], pcn[n])) < lim) ebx |= (1u << n) << 8;
        }
    }
    const std::uint32_t mask = ~m.u32(q + 0x90, 0x42bc3e) & granted;
    return (mask << 16) | ebx;
}

std::uint32_t blocked(const Memory& m, std::uint32_t k, std::uint32_t type) {
    const std::uint32_t q = kQ + 0x101 * ((k & 0xffff) - 1);
    const auto t = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(type)));
    const std::uint32_t price = sword(m, 0x4b3c4f + (t << 5), 0x42bc7e);
    std::uint32_t ebx = price > m.u32(q + 0x2c, 0x42bc84) ? 1 : 0;  // unsigned
    const std::uint32_t esi = ebx | 8;
    const std::uint8_t side = m.u8(q + 0x2a, 0x42bc95);
    if (side <= 3) {
        const std::uint32_t pcs[] = {0x42bca6, 0x42bd50, 0x42bcd6, 0x42bd15};
        const auto supply = static_cast<std::int32_t>(sword(m, q + 0x98, 0x42bca0));
        const auto d = static_cast<std::int32_t>(sword(m, 0x4b47e4 + 2u * side, pcs[side]));
        if (d == 0) throw Unmapped{0x42bcb7};  // #DE: not reached with WW.EXE's table (4, 3, 4, 5)
        if (supply / d >= static_cast<std::int32_t>(m.u8(q + 0x3e, 0x42bcbb))) ebx = esi;
    }
    return requirements(m, q, type & 0xffff, ebx);
}

std::uint32_t engaged(const Memory& m, std::uint32_t thing) {
    const std::uint32_t t = thing & 0xffff;
    const std::uint32_t u = unit_of(m, t, 0x479473);
    const std::uint8_t state = m.u8(u + 0x15, 0x479481);
    const std::uint32_t owner = m.u8(thing_at(t) + 0x18, 0x47948d);
    if (state >= 0x19 && state <= 0x1c) return 1;
    if (state != 0x6d && m.u32(unit_of(m, t, 0x4794c0) + 0x61, 0x4794cf) != 0x13) return 0;
    for (std::uint32_t i = 0xb; i <= 0x11; ++i)
        if (m.u16(kRecords + 0x7628 * owner + 11 * i + 9, 0x479508) == t) return 1;
    return 0;
}

std::uint32_t worker(const Memory& m, std::uint32_t thing) {
    const std::uint32_t t = thing & 0xffff;
    const std::uint32_t T = thing_at(t);
    const std::uint8_t onmap = m.u8(T + 0x10, 0x479535);
    const std::uint32_t owner = m.u8(T + 0x18, 0x47953b);
    if (!(onmap & 0x80)) return 0;
    if (engaged(m, t)) return 0;
    const std::uint32_t u = unit_of(m, t, 0x479560);
    if (m.u8(u + 0x15, 0x479577) == 0x6d) return 0;
    if (m.u8(u + 0x26, 0x479587) & 2) return 0;
    const std::uint32_t order = m.u32(u + 0x61, 0x479597);
    if (order != 0 && order != 7 && order != 0x28) return 0;
    for (std::uint32_t i = 0; i < 0x27; ++i)
        if (m.u16(kRecords + 0x7628 * owner + 11 * i + 9, i ? 0x4795d8 : 0x4795ba) == t) return 0;
    return 1;
}

template <class Test>
std::uint32_t count_class2(const Memory& m, std::uint32_t k, Test test, std::uint32_t pc_head) {
    std::uint32_t n = 0;
    for (std::uint32_t x = m.u16(q_of(k) + 0xb9, pc_head); x != 0;) {
        const std::uint32_t T = thing_at(x);
        if (m.u8(T + 0x10, pc_head + 0x10) & 0x80) {
            const std::uint8_t state = m.u8(unit_of(m, x, pc_head + 0x19) + 0x15, pc_head + 0x28);
            if (state != 2 && state != 3 && test(x)) ++n;
        }
        x = m.u16(thing_at(x) + 0x41, pc_head + 0x57);
    }
    return n;
}

std::uint32_t off_map(const Memory& m, std::uint32_t k, std::uint32_t c) {
    std::uint32_t x = m.u16(q_of(k) + 0xb1 + 4 * c, 0x474ae3);
    while (x != 0 && (m.u8(thing_at(x) + 0x10, 0x474af5) & 0x80)) x = m.u16(thing_at(x) + 0x41, 0x474b00);
    return x;
}

std::uint32_t special(const Memory& m, std::uint32_t k, std::uint32_t edx) {
    const std::uint8_t side = m.u8(q_of(k) + 0x2a, 0x474b7d);
    constexpr std::uint32_t kClass[] = {6, 8, 3, 10};  // table 0x474b60
    if (side <= 3) edx = kClass[side];
    for (std::uint32_t x = m.u16(q_of(k) + 0xb1 + 4 * edx, 0x474bb7); x != 0;
         x = m.u16(thing_at(x) + 0x41, 0x474c07)) {
        const std::uint32_t u = unit_of(m, x, 0x474bc9);
        if ((m.u32(u + 0x23, 0x474bd9) & 0x1f) != 0x1f) continue;
        const std::uint8_t state = m.u8(u + 0x15, 0x474be7);
        if (state != 1 && state != 0x72) return x;
    }
    return 0;
}

std::uint32_t ready(const Memory& m, std::uint32_t thing, std::uint32_t q) {
    if (m.u32(0x4b66ec, 0x4513c1) != 1 && m.u32(0x4b66e8, 0x4513ca) == 0) return 0;
    if (m.u8(q + 0x40, 0x4513d7) == 0) return 0;
    const auto t = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(thing)));
    const std::uint32_t T = thing_at(t);
    if ((m.u32(kUnits + 0x78 * static_cast<std::uint32_t>(m.u16(T + 2, 0x4513f0)) + 0x23, 0x4513fe) & 0x1f) != 0x1f)
        return 0;
    if (m.u8(T, 0x451411) == 0x11 && (m.u8(q + 0x92, 0x45141a) & 1) && m.u8(q + 0x41, 0x451423)) return 1;
    if (m.u8(T, 0x45143c) == 0x1d && (m.u8(q + 0x91, 0x451446) & 0x40) && m.u8(q + 0x41, 0x45144f)) return 1;
    if (m.u8(T, 0x451468) == 0x22 && (m.u8(q + 0x91, 0x451472) & 0x40)) return 1;
    if (m.u8(T, 0x45148e) == 0x33 && (m.u8(q + 0x91, 0x451498) & 0x40) && m.u8(q + 0x3f, 0x4514a1)) return 1;
    return 0;
}

std::uint32_t done(const Memory& m, std::uint32_t j, std::uint32_t k) {
    const std::uint32_t q = q_of(k);
    const std::uint8_t side = m.u8(q + 0x2a, 0x478b13);
    const std::uint32_t base = 10u * side + 0xc;
    const auto set = [&](std::uint32_t address, std::uint32_t at) { return m.u8(address, at) != 0 ? 1u : 0u; };
    switch (j) {
    case 0: return set(q + 0x3c, 0x478ba4);
    case 1: return set(q + 0x3d, 0x478bb3);
    case 2: return set(q + 0x3e, 0x478bc2);
    case 3: return set(q + 0x3f, 0x478bd1);
    case 4: return set(q + 0x40, 0x478be0);
    case 5: return set(q + 0x41, 0x478bef);
    case 6: return set(q + base + 0x4a, 0x478bfe);
    case 7: return set(q + base + 0x4c, 0x478c0e);
    case 0xb: return set(q + base + 0x4b, 0x478c1e);
    case 0xc: return set(q + base + 0x4d, 0x478c2e);
    case 0xd: return set(q + base + 0x4e, 0x478c3e);
    case 0xe: return set(q + base + 0x4f, 0x478c4e);
    case 0xf: return set(q + base + 0x50, 0x478c5e);
    case 0x10: return set(q + base + 0x51, 0x478c6d);
    case 0x11: return set(q + base + 0x52, 0x478c7c);
    case 0x25: {
        if (side > 3) return 0;
        constexpr std::uint32_t kAt[] = {0x478ca0, 0x478cb2, 0x478cc4, 0x478cd6};  // table 0x478af0
        return set(q + 0x8c + side, kAt[side]);
    }
    default: return 0;
    }
}

std::uint32_t depth(const Memory& m, std::uint32_t j, std::uint32_t k) {
    if (done(m, j, k)) return 1;
    std::uint32_t sum = 1;
    const std::uint32_t matrix = 0x4b821c + 0x5f1u * m.u8(q_of(k) + 0x2a, 0x478d15) + 39 * j;
    for (std::uint32_t i = 0; i < 39; ++i) {
        const std::uint32_t a = kRecords + 0x7628 * k + 11 * i;
        if (m.u8(matrix + i, 0x478d3f) == 0 || m.u8(a, 0x478d47) != 0) continue;
        sum += m.u32(a + 1, 0x478d4f) + m.u32(a + 5, 0x478d55) + 1;
    }
    return sum;
}

std::uint32_t score(const Memory& m, std::uint32_t j, std::uint32_t k) {
    const std::uint32_t q = q_of(k);
    constexpr std::uint32_t kNone = 0xffffffffu;
    if (j == 2) {
        const std::uint8_t side = m.u8(q + 0x2a, 0x478d85);
        const auto d = static_cast<std::int32_t>(sword(m, 0x4b47e4 + 2u * side, 0x478d8e));
        const std::int32_t cap = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(m.u8(q + 0x3e, 0x478d95) - 1) * static_cast<std::uint32_t>(d));
        if (!(cap < static_cast<std::int32_t>(sword(m, q + 0x98, 0x478da2)))) return kNone;
    } else if (static_cast<std::int32_t>(j) >= 0 && static_cast<std::int32_t>(j) <= 5) {
        const std::uint32_t c = m.u32(kRows + 16 * j + 8, 0x478dcb);
        if (m.u8(q + c + 0x3c, 0x478dd1) != 0) return kNone;
    } else if (j == 0xb) {
        const std::uint32_t base = 10u * m.u8(q + 0x2a, 0x478df7) + 0xc;
        const auto n = static_cast<std::int32_t>(count_class2(m, k, [&](std::uint32_t x) { return worker(m, x); }, 0x4795ff));
        const std::uint32_t h = m.u8(q + base + 0x4b, 0x478e13);
        const auto r = static_cast<std::int32_t>(m.u8(0x4b3c91 + (base << 5), 0x478e26) * (h + 1));
        if (!(n > r) && static_cast<std::int32_t>(h) > 0 && n > 0 && n + static_cast<std::int32_t>(h) > 2) return kNone;
    }
    const std::uint32_t a = kRecords + 0x7628 * k + 11 * j;
    const std::uint32_t weights = m.u32(a + 1, 0x478e64) + m.u32(a + 5, 0x478e6a);
    return depth(m, j, k) + weights;
}

std::uint32_t pending(const Memory& m, std::uint32_t k) {
    std::uint32_t sum = 0;
    for (std::uint32_t i = 0; i < 39; ++i) {
        const std::uint32_t w = m.u16(kRecords + 0x7628 * k + 11 * i + 9, 0x479064);
        if (w == 0) continue;
        if (m.u8(unit_of(m, w, 0x479072) + 0x15, 0x479081) != 0x6d) continue;
        const std::uint32_t row = kRows + 16 * i;
        const std::uint32_t c = m.u32(row + 8, 0x47908d), b = m.u32(row + 4, 0x479093);
        const std::uint32_t side = m.u8(q_of(k) + 0x2a, 0x47909c);
        const std::uint32_t a = m.u32(row, 0x4790a2);
        sum += cost(m, a, b, side, c - 1);
    }
    return sum;
}

std::uint32_t health(const Memory& m, std::uint32_t house) {
    const std::uint32_t T = thing_at(house & 0xffff);
    const std::uint32_t H = 0x503f28 + 7u * m.u16(T + 2, 0x44c21c);
    const std::uint32_t half = m.u16(0x4b5e4d + 0x18u * m.u8(T, 0x44c233), 0x44c249) / 2u;
    const std::uint16_t hp = m.u16(H + 2, 0x44c25d);
    if (hp == 0) return 4;
    return hp <= half ? 2 : 0;
}

std::uint32_t at_work(const Memory& m, std::uint32_t thing) {
    const std::uint32_t T = thing_at(thing & 0xffff);
    const std::uint8_t kind = m.u8(T + 1, 0x42353a);
    if (kind < 1) return 0;
    const std::uint32_t count = m.u32(0x4b3ae4, 0x423548);
    std::uint8_t lo, hi;
    std::uint32_t pc[4];  // the entry word, T.+1, T.+2, U.+2, U.+0x15 reads of the scan
    std::uint32_t pc_word;
    if (kind == 1) {
        const std::uint32_t H = 0x503f28 + 7u * m.u16(T + 2, 0x423568);
        if (m.u16(H + 2, 0x42357e) != 0 || m.u16(H + 5, 0x42358c) != 0) return 0;
        lo = 0xb, hi = 0x10, pc_word = 0x4235ae;
        pc[0] = 0x4235c4, pc[1] = 0x4235cd, pc[2] = 0x4235dd, pc[3] = 0x4235e6;
    } else if (kind == 3) {
        if (m.u8(0x4e9815 + 0x28u * m.u16(T + 2, 0x423617), 0x42362d) != 0) return 0;
        lo = 0x46, hi = 0x48, pc_word = 0x423650;
        pc[0] = 0x423661, pc[1] = 0x42366a, pc[2] = 0x42367a, pc[3] = 0x423683;
    } else {
        return 0;
    }
    if (static_cast<std::int32_t>(m.u32(0x4b3ae4, kind == 1 ? 0x42359a : 0x42363b)) < 1) return 0;
    const std::uint32_t end = 9 * count;
    for (std::uint32_t e = 9; e <= end; e += 9) {  // signed compare of small values
        const std::uint32_t named = m.u16(0x5425b8 + e, pc_word) % 0x800;
        const std::uint32_t N = thing_at(named);
        if (m.u8(N + 1, pc[0]) != 2) continue;
        const std::uint32_t U = kUnits + 0x78u * m.u16(N + 2, pc[1]);
        if (m.u16(U + 2, pc[2]) != static_cast<std::uint16_t>(thing)) continue;
        const std::uint8_t state = m.u8(U + 0x15, pc[3]);
        if (state >= lo && state <= hi) return 1;
    }
    return 0;
}

std::uint8_t flags(const Memory& m, std::uint32_t a, std::uint32_t s, std::uint32_t x0, std::uint32_t y0) {
    constexpr std::uint8_t kNo = 0x80;
    const std::uint32_t ht = 0x4b5e4c + 0x18u * static_cast<std::uint16_t>(s);
    const std::int32_t xe = static_cast<std::int32_t>(x0 + m.u8(ht + 8, 0x47970e));
    if (clamp_cell(xe) != xe) return kNo;
    std::uint8_t cl = 0;
    const auto top = static_cast<std::int32_t>(y0 - 2);
    for (std::int16_t cx = static_cast<std::int16_t>(x0); cx < xe; ++cx) {
        const std::int32_t ye = static_cast<std::int32_t>(y0 + m.u8(ht + 7, 0x479762) + 2);
        if (clamp_cell(ye) != ye) return kNo;
        if (cx < 0 || cx >= 0xc0) return kNo;
        if (clamp_cell(top) != top) return kNo;
        for (std::int16_t cy = static_cast<std::int16_t>(top); cy < ye; ++cy) {
            if (cy < 0 || cy >= 0xc0) return kNo;
            const auto ux = static_cast<std::uint16_t>(cx), uy = static_cast<std::uint16_t>(cy);
            if (value_of(open_ground(m, ux, uy)) || value_of(cliff_ground(m, ux, uy))) cl |= 8;
            const auto unit = static_cast<std::uint16_t>(
                value_of(thing_at(m, 2, static_cast<std::uint8_t>(cx), static_cast<std::uint8_t>(cy))));
            if (unit != 0) {
                if (unit != static_cast<std::uint16_t>(a)) return kNo;  // another unit (or a = -1)
                cl |= 1;
            } else if (!value_of(open_ground(m, ux, uy)) && !value_of(cliff_ground(m, ux, uy)) &&
                       !value_of(passable(m, static_cast<std::int16_t>(a), cx, cy, 0))) {
                return kNo;
            }
            const auto house = static_cast<std::uint16_t>(
                value_of(thing_at(m, 1, static_cast<std::uint8_t>(cx), static_cast<std::uint8_t>(cy))));
            if (house != 0) {
                if ((health(m, house) & 0xff) != 4) return kNo;
                const std::uint32_t T = thing_at(house);
                if (m.u8(T, 0x4798f1) != static_cast<std::uint16_t>(s)) return kNo;
                if (sword(m, T + 4, 0x479905) != x0 || sword(m, T + 6, 0x479916) != y0) return kNo;
                if (at_work(m, house)) return kNo;
            }
            if ((m.u16(0x4f1f28 + 0x180u * uy + 2u * ux, 0x479957) & 0xf800) == 0xe800) return kNo;
        }
    }
    return cl;
}

void rects(const Memory& m, std::uint32_t o, std::int32_t x, std::int32_t y) {  // 0x4911b8; result unused
    std::uint32_t r = 0x580a80 + 0x7628 * o + 0x745e;
    for (int i = 0; i < 0x14; ++i, r += 0x14) {
        if (x < static_cast<std::int16_t>(m.u16(r, 0x4911ce))) continue;
        if (x > static_cast<std::int32_t>(sword(m, r + 4, 0x4911d5))) continue;
        if (y < static_cast<std::int32_t>(sword(m, r + 2, 0x4911df))) continue;
        if (y > static_cast<std::int32_t>(sword(m, r + 6, 0x4911e8))) continue;
        return;
    }
}

Site site(Memory& m, std::uint32_t a, std::uint32_t s) {
    const std::uint16_t a16 = static_cast<std::uint16_t>(a), s16 = static_cast<std::uint16_t>(s);
    const std::uint32_t o = m.u8(thing_at(a16) + 0x18, 0x479a2e);
    const std::uint32_t mi = s16 >= 1 && s16 <= 5 ? s16 : 0;  // table 0x4799f4
    constexpr std::uint32_t kG = 0x587cf8;  // G[o][s] = kG + 0x7628 o + 0x51 s
    if (a16 == m.u16(kRecords + 0x7628 * o + 11 * mi + 9, 0x479a98)) {
        const std::uint32_t g = kG + 0x7628 * o + 0x51u * s16;
        if (m.u32(g + 2, 0x479aba) != 0xc0)
            return {true, static_cast<std::int16_t>(m.u16(g + 2, 0x479ad0)), static_cast<std::int16_t>(m.u16(g + 6, 0x479ada)), 0};
    }
    const std::int32_t x = static_cast<std::int16_t>(m.u16(thing_at(a16) + 4, 0x424229));
    const std::int32_t y = static_cast<std::int16_t>(m.u16(thing_at(a16) + 6, 0x424234));
    rects(m, o, x, y);
    const std::uint32_t ht = 0x4b5e4c + 0x18u * s16;
    std::int32_t best_x = 0xc0, best_y = 0xc0;
    std::uint8_t best_f = 0;
    const auto record = [&](std::int16_t sx, std::int16_t sy, std::uint8_t f, std::uint32_t pc) {
        const std::uint32_t g = kG + 0x7628u * m.u8(thing_at(a16) + 0x18, pc) + 0x51u * s16;
        m.w32(g + 2, static_cast<std::uint32_t>(static_cast<std::int32_t>(sx)), pc);
        m.w32(g + 6, static_cast<std::uint32_t>(static_cast<std::int32_t>(sy)), pc);
        m.w8(g + 0xa, f, pc);
        return Site{true, sx, sy, 0};
    };
    for (std::int32_t r = 0; r <= 0x14; ++r) {
        const std::int32_t xl = clamp_cell(x - r), xh = clamp_cell(x + r), yl = clamp_cell(y - r), yh = clamp_cell(y + r);
        const auto probe = [&](std::int32_t px, std::int32_t py, Site& out) {
            const std::int32_t sx = px - m.u8(ht + 8, 0x479b89) / 2, sy = py - m.u8(ht + 7, 0x479b74) / 2;
            const std::uint8_t f = flags(m, a16, s16, static_cast<std::uint32_t>(sx), static_cast<std::uint32_t>(sy));
            if (f == 0x80) return false;
            if (f == 0) {
                out = record(static_cast<std::int16_t>(sx), static_cast<std::int16_t>(sy), 0, 0x479c0e);
                return true;
            }
            best_x = sx, best_y = sy, best_f = f;
            return false;
        };
        Site out;
        for (std::int32_t px = xl; px <= xh; ++px)
            if (probe(px, yl, out) || probe(px, yh, out)) return out;
        for (std::int32_t py = clamp_cell(yl + 1); py < yh; ++py)
            if (probe(xl, py, out) || probe(xh, py, out)) return out;
    }
    if (static_cast<std::uint16_t>(best_x) == 0xc0) return {};
    return record(static_cast<std::int16_t>(best_x), static_cast<std::int16_t>(best_y), best_f, 0x47a06b);
}

std::uint32_t worker_for(Memory& m, std::uint32_t k, std::uint32_t c) {
    const std::uint16_t c16 = static_cast<std::uint16_t>(c);
    constexpr std::uint32_t kG = 0x587cf8;
    const std::uint32_t g = kG + 0x7628 * k + 0x51u * c16;
    const std::uint16_t stored = m.u16(g, 0x47a0e5);
    std::uint32_t x;  // the dword at [esp+0xc]: a word over what EAX held (0x7c x for a link)
    if (stored == 0) {
        x = ((k - 1) << 8 & 0xffff0000u) | m.u16(q_of(k) + 0xbd, 0x47a0fd);
    } else {
        if (m.u8(g + 0xa, 0x47a107) != 0x80 && worker(m, stored)) return stored;
        x = ((31u * stored) & 0xffff0000u) | m.u16(thing_at(stored) + 0x41, 0x47a133);
    }
    const auto next = [&](std::uint32_t pc) {
        const std::uint32_t t = 0x7cu * static_cast<std::uint16_t>(x);
        x = (t & 0xffff0000u) | m.u16(kThings + t + 0x41, pc);
    };
    while (static_cast<std::uint16_t>(x) != 0) {
        const std::uint16_t t = static_cast<std::uint16_t>(x);
        const std::uint8_t state = m.u8(unit_of(m, t, 0x47a152) + 0x15, 0x47a162);
        if (state != 2 && state != 3 && worker(m, t)) break;
        next(0x47a185);
    }
    if (static_cast<std::uint16_t>(x) == 0) {
        x = ((k - 1) << 8 & 0xffff0000u) | m.u16(q_of(k) + 0xb9, 0x47a1a6);
        while (static_cast<std::uint16_t>(x) != 0) {
            const std::uint16_t t = static_cast<std::uint16_t>(x);
            if (m.u8(thing_at(t) + 0x10, 0x47a1c1) & 0x80) {
                const std::uint8_t state = m.u8(unit_of(m, t, 0x47a1ca) + 0x15, 0x47a1da);
                if (state != 2 && state != 3 && worker(m, t)) break;
            }
            next(0x47a1fd);
        }
    }
    const std::uint16_t found = static_cast<std::uint16_t>(x);
    const std::uint32_t o = m.u8(thing_at(found) + 0x18, 0x47a221);
    const std::uint32_t go = kG + 0x7628 * o + 0x51u * c16;
    m.w32(go + 2, 0xc0, 0x47a249);
    m.w32(go + 6, 0xc0, 0x47a252);
    m.w8(go + 0xa, 0x80, 0x47a25d);
    m.w16(go, found, 0x47a264);
    for (std::uint32_t slot = 0; slot < 0x46; slot += 2) {  // 35 slots at G[k][c] + 0xb
        const std::uint16_t t = m.u16(g + 0xb + slot, 0x47a28d);
        const std::uint32_t unit = kUnits + 0x78u * m.u16(thing_at(t) + 2, 0x47a29d);
        value_of(flag_op(m, unit + 0x23, 0x2000000, 2));
        m.w16(g + 0xb + slot, 0, 0x47a2c8);
    }
    return x;
}

std::uint32_t house_near(Memory& m, std::uint16_t category, std::uint16_t x, std::uint16_t y, std::uint8_t k,
                         std::uint32_t force) {
    const auto passage = [](const Passage& p) {
        if (p.unported) throw Unmapped{p.unported};
        return p.value;
    };
    const auto category_of = [&](std::uint32_t sub, std::uint32_t at) { return m.u8(0x4b5e4c + 0x18u * sub, at); };
    const std::uint32_t here = passage(ww1::thing_at(m, 1, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y)));
    if (static_cast<std::uint16_t>(here) != 0 &&
        category_of(m.u8(thing_at(static_cast<std::uint16_t>(here)), 0x44b540), 0x44b552) == category)
        return here;
    const auto sx = static_cast<std::int16_t>(x), sy = static_cast<std::int16_t>(y);
    std::uint32_t best = 0, best_d = 65000;  // [esp+8], [esp+0x14]
    bool found = false;                      // ESI: set once, never reset
    std::uint32_t h = (static_cast<std::uint32_t>(k - 1) << 8 & 0xffff0000u) |
                      m.u16(0x5441a1 + 0x101u * static_cast<std::uint32_t>(k - 1), 0x44b574);
    while (static_cast<std::uint16_t>(h) != 0) {
        const std::uint32_t T = thing_at(static_cast<std::uint16_t>(h));
        const std::uint8_t sub = m.u8(T, 0x44b595);
        const std::uint32_t ht = 0x4b5e4c + 0x18u * sub;
        const auto hx = static_cast<std::int16_t>(m.u16(T + 4, 0x44b5d6)), hy = static_cast<std::int16_t>(m.u16(T + 6, 0x44b5dc));
        bool take = category_of(sub, 0x44b5ac) == category && (health(m, static_cast<std::uint16_t>(h)) & 0xff) != 4 &&
                    passage(cells_connected(m, hx, hy, sx, sy)) != 0;
        if (take) {
            const auto x_end = static_cast<std::int16_t>(m.u8(ht + 8, 0x44b60e) + hx - 1);
            const auto y_end = static_cast<std::int16_t>(m.u8(ht + 7, 0x44b624) + hy - 1);
            const auto ex = static_cast<std::int16_t>(hx + m.u16(ht + 3, 0x44b633));
            const auto ey = static_cast<std::int16_t>(hy + m.u16(ht + 5, 0x44b643));
            take = passage(passable(m, -1, ex, ey, 1)) != 0;
            if (take) {
                const std::uint32_t entrance = static_cast<std::uint16_t>(ex) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(ey)) << 16;
                for (std::int16_t cy = static_cast<std::int16_t>(m.u16(T + 6, 0x44b670)); cy <= y_end && !found; ++cy)
                    for (std::int16_t cx = static_cast<std::int16_t>(m.u16(T + 4, 0x44b68c)); cx <= x_end && !found; ++cx) {
                        const std::uint32_t cell = static_cast<std::uint16_t>(cx) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(cy)) << 16;
                        if (passage(walk_cost(m, 0xffffffffu, entrance, cell)) != 0) found = true;
                    }
                if (!found && force != 0) found = true;
                take = found;
            }
        }
        if (take) {  // 0x44b6ee: Chebyshev distance to the footprint centre
            const std::int32_t dx = std::abs(sx - (m.u8(ht + 8, 0x44b6fa) / 2 + hx));
            const std::int32_t dy = std::abs(sy - (m.u8(ht + 7, 0x44b730) / 2 + hy));
            const std::uint32_t d = static_cast<std::uint16_t>(dx) > static_cast<std::uint16_t>(dy)
                                        ? static_cast<std::uint32_t>(dx) : static_cast<std::uint32_t>(dy);
            if (static_cast<std::uint16_t>(d) < static_cast<std::uint16_t>(best_d)) {
                best_d = d;
                best = h;
            }
        }
        const std::uint32_t t = 0x7cu * static_cast<std::uint16_t>(h);  // 0x44b77f
        h = (t & 0xffff0000u) | m.u16(T + 0x3d, 0x44b782);
    }
    return best;
}

std::uint32_t house_kind(const Memory& m, std::uint32_t category, std::uint32_t k) {
    const std::uint32_t q = kQ + 0x101 * (static_cast<std::uint8_t>(k) - 1u);
    for (std::uint16_t h = m.u16(q + 0xa9, 0x44b480); h != 0; h = m.u16(thing_at(h) + 0x3d, 0x44b4d3)) {
        const std::uint8_t sub = m.u8(thing_at(h), 0x44b497);
        if (m.u8(0x4b5e4c + 0x18u * sub, 0x44b4a0) != static_cast<std::uint16_t>(category)) continue;
        if ((health(m, h) & 0xff) != 4) return m.u8(thing_at(h), 0x44b4c0);
    }
    return 0xffffffffu;
}

std::uint32_t blocked_build(const Memory& m, std::uint32_t k, std::uint32_t category, std::uint32_t subtype) {
    const std::uint32_t q = kQ + 0x101 * ((k & 0xffff) - 1);
    const std::uint16_t c = static_cast<std::uint16_t>(category), s = static_cast<std::uint16_t>(subtype);
    constexpr std::uint32_t kLocked = 0xffffffffu;
    if (m.u32(0x4b66ec, 0x44aaea) != 1) {
        const std::uint8_t r = m.u8(0x4b342e, 0x44aafb);
        const auto mission = [&](std::uint32_t pc) { return static_cast<std::int32_t>(m.u32(0x4b66e8, pc)); };
        if (r == 0) {
            if (c == 5 && mission(0x44ab0b) <= 2) return kLocked;
            if (mission(0x44ab1e) == 5) return kLocked;
        } else if (r == 1) {
            if (c == 4 && mission(0x44ab40) == 0) return kLocked;
            if (c == 5 && mission(0x44ab5f) <= 2) return kLocked;
        } else if (r == 2) {
            if (c == 5) {
                const std::int32_t v = mission(0x44ab83);
                if (v == 0 || v == 2) return kLocked;
            }
            if (c == 1 && mission(0x44aba3) == 0) return kLocked;
            if (c == 3 && mission(0x44abbe) == 0) return kLocked;
        } else if (r == 3) {
            if ((c == 3 || c == 4) && mission(0x44abe4) == 0) return kLocked;
        }
    }
    std::uint32_t edx = 0;
    const std::uint32_t race = value_of(race_of(m, m.u16(q + 0x9a, 0x44abfb)));
    const std::uint32_t index = race * 6 + static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(c)));
    if (sword(m, 0x4b5e5a + 0x18 * index, 0x44ac1f) > m.u32(q + 0x2c, 0x44ac26)) edx |= 1;  // unsigned
    const auto unset = [&](std::uint32_t f, std::uint32_t pc) { return m.u8(q + f, pc) == 0; };
    const std::uint8_t side = m.u8(q + 0x2a, 0x44ac33);
    if (side == 0) {
        if (c == 3 || c == 5) {
            if (s != 0xe) edx |= 0x10000;
            if (unset(0x57, 0x44ac69)) edx |= 0x100;
            if (unset(0x3c, 0x44ac72)) edx |= 2;
        } else if (c == 4) {
            if (s != 0xd && s != 0xe) edx |= 0x8000;
            if (unset(0x3d, 0x44ac95)) edx |= 4;
        }
        return edx;
    }
    const std::uint32_t wrong = edx | 0x10000;
    if (side == 2) {
        if (c == 3 || c == 5) {
            if (s != 0x22) edx = wrong;
            if (unset(0x6b, c == 3 ? 0x44acd2 : 0x44ace5)) edx |= 0x100;
            if (c == 5 && unset(0x3c, 0x44acee)) edx |= 2;
        }
        if (s == 0x22 && (edx & 0x100)) edx &= ~0x100u;
        return edx;
    }
    const std::uint32_t other = edx | 0x8000;
    if (m.u8(q + 0x2a, 0x44ad19) == 3) {
        if (c == 3) {
            if (s != 0x2b && s != 0x2c) edx = other;
            if (unset(0x7b, 0x44ad4a) && unset(0x7c, 0x44ad50)) edx |= 0x2000;
            if (unset(0x74, 0x44ad59)) edx |= 0x80;
        } else if (c == 4) {
            if (s != 0x2b && s != 0x2c) edx = other;
            if (unset(0x41, 0x44ad7b)) edx |= 0x40;
            if (unset(0x3d, 0x44ad84)) edx |= 4;
            if (unset(0x3c, 0x44ad8d)) edx |= 2;
        }
        return edx;
    }
    if (m.u8(q + 0x2a, 0x44ada1) == 1) {
        if (c == 3) {
            if (s != 0x17 && s != 0x18) edx = other;
            if (unset(0x3c, 0x44addc)) edx |= 2;
            if (unset(0x3d, 0x44ade5)) edx |= 4;
        } else if (c == 4) {
            if (s != 0x17 && s != 0x18) edx = other;
            if (unset(0x3d, 0x44ae33)) edx |= 4;
        } else if (c == 5) {
            if (s != 0x18) edx = wrong;
            if (unset(0x3c, 0x44adfd)) edx |= 2;
            if (unset(0x61, 0x44ae06)) edx |= 0x100;
            if (!(m.u8(q + 0x90, 0x44ae0f) & 1)) edx |= 0x800000;
        }
    }
    return edx;
}

}  // namespace

Passage action_cost(const Memory& memory, std::uint32_t a, std::uint32_t b, std::uint32_t side, std::uint32_t c1) {
    return guarded([&] { return cost(memory, a, b, side, c1); });
}
Passage type_requirements(const Memory& memory, std::uint32_t q, std::uint32_t type, std::uint32_t flags) {
    return guarded([&] { return requirements(memory, q, type, flags); });
}
Passage type_blocked(const Memory& memory, std::uint32_t k, std::uint32_t type) {
    return guarded([&] { return blocked(memory, k, type); });
}
Passage thing_engaged(const Memory& memory, std::uint32_t thing) {
    return guarded([&] { return engaged(memory, thing); });
}
Passage free_worker(const Memory& memory, std::uint32_t thing) {
    return guarded([&] { return worker(memory, thing); });
}
Passage count_free_workers(const Memory& memory, std::uint32_t k) {
    return guarded([&] { return count_class2(memory, k, [&](std::uint32_t x) { return worker(memory, x); }, 0x4795ff); });
}
Passage count_unengaged(const Memory& memory, std::uint32_t k) {
    return guarded([&] {
        return count_class2(memory, k, [&](std::uint32_t x) { return engaged(memory, x) == 0; }, 0x47967b);
    });
}
Passage first_off_map(const Memory& memory, std::uint32_t k, std::uint32_t c) {
    return guarded([&] { return off_map(memory, k, c); });
}
Passage special_unit(const Memory& memory, std::uint32_t k, std::uint32_t edx) {
    return guarded([&] { return special(memory, k, edx); });
}
Passage special_ready(const Memory& memory, std::uint32_t thing, std::uint32_t q) {
    return guarded([&] { return ready(memory, thing, q); });
}
Passage action_done(const Memory& memory, std::uint32_t j, std::uint32_t k) {
    return guarded([&] { return done(memory, j, k); });
}
Passage action_depth(const Memory& memory, std::uint32_t j, std::uint32_t k) {
    return guarded([&] { return depth(memory, j, k); });
}
Passage action_score(const Memory& memory, std::uint32_t j, std::uint32_t k) {
    return guarded([&] { return score(memory, j, k); });
}
Passage needs_another_house(const Memory& m, unsigned k, unsigned* count) {
    return guarded([&]() -> unsigned {
        const auto offset = 0x7628 * k, q = q_of(k);
        if (m.u8(0x587b09 + offset, 0x479188) == 2) return 0;
        const auto limit = 2u * m.u8(0x58806e + offset, 0x479198);
        // 0x490f88, EAX owner, EDX category 1, plain RET. No health filter.
        unsigned houses = 0;
        for (auto h = m.u16(q + 0xa9, 0x490f94); h; h = m.u16(thing_at(h) + 61, 0x490fd8)) {
            const auto type = m.u8(thing_at(h), 0x490fb0);
            if (m.u8(0x4b5e4c + 24 * type, 0x490fbf) == 1) ++houses;
        }
        if (count) *count = houses;
        if (houses >= limit) return 0;
        const auto reserved = pending(m, k);
        const auto balance = m.u32(q + 44, 0x4791c0) - reserved;
        const auto side = m.u8(q + 42, 0x4791c6);
        // 0x4791de uses JA even when subtracting pending costs wrapped.
        return 2u * cost(m, 1, 1, side, 0) <= balance;
    });
}
Passage pending_cost(const Memory& memory, std::uint32_t k) {
    return guarded([&] { return pending(memory, k); });
}
Passage house_health(const Memory& memory, std::uint32_t house) {
    return guarded([&] { return health(memory, house); });
}
Passage worker_on(const Memory& memory, std::uint32_t thing) {
    return guarded([&] { return at_work(memory, thing); });
}
Passage site_flags(const Memory& memory, std::uint32_t a, std::uint32_t s, std::uint32_t x0, std::uint32_t y0) {
    return guarded([&] { return static_cast<std::uint32_t>(flags(memory, a, s, x0, y0)); });
}
Passage pick_worker(Memory& memory, std::uint32_t k, std::uint32_t c) {
    return guarded([&] { return worker_for(memory, k, c); });
}
Passage house_of_category(const Memory& memory, std::uint32_t category, std::uint32_t k) {
    return guarded([&] { return house_kind(memory, category, k); });
}

// 0x491a3f -> 0x48df78 (door) and 0x491c97 -> 0x48de10
// (other edge). EAX player, EAX boolean, plain RET. Each failed
// prerequisite records a request even when the price also fails.
Passage edge_construction_available(Memory& m, std::uint32_t k, bool entrance) {
    return guarded([&]() -> std::uint32_t {
        const auto q = q_of(k), a = 0x587b0a + 0x7628 * k;
        const unsigned side = m.u8(q + 42, entrance ? 0x48df8c : 0x48de26);
        bool ready = true;
        const auto request = [&](unsigned offset, unsigned mask, unsigned pc) {
            m.w8(a + offset, m.u8(a + offset, pc) | mask, pc);
            ready = false;
        };
        if (side <= 3) {
            constexpr unsigned door_pc[] = {0x48dfab, 0x48dfce, 0x48dfed, 0x48dffb};
            constexpr unsigned edge_pc[] = {0x48de42, 0x48dea5, 0x48def4, 0x48df13};
            const auto count = q + 0x57 + side * 10;
            if (!m.u8(count, entrance ? door_pc[side] : edge_pc[side])) {
                if (entrance && side >= 2) {
                    if (!m.u8(count - 1, side == 2 ? 0x48dff3 : 0x48e001))
                        request(0, 64, 0x48e00d);
                } else {
                    constexpr unsigned sites[] = {0x48de4e, 0x48debb, 0x48df0b, 0x48df1f};
                    request(0, 128, entrance ? (side ? 0x48dfe5 : 0x48dfc6) : sites[side]);
                }
            }
            if (!entrance) {
                if (side <= 1 && house_kind(m, 3, k) == 0xffffffffu)
                    request(0, 4, side ? 0x48deec : 0x48de73);
                if (side == 0 && !(m.u8(q + 144, 0x48de7c) & 8)) request(4, 4, 0x48de9a);
                if (side == 3 && !(m.u8(q + 144, 0x48df28) & 8)) request(4, 16, 0x48df41);
            }
        }
        const auto cost = sword(m, (entrance ? 0x4b62ba : 0x4b62a6) + 2 * side,
                                entrance ? 0x48e01b : 0x48df4c);
        return cost <= m.u32(q + 44, entrance ? 0x48e022 : 0x48df53) && ready;
    });
}

// 0x4508dc, AX owner, DX action, BX builder subtype, plain RET.
// The price test and the faction jump tables accumulate independent reasons.
Passage build_extra_blocked(const Memory& m, std::uint16_t owner, std::uint16_t action, std::uint16_t sub) {
    return guarded([&]() -> std::uint32_t {
        if (action < 6 || action > 16) return 0;
        const auto p = 0x5440f8 + 257 * (owner - 1);
        const auto race = m.u8(p + 42, 0x450908);
        constexpr unsigned prices[] = {0x4b62a6, 0x4b62b0, 0x4b62ba, 0x4b62ce, 0x4b62c4,
                                       0x4b480c, 0x4b4828, 0x4b4844, 0x4b629c, 0x4b62e2, 0x4b62d8};
        const auto word = m.u16(prices[action - 6] + 2 * race, 0x450929);
        const unsigned price = action >= 11 && action <= 13 ? word : static_cast<std::int16_t>(word);
        unsigned reasons = price > m.u32(p + 44, 0x450930);
        const auto builder = [&](unsigned expected) {
            if (sub != expected) reasons |= 0x10000;
        };
        const auto tech = [&](unsigned bit, unsigned pc) {
            if (!(m.u8(p + 144 + bit / 8, pc) & (1u << (bit % 8)))) reasons |= 0x1000000;
        };
        const auto need = [&](unsigned offset, unsigned pc) {
            if (!m.u8(p + offset, pc)) reasons |= 1u << (offset - 59);
        };
        switch (race) {
        case 0:  // 0x45082c
            switch (action) {
            case 6: builder(14); need(63, 0x450aa0); tech(3, 0x450aa9); break;
            case 8: case 10: builder(14); break;
            case 11: case 14: need(64, 0x450b55); break;
            case 12: builder(14); tech(4, 0x450b06); break;
            case 13: builder(14); tech(5, 0x450b2f); need(65, 0x450b3e); break;
            case 15: case 16: builder(14); tech(17, 0x450b78); break;
            }
            break;
        case 1:  // 0x450858
            switch (action) {
            case 6: builder(24); need(63, 0x450bc8); break;
            case 8: builder(24); break;
            case 11: case 14: need(64, 0x450c54); break;
            case 12: builder(24); tech(3, 0x450c05); break;
            case 13: builder(24); tech(4, 0x450c2e); need(64, 0x450c3d); break;
            case 15: case 16: builder(24); tech(15, 0x450c77); break;
            }
            break;
        case 2:  // 0x450884
            switch (action) {
            case 6: if (sub != 57) builder(34); break;
            case 11:
                if (m.u8(p + 67, 0x450cea) >= m.u8(p + 106, 0x450cdc) / 2) reasons |= 0x80;
                break;
            case 12: builder(34); need(64, 0x450d0e); break;
            case 13: builder(34); tech(2, 0x450d31); break;
            case 14: need(64, 0x450d4e); break;
            case 15: case 16: builder(34); tech(15, 0x450d71); break;
            }
            break;
        case 3:  // 0x4508b0
            switch (action) {
            case 6: builder(44); tech(3, 0x450dbc); break;
            case 10: case 11: builder(44); break;
            case 12: builder(44); tech(4, 0x450dff); need(63, 0x450e0e); break;
            case 13: builder(44); need(63, 0x450e31); tech(5, 0x450e3a); break;
            case 14: tech(6, 0x450e53); break;
            case 15: case 16: builder(44); tech(15, 0x450e78); break;
            }
            break;
        }
        return reasons;
    });
}

Passage build_blocked(const Memory& memory, std::uint32_t k, std::uint32_t category, std::uint32_t subtype) {
    return guarded([&] { return blocked_build(memory, k, category, subtype); });
}
Passage reachable_house(Memory& memory, std::uint16_t category, std::uint16_t x, std::uint16_t y, std::uint8_t k,
                        std::uint32_t force) {
    return guarded([&] { return house_near(memory, category, x, y, k, force); });
}
namespace {

std::uint32_t evaluate(Memory& m, std::uint32_t k, std::uint32_t j) {
    if (k == 0) return 0;  // 0x47a33a
    constexpr std::uint32_t kG = 0x587cf8;  // G[k][c] = kG + 0x7628 k + 0x51 c
    const std::uint32_t q = q_of(k);
    const std::uint32_t row = 0x4b7acc + 16u * j;
    const auto side = [&](std::uint32_t at) { return m.u8(q + 0x2a, at); };
    const auto money = [&](std::uint32_t pc) {  // Q.+0x2c minus the cost of the actions in progress
        const std::uint32_t pend = value_of(pending_cost(m, k));
        return m.u32(q + 0x2c, pc) - pend;
    };
    const auto table_cost = [&](std::uint32_t table, std::uint8_t s, std::uint32_t at) {
        return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(m.u16(table + 2u * s, at))));
    };
    const std::int32_t sj = static_cast<std::int32_t>(j);
    if (sj >= 6 && sj <= 10) {  // 0x47a35d: an idle member of class list c, its unit type not blocked
        const std::uint32_t c = m.u32(row + 8, 0x47a364);
        if (static_cast<std::uint16_t>(value_of(first_off_map(m, k, c))) == 0) return 0;
        const std::uint32_t at = 0x38u * side(0x47a37a) + 4u * m.u32(row + 8, 0x47a386) + 0x4b79ec;
        const auto type = static_cast<std::int16_t>(m.u16(at, 0x47a38f));
        return value_of(type_blocked(m, static_cast<std::uint16_t>(k), static_cast<std::uint32_t>(static_cast<std::int32_t>(type)))) != 0 ? 0 : 1;
    }
    if (sj >= 11 && sj <= 17) {  // 0x47a3c9: train a unit type
        const std::uint32_t base = 10u * side(0x47a3cb) + 0xc;
        const auto type = static_cast<std::uint16_t>(base + m.u16(row + 8, 0x47a3e5) - 1);
        if (value_of(type_requirements(m, q, type, 0)) != 0) return 0;
        const std::uint32_t left = money(0x47a414);
        const std::uint32_t price = value_of(action_cost(m, m.u32(row, 0x47a41a), m.u32(row + 4, 0x47a42c), side(0x47a417),
                                                         m.u32(row + 8, 0x47a422) - 1));
        if (price > left) return 0;  // unsigned
        const auto n = static_cast<std::int32_t>(value_of(count_unengaged(m, k)));
        const std::int32_t h = m.u8(q + base + 0x4b, 0x47a451);
        const std::int32_t r = m.u8(0x4b3c91 + (base << 5), 0x47a464);
        if ((j == 11 || j == 12 || j == 14 || j == 16) && n <= (h + 1) * r) {
            if (j == 11 || h <= 0 || n <= 0 || n + h <= 2) return 0;
        }
        return 1;
    }
    if (sj >= 0 && sj <= 5) {  // 0x47a4dc: build a house of category j
        const std::uint32_t c = m.u32(row + 8, 0x47a6d1);
        const std::uint32_t g = kG + 0x7628u * k + 0x51u * c;
        const auto give_up = [&] {  // 0x47a6c4
            m.w8(g + 0xa, 0x80, 0x47a6e9);
            m.w16(g, 0, 0x47a6f0);
            m.w32(g + 2, 0xc0, 0x47a6fd);
            m.w32(g + 6, 0xc0, 0x47a704);
            return 0u;
        };
        std::uint32_t who = value_of(pick_worker(m, k, m.u16(row + 8, 0x47a4e7)));  // [esp+0x14]
        if (static_cast<std::uint16_t>(who) == 0) return give_up();
        const auto category = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(m.u16(row + 8, 0x47a515))));
        std::uint32_t r = value_of(build_blocked(m, static_cast<std::uint16_t>(k), category,
                                                 m.u8(thing_at(static_cast<std::uint16_t>(who)), 0x47a50e)));
        if (r == 0x10000) {  // the wrong worker subtype: the first free class-3 thing instead
            for (std::uint16_t x = m.u16(0x5441b5 + 0x101u * (k - 1), 0x47a53d); x != 0;
                 x = m.u16(thing_at(x) + 0x41, 0x47a587)) {
                if (value_of(free_worker(m, x)) != 0) {
                    who = (((k - 1) & 0xffff0000u)) | x;
                    r = value_of(build_blocked(m, static_cast<std::uint16_t>(k), category, m.u8(thing_at(x), 0x47a575)));
                    break;
                }
            }
        }
        if (r != 0) return give_up();
        const Site site = find_site(m, static_cast<std::uint16_t>(who), m.u16(row + 8, 0x47a5a9));
        if (site.unported) throw Unmapped{site.unported};
        if (!site.found) return give_up();
        if (value_of(action_score(m, j, k)) != 0xffffffffu) return 1;
        // 0x47a5d6: the record and the action's bit go, with the 35 slots
        m.w16(g, 0, 0x47a5f9);
        m.w32(g + 2, 0xc0, 0x47a601);
        m.w32(g + 6, 0xc0, 0x47a60d);
        m.w8(g + 0xa, 0x80, 0x47a61a);
        const std::uint32_t bits = 0x580a80 + 0x7628u * k + 0x708a;
        m.w32(bits, m.u32(bits, 0x47a627) & ~m.u32(row + 0xc, 0x47a621), 0x47a637);
        for (std::uint32_t slot = 0; slot < 0x46; slot += 2) {
            const std::uint16_t t = m.u16(g + 0xb + slot, 0x47a64e);
            const std::uint32_t unit = kUnits + 0x78u * m.u16(thing_at(t) + 2, 0x47a65e);
            value_of(flag_op(m, unit + 0x23, 0x2000000, 2));
            m.w16(g + 0xb + slot, 0, 0x47a692);
        }
        return 0;
    }
    const auto shortcut = [&](std::uint32_t at) {  // side 3 with P.+0x52 and P.+0x51 set
        return side(at) == 3 && m.u8(q + 0x7c, at + 6) != 0 && m.u8(q + 0x7b, at + 0xc) != 0;
    };
    const auto house = [&](std::uint16_t category, std::uint32_t at) {  // 0x44b4ec from P.+0x70's place
        const std::uint32_t T = thing_at(m.u16(q + 0x9a, at));
        return value_of(reachable_house(m, category, m.u16(T + 4, at + 0x16), m.u16(T + 6, at + 0xf),
                                        static_cast<std::uint8_t>(k), 1));
    };
    if (j == 0x22 || j == 0x23 || j == 0x24) {  // upgrades by side mask
        const std::uint8_t s = side(j == 0x22 ? 0x47a732 : j == 0x23 ? 0x47a824 : 0x47a924);
        const std::uint32_t base = 10u * s + 0xc;
        constexpr std::uint32_t kMasks[3][4] = {{0x1f838, 0x7819, 0x4e04, 0x3e50},  // tables 0x47a2fc,
                                                {3, 2, 1, 5},                        // 0x47a30c,
                                                {0x7c4, 0x1e4, 0x1fa, 0x4180}};      // 0x47a31c
        const std::uint32_t mask = s > 3 ? 0 : kMasks[j - 0x22][s];
        const std::uint32_t pc = j == 0x22 ? 0x47a764 : j == 0x23 ? 0x47a864 : 0x47a964;
        if ((m.u32(q + 0x90, pc) & mask) == mask) return 0;
        if (shortcut(pc + 0x10)) return 1;
        if (j == 0x22) {
            if (m.u8(q + base + 0x4a, 0x47a797) == 0 && m.u8(q + base + 0x4b, 0x47a79d) == 0) return 0;
        } else if (j == 0x23) {
            if (m.u8(q + base + 0x4f, 0x47a897) == 0 && m.u8(q + base + 0x4d, 0x47a89d) == 0) return 0;
        } else if (m.u8(q + base + 0x51, 0x47a994) == 0) {
            return 0;
        }
        const std::uint16_t category = j == 0x22 ? 4 : j == 0x23 ? 3 : 5;
        if (static_cast<std::uint16_t>(house(category, pc + 0x45)) == 0) return 0;
        const std::uint32_t table = j == 0x22 ? 0x4b61b6 : j == 0x23 ? 0x4b61ac : 0x4b61c0;
        const std::uint32_t price = table_cost(table, side(pc + 0x84), pc + 0x87);
        return price > money(pc + 0x97) ? 0 : 1;
    }
    if (j == 0x20) {  // 0x47aa1e
        const std::uint8_t s = side(0x47aa20);
        const std::uint32_t base = 10u * s + 0xc;
        if (m.u8(q + 0x90, 0x47aa2e) & 2) return 0;
        if (s == 3 && m.u8(q + 0x7c, 0x47aa45) != 0 && m.u8(q + 0x7b, 0x47aa4b) != 0) return 1;
        if (m.u8(q + base + 0x4a, 0x47aa61) == 0 || m.u8(q + base + 0x4b, 0x47aa6b) == 0) return 0;
        if (static_cast<std::uint16_t>(value_of(house_of_category(m, 5, static_cast<std::uint8_t>(k)))) == 0xffff) return 0;
        (void)house(3, 0x47aa93);  // the result is not used
        const std::uint32_t price = table_cost(0x4b61ac, side(0x47aac3), 0x47aac6);
        return price > money(0x47aad6) ? 0 : 1;
    }
    if (j == 0x21) {  // 0x47aafd
        const std::uint8_t s = side(0x47aaff);
        const std::uint32_t base = 10u * s + 0xc;
        if (m.u8(q + 0x90, 0x47ab0d) & 8) return 0;
        if (shortcut(0x47ab1f)) return 1;
        if (m.u8(q + base + 0x4b, 0x47ab3f) == 0) return 0;
        if (static_cast<std::uint16_t>(house(3, 0x47ab4c)) == 0) return 0;
        const std::uint32_t price = table_cost(0x4b61ac, side(0x47ab8b), 0x47ab8e);
        return price > money(0x47ab9e) ? 0 : 1;
    }
    if (j == 0x25) {  // 0x47abc5: the special unit
        const std::uint32_t t = value_of(special_unit(m, k, k - 1));  // EDX still k - 1 from 0x47a342
        if (static_cast<std::uint16_t>(t) == 0) return 0;
        if (value_of(special_ready(m, static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(t))), q)) == 0)
            return 0;
        const std::uint32_t left = money(0x47abf5);
        const std::uint32_t price = value_of(action_cost(m, m.u32(row, 0x47ac0a), m.u32(row + 4, 0x47ac01), side(0x47abfe),
                                                         m.u32(row + 8, 0x47abf8) - 1));
        return price > left ? 0 : 1;
    }
    return 0;
}

}  // namespace

Passage evaluate_action(Memory& memory, std::uint32_t k, std::uint32_t j) {
    return guarded([&] { return evaluate(memory, k, j); });
}

// 0x48f3c4. EAX player, EDX and EBX point to the low and high
// request copies. Return the task or -1 in EAX, plain RET. The low
// word is written back between tests, including skipped requests.
Passage select_research_task(Memory& m, std::uint32_t k, std::uint32_t& low, std::uint32_t& high) {
    return guarded([&]() -> std::uint32_t {
        const auto q = q_of(k), a = 0x587b0a + 0x7628 * k;
        struct Test { unsigned mask, task, active, read, write; };
        constexpr Test tests[] = {
            { 4, 34, 0x48f3ec, 0x48f44a, 0x48f481},
            { 2, 35, 0x48f490, 0x48f4e9, 0x48f51d},
            { 1, 35, 0x48f52c, 0x48f585, 0x48f5b9},
            { 8, 36, 0x48f5c7, 0x48f618, 0x48f64c},
            {32, 32, 0x48f65b, 0x48f6ae, 0x48f70b},
            {16, 33, 0x48f719, 0x48f77e, 0x48f7a8}
        };
        for (const auto& test : tests) {
            if ((high & test.mask) && !m.u16(a + 74 + 11 * test.task, test.active)) {
                if (static_cast<std::int32_t>(evaluate(m, k, test.task)) > 0) {
                    high &= ~test.mask;
                    return test.task;
                }
                const auto base = q + 12 + 10 * m.u8(q + 42, 0x48f42a);
                low = m.u32(a, test.read);
                const auto require_house = [&](unsigned category) {
                    if (house_kind(m, category, k) == 0xffffffffu) low |= 1u << (category - 1);
                };
                switch (test.mask) {
                case 4:
                    if (!m.u8(base + 74, 0x48f444) && !m.u8(base + 75, 0x48f454)) low |= 128;
                    require_house(4);
                    break;
                case 2:
                    if (!m.u8(base + 79, 0x48f4ef)) low |= 0x100;
                    require_house(3);
                    break;
                case 1:
                    if (!m.u8(base + 77, 0x48f58b)) low |= 0x400;
                    require_house(3);
                    break;
                case 8:
                    if (!m.u8(base + 81, 0x48f61e)) low |= 0x1000;
                    require_house(5);
                    break;
                case 32:
                    if (!m.u8(base + 74, 0x48f6be) && !m.u8(base + 75, 0x48f6c7)) low |= 128;
                    require_house(5);
                    require_house(3);
                    break;
                case 16:
                    if (!m.u8(base + 75, 0x48f778)) low |= 128;
                    require_house(3);
                    break;
                }
            }
            m.w32(a, low, test.write);
        }
        return 0xffffffffu;
    });
}

// 0x48f7c4, EAX player, EDX/EBX pointers to the local request
// words, EAX -1, plain RET. Once the caller's side mask matches,
// the routine visits every set request, including mixed groups.
Passage update_technology_requests(const Memory& m, std::uint32_t k,
                                   std::uint32_t& low, std::uint32_t& high) {
    return guarded([&]() -> std::uint32_t {
        const auto q = q_of(k), a = 0x587b0a + 0x7628 * k;
        const auto base = q + 12 + 10 * m.u8(q + 42, 0x48f7ee);
        // Bits 6 through 25 in their original order. A zero tech
        // mask needs only the unit count. Bit 21 uses a house search.
        struct Test { unsigned which, tech, pc; };
        constexpr Test tests[] = {
            {0,  64, 0x48f804}, {0, 128, 0x48f88c}, {0, 256, 0x48f916},
            {0, 512, 0x48f9a0}, {1,1024, 0x48fa2a},
            {0,  32, 0x48fab4}, {0,  64, 0x48fb3c}, {1, 128, 0x48fbc4},
            {1, 256, 0x48fc4e},
            {0,   8, 0x48fcd8}, {0,  16, 0x48fd63}, {0,  32, 0x48fdf1},
            {0,  64, 0x48fe7f}, {1, 128, 0x48ff0d}, {1, 256, 0x48ff9d},
            {0,   0, 0x490010}, {0,   0, 0x490066}, {1,   0, 0x4900bd},
            {0, 128, 0x490118}, {1, 256, 0x4901a8}
        };
        unsigned bit = 32;
        for (const auto& test : tests) {
            bit <<= 1;
            if (!(high & bit)) continue;
            if (bit == 0x200000) {
                if (house_kind(m, 5, k) != 0xffffffffu) high &= ~bit;
                else if (!m.u16(a + 0x81, 0x49002d)) low |= 16;
                continue;
            }
            const bool present = m.u8(base + 81 + test.which, test.pc);
            const bool known = !test.tech || (m.u32(q + 144, test.pc + 16) & test.tech);
            if (present && known) high &= ~bit;
            if (!present && !m.u16(a + 0xfa + 11 * test.which, 0x48f83b)) {
                // 0x48ff53 and 0x48ffe3 check task 17 but request 16.
                const bool request_first = bit == 0x80000 || bit == 0x100000;
                low |= request_first ? 0x1000u : 0x1000u << test.which;
            }
            if (!known && !m.u16(a + 0x1d6, 0x48f854)) high |= 8;
        }
        return 0xffffffffu;
    });
}

Passage evaluate_actions(Memory& memory, std::uint32_t k) {
    return guarded([&] {
        std::uint32_t al = 0;  // EAX after: setg al over the last result, whose upper bits are 0
        for (std::uint32_t j = 0; j < 0x27; ++j) {
            al = static_cast<std::int32_t>(evaluate(memory, k, j)) > 0 ? 1 : 0;
            memory.w8(0x587b4b + 0x7628u * k + 11u * j, static_cast<std::uint8_t>(al), 0x4793e8);
        }
        return al;
    });
}

Passage set_ai_profile(Memory& memory, std::uint32_t k, std::uint32_t profile) {
    return guarded([&] {
        Memory& m = memory;
        if (profile != 0 && profile != 1) {
            const std::uint32_t p70 = 0x544192 + 0x101u * (k - 1);
            if (m.u16(p70, 0x478487) != 0) {
                const std::uint16_t t = m.u16(p70, 0x478493);
                m.w32(kUnits + 0x78u * m.u16(thing_at(t) + 2, 0x4784a3) + 0x61, 0xf, 0x4784b2);
            }
        }
        const std::uint32_t row = 0x9cu * profile;
        for (std::uint32_t j = 0; j < 39; ++j) {
            const std::uint32_t a = 0x587b4b + 0x7628u * k + 11u * j;
            m.w32(a + 1, m.u32(0x4b7d3c + row + 4 * j, 0x4784df), 0x4784e5);
            m.w32(a + 5, 0, 0x4784f0);
        }
        const auto sk = static_cast<std::int32_t>(k);
        if (sk >= 1 && sk <= 8) value_of(evaluate_actions(m, k));  // 0x478506
        return profile;
    });
}

Passage setup_ai_block(Memory& memory, std::span<std::uint8_t> maps, std::uint32_t k, std::uint32_t profile,
                       std::uint8_t flags, std::uint8_t c) {
    return guarded([&] {
        Memory& m = memory;
        const std::uint32_t B = 0x580a80 + 0x7628u * k;
        const std::uint32_t Gk = B + 0x7278;
        for (std::uint32_t g = 0; g < 6; ++g) {  // S1
            const std::uint32_t G = Gk + 0x51u * g;
            m.w32(G + 2, 0xc0, 0x45794f);
            m.w32(G + 6, 0xc0, 0x457959);
            m.w8(G + 0xa, 0x80, 0x457964);
            for (std::uint32_t slot = 0; slot < 0x46; slot += 2) {
                const std::uint32_t n = m.u32(0x4b7ad4 + 0x10u * g, 0x45797c);
                const std::uint16_t t = m.u16(Gk + 0x51u * n + 0xb + slot, 0x457985);
                value_of(flag_op(m, kUnits + 0x78u * m.u16(thing_at(t) + 2, 0x457995) + 0x23, 0x2000000, 2));
                m.w16(Gk + 0x51u * m.u32(0x4b7ad4 + 0x10u * g, 0x4579bb) + 0xb + slot, 0, 0x4579c9);
            }
        }
        m.w32(B + 4, k, 0x457a17);  // S2
        m.w32(B, value_of(set_ai_profile(m, k, profile)), 0x457a22);
        m.w32(B + 0x708a, 0, 0x457a28);  // S3
        m.w32(B + 0x70c7, 0, 0x457a30);
        m.w8(B + 0x7089, 0, 0x457a3f);
        m.w8(B + 8, flags, 0x457a4a);
        for (std::uint32_t a = B + 9; a < B + 0x7089; ++a) m.w8(a, 0, 0x457a5c);
        m.w32(B + 0x75f0, 0, 0x457a9d);
        for (std::uint32_t i = 1; i <= 13; ++i) {
            m.w32(B + 0x708f + 4 * i, 0xffffffffu, 0x457ab8);
            m.w32(B + 0x75f0 + 4 * i, 0xffffffffu, 0x457abe);
        }
        const auto sk = static_cast<std::int32_t>(k);
        const std::uint32_t player = 0x101u * (k - 1);  // P[k] - P[1]
        if ((sk >= 1 && sk <= 8) || sk == 9 || sk == 11) {  // S4
            const auto bits = static_cast<std::uint8_t>(m.u8(0x544194 + player, 0x457aee) | 8);
            m.w8(0x544194 + player, bits, 0x457af8);
            m.w8(0x544194 + player, static_cast<std::uint8_t>(bits & ~4), 0x457b04);
        }
        const auto side = [&] { return m.u8(0x544122 + player, 0x457b37); };
        if ((sk == 9 || sk == 11) && m.u16(0x544192 + player, 0x457b29) == 0 && side() <= 3) {  // S5
            const std::uint8_t subtype = static_cast<std::uint8_t>(0xc + 10 * side());  // jump table 0x457910
            const auto t = static_cast<std::uint16_t>(
                value_of(create_thing(m, maps, subtype, 2, 0, 0, 0, 0, static_cast<std::uint8_t>(k))));
            value_of(unlink(m, maps, t, 0, 0));  // 0x457bcf
            value_of(flag_op(m, thing_at(t) + 0x10, 0x20, 1));  // 0x457bf0
            m.w16(0x544192 + player, t, 0x457bf5);
        }
        if (m.u32(0x4b66ec, 0x457bfc) == 1) {  // S6: the network retag
            for (std::uint32_t x = m.u16(0x5441a5 + player, 0x457c18); x != 0;
                 x = m.u16(thing_at(x) + 0x3d, 0x457cb7)) {
                value_of(flag_op(m, kUnits + 0x78u * m.u16(thing_at(x) + 2, 0x457c32) + 0x23, 0x400, flags & 0x10 ? 1 : 2));
                value_of(flag_op(m, kUnits + 0x78u * m.u16(thing_at(x) + 2, 0x457c78) + 0x23, 0x100, flags & 1 ? 2 : 1));
            }
        }
        m.w8(B + 0x75ef, c, 0x4938ce);  // S7: 0x4938c8
        return 0x7628u * k;
    });
}

Site find_site(Memory& memory, std::uint32_t a, std::uint32_t s) {
    try {
        return site(memory, a, s);
    } catch (const Unmapped& u) {
        Site none;
        none.unported = u.address;
        return none;
    }
}

}  // namespace ww1
