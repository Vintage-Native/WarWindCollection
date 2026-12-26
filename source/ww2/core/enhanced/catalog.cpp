#include "core/enhanced/catalog.hpp"

#include "core/enhanced/bitmap_font.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace ww2::enhanced {

namespace {

std::string key_of(std::string_view context, std::string_view msgid) {
    std::string key(context);
    key += '\x04';
    key += msgid;
    return key;
}

void append_utf8(std::string& out, uint32_t u) {
    if (u < 0x80) {
        out += static_cast<char>(u);
    } else if (u < 0x800) {
        out += static_cast<char>(0xc0 | (u >> 6));
        out += static_cast<char>(0x80 | (u & 0x3f));
    } else if (u < 0x10000) {
        out += static_cast<char>(0xe0 | (u >> 12));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (u & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (u >> 18));
        out += static_cast<char>(0x80 | ((u >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (u & 0x3f));
    }
}

// A quoted .po string: "..." with C escapes. False if malformed.
bool unquote(std::string_view s, std::string& out) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    if (s.size() < 2 || s.front() != '"' || s.back() != '"') return false;
    s = s.substr(1, s.size() - 2);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"') return false;
        if (s[i] != '\\') {
            out += s[i];
            continue;
        }
        if (++i >= s.size()) return false;
        switch (s[i]) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case 'a': out += '\a'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'v': out += '\v'; break;
        default: return false;
        }
    }
    return true;
}

}  // namespace

std::optional<Catalog> Catalog::parse_po(std::string_view text, std::string* error) {
    Catalog cat;
    struct Entry {
        std::optional<std::string> context, msgid, msgstr;
        bool fuzzy = false, plural = false;
    } e;
    std::string* field = nullptr;  // where continuation lines go
    bool first_form = true;        // whether `field` is a msgstr[0] (or not a plural form)
    const auto flush = [&] {
        if (e.msgid && !e.msgid->empty() && e.msgstr && !e.msgstr->empty() && !e.fuzzy)
            cat.add(e.context.value_or(std::string{}), *e.msgid, std::move(*e.msgstr));
        e = Entry{};
        field = nullptr;
    };
    const auto fail = [&](size_t line, const char* why) -> std::optional<Catalog> {
        if (error) *error = "line " + std::to_string(line) + ": " + why;
        return std::nullopt;
    };
    if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
    size_t line_no = 0;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        ++line_no;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
        size_t lead = 0;
        while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t')) ++lead;
        line.remove_prefix(lead);
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (line.substr(0, 2) == "#~") continue;  // obsolete
            // A comment starts the next entry.
            if (e.msgstr) flush();
            if (line.substr(0, 2) == "#," && line.find("fuzzy") != std::string_view::npos) e.fuzzy = true;
            continue;
        }
        if (line[0] == '"') {
            if (!field) return fail(line_no, "text outside an entry");
            std::string part;
            if (!unquote(line, part)) return fail(line_no, "bad string");
            if (first_form) *field += part;
            continue;
        }
        const size_t space = line.find_first_of(" \t");
        if (space == std::string_view::npos) return fail(line_no, "keyword without text");
        const std::string_view keyword = line.substr(0, space);
        std::string value;
        if (!unquote(line.substr(space), value)) return fail(line_no, "bad string");
        first_form = true;
        if (keyword == "msgctxt") {
            if (e.msgid || e.context) flush();
            e.context = std::move(value);
            field = &*e.context;
        } else if (keyword == "msgid") {
            if (e.msgid) flush();
            e.msgid = std::move(value);
            field = &*e.msgid;
        } else if (keyword == "msgid_plural") {
            if (!e.msgid) return fail(line_no, "msgid_plural without msgid");
            e.plural = true;
            first_form = false;  // the plural's English is not needed
            field = &*e.msgid;
        } else if (keyword == "msgstr") {
            if (!e.msgid) return fail(line_no, "msgstr without msgid");
            e.msgstr = std::move(value);
            field = &*e.msgstr;
        } else if (keyword.substr(0, 7) == "msgstr[") {
            if (!e.msgid) return fail(line_no, "msgstr without msgid");
            if (keyword == "msgstr[0]") {
                e.msgstr = std::move(value);
                field = &*e.msgstr;
            } else {
                first_form = false;
                if (!e.msgstr) e.msgstr = std::string{};
                field = &*e.msgstr;
            }
        } else {
            return fail(line_no, "unknown keyword");
        }
    }
    flush();
    return cat;
}

std::optional<Catalog> Catalog::load_po(const std::filesystem::path& path, std::string* error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot read " + path.string();
        return std::nullopt;
    }
    std::ostringstream s;
    s << f.rdbuf();
    const std::string text = s.str();
    auto cat = parse_po(text, error);
    if (!cat && error) *error = path.string() + ": " + *error;
    return cat;
}

