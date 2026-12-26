// checks/ww1/check-ai-command67.py. Case zero is the unmodified Level 3 opening.
// The last replay applies the startup speed setting. Prepared cases call 0x474cb4 after timer 2 with a prepared class-9 list.
struct AiSpellSample {
    unsigned task, mode, step, actor, command, cell, state, seed, maps, cells, pixels;
};
constexpr AiSpellSample ai_spell_requests[]{
#include "ai67_refs.inc"
};
constexpr unsigned ai_spell_replays = 2 + 5 * 8;

void ai_spell_request_check(Suite& suite, MainMenu& screen, unsigned replay) {
    constexpr unsigned q = 0x5440f8 + 257 * 4, a = 5 * 0x7628;
    constexpr unsigned actors[][2] = {{2,5},{3,6},{4,7},{728,53},{729,54},{726,51},{732,57}};
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | (240 << 16));
    if (replay == ai_spell_replays - 1) screen.apply_game_settings();
    unsigned timer = 0;
    for (const auto& ref : ai_spell_requests) {
        const auto [task,mode] = std::pair(ref.task, ref.mode);
        if ((task ? (task - 32) * 8 + mode : mode ? ai_spell_replays - 1 : 0) != replay) continue;
        const auto label = "Level 3 AI spell " + std::to_string(replay) + " timer " + std::to_string(ref.step);
        MainMenu::AiTrace trace;
        auto* previous = screen.ai_trace;
        while (!result.unported && timer < ref.step) {
            if (!task && timer + 1 == ref.step) screen.ai_trace = &trace;
            result = screen.idle(80 * ++timer);
        }
        if (!result.unported && task) {
            m.w8(q + 156, m.u8(q + 156, 0) | 8, 0);
            m.w8(q + 123, 1, 0);
            m.w8(q + 124, 1, 0);
            for (unsigned i = 0; i < 5; ++i) {
                const auto [id,slot] = actors[i];
                const auto t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
                const bool busy = mode == 5 || (mode == 7 && i < 4) || (mode == 2 && !i) || (mode == 3 && i == 1);
                m.w8(u + 21, busy, 0);
                m.w32(u + 97, i ? 5 : mode == 3 ? 19 : 22, 0);
                m.w8(u + 39, m.u8(u + 39, 0) & ~4, 0);
                m.w8(u + 37, m.u8(u + 37, 0) & ~128, 0);
                m.w8(t + 18, m.u8(t + 18, 0) | 16, 0);
            }
            constexpr auto first = 0x5044a0 + 124 * 2;
            if (mode == 4) m.w8(first + 19, m.u8(first + 19, 0) & ~128, 0);
            if (mode == 8) m.w8(first + 18, m.u8(first + 18, 0) | 32, 0);
            if (mode == 6) m.w8(q + 156, m.u8(q + 156, 0) & ~8, 0);
            screen.ai_trace = &trace;
            try {
                screen.ai_build_task(5, task);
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
        append(0x542530,4); append(0x587b0a+a,8); append(q+42,1);
        append(q+44,8); append(q+123,2); append(q+144,16); append(q+213,2);
        for (unsigned job = 32; job <= 36; ++job) append(0x587b54+a+11*job,2);
        for (const auto& [id,slot] : actors) {
            const auto t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
            append(t,41); append(t+65,4); append(u,4); append(u+12,30); append(u+84,5); append(u+97,9);
        }
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto maps = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        const auto pixels = crc32(screen.front().pixels);
        const std::array<unsigned,5> command{ref.actor ? 1u : 0u, ref.actor, ref.command, 0u, ref.cell};
        suite.report(label + " command", trace.build_command == command);
        suite.report(label + " assignments and RNG", state == ref.state && screen.rng.state() == ref.seed);
        suite.report(label + " movement maps", maps == ref.maps && cells == ref.cells);
        suite.report(label + " pixels", pixels == ref.pixels);
        if (trace.build_command != command || state != ref.state || screen.rng.state() != ref.seed)
            suite.out << "  worker " << trace.build_command[1] << " command " << trace.build_command[2] << " cell "
                      << trace.build_command[4] << " state " << std::hex << state << '/' << ref.state << " rng "
                      << screen.rng.state() << '/' << ref.seed << std::dec << '\n';
    }
}
