#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace ww2 {

/// Region map built by 0x4409d0.
struct RegionMap {
    struct BridgeRecord {
        std::vector<int32_t> regions;
        std::vector<int32_t> objects;
    };

    std::array<uint8_t, 16384> region{};
    int32_t count = 0;
    std::array<int32_t, 16384> blocked{};
    int32_t blocked_count = 0;
    std::array<BridgeRecord, 500> records{};
    int32_t record_count = 0;
    std::array<std::vector<std::pair<int32_t, int32_t>>, 100> buckets{};

    bool fill_is_water = false;
    std::vector<int32_t> merges;

    static int32_t hash(int32_t key) {
        int32_t a = static_cast<int32_t>(static_cast<uint32_t>(29) * static_cast<uint32_t>(key) + 0x1afu);
        return (a % 0x800) % 100;
    }

    int32_t record_of(int32_t object) const {
        int32_t h = hash(object);
        if (h < 0 || h >= 100) return -1;
        for (const auto& [k, v] : buckets[static_cast<size_t>(h)]) {
            if (k == object) return v;
        }
        return -1;
    }

    void set_record(int32_t object, int32_t value) {
        int32_t h = hash(object);
        if (h < 0 || h >= 100) return;
        for (auto& [k, v] : buckets[static_cast<size_t>(h)]) {
            if (k == object) { v = value; return; }
        }
    }

    int32_t region_at(int32_t x, int32_t y) const {
        if (x < 0 || x > 127 || y < 0 || y > 127) return 0;
        return region[static_cast<size_t>(y * 128 + x)];
    }

    int32_t blocked_raw(int32_t x, int32_t y) const {
        int32_t i = y * 128 + x;
        if (i < 0) return 0;
        if (i < 16384) return blocked[static_cast<size_t>(i)];
        int32_t offset = 4 * (i - 16384);
        int32_t r = offset / 0x24;
        if (r >= 500) return 0;
        switch (offset % 0x24) {
            case 0x1c: return records[static_cast<size_t>(r)].regions.empty() ? 0 : 1;
            case 0x20: return records[static_cast<size_t>(r)].objects.empty() ? 0 : 1;
            default: return 0;
        }
    }
};

} // namespace ww2
