#include "picker.hpp"
#include "view.hpp"
#include "../ww1/sdl3/data_path.hpp"
#include "../ww2/core/data_path.hpp"

#include <SDL3_ttf/SDL_ttf.h>

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace launcher {
namespace {
namespace fs = std::filesystem;

struct Session {
    Session() {
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        if (!TTF_Init()) {
            const std::string error = SDL_GetError();
            SDL_Quit();
            throw std::runtime_error(error);
        }
    }
    ~Session() {
        TTF_Quit();
        SDL_Quit();
    }
};

fs::path valid_folder(int game, const fs::path& input) {
    if (input.empty()) return {};
    const auto valid = game == 0 ? ww1::is_valid_game_data_dir : ww2::is_valid_game_data_dir;
    if (valid(input)) return input;
    if (valid(input.parent_path()) && (input.filename() == "Data" || input.filename() == "DATA"))
        return input.parent_path();
    return {};
}

// The picker remembers only installation roots. Each port still owns its
// saves and preferences, and an explicit environment setting wins on startup.
fs::path setting(int game) {
    std::unique_ptr<char, decltype(&SDL_free)> dir(
        SDL_GetPrefPath("Strategic Simulations", "War Wind Collection"), SDL_free);
    if (!dir) return {};
    return fs::path(dir.get()) / (game == 0 ? "ww1-path" : "ww2-path");
}

Menu discover(std::string executable) {
    char* args[] = {executable.data(), nullptr};
    Menu m;
    for (int game : {0, 1}) {
        auto& folder = m.installations[game];
        const char* env = std::getenv(game == 0 ? "WW1_DATA" : "WARWIND2_DATA");
        if (!env || !*env) {
            std::ifstream saved(setting(game));
            std::string path;
            if (std::getline(saved, path)) folder = valid_folder(game, path);
        }
        if (folder.empty()) {
            auto find = game == 0 ? ww1::find_game_data_path : ww2::find_game_data_path;
            if (auto found = find(1, args)) folder = valid_folder(game, *found);
        }
    }
    if (!m.ready() && !m.installations[1].empty()) m.select(1);
    return m;
}

bool browse(Menu& menu, SDL_Window* window) {
    struct Result {
        std::atomic<bool> done{false};
        std::string path;
        bool failed = false;
    } result;
    const auto callback = [](void* user, const char* const* paths, int) {
        auto& r = *static_cast<Result*>(user);
        if (!paths) r.failed = true;
        else if (*paths) r.path = *paths;
        r.done.store(true);
    };
    auto& current = menu.installations[menu.game()];
    const auto start = current.string();
    SDL_ShowOpenFolderDialog(callback, &result, window, start.empty() ? nullptr : start.c_str(), false);
    // The dialog callback can run on another thread. Keep its storage alive
    // until completion even when the parent window receives a quit event.
    bool quit = false;
    while (!result.done.load()) {
        SDL_Event event{};
        if (SDL_WaitEventTimeout(&event, 40) && event.type == SDL_EVENT_QUIT) quit = true;
    }
    if (quit) return false;
    if (result.failed) menu.message = "Could not open the folder picker.";
    if (result.path.empty()) return true;
    const auto path = valid_folder(menu.game(), result.path);
    if (path.empty()) {
        menu.message = menu.game() == 0 ? "Choose the folder with WW.EXE and Data."
                                        : "Choose the folder with WARWIND2.EXE and DATA.";
        return true;
    }
    current = path;
    std::ofstream saved(setting(menu.game()));
    saved << path.string() << '\n';
    saved.close();
    menu.message = saved ? "Game folder updated." : "Folder available for this launch only.";
    return true;
}

enum class Action { none, start, folder, quit };
Action press(Menu& m, int target, bool twice = false) {
    if (target == locate) return Action::folder;
    if (target >= 0 && target < play) {
        m.select(target);
        if (!twice) return Action::none;
    } else if (target != play) {
        return Action::none;
    }
    return m.ready() ? Action::start : Action::folder;
}

Action key(Menu& m, SDL_Keycode code) {
    switch (code) {
    case SDLK_ESCAPE: return Action::quit;
    case SDLK_1: case SDLK_2: case SDLK_3: m.select(int(code - SDLK_1)); break;
    case SDLK_UP: case SDLK_LEFT: m.select((m.selection + 2) % 3); break;
    case SDLK_DOWN: case SDLK_RIGHT: m.select((m.selection + 1) % 3); break;
    case SDLK_TAB: m.focus = m.focus == locate ? m.selection : m.focus == play ? (m.ready() ? locate : m.selection) : play; break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: return press(m, m.focus, true);
    case SDLK_O: return Action::folder;
    }
    return Action::none;
}

void verify(View& view, Menu menu, const fs::path& dir) {
    const auto check = [](bool value) {
        if (!value) throw std::runtime_error("Launcher control check failed.");
    };
    fs::create_directories(dir);
    for (int i = 0; i < 3; ++i) {
        key(menu, SDLK_1 + i);
        check(menu.selection == i && menu.game() == (i == 0 ? 0 : 1));
        const Action launch = menu.ready() ? Action::start : Action::folder;
        check(key(menu, SDLK_RETURN) == launch);
        check(press(menu, hit(menu, 110, 227 + i * 78), true) == launch);
        check(press(menu, hit(menu, 100, 473)) == launch);
        view.render(menu, dir / (std::to_string(i + 1) + ".png"));
    }
    // Tab navigation also covers the alternate folder button with a
    // known available title, even in tests with no installation.
    menu.installations[0] = ".";
    key(menu, SDLK_DOWN);
    check(menu.selection == 0);
    key(menu, SDLK_TAB);
    key(menu, SDLK_TAB);
    check(key(menu, SDLK_SPACE) == Action::folder && hit(menu, 382, 470) == locate);
    check(key(menu, SDLK_ESCAPE) == Action::quit && hit(menu, 12, 12) == -1);
    menu.installations = {};
    menu.select(2);
    check(press(menu, play) == Action::folder && hit(menu, 382, 470) == play);
    view.render(menu, dir / "missing.png");
    std::cout << "Launcher keyboard, pointer, edition and missing-folder checks passed\n";
}

}  // namespace

std::optional<Choice> choose(const char* executable, const fs::path& verify_dir, int test_key) {
    Session session;
    auto menu = discover(executable);
    using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
    using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
    Window window(SDL_CreateWindow("War Wind", width, height, SDL_WINDOW_HIDDEN |
                                  SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY), SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window.get(), 720, 446);
    Renderer renderer(SDL_CreateRenderer(window.get(), nullptr), SDL_DestroyRenderer);
    if (!renderer || !SDL_SetRenderLogicalPresentation(renderer.get(), width, height,
                                                        SDL_LOGICAL_PRESENTATION_LETTERBOX))
        throw std::runtime_error(SDL_GetError());
    View view(renderer.get());
    if (!verify_dir.empty()) {
        verify(view, menu, verify_dir);
        if (!test_key) return std::nullopt;
        // Exercise the normal event loop and SDL teardown before the chosen
        // engine starts. Use one process per edition, just like a real launch.
        for (SDL_Keycode button : {SDLK_1 + unsigned(test_key - 1), SDLK_RETURN}) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.key = button;
            event.key.down = true;
            if (!SDL_PushEvent(&event)) throw std::runtime_error(SDL_GetError());
        }
    } else {
        if (std::string_view(SDL_GetCurrentVideoDriver()) == "dummy")
            throw std::runtime_error("Specify --game ww1 or --game ww2 with a dummy video driver.");
        SDL_ShowWindow(window.get());
    }

    std::unique_ptr<SDL_Cursor, decltype(&SDL_DestroyCursor)> pointer(
        SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER), SDL_DestroyCursor);
    int down = -1;
    bool draw = true;
    for (;;) {
        if (draw) {
            if (pointer) SDL_SetCursor(menu.hover >= 0 ? pointer.get() : SDL_GetDefaultCursor());
            view.render(menu);
        }
        SDL_Event event{};
        if (test_key) {
            if (!SDL_WaitEventTimeout(&event, 3000)) throw std::runtime_error("Missing test key");
        } else if (!SDL_WaitEvent(&event)) throw std::runtime_error(SDL_GetError());
        draw = true;
        Action action = Action::none;
        switch (event.type) {
        case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return std::nullopt;
        case SDL_EVENT_WINDOW_FOCUS_LOST: down = -1; break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: menu.hover = down = -1; break;
        case SDL_EVENT_KEY_DOWN:
            if (!event.key.repeat) action = key(menu, event.key.key);
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            SDL_ConvertEventToRenderCoordinates(renderer.get(), &event);
            const int over = hit(menu, event.motion.x, event.motion.y);
            draw = over != menu.hover;
            menu.hover = over;
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button != SDL_BUTTON_LEFT) break;
            SDL_ConvertEventToRenderCoordinates(renderer.get(), &event);
            menu.hover = hit(menu, event.button.x, event.button.y);
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) down = menu.hover;
            else {
                if (down == menu.hover) action = press(menu, down, event.button.clicks > 1);
                down = -1;
            }
            break;
        case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: break;
        default: draw = false; break;
        }
        if (action == Action::quit) return std::nullopt;
        if (action == Action::start)
            return Choice{static_cast<Edition>(menu.selection), menu.installations[menu.game()]};
        if (action == Action::folder && test_key) throw std::runtime_error("Missing test installation");
        if (action == Action::folder && !browse(menu, window.get())) return std::nullopt;
    }
}

}  // namespace launcher
