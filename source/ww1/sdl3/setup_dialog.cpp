#include "setup_dialog.hpp"

#include "core/main_menu.hpp"
#include "core/resources.hpp"
#include "music_stream.hpp"
#include "setup_files.hpp"
#include "setup_view.hpp"

#include <algorithm>
#include <fstream>

namespace ww1 {
namespace {
using namespace setup;

// Windows handles are local to the currently displayed page. No provider
// is advertised by the SDL host. The game supplies the Single Player row.
class Dialog final : public SetupWindow, public SetupControls, public SetupEvents,
                     public LobbyControls, public LocalLobbyProvider {
public:
    Dialog(SDL_Renderer* renderer, const std::function<bool(bool reset)>& background, MainMenu& menu, Heap& heap,
           const Resources& resources, const ExeImage& exe, GameMusic& music,
           const std::filesystem::path& data, const std::filesystem::path& settings)
        : LocalLobbyProvider(menu.memory), renderer(renderer), background(background), menu(menu), resources(resources), exe(exe),
          music(music), settings(settings), files(menu.memory, data), view(renderer),
          callback(menu.memory, heap, resources, files, *this, *this) {}

    Passage run() {
        const auto result = callback.setup(exe, *this);
        if (quit) {
            SDL_Event e{};
            e.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&e);
        }
        return result;
    }

private:
    using LocalLobbyProvider::send;
    using LocalLobbyProvider::release;
    SDL_Renderer* renderer;
    const std::function<bool(bool reset)>& background;
    MainMenu& menu;
    const Resources& resources;
    const ExeImage& exe;
    GameMusic& music;
    const std::filesystem::path& settings;
    SetupFiles files;
    View view;
    Lobby callback;
    bool quit = false;
    unsigned button_mask = 0, request = 0, ended = 0, interval = 0;
    int outcome = 0;
    Uint64 deadline = 0;

    static void require(Passage result) {
        if (result.unported) throw Unmapped{result.unported};
    }
    Command wait() {
        bool reset = false;
        for (;;) {
            if (quit) return {cancel};
            if (view.dirty) {
                if (!background(reset)) throw Unmapped{0x48a400};
                reset = false;
                view.draw();
                if (!SDL_RenderPresent(renderer)) throw Unmapped{0x48a400};
            }
            require(music.poll());
            const auto now = SDL_GetTicks();
            if (interval && now >= deadline) {
                deadline = now + interval;
                require(callback.dispatch(0x113, 1));
                if (ended) return {};
            }
            SDL_Event event;
            if (!SDL_WaitEventTimeout(&event, 20)) continue;
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit = true;
                return {cancel};
            }
            if (event.type == SDL_EVENT_RENDER_DEVICE_RESET || event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
                if (event.render.windowID && event.render.windowID != SDL_GetWindowID(SDL_GetRenderWindow(renderer)))
                    continue;
                if (event.type == SDL_EVENT_RENDER_DEVICE_LOST) throw Unmapped{0x48a400};
                view.restore_image();
                reset = true;
                view.dirty = true;
                continue;
            }
            if (music.accepts(event)) {
                require(music.notify(menu.memory, event));
                continue;
            }
            const auto action = view.input(event);
            if (action.id) return action;
        }
    }

    void flip_to_gdi() override { view.dirty = true; }
    std::vector<SetupProvider> providers() override { return {}; }
    unsigned bitmap(unsigned, std::span<const std::uint8_t>, std::span<const std::uint8_t> dib,
                    std::span<const std::uint8_t> pixels) override {
        view.set_image(dib, pixels);
        return 1;
    }
    void delete_bitmap(unsigned) override { view.remove_image(); }
    void clear_cursor() override { SDL_HideCursor(); }

