#include "core/entities.hpp"

#include <cstring>

namespace ww2 {

void EntityTable::clear() {
    bytes_.fill(0);
    held_cell.clear();
}

void EntityTable::load_from_map(const WarMap& map) {
    clear();
    const auto& src = map.bytes();
    for (const auto& [id, off] : map.records()) {
        if (id < 0 || id >= static_cast<int>(kCapacity)) continue;
        if (off + 12 + kStride > src.size()) continue;
        std::memcpy(bytes_.data() + size_t(id) * kStride, src.data() + off + 12, kStride);
    }
}

std::span<uint8_t> EntityTable::record(int id) {
    if (id < 0 || id >= static_cast<int>(kCapacity)) return {};
    return std::span<uint8_t>(bytes_.data() + size_t(id) * kStride, kStride);
}

std::span<const uint8_t> EntityTable::record(int id) const {
    if (id < 0 || id >= static_cast<int>(kCapacity)) return {};
    return std::span<const uint8_t>(bytes_.data() + size_t(id) * kStride, kStride);
}

void EntityTable::set_record(int id, std::span<const uint8_t> src) {
    auto dst = record(id);
    if (dst.empty() || src.size() != kStride) return;
    std::memcpy(dst.data(), src.data(), kStride);
}

void EntityTable::clear_record(int id) {
    auto dst = record(id);
    if (!dst.empty()) std::memset(dst.data(), 0, kStride);
    held_cell.erase(id);
}

std::optional<int32_t> EntityTable::allocate_slot(int32_t cat) {
    for (int32_t id = 1; id < static_cast<int32_t>(kCapacity); ++id) {
        if (category(id) == 0) {
            clear_record(id);
            set_i32(id, 4, cat);
            return id;
        }
    }
    return std::nullopt;
}

int32_t EntityTable::next_occupant(int id, int32_t cx, int32_t cy) const {
    if (category(id) == 0) return 0;
    int32_t dx = cx - x(id);
    int32_t dy = cy - y(id);
    if (dx < 0 || dx > 1 || dy < 0 || dy > 1) return 0;
    return i32(id, 0x1ee + 4 * size_t(dx) + 8 * size_t(dy));
}

} // namespace ww2