const std::string* Catalog::find(std::string_view context, std::string_view msgid) const {
    if (entries_.empty()) return nullptr;
    auto it = entries_.find(key_of(context, msgid));
    return it == entries_.end() ? nullptr : &it->second;
}

const std::string* Catalog::find_text(std::string_view msgid) const {
    if (texts_.empty()) return nullptr;
    auto it = texts_.find(std::string(msgid));
    return it == texts_.end() ? nullptr : &it->second;
}

void Catalog::add(std::string_view context, std::string_view msgid, std::string msgstr) {
    texts_.try_emplace(std::string(msgid), msgstr);
    entries_[key_of(context, msgid)] = std::move(msgstr);
}

Translations& translations() {
    static Translations t;
    return t;
}

std::string tr(std::string_view msgid) { return trc({}, msgid); }

std::string trc(std::string_view context, std::string_view msgid) {
    if (const std::string* s = translations().ui.find(context, msgid)) return *s;
    return std::string(msgid);
}

std::string format(std::string_view pattern, std::initializer_list<std::string_view> args) {
    std::string out;
    out.reserve(pattern.size() + 16);
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '{') {
            size_t j = i + 1;
            size_t n = 0;
            while (j < pattern.size() && pattern[j] >= '0' && pattern[j] <= '9') n = n * 10 + static_cast<size_t>(pattern[j++] - '0');
            if (j > i + 1 && j < pattern.size() && pattern[j] == '}' && n < args.size()) {
                out += *(args.begin() + n);
                i = j;
                continue;
            }
        }
        out += pattern[i];
    }
    return out;
}

std::string game_context(uint32_t id) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "RES.000/0x%04x", id);
    return buf;
}

std::string game_text(uint32_t id, std::string_view english) {
    std::string text = as_utf8(english);
    if (const std::string* s = translations().game.find(game_context(id), text)) return *s;
    return text;
}

std::string game_text_by_english(std::string_view english) {
    std::string text = as_utf8(english);
    if (const std::string* s = translations().game.find_text(text)) return *s;
    return text;
}

std::string cp1252_to_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) append_utf8(out, cp1252_to_unicode(static_cast<uint8_t>(c)));
    return out;
}

bool valid_utf8(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        const auto b = static_cast<uint8_t>(text[i]);
        size_t n = 0;
        if (b < 0x80) n = 0;
        else if (b >= 0xc2 && b < 0xe0) n = 1;
        else if (b >= 0xe0 && b < 0xf0) n = 2;
        else if (b >= 0xf0 && b < 0xf5) n = 3;
        else return false;
        if (i + n >= text.size()) return false;
        for (size_t k = 1; k <= n; ++k)
            if ((static_cast<uint8_t>(text[i + k]) & 0xc0) != 0x80) return false;
        i += n + 1;
    }
    return true;
}

uint32_t next_code_point(std::string_view text, size_t& pos) {
    const auto b = static_cast<uint8_t>(text[pos++]);
    if (b < 0x80) return b;
    const size_t n = (b & 0xe0) == 0xc0 ? 1 : (b & 0xf0) == 0xe0 ? 2 : (b & 0xf8) == 0xf0 ? 3 : 0;
    uint32_t u = n == 1 ? (b & 0x1fu) : n == 2 ? (b & 0x0fu) : (b & 0x07u);
    for (size_t k = 0; k < n && pos < text.size(); ++k) u = (u << 6) | (static_cast<uint8_t>(text[pos++]) & 0x3fu);
    return n == 0 ? 0xfffd : u;
}

std::optional<std::string> utf8_to_cp1252(std::string_view text) {
    static const std::unordered_map<uint32_t, uint8_t> reverse = [] {
        std::unordered_map<uint32_t, uint8_t> m;
        for (int c = 0x80; c < 0x100; ++c) m.emplace(cp1252_to_unicode(static_cast<uint8_t>(c)), static_cast<uint8_t>(c));
        return m;
    }();
    std::string out;
    out.reserve(text.size());
    for (size_t pos = 0; pos < text.size();) {
        const uint32_t u = next_code_point(text, pos);
        if (u < 0x80) {
            out += static_cast<char>(u);
            continue;
        }
        auto it = reverse.find(u);
        if (it == reverse.end()) return std::nullopt;
        out += static_cast<char>(it->second);
    }
    return out;
}

std::string as_utf8(std::string_view text) {
    std::string out = valid_utf8(text) ? std::string(text) : cp1252_to_utf8(text);
    for (char& c : out)
        if (c == '\x01') c = '\n';
    return out;
}

}  // namespace ww2::enhanced
