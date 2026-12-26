// checks/ww1/check-movement.py. Two moving units in the top row and
// side cells of house 49. The owner bytes select the original branch.
struct HouseMovement {
    unsigned owner, other_owner, direction, facing, x, y;
    struct { MovementFrame movement; unsigned events; } frames[14];
};
constexpr HouseMovement house_movements[]{
#include "house_movement_refs.inc"
};

Passage prepare_house_movement(MainMenu& screen, const HouseMovement& setup) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (result.unported) return result;
    m.w32(0x5440e2, 0x609c304e, 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = 78; row < 87; ++row) m.w32(0x545190 + 12 * row + 4, 0, 0);
    std::vector<std::uint8_t> maps(kPassMapsSize);
    for (unsigned j = 0; j < maps.size(); ++j) maps[j] = m.u8(kPassMaps + j, 0);
    constexpr int dx[]{0, 1, 1, 1, 0, -1, -1, -1};
    constexpr int dy[]{-1, -1, 0, 1, 1, 1, 0, -1};
    const auto place = [&](unsigned id, int x, int y, unsigned dir, unsigned owner) {
        const auto t = 0x5044a0 + 124 * id;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
        auto change = unlink(m, maps, id, m.u16(t + 4, 0), m.u16(t + 6, 0));
        if (change.unported) return change;
        m.w32(t + 4, x | (y << 16), 0);
        m.w8(t + 24, owner, 0);
        change = link(m, maps, id, x, y);
        if (change.unported) return change;
        m.w8(u + 20, dir, 0);
        screen.start_unit_route(id, (x + 3 * dx[dir]) | ((y + 3 * dy[dir]) << 16));
        return start_unit_move(m, maps, id);
    };
    result = place(1, setup.x, setup.y, setup.direction, setup.owner);
    if (!result.unported)
        result = place(2, setup.x + dx[setup.direction], setup.y + dy[setup.direction],
                       setup.facing, setup.other_owner);
    if (result.unported) return result;
    for (unsigned j = 0; j < maps.size(); ++j) m.w8(kPassMaps + j, maps[j], 0);
    return screen.redraw_terrain();
}

void house_movement(Suite& suite, MainMenu& screen, unsigned replay) {
    const auto& sample = house_movements[replay];
    const auto& m = screen.memory;
    auto result = prepare_house_movement(screen, sample);
    for (unsigned i = 0; i < std::size(sample.frames); ++i) {
        const auto tick = "Level 1 house movement " + std::to_string(replay) +
                          " timer " + std::to_string(i + 1);
        if (!result.unported) result = screen.idle(80 * (i + 1));
        if (result.unported) {
            suite.out << tick << " stopped at " << std::hex << result.unported << std::dec << '\n';
            suite.report(tick + " movement", false);
            return;
        }
        const auto& ref = sample.frames[i];
        check_movement_frame(suite, screen, tick, ref.movement);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        for (unsigned id : {1, 2}) append(0x5044a0 + 124 * id + 71, 4);
        append(0x5044a0 + 124 * 49, 38);
        append(0x5425c1, 9 * m.u32(0x4b3ae4, 0));
        suite.report(tick + " list links, house and events", crc32(bytes) == ref.events);
    }
}