    void sheet(unsigned, std::string_view title, std::span<const WizardPage> pages,
               std::span<const SetupProvider> providers, unsigned, SetupState& state) override {
        int index = 0, direction = 1;
        const auto notify = [&](SetupNotice notice) {
            outcome = 0;
            if (!notify_setup_page(exe, resources, pages[index].id, notice, 1, *this, state))
                throw Unmapped{pages[index].procedure};
            return outcome;
        };
        while (index >= 0 && index < int(pages.size())) {
            const auto& page = pages[index];
            const auto layout = read_dialog(exe, page.id);
            if (!layout) throw Unmapped{0x486687};
            view.page(*layout, true, page.title.empty() ? title : page.title);
            if (!initialize_setup_page(exe, resources, page.id, providers, *this, state))
                throw Unmapped{page.procedure};
            if (notify(SetupNotice::activate) == -1) {
                index += direction;
                continue;
            }
            view.buttons(button_mask);
            for (;;) {
                auto action = wait();
                if (action.id != back && action.id != next && action.id != finish && action.id != cancel) {
                    request = 0;
                    if (!command_setup_page(resources, page.id, action.code, action.id, action.id, *this, state))
                        throw Unmapped{page.procedure};
                    if (!request) continue;
                    action.id = request;
                }
                if (action.id == cancel) {
                    if (!notify(SetupNotice::query_cancel)) return;
                } else if (action.id == finish && (button_mask & 4)) {
                    if (!notify(SetupNotice::finish)) return;
                } else if ((action.id == back && (button_mask & 1)) || (action.id == next && (button_mask & 2))) {
                    if (notify(action.id == back ? SetupNotice::back : SetupNotice::next) == -1) continue;
                    direction = action.id == back ? -1 : 1;
                    index += direction;
                    break;
                }
            }
        }
    }

    unsigned dialog(unsigned, unsigned id, Lobby& lobby) override {
        const auto layout = read_dialog(exe, id);
        if (!layout) throw Unmapped{0x488b91};
        view.page(*layout, false, {});
        require(lobby.dispatch(0x110));
        if (!view.focused) view.focus(300);
        while (!ended) {
            const auto action = wait();
            if (action.id) require(lobby.dispatch(0x111, action.id | (action.code << 16)));
        }
        return ended;
    }

    SetupHandle find(std::uint16_t id) override { return view.find(id) ? id : 0; }
    void set_caption(SetupHandle id, DialogCaption caption) override { set_text(id, caption.text); }
    std::int32_t add_provider(SetupHandle id, std::string_view value) override { return add(id, value); }
    void set_provider_data(SetupHandle id, std::int32_t row, unsigned data) override {
        send(id, LobbyMessage::set_item, row, data);
    }
    void limit_text(SetupHandle id, unsigned length) override {
        if (auto* c = view.find(id)) c->limit = length;
    }
    void focus(SetupHandle id) override { view.focus(id); }
    void result(std::int32_t value) override { outcome = value; }
    void post_buttons(SetupHandle, unsigned mask) override { button_mask = mask; }
    unsigned send(SetupHandle id, SetupMessage msg, unsigned value) override {
        if (msg == SetupMessage::press_button) {
            request = value == 1 ? next : value == 5 ? cancel : 0;
            return 0;
        }
        if (!id) return 0;
        auto& c = view.control(id);
        switch (msg) {
        case SetupMessage::get_check: return c.checked;
        case SetupMessage::set_check: c.checked = value; break;
        case SetupMessage::reset: return send(id, LobbyMessage::reset, 0, 0);
        case SetupMessage::select: return c.select(value);
        case SetupMessage::selection: return c.selected;
        case SetupMessage::item_data: return send(id, LobbyMessage::item, value, 0);
        case SetupMessage::press_button: break;
        }
        return 0;
    }

    void set_text(SetupHandle id, std::string_view value) override {
        if (!id) {
            view.title = value;
        } else {
            auto& c = view.control(id);
            c.text = value;
            c.caret = c.anchor = c.text.size();
            c.modified = false;
        }
        view.dirty = true;
    }
    void get_text(SetupHandle id, std::span<char> dst) override {
        if (dst.empty()) return;
        const auto text = get_text(id, unsigned(dst.size()));
        std::copy(text.begin(), text.end(), dst.begin());
        dst[text.size()] = 0;
    }
    std::string get_text(unsigned id, unsigned capacity) override {
        if (!id || !capacity) return {};
        return view.control(id).text.substr(0, capacity - 1);
    }
    void enable(unsigned id, bool enabled) override {
        view.control(id).enabled = enabled;
        if (!enabled && view.focused == id) view.focus(0);
        view.dirty = true;
    }
    unsigned add(unsigned id, std::string_view value) override { return view.control(id).add(value); }
    unsigned send(unsigned id, LobbyMessage msg, unsigned w, unsigned l) override {
        auto& c = view.control(id);
        switch (msg) {
        case LobbyMessage::modified: return c.modified;
        case LobbyMessage::set_modified: c.modified = w; break;
        case LobbyMessage::limit_text: c.limit = w; break;
        case LobbyMessage::check: c.checked = w; break;
        case LobbyMessage::count: return unsigned(c.items.size());
        case LobbyMessage::selection: return c.selected;
        case LobbyMessage::reset: c.items.clear(); c.selected = none; c.top = 0; break;
        case LobbyMessage::select: return c.select(w);
        case LobbyMessage::item: return w < c.items.size() ? c.items[w].data : none;
        case LobbyMessage::set_item:
            if (w >= c.items.size()) return none;
            c.items[w].data = l;
            break;
        }
        return 0;
    }
    void set_timer(unsigned, unsigned ms) override { interval = ms; deadline = SDL_GetTicks() + ms; }
    void kill_timer(unsigned) override { interval = 0; }
    void end(unsigned result) override { ended = result; }

