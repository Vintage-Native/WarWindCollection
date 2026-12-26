// checks/ww1/check-dialogs.py uses a synthetic file search and two sets of
// profile answers. No multiplayer provider or host map directory is used.
struct LobbyFileTrace final : LobbyFiles {
    Memory& m;
    Heap& heap;
    std::vector<std::uint8_t> log;
    bool profile = false, populated = false, supplied = false, valid = true;
    unsigned searches = 0, directories = 0, position = 0;
    LobbyFileTrace(Memory& memory, Heap& arena) : m(memory), heap(arena) {}

    void append(unsigned n) {
        for (unsigned i = 0; i < 4; ++i) log.push_back(n >> (8 * i));
    }
    void string(std::string_view value) {
        log.insert(log.end(), value.begin(), value.end());
        log.push_back(0);
    }
    std::string directory() override {
        if (!directories++) return "C:Z";
        return profile ? "C:" : "C:A";
    }
    void change_directory(std::string_view path) override {
        valid &= path == (directories == 1 ? "maps\\" : "C:Z");
        if (!profile) string(path);
    }
    std::optional<std::string> first(std::string_view pattern) override {
        valid &= heap.live_blocks() == searches;
        if (searches) {
            const auto table = m.u32(0x612760, 0);
            valid &= table && heap.block(table).size() == 592;
        }
        ++searches;
        string(pattern);
        position = 0;
        if (!populated) return {};
        return "A.wsc";
    }
    std::optional<std::string> next() override {
        if (position++) return {};
        return "B.wsc";
    }
    void close() override { log.push_back(42); }
    unsigned number(std::string_view path, unsigned section, unsigned key, unsigned fallback) override {
        if (!profile) {
            valid &= section == 0x4b1b9c && key == 0x4b1ba4 && !fallback && path.size() > 12;
            string(path);
            return path.size() > 12 ? path[12] - 'A' : 0;
        }
        for (auto word : {section, key, fallback}) append(word);
        string(path);
        return supplied ? key : fallback;
    }
    std::string text(std::string_view path, unsigned section, unsigned key, unsigned fallback,
                     unsigned dest, unsigned capacity) override {
        if (profile) {
            for (auto word : {section, key, fallback, dest, capacity}) append(word);
        } else {
            valid &= section == 0x4b1b9c && key == 0x4b1b94 && dest == fallback + 260 && capacity == 33;
        }
        string(path);
        return lobby_string(m, supplied ? key : fallback, 0x486efd);
    }
};

void lobby_map_checks(Suite& suite, const ExeImage& exe) {
    for (unsigned i = 0; i < 4; ++i) {
        Memory m;
        Heap heap(m);
        LobbyFileTrace files(m, heap);
        std::array<std::uint8_t, 4> prefix{};
        std::array<std::uint8_t, 0x400> globals{};
        std::array<std::uint8_t, 3 * 294> records{};
        constexpr std::uint8_t root[] = {'m','a','p','s','\\',0};
        m.map(0x4b2718, std::span<std::uint8_t>(prefix));
        m.map(0x4b1b74, exe.bytes(0x4b1b74, 0x2e0));
        m.map(0x38e000, root);
        m.map(0x38d000, std::span<std::uint8_t>(records));
        m.map(0x612760, std::span<std::uint8_t>(globals));
        m.w32(0x4b2718, 0x38e000, 0);
        if (i < 2) {
            records.fill(0xa5);
            files.populated = i;
            m.w32(0x612af8, 9, 0);
            if (i) m.w32(0x612760, heap.malloc(16), 0);
            const auto result = enumerate_lobby_maps(m, heap, files);
            const auto table = m.u32(0x612760, 0);
            const auto calls = crc32(files.log);
            files.log.clear();
            files.append(m.u32(0x612af8, 0));
            if (table) {
                for (unsigned j = 0; j < 588; ++j) files.log.push_back(m.u8(table + j, 0));
            } else {
                files.log.insert(files.log.end(), records.begin(), records.begin() + 588);
            }
            const auto data = crc32(files.log);
            const bool same = !result.unported && files.valid && files.searches == 1 + i &&
                files.directories == 2 * i && bool(table) == bool(i) && heap.live_blocks() == i &&
                calls == (i ? 0xd4822fd8 : 0xd28b3d71) && data == (i ? 0xfc2eacdf : 0x91ca5f99);
            suite.report(i ? "lobby map search with two files" : "lobby map search empty", same);
            if (!same) suite.out << "  stop " << std::hex << result.unported << " calls " << calls
                                 << " table " << data << std::dec << '\n';
        } else {
            files.profile = true;
            files.supplied = i == 3;
            std::memcpy(records.data() + 2 * 294, "case.ini", 9);
            globals.fill(0xa5);
            m.w32(0x612760, 0x38d000, 0);
            const auto result = read_lobby_map(m, files, 2);
            const auto calls = crc32(files.log);
            const auto data = crc32(std::span(globals).subspan(4, 916));
            const bool same = !result.unported && files.valid && files.directories == 2 &&
                calls == 0xe04fbc0f && data == (files.supplied ? 0x4eed4a40 : 0x3d3f1932);
            suite.report(files.supplied ? "lobby profile supplied values" : "lobby profile defaults", same);
            if (!same) suite.out << "  stop " << std::hex << result.unported << " calls " << calls
                                 << " profile " << data << std::dec << '\n';
        }
    }
}
