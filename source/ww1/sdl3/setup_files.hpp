#pragma once

#include "core/lobby.hpp"

#include <filesystem>
#include <iosfwd>
#include <map>

namespace ww1 {

// Win32 profile and search calls made by Dialog 107. The directory is
// private to this adapter, so opening the wizard cannot change the cwd.
class SetupFiles final : public LobbyFiles {
public:
    SetupFiles(const Memory& memory, const std::filesystem::path& data);

    std::string directory() override;
    void change_directory(std::string_view path) override;
    std::optional<std::string> first(std::string_view pattern) override;
    std::optional<std::string> next() override;
    void close() override;
    unsigned number(std::string_view path, unsigned section, unsigned key, unsigned fallback) override;
    std::string text(std::string_view path, unsigned section, unsigned key, unsigned fallback,
                     unsigned destination, unsigned capacity) override;

private:
    const Memory& m;
    std::filesystem::path data, current, network;
    std::vector<std::string> matches;
    std::size_t position = 0;
    std::string cached;
    std::map<std::pair<std::string, std::string>, std::string> entries;
    const std::string* value(std::string_view path, unsigned section, unsigned key);
};

int verify_setup_files(std::ostream& out, const std::filesystem::path& directory);

}  // namespace ww1
