// checks/ww1/check-level22-campaign.py --vehicle. The Level 22 replay
// and one-worker briefing save lead straight into this Level 23 run.
struct Vehicle23Frame {
    unsigned step, state, seed, pass, cells, events, pixels, palette;
};
#include "level23_vehicle_refs.inc"

void level23_vehicle_check(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    CampaignReplay replay{screen, vehicle23_orders, {}, 321040};
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    const auto hash = [&](unsigned at, unsigned n) {
        bytes.clear();
        append(at, n);
        return crc32(bytes);
    };
    for (const auto& f : vehicle23_frames) {
        replay.advance(f.step);
        const auto label = "Level 23 vehicle timer " + std::to_string(f.step);
        if (replay.result.unported) {
            suite.out << label << " stop " << std::hex << replay.result.unported
                      << std::dec << " at " << replay.timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        append(0x4b274c, 8); append(0x4b2640, 2); append(0x4b264c, 1);
        append(0x4b60ec, 6); append(0x4b60f6, 4); append(0x4b6104, 4);
        append(0x544070, 4); append(0x5440e4, 2); append(0x544124, 108);
        append(0x54418e, 10); append(0x5441a1, 8); append(0x5441e1, 6);
        append(0x4e9878, 4); append(0x4e9884, 28);
        constexpr unsigned ids[][2] = {{1,1},{2,2},{3,3},{33,33},{36,30},{363,31},{380,36}};
        for (const auto& [id, slot] : ids) {
            const unsigned t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
            append(t, 41); append(t + 59, 16); append(u, 4); append(u + 12, 33); append(u + 84, 22);
        }
        for (const auto id : {11,377,379,385,387}) {
            const auto t = 0x5044a0 + 124 * id;
            append(t, 41); append(t + 59, 4);
        }
        // The two heaps place the same routes at different addresses.
        // Preserve ordered waypoints and verify both tail links.
        bool tails = true;
        for (const auto record : {0x4ea7a0 + 120 * 31, 0x4e9878}) {
            unsigned last = 0, count = 0;
            for (auto p = m.u32(record + 4, 0); p; p = m.u32(p + 8, 0)) {
                if (++count > 192 * 192) {
                    suite.report(label + " route terminates", false);
                    return;
                }
                bytes.push_back(1);
                append(p, 4);
                last = p;
            }
            bytes.push_back(0);
            tails &= last == m.u32(record + 8, 0);
        }
        const auto state = crc32(bytes);
        suite.report(label + " resources, workers, buildings and vehicle", tails && state == f.state);
        suite.report(label + " clock and RNG", m.u32(0x542530, 0) == f.step && screen.rng.state() == f.seed);
        suite.report(label + " maps", hash(kPassMaps, kPassMapsSize) == f.pass &&
                     hash(0x4f1f28, 0x12000) == f.cells);
        suite.report(label + " events", hash(0x5425b8, 0x1a5e) == f.events);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        suite.report(label + " palette", crc32(screen.palette().entries()) == f.palette);
        if (state != f.state)
            suite.out << "  state " << std::hex << state << '/' << f.state << std::dec << '\n';
    }
    constexpr unsigned vehicle = 0x5044a0 + 124 * 33;
    suite.report("Level 23 builder aboard vessel 33",
                 replay.inputs.empty() && m.u16(0x4e9878 + 12, 0) == 363 &&
                 m.u8(vehicle + 1, 0) == 3 && m.u8(vehicle + 24, 0) == 1 &&
                 m.u16(vehicle + 4, 0) == 157 && m.u16(vehicle + 6, 0) == 84);
}
