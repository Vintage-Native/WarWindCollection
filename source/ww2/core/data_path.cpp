#include "core/data_path.hpp"
#include "../../shared/installations.hpp"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace ww2 {

namespace fs = std::filesystem;

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

std::optional<std::string> json_extract_string(const std::string& content, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = content.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = content.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    pos = content.find('"', pos + 1);
    if (pos == std::string::npos) return std::nullopt;
    ++pos;
    std::string val;
    while (pos < content.size()) {
        char c = content[pos++];
        if (c == '\\' && pos < content.size()) {
            val.push_back(content[pos++]);
        } else if (c == '"') {
            return val;
        } else {
            val.push_back(c);
        }
    }
    return std::nullopt;
}

std::optional<fs::path> normalize_candidate(const fs::path& p) {
    if (p.empty()) return std::nullopt;
    if (is_valid_game_data_dir(p)) return p;
    // Allow users who picked the DATA/ subfolder directly.
    if (p.has_parent_path() && is_valid_game_data_dir(p.parent_path())) return p.parent_path();
    return std::nullopt;
}

} // namespace

bool is_valid_game_data_dir(const fs::path& dir) {
    std::error_code ec;
    return fs::exists(dir / "WARWIND2.EXE", ec) &&
           (fs::exists(dir / "DATA" / "RES.001", ec) || fs::exists(dir / "data" / "RES.001", ec));
}

std::optional<fs::path> user_config_dir() {
#ifdef _WIN32
    if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) {
        return fs::path(appdata) / "WarWindII";
    }
    return std::nullopt;
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home) {
        return fs::path(home) / "Library" / "Application Support" / "WarWindII";
    }
    return std::nullopt;
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return fs::path(xdg) / "WarWindII";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return fs::path(home) / ".config" / "WarWindII";
    }
    return std::nullopt;
#endif
}

std::optional<fs::path> load_saved_game_data_path() {
    auto cfg = user_config_dir();
    if (!cfg) return std::nullopt;
    std::ifstream f(*cfg / "prefs.json");
    if (!f) return std::nullopt;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto raw = json_extract_string(content, "gameDataPath");
    if (!raw || raw->empty()) return std::nullopt;
    return normalize_candidate(fs::path(*raw));
}

void save_game_data_path(const fs::path& dir) {
    auto cfg = user_config_dir();
    if (!cfg) return;
    std::error_code ec;
    fs::create_directories(*cfg, ec);
    fs::path prefs = *cfg / "prefs.json";
    std::string escaped = json_escape(dir.string());

    if (fs::exists(prefs, ec)) {
        std::ifstream in(prefs);
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        size_t pos = content.find("\"gameDataPath\"");
        if (pos != std::string::npos) {
            size_t colon = content.find(':', pos);
            size_t q1 = (colon != std::string::npos) ? content.find('"', colon + 1) : std::string::npos;
            if (q1 != std::string::npos) {
                size_t q2 = q1 + 1;
                while (q2 < content.size()) {
                    if (content[q2] == '\\' && q2 + 1 < content.size()) { q2 += 2; continue; }
                    if (content[q2] == '"') break;
                    ++q2;
                }
                if (q2 < content.size()) {
                    content.replace(q1 + 1, q2 - q1 - 1, escaped);
                    std::ofstream out(prefs, std::ios::binary | std::ios::trunc);
                    out << content;
                    return;
                }
            }
        }
        size_t brace = content.find('{');
        if (brace != std::string::npos) {
            content.insert(brace + 1, "\n  \"gameDataPath\": \"" + escaped + "\",");
            std::ofstream out(prefs, std::ios::binary | std::ios::trunc);
            out << content;
            return;
        }
    }

    std::ofstream out(prefs, std::ios::binary | std::ios::trunc);
    out << "{\n  \"gameDataPath\": \"" << escaped << "\"\n}\n";
}

std::optional<fs::path> find_game_data_path(int argc, char** argv) {
    // 1. Explicit --data <path>
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0) {
            if (auto p = normalize_candidate(fs::path(argv[i + 1]))) return p;
            return fs::path(argv[i + 1]);
        }
    }
    // 2. WARWIND2_DATA environment variable
    if (const char* env = std::getenv("WARWIND2_DATA"); env && *env) {
        if (auto p = normalize_candidate(fs::path(env))) return p;
        return fs::path(env);
    }
    // 3. Positional CLI argument
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke-frames") == 0 ||
            std::strcmp(argv[i], "--level") == 0 ||
            std::strcmp(argv[i], "--frames") == 0) {
            ++i;
            continue;
        }
        if (argv[i][0] != '-') {
            if (auto p = normalize_candidate(fs::path(argv[i]))) return p;
            return fs::path(argv[i]);
        }
    }
    // 4. Saved path from user prefs.json
    if (auto saved = load_saved_game_data_path()) {
        return saved;
    }
    // 5. Standard OS user data folder
    if (auto cfg = user_config_dir()) {
        for (const char* sub : {"data", "gamedata"}) {
            if (auto p = normalize_candidate(*cfg / sub)) return p;
        }
        if (auto p = normalize_candidate(*cfg)) return p;
    }
    // 6. Next to executable / .app bundle, or local workspace gamedata/
    if (auto p = warwind::find_local_installation("ww2", argc ? argv[0] : "", is_valid_game_data_dir))
        return p;
    if (auto p = normalize_candidate("war_wind2/app")) return p;
    if (argc > 0 && argv[0] && argv[0][0]) {
        std::error_code ec;
        fs::path dir = fs::weakly_canonical(fs::path(argv[0]), ec).parent_path();
        for (int depth = 0; depth < 8 && !dir.empty(); ++depth) {
            if (auto p = normalize_candidate(dir)) return p;
            if (auto p = normalize_candidate(dir / "data")) return p;
            fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
    }
    return std::nullopt;
}

fs::path resolve_game_data_path(int argc, char** argv) {
    if (auto found = find_game_data_path(argc, argv)) return *found;
    return fs::path("gamedata");
}

} // namespace ww2
