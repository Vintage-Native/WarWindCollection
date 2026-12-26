#pragma once

// Enhanced only: translations. Text the Enhanced edition shows comes from
// two places, each with its own gettext catalogue (.po file):
//
//  - Enhanced strings, written in the Enhanced sources as tr("..."),
//    trf("... {0} ...", value) or N_("...") (marked for extraction only).
//    scripts/ww2/i18n.py collects them into assets/ww2/lang/enhanced.pot.
//  - The game's own text (RES.000 entries), keyed by entry
//    (msgctxt "RES.000/0x04b0") with the English text of the user's
//    installation as msgid. scripts/ww2/i18n.py export-game writes the template;
//    packs are not part of the repository.
//
// Text from Enhanced code is UTF-8. The game's text is code page 1252 with
// 0x01 for a new paragraph; game_text() hands it back as UTF-8 with '\n'.
// Without a translation the English text is used.

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ww2::enhanced {

class Catalog {
public:
    // A gettext .po file. Fuzzy and untranslated entries are left out;
    // plural entries keep their first form. Returns nullopt (with a reason)
    // if the file is malformed.
    static std::optional<Catalog> parse_po(std::string_view text, std::string* error = nullptr);
    static std::optional<Catalog> load_po(const std::filesystem::path& path, std::string* error = nullptr);

    // The translation of `msgid` in `context` ("" = none), or nullptr.
    const std::string* find(std::string_view context, std::string_view msgid) const;
    // The translation of `msgid` in any context (the first one read), or nullptr.
    const std::string* find_text(std::string_view msgid) const;
    void add(std::string_view context, std::string_view msgid, std::string msgstr);
    size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }

private:
    std::unordered_map<std::string, std::string> entries_;  // context '\x04' msgid -> msgstr
    std::unordered_map<std::string, std::string> texts_;    // msgid -> first msgstr
};

// The language in use. Empty catalogues = English.
struct Translations {
    std::string language;  // such as "zh_CN"; empty for English
    Catalog ui;            // Enhanced strings (assets/ww2/lang/<language>.po)
    Catalog game;          // the game's text (<language>-game.po)
};
Translations& translations();

// Marks a string for extraction without translating it (for tables
// translated where they are used).
constexpr const char* N_(const char* s) { return s; }

// An Enhanced string in the language in use.
std::string tr(std::string_view msgid);
// The same with a context, for one English text that needs two translations.
std::string trc(std::string_view context, std::string_view msgid);
// Replaces {0}, {1}, ... in `pattern` with `args` (translations may reorder them).
std::string format(std::string_view pattern, std::initializer_list<std::string_view> args);
// tr() of a pattern, then format().
template <class... Args> std::string trf(std::string_view msgid, const Args&... args) {
    const std::string pattern = tr(msgid);
    const std::initializer_list<std::string_view> list{std::string_view(args)...};
    return format(pattern, list);
}

// The game's text for a RES.000 entry: `english` is the entry as the game
// reads it (code page 1252, 0x01 between paragraphs). UTF-8 with '\n'.
std::string game_text(uint32_t id, std::string_view english);
// The game's text when only its English is known, such as a unit's name
// (copied into the unit's record, so its entry is not known): the
// translation of any entry with that English text. UTF-8.
std::string game_text_by_english(std::string_view english);
// The msgctxt that keys a RES.000 entry, such as "RES.000/0x04b0".
std::string game_context(uint32_t id);

// Encodings.
std::string cp1252_to_utf8(std::string_view text);
// Nullopt if a character has no code page 1252 form.
std::optional<std::string> utf8_to_cp1252(std::string_view text);
bool valid_utf8(std::string_view text);
// UTF-8 as is; anything else read as code page 1252. 0x01 becomes '\n'.
std::string as_utf8(std::string_view text);
// The next code point of UTF-8 `text` at `pos` (advanced past it).
uint32_t next_code_point(std::string_view text, size_t& pos);

}  // namespace ww2::enhanced
