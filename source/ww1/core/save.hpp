#pragma once

#include "core/crt.hpp"
#include "core/heap.hpp"
#include <functional>
#include <string>

namespace ww1 {

// 0x448990 after opening the single-player stream. The map bytes are the
// contiguous contents of a locked surface, including any scanline padding.
std::vector<std::uint8_t> save_game(const Memory&, std::span<const std::uint8_t> minimap);

using SaveWrite = std::function<std::size_t(std::span<const std::uint8_t>)>;
using WriteError = std::function<void(unsigned, unsigned, unsigned, const std::string&)>;
void write_save(const Memory&, std::span<const std::uint8_t> minimap,
                const SaveWrite&, const WriteError&);

// 0x41051c, level, format address, optional label address and byte offset.
using SaveReport = std::function<void(unsigned, unsigned, unsigned, unsigned)>;

// 0x448ce2 through 0x448d95, after mission cleanup. The release lParam
// survives in EBP and supplies the initial count word on a short read.
void load_game(Memory&, Heap&, WatcomRand&, std::span<std::uint8_t> minimap,
               std::span<const std::uint8_t> stream, unsigned release, const std::function<void()>& pump,
               const SaveReport& report);

}  // namespace ww1
