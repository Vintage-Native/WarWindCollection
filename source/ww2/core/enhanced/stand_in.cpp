#include "core/enhanced/stand_in.hpp"

#include "core/enhanced/catalog.hpp"

#include <algorithm>
#include <array>
#include <numeric>

namespace ww2::enhanced {

namespace {

// Bytes 0xc0-0xff as wide as each other in every dialog font (7 / 13 px).
constexpr std::array<uint8_t, 39> kAlphabet{
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd8,
    0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xf1,
    0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};

constexpr size_t kMaxEncoded = 512;
constexpr size_t kMaxDecoded = 4096;

uint8_t stand_in_for(uint32_t u) {
    return kAlphabet[(u * 2654435761u >> 7) % kAlphabet.size()];
}

bool separator(char c) { return c == ' ' || c == '\x01' || c == '\x02' || c == '\n' || c == '\r'; }

// Splits at spaces (and the game's line codes): tokens, and the gaps
// before each token and after the last (gaps.size() == tokens.size() + 1).
void split(std::string_view bytes, std::vector<std::string>& tokens, std::vector<std::string>& gaps) {
    tokens.clear();
    gaps.assign(1, {});
    size_t i = 0;
    while (i < bytes.size()) {
        while (i < bytes.size() && separator(bytes[i])) gaps.back() += bytes[i++];
        size_t j = i;
        while (j < bytes.size() && !separator(bytes[j])) ++j;
        if (j > i) {
            tokens.emplace_back(bytes.substr(i, j - i));
            gaps.emplace_back();
        }
        i = j;
    }
}

// printf directives in order: "%d", "%-5s", ... ("%%" is text).
std::vector<std::string> directives(std::string_view s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') { ++i; continue; }
        size_t j = i + 1;
        while (j < s.size() && std::string_view("-+ #0123456789.lhLqjzt*").find(s[j]) != std::string_view::npos) ++j;
        out.emplace_back(s.substr(i, std::min(j + 1, s.size()) - i));
        i = j;
    }
    return out;
}

}  // namespace

bool closing(uint32_t u) {
    switch (u) {
    case ',': case '.': case '!': case '?': case ':': case ';': case ')': case ']': case '}':
    case 0x3001: case 0x3002: case 0xff0c: case 0xff0e: case 0xff1a: case 0xff1b: case 0xff01: case 0xff1f:
    case 0xff09: case 0xff3d: case 0x300d: case 0x300f: case 0x3011: case 0x3015: case 0x3009: case 0x300b:
    case 0x3017: case 0x3019: case 0x301b: case 0x2019: case 0x201d: case 0x2026: case 0x2025: case 0x30fc:
    case 0x3005: case 0x00bb:
        return true;
    default:
        return false;
    }
}

bool opening(uint32_t u) {
    switch (u) {
    case '(': case '[': case '{':
    case 0xff08: case 0xff3b: case 0x300c: case 0x300e: case 0x3010: case 0x3014: case 0x3008: case 0x300a:
    case 0x3016: case 0x3018: case 0x301a: case 0x2018: case 0x201c: case 0x00ab:
        return true;
    default:
        return false;
    }
}

bool cjk(uint32_t u) {
    return (u >= 0x1100 && u <= 0x11ff) || (u >= 0x2e80 && u <= 0xa4cf) || (u >= 0xac00 && u <= 0xd7a3) ||
           (u >= 0xf900 && u <= 0xfaff) || (u >= 0xfe30 && u <= 0xfe4f) || (u >= 0xff00 && u <= 0xffef) ||
           (u >= 0x20000 && u <= 0x3ffff);
}

bool StandIns::stand_in(uint8_t byte) {
    return std::find(kAlphabet.begin(), kAlphabet.end(), byte) != kAlphabet.end();
}

StandIns& stand_ins() {
    static StandIns s;
    return s;
}

void StandIns::clear() {
    encoded_.clear();
    index_.clear();
    decoded_.clear();
}

