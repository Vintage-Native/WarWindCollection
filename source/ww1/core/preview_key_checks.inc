// checks/ww1/check-preview-keys.py. Keydown and two following timers,
// with no selection, worker selection, open row or construction preview.
struct PreviewKeySample {
    unsigned key, shift, state, rng, front, back;
};
constexpr PreviewKeySample preview_key_samples[]{
#include "preview_key_refs.inc"
};
constexpr unsigned preview_key_runs = 7;

void preview_key_test(Suite& suite, MainMenu& screen, unsigned variant) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned now = 0;
    const auto tick = [&] { if (!result.unported) result = screen.idle(now += 80); };
    const auto input = [&](unsigned msg, unsigned arg, bool shift = false) {
        if (!result.unported) result = screen.input(msg, arg, [](unsigned) {}, {false, shift, false, arg == 32});
    };
    tick();
    tick();
    if (variant < 4) {
        m.w16(0x4b2640, 1, 0);
        m.w16(0x4b274c, 1, 0);
        m.w8(0x50451c, 14, 0);
        m.w32(0x544124, 10000, 0);
        m.w32(0x544188, 0xffffffff, 0);
        m.w32(0x544137, 0x10101, 0);
        input(0x100, 'B');
        tick();
        input(0x100, 'C');
        if (!result.unported) result = screen.pointer(228 | (300 << 16));
        tick();
        tick();
    } else if (variant >= 5) {
        constexpr unsigned worker = 226 | (274 << 16);
        if (!result.unported) result = screen.pointer(worker);
        input(variant == 5 ? 0x201 : 0x204, worker);
        input(variant == 5 ? 0x202 : 0x205, worker);
        tick();
    }
    constexpr unsigned cell = 0x4f1f28 + 384 * 55 + 2 * 24;
    constexpr unsigned fields[][2]{
        {0x4b60ec, 36}, {0x4b6156, 2}, {0x4b6168, 12}, {0x4b2748, 4},
        {0x544070, 4}, {0x4c2db0, 16}, {0x4da378, 360}, {0x4da4e8, 8},
        {0x4b2640, 2}, {0x4b274c, 2}, {0x4b33c8, 4}, {0x544124, 4},
        {cell, 4}, {cell + 384, 4}, {0x4c2c24, 1}, {0x4c2d57, 1}, {0x4b264c, 1}
    };
    unsigned run = 0, step = 0;
    const auto label = "level 1 preview key " + std::to_string(variant) + " step ";
    for (const auto& ref : preview_key_samples) {
        if (!ref.key) ++run;
        if (run != variant + 1) continue;
        if (ref.key == 0x1401) tick();
        else if (ref.key) input(0x100, ref.key, ref.shift);
        std::vector<std::uint8_t> bytes;
        for (const auto& [at, n] : fields)
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && state == ref.state && rng == ref.rng &&
                        front == ref.front && back == ref.back;
        suite.report(label + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/"
                           << ref.state << " rng " << rng << "/" << ref.rng << " pages " << front << "/"
                           << ref.front << " " << back << "/" << ref.back << std::dec << '\n';
        if (result.unported) break;
    }
}
