// checks/ww1/check-dialogs.py checks the same windows with provider, graphics
// and dialog substitutes. Comparison of heap addresses uses the original
// substitute's labels after checking which allocations are still live.
struct SetupWindowTrace final : SetupWindow {
    unsigned reply = 0, opened = 0, cleared = 0, sheets = 0, bitmaps = 0, deleted = 0, lists = 0;
    unsigned count = 0, provider = 0, bypass = 0;
    unsigned expected_gdi = 0, gdi_calls = 0;
    bool valid = true, populated = false;
    std::function<void(SetupState&)> on_sheet;
    const Resources& resources;
    explicit SetupWindowTrace(const Resources& r) : resources(r) {}

    void flip_to_gdi() override {
        ++gdi_calls;
        valid &= gdi_calls == expected_gdi && !lists && !sheets;
    }
    std::vector<SetupProvider> providers() override {
        ++lists;
        if (populated) return {{"Alpha", 0x38c100}, {"Beta", 0x38c110}};
        return {};
    }
    unsigned bitmap(unsigned owner, std::span<const std::uint8_t> palette,
                    std::span<const std::uint8_t> dib, std::span<const std::uint8_t> pixels) override {
        valid &= owner == 11 && palette.size() == 948 && crc32(palette) == 0x70aa1d42 &&
                 dib.size() == 28064 && crc32(dib) == 0x0da57c2c && pixels.size() == 120 * 225 &&
                 pixels.data() == dib.data() + 0x428 && bitmaps == deleted;
        ++bitmaps;
        return 46;
    }
    void delete_bitmap(unsigned handle) override {
        valid &= handle == 46 && sheets == bitmaps && deleted + 1 == sheets;
        ++deleted;
    }
    void sheet(unsigned owner, std::string_view title, std::span<const WizardPage> pages,
               std::span<const SetupProvider> choices, unsigned bitmap, SetupState& state) override {
        ++sheets;
        valid &= owner == 11 && title == "test wizard" && pages.size() == 6 && choices.size() == (populated ? 3 : 1);
        valid &= bitmap == (bitmaps ? 46u : 0u) && (!bitmaps || (bitmaps == sheets && deleted + 1 == sheets));
        constexpr unsigned procedures[]{0x4852c8, 0x48534c, 0x4855fc, 0x48594c, 0x485c1c, 0x48600c};
        const auto label = [&](unsigned id) {
            const auto data = resources.entry(0x80000000 + id);
            const auto end = std::find(data.begin(), data.end(), 0);
            return std::string_view(reinterpret_cast<const char*>(data.data()), end - data.begin());
        };
        for (unsigned i = 0; i < pages.size() && i < 6; ++i)
            valid &= pages[i].id == 100 + i && pages[i].procedure == procedures[i] && pages[i].title == label(0x22c);
        if (!choices.empty()) valid &= choices[0].data == 0x484ae0 && choices[0].name == label(0x23a);
        if (choices.size() == 3)
            valid &= choices[1].data == 0x38c110 && choices[1].name == "Beta" &&
                     choices[2].data == 0x38c100 && choices[2].name == "Alpha";
        valid &= !state.provider && !state.session.create && !state.session.bypass && !state.session.local_player &&
                 state.after_session == (on_sheet ? 0 : 0xa5) && state.list_flag == (on_sheet ? 0 : 0x5a) &&
                 std::all_of(state.session.remaining.begin(), state.session.remaining.end(), [](auto b) { return !b; });
        if (on_sheet) on_sheet(state);
        else {
            state.provider = provider;
            state.session.bypass = bypass;
            state.session.local_player = 77;
        }
        state.session.remaining[4] = count;
    }
    unsigned dialog(unsigned owner, unsigned id, Lobby&) override {
        valid &= owner == 11 && id == 107 && bitmaps == deleted;
        ++opened;
        return reply;
    }
    void clear_cursor() override { ++cleared; }
};

