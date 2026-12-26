// Direct calls in checks/ww1/check-edge-controls.py. Use a separate
// mission entry so none of these counter changes enter a live tick.
#include "edge_control_refs.inc"

void edge_control_check(Suite& suite, MainMenu& screen) {
    constexpr unsigned q = 0x5440f8 + 257, a = 0x587b0a + 2 * 0x7628;
    auto& m = screen.memory;
    std::vector<std::uint8_t> bytes;
    const auto word = [&](unsigned v) {
        for (unsigned i = 0; i < 32; i += 8) bytes.push_back(static_cast<std::uint8_t>(v >> i));
    };
    const auto seed = [&] {
        m.w32(a, 0x55020001, 0);
        m.w32(a + 4, 0xaa010001, 0);
    };
    const auto head = m.u16(q + 169, 0);
    for (unsigned row = 0; row < std::size(edge_controls); ++row) {
        const unsigned side = row % 4, count = q + 87 + side * 10;
        const bool entrance = row >= 4;
        const auto cost = static_cast<unsigned>(static_cast<std::int16_t>(
            m.u16((entrance ? 0x4b62ba : 0x4b62a6) + 2 * side, 0)));
        m.w8(q + 42, side, 0);
        unsigned available = 0;
        bytes.clear();
        for (unsigned mode = 0; mode < 32; ++mode) {
            seed();
            m.w8(count, mode & 1, 0);
            m.w8(count - 1, (mode >> 1) & 1, 0);
            m.w8(q + 144, mode & 4 ? 8 : 0, 0);
            m.w16(q + 169, mode & 8 ? head : 0, 0);
            m.w32(q + 44, mode & 16 ? cost : cost - 1, 0);
            const auto result = edge_construction_available(m, 2, entrance);
            if (result.unported) {
                suite.report("AI edge availability dispatch", false);
                return;
            }
            available += result.value;
            word(result.value);
            word(m.u32(a, 0));
            word(m.u32(a + 4, 0));
        }
        const auto name = std::string(entrance ? "AI door " : "AI wall ") + std::to_string(side);
        suite.report(name + " prices and requests", crc32(bytes) == edge_controls[row][0]);
        suite.report(name + " accepted", available == edge_controls[row][1]);
    }
    for (unsigned variant = 0; variant < std::size(selector_controls); ++variant) {
        const unsigned side = variant >= 3 ? 3 : 0;
        m.w8(q + 42, side, 0);
        m.w32(q + 44, 0, 0);
        m.w32(q + 144, variant == 1 ? 0xffffffffu : 0, 0);
        m.w8(q + 123, side == 3, 0);
        m.w8(q + 124, side == 3, 0);
        for (unsigned task = 32; task <= 36; ++task) {
            const bool busy = variant == 2 || (variant == 4 && (task == 34 || task == 35)) ||
                              (variant == 5 && task >= 34);
            m.w16(a + 74 + task * 11, busy, 0);
        }
        bytes.clear();
        for (unsigned mask = 0; mask < 64; ++mask) {
            seed();
            std::uint32_t low = 0x11000001, high = 0x5aa55000 | mask;
            const auto task = select_research_task(m, 2, low, high);
            if (task.unported) {
                suite.report("AI research selector dispatch", false);
                return;
            }
            word(task.value); word(low); word(high);
            word(m.u32(a, 0)); word(m.u32(a + 4, 0));
        }
        suite.report("AI research selector " + std::to_string(variant), crc32(bytes) == selector_controls[variant]);
    }
    for (unsigned side = 0; side < std::size(technology_controls); ++side) {
        const auto count = q + 93 + 10 * side;
        m.w8(q + 42, side, 0);
        for (unsigned bit = 0; bit < 21; ++bit) {
            bytes.clear();
            for (unsigned mode = 0; mode < 128; ++mode) {
                m.w8(count, mode & 1, 0);
                m.w8(count + 1, (mode >> 1) & 1, 0);
                m.w16(q + 169, mode & 1 ? head : 0, 0);
                m.w32(q + 144, (mode & 4 ? 0x555 : 0) | (mode & 8 ? 0xaaa : 0), 0);
                m.w16(a + 0xfa, (mode >> 4) & 1, 0);
                m.w16(a + 0x105, (mode >> 5) & 1, 0);
                m.w16(a + 0x1d6, (mode >> 6) & 1, 0);
                std::uint32_t low = 0x11000001, high = 0x80000001 | (bit == 20 ? 0x3ffffc0 : 64u << bit);
                const auto result = update_technology_requests(m, 2, low, high);
                if (result.unported) {
                    suite.report("AI technology selector dispatch", false);
                    return;
                }
                word(result.value); word(low); word(high);
            }
            suite.report("AI technology side " + std::to_string(side) + " mask index " + std::to_string(bit),
                         crc32(bytes) == technology_controls[side][bit]);
        }
    }
}
