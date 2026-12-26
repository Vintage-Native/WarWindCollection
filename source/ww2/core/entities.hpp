#pragma once

#include "core/level.hpp"
#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>

namespace ww2 {

/// Flat 2,048 x 640-byte entity table matching 0x5c8d60..0x708d60.
class EntityTable {
public:
    static constexpr size_t kStride = 640;
    static constexpr size_t kCapacity = 2048;

    /// +0xd6 as a held cell (modes 0xad / 0xaf only).
    std::unordered_map<int32_t, Cell> held_cell;

    void clear();
    void load_from_map(const WarMap& map);

    std::span<uint8_t> record(int id);
    std::span<const uint8_t> record(int id) const;
    const uint8_t* raw_record(int id) const { return record(id).data(); }
    int32_t count() const { return static_cast<int32_t>(kCapacity); }
    std::span<uint8_t> raw_bytes() { return bytes_; }
    std::span<const uint8_t> raw_bytes() const { return bytes_; }
    const std::array<uint8_t, kCapacity * kStride>& bytes_array() const { return bytes_; }

    int32_t i32(int id, size_t off) const { return read_i32(record(id), off); }
    int32_t int32(int id, size_t off) const { return i32(id, off); }
    uint32_t u32(int id, size_t off) const { return read_u32(record(id), off); }
    int16_t i16(int id, size_t off) const { return read_i16(record(id), off); }
    int32_t int16(int id, size_t off) const { return i16(id, off); }
    uint16_t u16(int id, size_t off) const { return read_u16(record(id), off); }
    int8_t  i8(int id, size_t off) const  { return read_i8(record(id), off); }
    int32_t int8(int id, size_t off) const { return i8(id, off); }
    uint8_t u8(int id, size_t off) const  { return read_u8(record(id), off); }

    void set_i32(int id, size_t off, int32_t v) { write_i32(record(id), off, v); }
    void set_int32(int id, size_t off, int32_t v) { set_i32(id, off, v); }
    void set_u32(int id, size_t off, uint32_t v) { write_u32(record(id), off, v); }
    void set_i16(int id, size_t off, int16_t v) { write_i16(record(id), off, v); }
    void set_int16(int id, size_t off, int32_t v) { set_i16(id, off, static_cast<int16_t>(v)); }
    void set_i8(int id, size_t off, int8_t v)   { write_i8(record(id), off, v); }
    void set_int8(int id, size_t off, int32_t v) { set_i8(id, off, static_cast<int8_t>(v)); }
    void set_u8(int id, size_t off, uint8_t v)  { write_u8(record(id), off, v); }

    void set_record(int id, std::span<const uint8_t> src);
    void clear_record(int id);
    void ensure_record(int /*id*/) {} // Flat 2048-slot table always allocated
    void restore_bytes(std::span<const uint8_t> src) {
        bytes_.fill(0);
        size_t n = std::min(bytes_.size(), src.size());
        if (n > 0) std::copy_n(src.begin(), n, bytes_.begin());
        held_cell.clear();
    }
    std::optional<int32_t> allocate_slot(int32_t category);

    int32_t type(int id) const { return i32(id, 0x00); }
    int32_t category(int id) const { return i32(id, 0x04); }
    int32_t x(int id) const { return i16(id, 0x4e); }
    int32_t y(int id) const { return i16(id, 0x50); }
    int32_t flags(int id) const { return i32(id, 0x56); }
    int32_t mode(int id) const { return i32(id, 0x13a); }

    /// 0x407320(record, x, y): next occupant of cell (x, y) through +0x1ee/+0x1f2/+0x1f6/+0x1fa.
    int32_t next_occupant(int id, int32_t cx, int32_t cy) const;

private:
    std::array<uint8_t, kCapacity * kStride> bytes_{};
};

} // namespace ww2
