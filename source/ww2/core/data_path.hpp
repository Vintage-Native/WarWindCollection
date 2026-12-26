#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ww2 {

/// Returns true if `dir` looks like a valid War Wind II installation (`WARWIND2.EXE` + `DATA/RES.001`).
bool is_valid_game_data_dir(const std::filesystem::path& dir);

/// Returns the platform user configuration directory for War Wind II (e.g. ~/Library/Application Support/WarWindII).
std::optional<std::filesystem::path> user_config_dir();

/// Reads the saved `"gameDataPath"` from the user's `prefs.json`, if present and valid.
std::optional<std::filesystem::path> load_saved_game_data_path();

/// Persists `"gameDataPath"` into the user's `prefs.json` (creating or updating the file).
void save_game_data_path(const std::filesystem::path& dir);

/// Searches for a valid War Wind II installation directory using:
/// 1. `--data <path>` CLI argument
/// 2. `WARWIND2_DATA` environment variable
/// 3. Positional CLI argument
/// 4. Saved `"gameDataPath"` in user `prefs.json`
/// 5. Standard OS user data folder (`<user_config_dir>/data` or `gamedata`)
/// 6. Next to the executable / `.app` bundle or local development `gamedata/`
/// Returns `std::nullopt` if no valid installation is found.
std::optional<std::filesystem::path> find_game_data_path(int argc, char** argv);

/// Convenience wrapper returning `find_game_data_path(...)` or `"gamedata"` if none found.
std::filesystem::path resolve_game_data_path(int argc, char** argv);

} // namespace ww2
