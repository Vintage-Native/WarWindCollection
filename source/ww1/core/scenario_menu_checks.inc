// Original 0x46edc8 on the campaign screen through the mode 2 briefing.
void scenario_menu_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Sample {
        unsigned id, side, mask, index, starts, event, x, y, state, saved, fallback, reads, writes, front, back, palette;
    };
    constexpr Sample samples[] = {
#include "scenario_menu_refs.inc"
    };
    constexpr unsigned fields[][2] = {
        {0x4b25a4,4}, {0x4b6e84,8}, {0x4b66e8,8}, {0x4b7704,8}, {0x4b76f4,12}, {0x4b6f1c,1},
        {0x4b74b8,4}, {0x4b74c0,16}, {0x4b342c,3}, {0x5e1d02,1}, {0x4c2c24,1}, {0x4b2744,4},
        {0x4b271c,4}, {0x4b6f14,8}, {0x4b6f20,68}, {0x4b33c4,4}
    };
    const auto sleep = [](unsigned) {};
    for (const auto& first : samples) {
        if (first.index) continue;
        MainMenu screen(resources, exe, nullptr, &midi);
        bool ok = !screen.enter().unported && !screen.idle(0).unported &&
                  !screen.input(0x100, 0x70 + first.side, sleep).unported && !screen.idle(62).unported;
        unsigned saved = first.mask, fallback = 0xffffffffu, reads = 0, writes = 0;
        screen.read_setting = [&](std::string_view name, unsigned value) {
            ok &= name == "Built In Scenarios";
            fallback = value;
            ++reads;
            return saved;
        };
        screen.write_setting = [&](std::string_view name, unsigned value) {
            ok &= name == "Built In Scenarios";
            saved = value;
            ++writes;
        };
        for (const auto& step : samples) {
            if (step.id != first.id) continue;
            const auto point = step.x | (step.y << 16);
            const auto result = !step.event ? screen.idle(step.x) :
                                step.event == 0x200 ? screen.pointer(point) : screen.input(step.event, point, sleep);
            std::vector<std::uint8_t> bytes;
            for (auto [at, size] : fields)
                for (unsigned i = 0; i < size; ++i) bytes.push_back(screen.memory.u8(at + i, 0));
            const auto state = crc32(bytes), front = crc32(screen.front().pixels);
            const auto back = crc32(screen.back().pixels), palette = crc32(screen.palette().entries());
            const bool match = ok && !result.unported && state == step.state &&
                               !screen.movie_pending() && screen.scenario_pending() == bool(step.starts) &&
                               saved == step.saved && fallback == step.fallback && reads == step.reads &&
                               writes == step.writes && front == step.front && back == step.back && palette == step.palette;
            suite.report("scenario menu case " + std::to_string(first.id) + " event " + std::to_string(step.index), match);
            if (!match)
                suite.out << "  stop " << std::hex << result.unported << " state " << state << "/" << step.state
                          << " setting " << saved << "/" << step.saved << " reads " << reads << " writes " << writes
                          << " start " << screen.scenario_pending() << "/" << step.starts
                          << " pages " << front << "/" << step.front << " " << back << "/" << step.back
                          << " palette " << palette << "/" << step.palette << std::dec << '\n';
            if (result.unported) break;
        }
    }
}
