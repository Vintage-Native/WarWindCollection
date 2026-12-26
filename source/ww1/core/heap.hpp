#pragma once

// The CRT heap (malloc 0x49a397, free 0x49a486) and the game's calloc 0x41056c / free 0x4105a8.
//
// The original stores heap addresses in game records (T.+0x31,
// T.+0x51, the trigger slots 0x5e0ae0) and followed. The port keeps its own arena, mapped into a
// ww1::Memory at kBase, so the game's list routines read and write nodes as the original does;
// list tests walk nodes. Native saves preserve pointer bytes, so check-save.py also
// compares files with both heaps at matching addresses. Freed blocks are reused per size, last
// freed first. Freeing leaves the block's bytes as they were (the CRT writes its own bookkeeping
// there; nothing in the game reads a block after freeing it).

#include <cstdint>
#include <map>
#include <vector>

#include "core/passability.hpp"

namespace ww1 {

class Heap {
public:
    static constexpr std::uint32_t kBase = 0x10000000, kSize = 0x400000;

    // Maps the arena into `memory` (the Heap must outlive the mapping).
    explicit Heap(Memory& memory);
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    // 0x49a397: `size` bytes (contents as the arena left them), or 0 when the arena is full.
    std::uint32_t malloc(std::uint32_t size);
    // 0x49a486: 0 is ignored; a block not from malloc throws Unmapped{0x49a495}.
    void free(std::uint32_t address);
    std::span<std::uint8_t> block(std::uint32_t address) {
        return std::span(arena_).subspan(address - kBase, sizes_.at(address));
    }
    std::size_t live_blocks() const { return sizes_.size(); }

private:
    std::vector<std::uint8_t> arena_;
    std::uint32_t top_ = 8;  // 0 stays the null pointer
    std::map<std::uint32_t, std::uint32_t> sizes_;                 // live block -> size
    std::map<std::uint32_t, std::vector<std::uint32_t>> unused_;   // size -> freed blocks
};

// 0x41056c: EAX size -> a zeroed block. When malloc fails the original reports "Unable to
// allocate" at level 3 (terminal, 0x41051c); here that is Unmapped{0x41057d}.
Passage calloc_41056c(Memory& memory, Heap& heap, std::uint32_t size);
// 0x4105a8: jmp 0x49a486.
Passage free_4105a8(Heap& heap, std::uint32_t address);

}  // namespace ww1
