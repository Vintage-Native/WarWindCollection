// checks/ww1/check-partial-objectives.py, two timers across the objective poll.
struct PartialCampaign {
    unsigned campaign, level;
    std::vector<unsigned> removals;
    std::vector<std::array<unsigned, 3>> moves;
    std::vector<unsigned> counts;
    struct Frame { unsigned state, seed, pass, cells, pixels, palette; } frames[2];
};
const PartialCampaign partial_campaigns[] = {
#include "partial_objective_refs.inc"
};

static_assert(std::size(partial_campaigns) == 39);

void partial_objective_check(Suite& suite, MainMenu& screen, const PartialCampaign& test) {
    const auto label = "partial campaign objective level " + std::to_string(test.level);
    if (!prepare_campaign_poll(suite, screen, test, label, true)) return;
    auto& m = screen.memory;
    if (screen.pointer(320 | (240 << 16)).unported) {
        suite.report(label + " cursor", false);
        return;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const auto tag = label + " timer " + std::to_string(160 + i);
        const auto result = screen.idle(80 * (i + 1));
        if (result.unported) {
            suite.out << tag << " stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(tag + " dispatch", false);
            return;
        }
        constexpr unsigned fields[][2] = {
            {0x542530,4},{0x4b274e,6},{0x4b26ca,2},{0x544192,2},{0x4b66e8,4},
            {0x4b3ae4,4},{0x544124,8},{0x54418e,4},{0x5441e1,2},{0x544130,2},
            {0x544134,6},{0x544153,1},{0x54415d,1}
        };
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned at, unsigned length) {
            for (unsigned j = 0; j < length; ++j) bytes.push_back(m.u8(at + j, 0));
        };
        for (const auto& [at,length] : fields) append(at, length);
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps, kPassMapsSize);
        const auto pass = crc32(bytes);
        bytes.clear(); append(0x4f1f28, 0x12000);
        const auto cells = crc32(bytes);
        const auto& f = test.frames[i];
        const auto pixels = crc32(screen.front().pixels), palette = crc32(screen.palette().entries());
        const bool pending = m.u32(0x542530, 0) == 160 + i && !m.u32(0x4b274e, 0) &&
            !m.u16(0x4b2752, 0) && !m.u16(0x4b26ca, 0) && m.u16(0x544192, 0);
        suite.report(tag + " pending", pending && state == f.state);
        suite.report(tag + " RNG", screen.rng.state() == f.seed);
        suite.report(tag + " maps", pass == f.pass && cells == f.cells);
        suite.report(tag + " pixels", pixels == f.pixels && palette == f.palette);
        if (!pending || state != f.state || screen.rng.state() != f.seed || pass != f.pass ||
            cells != f.cells || pixels != f.pixels || palette != f.palette)
            suite.out << tag << " state " << std::hex << state << '/' << f.state << " rng " << screen.rng.state()
                      << '/' << f.seed << " pass " << pass << '/' << f.pass << " cells " << cells << '/' << f.cells
                      << " pixels " << pixels << '/' << f.pixels << " palette " << palette << '/' << f.palette
                      << std::dec << '\n';
    }
}
