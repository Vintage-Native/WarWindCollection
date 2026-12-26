#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ww1 {
class ExeImage;
class Resources;

// Standard Win32 resource fields contain a UTF-16 string or an ordinal.
using DialogField = std::variant<std::u16string, std::uint16_t>;

struct DialogRect {
    std::int16_t x, y, width, height;  // Dialog units, before font scaling.
};

struct DialogControl {
    std::uint32_t style, extended_style;
    DialogRect rect;
    std::uint16_t id;
    DialogField kind, title;
};

struct DialogTemplate {
    std::uint32_t style, extended_style;
    DialogRect rect;
    DialogField menu, window_class, title;
    std::optional<std::uint16_t> points;
    DialogField font;
    std::vector<DialogControl> controls;
};

// WW.EXE 1.2 RT_DIALOG, neutral language. The setup pages and lobby all
// use standard templates without control creation data.
std::optional<DialogTemplate> read_dialog(const ExeImage& exe, std::uint16_t id);

// The installed WIZ1 RT_BITMAP includes the DIB header and colour table.
std::span<const std::uint8_t> wizard_bitmap(const ExeImage& exe);

struct DialogCaption {
    std::uint32_t resource_id;
    std::string_view text;  // Original ANSI bytes, borrowed from Resources.
};

// 0x484ef8. No replacement for literal or ordinal fields or unavailable text.
std::optional<DialogCaption> dialog_caption(const Resources& resources, const DialogField& title);

// Setup uses opaque control handles. Zero denotes a missing child.
using SetupHandle = std::uint32_t;

struct SetupProvider {
    std::string_view name;
    std::uint32_t data;
};

struct SetupPageState {
    SetupHandle provider_list = 0;
    std::int32_t provider_index = 0;
    SetupHandle create_button = 0;
    SetupHandle join_button = 0;
};

// Operations supplied by the UI. The list decides the insertion index.
struct SetupControls {
    virtual ~SetupControls() = default;
    virtual SetupHandle find(std::uint16_t id) = 0;
    virtual void set_caption(SetupHandle control, DialogCaption caption) = 0;
    virtual std::int32_t add_provider(SetupHandle list, std::string_view name) = 0;
    virtual void set_provider_data(SetupHandle list, std::int32_t row, std::uint32_t data) = 0;
    virtual void limit_text(SetupHandle control, unsigned limit) = 0;
    virtual void focus(SetupHandle control) = 0;
};

// WM_INITDIALOG for wizard pages 100–105. False is a normal callback
// return, distinct from a missing template or unavailable resource.
std::optional<bool> initialize_setup_page(const ExeImage& exe, const Resources& resources,
                                          std::uint16_t page, std::span<const SetupProvider> providers,
                                          SetupControls& ui, SetupPageState& state);

}  // namespace ww1
