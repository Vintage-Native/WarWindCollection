// checks/ww1/check-setting-keys.py. The key, timer, music and preference
// samples all come from the same Level 1 runs.
struct SettingKeys {
    std::string_view keys;
    struct Sample { unsigned state, rng, front, back, handled, selection; };
    std::array<Sample, 29> samples;
};
constexpr SettingKeys setting_keys[]{
#include "setting_key_refs.inc"
};

void setting_keys_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& run = setting_keys[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    const auto wait = [](unsigned) {};
    unsigned now = 0;
    const auto tick = [&] { if (!result.unported) result = screen.idle(now += 80); };
    const auto input = [&](unsigned msg, unsigned arg, bool shift = false) {
        if (!result.unported) result = screen.input(msg, arg, wait, {false, shift, false, false});
    };
    tick();
    tick();
    if (variant >= 2 && !result.unported) {
        constexpr unsigned point = 226 | (274 << 16);
        result = screen.pointer(point);
        input(variant == 2 ? 0x204 : 0x201, point);
        input(variant == 2 ? 0x205 : 0x202, point);
        if (variant == 3) input(0x100, 'M');
    }
    tick();
    m.w8(0x4b76b4, 5, 0);
    m.w8(0x4b76b5, 1, 0);
    screen.apply_game_settings();
    constexpr unsigned fields[][2]{
        {0x4b76b4,2},{0x4b26a0,40},{0x4b6168,2},{0x4b60ec,6},{0x4b264c,1},
        {0x4b2640,2},{0x4b274c,2},{0x542530,4},{0x4b33c4,12}
    };
    MainMenu::UnitTrace trace{};
    trace.checkpoint = 0;
    screen.unit_trace = &trace;
    unsigned writes = 0, written = 0xffffffff, handled = 0;
    bool order = true;
    screen.write_setting = [&](const char* name, unsigned value) {
        order &= std::string_view(name) == "Music Selection" &&
                 trace.music_requests == std::vector<unsigned>{0xffffffff, value};
        ++writes;
        written = value;
    };
    const auto sample = [&](unsigned i) {
        std::vector<std::uint8_t> bytes;
        for (auto [address, length] : fields)
            for (unsigned j = 0; j < length; ++j) bytes.push_back(m.u8(address + j, 0));
        const auto& ref = run.samples[i];
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const unsigned music = ref.selection != 0xffffffff;
        const bool ok = !result.unported && state == ref.state && rng == ref.rng && handled == ref.handled &&
                        front == ref.front && back == ref.back && order && writes == music &&
                        written == ref.selection && trace.music_requests.size() == 2 * music;
        suite.report("level 1 setting keys " + std::to_string(variant) + " step " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << "/"
                           << ref.state << " rng " << rng << "/" << ref.rng << " pages " << front << "/"
                           << ref.front << " " << back << "/" << ref.back << " handled " << handled << "/"
                           << ref.handled << " music " << written << "/" << ref.selection << std::dec << '\n';
    };
    unsigned step = 0;
    sample(step++);
    for (const auto c : run.keys) {
        const auto index = std::string_view("=,-.+<_>").find(c);
        if (!variant) {
            m.w16(0x4b26a0, 0x7fff, 0);
            m.w16(0x4b26b4, 0x7fff, 0);
        }
        trace.music_requests.clear();
        written = 0xffffffff;
        writes = 0;
        input(0x100, 0xbb + index % 4, index >= 4);
        handled = result.value;
        sample(step++);
        tick();
        sample(step++);
    }
    screen.unit_trace = nullptr;
    screen.write_setting = {};
}
