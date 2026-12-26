#pragma once
#include <SDL3/SDL.h>

namespace launcher {
inline constexpr int width = 1000, height = 620;
// The caller owns the returned surface.
SDL_Surface* draw_sky();
}  // namespace launcher
