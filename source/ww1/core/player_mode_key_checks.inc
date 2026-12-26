// checks/ww1/check-player-mode-keys.py. Follow each key through the next
// presentation, including the notices and both actor flag writes.
struct PlayerModeKeys {
    unsigned first;
    struct Sample { unsigned state, rng, front, back; };
    std::array<Sample, 23> samples;
};
constexpr PlayerModeKeys player_mode_keys[]{
#include "player_mode_key_refs.inc"
};

void player_mode_keys_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = player_mode_keys[variant];
    auto& m = screen.memory;
    const auto wait = [](unsigned) {};
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned now = 0;
    const auto tick = [&] { if (!result.unported) result = screen.idle(now += 80); };
    const auto input = [&](unsigned msg, unsigned arg) {
        if (!result.unported) result = screen.input(msg, arg, wait);
    };
    tick();
    tick();
    if ((variant == 1 || variant == 2) && !result.unported) {
        constexpr unsigned point = 226 | (274 << 16);
        result = screen.pointer(point);
        input(variant == 2 ? 0x204 : 0x201, point);
        input(variant == 2 ? 0x205 : 0x202, point);
        if (variant == 1) input(0x100, 'M');
    }
    tick();
    constexpr unsigned t = 0x50451c, u = 0x4ea818;
    constexpr unsigned fields[][2]{
        {0x4b6564,4},{0x4b6168,2},{0x4b60ec,6},{0x4b264c,1},
        {0x4b2640,2},{0x4b274c,2},{0x544192,2},{t+18,1},{u+37,1},
        {u+21,1},{0x4da378,360},{0x4da4e8,8},{0x556980,4},{0x542530,4}
    };
    const auto label = "level 1 player mode keys " + std::to_string(variant);
    unsigned step = 0;
    const auto snapshot = [&] {
        std::vector<std::uint8_t> bytes;
        for (const auto& [address, length] : fields)
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(address + i, 0));
        const auto& ref = test.samples[step];
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && state == ref.state && rng == ref.rng &&
                        front == ref.front && back == ref.back;
        suite.report(label + " step " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/"
                           << ref.state << " rng " << rng << "/" << ref.rng << " pages " << front << "/"
                           << ref.front << " " << back << "/" << ref.back << std::dec << '\n';
    };
    snapshot();
    for (auto key = test.first; key < 0x7c; ++key) {
        if (variant == 3) {
            m.w8(t + 18, m.u8(t + 18, 0) | (key == 0x7a ? 48 : 16), 0);
            m.w8(u + 37, m.u8(u + 37, 0) | 128, 0);
            m.w8(u + 21, key < 0x7a ? key - 0x76 : 0, 0);
        }
        input(0x100, key);
        if (result.value != unsigned(key >= 0x78 && variant != 2))
            suite.report(label + " return " + std::to_string(key), false);
        snapshot();
        if (variant == 3) {
            m.w8(u + 21, 0, 0);
            if (key == 0x7a) m.w8(t + 18, m.u8(t + 18, 0) & ~32, 0);
        }
        tick();
        snapshot();
    }
}
