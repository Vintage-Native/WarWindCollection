#include "core/dialog.hpp"

#include "core/exe.hpp"
#include "core/resources.hpp"

#include <algorithm>
#include <bit>
#include <span>
#include <utility>

namespace ww1 {
namespace {

using Bytes = std::span<const std::uint8_t>;

struct Reader {
    Bytes data;
    std::size_t pos = 0;
    bool valid = true;

    std::uint16_t word() {
        if (pos + 2 > data.size()) {
            valid = false;
            return 0;
        }
        pos += 2;
        return static_cast<std::uint16_t>(data[pos - 2] | data[pos - 1] << 8);
    }

    std::uint32_t dword() {
        const auto low = word();
        return low | (static_cast<std::uint32_t>(word()) << 16);
    }

    std::int16_t coordinate() { return std::bit_cast<std::int16_t>(word()); }
    DialogRect rect() { return {coordinate(), coordinate(), coordinate(), coordinate()}; }

    DialogField field() {
        auto c = word();
        if (c == 0xffff) return word();
        std::u16string text;
        while (c) {
            text.push_back(static_cast<char16_t>(c));
            c = word();
        }
        return text;
    }
};

// The PE resource tree uses section-relative directory offsets and image-relative data RVAs.
Bytes resource_bytes(const ExeImage& exe, std::uint16_t type, std::uint16_t id,
                     std::u16string_view name = {}) {
    constexpr std::uint32_t rva = 0x240000;
    const auto section = exe.bytes(0x400000 + rva, 0x7e00);
    std::uint32_t offset = 0;
    const std::uint32_t path[] = {type, id, 0};
    for (unsigned depth = 0; depth < 3; ++depth) {
        if (offset + 16 > section.size()) return {};
        Reader dir{section, offset + 12};
        const unsigned named = dir.word();
        const unsigned count = dir.word();
        const bool by_name = depth == 1 && !name.empty();
        if (!by_name) dir.pos += 8 * named;
        bool found = false;
        for (unsigned i = 0; i < (by_name ? named : count) && dir.valid; ++i) {
            const auto key = dir.dword();
            const auto target = dir.dword();
            if (by_name) {
                if (!(key >> 31)) continue;
                Reader text{section, key & 0x7fffffff};
                if (text.word() != name.size()) continue;
                bool match = true;
                for (const auto c : name) match &= text.word() == c;
                if (!match || !text.valid) continue;
            } else if (key != path[depth]) continue;
            if (!dir.valid || (target >> 31) != (depth < 2)) return {};
            offset = target & 0x7fffffff;
            found = true;
            break;
        }
        if (!found) return {};
    }
    Reader leaf{section, offset};
    const auto at = leaf.dword() - rva;
    const auto size = leaf.dword();
    if (!leaf.valid || at > section.size() || size > section.size() - at) return {};
    return section.subspan(at, size);
}

}  // namespace

std::span<const std::uint8_t> wizard_bitmap(const ExeImage& exe) {
    return resource_bytes(exe, 2, 0, u"WIZ1");
}

std::optional<DialogTemplate> read_dialog(const ExeImage& exe, std::uint16_t id) {
    Reader in{resource_bytes(exe, 5, id)};
    DialogTemplate result{};
    result.style = in.dword();
    result.extended_style = in.dword();
    const auto count = in.word();
    result.rect = in.rect();
    result.menu = in.field();
    result.window_class = in.field();
    result.title = in.field();
    if (result.style & 0x40) {
        result.points = in.word();
        result.font = in.field();
    }
    for (unsigned i = 0; i < count && in.valid; ++i) {
        in.pos = (in.pos + 3) & ~std::size_t{3};
        DialogControl control{in.dword(), in.dword(), in.rect(), in.word(), in.field(), in.field()};
        if (in.word() != 0) return std::nullopt;
        result.controls.push_back(std::move(control));
    }
    if (!in.valid || in.data.size() - in.pos > 3) return std::nullopt;
    for (auto byte : in.data.subspan(in.pos))
        if (byte) return std::nullopt;
    return result;
}

// 0x484ef8 reads up to nine ANSI bytes plus NUL. All template tokens
// and the Watcom numeric conversion's accepted characters are ASCII.
std::optional<DialogCaption> dialog_caption(const Resources& resources, const DialogField& title) {
    const auto* text = std::get_if<std::u16string>(&title);
    if (!text || text->empty() || text->front() != u'#') return std::nullopt;
    auto token = std::u16string_view(*text).substr(1, 8);

    // 0x49a62d skips whitespace, consumes one optional sign and stops
    // at the first non-digit. An empty digit sequence yields zero.
    while (!token.empty() && (token.front() == u' ' || (token.front() >= 9 && token.front() <= 13)))
        token.remove_prefix(1);
    const bool negative = token.starts_with(u'-');
    if (negative || token.starts_with(u'+')) token.remove_prefix(1);
    std::uint32_t value = 0;
    for (const auto c : token) {
        if (c < u'0' || c > u'9') break;
        value = value * 10 + (c - u'0');
    }
    const auto id = 0x8000022cU + (negative ? 0U - value : value);
    const auto bytes = resources.entry(id);
    const auto end = std::find(bytes.begin(), bytes.end(), 0);
    if (end == bytes.end()) return std::nullopt;
    return DialogCaption{id, {reinterpret_cast<const char*>(bytes.data()),
                              static_cast<std::size_t>(end - bytes.begin())}};
}

std::optional<bool> initialize_setup_page(const ExeImage& exe, const Resources& resources,
                                          std::uint16_t page, std::span<const SetupProvider> providers,
                                          SetupControls& ui, SetupPageState& state) {
    if (page < 100 || page > 105) return std::nullopt;
    const auto layout = read_dialog(exe, page);
    if (!layout) return std::nullopt;

    // Each procedure calls 0x484ef8 in ascending ID order, even for
    // absent controls. Page 102 stores 1005 before 1004 in its template.
    for (std::uint16_t id = 1000; id < 1020; ++id) {
        const auto handle = ui.find(id);
        if (!handle) continue;
        const auto it = std::find_if(layout->controls.begin(), layout->controls.end(),
                                     [id](const auto& c) { return c.id == id; });
        if (it == layout->controls.end()) continue;
        const auto* text = std::get_if<std::u16string>(&it->title);
        if (!text || !text->starts_with(u'#')) continue;
        const auto caption = dialog_caption(resources, it->title);
        if (!caption) return std::nullopt;
        ui.set_caption(handle, *caption);
    }

    switch (page) {
    case 101:  // 0x4853b2
        state.provider_list = ui.find(304);
        for (const auto& provider : providers) {
            state.provider_index = ui.add_provider(state.provider_list, provider.name);
            if (state.provider_index != -1)
                ui.set_provider_data(state.provider_list, state.provider_index, provider.data);
        }
        return true;
    case 102:  // 0x4856a1 sends the limit even when 307 is absent.
        state.join_button = ui.find(1005);
        state.create_button = ui.find(1004);
        ui.limit_text(ui.find(307), 16);
        return false;
    case 103:
    case 105: {
        const std::uint16_t edit = page == 103 ? 308 : 306;
        ui.limit_text(ui.find(edit), page == 103 ? 32 : 20);
        ui.focus(ui.find(edit));
        return false;
    }
    default:  // 100 and 104
        return true;
    }
}

}  // namespace ww1
