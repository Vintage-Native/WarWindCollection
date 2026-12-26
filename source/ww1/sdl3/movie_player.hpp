#pragma once

#include "core/main_menu.hpp"
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>

namespace ww1 {
using MovieFrameObserver = std::function<bool(bool decoded)>;
// A renderer reset consumed inside playback also invalidates the caller's textures.
MainMenu::MovieResult play_movie(SDL_Renderer*, const std::filesystem::path& directory,
                                std::string_view name, unsigned flags,
                                const MovieFrameObserver& observe = {},
                                const Resources* resources = nullptr, const PaletteTable* palette = nullptr,
                                const std::function<void()>& invalidate = {});
}
