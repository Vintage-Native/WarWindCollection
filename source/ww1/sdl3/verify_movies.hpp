#pragma once

#include <filesystem>
#include <iosfwd>

namespace ww1 {
int verify_movies(std::ostream& out, const std::filesystem::path& directory);
}
