#include "data_path.hpp"
#include "../../shared/installations.hpp"

#include <cstdlib>
#include <string_view>

namespace ww1 {
namespace fs = std::filesystem;

bool is_valid_game_data_dir(const fs::path& directory) {
    std::error_code ec;
    return fs::is_regular_file(directory / "WW.EXE", ec) &&
           fs::is_regular_file(directory / "Data" / "RES.000", ec) &&
           fs::is_regular_file(directory / "Data" / "RES.001", ec) &&
           fs::is_regular_file(directory / "Data" / "RES.004", ec);
}

std::optional<fs::path> find_game_data_path(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--data") return i + 1 < argc ? fs::path(argv[i + 1]) : fs::path{};
        if (arg == "--screenshot" || arg == "--midi-slot" || arg == "--music-track") ++i;
    }
    if (const char* root = std::getenv("WW1_DATA"); root && *root) return fs::path(root);
    return warwind::find_local_installation("ww1", argc ? argv[0] : "", is_valid_game_data_dir);
}

}  // namespace ww1
