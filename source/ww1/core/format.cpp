#include "core/format.hpp"

#include <cstring>

namespace ww1 {
namespace {

struct Spec {
    bool left = false, plus = false, space = false, alternate = false, zero = false;
    int width = 0;
    int precision = -1;
};

void pad(std::string& out, const std::string& body, const Spec& spec, std::size_t sign_and_prefix) {
    const int fill = spec.width - static_cast<int>(body.size());
    if (fill <= 0) {
        out += body;
    } else if (spec.left) {
        out += body;
        out.append(static_cast<std::size_t>(fill), ' ');
    } else if (spec.zero) {  // zeros go after the sign and prefix
        out += body.substr(0, sign_and_prefix);
        out.append(static_cast<std::size_t>(fill), '0');
        out += body.substr(sign_and_prefix);
    } else {
        out.append(static_cast<std::size_t>(fill), ' ');
        out += body;
    }
}

std::string digits(std::uint32_t value, unsigned base, bool upper) {
    const char* set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string text;
    do {
        text.insert(text.begin(), set[value % base]);
        value /= base;
    } while (value);
    return text;
}

}  // namespace

std::string format(std::string_view pattern, std::span<const FormatArg> args) {
    std::string out;
    std::size_t next = 0;
    const auto take = [&]() -> FormatArg { return next < args.size() ? args[next++] : FormatArg{}; };
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != '%') {
            out += pattern[i];
            continue;
        }
        if (++i >= pattern.size()) break;
        Spec spec;
        for (;; ++i) {
            const char c = i < pattern.size() ? pattern[i] : '\0';
            if (c == '-') spec.left = true;
            else if (c == '+') spec.plus = true;
            else if (c == ' ') spec.space = true;
            else if (c == '#') spec.alternate = true;
            else if (c == '0') spec.zero = true;
            else break;
        }
        if (i < pattern.size() && pattern[i] == '*') {
            const auto width = static_cast<std::int32_t>(take().value);
            if (width < 0) spec.left = true;
            spec.width = width < 0 ? -width : width;
            ++i;
        } else {
            while (i < pattern.size() && pattern[i] >= '0' && pattern[i] <= '9') spec.width = spec.width * 10 + (pattern[i++] - '0');
        }
        if (i < pattern.size() && pattern[i] == '.') {
            ++i;
            spec.precision = 0;
            if (i < pattern.size() && pattern[i] == '*') {
                const auto precision = static_cast<std::int32_t>(take().value);
                spec.precision = precision < 0 ? -1 : precision;
                ++i;
            } else {
                while (i < pattern.size() && pattern[i] >= '0' && pattern[i] <= '9')
                    spec.precision = spec.precision * 10 + (pattern[i++] - '0');
            }
        }
        bool half = false;  // 'h': the value is cut to 16 bits (Watcom: %hd of 70000 is 4464)
        while (i < pattern.size() && (pattern[i] == 'h' || pattern[i] == 'l' || pattern[i] == 'L' || pattern[i] == 'N' ||
                                      pattern[i] == 'F')) {
            if (pattern[i] == 'h') half = true;
            ++i;  // every other size is one 32-bit slot here
        }
        if (i >= pattern.size()) break;
        const char conversion = pattern[i];
        switch (conversion) {
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X': {
            std::uint32_t raw = take().value;
            const bool is_signed = conversion == 'd' || conversion == 'i';
            if (half)
                raw = is_signed ? static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(raw)))
                                : raw & 0xffffU;
            const bool negative = is_signed && static_cast<std::int32_t>(raw) < 0;
            const std::uint32_t magnitude = negative ? 0U - raw : raw;
            const unsigned base = conversion == 'o' ? 8 : (conversion == 'x' || conversion == 'X') ? 16 : 10;
            std::string number = (spec.precision == 0 && raw == 0) ? "" : digits(magnitude, base, conversion == 'X');
            if (spec.precision > static_cast<int>(number.size()))
                number.insert(0, static_cast<std::size_t>(spec.precision) - number.size(), '0');
            std::string prefix;
            if (negative) prefix = "-";
            else if (is_signed && spec.plus) prefix = "+";
            else if (is_signed && spec.space) prefix = " ";
            if (spec.alternate && raw != 0 && base == 16) prefix += conversion == 'X' ? "0X" : "0x";
            // Watcom: a 0 before any digits, even a lone 0 ("00"); none when there are no digits (%#.0o of 0).
            if (spec.alternate && base == 8 && !number.empty()) number.insert(0, "0");
            if (spec.precision >= 0) spec.zero = false;
            pad(out, prefix + number, spec, prefix.size());
            break;
        }
        case 'c': {  // Watcom pads %c and %s with zeros under the 0 flag
            pad(out, std::string(1, static_cast<char>(take().value)), spec, 0);
            break;
        }
        case 's': {
            const FormatArg arg = take();
            std::string text = arg.text ? arg.text : "";  // Watcom: a null pointer prints nothing
            if (spec.precision >= 0 && static_cast<std::size_t>(spec.precision) < text.size())
                text.resize(static_cast<std::size_t>(spec.precision));
            pad(out, text, spec, 0);
            break;
        }
        default:  // '%' and anything unknown: the character itself, no argument
            out += conversion;
            break;
        }
    }
    return out;
}

}  // namespace ww1
