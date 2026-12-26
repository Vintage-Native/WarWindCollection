#include "core/heap.hpp"

namespace ww1 {

Heap::Heap(Memory& memory) : arena_(kSize) { memory.map(kBase, std::span<std::uint8_t>(arena_)); }

std::uint32_t Heap::malloc(std::uint32_t size) {
    const std::uint32_t rounded = (size + 7) & ~7U;
    if (auto it = unused_.find(rounded); it != unused_.end() && !it->second.empty()) {
        const std::uint32_t at = it->second.back();
        it->second.pop_back();
        sizes_[at] = rounded;
        return at;
    }
    if (rounded > kSize - top_) return 0;
    const std::uint32_t at = kBase + top_;
    top_ += rounded == 0 ? 8 : rounded;
    sizes_[at] = rounded;
    return at;
}

void Heap::free(std::uint32_t address) {
    if (address == 0) return;
    const auto it = sizes_.find(address);
    if (it == sizes_.end()) throw Unmapped{0x49a495};
    unused_[it->second].push_back(address);
    sizes_.erase(it);
}

Passage calloc_41056c(Memory& memory, Heap& heap, std::uint32_t size) {
    try {
        const std::uint32_t at = heap.malloc(size);
        if (at == 0) throw Unmapped{0x41057d};
        for (std::uint32_t i = 0; i < size; ++i) memory.w8(at + i, 0, 0x410596);
        return {at, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage free_4105a8(Heap& heap, std::uint32_t address) {
    try {
        heap.free(address);
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
