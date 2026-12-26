// checks/ww1/check-ai-training.py. Cases 0 and 1 start with the original
// delay tables and startup speed respectively. The rest prepare timer 474.
struct TrainingSample {
    unsigned replay, step, actor, command, cell, state, seed, maps, cells, pixels;
};
constexpr TrainingSample ai_training[]{
#include "ai_training_refs.inc"
};
constexpr unsigned ai_training_replays = 15;

void ai_training_check(Suite& suite, MainMenu& screen, unsigned replay) {
    constexpr unsigned q = 0x5440f8 + 257 * 2, a = 0x587b0a + 0x7628 * 3;
    constexpr unsigned actors[][2] = {{313,41},{311,39},{301,29},{66,8},{310,38}};
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
    if (replay == 1) screen.apply_game_settings();
    unsigned timer = 0;
    for (const auto& ref : ai_training) {
        if (ref.replay != replay) continue;
        const auto label = "Level 20 AI training " + std::to_string(replay) + " timer " + std::to_string(ref.step);
        MainMenu::AiTrace trace;
        auto* previous = screen.ai_trace;
        while (!result.unported && timer < ref.step) {
            if (timer == 474 && replay >= 2 && replay <= 6) {
                constexpr unsigned masks[] = {0x400,0x400,0x400,0x1000,0x1400};
                m.w32(a, masks[replay - 2], 0);
                m.w32(a + 4, 0, 0);
                if (replay == 3) m.w32(q + 44, 0, 0);
                if (replay == 4) m.w16(a + 0xce, 311, 0);
                constexpr unsigned t = 0x5044a0 + 124 * 313;
                if (replay == 5) m.w8(t + 19, m.u8(t + 19, 0) & ~128, 0);
            }
            if (replay <= 6 && timer + 1 == ref.step) screen.ai_trace = &trace;
            result = screen.idle(80 * ++timer);
        }
        if (!result.unported && replay >= 7) {
            if (replay == 14) {
                constexpr unsigned unit = 0x4ea7a0 + 120 * 8;
                m.w8(unit + 21, 0, 0);
                m.w32(unit + 97, 0, 0);
            }
            screen.ai_trace = &trace;
            try {
                screen.ai_build_task(3, replay == 14 ? 13 : replay + 4);
            } catch (const Unmapped& stop) {
                result.unported = stop.address;
            }
        }
        screen.ai_trace = previous;
        if (result.unported) {
            suite.out << label << " stop " << std::hex << result.unported << std::dec << " at " << timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned length) {
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(0x542530,4); append(a,8); append(q+42,1); append(q+44,8); append(q+144,16); append(q+177,40);
        for (unsigned job = 11; job <= 17; ++job) append(a+0x4a+11*job,2);
        for (const auto& [id,slot] : actors) {
            const auto t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
            append(t,41); append(t+65,4); append(u,4); append(u+12,30); append(u+84,5); append(u+97,9);
        }
        for (unsigned h : {270,272,278}) append(0x5044a0+124*h,33);
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto maps = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        const auto pixels = crc32(screen.front().pixels);
        const std::array<unsigned,5> want{ref.actor ? 1u : 0u, ref.actor, ref.command, 0u, ref.cell};
        // The probe observes the seven calls for commands 129 through 132.
        auto got = trace.build_command;
        if (got[2] < 129 || got[2] > 132) got = {};
        suite.report(label + " command", got == want);
        suite.report(label + " worker and requests", state == ref.state);
        suite.report(label + " RNG", screen.rng.state() == ref.seed);
        suite.report(label + " movement maps", maps == ref.maps && cells == ref.cells);
        suite.report(label + " pixels", pixels == ref.pixels);
        if (got != want || state != ref.state || screen.rng.state() != ref.seed)
            suite.out << "  worker " << got[1] << " command " << got[2] << " cell " << got[4]
                      << " state " << std::hex << state << '/' << ref.state << " rng "
                      << screen.rng.state() << '/' << ref.seed << std::dec << '\n';
    }
}
