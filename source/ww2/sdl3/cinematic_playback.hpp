#pragma once

#include "sdl3/app_frontend.hpp"

namespace ww2 {

bool play_cinematic(const std::filesystem::path& path, WarWindEngine& engine,
                    SDL_Texture* texture, SDL_Renderer* renderer, std::vector<uint8_t>& rgba,
                    AppFrontend* frontend);

} // namespace ww2
