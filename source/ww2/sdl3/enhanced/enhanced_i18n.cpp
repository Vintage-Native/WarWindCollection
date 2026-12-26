#include "sdl3/enhanced/enhanced_i18n.hpp"

#include "core/data_path.hpp"
#include "sdl3/engine.hpp"
#include "sdl3/enhanced/enhanced_text.hpp"
#include "core/enhanced/stand_in.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <iostream>

namespace ww2::enhanced_i18n {

using enhanced::cjk;
using enhanced::closing;
using enhanced::opening;

namespace {

std::string& requested() {
    static std::string language;
    return language;
}

// "zh-CN" -> "zh_CN".
std::string normalise(std::string code) {
    std::replace(code.begin(), code.end(), '-', '_');
    if (const size_t dot = code.find('.'); dot != std::string::npos) code.resize(dot);  // zh_CN.UTF-8
    return code;
}

bool english(const std::string& code) { return code == "en" || code.rfind("en_", 0) == 0 || code == "C"; }

std::vector<std::string>& languages() {
    static std::vector<std::string> list{"en"};
    return list;
}

// The catalogues of `code`; false if it has none.
bool load_code(const std::string& code, const std::vector<std::filesystem::path>& dirs) {
    const auto first = [&](const std::string& name) -> std::optional<std::filesystem::path> {
        for (const auto& d : dirs) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(d / name, ec)) return d / name;
        }
        return std::nullopt;
    };
    const auto ui = first(code + ".po");
    const auto game = first(code + "-game.po");
    if (!ui && !game) return false;
    auto& t = enhanced::translations();
    t = enhanced::Translations{};
    t.language = code;
    std::string error;
    if (ui) {
        if (auto cat = enhanced::Catalog::load_po(*ui, &error)) t.ui = std::move(*cat);
        else std::cerr << "Enhanced: " << error << "\n";
    }
    if (game) {
        if (auto cat = enhanced::Catalog::load_po(*game, &error)) t.game = std::move(*cat);
        else std::cerr << "Enhanced: " << error << "\n";
    }
    return true;
}

std::string saved_choice() {
    std::ifstream f(choice_file());
    std::string code;
    if (f) std::getline(f, code);
    while (!code.empty() && (code.back() == '\r' || code.back() == ' ')) code.pop_back();
    return code;
}

// Code page 1252 with '?' for what it cannot hold (no Enhanced text renderer).
std::string lossy_cp1252(std::string_view utf8) {
    std::string out;
    for (size_t pos = 0; pos < utf8.size();) {
        const size_t start = pos;
        enhanced::next_code_point(utf8, pos);
        const auto one = enhanced::utf8_to_cp1252(utf8.substr(start, pos - start));
        out += one ? *one : std::string("?");
    }
    return out;
}

}  // namespace

void select_language(int argc, char* const* argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg.rfind("--lang=", 0) == 0) requested() = normalise(std::string(arg.substr(7)));
    }
}

std::vector<std::filesystem::path> lang_dirs(const std::filesystem::path& data_dir) {
    std::vector<std::filesystem::path> dirs;
    if (const char* base = SDL_GetBasePath()) {
        const std::filesystem::path b(base);
        dirs = {b / "lang", b / ".." / "Resources" / "lang", b / ".." / "assets" / "ww2" / "lang",
                b / ".." / ".." / "assets" / "ww2" / "lang"};
    }
    dirs.emplace_back(std::filesystem::path("assets") / "ww2" / "lang");
    if (!data_dir.empty()) dirs.push_back(data_dir / "lang");
    return dirs;
}

std::filesystem::path& choice_file() {
    static std::filesystem::path path = [] {
        const auto dir = user_config_dir();
        return dir ? *dir / "enhanced-language.txt" : std::filesystem::path{};
    }();
    return path;
}

const std::vector<std::string>& available() { return languages(); }

std::string current() {
    const auto& language = enhanced::translations().language;
    return language.empty() ? "en" : language;
}

bool cjk_language() {
    const std::string code = current();
    return code.starts_with("zh") || code.starts_with("ja") || code.starts_with("ko");
}

std::string native_name(const std::string& code) {
    static const std::map<std::string, std::string> names{
        {"en", "English"}, {"zh_CN", "简体中文"}, {"zh_TW", "繁體中文"}, {"zh", "中文"}, {"ja", "日本語"},
        {"ko", "한국어"}, {"de", "Deutsch"}, {"fr", "Français"}, {"es", "Español"}, {"it", "Italiano"},
        {"pt", "Português"}, {"pt_BR", "Português (Brasil)"}, {"ru", "Русский"}, {"pl", "Polski"},
        {"nl", "Nederlands"}, {"cs", "Čeština"}, {"hu", "Magyar"}, {"sv", "Svenska"}, {"tr", "Türkçe"}};
    auto it = names.find(code);
    return it == names.end() ? code : it->second;
}

void choose(const std::string& code, const std::filesystem::path& data_dir) {
    enhanced::stand_ins().clear();
    if (english(code) || !load_code(code, lang_dirs(data_dir))) enhanced::translations() = enhanced::Translations{};
    const auto& path = choice_file();
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path, std::ios::trunc);
    if (f) f << current() << "\n";
}

