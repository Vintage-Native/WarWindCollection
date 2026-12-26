// checks/ww1/check-lobby.py replays the full callback with stateful Win32
// substitutes. The log contains string bytes in place of host pointers.
struct LobbyCallbackTrace final : LobbyControls, LobbyFiles, LobbyProvider {
    Memory& m;
    const Resources& resources;
    unsigned scenario;
    struct Control {
        unsigned count = 0, selection = 0;
        std::array<unsigned, 30> items{};
        std::string text;
    };
    std::map<unsigned, Control> controls;
    std::vector<std::uint8_t> log;
    std::vector<std::uint8_t> incoming = std::vector<std::uint8_t>(401);
    unsigned file = 0, modified = 0, time = 0, polls = 0;
    bool valid = true, departed = false;
    LobbyCallbackTrace(Memory& memory, const DialogTemplate& dialog, const Resources& res, unsigned which)
        : m(memory), resources(res), scenario(which) {
        for (const auto& c : dialog.controls) {
            if (const auto* title = std::get_if<std::u16string>(&c.title))
                controls[c.id].text.assign(title->begin(), title->end());
        }
    }
    void event(unsigned tag, std::initializer_list<unsigned> values) {
        log.push_back(tag);
        for (auto n : values)
            for (unsigned i = 0; i < 4; ++i) log.push_back(n >> (8 * i));
    }
    void string(std::string_view value) {
        log.insert(log.end(), value.begin(), value.end());
        log.push_back(0);
    }
    unsigned send(unsigned id, LobbyMessage message, unsigned w, unsigned l) override {
        event(3, {id, unsigned(message), w, l});
        auto& c = controls.at(id);
        using Msg = LobbyMessage;
        switch (message) {
        case Msg::reset: c.count = 0; c.selection = 0xffffffff; break;
        case Msg::selection: return c.selection;
        case Msg::select: c.selection = w; break;
        case Msg::set_item: c.items.at(w) = l; break;
        case Msg::item: return c.items.at(w);
        case Msg::count: return c.count;
        case Msg::modified: return modified;
        case Msg::set_modified: modified = w; break;
        default: break;
        }
        return 0;
    }
    unsigned add(unsigned id, std::string_view value) override {
        event(3, {id, 0x143, 0});
        string(value);
        return controls.at(id).count++;
    }
    void set_text(unsigned id, std::string_view value) override {
        event(1, {id ? id : 11});
        string(value);
        controls[id].text = value;
    }
    std::string get_text(unsigned id, unsigned capacity) override {
        event(2, {id, capacity});
        return controls.at(id).text.substr(0, capacity - 1);
    }
    void enable(unsigned id, bool on) override { event(4, {id, on}); }
    void focus(unsigned id) override { event(5, {id}); }
    void set_timer(unsigned id, unsigned ms) override { event(6, {11, id, ms, 0}); }
    void kill_timer(unsigned id) override { event(7, {11, id}); }
    void end(unsigned result) override { event(8, {11, result}); }
    void report(unsigned key, unsigned level, std::optional<unsigned> detail) override {
        event(11, {level});
        if (detail) {
            event(15, {key, *detail});
            return;
        }
        const auto data = resources.entry(0x80000000u + key);
        const auto end = std::find(data.begin(), data.end(), 0);
        log.insert(log.end(), data.begin(), end);
        log.push_back(0);
    }

    std::string directory() override { return "C:A"; }
    void change_directory(std::string_view) override {}
    std::optional<std::string> first(std::string_view) override { file = 0; return "A.wsc"; }
    std::optional<std::string> next() override {
        if (++file == 1) return "B.wsc";
        if (file == 2) return "C.wsc";
        return {};
    }
    void close() override {}
    unsigned number(std::string_view path, unsigned, unsigned key, unsigned fallback) override {
        constexpr unsigned categories[]{6,0,3};
        constexpr unsigned choices[]{1,2,3,1,0,1,2,3,4,0,4,2,2,2,4,4};
        if (key == 0x4b1ba4) {
            if (path.size() <= 12 || path[12] < 'A' || path[12] > 'C') { valid = false; return 0; }
            return categories[path[12] - 'A'];
        }
        if (key - 0x4b1ccc < 128) return choices[(key - 0x4b1ccc) / 8];
        return fallback;
    }
    std::string text(std::string_view, unsigned, unsigned, unsigned fallback, unsigned, unsigned) override {
        return lobby_string(m, fallback, 0x486efd);
    }
    std::vector<LobbyPlayer> players() override {
        event(12, {});
        std::vector<LobbyPlayer> out{{77,8,"Host","H"}, {99,32,"Hidden","P"}};
        if (!departed) out.push_back({88,16,"Guest","P"});
        if (scenario == 3) departed = true;
        return out;
    }
    void remove(unsigned player) override {
        event(13, {player});
        departed = true;
    }
    void send(unsigned code, unsigned target, std::span<const std::uint8_t> data) override {
        event(9, {code, target, unsigned(data.size())});
        log.insert(log.end(), data.begin(), data.end());
    }
    std::vector<std::uint8_t> poll(unsigned timeout) override {
        log.push_back(10);
        if (timeout) {
            valid &= timeout == 500 && scenario == 2;
            if (++polls == 1) {
                time += 500;
                return {0x23};
            }
            if (polls <= 11) {
                time += polls == 2 ? 1 : 501;
                return {};
            }
            return {0x26};
        }
        return incoming[0] ? incoming : std::vector<std::uint8_t>{};
    }
    unsigned clock() override { return time; }
    void delay(unsigned ms) override { event(14, {ms}); time += ms; }
    void set_session(unsigned value) override { event(16, {value}); }
    void close_session() override { event(17, {}); }
    void release() override { event(18, {}); }

