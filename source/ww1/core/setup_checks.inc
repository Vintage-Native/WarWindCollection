// checks/ww1/check-dialogs.py --setup-crcs. Trace the same ordered calls and
// post-callback fields as the original guest, using its synthetic handles.
struct WizardTrace final : SetupEvents {
    const ResourceArchive& strings;
    SetupState state;
    std::vector<std::uint8_t> bytes;
    bool valid = true;
    std::uint32_t number = 0, list_reply = 7, item = 77, error = 0;
    bool initialized = false, named = true, thread = true, retry_once = false;

    explicit WizardTrace(const ResourceArchive& archive) : strings(archive) {
        state.provider_list = 304;
        state.game_list = 303;
        state.create_button = 1004;
        state.join_button = 1005;
        state.provider = 0x38c000;
        state.session.application_id = 0x484ad0;
        state.sheet = 22;
    }

    void append(std::uint32_t value, unsigned size = 4) {
        for (unsigned i = 0; i < size; ++i)
            bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
    void words(std::initializer_list<std::uint32_t> data) {
        for (auto d : data) append(d);
    }
    void event(std::uint8_t tag, std::initializer_list<std::uint32_t> data) {
        bytes.push_back(tag);
        words(data);
    }
    void string(std::string_view value) {
        bytes.insert(bytes.end(), value.begin(), value.end());
        bytes.push_back(0);
    }
    void supply(std::span<char> dst) {
        if (dst.size() < 4) valid = false;
        else std::memcpy(dst.data(), "ABC", 4);
    }
    SetupHandle find(std::uint16_t id) override {
        append(id, 2);
        return (id == 307 || id == 1007) ? 0 : id;
    }
    void focus(SetupHandle h) override { event(3, {h}); }
    void result(std::int32_t n) override { event(1, {11, 0, static_cast<std::uint32_t>(n)}); }
    void post_buttons(SetupHandle h, unsigned mask) override { event(2, {h, 0x470, 0, mask}); }
    std::uint32_t send(SetupHandle h, SetupMessage msg, std::uint32_t w) override {
        event(4, {h, static_cast<std::uint32_t>(msg), w, 0});
        return msg == SetupMessage::item_data ? item : list_reply;
    }
    void set_text(SetupHandle h, std::string_view value) override {
        append(h);
        string(value);
    }
    void get_text(SetupHandle h, std::span<char> dst) override {
        if (dst.data() == state.password.data()) {
            event(6, {h, 0x6124c0, static_cast<std::uint32_t>(dst.size())});
            return;
        }
        append(h, 1);
        append(dst.size(), 1);
        if (named) supply(dst);
        else if (!dst.empty()) dst.front() = '\0';
    }
    std::uint32_t read_number(SetupKey key, std::uint32_t fallback) override {
        words({static_cast<std::uint32_t>(key), fallback});
        return number;
    }
    void read_text(SetupKey key, std::span<char> dst, std::uint32_t fallback) override {
        words({static_cast<std::uint32_t>(key), static_cast<std::uint32_t>(dst.size()), fallback});
        supply(dst);
    }
    void save_number(SetupKey key, std::uint32_t n) override {
        words({static_cast<std::uint32_t>(key), n});
    }
    void save_text(SetupKey key, std::string_view value) override {
        append(static_cast<std::uint32_t>(key));
        if (value.data() == state.password.data()) append(0x6124c0);
        else string(value);
    }
    void report(std::uint32_t id, std::optional<unsigned> level, std::optional<unsigned> detail) override {
        if (level) append(*level);
        valid &= resource_archive(id) == 0;
        append(strings.entry_offset(resource_index(id)).value_or(0));
        if (detail) append(*detail);
    }
    bool initialize_provider(std::uint32_t data, SetupState& s) override {
        valid &= &s == &state;
        append(data);
        return initialized;
    }
    void stop_worker(SetupHandle worker) override { event(7, {worker, 0}); }
    SetupHandle start_worker(std::uint32_t entry, std::uint32_t& id) override {
        valid &= &id == &state.worker_id;
        event(5, {0, 0, entry, 0, 0, 0x6124fc});
        return thread ? 42 : 0;
    }
    SetupHandle load_cursor(std::uint32_t id) override {
        event(12, {0, id});
        return 19;
    }
    void set_cursor(SetupHandle cursor) override { event(13, {cursor}); }
    void enumerate(SetupHandle provider, unsigned timeout, std::uint32_t callback,
                   SetupHandle list, unsigned flags) override {
        event(14, {provider, timeout, callback, list, flags});
    }
    std::uint32_t open(SetupHandle provider, const SetupDescriptor& d) override {
        append(provider);
        bytes.insert(bytes.end(), d.begin(), d.end());
        return error;
    }
    std::uint32_t create_player(SetupHandle provider, std::uint32_t& player, std::string_view name,
                                std::uint32_t role, std::uint32_t& handle) override {
        valid &= &player == &state.session.local_player && name.data() == state.player_name.data()
                 && &handle == &state.session.player_event;
        event(8, {provider, 0x61255c, 0x612510, role, 0x612554});
        const auto reply = error;
        if (retry_once) error = 0;
        return reply;
    }
    void delay(unsigned ms) override { event(9, {ms}); }
    void release(SetupHandle provider) override { event(10, {provider}); }
    void close(SetupHandle provider) override { event(11, {provider}); }
};

void setup_checks(Suite& suite, const ExeImage& exe, const Resources& resources, const ResourceArchive& strings) {
    using Notice = SetupNotice;
    struct Case {
        std::uint16_t page;
        Notice notice;
        const char* name;
        std::uint32_t crc;
        std::uint32_t create = 0, bypass = 0, setting = 0;
        std::int32_t selection = 0;
        bool worker = false, named = true, retry_once = false;
    };
    constexpr Case cases[] = {
        {100, Notice::activate, "welcome", 0x1abd1e83U},
        {101, Notice::activate, "restore provider", 0x2b269e2bU, 0, 0, 2},
        {102, Notice::activate, "bypass choice", 0x0131bc69U, 0, 1},
        {102, Notice::activate, "restore Join", 0x9027ef1bU},
        {102, Notice::activate, "restore Create", 0x61da7d8fU, 0, 0, 1},
        {102, Notice::activate, "choice 2", 0x9027ef1bU, 0, 0, 2},
        {103, Notice::activate, "skip game name", 0xe5a71f66U},
        {103, Notice::activate, "bypass game name", 0xe5a71f66U, 1, 1},
        {103, Notice::activate, "restore game name", 0x387fe92aU, 1},
        {104, Notice::activate, "skip list", 0xe5a71f66U, 1},
        {104, Notice::activate, "start list", 0x350bbe51U},
        {105, Notice::activate, "restore player name", 0xe4345535U},
        {104, Notice::activate, "replace worker", 0x71b331c6U, 0, 0, 0, 0, true},
        {104, Notice::activate, "worker failure", 0xe2e8d4d0U, 0, 0, 1},
        {101, Notice::next, "no provider selected", 0x92d951c7U, 0, 0, 0, -1},
        {101, Notice::next, "empty provider data", 0xed0687c6U, 0, 0, 0, 2},
        {101, Notice::next, "provider failure", 0xfdfc3db9U, 0, 0, 1, 2},
        {101, Notice::next, "provider ready", 0xb3c163e5U, 0, 0, 2, 2},
        {102, Notice::next, "unchecked", 0x03a775ebU},
        {102, Notice::next, "checked", 0xbffc96d8U, 1, 0, 1},
        {102, Notice::next, "indeterminate", 0x03a775ebU, 0, 0, 2},
        {103, Notice::next, "empty game name", 0x11a37bf8U, 0, 0, 0, 0, false, false},
        {105, Notice::finish, "empty player name", 0xf8a52d47U, 0, 0, 0, 0, false, false},
        {103, Notice::next, "create", 0x5eefb7d3U},
        {103, Notice::next, "create failure", 0x54f25f6fU, 0, 0, 1},
        {104, Notice::next, "no game selected", 0xad16eb4bU, 0, 0, 0, -1},
        {104, Notice::next, "join", 0xbf276618U, 0, 0, 0, 3},
        {104, Notice::next, "join 0x8877000a", 0x47b71425U, 0, 0, 0x8877000aU, 3},
        {104, Notice::next, "join failure", 0xd27b5e22U, 0, 0, 1, 3},
        {104, Notice::next, "join with worker", 0x79b0ec08U, 0, 0, 0, 3, true},
        {105, Notice::finish, "bypass", 0xaf7ad8acU, 0, 1},
        {105, Notice::finish, "join player", 0xd7e710f9U},
        {105, Notice::finish, "create player", 0xfd738627U, 1},
        {105, Notice::finish, "player failure", 0x16d9791eU, 0, 0, 1},
        {105, Notice::finish, "player 0x88770028", 0xb57296c7U, 1, 0, 0x88770028U},
        {105, Notice::finish, "player 0x8877003c", 0x4ef321b7U, 0, 0, 0x8877003cU},
        {105, Notice::finish, "successful retry", 0x1a9e741bU, 0, 0, 0x88770028U, 0, false, true, true},
    };
    for (const auto& c : cases) {
        WizardTrace t(strings);
        auto& s = t.state;
        s.session.create = c.create;
        s.session.bypass = c.bypass;
        t.named = c.named;
        if (c.worker) {
            s.worker = 42;
            s.worker_id = 99;
        }
        if (c.notice == Notice::activate) {
            s.sheet = 0;
            s.list_flag = 0xff;
            s.session.application_id = 0;
            t.number = c.setting;
            t.thread = c.page != 104 || !c.setting;
        } else if (c.page == 101) {
            s.provider_index = c.selection;
            t.item = c.setting ? 77 : 0;
            t.initialized = c.setting == 2;
        } else if (c.page == 102) {
            t.list_reply = c.setting;
        } else {
            if (c.page == 104) t.list_reply = c.selection;
            t.error = c.setting;
            t.retry_once = c.retry_once;
        }
        const auto result = notify_setup_page(exe, resources, c.page, c.notice, 22, t, s);
        t.append(result.value_or(false), 1);
        if (c.page == 101) t.append(s.provider_index, 1);
        if ((c.page == 102 && c.bypass) || (c.notice == Notice::next && (c.page == 102 || c.page == 103)))
            t.append(s.session.create, 1);
        if (c.notice == Notice::finish && c.named && !c.bypass) t.append(s.status);
        if (c.page == 104 && c.notice == Notice::activate && !c.create) {
            t.words({s.worker_list, s.worker_id, s.worker, s.enumeration_count, s.session.application_id});
            t.append(s.list_flag, 1);
        } else if (c.worker) {
            t.words({s.worker_id, s.worker});
        }
        suite.report("setup " + std::to_string(c.page) + " " + c.name,
                     result.has_value() && t.valid && crc32(t.bytes) == c.crc);
    }

    struct Command { std::uint16_t page, code, id; std::uint32_t crc; };
    constexpr Command commands[] = {
        {101, 0, 999, 0x262e28ddU}, {101, 1, 999, 0xe05e9a7bU},
        {101, 2, 999, 0xbffb0157U}, {101, 3, 999, 0x262e28ddU},
        {104, 0, 999, 0x262e28ddU}, {104, 1, 999, 0x7fd238b8U},
        {104, 2, 999, 0x454a0563U}, {104, 3, 999, 0x262e28ddU},
        {102, 0, 1004, 0x83dd7468U}, {102, 0, 1005, 0x108f1e87U},
        {102, 1, 1004, 0x262e28ddU}, {102, 0, 1006, 0x262e28ddU},
    };
    for (const auto& c : commands) {
        WizardTrace t(strings);
        auto& s = t.state;
        s.provider_index = 4;
        s.game_index = 5;
        s.session.create = 9;
        const auto result = command_setup_page(resources, c.page, c.code, c.id, 88, t, s);
        t.append(result.value_or(false), 1);
        t.words({s.provider_list, static_cast<std::uint32_t>(s.provider_index),
                 s.game_list, static_cast<std::uint32_t>(s.game_index), s.session.create});
        suite.report("setup " + std::to_string(c.page) + " command " + std::to_string(c.code) +
                     " control " + std::to_string(c.id), result.has_value() && t.valid && crc32(t.bytes) == c.crc);
    }

    constexpr std::uint32_t teardown[2][6][2] = {
        {{0xfb3f2cb8U, 0xcb18f5a4U}, {0x96a570a2U, 0xa682a9beU}, {0x8dcd6be6U, 0x9d1ef2dfU},
         {0xfb3f2cb8U, 0xcb18f5a4U}, {0x11a63734U, 0xfe17d52dU}, {0x11a63734U, 0x940f6205U}},
        {{0xfb3f2cb8U, 0xcb18f5a4U}, {0x96a570a2U, 0xa682a9beU}, {0x8dcd6be6U, 0x9d1ef2dfU},
         {0x8dcd6be6U, 0x9d1ef2dfU}, {0x8dcd6be6U, 0x7546b0fbU}, {0x8dcd6be6U, 0x9d1ef2dfU}},
    };
    for (auto notice : {Notice::back, Notice::query_cancel}) {
        for (std::uint16_t page = 100; page <= 105; ++page) {
            for (bool provider : {false, true}) {
                WizardTrace t(strings);
                auto& s = t.state;
                if (!provider) s.provider = 0;
                if (provider && page == 104) {
                    s.worker_id = 99;
                    s.worker = 42;
                }
                auto& session = s.session;
                constexpr std::uint32_t mark = 0xa5a5a5a5U;
                session = {mark, mark, mark, mark, mark, {}};
                session.remaining.fill(0xa5);
                s.after_session = 0xa5;
                const auto result = notify_setup_page(exe, resources, page, notice, 22, t, s);
                t.append(result.value_or(false), 1);
                if (page == 101) t.append(s.provider_index, 1);
                t.words({s.provider, session.create, session.bypass, session.player_event,
                         session.application_id, session.local_player});
                t.bytes.insert(t.bytes.end(), session.remaining.begin(), session.remaining.end());
                t.append(s.after_session, 1);
                if (provider && page == 104) t.words({s.worker_id, s.worker});
                const bool cancel = notice == Notice::query_cancel;
                suite.report("setup " + std::to_string(page) + (cancel ? " cancel" : " back") +
                             (provider ? " with provider" : " without provider"),
                             result.has_value() && t.valid && crc32(t.bytes) == teardown[cancel][page - 100][provider]);
            }
        }
    }
}