void load(const std::filesystem::path& data_dir) {
    auto& t = enhanced::translations();
    t = enhanced::Translations{};
    enhanced::stand_ins().clear();
    const auto dirs = lang_dirs(data_dir);
    // The languages that have catalogues, for the menu.
    auto& list = languages();
    list = {"en"};
    for (const auto& d : dirs) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(d, ec)) {
            if (entry.path().extension() != ".po") continue;
            std::string code = entry.path().stem().string();
            if (code.size() > 5 && code.compare(code.size() - 5, 5, "-game") == 0) code.resize(code.size() - 5);
            if (!english(code) && std::find(list.begin(), list.end(), code) == list.end()) list.push_back(code);
        }
    }
    std::sort(list.begin() + 1, list.end());
    std::vector<std::string> wanted;
    if (!requested().empty()) {
        wanted.push_back(requested());
    } else if (const char* env = std::getenv("WW2_LANG"); env && *env) {
        wanted.push_back(normalise(env));
    } else if (const std::string saved = saved_choice(); !saved.empty()) {
        wanted.push_back(saved);
    } else {
        int count = 0;
        if (SDL_Locale** locales = SDL_GetPreferredLocales(&count)) {
            for (int i = 0; i < count && locales[i]; ++i) {
                const std::string language = locales[i]->language ? locales[i]->language : "";
                if (language.empty()) continue;
                if (locales[i]->country) wanted.push_back(language + "_" + locales[i]->country);
                wanted.push_back(language);
            }
            SDL_free(locales);
        }
    }
    for (const auto& code : wanted) {
        if (english(code) || load_code(code, dirs)) return;
    }
}

std::string shown(std::string_view text) {
    if (auto decoded = enhanced::stand_ins().decode(text)) return *decoded;
    return enhanced::as_utf8(text);
}

std::string shown_name(std::string_view text) {
    if (auto decoded = enhanced::stand_ins().decode(text)) return *decoded;
    return enhanced::game_text_by_english(text);
}

int32_t measure(std::string_view text, const std::vector<uint8_t>& font) {
    const std::string utf8 = shown(text);
    if (auto bytes = enhanced::utf8_to_cp1252(utf8)) return Canvas8::measure_text(*bytes, font);
    if (auto* t = EnhancedText::current()) {
        const int32_t w = t->measure(font, utf8);
        if (w >= 0) return w;
    }
    return Canvas8::measure_text(lossy_cp1252(utf8), font);
}

void draw(Canvas8& canvas, std::string_view text, const std::vector<uint8_t>& font,
          int32_t x, int32_t y, int32_t max_width) {
    const std::string utf8 = shown(text);
    if (auto bytes = enhanced::utf8_to_cp1252(utf8)) {
        canvas.draw_text(*bytes, font, x, y, max_width);
        return;
    }
    if (auto* t = EnhancedText::current(); t && t->run(canvas, font, utf8, x, y, max_width)) return;
    canvas.draw_text(lossy_cp1252(utf8), font, x, y, max_width);
}

void draw_centered(Canvas8& canvas, std::string_view text, const std::vector<uint8_t>& font,
                   int32_t x, int32_t y, int32_t box_width) {
    // As Canvas8::draw_text_centered.
    const int32_t w = std::min(box_width, measure(text, font));
    draw(canvas, text, font, x + (box_width - w) / 2, y, box_width);
}

std::vector<std::string> wrap(const WarWindEngine& e, std::string_view text, int32_t max_width,
                              const std::vector<uint8_t>& font) {
    const std::string utf8 = shown(text);
    if (auto bytes = enhanced::utf8_to_cp1252(utf8)) {
        // The game's own wrapping, paragraphs split by 0x01.
        std::replace(bytes->begin(), bytes->end(), '\n', '\x01');
        auto lines = e.wrap_text(*bytes, max_width, font);
        for (auto& line : lines) line = enhanced::cp1252_to_utf8(line);
        return lines;
    }
    // As wrap_text, with a break allowed around each CJK character (but not
    // before closing or after opening punctuation).
    std::vector<std::string> wrapped;
    size_t start = 0;
    while (start <= utf8.size()) {
        size_t end = utf8.find('\n', start);
        if (end == std::string::npos) end = utf8.size();
        const std::string_view para = std::string_view(utf8).substr(start, end - start);
        struct Unit { std::string text; bool space_before = false; };
        std::vector<Unit> units;
        bool space = false, open_word = false;
        for (size_t pos = 0; pos < para.size();) {
            const size_t from = pos;
            const uint32_t u = enhanced::next_code_point(para, pos);
            const std::string_view ch = para.substr(from, pos - from);
            if (u == ' ') {
                space = true;
                open_word = false;
                continue;
            }
            const bool glue_back = !units.empty() && !space && closing(u);
            uint32_t last = 0;
            if (!units.empty()) {
                const std::string& prev = units.back().text;
                size_t p = prev.size();
                while (p > 0 && (static_cast<uint8_t>(prev[p - 1]) & 0xc0) == 0x80) --p;
                if (p > 0) --p;
                last = enhanced::next_code_point(prev, p);
            }
            const bool glue_forward = !units.empty() && !space && opening(last);
            if (glue_back || glue_forward || (open_word && !cjk(u))) {
                units.back().text += ch;
                open_word = !cjk(u) && !closing(u) ? true : open_word && !cjk(u);
            } else {
                units.push_back(Unit{std::string(ch), space});
                open_word = !cjk(u);
            }
            space = false;
        }
        std::string line;
        for (const Unit& unit : units) {
            const std::string candidate = line.empty() ? unit.text : line + (unit.space_before ? " " : "") + unit.text;
            if (!line.empty() && measure(candidate, font) > max_width) {
                wrapped.push_back(line);
                line = unit.text;
            } else {
                line = candidate;
            }
        }
        wrapped.push_back(line);
        if (end == utf8.size()) break;
        start = end + 1;
    }
    return wrapped;
}

}  // namespace ww2::enhanced_i18n
