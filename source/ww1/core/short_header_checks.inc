// checks/ww1/check-short-header.py and checks/ww1/check-save-tables.py.
// Continue once on an interrupted record read and compare the next dialog.
void short_header_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi,
                         std::span<const std::uint8_t> saved, SaveRoute route = SaveRoute::menu_briefing) {
    struct Sample {
        unsigned route, length, wrong, prompts, index, style, body, state, front, back;
    };
    static constexpr Sample initial[]{
#include "short_header_refs.inc"
#include "short_record_refs.inc"
#include "short_table_refs.inc"
#include "short_later_refs.inc"
    };
    static constexpr Sample moving[]{
#include "short_moving_refs.inc"
    };
    static constexpr Sample queued[]{
#include "short_requests_refs.inc"
    };
    static constexpr Sample cached[]{
#include "short_cache_refs.inc"
    };
    static constexpr Sample nested[]{
#include "short_nested_refs.inc"
    };
    std::span<const Sample> rows = initial;
    if (route == SaveRoute::moving) rows = moving;
    if (route == SaveRoute::queued) rows = queued;
    if (route == SaveRoute::cached) rows = cached;
    if (route == SaveRoute::nested) rows = nested;
    constexpr unsigned fields[][2]{
        {0x4b25a4,4},{0x4b6e84,8},{0x4c2c24,1},{0x4c2d57,1},{0x4c2b2c,4},{0x4b271c,6},{0x4c29ec,4}
    };
    for (unsigned start = 0; start < std::size(rows); start += rows[start].prompts) {
        const auto& group = rows[start];
        const bool briefing = group.route == 1, campaign = group.route == 2;
        const auto name = std::string(route == SaveRoute::nested ? "nested parameter" :
                                      route == SaveRoute::cached ? "remembered sprite" :
                                      route == SaveRoute::moving ? "moving" : route == SaveRoute::queued ? "queued" :
                                      briefing ? "briefing" : campaign ? "campaign" : "menu") +
                          (group.length < 10 ? " short header " : " short record ") +
                          std::to_string(group.length) + (group.wrong ? " changed" : "");
        if (group.length > saved.size()) {
            suite.report(name + " missing save", false);
            continue;
        }
        MainMenu screen(resources, exe, nullptr, &midi);
        auto& m = screen.memory;
        bool ok = briefing ? !open_first_briefing(screen).unported : !screen.enter().unported;
        if (campaign) ok &= !screen.idle(0).unported && !screen.input(0x100, 0x70, [](unsigned) {}).unported;
        if (!briefing) ok &= !screen.idle(62).unported;
        // The WW.EXE probe tags both ends after mission cleanup, before
        // the first set read. Each entity table must be clear at its prompt.
        unsigned first_byte = 0, last_byte = 0;
        for (auto [start, address, bytes] : {
                std::array{92218u, 0x5044a0u, 124u * 2048},
                std::array{346178u, 0x4ea7a0u, 120u * 255},
                std::array{376786u, 0x503f28u, 7u * 200},
                std::array{378194u, 0x4e9800u, 40u * 100}}) {
            if (group.length >= start && group.length < start + 8) {
                first_byte = address;
                last_byte = address + bytes - 1;
            }
        }
        bool tagged = false;
        if (first_byte) screen.load_pump = [&] {
            if (tagged) return;
            m.w8(first_byte, 0xa5, 0);
            m.w8(last_byte, 0x5a, 0);
            tagged = true;
        };
        unsigned dialogs = 0, exits = 0;
        screen.choose_file = [&](const MainMenu::FileDialog& dialog) {
            ok &= !dialog.save;
            return std::string("SHORT.SAV");
        };
        screen.read_game = [&](const std::string&) {
            std::vector<std::uint8_t> bytes(saved.begin(), saved.begin() + group.length);
            if (group.wrong) bytes.back() ^= 1;
            return std::optional{bytes};
        };
        screen.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
            if (dialogs >= group.prompts) { ok = false; return style == 0x14 ? 6u : 7u; }
            if (!dialogs && first_byte)
                suite.report(name + " cleared table", tagged && !m.u8(first_byte, 0) && !m.u8(last_byte, 0));
            const auto& ref = rows[start + dialogs];
            std::vector<std::uint8_t> bytes;
            for (auto [at, size] : fields)
                for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at + i, 0));
            const auto message = crc32({reinterpret_cast<const std::uint8_t*>(body.data()), body.size()});
            const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
            const bool matched = ref.index == dialogs && style == ref.style && message == ref.body &&
                                 title == (style == 0x14 ? "An ERROR has occurred" : "Warning message") &&
                                 crc32(bytes) == ref.state && front == ref.front && back == ref.back;
            suite.report(name + " prompt " + std::to_string(dialogs), matched);
            if (!matched)
                suite.out << "  style " << std::hex << style << " body " << message << "/" << ref.body
                          << " state " << crc32(bytes) << "/" << ref.state << " pages "
                          << front << "/" << ref.front << " " << back << "/" << ref.back << std::dec << '\n';
            ++dialogs;
            return dialogs == group.prompts || style == 0x44 ? 6u : 7u;
        };
        screen.post_close = [&] { ++exits; };
        const auto point = briefing ? 580u | (355 << 16) : campaign ? 501u | (85 << 16) : 100u | (240 << 16);
        ok &= !screen.pointer(point).unported && !screen.input(0x201, point, [](unsigned) {}).unported;
        const auto result = screen.input(0x202, point, [](unsigned) {});
        suite.report(name + " exit", ok && !result.unported && !result.value && exits == 1 && dialogs == group.prompts);
    }
}
