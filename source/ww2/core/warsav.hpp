#pragma once

#include "core/executable.hpp"
#include "core/level.hpp"
#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ww2 {

/// Sparse little-endian memory addressed by original WARWIND2.EXE virtual addresses.
struct WarsavMemory {
    static constexpr uint32_t kPageBits = 12;
    static constexpr size_t kPageSize = 1u << kPageBits;

    std::unordered_map<uint32_t, std::array<uint8_t, kPageSize>> pages;
    uint32_t heap_next = 0x02000000u;

    uint8_t u8(uint32_t a) const;
    uint16_t u16(uint32_t a) const;
    uint32_t u32(uint32_t a) const;
    int32_t i32(uint32_t a) const { return static_cast<int32_t>(u32(a)); }
    int16_t i16(uint32_t a) const { return static_cast<int16_t>(u16(a)); }

    void set8(uint32_t a, uint8_t v);
    void set16(uint32_t a, uint16_t v);
    void set32(uint32_t a, uint32_t v);

    std::vector<uint8_t> bytes(uint32_t a, size_t n) const;
    void set_bytes(uint32_t a, const uint8_t* data, size_t n);
    void set_bytes(uint32_t a, const std::vector<uint8_t>& v) { set_bytes(a, v.data(), v.size()); }
    template <size_t N>
    void set_bytes(uint32_t a, const std::array<uint8_t, N>& v) { set_bytes(a, v.data(), v.size()); }
    void zero(uint32_t a, size_t n);
    void copy(uint32_t src, uint32_t dst, size_t n);
    uint32_t calloc(size_t n);
};

struct WarsavLoadOutcome {
    std::vector<uint8_t> minimap;
    uint32_t seed = 0;
    uint32_t discarded_4c6d3c = 0;
    bool header_failed = false;
    bool ok = true;
    std::string error;
};

struct Warsav {
    static constexpr uint32_t kEntityBase = 0x5c8d60u;
    static constexpr uint32_t kEntityStride = 0x280u;
    static constexpr uint32_t E(uint32_t id) { return kEntityBase + id * kEntityStride; }

    static std::vector<uint8_t> save(WarsavMemory& m, const std::vector<uint8_t>& minimap);
    static WarsavLoadOutcome load(const std::vector<uint8_t>& data, WarsavMemory& m, uint32_t name_address = 0);
    static std::optional<Cell> level_start_marker(const std::vector<uint8_t>& data);
    static void finish_load(WarsavMemory& m, int32_t mode, bool failed);
    static void fix_records_47fa70(WarsavMemory& m);
};

struct WarsavRuntimeState {
    std::array<uint8_t, 0x40> title_8ee690{};
    std::array<uint8_t, 0x100> description_8ee3f0{};
    uint32_t scenario_4bb53c = 0;
    uint32_t scenario_4bb538 = 0;
    std::array<uint8_t, 8> stance_4bb508{};
    std::array<uint8_t, 8> production_4bb528{};
    std::array<uint8_t, 8> type_4bb500{};
    std::array<uint8_t, 0x20> scenario_4bb560{};
    std::array<uint8_t, 0x20> scenario_4bb580{};
    std::array<uint8_t, 0x20> scenario_4bb5a0{};
    std::array<uint8_t, 0x20> scenario_4bb540{};
    std::array<std::vector<uint8_t>, 12> computer_players_raw;
    std::array<uint8_t, 0x200> explored_mask_4df190{};
    std::array<uint8_t, 0x4000> thing_map_4e5b80{};
    std::array<uint8_t, 0x400> thing_map_560e50{};
    std::array<uint8_t, 0x400> thing_map_4ea230{};
    std::vector<uint8_t> trigger_records_4f3080;
    uint32_t start_marker_4e9e20 = 0x00c800c8u;
    uint32_t end_marker_4e5980 = 0x00c800c8u;
    std::vector<uint8_t> package_4cd1a0;
    uint32_t frame_counter_5c44bc = 0;
    uint32_t value_4dc71c = 0;
    uint8_t scroll_y_72b184 = 0;
    uint8_t scroll_x_72b180 = 0;
    uint8_t local_faction_4b7a78 = 0;
    std::array<uint8_t, 0xe * 0x18> table_4c8930{};
    uint32_t value_4bc38c = 0;
    uint8_t byte_7177f0 = 0;
    uint8_t byte_729174 = 0;
    uint32_t value_4c67c8 = 0;
    uint32_t value_4c60f8 = 0;
    uint32_t value_5c8d50 = 0;
    uint8_t byte_4c6d34 = 0;
    std::array<uint8_t, 8 * 0xe> session_slots_8ea660{};
    std::array<std::vector<std::array<uint8_t, 0x10>>, 500> slots_49da10;
    std::array<uint8_t, 8> ldp_4d0400{};
    std::array<uint8_t, 0x30 * 4> sdp_4d04c8{};
    uint8_t byte_4cfd7c = 0;
    std::array<uint8_t, 0x90> extra_tail_575128{};
    std::array<uint8_t, 4> campaign_bytes_4c5cf0{};
    uint8_t tail_8ee730 = 0;
    uint8_t tail_8ee66c = 0;
    uint8_t tail_8ee52c = 0;
    uint8_t tail_8ee731 = 0;
    std::vector<uint8_t> last_minimap;

    WarsavRuntimeState()
        : trigger_records_4f3080(200 * 0x732, 0),
          package_4cd1a0(0x438 * 4, 0),
          last_minimap(0x4000, 0) {
        for (auto& cp : computer_players_raw) cp.assign(0x6400, 0);
    }

    void initialize(const WarMap& map, const Executable& exe);
};

} // namespace ww2
