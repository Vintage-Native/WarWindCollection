#pragma once

#include "core/passability.hpp"

#include <filesystem>
#include <functional>
#include <iosfwd>

struct SDL_Renderer;

namespace ww1 {
class MainMenu;
class GameMusic;
class Heap;
class Resources;
class ExeImage;

Passage run_setup_dialog(SDL_Renderer* renderer, const std::function<bool(bool reset)>& background, MainMenu& menu,
                         Heap& heap, const Resources& resources, const ExeImage& exe, GameMusic& music,
                         const std::filesystem::path& data, const std::filesystem::path& settings);
int verify_setup_dialog(std::ostream& out, const std::filesystem::path& directory);

}  // namespace ww1
