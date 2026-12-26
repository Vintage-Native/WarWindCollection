#pragma once

// Draws ui::Dialog controls the way Windows 95 draws native dialogs (classic
// 3-D look) into the 640x480 RGBA frame, and turns SDL mouse and keyboard
// events into the notifications Windows would send. Layout comes from the
// DLGTEMPLATE in dialog units; MS Sans Serif 8 dialog base units (6 x 13)
// convert them to pixels. Text uses the game's own font, since the Windows
// system font is not part of the game data.

#include "core/netplay/dialog.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ww2 {

struct DialogRect { int32_t x = 0, y = 0, w = 0, h = 0; bool contains(int32_t px, int32_t py) const { return px >= x && py >= y && px < x + w && py < y + h; } };

class DialogView {
public:
    explicit DialogView(const std::vector<uint8_t>& font) : font_(font) {}

    // Dialog units to pixels (MapDialogRect with base units 6 x 13).
    static int32_t dlu_x(int32_t v);
    static int32_t dlu_y(int32_t v);

    // Size of a window with caption and modal frame around a client area.
    static constexpr int32_t kFrame = 3;     // SM_CXDLGFRAME (3-D edge)
    static constexpr int32_t kCaption = 18;  // SM_CYCAPTION

    // Draws window chrome; returns the client rectangle.
    DialogRect draw_window(std::vector<uint8_t>& rgba, const DialogRect& outer, const std::string& caption) const;
    // Draws every visible control of the dialog with its client origin at (ox, oy).
    void draw_controls(std::vector<uint8_t>& rgba, const ui::Dialog& d, int32_t ox, int32_t oy) const;
    // Drop-down list of the open combo box, drawn last so it overlaps.
    void draw_popups(std::vector<uint8_t>& rgba) const;

    // Owner-drawn statics (SS_OWNERDRAW) call this with the pixel rectangle.
    std::function<void(std::vector<uint8_t>&, uint16_t id, const DialogRect&)> owner_draw;

    // Routes one event to the dialog whose client origin is (ox, oy).
    // Returns true when the event hit the dialog.
    bool handle_event(ui::Dialog& d, const SDL_Event& e, int32_t ox, int32_t oy, SDL_Window* window);

    // Primitive drawing, shared with the property sheet chrome.
    void fill(std::vector<uint8_t>& rgba, const DialogRect& r, uint32_t rgb) const;
    void text(std::vector<uint8_t>& rgba, const std::string& s, int32_t x, int32_t y, uint32_t rgb, const DialogRect& clip) const;
    int32_t text_width(const std::string& s) const;
    int32_t line_height() const;
    void push_button(std::vector<uint8_t>& rgba, const DialogRect& r, const std::string& label, bool enabled, bool is_default, bool pressed) const;
    void etched_hline(std::vector<uint8_t>& rgba, int32_t x, int32_t y, int32_t w) const;
    // Pressed-button tracking for chrome buttons outside a dialog.
    std::optional<std::pair<const void*, uint16_t>> pressed;

private:
    DialogRect control_rect(const ui::Control& c, int32_t ox, int32_t oy) const;
    void bevel(std::vector<uint8_t>& rgba, const DialogRect& r, uint32_t tl_outer, uint32_t br_outer, uint32_t tl_inner, uint32_t br_inner) const;
    void sunken(std::vector<uint8_t>& rgba, const DialogRect& r) const;
    void draw_control(std::vector<uint8_t>& rgba, const ui::Dialog& d, const ui::Control& c, int32_t ox, int32_t oy) const;
    void draw_list(std::vector<uint8_t>& rgba, const ui::Control& c, const DialogRect& inner, int32_t top, bool focused) const;
    std::vector<std::string> wrap(const std::string& s, int32_t width) const;

    const std::vector<uint8_t>& font_;

    struct OpenCombo {
        const ui::Dialog* dialog = nullptr;
        uint16_t id = 0;
        DialogRect list;
        int32_t hover = -1;
        int32_t top = 0;
    };
    std::optional<OpenCombo> open_;
    // Scroll position of list boxes, by dialog and control id.
    struct ListScroll { const ui::Dialog* dialog; uint16_t id; };
    std::optional<ListScroll> dragging_thumb_;
    uint32_t last_click_ms_ = 0;
    std::optional<std::pair<uint16_t, int32_t>> last_click_item_;
};

}  // namespace ww2
