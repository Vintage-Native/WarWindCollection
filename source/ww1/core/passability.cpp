#include "core/passability.hpp"

#include <algorithm>

namespace ww1 {

namespace {
constexpr std::uint32_t page_size = 1024;
constexpr std::uint32_t pages_per_block = 1024;
}  // namespace

void Memory::map(std::uint32_t address, std::span<const std::uint8_t> bytes) {
    add_range({address, bytes, nullptr});
}

void Memory::map(std::uint32_t address, std::span<std::uint8_t> bytes) {
    add_range({address, bytes, bytes.data()});
}

void Memory::add_range(Range range) {
    if (range.bytes.empty()) return;
    ranges_.push_back(range);
    const auto last = range.address + std::min<std::size_t>(range.bytes.size() - 1, UINT32_MAX - range.address);
    const auto last_page = last / page_size;
    if (first_.size() <= last_page / pages_per_block) first_.resize(last_page / pages_per_block + 1);
    for (auto page = range.address / page_size; page <= last_page; ++page) {
        auto& block = first_[page / pages_per_block];
        if (block.empty()) block.resize(pages_per_block);
        auto& first = block[page % pages_per_block];
        if (!first) first = ranges_.size();
    }
}

const Memory::Range& Memory::lookup(std::uint32_t address, std::uint32_t at) const {
    const auto page = address / page_size;
    if (page / pages_per_block >= first_.size()) throw Unmapped{at};
    const auto& block = first_[page / pages_per_block];
    if (block.empty()) throw Unmapped{at};
    // A page can contain gaps, overlapping mappings or read-only
    // subranges. The first mapping of the byte still takes precedence.
    const auto first = block[page % pages_per_block];
    if (!first) throw Unmapped{at};
    for (auto i = first - 1; i < ranges_.size(); ++i) {
        const auto& r = ranges_[i];
        if (address >= r.address && address - r.address < r.bytes.size()) return r;
    }
    throw Unmapped{at};
}

void Memory::w8(std::uint32_t address, std::uint8_t value, std::uint32_t at) {
    const auto& r = lookup(address, at);
    if (!r.writable) throw Unmapped{at};
    r.writable[address - r.address] = value;
}

void Memory::w16(std::uint32_t address, std::uint16_t value, std::uint32_t at) {
    w8(address, static_cast<std::uint8_t>(value), at);
    w8(address + 1, static_cast<std::uint8_t>(value >> 8), at);
}

void Memory::w32(std::uint32_t address, std::uint32_t value, std::uint32_t at) {
    w16(address, static_cast<std::uint16_t>(value), at);
    w16(address + 2, static_cast<std::uint16_t>(value >> 16), at);
}

std::uint8_t Memory::u8(std::uint32_t address, std::uint32_t at) const {
    const auto& r = lookup(address, at);
    return r.bytes[address - r.address];
}

std::uint16_t Memory::u16(std::uint32_t address, std::uint32_t at) const {
    return static_cast<std::uint16_t>(u8(address, at) | u8(address + 1, at) << 8);
}

std::uint32_t Memory::u32(std::uint32_t address, std::uint32_t at) const {
    return u16(address, at) | static_cast<std::uint32_t>(u16(address + 2, at)) << 16;
}

namespace {

constexpr std::uint32_t kThings = 0x5044a0, kUnits = 0x4ea7a0, kThingMap = 0x4f1f28, kEvents = 0x5425b8,
                        kEventCount = 0x4b3ae4, kUnitTypes = 0x4b3c38, kHouseTypes = 0x4b5e4c;

std::uint32_t thing(std::uint32_t index) { return kThings + index * 0x7c; }

// The original's fields, read where it reads them.
struct World {
    const Memory& m;
    std::uint8_t subtype(std::uint32_t t, std::uint32_t at) const { return m.u8(thing(t), at); }
    std::uint8_t type(std::uint32_t t, std::uint32_t at) const { return m.u8(thing(t) + 1, at); }
    std::uint16_t record(std::uint32_t t, std::uint32_t at) const { return m.u16(thing(t) + 2, at); }
    std::int16_t x(std::uint32_t t, std::uint32_t at) const { return static_cast<std::int16_t>(m.u16(thing(t) + 4, at)); }
    std::int16_t y(std::uint32_t t, std::uint32_t at) const { return static_cast<std::int16_t>(m.u16(thing(t) + 6, at)); }
    std::uint16_t next(std::uint32_t t, std::uint32_t at) const { return m.u16(thing(t) + 0xe, at); }
    std::uint8_t flags(std::uint32_t t, std::uint32_t at) const { return m.u8(thing(t) + 0x10, at); }
    // U[T.+2].+0x15: the unit's state.
    std::uint8_t unit_state(std::uint32_t t, std::uint32_t at_record, std::uint32_t at) const {
        return m.u8(kUnits + record(t, at_record) * 0x78u + 0x15, at);
    }
    std::uint16_t cell(std::uint32_t x, std::uint32_t y, std::uint32_t at) const {
        return m.u16(kThingMap + y * 0x180 + x * 2, at);
    }
};

std::uint16_t thing_at_(const World& w, std::uint8_t type, std::uint8_t x, std::uint8_t y) {
    if (x >= 0xc0 || y >= 0xc0) return 0;
    std::uint16_t t = w.cell(x, y, 0x423e87) & 0x7ff;
    for (;;) {  // 0x423e92: up the chain to the first thing of this type, or to a type-0 record
        const std::uint8_t found = w.type(t, 0x423e9a);
        if (found == 0 || found == type) break;
        t = w.next(t, 0x423ea8);
    }
    if (t == 0) return 0;
    if (w.flags(t, 0x423ecd) & 0x20) return 0;
    switch (type) {  // the requested type, through the table 0x423e38
    case 1: {        // 0x423f5c: a house's footprint from its type (width +8, height +7)
        if (static_cast<std::int16_t>(x) < w.x(t, 0x423f5e)) return 0;
        const std::uint32_t house = kHouseTypes + w.subtype(t, 0x423f70) * 0x18u;
        if (static_cast<std::int32_t>(x) >= w.x(t, 0x423f80) + w.m.u8(house + 8, 0x423f8c)) return 0;
        if (static_cast<std::int16_t>(y) < w.y(t, 0x423f9e)) return 0;
        if (static_cast<std::int32_t>(y) >= w.y(t, 0x423fb2) + w.m.u8(house + 7, 0x423fac)) return 0;
        return t;
    }
    case 3:
    case 4:  // 0x423ef3: 2x2
        if (static_cast<std::int16_t>(x) < w.x(t, 0x423f06)) return 0;
        if (static_cast<std::int32_t>(x) >= w.x(t, 0x423f13) + 2) return 0;
        if (static_cast<std::int16_t>(y) < w.y(t, 0x423f2c)) return 0;
        if (static_cast<std::int32_t>(y) >= w.y(t, 0x423f3e) + 2) return 0;
        return t;
    case 2:
    case 6:
    case 8:  // 0x423fd1: its own cell
        return w.x(t, 0x423fe2) == x && w.y(t, 0x423ff2) == y ? t : 0;
    case 5:
        return t;
    default:  // 7 and anything outside 1..8
        return 0;
    }
}

std::uint16_t find_event_(const World& w, std::uint16_t t, std::uint8_t kind) {
    const auto count = static_cast<std::int32_t>(w.m.u32(kEventCount, 0x427875));
    for (std::int32_t k = 1; k <= count; ++k) {
        const std::uint32_t entry = kEvents + 9u * static_cast<std::uint32_t>(k);
        const std::uint16_t who = w.m.u16(entry, 0x42788d);
        if ((who == t || who == static_cast<std::uint32_t>(t) + 0x800) && w.m.u8(entry + 7, 0x4278ad) == kind)
            return static_cast<std::uint16_t>(k);
    }
    return 0;
}

bool outside_footprint_(const World& w, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    if (static_cast<std::int16_t>(x) < w.x(t, 0x43bfb5)) return true;
    if (static_cast<std::int32_t>(x) >= w.x(t, 0x43bfbe) + 2) return true;
    if (static_cast<std::int16_t>(y) < w.y(t, 0x43bfd6)) return true;
    if (static_cast<std::int32_t>(y) >= w.y(t, 0x43bfe4) + 2) return true;
    return false;
}

bool house_lets_through_(const World& w, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    const std::uint8_t s = w.subtype(t, 0x44aec3);
    const std::uint32_t house = kHouseTypes + s * 0x18u;
    if (s == 0x18 || s >= 0x1a) return false;
    const auto door_x = static_cast<std::int16_t>(w.m.u16(house + 3, 0x44aef5));
    if (static_cast<std::int32_t>(x) == door_x + w.x(t, 0x44aef8)) {
        const auto door_y = static_cast<std::int16_t>(w.m.u16(house + 5, 0x44af14));
        if (static_cast<std::int32_t>(y) == door_y + w.y(t, 0x44af0e)) return true;
    }
    if (static_cast<std::int16_t>(x) <= w.x(t, 0x44af3a)) return false;
    if (static_cast<std::int32_t>(x) >= w.x(t, 0x44af43) + w.m.u8(house + 8, 0x44af49) - 1) return false;
    if (static_cast<std::int16_t>(y) <= w.y(t, 0x44af5d)) return false;
    if (static_cast<std::int32_t>(y) >= w.y(t, 0x44af6b) + w.m.u8(house + 7, 0x44af76) - 1) return false;
    return true;
}

// The cases the four modes share. `t` is a chain member other than the mover.
// Units (type 2): passable when the unit's state is 2 or 3; otherwise (unless a -2 mover is exempt)
// only when T.+0x10 bit 1 is set, the flag is set and, in modes 0 and 3, no kind-0 event is queued.
bool unit_blocks(const World& w, std::uint16_t t, std::int16_t mover, std::uint8_t flag, bool exempt_minus2,
                 bool event_check, std::uint32_t at_record, std::uint32_t at_state, std::uint32_t at_flags) {
    const std::uint8_t state = w.unit_state(t, at_record, at_state);
    if (state == 2 || state == 3) return false;
    if (exempt_minus2 && mover == -2) return false;
    if (event_check && find_event_(w, t, 0) != 0) return true;
    return !((w.flags(t, at_flags) & 2) && flag);
}

// Cars (type 3): free when no kind-0 event is queued, bit 1 is set and the flag is set; otherwise
// blocked inside the car's 2x2 footprint.
bool car_blocks(const World& w, std::uint16_t t, std::uint8_t x, std::uint8_t y, std::uint8_t flag, std::uint32_t at_flags) {
    if (find_event_(w, t, 0) == 0 && (w.flags(t, at_flags) & 2) && flag) return false;
    return !outside_footprint_(w, t, x, y);
}

// Type 8: subtypes 0 and 1 block while their unit's state is 0.
bool type8_blocks(const World& w, std::uint16_t t, std::uint32_t at_sub, std::uint32_t at_record, std::uint32_t at_state) {
    const std::uint8_t s = w.subtype(t, at_sub);
    return (s == 0 || s == 1) && w.unit_state(t, at_record, at_state) == 0;
}

std::uint32_t passable_(const World& w, std::int16_t mover, std::int16_t x, std::int16_t y, std::uint8_t flag) {
    if (y < 0 || x < 0 || y >= 0xc0 || x >= 0xc0) return 0;
    int mode = 0;
    if (mover == -2) mode = 1;
    if (mover == -3) mode = 2;
    if (mover == -6) mode = 3;
    if (mover == -5) mode = 1;
    std::uint16_t mover_class = 0;  // [esp+4]: the unit type's class byte
    if (mover >= 0) {
        const auto m = static_cast<std::uint32_t>(mover);
        const std::uint8_t type = w.type(m, 0x4255fb);
        if (type == 2) {
            mover_class = w.m.u8(kUnitTypes + w.subtype(m, 0x425617) * 0x20u, 0x425620);
            if (w.subtype(m, 0x42562c) == 4) mode = 1;
        } else if (type == 3) {
            const std::uint8_t s = w.subtype(m, 0x42563c);
            mode = s == 1 || s == 3 ? 1 : s == 2 ? 2 : 3;
        } else if (type == 8) {
            return 1;
        }
    }
    const auto ux = static_cast<std::uint8_t>(x), uy = static_cast<std::uint8_t>(y);
    const std::uint16_t word = w.cell(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), 0x4256a5);
    const std::uint16_t ground = word & 0xf800;
    const auto mover32 = static_cast<std::int32_t>(mover);
    // Walks the cell's chain from its first thing; `blocks` decides each member except the mover.
    const auto walk = [&](auto blocks, std::uint32_t at_head, std::uint32_t at_next) -> std::uint32_t {
        std::uint16_t t = word & 0x7ff;
        if (w.type(t, at_head) == 0) return 1;
        do {
            if (static_cast<std::int32_t>(t) != mover32 && blocks(t)) return 0;
            t = w.next(t, at_next);
        } while (w.type(t, at_next + 8) != 0);
        return 1;
    };
    switch (mode) {
    case 3:  // 0x4256a5
        if (ground == 0x3000 || ground == 0x3800) return 0;
        if (ground >= 0x6000 && ground <= 0xd800) return 0;
        if (ground == 0xe000) return 0;
        if (ground == 0xf000 && thing_at_(w, 4, ux, uy) == 0) return 0;
        if (mover == -4 && ground <= 0x800) return 0;
        return walk(
            [&](std::uint16_t t) {
                switch (w.type(t, 0x425774)) {
                case 1: return !house_lets_through_(w, t, ux, uy);
                case 2: return unit_blocks(w, t, mover, flag, true, true, 0x4257c3, 0x4257d2, 0x425818);
                case 3: return car_blocks(w, t, ux, uy, flag, 0x425841);
                case 5: return w.subtype(t, 0x425876) == 1;
                case 8: return type8_blocks(w, t, 0x425887, 0x42589a, 0x4258a9);
                default: return false;
                }
            },
            0x42575a, 0x4258be);
    case 2:  // 0x4258e9
        if (ground == 0xe000) return 0;
        if (ground == 0x3000 || ground == 0x3800) return 0;
        if (ground >= 0x6000 && ground <= 0xd800) return 0;
        return walk(
            [&](std::uint16_t t) {
                switch (w.type(t, 0x425969)) {
                case 1: return true;
                case 2: return unit_blocks(w, t, mover, flag, false, false, 0x425996, 0x4259a5, 0x4259c6);
                case 3: return car_blocks(w, t, ux, uy, flag, 0x4259ef);
                case 5: return w.subtype(t, 0x425a2c) == 1;
                case 8: return type8_blocks(w, t, 0x425a3d, 0x425a50, 0x425a5f);
                default: return false;
                }
            },
            0x42594f, 0x425a74);
    case 1:  // 0x425aa0
        if (!(mover > 0 && w.subtype(static_cast<std::uint32_t>(mover), 0x425aaf) == 3) && ground != 0xf000) return 0;
        if (ground == 0xe000) return 0;
        if (thing_at_(w, 4, ux, uy) != 0) return 0;
        return walk(
            [&](std::uint16_t t) {
                switch (w.type(t, 0x425b47)) {  // houses (type 1) do not block here
                case 2: return unit_blocks(w, t, mover, flag, false, false, 0x425b67, 0x425b76, 0x425b97);
                case 3: return car_blocks(w, t, ux, uy, flag, 0x425bc0);
                case 5: return w.subtype(t, 0x425bf5) == 1;
                case 8: return type8_blocks(w, t, 0x425c06, 0x425c19, 0x425c28);
                default: return false;
                }
            },
            0x425b2d, 0x425c3d);
    default:  // 0: 0x425c69
        if (ground == 0x3000 || ground == 0x3800) return 0;
        if (ground >= 0x6000 && ground <= 0xd800) return 0;
        if (ground == 0xe000) return 0;
        if (ground == 0xf000 && thing_at_(w, 4, ux, uy) == 0) {
            const std::uint16_t r = thing_at_(w, 5, ux, uy);
            if (r == 0 || w.subtype(r, 0x425d09) != 5) return 0;
        }
        if (mover == -4 && ground <= 0x800) return 0;
        return walk(
            [&](std::uint16_t t) {
                switch (w.type(t, 0x425d77)) {
                case 1:
                    if (mover_class == 0xd || mover_class == 4 || mover_class == 0xb) return true;
                    return !house_lets_through_(w, t, ux, uy);
                case 2: return unit_blocks(w, t, mover, flag, true, false, 0x425de8, 0x425df7, 0x425e2c);
                case 3: return car_blocks(w, t, ux, uy, flag, 0x425e55);
                case 5: {
                    const std::uint8_t s = w.subtype(t, 0x425e90);
                    return s == 1 || (mover == -4 && s == 2);
                }
                case 8: return type8_blocks(w, t, 0x425eb9, 0x425ecc, 0x425edb);
                default: return false;
                }
            },
            0x425d5d, 0x425ef0);
    }
}

template <typename F>
Passage guarded(F f) {
    try {
        return {static_cast<std::uint32_t>(f()), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace

Passage passable(const Memory& memory, std::int16_t mover, std::int16_t x, std::int16_t y, std::uint8_t flag) {
    return guarded([&] { return passable_(World{memory}, mover, x, y, flag); });
}

namespace {
// 0x4243c4, AX worker, DX column, BX row, plain RET.
bool bridge_obstacle(const World& w, unsigned worker, unsigned x, unsigned y) {
    for (std::uint16_t id = w.cell(x, y, 0x4243ed) & 0x7ff; id; id = w.next(id, 0x4244b6)) {
        if (id == worker) continue;
        switch (w.type(id, 0x4243fe)) {
        case 0: return false;
        case 1: if (!house_lets_through_(w, id, x, y)) return true; break;
        case 2: {
            const auto state = w.unit_state(id, 0x42442e, 0x42443d);
            if (state != 2 && state != 3 && !(w.flags(id, 0x424460) & 2)) return true;
            break;
        }
        case 3: if (!outside_footprint_(w, id, x, y)) return true; break;
        case 4: return true;
        }
    }
    return false;
}

struct BridgeShape {
    unsigned corners;
    bool north, east, south, west;
};

BridgeShape bridge_shape(const World& world, unsigned worker, int x, int y) {
    // 0x4244cc, AX worker or zero, DX x, BX y, plain RET.
    unsigned corners = 0;
    for (int i = 0; i < 4; ++i) {
        const auto cell = world.cell(x + i % 2, y + i / 2, 0x4244f0);
        corners = (corners << 4) | ((cell & 0xf800) == 0xf000);
    }
    const auto bridge = [&](int col, int row) { return thing_at_(world, 4, col, row); };
    if (worker) {
        for (int i = 0; i < 4; ++i)
            if (bridge_obstacle(world, worker, x + i % 2, y + i / 2)) corners &= ~(1u << (12 - 4 * i));
    } else if (bridge(x, y) || bridge(x + 1, y) || bridge(x, y + 1) || bridge(x + 1, y + 1)) corners = 0;

    // 0x4246d8, AX x, DX y, EBX four output bytes, plain RET.
    const auto edge = [&](int col, int row, int dx, int dy) {
        const auto id = bridge(col, row);
        return id && id == bridge(col + dx, row + dy);
    };
    return {corners, edge(x, y - 1, 1, 0), edge(x + 2, y, 0, 1),
            edge(x, y + 2, 1, 0), edge(x - 1, y, 0, 1)};
}
}  // namespace

Passage bridge_site(const Memory& memory, std::int16_t x, std::int16_t y, std::uint16_t worker) {
    return guarded([&] {
        if (x < 0 || y < 0 || x >= 192 || y >= 192) return 0;
        const auto [corners, north, east, south, west] = bridge_shape(World{memory}, worker, x, y);
        if (corners == 0x1111) return (north || east || south || west) ? 1 : 0;
        if (worker) return corners ? 1 : 0;
        return corners == 0x1100 || corners == 0x1010 || corners == 0x11 || corners == 0x101 ? 1 : 0;
    });
}

// 0x4247f8, AX x, DX y, plain RET. Pick the frame before linking the new segment.
Passage bridge_frame(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    return guarded([&] {
        const auto [corners, north, east, south, west] = bridge_shape(World{memory}, 0, x, y);
        if (corners == 0x1111) return north || south ? 1 : 4;
        if (north) return 2;
        if (east) return 5;
        if (south) return 0;
        if (west) return 3;
        if (corners == 0x1010) return 5;
        if (corners == 0x101) return 3;
        if (corners == 0x11) return 2;
        return 0;
    });
}

Passage tile_site(const Memory& memory, std::int16_t x, std::int16_t y) {
    return guarded([&] {
        if (!passable_(World{memory}, 0, x, y, 1)) return 0;
        const auto id = thing_at_(World{memory}, 5, x, y);
        if (!id) return 1;
        const auto sub = memory.u8(0x5044a0 + 124 * id, 0x424a15);
        return sub == 3 || sub == 4 ? 0 : 1;
    });
}

Passage thing_at(const Memory& memory, std::uint8_t type, std::uint8_t x, std::uint8_t y) {
    return guarded([&] { return thing_at_(World{memory}, type, x, y); });
}

Passage find_event(const Memory& memory, std::uint16_t t, std::uint8_t kind) {
    return guarded([&] { return find_event_(World{memory}, t, kind); });
}

Passage outside_footprint(const Memory& memory, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    return guarded([&] { return outside_footprint_(World{memory}, t, x, y) ? 1 : 0; });
}

Passage house_lets_through(const Memory& memory, std::uint16_t t, std::uint8_t x, std::uint8_t y) {
    return guarded([&] { return house_lets_through_(World{memory}, t, x, y) ? 1 : 0; });
}

}  // namespace ww1
