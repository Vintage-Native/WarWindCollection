#include "setup_files.hpp"

#include "core/exe.hpp"
#include "core/main_menu.hpp"
#include "core/resources.hpp"
#include "music_stream.hpp"
#include "setup_dialog.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <algorithm>
#include <ostream>

namespace ww1 {

// checks/ww1/check-setup-profile.py supplies GetPrivateProfile* replies read
// independently from the installed file, then captures all 916 bytes.
int verify_setup_files(std::ostream& out, const std::filesystem::path& directory) {
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(directory / "NETWORK" / "TAG30.WSC")) {
        out << "SKIP player setup profile, missing installation\n";
        return 0;
    }
    Memory m;
    Heap heap(m);
    std::array<std::uint8_t, 4> prefix{};
    std::array<std::uint8_t, 0x400> state{};
    m.map(0x4b2718, std::span<std::uint8_t>(prefix));
    m.map(0x4b128c, exe->bytes(0x4b128c, 6));
    m.map(0x4b1b74, exe->bytes(0x4b1b74, 0x2e0));
    m.map(0x612760, std::span<std::uint8_t>(state));
    m.w32(0x4b2718, 0x4b128c, 0);
    SetupFiles files(m, directory);
    const auto before = files.directory();
    const auto maps = enumerate_lobby_maps(m, heap, files);
    const auto table = m.u32(0x612760, 0);
    unsigned crc = 0;
    bool ok = false;
    for (unsigned i = 0; i < maps.value && !maps.unported; ++i) {
        const auto record = table + i * 294;
        if (lobby_string(m, record, 0) != "TAG30.WSC") continue;
        auto profile = std::span(state).subspan(4, 916);
        std::fill(profile.begin(), profile.end(), 0xa5);
        const auto loaded = read_lobby_map(m, files, i);
        crc = SDL_crc32(0, profile.data(), profile.size());
        ok = !loaded.unported && crc == 0x77f00251 && files.directory() == before &&
             m.u8(record + 293, 0) == profile[0] &&
             lobby_string(m, record + 260, 0) == lobby_string(m, 0x612783, 0);
        break;
    }
    if (ok) out << "PASS player setup profile TAG30.WSC directory, title, type and 916 bytes\n";
    else out << "FAIL player setup profile TAG30.WSC stop " << std::hex << maps.unported
             << " profile CRC " << crc << std::dec << '\n';
    return ok ? 0 : 1;
}

