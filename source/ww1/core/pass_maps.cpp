#include "core/pass_maps.hpp"

#include "core/region_map.hpp"

#include <tuple>

namespace ww1 {
namespace {

constexpr std::uint32_t kMasks = 0x4b48b4, kCellMap = 0x57cd90;
constexpr std::uint32_t kThings = 0x5044a0, kThingMap = 0x4f1f28;

struct Maps {
    const Memory& memory;
    std::span<std::uint8_t> bytes;

    // index = y*192 + x; byte index/8 and mask [0x4b48b4 + index%8], both truncating (Watcom idiv)
    std::uint8_t& byte(std::uint32_t map, std::int32_t index, std::uint32_t at) const {
        const std::int64_t offset = static_cast<std::int64_t>(map - kPassMaps) + index / 8;
        if (offset < 0 || offset >= static_cast<std::int64_t>(bytes.size())) throw Unmapped{at};
        return bytes[static_cast<std::size_t>(offset)];
    }
    std::uint8_t mask(std::int32_t index, std::uint32_t at) const {
        return memory.u8(kMasks + static_cast<std::uint32_t>(index % 8), at);
    }
    void set(std::uint32_t map, std::int32_t index, std::uint32_t at) const {
        const std::uint8_t m = mask(index, at);
        byte(map, index, at) |= m;
    }
    void clear(std::uint32_t map, std::int32_t index, std::uint32_t at) const {
        const std::uint8_t m = mask(index, at);
        byte(map, index, at) &= static_cast<std::uint8_t>(~m);
    }
};

std::int32_t cell(std::int32_t x, std::int32_t y) { return y * 0xc0 + x; }

std::uint32_t open(const Memory& memory, std::int16_t mover, std::int32_t x, std::int32_t y) {
    // the routines build the corners as words; passable reads them back as words
    const Passage p = passable(memory, mover, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), 1);
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

template <typename F>
Passage guarded(F f) {
    try {
        f();
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace

void reserve_endpoint(const Memory& memory, std::span<std::uint8_t> maps, int col, int row) {
    const Maps bits{memory, maps};
    const int cell = row * 192 + col;
    bits.clear(0x57a990, cell, 0x427d01);
    bits.clear(kCellMap, cell, 0x427d17);
    bits.clear(0x57df90, cell, 0x427d1f);
    bits.clear(0x57bb90, cell, 0x427d25);
    const auto footprint = [&](int index, unsigned at) {
        for (unsigned base : {0x57a990, 0x57bb90, 0x57df90}) bits.clear(base, index, at);
    };
    if (col && row) footprint(cell - 193, 0x427d75);
    if (col) footprint(cell - 1, 0x427ddf);
    if (row) footprint(cell - 192, 0x427e3d);
}

void release_endpoint(const Memory& memory, std::span<std::uint8_t> maps, int col, int row) {
    const Maps bits{memory, maps};
    const int cell = row * 192 + col;
    bits.set(kCellMap, cell, 0x427eab);
    const auto footprint = [&](int index, unsigned at) {
        for (unsigned base : {0x57df90, 0x57a990, 0x57bb90}) bits.set(base, index, at);
    };
    footprint(cell, 0x427ebb);
    if (col && row) footprint(cell - 193, 0x427f1f);
    if (col) footprint(cell - 1, 0x427f7f);
    if (row) footprint(cell - 192, 0x427fe3);
}

Passage refresh_cell(const Memory& memory, std::span<std::uint8_t> maps, std::int16_t x, std::int16_t y) {
    return guarded([&] {
        const Maps m{memory, maps};
        if (open(memory, -1, x, y)) m.set(kCellMap, cell(x, y), 0x416141);
        else m.clear(kCellMap, cell(x, y), 0x4160f9);
    });
}

Passage refresh_footprints(const Memory& memory, std::span<std::uint8_t> maps, FootprintMap which, std::int16_t x,
                           std::int16_t y) {
    return guarded([&] {
        const Maps m{memory, maps};
        const auto map = static_cast<std::uint32_t>(which);
        const std::int16_t mover = which == FootprintMap::mover_minus6 ? -6 : which == FootprintMap::mover_minus2 ? -2 : -3;
        const std::int32_t cx = x, cy = y;
        if (!open(memory, mover, cx, cy)) {  // 0x416175
            m.clear(map, cell(cx, cy), 0x4161bf);
            if (x != 0) {
                if (y != 0) m.clear(map, cell(cx - 1, cy - 1), 0x41620a);
                m.clear(map, cell(cx - 1, cy), 0x416253);
            }
            if (y != 0) m.clear(map, cell(cx, cy - 1), 0x4162a8);
            return;
        }
        // 0x4162b8: the corner's three other cells, tested as the original orders them (C, B, A)
        const auto footprint = [&](std::int32_t ax, std::int32_t ay, std::int32_t bx, std::int32_t by, std::int32_t c_x,
                                   std::int32_t c_y) {
            return open(memory, mover, c_x, c_y) && open(memory, mover, bx, by) && open(memory, mover, ax, ay);
        };
        if (x < 0xbf && y < 0xbf && footprint(cx, cy + 1, cx + 1, cy + 1, cx + 1, cy))
            m.set(map, cell(cx, cy), 0x41637e);
        if (x < 0xbf && y != 0 && footprint(cx, cy - 1, cx + 1, cy - 1, cx + 1, cy))
            m.set(map, cell(cx, cy - 1), 0x416439);
        if (x != 0 && y != 0 && footprint(cx, cy - 1, cx - 1, cy - 1, cx - 1, cy))
            m.set(map, cell(cx - 1, cy - 1), 0x4164eb);
        if (x != 0 && y < 0xbf && footprint(cx, cy + 1, cx - 1, cy + 1, cx - 1, cy))
            m.set(map, cell(cx - 1, cy), 0x4165ab);
    });
}

Passage footprint_open(const Memory& memory, std::int16_t mover, std::uint8_t x, std::uint8_t y, std::uint8_t flag) {
    try {
        std::int16_t count = 4;  // 0x43cb19
        std::int16_t cars = 0;   // CX, 0x43cb10
        for (std::uint8_t dx = 0; dx < 2; ++dx)
            for (std::uint8_t dy = 0; dy < 2; ++dy) {
                const auto cx = static_cast<std::int16_t>(x + dx), cy = static_cast<std::int16_t>(y + dy);
                const Passage p = passable(memory, mover, cx, cy, flag);  // 0x43cb57
                if (p.unported) throw Unmapped{p.unported};
                if (p.value == 0) --count;
                const bool scan = mover == -2 || mover == -5 ||
                                  (mover > 0 && memory.u8(kThings + 0x7cu * static_cast<std::uint32_t>(mover),
                                                          0x43cb7d) == 1);
                if (!scan) continue;
                const std::uint32_t at = kThingMap + 0x180u * static_cast<std::uint32_t>(cy) +
                                         2u * static_cast<std::uint32_t>(cx);
                std::uint16_t i = memory.u16(at, 0x43cba8) & 0x7ff;
                while (i != 0) {  // 0x43cbbb
                    const std::uint32_t t = kThings + 0x7cu * static_cast<std::int16_t>(i);
                    const std::uint8_t type = memory.u8(t + 1, 0x43cbbb);
                    if (type == 1 || type == 2) return {0, 0};  // 0x43ccdd
                    if (type == 3 && static_cast<std::int16_t>(i) != mover) ++cars;
                    i = memory.u16(t + 0xe, 0x43cbd7);
                }
                const std::uint16_t g = memory.u16(at, 0x43cbe8) & 0xf800;
                if (g == 0x3000 || g == 0x3800) return {0, 0};
                if (g >= 0x6000 && g <= 0xd800) return {0, 0};
                if (g == 0xe000) return {0, 0};
            }
        if (mover == -1) return {count == 4 ? 1u : 0u, 0};
        if (mover == -5) return {count < 2 ? 0u : (count != 4 ? 1u : 0u), 0};
        if (mover == -2) return {count == 4 ? 1u : 0u, 0};
        const std::uint32_t t = kThings + static_cast<std::uint32_t>(0x7c * static_cast<std::int32_t>(mover));
        if (memory.u8(t, 0x43ccac) == 1) {  // [4 * 31 * mover + 0x5044a0]: byte +0, the subtype
            if (cars != 0) return {0, 0};
            return {count >= 2 ? 1u : 0u, 0};
        }
        return {count == 4 ? 1u : 0u, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage rebuild_pass_maps(Memory& memory, std::span<std::uint8_t> maps) {
    return guarded([&] {
        const Maps m{memory, maps};
        for (std::uint32_t k = 0; k < 0x1200; ++k)  // 0x415f29
            for (const std::uint32_t map : {0x57cd90u, 0x57a990u, 0x57df90u, 0x57bb90u})
                m.byte(map, static_cast<std::int32_t>(8 * k), 0x415f2a) = 0;
        for (std::int32_t y = 0; y < 0xc0; ++y)
            for (std::int32_t x = 0; x < 0xc0; ++x) {
                const std::int32_t index = cell(x, y);
                if (open(memory, -1, x, y)) m.set(kCellMap, index, 0x415f9f);  // 0x415f7c
                const auto bx = static_cast<std::uint8_t>(x), by = static_cast<std::uint8_t>(y);
                for (const auto& [mover, map, at] : {std::tuple{std::int16_t{-6}, 0x57a990u, 0x415fdau},
                                                     std::tuple{std::int16_t{-2}, 0x57df90u, 0x416015u},
                                                     std::tuple{std::int16_t{-3}, 0x57bb90u, 0x416058u}}) {
                    const Passage p = footprint_open(memory, mover, bx, by, 0);
                    if (p.unported) throw Unmapped{p.unported};
                    if (p.value) m.set(map, index, at);
                }
            }
        const Passage regions = build_region_maps(memory);  // 0x416086
        if (regions.unported) throw Unmapped{regions.unported};
    });
}

}  // namespace ww1
