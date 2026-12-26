// Cell passability: WW.EXE 0x425568 (96 callers) with what it calls: the typed cell lookup 0x423e58,
// the event search 0x427864, the car footprint test 0x43bfa0 and the house test 0x44aea8
// (docs/ww1/memory-map.md, "Passability"). checks/ww1/check-passability.py compares it with the original.
//
// The routines read fixed addresses (things 0x5044a0, units 0x4ea7a0, the thing map 0x4f1f28, the
// event queue 0x5425b8 and its count 0x4b3ae4, the unit types 0x4b3c38 and house types 0x4b5e4c),
// so the port reads through Memory, a map of absolute address ranges. A read outside every mapped
// range is reported as unported with the address of the instruction that made it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ww1 {

class Memory {
public:
    void map(std::uint32_t address, std::span<const std::uint8_t> bytes);  // read-only
    void map(std::uint32_t address, std::span<std::uint8_t> bytes);        // writable
    // Little-endian reads and writes; `at` is the original instruction, reported when the address is
    // unmapped (or, for a write, read-only).
    std::uint8_t u8(std::uint32_t address, std::uint32_t at) const;
    std::uint16_t u16(std::uint32_t address, std::uint32_t at) const;
    std::uint32_t u32(std::uint32_t address, std::uint32_t at) const;
    void w8(std::uint32_t address, std::uint8_t value, std::uint32_t at);
    void w16(std::uint32_t address, std::uint16_t value, std::uint32_t at);
    void w32(std::uint32_t address, std::uint32_t value, std::uint32_t at);

private:
    struct Range {
        std::uint32_t address;
        std::span<const std::uint8_t> bytes;
        std::uint8_t* writable;  // null for a read-only range
    };
    void add_range(Range range);
    const Range& lookup(std::uint32_t address, std::uint32_t at) const;
    std::vector<Range> ranges_;
    // First range touching each page, plus one. Indices survive vector
    // growth and copies of a Memory used by verification.
    std::vector<std::vector<std::size_t>> first_;
};

struct Unmapped {
    std::uint32_t address;  // the instruction whose read left the mapped tables
};

struct Passage {
    std::uint32_t value = 0;     // EAX
    std::uint32_t unported = 0;  // nonzero: the read at this instruction is outside the model
};

// 0x425568: EAX mover (low word: a thing index, or -2, -3, -4, -5, -6 for movement classes),
// EDX -> {word x, word y}, BL flag. Returns 1 when the cell can be entered, else 0.
Passage passable(const Memory& memory, std::int16_t mover, std::int16_t x, std::int16_t y, std::uint8_t flag);

// 0x4248e4 with AX worker or zero for preview, DX column and BX row, plain RET.
Passage bridge_site(const Memory& memory, std::int16_t x, std::int16_t y, std::uint16_t worker = 0);
Passage bridge_frame(const Memory& memory, std::uint16_t x, std::uint16_t y);

// 0x4249c8 with AX zero, DX column and BX row, plain RET.
Passage tile_site(const Memory& memory, std::int16_t x, std::int16_t y);

// 0x423e58: AL type, DL x, BL y: the first thing of that type in the cell's chain that covers the
// cell, else 0. 0x427864: AX thing, DL kind: the 1-based event entry, else 0. 0x43bfa0: AX thing,
// DL x, BL y: 0 inside the thing's 2x2 footprint, else 1. 0x44aea8: AX thing, DL x, BL y: 1 on a
// house's door cell or strictly inside its footprint, else 0.
Passage thing_at(const Memory& memory, std::uint8_t type, std::uint8_t x, std::uint8_t y);
Passage find_event(const Memory& memory, std::uint16_t thing, std::uint8_t kind);
Passage outside_footprint(const Memory& memory, std::uint16_t thing, std::uint8_t x, std::uint8_t y);
Passage house_lets_through(const Memory& memory, std::uint16_t thing, std::uint8_t x, std::uint8_t y);

}  // namespace ww1