    void message(unsigned code) {
        incoming[0] = code;
        const auto word = [&](unsigned pos, unsigned n) {
            for (unsigned i = 0; i < 4; ++i) incoming[pos+i] = n >> (8*i);
        };
        if (code == 0x20 || code == 0x34) {
            std::fill(incoming.begin() + 1, incoming.end(), 0);
            word(32, 0x50414d);
            for (unsigned i = 0; i < 8; ++i) {
                incoming[65 + 42*i] = 'A' + i;
                incoming[98 + 42*i] = i % 4;
                incoming[99 + 42*i] = 4;
            }
        } else if (code == 0x11 || code == 0x37) {
            constexpr unsigned ids[]{255,0,253,254,255,88,254,255};
            for (unsigned i = 0; i < 8; ++i) {
                incoming[10 + 14*i] = i % 5;
                word(11 + 14*i, ids[i]);
            }
        } else if (code == 0x22 || code == 0x36 || code == 0x21 || code == 0x35) {
            word(1, 0x434241);
        } else if (code == 0x23) {
            word(1, 0);
            word(5, 0x216948);
        } else if (!code) {
            modified = 1;
            controls.at(1001).text = "Pig";
        }
    }
};

void lobby_callback_checks(Suite& suite, const ExeImage& exe, const Resources& resources) {
    struct Step { unsigned scenario, control; int row; unsigned calls, state; };
    constexpr Step steps[]{
#include "lobby_refs.inc"
    };
    const auto dialog = read_dialog(exe, 107);
    if (!dialog) {
        suite.report("dialog 107 callbacks", false);
        return;
    }
    for (unsigned scenario : {1, 0, 2, 3, 4, 5, 6}) {
        Memory m;
        Heap heap(m);
        std::array<std::uint8_t, 8> pointers{};
        std::array<std::uint8_t, 0x660> globals{};
        std::array<std::uint8_t, 112> slots{};
        constexpr std::uint8_t path[] = {'m','a','p','s','\\',0};
        slots.fill(0xa5);
        m.map(0x4b2718, std::span<std::uint8_t>(pointers).first(4));
        m.map(0x4ba490, std::span<std::uint8_t>(pointers).subspan(4));
        m.map(0x4b1b74, exe.bytes(0x4b1b74, 0x2ec));
        m.map(0x38f300, path);
        m.map(0x6124c0, std::span<std::uint8_t>(globals));
        m.map(0x61a150, std::span<std::uint8_t>(slots));
        m.w32(0x4b2718, 0x38f300, 0);
        m.w32(0x61254c, scenario != 0 && scenario != 6, 0);
        m.w32(0x612550, scenario < 2, 0);
        if (scenario >= 2) {
            m.w32(0x61255c, 77, 0);
            m.w32(0x4ba490, 0x38c000, 0);
        }
        std::memcpy(globals.data()+0x50, "Local", 6);
        LobbyCallbackTrace host(m, *dialog, resources, scenario);
        Lobby lobby(m, heap, resources, host, host, host);
        unsigned index = 0;
        for (const auto& step : steps) {
            if (step.scenario != scenario) continue;
            host.log.clear();
            const auto id = step.control;
            unsigned msg = id ? 0x111 : 0x110, word = id;
            if (id == 0x113) {
                msg = id;
                word = 1;
                host.message(step.row);
            } else if (step.row != -2) {
                host.controls.at(id).selection = unsigned(step.row);
                word |= 0x10000;
            } else if (id == 1) {
                host.controls.at(1001).text = "ABC";
            }
            const auto result = lobby.dispatch(msg, word);
            std::vector<std::uint8_t> state;
            for (auto [a,n] : {std::pair{0x61254c,509}, {0x612764,916}, {0x612af8,11}, {0x61a150,112}})
                for (int i = 0; i < n; ++i) state.push_back(m.u8(a + i, 0));
            const auto calls = crc32(host.log), crc = crc32(state);
            const bool ok = !result.unported && !result.value && host.valid && calls == step.calls && crc == step.state;
            suite.report("lobby case " + std::to_string(scenario) + " event " + std::to_string(index++) +
                         " control " + std::to_string(id), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " calls " << calls << "/"
                               << step.calls << " state " << crc << "/" << step.state << std::dec << '\n';
        }
    }
}
