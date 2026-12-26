// Level 1, checks/ww1/check-vehicle-paths.py. Case 5 adds the same
// wall as case 4 after the two initial movement timers.
struct VehiclePath {
    unsigned subtype, variant;
    struct {
        unsigned order, cell, target, status, visits, position, rng, state, hit, pixels;
    } frames[41];
};
constexpr VehiclePath vehicle_paths[]{
#include "vehicle_path_refs.inc"
};

Passage vehicle_path_step(MainMenu& screen, const VehiclePath& setup, unsigned timer) {
    auto& m = screen.memory;
    const auto variant = setup.variant;
    if (!timer) {
        m.w32(0x4b2744, 0, 0);
        auto result = screen.pointer(156 | (132 << 16));
        if (!result.unported) result = screen.idle(80);
        if (!result.unported) result = screen.idle(160);
        if (result.unported) return result;
    }
    if (!timer || (timer == 3 && variant == 5)) {
        const bool water = setup.subtype == 1;
        const int x = water ? 106 : 28, y = water ? 66 : 55;
        const int gx = water ? 106 : variant >= 4 ? 14 : 20, gy = water ? 76 : 55;
        if (!timer) screen.place_vehicle_command(setup.subtype, y * 192 + x);
        std::vector<std::uint8_t> maps(kPassMapsSize);
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        const auto take = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
        const auto block = [&](int col, int row) {
            m.w16(0x4f1f28 + 2 * (192 * row + col), 0xe000, 0);
            take(refresh_cell(m, maps, col, row));
            for (auto map : {FootprintMap::mover_minus6, FootprintMap::mover_minus2, FootprintMap::mover_minus3})
                take(refresh_footprints(m, maps, map, col, row));
        };
        if (variant >= 1 && variant <= 3) {
            const auto cx = variant == 1 ? x : gx, cy = variant == 1 ? y : gy;
            for (int dy = -1; dy <= 2; ++dy)
                for (int dx = -1; dx <= 2; ++dx)
                    if (dx == -1 || dx == 2 || dy == -1 || dy == 2) block(cx + dx, cy + dy);
            if (variant == 3) {
                take(unlink(m, maps, 9, 103, 164));
                m.w32(0x5044a4 + 124 * 9, (gx + 2) | (gy << 16), 0);
                take(link(m, maps, 9, gx + 2, gy));
            }
        } else if (variant == 4 || timer == 3) {
            for (int i = -4; i < 2; ++i) block(water ? x + i : 21, water ? 71 : y + i);
        }
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
        if (!timer) screen.vehicle_move_order(671, 0, 0, gy * 192 + gx, true);
    }
    return timer ? screen.idle(80 * (timer + 2)) : Passage{};
}

unsigned vehicle_path_state(const Memory& m) {
    constexpr unsigned t = 0x5044a0 + 124 * 671, c = 0x4e9828, u = 0x4ea818;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    append(t, 38);
    append(c, 4);
    append(c + 12, 28);
    append(0x50451c, 38);
    append(u, 4);
    append(u + 12, 108);
    append(0x5044a0 + 9 * 124, 38);
    append(0x57f1ac, 3);
    append(0x57f1a4, 4);
    append(0x612498, 8);
    append(0x4b3ae4, 4);
    append(kPassMaps, kPassMapsSize);
    append(0x4f1f28, 0x12000);
    if (const auto request = m.u32(0x5e1dc0, 0)) append(request, 26);
    for (unsigned slot : {c, u}) {
        for (auto p = m.u32(slot + 4, 0); p; p = m.u32(p + 8, 0)) append(p, 4);
        if (const auto tail = m.u32(slot + 8, 0)) append(tail, 4);
        else bytes.insert(bytes.end(), 4, 0);
    }
    return crc32(bytes);
}

unsigned vehicle_path_hit(const Memory& m) {
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    append(0x5425a8, 4);
    append(0x4b33ac, 12);
    append(0x4c2de8, 0x1400);
    return crc32(bytes);
}

void vehicle_path(Suite& suite, MainMenu& screen, unsigned replay) {
    const auto& sample = vehicle_paths[replay];
    constexpr unsigned t = 0x5044a0 + 124 * 671, c = 0x4e9828, u = 0x4ea818;
    const auto& m = screen.memory;
    for (unsigned timer = 0; timer < std::size(sample.frames); ++timer) {
        const auto tick = "Level 1 vehicle path " + std::to_string(replay) + " timer " + std::to_string(timer);
        const auto result = vehicle_path_step(screen, sample, timer);
        if (result.unported) {
            suite.out << tick << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(tick + " movement", false);
            return;
        }
        const auto& ref = sample.frames[timer];
        suite.report(tick + " orders, target and solver", !m.u32(c + 32, 0) &&
                     m.u32(u + 97, 0) == ref.order && m.u32(u + 101, 0) == ref.cell &&
                     m.u16(u + 2, 0) == ref.target && m.u8(0x6124a0, 0) == ref.status &&
                     m.u32(0x612490, 0) == ref.visits && m.u32(t + 4, 0) == ref.position);
        suite.report(tick + " queues, routes and maps", screen.rng.state() == ref.rng &&
                     vehicle_path_state(m) == ref.state);
        suite.report(tick + " sprites, mouse targets and pixels", vehicle_path_hit(m) == ref.hit &&
                     crc32(screen.front().pixels) == ref.pixels);
    }
}
