#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>

namespace ww2 {

namespace GameClock {
inline constexpr double kFrameSeconds = 0.062;
} // namespace GameClock

/// 0x4b7d70: 8-direction (dx, dy) step deltas (0 = N, clockwise).
inline constexpr std::array<std::pair<int16_t, int16_t>, 8> kDirectionDeltas = {{
    { 0, -1}, { 1, -1}, { 1,  0}, { 1,  1},
    { 0,  1}, {-1,  1}, {-1,  0}, {-1, -1},
}};

/// A map cell as the path code keeps it: two int16 words, so additions wrap at 16 bits.
struct Cell {
    int32_t x = 0;
    int32_t y = 0;

    constexpr Cell() = default;
    constexpr Cell(int32_t ix, int32_t iy)
        : x(static_cast<int16_t>(ix)), y(static_cast<int16_t>(iy)) {}

    constexpr bool operator==(const Cell&) const = default;
    constexpr int32_t index() const { return y * 128 + x; }
    constexpr bool in_bounds() const { return x >= 0 && x <= 127 && y >= 0 && y <= 127; }
    constexpr Cell step(int32_t d) const {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(d & 7)];
        return Cell(x + dx, y + dy);
    }
    constexpr Cell back(int32_t d) const {
        auto [dx, dy] = kDirectionDeltas[static_cast<size_t>(d & 7)];
        return Cell(x - dx, y - dy);
    }
};

namespace Direction {
/// 0x40ad70(from, to): dominant axis decides, diagonal only when |dx| == |dy|.
inline int32_t choose(Cell from, Cell to) {
    int32_t dx = to.x - from.x;
    int32_t dy = to.y - from.y;
    int32_t adx = std::abs(dx);
    int32_t ady = std::abs(dy);
    if (ady == adx) {
        if (dy < dx) return 1;
        if (dy > dx) return 5;
        return dy >= 0 ? 3 : 7;
    }
    if (ady > adx) return dy > 0 ? 4 : 0;
    return dx > 0 ? 2 : 6;
}

inline int32_t choose(int32_t fx, int32_t fy, int32_t tx, int32_t ty) {
    return choose(Cell(fx, fy), Cell(tx, ty));
}

/// 0x487760(a, b): Euclidean distance in hundredths of a cell, truncated toward zero.
inline int32_t distance(Cell a, Cell b) {
    int64_t dx = static_cast<int64_t>(a.x) - b.x;
    int64_t dy = static_cast<int64_t>(a.y) - b.y;
    return static_cast<int32_t>(std::trunc(std::sqrt(static_cast<double>(dx * dx + dy * dy)) * 100.0));
}
inline int32_t distance(int32_t ax, int32_t ay, int32_t bx, int32_t by) {
    return distance(Cell(ax, ay), Cell(bx, by));
}
} // namespace Direction

/// Explicit 32-bit two's-complement wrapping helpers (avoid UB on signed overflow).
inline constexpr int32_t wrap_add(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b));
}
inline constexpr int32_t wrap_sub(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b));
}
inline constexpr int32_t wrap_mul(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
}

/// Exact MSVC CRT LCG (0x4a7960 srand / 0x4a7970 rand):
/// seed = seed * 214013 + 2531011 (mod 2^32); returns (seed >> 16) & 0x7fff.
struct CRand {
    uint32_t seed = 1;

    constexpr explicit CRand(uint32_t initial = 1) : seed(initial) {}

    constexpr int32_t next() {
        seed = seed * 214013u + 2531011u;
        return static_cast<int32_t>((seed >> 16) & 0x7fffu);
    }
};