std::string StandIns::encode(std::string_view utf8) {
    if (auto bytes = utf8_to_cp1252(utf8)) return *bytes;
    // Code points, then the bytes with what each stands for.
    std::vector<uint32_t> cps;
    std::vector<std::string> pieces;
    for (size_t pos = 0; pos < utf8.size();) {
        const size_t from = pos;
        cps.push_back(next_code_point(utf8, pos));
        pieces.emplace_back(utf8.substr(from, pos - from));
    }
    std::string bytes;
    std::vector<std::string> meaning;  // per byte
    for (size_t i = 0; i < cps.size(); ++i) {
        const uint32_t u = cps[i];
        const auto one = utf8_to_cp1252(pieces[i]);
        if (one && one->size() == 1) {
            bytes += (*one)[0];
        } else {
            bytes += static_cast<char>(stand_in_for(u));
        }
        meaning.push_back(pieces[i]);
        // A place a line may break, around CJK characters.
        if (i + 1 < cps.size()) {
            const uint32_t v = cps[i + 1];
            const bool spaced = u == ' ' || v == ' ' || u < 0x20 || v < 0x20;
            if (!spaced && (cjk(u) || cjk(v)) && !opening(u) && !closing(v)) {
                bytes += ' ';
                meaning.emplace_back();
            }
        }
    }
    clock_ += 1;
    if (auto it = index_.find(bytes); it != index_.end()) {
        encoded_[it->second].used = clock_;
        return bytes;
    }
    if (encoded_.size() >= kMaxEncoded) {
        // Forget the least recently used.
        const auto oldest = std::min_element(encoded_.begin(), encoded_.end(),
                                             [](const Encoded& a, const Encoded& b) { return a.used < b.used; });
        *oldest = std::move(encoded_.back());
        encoded_.pop_back();
        index_.clear();
        for (size_t i = 0; i < encoded_.size(); ++i) index_[encoded_[i].bytes] = i;
        decoded_.clear();
    }
    Encoded e;
    e.bytes = bytes;
    e.used = clock_;
    // Tokens (between separators) with their text, and the gaps' text.
    size_t i = 0;
    std::string gap;
    while (i < bytes.size()) {
        while (i < bytes.size() && separator(bytes[i])) gap += meaning[i++];
        size_t j = i;
        std::string text;
        while (j < bytes.size() && !separator(bytes[j])) text += meaning[j++];
        if (j > i) {
            if (!e.token_bytes.empty()) e.gaps.push_back(gap);
            gap.clear();
            e.token_bytes.emplace_back(bytes.substr(i, j - i));
            e.token_text.push_back(std::move(text));
        }
        i = j;
    }
    index_[bytes] = encoded_.size();
    encoded_.push_back(std::move(e));
    decoded_.clear();  // a remembered miss may match now
    return bytes;
}

std::optional<std::string> StandIns::match(const std::vector<std::string>& tokens, size_t from, size_t count) {
    // Most recently used first; in each, from where its last line ended.
    std::vector<size_t> order(encoded_.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return encoded_[a].used > encoded_[b].used; });
    for (size_t idx : order) {
        Encoded& e = encoded_[idx];
        if (e.token_bytes.size() < count) continue;
        const auto at = [&](size_t k) {
            for (size_t j = 0; j < count; ++j)
                if (e.token_bytes[k + j] != tokens[from + j]) return false;
            return true;
        };
        const size_t last = e.token_bytes.size() - count;
        std::optional<size_t> found;
        if (e.next <= last && at(e.next)) found = e.next;
        for (size_t k = 0; !found && k <= last; ++k)
            if (at(k)) found = k;
        if (!found) continue;
        std::string text;
        for (size_t j = 0; j < count; ++j) {
            if (j > 0) text += e.gaps[*found + j - 1];
            text += e.token_text[*found + j];
        }
        e.next = *found + count;
        return text;
    }
    return std::nullopt;
}

std::optional<std::string> StandIns::decode(std::string_view bytes) {
    if (encoded_.empty() || std::none_of(bytes.begin(), bytes.end(), [](char c) { return stand_in(static_cast<uint8_t>(c)); }))
        return std::nullopt;
    if (auto it = decoded_.find(std::string(bytes)); it != decoded_.end()) return it->second;
    std::vector<std::string> tokens, gaps;
    split(bytes, tokens, gaps);
    std::optional<std::string> out = match(tokens, 0, tokens.size());
    if (out) {
        out = cp1252_to_utf8(gaps.front()) + *out + cp1252_to_utf8(gaps.back());
    } else {
        // Part of a line (game text inside other text): each run of tokens
        // with stand-ins on its own, the rest as it is.
        const auto has_stand_in = [](const std::string& t) {
            return std::any_of(t.begin(), t.end(), [](char c) { return stand_in(static_cast<uint8_t>(c)); });
        };
        std::string text = cp1252_to_utf8(gaps[0]);
        bool any = false;
        for (size_t i = 0; i < tokens.size();) {
            size_t j = i;
            while (j < tokens.size() && has_stand_in(tokens[j])) ++j;
            if (j > i) {
                if (auto part = match(tokens, i, j - i)) {
                    text += *part + cp1252_to_utf8(gaps[j]);
                    any = true;
                    i = j;
                    continue;
                }
                j = i + 1;
            } else {
                j = i + 1;
            }
            text += cp1252_to_utf8(tokens[i]) + cp1252_to_utf8(gaps[j]);
            i = j;
        }
        if (any) out = std::move(text);
    }
    if (decoded_.size() >= kMaxDecoded) decoded_.clear();
    decoded_.emplace(std::string(bytes), out);
    return out;
}

std::optional<std::string> StandIns::decode(std::span<const uint8_t> bytes) {
    return decode(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

std::optional<std::string> game_text_for_layout(uint32_t id, std::string_view original) {
    const auto& t = translations();
    if (t.game.empty()) return std::nullopt;
    const std::string* text = t.game.find(game_context(id), as_utf8(original));
    if (!text) return std::nullopt;
    if (directives(original) != directives(*text)) return std::nullopt;
    std::string out = *text;
    // The game's paragraph code, where the original had it.
    if (original.find('\n') == std::string_view::npos && original.find('\x01') != std::string_view::npos)
        std::replace(out.begin(), out.end(), '\n', '\x01');
    return stand_ins().encode(out);
}

}  // namespace ww2::enhanced
