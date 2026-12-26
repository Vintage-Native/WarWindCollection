#include "setup_files.hpp"

#include "core/exe.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <ostream>

namespace ww1 {
namespace {
namespace fs = std::filesystem;

std::string lowercase(std::string_view value) {
    std::string result(value);
    for (auto& c : result)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return result;
}

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == s.npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}
}  // namespace

SetupFiles::SetupFiles(const Memory& memory, const fs::path& root)
    : m(memory), data(root), current(data.parent_path()), network(data / "NETWORK") {
    std::error_code error;
    if (!fs::is_directory(network, error)) {
        for (fs::directory_iterator it(data, error), end; !error && it != end; it.increment(error)) {
            if (lowercase(it->path().filename().string()) == "network") {
                network = it->path();
                break;
            }
        }
    }
}

std::string SetupFiles::directory() { return current.string(); }

void SetupFiles::change_directory(std::string_view path) {
    current = lowercase(path) == "data\\" ? data : fs::path(path);
}

std::optional<std::string> SetupFiles::first(std::string_view pattern) {
    close();
    if (lowercase(pattern) != "data\\network\\*.wsc") return {};
    std::error_code error;
    for (fs::directory_iterator it(network, error), end; !error && it != end; it.increment(error)) {
        if (lowercase(it->path().extension().string()) == ".wsc" && it->is_regular_file(error))
            matches.push_back(it->path().filename().string());
    }
    return next();
}

std::optional<std::string> SetupFiles::next() {
    if (position >= matches.size()) return {};
    return matches[position++];
}

void SetupFiles::close() {
    matches.clear();
    position = 0;
}

const std::string* SetupFiles::value(std::string_view path, unsigned section, unsigned key) {
    if (path != cached) {
        cached = path;
        entries.clear();
        const auto prefix = data.string() + "\\network\\";
        if (!path.starts_with(prefix)) return nullptr;
        const auto name = path.substr(prefix.size());
        if (name.find_first_of("/\\:") != name.npos || !lowercase(name).ends_with(".wsc")) return nullptr;
        std::ifstream input(network / name, std::ios::binary);
        std::string group, line;
        while (std::getline(input, line)) {
            const auto s = trim(line);
            if (s.empty() || s.front() == ';') continue;
            if (s.front() == '[' && s.back() == ']') {
                group = lowercase(trim(s.substr(1, s.size() - 2)));
                continue;
            }
            const auto eq = s.find('=');
            if (eq == s.npos) continue;
            const auto field = lowercase(trim(s.substr(0, eq)));
            auto text = trim(s.substr(eq + 1));
            if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.front() == text.back())
                text = text.substr(1, text.size() - 2);
            entries.try_emplace(std::pair{group, field}, text);
        }
    }
    const auto group = lowercase(lobby_string(m, section, 0x486ea2));
    const auto field = lowercase(lobby_string(m, key, 0x486ea2));
    const auto it = entries.find({group, field});
    return it == entries.end() ? nullptr : &it->second;
}

unsigned SetupFiles::number(std::string_view path, unsigned section, unsigned key, unsigned fallback) {
    const auto* text = value(path, section, key);
    if (!text || text->empty()) return fallback;
    const int base = text->starts_with("0x") || text->starts_with("0X") ? 16 : 10;
    return static_cast<unsigned>(std::strtoul(text->c_str(), nullptr, base));
}

std::string SetupFiles::text(std::string_view path, unsigned section, unsigned key, unsigned fallback,
                             unsigned, unsigned capacity) {
    const auto* item = value(path, section, key);
    const auto result = item ? *item : lobby_string(m, fallback, 0x486efd);
    return result.substr(0, capacity ? capacity - 1 : 0);
}

}  // namespace ww1