void setup_window_checks(Suite& suite, const ExeImage& exe, const Resources& resources) {
    const auto dialog = read_dialog(exe, 107);
    if (!dialog) {
        suite.report("setup window layout", false);
        return;
    }
    constexpr unsigned error = 0xffffffff;
    struct Return { unsigned create, reply, slot, crc; };
    constexpr Return cases[]{
        {0,8,0,0xcf598680}, {1,2,0,0xcfa75ead}, {1,error,0,0x30aa11d9},
        {1,8,0,0x2492d52b}, {1,8,7,0xcd1387cd}, {1,8,8,0xf700f5cb}
    };
    struct Caller { unsigned provider, bypass, players, reply, crc; };
    constexpr Caller callers[]{
        {0,0,3,2,0xe0ee0640}, {0,1,3,2,0xc9eff1bd}, {1,0,0,2,0xc9eff1bd},
        {1,0,3,2,0xc9eff1bd}, {1,0,3,8,0x3c4ceef0}, {1,0,3,error,0x3c4ceef0}
    };
    for (unsigned index = 0; index < 14; ++index) {
        Memory m;
        Heap heap(m);
        std::array<std::uint8_t, 0x660> globals{};
        std::array<std::uint8_t, 0x1000> display{};
        std::array<std::uint8_t, 112> slots{};
        std::array<std::uint8_t, 8> handles{};
        std::uint8_t player = 0xa5;
        m.map(0x4b1b00, exe.bytes(0x4b1b00, 12));
        m.map(0x4b342c, std::span<std::uint8_t>(&player, 1));
        m.map(0x4ba490, std::span<std::uint8_t>(handles));
        m.map(0x4ba49c, exe.bytes(0x4ba49c, 24));
        m.map(0x4c2000, std::span<std::uint8_t>(display));
        m.map(0x6124b0, std::span<std::uint8_t>(globals));
        m.map(0x61a150, std::span<std::uint8_t>(slots));
        m.w32(0x4c2c20, 11, 0);
        m.w8(0x612749, 0xa5, 0);
        m.w8(0x61274a, 0x5a, 0);
        for (unsigned i = 0; i < 944; ++i) m.w8(0x4c2168 + i, i % 251, 0);
        LobbyCallbackTrace host(m, *dialog, resources, 0);
        SetupWindowTrace window(resources);
        Lobby lobby(m, heap, resources, host, host, host);
        std::vector<std::uint8_t> data;
        const auto append = [&](unsigned value) {
            for (unsigned i = 0; i < 4; ++i) data.push_back(value >> (8 * i));
        };
        if (index < std::size(cases)) {
            const auto& c = cases[index];
            window.reply = c.reply;
            m.w32(0x4ba490, 0x38c000, 0);
            m.w32(0x61254c, c.create, 0);
            m.w32(0x61255c, 77, 0);
            m.w32(0x612af8, 3, 0);
            if (c.create && c.reply != error) m.w32(0x612760, heap.malloc(882), 0);
            slots.fill(0xa5);
            constexpr unsigned ids[]{88,253,255,254,0x8000004d,99,0,101};
            for (unsigned i = 0; i < 8; ++i) m.w32(0x61a15a + 14*i, i == c.slot ? 77 : ids[i], 0);
            const auto result = lobby.open(window);
            append(result.value);
            append(m.u32(0x612760, 0));
            append(m.u32(0x612af8, 0));
            data.push_back(player);
            data.insert(data.end(), slots.begin(), slots.end());
            std::vector<std::uint8_t> calls;
            if (c.create && c.reply == 8)
                calls = {16,0,0,0,0,11,1,0,0,0,15,0x3e,4,0,0,3,0,0,0};
            const bool ok = !result.unported && window.valid && window.opened == 1 && window.cleared == 1 &&
                            heap.live_blocks() == 0 && host.log == calls && crc32(data) == c.crc;
            suite.report("lobby return " + std::to_string(index), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " slot CRC " << crc32(data)
                               << "/" << c.crc << std::dec << '\n';
        } else if (index < 12) {
            const auto& c = callers[index - 6];
            window.provider = c.provider ? 0x38c000 : 0;
            window.bypass = c.bypass;
            window.count = c.players;
            window.reply = c.reply;
            const auto buffer = heap.malloc(256), first = heap.malloc(16), second = heap.malloc(16);
            m.w32(0x612760, heap.malloc(882), 0);
            m.w32(0x612508, buffer, 0);
            m.w32(0x6124bc, first, 0);
            m.w32(first + 8, heap.malloc(12), 0);
            m.w32(first + 12, second, 0);
            // The original fixture supplies a previously enumerated list and hides WIZ1.
            const ExeImage without_bitmap;
            const auto result = lobby.setup(without_bitmap, window);
            const auto saved = m.u32(0x612508, 0), head = m.u32(0x6124bc, 0);
            append(result.value);
            append(m.u32(0x4ba490, 0));
            append(saved == buffer ? 0x38d000 : saved);
            append(head == first ? 0x38d100 : head);
            data.push_back(m.u8(0x612564, 0));
            const bool opened = c.provider || c.bypass;
            const bool cancel = opened && c.reply == 2;
            std::vector<std::uint8_t> calls;
            if (c.provider && cancel) {
                if (c.players) calls = {13,77,0,0,0};
                calls.insert(calls.end(), {17,18});
            }
            const bool ok = !result.unported && window.valid && window.opened == opened && window.cleared == opened &&
                window.sheets == 1 && !window.bitmaps && host.log == calls && crc32(data) == c.crc &&
                heap.live_blocks() == 2u + (opened ? 0 : 1) + (cancel ? 0 : 4);
            suite.report("setup caller " + std::to_string(index - 6), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " caller CRC " << crc32(data)
                               << "/" << c.crc << std::dec << " live " << heap.live_blocks() << '\n';
        } else {
            window.populated = index == 13;
            const ExeImage without_bitmap;
            const auto& image = window.populated ? exe : without_bitmap;
            const auto first = lobby.setup(image, window);
            const auto head = m.u32(0x4ba494, 0);
            const auto count = heap.live_blocks();
            const auto second = lobby.setup(image, window);
            const bool ok = !first.value && !first.unported && !second.value && !second.unported && window.valid &&
                window.lists == 1 && window.sheets == 2 && window.bitmaps == 2u * window.populated &&
                window.deleted == window.bitmaps && !window.opened && head && head == m.u32(0x4ba494, 0) &&
                count == (window.populated ? 6 : 2) && heap.live_blocks() == count;
            suite.report("setup window reopen " + std::to_string(index - 12), ok);
            if (!ok) suite.out << "  stop " << std::hex << first.unported << " " << second.unported
                               << std::dec << " valid " << window.valid << " sheets " << window.sheets
                               << " bitmaps " << window.bitmaps << " live " << count << '\n';
        }
    }
}
