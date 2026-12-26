#include "core/boarding.hpp"

#include "core/cell_chains.hpp"
#include "core/pass_maps.hpp"
#include "core/things.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kCars = 0x4e9800, kUnitTypes = 0x4b3c38,
                        kPlayers = 0x544122, kLocalPlayer = 0x4b342c, kNetwork = 0x61254c;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }
std::uint32_t player(std::int32_t p) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(kPlayers) + p * 0x101); }

template <typename F>
Passage guarded(F f) {
    try {
        return {f(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

void check(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
}

}  // namespace

static bool search_exit(Memory& m, std::span<std::uint8_t> maps, unsigned owner, unsigned id,
                        unsigned x, unsigned y, unsigned direction) {
    const auto take = [](Passage p) { check(p); return p.value; };
    const auto count = m.u16(0x4b48ac, 0x43ce70);
    if (count == 50) return false;
    for (unsigned i = 0; i < count; ++i)
        if (m.u16(0x5568b0 + 4 * i, 0x43ce86) == x && m.u16(0x5568b2 + 4 * i, 0x43ce98) == y)
            return false;
    m.w16(0x5568b0 + 4 * count, x, 0x43cec5);
    m.w16(0x5568b2 + 4 * count, y, 0x43cedd);
    m.w16(0x4b48ac, count + 1, 0x43cee9);
    const auto place = [&](unsigned col, unsigned row, bool first) {
        take(link(m, maps, id, col, row));
        const auto t = thing(id);
        m.w16(t + 4, col, 0x426db2);
        m.w16(t + 6, row, 0x426dbe);
        if (first) m.w8(kUnits + 120 * m.u16(t + 2, 0x43cfe1) + 20, direction, 0x43cff3);
        take(flag_op(m, t + 16, 32, 2));
        take(stow_unit(m, maps, id));
        return true;
    };
    if (take(passable(m, -1, x, y, 0)) && !take(thing_at(m, 1, x, y)))
        return place(x, y, true);
    for (unsigned i = 0; i < 8; ++i) {
        const auto delta = 0x4b3ac4 + 4 * ((direction + i) & 7);
        const auto col = static_cast<std::uint16_t>(x + m.u16(delta, 0x43d043));
        const auto row = static_cast<std::uint16_t>(y + m.u16(delta + 2, 0x43d03b));
        if (!take(passable(m, -1, col, row, 0))) continue;
        // 0x43d085 reloads the entrance bytes even after moving the candidate.
        if (take(thing_at(m, 1, x, y))) continue;
        return place(col, row, false);
    }
    // 0x43d120..0x43d1ba. The first occupant found decides whether
    // the search can continue, even when a friendly car is underneath.
    auto occupant = take(thing_at(m, 2, x, y));
    if (!occupant) occupant = take(thing_at(m, 3, x, y));
    if (!occupant) occupant = take(thing_at(m, 1, x, y));
    if (!occupant || m.u8(thing(occupant) + 24, 0x43d1a3) != owner) return false;
    for (unsigned i = 0; i < 8; ++i) {
        const auto delta = 0x4b3ac4 + 4 * ((direction + i) & 7);
        // 0x43d20a passes byte coordinates and reset zero. Failed
        // branches leave their visited positions in the shared table.
        const auto col = static_cast<std::uint8_t>(x + m.u16(delta, 0x43d1db));
        const auto row = static_cast<std::uint8_t>(y + m.u16(delta + 2, 0x43d1cd));
        if (search_exit(m, maps, owner, id, col, row, direction)) return true;
    }
    return false;
}

bool place_at_exit(Memory& m, std::span<std::uint8_t> maps, unsigned owner, unsigned id,
                   unsigned x, unsigned y, unsigned direction) {
    m.w16(0x4b48ac, 0, 0x43ce69);
    return search_exit(m, maps, owner, id, x, y, direction);
}

Passage stow_unit(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t t) {
    return guarded([&] {
        const std::uint32_t T = thing(t);
        check(flag_op(memory, T + 0x10, 2, 2));  // 0x43a6a2
        const std::uint16_t back = memory.u16(T + 0x47, 0x43a6a7);
        if (back != 0) memory.w16(thing(back) + 0x49, memory.u16(T + 0x49, 0x43a6c2), 0x43a6c9);
        const std::uint16_t forward = memory.u16(T + 0x49, 0x43a6e3);
        if (forward != 0) memory.w16(thing(forward) + 0x47, memory.u16(T + 0x47, 0x43a6fe), 0x43a705);
        memory.w16(T + 0x47, 0, 0x43a723);
        const auto unit = [&](std::uint32_t at) { return kUnits + memory.u16(T + 2, at) * 0x78u; };
        memory.w16(T + 0x49, 0, 0x43a731);
        if (memory.u8(unit(0x43a72a) + 0x15, 0x43a742) == 0x6b) {  // the 2 and 3 tests after it never hold
            check(flag_op(memory, T + 0x10, 8, 2));                  // 0x43a76b
            check(set_unit_state(memory, t, 0));                     // 0x43a774
            check(flag_op(memory, unit(0x43a779) + 0x23, 0x1000, 2));  // 0x43a7a2
        }
        const std::uint8_t state = memory.u8(unit(0x43a7bc) + 0x15, 0x43a7cd);
        if (state != 2 && state != 3) {
            const std::uint8_t kind = state == 0 ? memory.u8(kUnitTypes + memory.u8(T, 0x43a7e3) * 0x20u + 0x11, 0x43a7ec) : 0;
            memory.w8(T + 8, kind, 0x43a7f2);
        }
        const auto x = static_cast<std::int16_t>(memory.u16(T + 4, 0x43a80e));
        const auto y = static_cast<std::int16_t>(memory.u16(T + 6, 0x43a816));
        check(refresh_cell(memory, maps, x, y));                                   // 0x416098
        check(refresh_footprints(memory, maps, FootprintMap::mover_minus6, x, y));  // 0x416150
        check(refresh_footprints(memory, maps, FootprintMap::mover_minus2, x, y));  // 0x4165bc
        check(refresh_footprints(memory, maps, FootprintMap::mover_minus3, x, y));  // 0x416a28
        return 0U;
    });
}

Passage board(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t car, std::uint16_t unit) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t T = thing(car);
        const std::uint32_t c = kCars + memory.u16(T + 2, 0x43c024) * 0x28u;
        if (memory.u8(T + 0x10, 0x43c03e) & 2) return 0;
        const std::uint8_t seats = memory.u8(T, 0x43c047) == 4 ? 2 : 4;
        for (std::uint8_t k = 0; k < seats; ++k) {
            if (memory.u16(c + 0xc + 2u * k, 0x43c06c) != 0) continue;
            memory.w16(c + 0xc + 2u * k, unit, 0x43c078);
            check(stow_unit(memory, maps, unit));  // 0x43c07c
            memory.w8(T + 8, 1, 0x43c08d);
            return 1;
        }
        return 0;
    });
}

