#include "core/carry_over.hpp"

#include "core/cars.hpp"
#include "core/heap.hpp"
#include "core/cell_chains.hpp"
#include "core/things.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kCars = 0x4e9800, kHouses = 0x503f28,
                        kUnitTypes = 0x4b3c38, kList = 0x4b26d0, kItemKinds = 0x4b3b08, kCarried = 0x4b6f64,
                        kSlotUnits = 0x4b6f40, kSlotUsed = 0x4b6f20, kSlotUnitRecords = 0x5e14e0,
                        kSlotThingRecords = 0x5e18a0, kSlotItems = 0x5e0ca8;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }

template <typename F>
Passage guarded(F f) {
    try {
        return {f(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

std::uint32_t value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

void fill(Memory& memory, std::uint32_t address, std::uint32_t size, std::uint32_t at) {
    for (std::uint32_t k = 0; k < size; ++k) memory.w8(address + k, 0, at);
}

// 0x49a800 memcpy(EAX dst, EDX src, EBX size)
void copy(Memory& memory, std::uint32_t to, std::uint32_t from, std::uint32_t size, std::uint32_t at) {
    for (std::uint32_t k = 0; k < size; ++k) memory.w8(to + k, memory.u8(from + k, at), at);
}

}  // namespace

static bool hero_category(unsigned category) {
    return category != 12 && category != 1 && category != 11 && category != 13 && category != 4;
}

// 0x469090 reconstructs the roster before 0x46c26c clears the marks.
Passage collect_heroes(Memory& m) {
    return guarded([&]() -> unsigned {
        std::uint32_t keep[8];
        for (unsigned slot = 0; slot < 8; ++slot) {
            keep[slot] = m.u32(0x468f60 + 4 * slot, 0x4690a7);
            if (m.u32(kSlotUsed + 4 * slot, 0x4690b8) && !m.u32(kSlotUnits + 4 * slot, 0x4690c0))
                keep[slot] = 1;
        }
        for (unsigned id = 1; id < 2048; ++id) {
            const auto t = thing(id);
            if (m.u8(t + 1, 0x4690e4) != 2) continue;
            const auto record = [&] { return kUnits + 120 * m.u16(t + 2, 0x469169); };
            const auto status = m.u8(record() + 21, 0x469102);
            if (status == 2 || status == 3) {
                fill(m, record(), 120, 0x46913a);
                fill(m, t, 124, 0x469156);
            }
            // The original re-reads the link even after clearing the thing.
            const auto u = record();
            if (const auto tag = m.u8(u + 83, 0x469173)) {
                const auto category = m.u8(kUnitTypes + 32 * m.u8(t, 0x469182), 0x46918b);
                if (hero_category(category)) {
                    if (tag > 8) throw Unmapped{0x4691cf};
                    const unsigned slot = tag - 1;
                    keep[slot] = 1;
                    const auto items = kSlotItems + 248 * slot;
                    copy(m, items, thing(m.u16(u + 22, 0x4691de)), 124, 0x4691f8);
                    copy(m, items + 124, thing(m.u16(u + 24, 0x46920b)), 124, 0x469234);
                    copy(m, kSlotUnitRecords + 120 * slot, u, 120, 0x469261);
                    copy(m, kSlotThingRecords + 124 * slot, t, 124, 0x469292);
                    m.w32(kSlotUsed + 4 * slot, 1, 0x4692b5);
                    m.w8(kSlotUnitRecords + 120 * slot + 83, 0, 0x4692cf);
                    fill(m, u, 120, 0x4692dc);
                    fill(m, t, 124, 0x4692f3);
                }
            }
            const auto player = m.u8(0x4b342c, 0x4692fe);
            if (id == m.u16(0x544192 + 257 * (player - 1), 0x46930e)) {
                const auto leader = record();
                copy(m, 0x5e0bb0, thing(m.u16(leader + 22, 0x469333)), 124, 0x46934d);
                copy(m, 0x5e0c2c, thing(m.u16(leader + 24, 0x469360)), 124, 0x46937a);
                copy(m, 0x5e1468, leader, 120, 0x4693a3);
                copy(m, 0x5e1c80, t, 124, 0x4693b4);
                fill(m, leader, 120, 0x4693d8);
                fill(m, t, 124, 0x4693ee);
            }
        }
        for (unsigned slot = 0; slot < 8; ++slot) {
            if (keep[slot]) continue;
            m.w32(kSlotUsed + 4 * slot, 0, 0x469424);
            fill(m, kSlotUnitRecords + 120 * slot, 120, 0x46943c);
            fill(m, kSlotThingRecords + 124 * slot, 124, 0x46945a);
        }
        return 0;
    });
}

// 0x4699d4 advances before testing. The starting index terminates the
// search even if it no longer contains a unit.
Passage cycle_hero(Memory& m, unsigned step) {
    return guarded([&]() -> unsigned {
        const auto start = m.u32(0x4b6f14, 0x4699da);
        auto id = start;
        for (;;) {
            id = static_cast<std::int32_t>(id + step) % 2048;
            m.w32(0x4b6f14, id, 0x4699fa);
            if (id == static_cast<std::uint16_t>(start)) return id;
            const auto t = thing(id);
            if (m.u8(t + 1, 0x469a12) != 2) continue;
            const auto player = m.u8(0x4b342c, 0x469a25);
            if (m.u8(t + 24, 0x469a1f) != player || !(m.u8(t + 16, 0x469a2f) & 128)) continue;
            const auto race = m.u8(0x544122 + 257 * (player - 1), 0x469a45);
            if (value(race_of(m, id)) != race) continue;
            if (hero_category(m.u8(kUnitTypes + 32 * m.u8(t, 0x469a63), 0x469a71))) return id;
        }
    });
}

Passage place_hero(Memory& m, Heap& heap) {
    return guarded([&]() -> unsigned {
        const auto id = m.u32(0x4b6f14, 0x469ab1);
        if (!id) return 0;
        auto slot = m.u32(0x4b6f18, 0x469abe);
        if (slot == 0xffffffff) {
            for (slot = 0; slot < 8 && m.u32(kSlotUsed + 4 * slot, 0x469ae0); ++slot) {}
            if (slot == 8) return 0;
        }
        const auto t = thing(id);
        const auto index = m.u16(t + 2, 0x469b7c);
        const auto u = kUnits + 120 * index;
        const auto saved_t = kSlotThingRecords + 124 * slot;
        const auto saved_u = kSlotUnitRecords + 120 * slot;
        const auto items = kSlotItems + 248 * slot;
        if (!m.u32(kSlotUsed + 4 * slot, 0x469b68)) {
            copy(m, items, thing(m.u16(u + 22, 0x469b8c)), 124, 0x469bac);
            copy(m, items + 124, thing(m.u16(u + 24, 0x469bd1)), 124, 0x469bf1);
            copy(m, saved_u, u, 120, 0x469c27);
            copy(m, saved_t, t, 124, 0x469c4c);
            fill(m, u, 120, 0x469c85);
            fill(m, t, 124, 0x469cb1);
            m.w8(saved_u + 83, 0, 0x469cc0);
            if (value(cycle_hero(m, 1)) == id) m.w32(0x4b6f14, 0, 0x469ce4);
        } else {
            const auto old_u = value(calloc_41056c(m, heap, 120));
            const auto old_t = value(calloc_41056c(m, heap, 124));
            const auto first = value(calloc_41056c(m, heap, 124));
            const auto second = value(calloc_41056c(m, heap, 124));
            copy(m, first, items, 124, 0x469d4c);
            copy(m, second, items + 124, 124, 0x469d5b);
            copy(m, old_u, saved_u, 120, 0x469d6d);
            copy(m, old_t, saved_t, 124, 0x469d7d);
            copy(m, saved_u, u, 120, 0x469db3);
            copy(m, saved_t, t, 124, 0x469dd8);
            copy(m, items, thing(m.u16(u + 22, 0x469dfd)), 124, 0x469e1d);
            copy(m, items + 124, thing(m.u16(u + 24, 0x469e42)), 124, 0x469e62);
            copy(m, u, old_u, 120, 0x469e85);
            copy(m, t, old_t, 124, 0x469ea6);
            // Both allocations precede either item copy. An item ID of
            // zero still addresses thing zero in the original.
            if (m.u16(u + 22, 0x469eab) == 0x801)
                m.w16(u + 22, value(new_thing(m, m.u8(first + 1, 0x469ebc))), 0x469ec4);
            if (m.u16(u + 24, 0x469edd) == 0x801)
                m.w16(u + 24, value(new_thing(m, m.u8(second + 1, 0x469eee))), 0x469ef6);
            copy(m, thing(m.u16(u + 22, 0x469f11)), first, 124, 0x469f30);
            copy(m, thing(m.u16(u + 24, 0x469f37)), second, 124, 0x469f56);
            for (auto address : {old_u, old_t, first, second}) heap.free(address);
            m.w16(u, id, 0x469f8b);
            m.w16(t + 2, index, 0x469f9d);
        }
        m.w32(kSlotUsed + 4 * slot, 1, 0x469fac);
        m.w32(kSlotUnits + 4 * slot, 0, 0x469fb3);
        m.w32(0x4b6f18, 0xffffffff, 0x469fba);
        return 0;
    });
}

Passage free_house(const Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        std::uint16_t h = 1;  // 0x44b914: tests 1..199, stops with h = 200
        while (h < 200 && memory.u16(kHouses + h * 7u, 0x44b923) != 0) ++h;
        return memory.u16(kHouses + h * 7u, 0x44b93b) == 0 ? h : 0;
    });
}

Passage new_thing(Memory& memory, std::uint8_t type) {
    return guarded([&]() -> std::uint32_t {
        std::uint16_t t = 1;  // 0x424271: tests 1..0x800, stops with t = 0x801
        while (t <= 0x800 && memory.u8(thing(t) + 1, 0x424281) != 0) ++t;
        if (memory.u8(thing(t) + 1, 0x424299) != 0) return 0;
        fill(memory, thing(t), 0x7c, 0x4242bc);
        memory.w8(thing(t) + 1, type, 0x4242ca);
        const std::uint16_t head = memory.u16(kList, 0x4242d0);
        memory.w16(thing(t) + 0x4d, head, 0x4242d9);
        memory.w16(thing(t) + 0x4b, 0, 0x4242e9);
        memory.w16(thing(head) + 0x4b, t, 0x4242f0);
        memory.w16(kList, t, 0x4242fd);
        switch (type) {  // 0x424311, table 0x424244
        case 1: {
            const auto h = static_cast<std::uint16_t>(value(free_house(memory)));  // 0x424319
            memory.w16(thing(t) + 2, h, 0x42431e);
            memory.w16(kHouses + h * 7u, t, 0x424336);
            break;
        }
        case 2:
        case 8: {
            const auto u = static_cast<std::uint16_t>(value(free_unit(memory)));  // 0x42434a
            memory.w16(thing(t) + 2, u, 0x424360);
            memory.w16(kUnits + u * 0x78u, t, 0x42436f);
            break;
        }
        case 3: {
            const auto c = static_cast<std::uint16_t>(value(free_car(memory)));  // 0x424382
            memory.w16(thing(t) + 2, c, 0x424387);
            memory.w16(kCars + c * 0x28u, t, 0x42439f);
            break;
        }
        default:
            break;
        }
        return t;
    });
}

Passage new_item(Memory& memory, std::uint8_t subtype, std::uint8_t x, std::uint8_t y, std::uint16_t word) {
    return guarded([&]() -> std::uint32_t {
        const auto t = static_cast<std::uint16_t>(value(new_thing(memory, 6)));  // 0x426d13
        if (t == 0) return 0;
        memory.w8(thing(t), subtype, 0x426d4f);
        memory.w16(thing(t) + 0x19, word, 0x426d56);
        memory.w8(thing(t) + 8, memory.u8(kItemKinds + 2u * subtype, 0x426d66), 0x426d6d);
        memory.w32(thing(t) + 0xa, 0x800100e2U, 0x426d74);
        memory.w16(thing(t) + 6, y, 0x426d8c);
        memory.w16(thing(t) + 4, x, 0x426d94);
        return t;
    });
}

Passage restore_unit(Memory& memory, std::uint32_t slot, std::uint16_t t, std::uint32_t mode) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t T = thing(t);
        const std::uint16_t unit = memory.u16(T + 2, 0x4694a1);
        const std::uint16_t x = memory.u16(T + 4, 0x4694b1);
        const std::uint16_t y = memory.u16(T + 6, 0x4694b8);
        const std::uint16_t next = memory.u16(T + 0xe, 0x4694c7);
        const std::uint32_t U = kUnits + unit * 0x78u;
        if (mode != 0) {
            copy(memory, U, 0x5e1468, 0x78, 0x4694f9);
            copy(memory, T, 0x5e1c80, 0x7c, 0x46954b);
        } else {
            copy(memory, U, kSlotUnitRecords + slot * 0x78, 0x78, 0x469528);
            copy(memory, T, kSlotThingRecords + slot * 0x7c, 0x7c, 0x46954b);
        }
        const bool first = memory.u16(U + 0x16, 0x46955d) != 0;
        const bool second = memory.u16(U + 0x18, 0x46957c) != 0;
        if (mode == 0) memory.w8(kSlotUnitRecords + slot * 0x78 + 0x53, static_cast<std::uint8_t>(slot), 0x4695a4);
        memory.w16(T + 2, unit, 0x4695c0);
        memory.w16(T + 6, y, 0x4695c9);
        memory.w8(T + 9, 0, 0x4695d0);
        memory.w8(T + 8, 0, 0x4695d6);
        memory.w16(T + 4, x, 0x4695e0);
        memory.w16(T + 0xe, next, 0x4695eb);
        memory.w8(T + 0x26, 0, 0x4695f4);
        memory.w8(T + 0x1b, 0, 0x469601);
        memory.w32(T + 0x14, 0, 0x46960e);
        memory.w32(T + 0x10, 0xc0, 0x469634);
        fill(memory, T + 0x19, 0x7c - 0x19, 0x46963f);
        memory.w16(U, t, 0x46965e);
        memory.w8(U + 0x15, 0, 0x469665);
        memory.w16(U + 2, 0, 0x46966d);
        memory.w32(U + 4, 0, 0x469676);
        memory.w32(U + 8, 0, 0x46967c);
        memory.w32(U + 0x1f, 0, 0x469682);
        const std::uint8_t bits = memory.u8(U + 0x24, 0x46968a);
        memory.w8(U + 0x28, 0, 0x469690);
        const std::uint32_t type = kUnitTypes + memory.u8(T, 0x469699) * 0x20u;
        memory.w8(U + 0x24, bits & 0xc7, 0x46969f);
        memory.w16(U + 0x10, memory.u16(type + 1, 0x4696ae), 0x4696bb);
        memory.w8(U + 0x12, memory.u8(type + 0x12, 0x4696b5), 0x4696c2);
        if (mode == 0) memory.w8(U + 0x53, static_cast<std::uint8_t>(slot + 1), 0x4696d2);
        // the two carried items: U.+0x16 from record 2k (0x5e0bb0), U.+0x18 from 2k+1 (0x5e0c2c)
        const auto item = [&](std::uint32_t field, std::uint32_t record, std::uint32_t at) {
            const std::uint32_t unit_now = kUnits + memory.u16(T + 2, at) * 0x78u;
            memory.w16(unit_now + field, 0, at);
            const std::uint8_t subtype = memory.u8(record, at);
            if (memory.u8(kCarried + subtype, at) == 0) return;
            const auto made = static_cast<std::uint16_t>(value(new_item(memory, subtype, 0, 0, memory.u16(record + 0x19, at))));
            const std::uint32_t unit_after = kUnits + memory.u16(T + 2, at) * 0x78u;
            memory.w16(unit_after + field, made, at);
            value(flag_op(memory, thing(memory.u16(unit_after + field, at)) + 0x10, 0x20, 1));
        };
        if (first) item(0x16, mode == 0 ? kSlotItems + slot * 0xf8 : 0x5e0bb0, 0x469717);
        if (second) item(0x18, mode == 0 ? kSlotItems + (slot * 2 + 1) * 0x7c : 0x5e0c2c, 0x4697cc);
        if (mode != 0) return slot;
        ++slot;  // 0x46984d
        while (static_cast<std::int32_t>(slot) < 8 && memory.u32(kSlotUnits + 4 * slot, 0x46985e) == 0) ++slot;
        return slot;
    });
}