/// Little-endian integer readers/writers matching x86 memory layout.
inline uint8_t read_u8(std::span<const uint8_t> b, size_t off) {
    return off < b.size() ? b[off] : 0;
}
inline int8_t read_i8(std::span<const uint8_t> b, size_t off) {
    return static_cast<int8_t>(read_u8(b, off));
}
inline uint16_t read_u16(std::span<const uint8_t> b, size_t off) {
    if (off + 2 > b.size()) return 0;
    return static_cast<uint16_t>(b[off] | (uint16_t(b[off + 1]) << 8));
}
inline int16_t read_i16(std::span<const uint8_t> b, size_t off) {
    return static_cast<int16_t>(read_u16(b, off));
}
inline uint32_t read_u32(std::span<const uint8_t> b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return uint32_t(b[off]) | (uint32_t(b[off + 1]) << 8)
         | (uint32_t(b[off + 2]) << 16) | (uint32_t(b[off + 3]) << 24);
}
inline int32_t read_i32(std::span<const uint8_t> b, size_t off) {
    return static_cast<int32_t>(read_u32(b, off));
}

inline void write_u8(std::span<uint8_t> b, size_t off, uint8_t v) {
    if (off < b.size()) b[off] = v;
}
inline void write_i8(std::span<uint8_t> b, size_t off, int8_t v) {
    write_u8(b, off, static_cast<uint8_t>(v));
}
inline void write_u16(std::span<uint8_t> b, size_t off, uint16_t v) {
    if (off + 2 > b.size()) return;
    b[off] = static_cast<uint8_t>(v & 0xffu);
    b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xffu);
}
inline void write_i16(std::span<uint8_t> b, size_t off, int16_t v) {
    write_u16(b, off, static_cast<uint16_t>(v));
}
inline void write_u32(std::span<uint8_t> b, size_t off, uint32_t v) {
    if (off + 4 > b.size()) return;
    b[off] = static_cast<uint8_t>(v & 0xffu);
    b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xffu);
    b[off + 2] = static_cast<uint8_t>((v >> 16) & 0xffu);
    b[off + 3] = static_cast<uint8_t>((v >> 24) & 0xffu);
}
inline void write_i32(std::span<uint8_t> b, size_t off, int32_t v) {
    write_u32(b, off, static_cast<uint32_t>(v));
}

inline uint16_t read_u16_le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(uint16_t(p[1]) << 8);
}
inline int16_t read_i16_le(const uint8_t* p) { return static_cast<int16_t>(read_u16_le(p)); }
inline uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
inline int32_t read_i32_le(const uint8_t* p) { return static_cast<int32_t>(read_u32_le(p)); }

/// Flat 12-player x 1,762-byte table (0x8ee7c0..0x8f3a58; 1-indexed sides 1..12).
/// Matches WARWIND2.EXE memory 1:1 (no sparse dict).
struct PlayerTable {
    static constexpr size_t kStride = 1762;
    static constexpr int32_t kCount = 13; // index 0 unused; sides 1..12 at index 1..12

    std::array<uint8_t, kCount * kStride> bytes{};

    void clear() { bytes.fill(0); }

    std::span<uint8_t> record(int side) {
        if (side < 0 || side >= static_cast<int>(kCount)) return {};
        return std::span<uint8_t>(bytes.data() + size_t(side) * kStride, kStride);
    }
    std::span<const uint8_t> record(int side) const {
        if (side < 0 || side >= static_cast<int>(kCount)) return {};
        return std::span<const uint8_t>(bytes.data() + size_t(side) * kStride, kStride);
    }

    int32_t i32(int side, size_t off) const { return read_i32(record(side), off); }
    int32_t int32(int side, size_t off) const { return i32(side, off); }
    uint32_t u32(int side, size_t off) const { return read_u32(record(side), off); }
    int16_t i16(int side, size_t off) const { return read_i16(record(side), off); }
    uint8_t u8(int side, size_t off) const { return read_u8(record(side), off); }
    void set_i32(int side, size_t off, int32_t v) { write_i32(record(side), off, v); }
    void set_int32(int side, size_t off, int32_t v) { set_i32(side, off, v); }
    void set_u32(int side, size_t off, uint32_t v) { write_u32(record(side), off, v); }
    void set_i16(int side, size_t off, int16_t v) { write_i16(record(side), off, v); }
    void set_u8(int side, size_t off, uint8_t v) { write_u8(record(side), off, v); }
    void add_i32(int side, size_t off, int32_t delta) {
        set_i32(side, off, wrap_add(i32(side, off), delta));
    }
};

} // namespace ww2
