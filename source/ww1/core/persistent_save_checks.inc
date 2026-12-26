// checks/ww1/check-persistent-save.py. The guest fails below fwrite. SaveSink
// returns the number of bytes retained, including a partial current item.
void persistent_save_checks(Suite& suite, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    struct Sample {
        unsigned first, partial, prompts, index, length, stream, body, state, front, back;
    };
    constexpr Sample rows[]{
#include "persistent_save_refs.inc"
    };
    constexpr unsigned fields[][2]{
        {0x4b25a4,4},{0x4b74b8,5},{0x4b2744,4},{0x4c2c24,1},{0x4c2d57,1},{0x4c2b2c,4},
        {0x4b271c,6},{0x4b33c4,4},{0x4c29ec,4}
    };
    for (unsigned start = 0; start < std::size(rows); start += rows[start].prompts) {
        const auto& group = rows[start];
        MainMenu screen(resources, exe, nullptr, &midi);
        const auto name = "persistent save failure at write " + std::to_string(group.first);
        unsigned writes = 0, dialogs = 0, exits = 0;
        std::vector<std::uint8_t> saved;
        bool ok = !open_first_briefing(screen).unported;
        screen.choose_file = [&](const MainMenu::FileDialog& dialog) {
            ok &= dialog.save;
            return std::string("FAIL.SAV");
        };
        screen.open_save = [&](const std::string&) -> MainMenu::SaveSink {
            return [&](std::span<const std::uint8_t> data) {
                ++writes;
                const auto n = writes < group.first ? data.size() : writes == group.first ? group.partial : 0;
                if (n > data.size()) { ok = false; return std::size_t{}; }
                saved.insert(saved.end(), data.begin(), data.begin() + n);
                return n;
            };
        };
        screen.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
            if (dialogs >= group.prompts) { ok = false; return 6u; }
            const auto& ref = rows[start + dialogs];
            std::vector<std::uint8_t> state;
            for (auto [at, size] : fields)
                for (unsigned j = 0; j < size; ++j) state.push_back(screen.memory.u8(at + j, 0));
            const auto message = crc32({reinterpret_cast<const std::uint8_t*>(body.data()), body.size()});
            const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
            const bool matched = style == 0x14 && title == "An ERROR has occurred" &&
                ref.index == dialogs && ref.first + dialogs == writes && message == ref.body &&
                saved.size() == ref.length && crc32(saved) == ref.stream && crc32(state) == ref.state &&
                front == ref.front && back == ref.back;
            suite.report(name + " prompt " + std::to_string(dialogs), matched);
            if (!matched)
                suite.out << "  writes " << writes << " bytes " << saved.size() << " CRC " << std::hex << crc32(saved)
                          << " expected " << ref.stream << " state " << crc32(state) << "/" << ref.state << " pages "
                          << front << "/" << back << " message " << message << "/" << ref.body << std::dec << '\n';
            return ++dialogs == group.prompts ? 6u : 7u;
        };
        screen.post_close = [&] { ++exits; };
        constexpr unsigned point = 580 | (380 << 16);
        ok &= !screen.pointer(point).unported;
        for (auto event : {0x201, 0x202}) ok &= !screen.input(event, point, [](unsigned) {}).unported;
        suite.report(name + " exit", ok && exits == 1 && dialogs == group.prompts &&
                     writes == group.first + group.prompts - 1);
    }
}
