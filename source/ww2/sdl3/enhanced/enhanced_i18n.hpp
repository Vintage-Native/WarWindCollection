#pragma once

// Enhanced: text in the language in use (core/enhanced/catalog.hpp).
//
// Enhanced code draws, measures and wraps text through these instead of
// Canvas8 directly. They take UTF-8 or the game's code page 1252 (as_utf8).
// Text code page 1252 can hold goes to the game's bitmap font as before;
// other text (Chinese, say) becomes an EnhancedText run, drawn in the same
// place at window resolution, and is wrapped between any two CJK characters.

#include "core/enhanced/catalog.hpp"
#include "sdl3/surface8.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ww2 {
class WarWindEngine;
}

namespace ww2::enhanced_i18n {

// Takes --lang=<code> (such as --lang=zh_CN) from the command line.
void select_language(int argc, char* const* argv);
// Loads the catalogues for --lang, else WW2_LANG, else the language chosen
// in the menu (saved), else the system's preferred languages: <code>.po
// (Enhanced strings) and <code>-game.po (the game's text) from the lang
// folders next to the executable, in the app bundle's Resources, in the
// source tree's assets/ww2/lang or in the game data folder's lang. English when
// none is found.
void load(const std::filesystem::path& data_dir);
// The languages with catalogues, English ("en") first; found by load().
const std::vector<std::string>& available();
// The language in use ("en" for English).
std::string current();
// Whether the language in use is written in CJK characters, which need taller
// lines than the game's fonts.
bool cjk_language();
// Switches to `code` (one of available()) and saves the choice.
void choose(const std::string& code, const std::filesystem::path& data_dir);
// A language's name in that language, such as "简体中文" for zh_CN.
std::string native_name(const std::string& code);
// Where the choice is saved (the user's War Wind II settings folder,
// enhanced-language.txt); checks point it elsewhere.
std::filesystem::path& choice_file();
// The folders searched, in order.
std::vector<std::filesystem::path> lang_dirs(const std::filesystem::path& data_dir);

// Text as shown, UTF-8: what stand-ins stand for, else as_utf8().
std::string shown(std::string_view text);
// A name from the game (such as a unit's): shown(), translated by its
// English text when it came from the game's records.
std::string shown_name(std::string_view text);

int32_t measure(std::string_view text, const std::vector<uint8_t>& font);
void draw(Canvas8& canvas, std::string_view text, const std::vector<uint8_t>& font,
          int32_t x, int32_t y, int32_t max_width = 640);
void draw_centered(Canvas8& canvas, std::string_view text, const std::vector<uint8_t>& font,
                   int32_t x, int32_t y, int32_t box_width);
// Lines of at most `max_width` pixels, as WarWindEngine::wrap_text breaks
// them for code page 1252 text; a '\n' starts a paragraph.
std::vector<std::string> wrap(const WarWindEngine& e, std::string_view text, int32_t max_width,
                              const std::vector<uint8_t>& font);

}  // namespace ww2::enhanced_i18n
