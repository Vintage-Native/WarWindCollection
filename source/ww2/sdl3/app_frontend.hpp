#pragma once

#include "sdl3/engine.hpp"
#include <memory>

namespace ww2 {

class AppFrontend {
public:
    virtual ~AppFrontend() = default;
    virtual void present(std::vector<uint8_t>& rgba) = 0;
    // An empty result leaves the event to the standard launcher.
    virtual std::optional<bool> handle_event(const SDL_Event& event) = 0;
    virtual void cinematic_mouse(const SDL_MouseButtonEvent& button, bool dismissed) = 0;
    virtual void idle() = 0;
    virtual void step() = 0;
};

struct FrontendConfig {
    const char* title = "War Wind II";
    int width = 640;
    int height = 480;
    std::unique_ptr<AppFrontend> (*create)(WarWindEngine&, SDL_Renderer*) = nullptr;
};

FrontendConfig select_frontend(int argc, char* const* argv);
void verify_frontend(WarWindEngine& engine, const std::function<void()>& present,
                     SDL_Window* window, SDL_Texture* texture, SDL_Renderer* renderer,
                     std::vector<uint8_t>& rgba);

} // namespace ww2
