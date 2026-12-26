// Text formatting: the Watcom CRT sprintf 0x49a559 (cdecl) as WW.EXE uses it (docs/ww1/memory-map.md,
// "Watcom CRT"). Each argument is one 32-bit stack slot: an integer, or for %s a string (null: a null
// pointer). checks/ww1/check-format.py compares the result with the original for every conversion the
// game's formats use and the edge cases around them.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ww1 {

struct FormatArg {
    std::uint32_t value = 0;           // the slot's value (%d, %u, %x, %c, ...)
    const char* text = nullptr;        // %s: the string the slot points to; null for a null pointer
};

std::string format(std::string_view pattern, std::span<const FormatArg> args);

}  // namespace ww1
