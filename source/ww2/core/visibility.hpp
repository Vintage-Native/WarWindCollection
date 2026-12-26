#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace ww2 {

struct SightSpan {
    int32_t row = 0;
    int32_t first = 0;
    int32_t last = 0;
};

/// Flat copy of original memory 0x4df390..0x4e0b98.
struct VisibilityMemory {
    static constexpr int32_t kHighGround = 0x80;
    static constexpr int32_t kDetection = 0xe2;
    static constexpr size_t kCount = 0x602;

    std::array<uint32_t, kCount> words{};

    VisibilityMemory() {
        words.fill(0xffffffffu);
        for (size_t i = kHighGround; i < kHighGround + 0x80; ++i) words[i] = 0;
    }

    static constexpr uint32_t bit(int32_t x) {
        return 0x80000000u >> static_cast<uint32_t>(x & 31);
    }

    uint32_t get(int32_t index) const {
        return (index >= 0 && static_cast<size_t>(index) < kCount) ? words[static_cast<size_t>(index)] : 0xffffffffu;
    }

    void set(int32_t index, uint32_t value) {
        if (index >= 0 && static_cast<size_t>(index) < kCount) {
            words[static_cast<size_t>(index)] = value;
        }
    }

    void restore_words(std::span<const uint32_t> saved);

    static bool is_high_ground_cell(std::span<const uint8_t> level, int32_t cell);
    void build_high_ground(std::span<const uint8_t> level);
    void reset_detection();
    void clear_cell(int32_t side, int32_t level, int32_t x, int32_t y);
    void clear_row(int32_t side, int32_t level, int32_t row, int32_t x0, int32_t x1, int32_t mode);
    bool detects(int32_t side, int32_t mode, int32_t x, int32_t y) const;
    void reset_sight_grid();
    void clear_sight_row(int32_t row, int32_t x0, int32_t x1, int32_t mode);
    bool is_high_ground(int32_t x, int32_t y) const {
        return (get(kHighGround + 2 * y + x / 32) & bit(x)) != 0;
    }
};

std::vector<SightSpan> sight_spans(int32_t x, int32_t y, int32_t radius);
std::vector<SightSpan> vehicle_sight_spans(int32_t x, int32_t y, int32_t radius);
std::vector<SightSpan> building_sight_spans(int32_t x, int32_t y, int32_t width, int32_t height, int32_t radius);
int32_t edge_mode(std::span<const uint8_t> level, int32_t x, int32_t y, int32_t special);

} // namespace ww2
