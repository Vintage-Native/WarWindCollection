#pragma once

#include <SDL3/SDL_events.h>

namespace ww1 {

// One instance per AVI. Dispatch one event before each rec list. The
// caller checks skip_requested only after completing that record (0x412c7c).
class MovieInput {
public:
    enum class Result { idle, dispatched, device_reset, quit, error };
    Result poll(SDL_WindowID window = 0);
    bool active() const { return active_; }
    bool skip_requested() const { return skip_; }

private:
    void dispatch(const SDL_Event& event);
    bool active_ = true;
    bool skip_ = false;
};

}  // namespace ww1
