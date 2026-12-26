#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

namespace warwind {

// The caller validates each title's files. A single installation, a pair
// under gamedata/ and installations in adjacent folders can coexist.
// Explicit paths and saved choices are resolved by each game first.
template<class Valid>
std::optional<std::filesystem::path> find_local_installation(
    std::string_view title, const std::filesystem::path& executable, Valid valid) {
    namespace fs = std::filesystem;
    const auto check = [&](const fs::path& base) -> std::optional<fs::path> {
        for (const auto& p : {base / "gamedata" / title, base / "gamedata",
                              base / title / "gamedata"}) {
            if (valid(p)) return p;
        }
        return std::nullopt;
    };
    if (auto p = check({})) return p;
    // A relocated app can also find a game next to the working directory.
    const auto sibling = fs::path("..") / title / "gamedata";
    if (valid(sibling)) return sibling;
    if (executable.empty()) return std::nullopt;
    std::error_code ec;
    auto dir = fs::weakly_canonical(executable, ec).parent_path();
    for (int depth = 0; !ec && depth < 8 && !dir.empty(); ++depth) {
        if (auto p = check(dir)) return p;
        if (dir == dir.parent_path()) break;
        dir = dir.parent_path();
    }
    return std::nullopt;
}

}  // namespace warwind