Passage change_owner(Memory& memory, std::uint16_t t, std::int16_t from, std::int16_t to) {
    return guarded([&] {
        if (from == to) return 0U;
        const std::uint32_t T = thing(t);
        const auto link = [&](std::uint32_t thing_index, std::uint32_t field, std::uint32_t at) {
            return memory.u16(thing(thing_index) + field, at);
        };
        if (from >= 0 && from <= 11) {
            const std::uint32_t P = player(from);
            if (t == memory.u16(P + 0x7b, 0x43b8c9)) memory.w16(P + 0x7b, link(t, 0x3d, 0x43b8de), 0x43b8e6);
            const std::uint16_t tail_b = memory.u16(P + 0x7d, 0x43b8f7);
            if (t == tail_b) memory.w16(P + 0x7d, link(tail_b, 0x3b, 0x43b90f), 0x43b917);
            if (const std::uint16_t back = link(t, 0x3b, 0x43b931); back != 0)
                memory.w16(thing(back) + 0x3d, link(t, 0x3d, 0x43b952), 0x43b959);
            if (const std::uint16_t forward = link(t, 0x3d, 0x43b973); forward != 0)
                memory.w16(thing(forward) + 0x3b, link(t, 0x3b, 0x43b992), 0x43b999);
            if (t == memory.u16(P + 0x77, 0x43b9aa)) memory.w16(P + 0x77, link(t, 0x39, 0x43b9bf), 0x43b9c7);
            const std::uint16_t tail_a = memory.u16(P + 0x79, 0x43b9d8);
            if (t == tail_a) memory.w16(P + 0x7d, link(tail_a, 0x37, 0x43b9f0), 0x43b9f8);  // +0x7d, not +0x79
            if (const std::uint16_t back = link(t, 0x37, 0x43ba12); back != 0)
                memory.w16(thing(back) + 0x39, link(t, 0x39, 0x43ba31), 0x43ba38);
            if (const std::uint16_t forward = link(t, 0x39, 0x43ba52); forward != 0)
                memory.w16(thing(forward) + 0x37, link(t, 0x37, 0x43ba73), 0x43ba7a);
        }
        memory.w16(T + 0x3d, 0, 0x43ba8f);
        memory.w16(T + 0x3b, 0, 0x43ba97);
        memory.w16(T + 0x39, 0, 0x43ba9f);
        memory.w16(T + 0x37, 0, 0x43baa9);
        bool mine = to == static_cast<std::int32_t>(memory.u8(kLocalPlayer, 0x43bab1)) - 1;
        if (!mine)
            mine = (memory.u8(player(to - 1) + 0x72, 0x43bac7) & 8) != 0 && memory.u32(kNetwork, 0x43bad1) != 0;
        check(flag_op(memory, T + 0x10, 0x80000000U, mine ? 1 : 2));  // 0x43bb11
        if (to >= 0 && to <= 11) {
            const std::uint32_t P = player(to);
            if (memory.u16(P + 0x7b, 0x43bb33) != 0) {
                memory.w16(thing(memory.u16(P + 0x7d, 0x43bb3f)) + 0x3d, t, 0x43bb52);
                memory.w16(T + 0x3b, memory.u16(P + 0x7d, 0x43bb68), 0x43bb6f);
            } else {
                memory.w16(P + 0x7b, t, 0x43bb78);
            }
            memory.w16(P + 0x7d, t, 0x43bb7f);
            if (memory.u16(P + 0x77, 0x43bb90) != 0) {
                memory.w16(thing(memory.u16(P + 0x79, 0x43bb9c)) + 0x39, t, 0x43bbaf);
                memory.w16(T + 0x37, memory.u16(P + 0x79, 0x43bbbe), 0x43bbc5);
            } else {
                memory.w16(P + 0x77, t, 0x43bbcf);
            }
            memory.w16(P + 0x79, t, 0x43bbd6);
        }
        return 0U;
    });
}

}  // namespace ww1
