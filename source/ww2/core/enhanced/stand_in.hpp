#pragma once

// Enhanced only: translations of the game's text for the game's own layout
// code (shared, a port of the original), which measures, wraps and draws
// bytes with the bitmap fonts and breaks lines only at spaces.
//
// A translation code page 1252 can hold is handed over as those bytes. One
// it cannot hold (Chinese, say) is handed over as stand-ins: each such
// character becomes one byte the game's text never uses (0xc0-0xff, all as
// wide as each other: 7 pixels in the dialog font, 13 in the large one),
// with a space after each CJK character where a line may break. A CJK
// character plus its space is about as wide as Exo 2 / the system font
// draws it, so the original layout keeps its shape. When the game draws a
// run of those bytes (CanvasObserver::text), decode() finds the text it
// came from and EnhancedText draws that instead.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ww2::enhanced {

class StandIns {
public:
    // `utf8` as bytes for the game's layout: code page 1252 if it can hold
    // it, else stand-ins (remembered for decode()). '\n' stays '\n'.
    std::string encode(std::string_view utf8);
    // The text drawn bytes stand for, if they hold stand-ins from encode():
    // a whole line or a part of one.
    std::optional<std::string> decode(std::span<const uint8_t> bytes);
    std::optional<std::string> decode(std::string_view bytes);
    // Forgets every encoded text (the language changed).
    void clear();

    static bool stand_in(uint8_t byte);

private:
    struct Encoded {
        std::string bytes;
        std::vector<std::string> token_bytes, token_text;
        std::vector<std::string> gaps;  // text between token i and i + 1
        uint64_t used = 0;
        size_t next = 0;                // where the last decoded line ended
    };
    std::optional<std::string> match(const std::vector<std::string>& tokens, size_t from, size_t count);

    std::vector<Encoded> encoded_;
    std::unordered_map<std::string, size_t> index_;
    std::unordered_map<std::string, std::optional<std::string>> decoded_;
    uint64_t clock_ = 0;
};
StandIns& stand_ins();

// The game's text for RES.000 entry `id` (`original` as read) in the
// language in use, as bytes for the game's layout, or nullopt for the
// original. Translations whose printf directives (%d, %s, ...) differ from
// the original's are not used.
std::optional<std::string> game_text_for_layout(uint32_t id, std::string_view original);

// Line breaking: no line starts with `closing`, none ends with `opening`.
bool closing(uint32_t code_point);
bool opening(uint32_t code_point);
// Scripts written without spaces: a line may break around each character.
bool cjk(uint32_t code_point);

}  // namespace ww2::enhanced
