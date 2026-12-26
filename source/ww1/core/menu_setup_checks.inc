// Main menu press, synchronous PropertySheetA, release, first three timers.
// Guest FindResourceA is forced to fail here. Setup window tests cover WIZ1.
void menu_setup_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Sample {
        unsigned restricted, x, y, bypass, exclusive, phase, state, flips, front, back, palette;
    };
    constexpr Sample samples[] = {
#include "menu_setup_refs.inc"
    };
    constexpr unsigned fields[][2]{
        {0x4b25a4,4}, {0x4b2638,4}, {0x4b33c4,4}, {0x4b6e9c,4},
        {0x4b6e98,4}, {0x4b6e84,8}, {0x4b342e,1}, {0x4b66ec,4},
        {0x4ba4e0,4}, {0x61a1c4,12}, {0x61a1d8,4}, {0x4c2c24,1},
        {0x4c2d57,1}, {0x4b6ea4,1}, {0x4b2744,4}, {0x61254c,8},
        {0x612564,1}, {0x6124cf,42}, {0x5440f8,0xc0c}
    };
    const auto dialog = read_dialog(exe, 107);
    if (!dialog) {
        suite.report("menu setup missing player dialog", false);
        return;
    }
    static_assert(std::size(samples) % 5 == 0);
    for (unsigned i = 0; i < std::size(samples); i += 5) {
        const auto& input = samples[i];
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        bool ok = !menu.enter().unported;
        if (!input.exclusive) m.w32(0x4c2c08, 0, 0);
        m.w32(0x4b6e90, input.restricted, 0);
        ok &= !menu.idle(0).unported;
        m.w32(0x4c2c20, 11, 0);
        m.w32(0x4ba4e0, 37, 0);
        for (unsigned a = 0; a < 43; ++a) m.w8(0x5440f8 + a, 0xa5, 0);
        MainMenu::UnitTrace trace;
        menu.unit_trace = &trace;
        auto snapshot = [&](unsigned phase, unsigned stop) {
            const auto& ref = samples[i + phase];
            std::vector<std::uint8_t> bytes;
            if (!stop) {
                for (auto [at, length] : fields)
                    for (unsigned j = 0; j < length; ++j) bytes.push_back(m.u8(at + j, 0));
            }
            const auto good = ok && !stop && ref.phase == phase && crc32(bytes) == ref.state &&
                              trace.flips == ref.flips && crc32(menu.front().pixels) == ref.front &&
                              crc32(menu.back().pixels) == ref.back && crc32(menu.palette().entries()) == ref.palette;
            suite.report("main menu setup " + std::to_string(i / 5) + " phase " + std::to_string(phase), good);
            if (!good) suite.out << "  stop " << std::hex << stop << " state " << crc32(bytes) << "/" << ref.state
                                 << " front " << crc32(menu.front().pixels) << "/" << ref.front << " back "
                                 << crc32(menu.back().pixels) << "/" << ref.back << std::dec << " flips "
                                 << trace.flips << "/" << ref.flips << " valid " << ok << '\n';
        };
        LobbyCallbackTrace host(m, *dialog, resources, 0);
        SetupWindowTrace window(resources);
        window.expected_gdi = input.exclusive;
        window.reply = 2;
        window.count = 3 * input.bypass;
        menu.run_setup = [&](Heap& heap) {
            for (unsigned i = 0; i < 42; ++i) m.w8(0x6124cf + i, 0xa5, 0);
            const auto& palette = menu.palette().entries();
            for (unsigned j = 0; j < palette.size(); ++j) ok &= m.u8(0x4c2140 + j, 0) == palette[j];
            ok &= lobby_string(m, m.u32(0x4b2718, 0), 0) == "DATA\\";
            Lobby lobby(m, heap, resources, host, host, host);
            window.on_sheet = [&](SetupState& state) {
                ok &= window.valid && window.gdi_calls == input.exclusive;
                snapshot(0, 0);
                if (input.bypass) {
                    const auto initialized = lobby.initialize_provider(exe, 0x484ae0, state);
                    ok &= !initialized.unported && initialized.value == 1 && state.session.bypass == 1;
                }
            };
            return lobby.setup(ExeImage{}, window);
        };
        const auto sleep = [&](unsigned) { ok = false; };
        const auto press = (240u << 16) | 320;
        const auto release = (input.y << 16) | input.x;
        ok &= !menu.pointer(press).unported;
        ok &= !menu.input(0x201, press, sleep).unported;
        ok &= !menu.pointer(release).unported;
        auto result = menu.input(0x202, release, sleep);
        ok &= window.sheets == 1 && window.lists == 1 && window.valid && window.opened == input.bypass &&
              window.cleared == input.bypass && window.gdi_calls == input.exclusive;
        if (window.sheets == 0) snapshot(0, result.unported ? result.unported : 0x486687);
        for (unsigned phase = 1; phase < 5; ++phase) {
            if (phase > 1 && !result.unported) result = menu.idle(62 * (phase - 1));
            snapshot(phase, result.unported);
        }
    }
}
