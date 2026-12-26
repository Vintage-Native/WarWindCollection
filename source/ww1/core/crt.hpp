// The parts of WW.EXE's Watcom C runtime that game rules depend on.
//
// rand / srand: 0x49a7cc / 0x49a7f0 (docs/ww1/memory-map.md, "Watcom CRT"). The state lives in the
// thread's CRT block at +0x0c (0x49a7c2) and starts at 1 (0x49e15e). WW.EXE runs its game code on
// the main thread, so one state serves the whole game.
#pragma once

#include <cstdint>

namespace ww1 {

class WatcomRand {
public:
    // 0x49a7f0: srand(EAX) stores the seed as the state.
    void seed(std::uint32_t value) { state_ = value; }

    // 0x49a7cc: state = state * 0x41c64e6d + 0x3039 (32-bit wrap); returns bits 16-30.
    int next() {
        state_ = state_ * 0x41c64e6dU + 0x3039U;
        return static_cast<int>((state_ >> 16) & 0x7fffU);
    }

    std::uint32_t state() const { return state_; }

private:
    std::uint32_t state_ = 1;  // 0x49e15e
};

}  // namespace ww1