Passage place_carried(Memory& memory, std::span<std::uint8_t> maps) {
    return guarded([&] {
        std::uint32_t slot = 0;
        for (; slot < 8; ++slot) {  // 0x469897
            if (memory.u32(kSlotUnits + 4 * slot, 0x469897) != 0) break;
            if (memory.u32(kSlotUsed + 4 * slot, 0x4698a1) != 0) {
                const std::uint8_t subtype = memory.u8(kSlotThingRecords + slot * 0x7c, 0x4698ab);
                memory.w16(kSlotUnitRecords + slot * 0x78 + 0x10, memory.u16(kUnitTypes + subtype * 0x20u + 1, 0x4698b4),
                           0x4698bb);
            }
        }
        for (std::uint16_t t = 1; t < 0x800; ++t) {  // 0x4698d8
            const std::uint8_t mark = memory.u8(thing(t) + 0x18, 0x4698e1);
            if (mark < 0x5a || mark > 0x64) continue;
            if (slot != 8) {
                slot = value(restore_unit(memory, slot, t, 0));  // 0x469904
                continue;
            }
            value(unlink(memory, maps, t, memory.u8(thing(t) + 4, 0x469917), memory.u8(thing(t) + 6, 0x469911)));
            const std::uint16_t unit = memory.u16(thing(t) + 2, 0x469922);
            if (unit < 0xff) fill(memory, kUnits + unit * 0x78u, 0x78, 0x46994b);
            fill(memory, thing(t), 0x7c, 0x469970);
        }
        for (std::uint32_t k = 0; k < 8; ++k) {  // 0x469996
            if (memory.u32(kSlotUsed + 4 * k, 0x469996) == 0) continue;
            const std::uint32_t U = kSlotUnitRecords + k * 0x78;
            if (memory.u16(U + 0x16, 0x46999e) != 0) memory.w16(U + 0x16, 0x801, 0x4699a7);
            if (memory.u16(U + 0x18, 0x4699ae) != 0) memory.w16(U + 0x18, 0x801, 0x4699b7);
        }
        return 0U;
    });
}

