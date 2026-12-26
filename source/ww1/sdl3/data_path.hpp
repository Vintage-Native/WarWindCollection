#pragma once

#include <filesystem>
#include <optional>

namespace ww1 {

bool is_valid_game_data_dir(const std::filesystem::path& directory);
std::optional<std::filesystem::path> find_game_data_path(int argc, char** argv);

}  // namespace ww1