namespace {
bool visit_setup(std::ostream& out, const ExeImage& exe, const std::filesystem::path& data,
                 SDL_Renderer* renderer, bool player_dialog, bool reset) {
    struct SilentMidi final : MidiIO {
        std::string data_directory() override { return "Data"; }
        unsigned send(const std::string&, unsigned) override { return 0; }
    } audio;
    const auto resources = Resources::open(data);
    GameMusic events(data);
    MainMenu menu(resources, exe, nullptr, &audio);
    auto& m = menu.memory;
    bool valid = true;
    unsigned step = 0, provider_saved = 0;
    menu.read_setting = [](const char*, unsigned fallback) { return fallback; };
    menu.write_setting = [&](const char* key, unsigned value) {
        valid &= std::string_view(key) == "NetSetup Provider" && value == 0;
        ++provider_saved;
    };
    bool sent_reset = false, redrawn = false;
    const auto background = [&](bool restore) {
        if (!SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) || !SDL_RenderClear(renderer)) return false;
        SDL_Event event{};
        if (reset && !sent_reset && step == (player_dialog ? 4u : 0u)) {
            sent_reset = true;
            event.type = SDL_EVENT_RENDER_DEVICE_RESET;
            event.render.windowID = SDL_GetWindowID(SDL_GetRenderWindow(renderer));
            return !restore && SDL_PushEvent(&event);
        }
        valid &= restore == (sent_reset && !redrawn);
        redrawn |= restore;
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_ESCAPE;
        event.key.down = true;
        event.key.windowID = SDL_GetWindowID(SDL_GetRenderWindow(renderer));
        valid &= m.u32(0x4b25a4, 0) == 0x48a398 && m.u32(0x4b2638, 0) == 1 && SDL_CursorVisible();
        if (player_dialog) {
            switch (step) {
            case 0: case 1: case 3: event.key.key = SDLK_RETURN; break;
            case 2:
                valid &= m.u32(0x6124d0, 0) == 40 && m.u32(0x612550, 0) == 1;
                event.type = SDL_EVENT_TEXT_INPUT;
                event.text.text = "Cedar";
                break;
            case 4:
                valid &= m.u32(0x612af8, 0) && m.u8(0x612564, 0) == 1 &&
                         lobby_string(m, 0x612569, 0) == "Cedar";
                event.key.key = SDLK_DOWN;
                break;
            case 5:
                valid &= !lobby_string(m, 0x612783, 0).empty();
                break;
            default: return false;
            }
        }
        ++step;
        return SDL_PushEvent(&event);
    };
    menu.run_setup = [&](Heap& heap) {
        return run_setup_dialog(renderer, background, menu, heap, resources, exe, events, data, {});
    };
    const auto delay = [&](unsigned) { valid = false; };
    constexpr auto at = (240u << 16) | 320;
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    const auto guard = SDL_AddTimer(10000, [](void*, SDL_TimerID, Uint32) -> Uint32 {
        SDL_Event event{};
        event.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&event);
        return 0;
    }, nullptr);
    if (!guard) return false;
    bool ok = !menu.enter().unported && !menu.idle(0).unported && !menu.pointer(at).unported &&
              !menu.input(0x201, at, delay).unported && !menu.input(0x202, at, delay).unported;
    SDL_RemoveTimer(guard);
    const auto front = [&] { return SDL_crc32(0, menu.front().pixels.data(), menu.front().pixels.size()); };
    // checks/ww1/check-menu-setup.py, release at (320, 240).
    ok = ok && valid && redrawn == reset && provider_saved == unsigned(player_dialog) &&
         step == (player_dialog ? 6u : 1u) &&
         !SDL_CursorVisible() && m.u32(0x4b25a4, 0) == 0x48a398 &&
         m.u32(0x612760, 0) == 0 && m.u8(0x612564, 0) == 0 && front() == 0x356016e3 &&
         !menu.idle(62).unported && m.u32(0x4b25a4, 0) == 0x468bf0 && front() == 0x356016e3 &&
         !menu.idle(124).unported && front() == 0xc110ff4f;
    if (!ok) out << "  setup frame " << step << " valid " << valid << " provider " << provider_saved
                 << " handler " << std::hex << m.u32(0x4b25a4, 0) << " indexed " << front() << std::dec << '\n';
    return ok;
}
}  // namespace

int verify_setup_dialog(std::ostream& out, const std::filesystem::path& directory) {
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(directory / "NETWORK" / "TAG30.WSC")) {
        out << "SKIP player setup input, missing installation\n";
        return 0;
    }
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        out << "FAIL setup video " << SDL_GetError() << '\n';
        return 1;
    }
    int failures = 0;
    auto* window = SDL_CreateWindow("Setup", 640, 480, SDL_WINDOW_HIDDEN);
    auto* renderer = window ? SDL_CreateRenderer(window, SDL_SOFTWARE_RENDERER) : nullptr;
    for (const bool players : {false, true}) {
        for (const bool reset : {false, true}) {
            const bool ok = renderer && visit_setup(out, *exe, directory, renderer, players, reset);
            out << (ok ? "PASS " : "FAIL ") << "SDL setup " << (players ? "player dialog" : "wizard")
                << (reset ? " after renderer reset" : "") << " Cancel and menu redraw\n";
            failures += !ok;
        }
    }
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return failures;
}

}  // namespace ww1
