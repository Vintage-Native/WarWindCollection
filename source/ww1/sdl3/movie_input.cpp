#include "movie_input.hpp"

namespace ww1 {

MovieInput::Result MovieInput::poll(SDL_WindowID window) {
    // The original checks one message per pass through 0x412600.
    // Pump explicitly so a poll-cycle sentinel cannot delay a queued press.
    SDL_PumpEvents();
    SDL_Event event{};
    const int count = SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST);
    if (count < 0) return Result::error;
    if (!count) return Result::idle;
    if (event.type == SDL_EVENT_RENDER_DEVICE_RESET || event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
        if (window && event.render.windowID && event.render.windowID != window) return Result::dispatched;
        return event.type == SDL_EVENT_RENDER_DEVICE_RESET ? Result::device_reset : Result::error;
    }
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return Result::quit;
    dispatch(event);
    return Result::dispatched;
}

void MovieInput::dispatch(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        active_ = false;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        active_ = true;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT) skip_ = true;
        break;
    case SDL_EVENT_KEY_DOWN:
        // 0x4786c4 accepts WM_KEYDOWN, ignoring WM_SYSKEYDOWN. Infer
        // the Win32 system-key distinction from SDL's key and modifiers.
        if (event.key.key != SDLK_LALT && event.key.key != SDLK_RALT && event.key.key != SDLK_F10 &&
            !(event.key.mod & SDL_KMOD_ALT)) skip_ = true;
        break;
    default:
        break;
    }
}

}  // namespace ww1
