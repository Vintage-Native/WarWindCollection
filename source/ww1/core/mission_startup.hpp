// The mission startup 0x447058 (TASKS 2.1h, 2.1i), run after a level loads (docs/ww1/mission-startup.md).
// Ported: all of it, phases 0-7 (0x447058-0x44898f). checks/ww1/check-startup.py compares it with the
// original, stopped at its return.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>

#include "core/crt.hpp"
#include "core/passability.hpp"

namespace ww1 {

// 0x447058's 0xa90-byte stack frame, as far as the routine's own stores define it. Locals the routine
// reads before writing (side[owner] is never initialised) hold whatever the caller's stack held: a
// read of a byte not written yet, or outside the frame, is reported as unported at its instruction.
class StartupFrame {
public:
    static constexpr std::size_t kSize = 0xa90;
    void w8(std::int64_t offset, std::uint8_t value, std::uint32_t at);
    void w32(std::int64_t offset, std::uint32_t value, std::uint32_t at);
    std::uint8_t u8(std::int64_t offset, std::uint32_t at) const;
    std::uint32_t u32(std::int64_t offset, std::uint32_t at) const;
    bool known(std::size_t offset) const { return known_[offset]; }
    std::uint8_t byte(std::size_t offset) const { return bytes_[offset]; }

private:
    std::array<std::uint8_t, kSize> bytes_{};
    std::array<bool, kSize> known_{};
};

// 0x451918: AX thing: 1 when its subtype is 2, 4, 6, 8 or 9, or its T.+0x10 bit 7 is clear; else 0.
Passage kind_list_skips(const Memory& memory, std::uint16_t thing);

// 0x448fe0, which the loader 0x446a20 calls after 0x447058: [0x4b48c4] = 0, then for things 0..0x7ff
// while the count is below 11, each unit (type 2) of class 0xb that 0x451918 does not skip adds its
// subtype to the dword list at 0x57f1b0 unless the list has it; the count is [0x4b48c4].
Passage list_kinds(Memory& memory);

class MissionStartup {
public:
    // `pump` stands for 0x4157a4 (PeekMessage / TranslateMessage / DispatchMessage), called once per
    // thing in phases 2 and 3; it may be empty. `memory` maps the game's tables and globals.
    MissionStartup(Memory& memory, std::span<std::uint8_t> maps, WatcomRand& rand, std::function<void()> pump);

    // Phases 0-2b: players numbered, orphan units cleared, the first pass over the things, then (single
    // player) 0x469884. Stops where the original reaches 0x447577.
    Passage phases_0_to_2();

    // Phases 0-2b, then phase 3 (0x447577-0x448621): the second pass over the things (records set up
    // by type, owners' counts, the global list 0x4b26d0 and the player lists). Stops at 0x448627.
    Passage phases_0_to_3();

    // The whole routine: phases 0-3, then phase 4 (0x448627: units get into cars on their cells,
    // carried things are marked off the map), 5 (0x4487f2: thing-map words &= 0xf800), 6 (0x44882b:
    // the global list's chain links cleared) and 7 (0x448866: the list relinked into the cell chains).
    Passage phases_0_to_7();

    const StartupFrame& frame() const { return frame_; }

private:
    void phase_0_and_1();
    void phase_2(std::uint16_t thing);
    void phase_3(std::uint16_t thing);
    void phase_4(std::uint16_t thing);
    void phase_7(std::uint16_t thing);
    bool phase_3_unit(std::uint16_t thing);
    bool phase_3_house(std::uint16_t thing);
    void phase_3_type6(std::uint16_t thing);
    void phase_3_type8(std::uint16_t thing);
    void append(std::uint32_t head, std::uint16_t thing, std::uint32_t next, std::uint32_t back, std::uint32_t at);
    void zero_unit(std::uint32_t unit, std::uint32_t at);
    void flag(std::uint32_t address, std::uint32_t bits, std::uint8_t op);
    std::uint32_t unit_of(std::uint32_t thing_address, std::uint32_t at) const;

    Memory& m_;
    std::span<std::uint8_t> maps_;
    WatcomRand& rand_;
    std::function<void()> pump_;
    StartupFrame frame_;
};

}  // namespace ww1
