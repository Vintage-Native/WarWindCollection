#pragma once

#include <filesystem>
#include <optional>

namespace launcher {

enum class Edition { first, second, second_enhanced };

struct Choice {
    Edition edition;
    std::filesystem::path installation;
};

// All SDL objects owned by the picker are gone before the game starts.
std::optional<Choice> choose(const char* executable, const std::filesystem::path& verify_dir = {},
                             int test_key = 0);

}  // namespace launcher