    std::string setting_name(SetupKey key) {
        return lobby_string(menu.memory, static_cast<unsigned>(key), 0x478a6c);
    }
    unsigned read_number(SetupKey key, unsigned fallback) override {
        return menu.read_setting(setting_name(key).c_str(), fallback);
    }
    void save_number(SetupKey key, unsigned value) override { menu.write_setting(setting_name(key).c_str(), value); }

    void read_text(SetupKey key, std::span<char> dst, unsigned fallback) override {
        if (dst.empty()) return;
        auto value = lobby_string(menu.memory, fallback, 0x478a6c);
        if (!settings.empty()) {
            std::ifstream input(settings / setting_name(key), std::ios::binary);
            if (input) std::getline(input, value, '\0');
        }
        const auto size = std::min(dst.size() - 1, value.size());
        std::copy_n(value.data(), size, dst.data());
        dst[size] = 0;
    }
    void save_text(SetupKey key, std::string_view value) override {
        if (settings.empty()) return;
        std::ofstream output(settings / setting_name(key), std::ios::binary);
        output.write(value.data(), value.size());
        output.put('\0');
        output.close();
        if (!output) SDL_Log("Could not save setup setting");
    }
    void report(unsigned key, std::optional<unsigned> level, std::optional<unsigned>) override {
        const auto data = resources.entry(key | 0x80000000u);
        const auto stop = std::find(data.begin(), data.end(), 0);
        if (stop == data.end()) throw Unmapped{0x41094c};
        const auto text = utf8({reinterpret_cast<const char*>(data.data()), std::size_t(stop - data.begin())});
        const auto flags = level ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
        if (!SDL_ShowSimpleMessageBox(flags, utf8(view.title).c_str(), text.c_str(), SDL_GetRenderWindow(renderer)))
            SDL_Log("%s", text.c_str());
    }
    void report(unsigned key, unsigned level, std::optional<unsigned> detail) override {
        report(key, std::optional{level}, detail);
    }

    bool initialize_provider(unsigned item, SetupState& state) override {
        const auto result = callback.initialize_provider(exe, item, state);
        require(result);
        return result.value;
    }
    unsigned clock() override { return static_cast<unsigned>(SDL_GetTicks()); }
    void delay(unsigned ms) override { SDL_Delay(ms); }
    void close(SetupHandle) override { throw Unmapped{0x48600c}; }
    void release(SetupHandle) override { throw Unmapped{0x4855fc}; }
    void stop_worker(SetupHandle) override { throw Unmapped{0x485c1c}; }
    SetupHandle start_worker(unsigned, unsigned&) override { throw Unmapped{0x485050}; }
    SetupHandle load_cursor(unsigned) override { throw Unmapped{0x485d6f}; }
    void set_cursor(SetupHandle) override { throw Unmapped{0x485d6f}; }
    void enumerate(SetupHandle, unsigned, unsigned, SetupHandle, unsigned) override { throw Unmapped{0x484f70}; }
    unsigned open(SetupHandle, const SetupDescriptor&) override { throw Unmapped{0x485a94}; }
    unsigned create_player(SetupHandle, unsigned&, std::string_view, unsigned, unsigned&) override {
        throw Unmapped{0x486104};
    }
};

}  // namespace

Passage run_setup_dialog(SDL_Renderer* renderer, const std::function<bool(bool reset)>& background, MainMenu& menu,
                         Heap& heap, const Resources& resources, const ExeImage& exe, GameMusic& music,
                         const std::filesystem::path& data, const std::filesystem::path& settings) {
    Dialog dialog(renderer, background, menu, heap, resources, exe, music, data, settings);
    return dialog.run();
}

}  // namespace ww1
