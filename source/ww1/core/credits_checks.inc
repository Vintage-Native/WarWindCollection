// Two original display pages, including the software cursor. See
// checks/ww1/check-credits.py. The longer scroll paths use check-menu.py.
void credits_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    enum class Action { open, idle, ticks, jump, hover, exit, redraw };
    struct Sample {
        bool campaign;
        Action action;
        unsigned x, y;
        int position;
        unsigned clock, lines, controls, counter, suppressed, cursor, repeat, front, back, palette;
    };
    constexpr Sample samples[] = {
#include "credits_refs.inc"
    };
    const auto filename = suite.data_directory / "CREDITS.TXT";
    const auto file = read_file(filename);
    auto converted = file;
    for (auto& c : converted) {
        if (c == 0x1b) break;
        if (c == '\r') c = ' ';
        if (c == '\n') c = 0;
    }
    for (const bool campaign : {false, true}) {
        MainMenu menu(resources, exe, nullptr, &midi);
        auto& m = menu.memory;
        unsigned reads = 0;
        menu.read_credits = [&] { ++reads; return file; };
        bool ok = true;
        auto run = [&](Passage p) {
            if (p.unported) suite.out << "  credits stopped at " << std::hex << p.unported << std::dec << '\n';
            ok &= p.unported == 0;
        };
        auto event = [&](unsigned msg, unsigned argument) {
            run(menu.input(msg, argument, [](unsigned) {}));
        };
        auto steps = [&](unsigned count) {
            while (count-- && ok) run(menu.idle(m.u32(0x4c29ec, 0) + 32));
        };
        auto open = [&](unsigned time, unsigned pos) {
            m.w32(0x4c29ec, time, 0);
            run(menu.pointer(pos));
            event(0x201, pos);
            event(0x202, pos);
            const auto address = m.u32(0x4b76bc, 0);
            if (!address) return false;
            for (unsigned i = 0; i < converted.size(); ++i)
                if (m.u8(address + i, 0) != converted[i]) return false;
            return true;
        };
        run(menu.enter());
        if (campaign) {
            event(0x100, 0x70);
            run(menu.idle(0));
        }
        const unsigned previous = campaign ? 0x4713e8 : 0x468bf0;
        unsigned index = 0;
        for (const auto& c : samples) {
            if (c.campaign != campaign) continue;
            const auto point = (c.y << 16) | c.x;
            switch (c.action) {
            case Action::open: ok &= open(100, point); break;
            case Action::idle:
            case Action::redraw: run(menu.idle(c.x)); break;
            case Action::ticks: steps(c.x); break;
            case Action::jump:
                event(0x201, point);
                event(0x202, point);
                steps(7);
                break;
            case Action::hover: run(menu.pointer(point)); steps(1); break;
            case Action::exit: event(0x100, 13); break;
            }
            const bool active = c.action != Action::exit && c.action != Action::redraw;
            const bool state = reads == 1 && m.u32(0x4b25a4, 0) == (active ? 0x471d54 : previous)
                && m.u32(0x4b6e84, 0) == (campaign ? 3u : 1u) && m.u32(0x5e1d80, 0) == previous
                && m.u32(0x5e1d90, 0) == static_cast<unsigned>(c.position) && m.u32(0x5e1d98, 0) == c.clock
                && m.u32(0x4b7740, 0) == c.lines && m.u32(0x4b76f8, 0) == c.controls
                && m.u8(0x4c2c24, 0) == c.counter && m.u8(0x4c2d57, 0) == c.suppressed
                && m.u32(0x4c2c2d, 0) == c.cursor && m.u32(0x4c2d58, 0) == c.repeat;
            const auto front = crc32(menu.front().pixels), back = crc32(menu.back().pixels);
            const auto palette = crc32(menu.palette().entries());
            const bool match = ok && state && front == c.front && back == c.back && palette == c.palette;
            suite.report(std::string(campaign ? "options" : "main") + " credits " + std::to_string(index++), match);
            if (!match)
                suite.out << "  credits state " << state << " position " << static_cast<int>(m.u32(0x5e1d90, 0))
                          << " clock " << m.u32(0x5e1d98, 0) << " pages " << std::hex << front << ' '
                          << back << " palette " << palette << std::dec << '\n';
            if (!ok) break;
        }
        if (!ok || campaign) continue;
        const unsigned point = (270U << 16) | 510;
        const auto old = m.u32(0x4b76bc, 0);
        ok &= open(3344, point);
        steps(1);
        suite.report("credits second visit", ok && reads == 2 && m.u32(0x4b76bc, 0) != old &&
                     m.u32(0x4b7740, 0) == 456 && crc32(menu.front().pixels) == 0xd4f77f59);
        event(0x100, 27);
        event(0x100, 13);
        suite.report("credits second jump equality", ok && menu.in_credits() &&
                     m.u32(0x5e1d90, 0) == 0u - 5952);
        steps(7);
        const bool final_page = m.u32(0x5e1d90, 0) == 0u - 5964 && crc32(menu.front().pixels) == 0x7b282829;
        event(0x201, point);
        suite.report("credits second page and mouse return", ok && final_page && m.u32(0x4b25a4, 0) == previous);
    }

    MainMenu screen(resources, exe, nullptr, &midi);
    screen.read_credits = [&] { return file; };
    const unsigned point = (270U << 16) | 510;
    const auto sleep = [](unsigned) {};
    bool ok = !screen.enter().unported;
    screen.memory.w32(0x4c29ec, 100, 0);
    ok &= !screen.pointer(point).unported && !screen.input(0x201, point, sleep).unported
          && !screen.input(0x202, point, sleep).unported;
    for (unsigned step = 1; ok && step <= 1855; ++step)
        ok &= !screen.idle(100 + step * 32).unported;
    suite.report("credits 1855 scroll timers", ok && screen.memory.u32(0x5e1d90, 0) == 0u - 3228 &&
                 screen.memory.u32(0x5e1d98, 0) == 59460 && crc32(screen.front().pixels) == 0x7b282829);
    suite.report("credits natural keyboard return", ok && !screen.input(0x100, 13, sleep).unported &&
                 screen.memory.u32(0x4b25a4, 0) == 0x468bf0);
}