Passage create_thing(Memory& memory, std::span<std::uint8_t> maps, std::uint8_t subtype, std::uint8_t kind,
                     std::uint16_t word, std::uint8_t x, std::uint8_t y, std::uint8_t b14, std::uint8_t owner) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t eax = value(new_thing(memory, kind));  // 0x42c773
        const auto t = static_cast<std::uint16_t>(eax);
        if (t == 0) throw Unmapped{0x42ca94};  // the "no free thing" message: 0x41094c, then 0x4183cc
        const std::uint32_t T = thing(t);
        const auto unit = [&](std::uint32_t pc) { return kUnits + 0x78u * memory.u16(T + 2, pc); };
        const std::uint32_t U = unit(0x42c7ab);  // EBP: the unit before anything changes
        memory.w16(T + 0x19, word, 0x42c7bd);
        memory.w8(T, subtype, 0x42c7ce);
        const std::uint32_t UT = kUnitTypes + 0x20u * subtype;
        const std::uint32_t U1 = unit(0x42c7d9);
        memory.w16(U1 + 0x10, memory.u16(UT + 1, 0x42c7fc), 0x42c800);
        memory.w32(T + 0xa, memory.u32(UT + 0x13, 0x42c80a), 0x42c80f);
        value(link(memory, maps, t, x, y));  // 0x42c820
        memory.w8(unit(0x42c827) + 0x14, b14, 0x42c83a);
        memory.w16(T + 4, x, 0x426db2);  // 0x426da4 from {word x, word y}
        memory.w16(T + 6, y, 0x426dbe);
        memory.w8(T + 0x18, owner, 0x42c855);
        value(set_unit_state(memory, t, 0));  // 0x42c860
        value(flag_op(memory, unit(0x42c867) + 0x23, 0x1000, 2));  // 0x42c88b
        memory.w16(unit(0x42c892) + 2, 0, 0x42c8a3);
        memory.w8(U + 0x13, memory.u8(UT + 0xa, 0x42c8ab), 0x42c8ae);
        memory.w8(U + 0x1b, memory.u8(UT + 0x10, 0x42c8b1), 0x42c8b4);
        memory.w8(U + 0x1c, memory.u8(UT + 0xf, 0x42c8b7), 0x42c8ba);
        memory.w8(U + 0x1d, memory.u8(UT + 3, 0x42c8bd), 0x42c8c0);
        const std::uint8_t e = memory.u8(UT + 0xe, 0x42c8c3);
        memory.w16(U + 0xc, 0xc0, 0x42c8c6);
        memory.w16(U + 0xe, 0xc0, 0x42c8cc);
        memory.w8(U + 0x1e, e, 0x42c8d2);
        if (memory.u8(UT, 0x42c8d5) == 0xc && memory.u8(UT + 0x12, 0x42c8da) != 0) memory.w8(U + 0x27, 0xff, 0x42c8e0);
        const std::uint32_t player = 0x101u * (static_cast<std::uint32_t>(owner) - 1);  // P[owner] - P[1]
        const bool shown = owner == memory.u8(0x4b342c, 0x42c8e8) ||
                           ((memory.u8(0x544194 + player, 0x42c8fe) & 8) && memory.u32(0x61254c, 0x42c908) != 0);
        value(flag_op(memory, T + 0x10, 0x80000000u, shown ? 1 : 2));  // 0x42c94f
        if (memory.u8(0x544194 + player, 0x42c960) & 0x20) {
            const std::uint8_t c = memory.u8(UT, 0x42c96a);
            if (c != 0xc && c != 0xd && c != 0xb) memory.w32(T + 0xa, memory.u32(UT + 0x13, 0x42c980) + 0x2a, 0x42c98d);
        }
        const std::uint32_t c = memory.u8(kUnitTypes + 0x20u * memory.u8(T, 0x42c9a5), 0x42c9ae);
        const auto append = [&](std::uint32_t head, std::uint32_t back, std::uint32_t next, std::uint32_t at) {
            if (memory.u16(head, at) != 0) {
                const std::uint16_t tail = memory.u16(head + 2, at + 0xc);
                memory.w16(thing(tail) + next, t, at + 0x1a);
                memory.w16(T + back, tail, at + 0x24);
                memory.w16(head + 2, t, at + 0x2b);
                memory.w16(T + next, 0, at + 0x32);
            } else {
                memory.w16(head, t, at + 0x3b);
                memory.w16(head + 2, t, at + 0x42);
            }
        };
        append(0x5441a5 + player, 0x3b, 0x3d, 0x42c9c3);  // the unit list P.+0x83 / +0x85
        // the class list P.+0x87 + 4c / +0x89 + 4c (the same steps, in this order)
        const std::uint32_t head = 0x5441a9 + player + 4 * c;
        if (memory.u16(head, 0x42ca23) != 0) {
            const std::uint16_t tail = memory.u16(head + 2, 0x42ca2f);
            memory.w16(thing(tail) + 0x41, t, 0x42ca3d);
            memory.w16(head + 2, t, 0x42ca51);
            memory.w16(T + 0x3f, tail, 0x42ca5a);
            memory.w16(T + 0x41, 0, 0x42ca62);
        } else {
            memory.w16(head, t, 0x42ca6c);
            memory.w16(head + 2, t, 0x42ca73);
        }
        return eax;
    });
}

}  // namespace ww1
