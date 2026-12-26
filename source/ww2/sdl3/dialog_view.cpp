#include "sdl3/dialog_view.hpp"

#include <algorithm>
#include <cstdlib>

namespace ww2 {
namespace {

// Windows 95 default system colours.
constexpr uint32_t kFace = 0xc0c0c0;       // COLOR_3DFACE
constexpr uint32_t kHilight = 0xffffff;    // COLOR_3DHILIGHT
constexpr uint32_t kLight = 0xc0c0c0;      // COLOR_3DLIGHT
constexpr uint32_t kShadow = 0x808080;     // COLOR_3DSHADOW
constexpr uint32_t kDkShadow = 0x000000;   // COLOR_3DDKSHADOW
constexpr uint32_t kWindow = 0xffffff;     // COLOR_WINDOW
constexpr uint32_t kText = 0x000000;       // COLOR_WINDOWTEXT / BTNTEXT
constexpr uint32_t kHighlight = 0x000080;  // COLOR_HIGHLIGHT
constexpr uint32_t kHighlightText = 0xffffff;
constexpr uint32_t kGray = 0x808080;       // COLOR_GRAYTEXT
constexpr uint32_t kCaptionBar = 0x000080; // COLOR_ACTIVECAPTION
constexpr int32_t kScrollW = 16;           // SM_CXVSCROLL

int32_t read_i32(const std::vector<uint8_t>& b, size_t o) {
    if (o + 4 > b.size()) return 0;
    return static_cast<int32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<uint32_t>(b[o + 3]) << 24));
}

int32_t mul_div(int32_t a, int32_t b, int32_t c) {
    int64_t p = static_cast<int64_t>(a) * b;
    int64_t q = (std::llabs(p) + c / 2) / c;
    return static_cast<int32_t>(p < 0 ? -q : q);
}

void put(std::vector<uint8_t>& rgba, int32_t x, int32_t y, uint32_t rgb) {
    if (x < 0 || y < 0 || x >= 640 || y >= 480) return;
    size_t o = (static_cast<size_t>(y) * 640u + static_cast<size_t>(x)) * 4u;
    rgba[o] = static_cast<uint8_t>(rgb >> 16);
    rgba[o + 1] = static_cast<uint8_t>(rgb >> 8);
    rgba[o + 2] = static_cast<uint8_t>(rgb);
    rgba[o + 3] = 255;
}

int32_t item_height(int32_t line) { return std::max(13, line + 2); }  // MS Sans Serif 8 list item

// DrawText without DT_NOPREFIX: "&x" shows x (underlined, not drawn here),
// "&&" shows "&".
std::string strip_prefix(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&' && i + 1 < s.size()) ++i;
        else if (s[i] == '&') continue;
        out.push_back(s[i]);
    }
    return out;
}

bool is_list_like(const ui::Control& c) {
    return c.tmpl.cls == ui::ControlClass::ListBox;
}

}  // namespace

int32_t DialogView::dlu_x(int32_t v) { return mul_div(v, 6, 4); }
int32_t DialogView::dlu_y(int32_t v) { return mul_div(v, 13, 8); }

void DialogView::fill(std::vector<uint8_t>& rgba, const DialogRect& r, uint32_t rgb) const {
    for (int32_t y = r.y; y < r.y + r.h; ++y)
        for (int32_t x = r.x; x < r.x + r.w; ++x) put(rgba, x, y, rgb);
}

void DialogView::bevel(std::vector<uint8_t>& rgba, const DialogRect& r, uint32_t tl_o, uint32_t br_o, uint32_t tl_i, uint32_t br_i) const {
    int32_t x0 = r.x, y0 = r.y, x1 = r.x + r.w - 1, y1 = r.y + r.h - 1;
    for (int32_t x = x0; x <= x1; ++x) { put(rgba, x, y0, tl_o); put(rgba, x, y1, br_o); }
    for (int32_t y = y0; y < y1; ++y) { put(rgba, x0, y, tl_o); put(rgba, x1, y, br_o); }
    put(rgba, x1, y0, br_o);
    ++x0; ++y0; --x1; --y1;
    if (x1 < x0 || y1 < y0) return;
    for (int32_t x = x0; x <= x1; ++x) { put(rgba, x, y0, tl_i); put(rgba, x, y1, br_i); }
    for (int32_t y = y0; y < y1; ++y) { put(rgba, x0, y, tl_i); put(rgba, x1, y, br_i); }
    put(rgba, x1, y0, br_i);
}

void DialogView::sunken(std::vector<uint8_t>& rgba, const DialogRect& r) const {
    bevel(rgba, r, kShadow, kHilight, kDkShadow, kLight);
}

int32_t DialogView::line_height() const {
    if (font_.size() < 32) return 13;
    int32_t frames = read_i32(font_, 8);
    int32_t h = 0;
    for (int code = 'A'; code <= 'z'; ++code) {
        int32_t f = frames + read_i32(font_, 28u + 4u * static_cast<size_t>(code));
        if (f < 0) continue;
        int32_t offsets = read_i32(font_, static_cast<size_t>(f + 8));
        int32_t size = read_i32(font_, static_cast<size_t>(f + 12));
        h = std::max(h, ((offsets >> 16) & 0xffff) + (size & 0xffff));
    }
    return h > 0 ? h : 13;
}

int32_t DialogView::text_width(const std::string& s) const {
    if (font_.size() < 32) return 0;
    int32_t frames = read_i32(font_, 8);
    int32_t spacing = static_cast<int32_t>(font_[4] >> 4);
    int32_t pen = 0;
    for (char ch : s) {
        int32_t f = frames + read_i32(font_, 28u + 4u * static_cast<uint8_t>(ch));
        if (f < 0 || static_cast<size_t>(f + 16) > font_.size()) continue;
        int32_t offsets = read_i32(font_, static_cast<size_t>(f + 8));
        int32_t size = read_i32(font_, static_cast<size_t>(f + 12));
        pen += (offsets & 0xffff) + ((size >> 16) & 0xffff) - spacing;
    }
    return std::max(0, pen);
}

void DialogView::text(std::vector<uint8_t>& rgba, const std::string& s, int32_t x, int32_t y, uint32_t rgb, const DialogRect& clip) const {
    if (font_.size() < 32) return;
    int32_t frames = read_i32(font_, 8);
    int32_t spacing = static_cast<int32_t>(font_[4] >> 4);
    int32_t pen = x;
    for (char ch : s) {
        int32_t f = frames + read_i32(font_, 28u + 4u * static_cast<uint8_t>(ch));
        if (f < 0 || static_cast<size_t>(f + 16) > font_.size()) continue;
        int32_t offsets = read_i32(font_, static_cast<size_t>(f + 8));
        int32_t size = read_i32(font_, static_cast<size_t>(f + 12));
        int32_t gx = offsets & 0xffff, gy = (offsets >> 16) & 0xffff;
        int32_t gw = (size >> 16) & 0xffff, gh = size & 0xffff;
        if (static_cast<size_t>(f + 16 + gw * gh) > font_.size()) continue;
        for (int32_t row = 0; row < gh; ++row) {
            for (int32_t col = 0; col < gw; ++col) {
                if (!font_[static_cast<size_t>(f + 16 + row * gw + col)]) continue;
                int32_t dx = pen + gx + col, dy = y + gy + row;
                if (clip.contains(dx, dy)) put(rgba, dx, dy, rgb);
            }
        }
        pen += gx + gw - spacing;
    }
}

std::vector<std::string> DialogView::wrap(const std::string& s, int32_t width) const {
    std::vector<std::string> lines;
    std::string line;
    size_t i = 0;
    while (i <= s.size()) {
        if (i == s.size() || s[i] == '\n' || s[i] == '\r') {
            lines.push_back(line);
            line.clear();
            if (i < s.size() && s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n') ++i;
            ++i;
            continue;
        }
        size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != '\n' && s[j] != '\r') ++j;
        std::string word = s.substr(i, j - i);
        std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && text_width(candidate) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        i = j;
        if (i < s.size() && s[i] == ' ') ++i;
    }
    return lines;
}

void DialogView::etched_hline(std::vector<uint8_t>& rgba, int32_t x, int32_t y, int32_t w) const {
    for (int32_t i = 0; i < w; ++i) { put(rgba, x + i, y, kShadow); put(rgba, x + i, y + 1, kHilight); }
}

DialogRect DialogView::draw_window(std::vector<uint8_t>& rgba, const DialogRect& outer, const std::string& caption) const {
    fill(rgba, outer, kFace);
    bevel(rgba, outer, kLight, kDkShadow, kHilight, kShadow);
    DialogRect bar{outer.x + kFrame, outer.y + kFrame, outer.w - 2 * kFrame, kCaption - 1};
    fill(rgba, bar, kCaptionBar);
    int32_t lh = line_height();
    text(rgba, caption, bar.x + 3, bar.y + (bar.h - lh) / 2, kHighlightText, bar);
    text(rgba, caption, bar.x + 4, bar.y + (bar.h - lh) / 2, kHighlightText, bar);  // caption font is bold
    // Close box (disabled look is not needed: dialogs keep WS_SYSMENU).
    DialogRect close{bar.x + bar.w - 16 - 2, bar.y + 2, 16, 14};
    fill(rgba, close, kFace);
    bevel(rgba, close, kHilight, kDkShadow, kLight, kShadow);
    for (int32_t k = 0; k < 6; ++k) {
        put(rgba, close.x + 4 + k, close.y + 3 + k, kText); put(rgba, close.x + 5 + k, close.y + 3 + k, kText);
        put(rgba, close.x + 9 - k, close.y + 3 + k, kText); put(rgba, close.x + 10 - k, close.y + 3 + k, kText);
    }
    return DialogRect{outer.x + kFrame, outer.y + kFrame + kCaption, outer.w - 2 * kFrame, outer.h - 2 * kFrame - kCaption};
}

DialogRect DialogView::control_rect(const ui::Control& c, int32_t ox, int32_t oy) const {
    DialogRect r{ox + dlu_x(c.tmpl.x), oy + dlu_y(c.tmpl.y), dlu_x(c.tmpl.cx), dlu_y(c.tmpl.cy)};
    if (c.tmpl.cls == ui::ControlClass::ComboBox && (c.base_style() & 3) >= 2) {
        // A drop-down combo's template height includes its list; the field
        // is one item high plus the border.
        r.h = item_height(line_height()) + 6;
    }
    return r;
}

void DialogView::push_button(std::vector<uint8_t>& rgba, const DialogRect& r, const std::string& label, bool enabled, bool is_default, bool down) const {
    fill(rgba, r, kFace);
    DialogRect b = r;
    if (is_default) {
        for (int32_t x = r.x; x < r.x + r.w; ++x) { put(rgba, x, r.y, kText); put(rgba, x, r.y + r.h - 1, kText); }
        for (int32_t y = r.y; y < r.y + r.h; ++y) { put(rgba, r.x, y, kText); put(rgba, r.x + r.w - 1, y, kText); }
        b = DialogRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2};
    }
    if (down) {
        for (int32_t x = b.x; x < b.x + b.w; ++x) { put(rgba, x, b.y, kShadow); put(rgba, x, b.y + b.h - 1, kShadow); }
        for (int32_t y = b.y; y < b.y + b.h; ++y) { put(rgba, b.x, y, kShadow); put(rgba, b.x + b.w - 1, y, kShadow); }
    } else {
        bevel(rgba, b, kHilight, kDkShadow, kLight, kShadow);
    }
    int32_t lh = line_height();
    const std::string shown = strip_prefix(label);
    int32_t tx = r.x + (r.w - text_width(shown)) / 2 + (down ? 1 : 0);
    int32_t ty = r.y + (r.h - lh) / 2 + (down ? 1 : 0);
    if (enabled) {
        text(rgba, shown, tx, ty, kText, r);
    } else {
        text(rgba, shown, tx + 1, ty + 1, kHilight, r);
        text(rgba, shown, tx, ty, kShadow, r);
    }
}

void DialogView::draw_list(std::vector<uint8_t>& rgba, const ui::Control& c, const DialogRect& inner, int32_t top, bool focused) const {
    fill(rgba, inner, kWindow);
    int32_t ih = item_height(line_height());
    int32_t lh = line_height();
    int32_t n = static_cast<int32_t>(c.items.size());
    int32_t visible = std::max(1, inner.h / ih);
    bool scroll = n > visible;
    DialogRect body = inner;
    if (scroll) body.w -= kScrollW;
    for (int32_t i = top; i < n && (i - top) * ih < body.h; ++i) {
        DialogRect row{body.x, body.y + (i - top) * ih, body.w, ih};
        bool sel = i == c.cur_sel;
        if (sel) fill(rgba, row, kHighlight);
        text(rgba, c.items[static_cast<size_t>(i)], row.x + 2, row.y + (ih - lh) / 2, sel ? kHighlightText : kText, body);
        (void)focused;
    }
    if (scroll) {
        DialogRect sb{inner.x + inner.w - kScrollW, inner.y, kScrollW, inner.h};
        for (int32_t y = sb.y; y < sb.y + sb.h; ++y)
            for (int32_t x = sb.x; x < sb.x + sb.w; ++x) put(rgba, x, y, ((x + y) & 1) ? kHilight : kFace);
        DialogRect up{sb.x, sb.y, kScrollW, kScrollW}, dn{sb.x, sb.y + sb.h - kScrollW, kScrollW, kScrollW};
        for (const auto& a : {up, dn}) { fill(rgba, a, kFace); bevel(rgba, a, kLight, kDkShadow, kHilight, kShadow); }
        for (int32_t k = 0; k < 4; ++k) {
            for (int32_t x = -k; x <= k; ++x) {
                put(rgba, up.x + 7 + x, up.y + 5 + k, kText);
                put(rgba, dn.x + 7 + x, dn.y + 10 - k, kText);
            }
        }
        int32_t track = sb.h - 2 * kScrollW;
        int32_t thumb = std::max(8, track * visible / n);
        int32_t range = n - visible;
        int32_t ty = sb.y + kScrollW + (range > 0 ? (track - thumb) * top / range : 0);
        DialogRect th{sb.x, ty, kScrollW, thumb};
        fill(rgba, th, kFace);
        bevel(rgba, th, kLight, kDkShadow, kHilight, kShadow);
    }
}

void DialogView::draw_control(std::vector<uint8_t>& rgba, const ui::Dialog& d, const ui::Control& c, int32_t ox, int32_t oy) const {
    DialogRect r = control_rect(c, ox, oy);
    int32_t lh = line_height();
    bool focused = d.focus && *d.focus == c.tmpl.id;
    uint32_t kind = c.base_style();
    switch (c.tmpl.cls) {
    case ui::ControlClass::Static: {
        uint32_t ss = c.tmpl.style & 0x1f;
        if (ss == 0xd) {  // SS_OWNERDRAW
            if (owner_draw) owner_draw(rgba, c.tmpl.id, r);
            break;
        }
        if (ss >= 4 && ss <= 9) {  // rectangles and frames
            uint32_t col = (ss == 4 || ss == 7) ? kText : (ss == 5 || ss == 8) ? kShadow : kHilight;
            if (ss <= 6) fill(rgba, r, col);
            else bevel(rgba, r, col, col, kFace, kFace);
            break;
        }
        uint32_t col = c.enabled ? kText : kShadow;
        const std::string label = (c.tmpl.style & 0x80) ? c.text : strip_prefix(c.text);  // SS_NOPREFIX
        if (ss == 0xc || ss == 0xb) {  // SS_LEFTNOWORDWRAP / SS_SIMPLE
            text(rgba, label, r.x, r.y, col, r);
            break;
        }
        int32_t y = r.y;
        for (const auto& line : wrap(label, r.w)) {
            int32_t w = text_width(line);
            int32_t x = ss == 1 ? r.x + (r.w - w) / 2 : ss == 2 ? r.x + r.w - w : r.x;
            text(rgba, line, x, y, col, r);
            y += lh + 1;
        }
        break;
    }
    case ui::ControlClass::Button: {
        if (kind == 7) {  // BS_GROUPBOX
            int32_t top = r.y + lh / 2;
            DialogRect frame{r.x, top, r.w, r.h - (top - r.y)};
            for (int32_t x = frame.x; x < frame.x + frame.w - 1; ++x) { put(rgba, x, frame.y, kShadow); put(rgba, x, frame.y + 1, kHilight); put(rgba, x, frame.y + frame.h - 2, kShadow); put(rgba, x, frame.y + frame.h - 1, kHilight); }
            for (int32_t y = frame.y; y < frame.y + frame.h - 1; ++y) { put(rgba, frame.x, y, kShadow); put(rgba, frame.x + 1, y, kHilight); put(rgba, frame.x + frame.w - 2, y, kShadow); put(rgba, frame.x + frame.w - 1, y, kHilight); }
            if (!c.text.empty()) {
                const std::string shown = strip_prefix(c.text);
                DialogRect label{r.x + 8, r.y, text_width(shown) + 4, lh + 1};
                fill(rgba, label, kFace);
                text(rgba, shown, label.x + 2, r.y, c.enabled ? kText : kShadow, label);
            }
            break;
        }
        if (kind == 2 || kind == 3 || kind == 5 || kind == 6 || kind == 4 || kind == 9) {
            bool radio = kind == 4 || kind == 9;
            int32_t box = radio ? 12 : 13;
            DialogRect b{r.x, r.y + (r.h - box) / 2, box, box};
            if (radio) {
                for (int32_t y = 0; y < 12; ++y) {
                    for (int32_t x = 0; x < 12; ++x) {
                        int32_t dx = 2 * x - 11, dy = 2 * y - 11, rr = dx * dx + dy * dy;
                        if (rr > 144) continue;
                        uint32_t col = rr > 100 ? ((dx + dy < 0) ? kShadow : kHilight) : rr > 64 ? ((dx + dy < 0) ? kDkShadow : kLight) : (c.enabled ? kWindow : kFace);
                        put(rgba, b.x + x, b.y + y, col);
                        if (c.check && rr <= 16) put(rgba, b.x + x, b.y + y, kText);
                    }
                }
            } else {
                fill(rgba, b, c.enabled ? kWindow : kFace);
                sunken(rgba, b);
                if (c.check) {
                    uint32_t col = c.check == 2 ? kShadow : kText;
                    for (int32_t k = 0; k < 7; ++k) {
                        int32_t yy = k < 3 ? 6 + k : 8 - (k - 2);
                        for (int32_t t = 0; t < 3; ++t) put(rgba, b.x + 3 + k, b.y + yy - 2 + t, col);
                    }
                }
            }
            int32_t tx = r.x + box + 4, ty = r.y + (r.h - lh) / 2;
            const std::string shown = strip_prefix(c.text);
            if (c.enabled) text(rgba, shown, tx, ty, kText, r);
            else { text(rgba, shown, tx + 1, ty + 1, kHilight, r); text(rgba, shown, tx, ty, kShadow, r); }
            break;
        }
        bool down = pressed && pressed->first == &d && pressed->second == c.tmpl.id;
        push_button(rgba, r, c.text, c.enabled, kind == 1, down);
        break;
    }
    case ui::ControlClass::Edit: {
        fill(rgba, r, c.enabled ? kWindow : kFace);
        sunken(rgba, r);
        DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        std::string shown = (c.tmpl.style & 0x20) ? std::string(c.text.size(), '*') : c.text;  // ES_PASSWORD
        int32_t tx = inner.x + 1;
        int32_t over = text_width(shown) - (inner.w - 3);
        if (over > 0 && focused) tx -= over;
        int32_t ty = inner.y + (inner.h - lh) / 2;
        text(rgba, shown, tx, ty, c.enabled ? kText : kGray, inner);
        if (focused && c.enabled && ((SDL_GetTicks() / 500) & 1) == 0) {
            int32_t cx = tx + text_width(shown);
            for (int32_t y = ty; y < ty + lh; ++y) put(rgba, cx, y, kText);
        }
        break;
    }
    case ui::ControlClass::ComboBox: {
        fill(rgba, r, c.enabled ? kWindow : kFace);
        sunken(rgba, r);
        DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        if ((c.base_style() & 3) < 2) {
            // CBS_SIMPLE (the lobby's race boxes): an edit field over a list
            // the template height leaves no room for; no drop-down button.
            std::string shown = c.cur_sel >= 0 && c.cur_sel < static_cast<int32_t>(c.items.size())
                ? c.items[static_cast<size_t>(c.cur_sel)] : c.text;
            text(rgba, shown, inner.x + 1, inner.y + (inner.h - lh) / 2, c.enabled ? kText : kGray, inner);
            break;
        }
        DialogRect arrow{inner.x + inner.w - kScrollW, inner.y, kScrollW, inner.h};
        bool open = open_ && open_->dialog == &d && open_->id == c.tmpl.id;
        fill(rgba, arrow, kFace);
        if (open) bevel(rgba, arrow, kShadow, kShadow, kFace, kFace);
        else bevel(rgba, arrow, kLight, kDkShadow, kHilight, kShadow);
        int32_t ax = arrow.x + arrow.w / 2 + (open ? 1 : 0), ay = arrow.y + arrow.h / 2 - 2 + (open ? 1 : 0);
        for (int32_t k = 0; k < 4; ++k)
            for (int32_t x = -3 + k; x <= 3 - k; ++x) put(rgba, ax + x - 1 + 1, ay + k, c.enabled ? kText : kShadow);
        DialogRect field{inner.x, inner.y, inner.w - kScrollW, inner.h};
        std::string shown = c.cur_sel >= 0 && c.cur_sel < static_cast<int32_t>(c.items.size())
            ? c.items[static_cast<size_t>(c.cur_sel)] : c.text;
        bool hl = focused && c.enabled && (c.base_style() & 3) == 3;
        if (hl) fill(rgba, DialogRect{field.x + 1, field.y + 1, field.w - 2, field.h - 2}, kHighlight);
        text(rgba, shown, field.x + 2, field.y + (field.h - lh) / 2, hl ? kHighlightText : (c.enabled ? kText : kGray), field);
        break;
    }
    case ui::ControlClass::ListBox: {
        fill(rgba, r, kWindow);
        sunken(rgba, r);
        DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        draw_list(rgba, c, inner, c.top_index, focused);
        break;
    }
    default:
        break;
    }
}

void DialogView::draw_controls(std::vector<uint8_t>& rgba, const ui::Dialog& d, int32_t ox, int32_t oy) const {
    // Group boxes first so the controls inside stay visible.
    for (const auto& c : d.controls())
        if (c.visible && c.tmpl.cls == ui::ControlClass::Button && c.base_style() == 7) draw_control(rgba, d, c, ox, oy);
    for (const auto& c : d.controls())
        if (c.visible && !(c.tmpl.cls == ui::ControlClass::Button && c.base_style() == 7)) draw_control(rgba, d, c, ox, oy);
}

void DialogView::draw_popups(std::vector<uint8_t>& rgba) const {
    if (!open_) return;
    const ui::Control* c = open_->dialog->item(open_->id);
    if (!c) return;
    const DialogRect& r = open_->list;
    fill(rgba, r, kWindow);
    for (int32_t x = r.x; x < r.x + r.w; ++x) { put(rgba, x, r.y, kText); put(rgba, x, r.y + r.h - 1, kText); }
    for (int32_t y = r.y; y < r.y + r.h; ++y) { put(rgba, r.x, y, kText); put(rgba, r.x + r.w - 1, y, kText); }
    ui::Control shown = *c;
    shown.cur_sel = open_->hover >= 0 ? open_->hover : c->cur_sel;
    draw_list(rgba, shown, DialogRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2}, open_->top, true);
}

bool DialogView::handle_event(ui::Dialog& d, const SDL_Event& e, int32_t ox, int32_t oy, SDL_Window* window) {
    int32_t ih = item_height(line_height());
    auto list_geometry = [&](const ui::Control& c, const DialogRect& inner, int32_t& visible, bool& scroll) {
        visible = std::max(1, inner.h / ih);
        scroll = static_cast<int32_t>(c.items.size()) > visible;
    };
    auto focus_on = [&](uint16_t id) {
        d.focus = id;
        const ui::Control* c = d.item(id);
        if (window) {
            if (c && c->tmpl.cls == ui::ControlClass::Edit) SDL_StartTextInput(window);
            else SDL_StopTextInput(window);
        }
    };

    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_MOTION ||
        e.type == SDL_EVENT_MOUSE_WHEEL) {
        int32_t mx = 0, my = 0;
        if (e.type == SDL_EVENT_MOUSE_MOTION) { mx = static_cast<int32_t>(e.motion.x); my = static_cast<int32_t>(e.motion.y); }
        else if (e.type == SDL_EVENT_MOUSE_WHEEL) { mx = static_cast<int32_t>(e.wheel.mouse_x); my = static_cast<int32_t>(e.wheel.mouse_y); }
        else { mx = static_cast<int32_t>(e.button.x); my = static_cast<int32_t>(e.button.y); }

        // An open drop-down list captures the mouse.
        if (open_ && open_->dialog == &d) {
            ui::Control* c = d.item(open_->id);
            int32_t n = c ? static_cast<int32_t>(c->items.size()) : 0;
            DialogRect inner{open_->list.x + 1, open_->list.y + 1, open_->list.w - 2, open_->list.h - 2};
            int32_t visible = std::max(1, inner.h / ih);
            bool scroll = n > visible;
            DialogRect body = inner;
            if (scroll) body.w -= kScrollW;
            if (e.type == SDL_EVENT_MOUSE_WHEEL) {
                open_->top = std::clamp(open_->top - static_cast<int32_t>(e.wheel.y), 0, std::max(0, n - visible));
                return true;
            }
            if (body.contains(mx, my)) {
                int32_t idx = open_->top + (my - body.y) / ih;
                open_->hover = idx < n ? idx : -1;
                if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && open_->hover >= 0) {
                    uint16_t id = open_->id;
                    int32_t pick = open_->hover;
                    open_.reset();
                    d.choose_item(id, pick);
                }
                return true;
            }
            if (scroll && inner.contains(mx, my)) {
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    if (my < inner.y + kScrollW) open_->top = std::max(0, open_->top - 1);
                    else if (my >= inner.y + inner.h - kScrollW) open_->top = std::min(n - visible, open_->top + 1);
                    else open_->top = std::clamp((my - inner.y - kScrollW) * n / std::max(1, inner.h - 2 * kScrollW) - visible / 2, 0, n - visible);
                }
                return true;
            }
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                uint16_t id = open_->id;
                open_.reset();
                d.notify(id, ui::kCbnCloseUp);
                // The click that closes the list does not reach other controls.
                return true;
            }
            return true;
        }

        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            if (pressed && pressed->first == &d) {
                uint16_t id = pressed->second;
                pressed.reset();
                const ui::Control* c = d.item(id);
                if (c && control_rect(*c, ox, oy).contains(mx, my)) d.click_button(id);
                return true;
            }
            dragging_thumb_.reset();
            return false;
        }
        if (e.type == SDL_EVENT_MOUSE_MOTION) {
            if (dragging_thumb_ && dragging_thumb_->dialog == &d) {
                if (ui::Control* c = d.item(dragging_thumb_->id)) {
                    DialogRect r = control_rect(*c, ox, oy);
                    DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
                    int32_t visible; bool scroll;
                    list_geometry(*c, inner, visible, scroll);
                    int32_t n = static_cast<int32_t>(c->items.size());
                    c->top_index = std::clamp((my - inner.y - kScrollW) * n / std::max(1, inner.h - 2 * kScrollW) - visible / 2, 0, std::max(0, n - visible));
                }
                return true;
            }
            return false;
        }

        // Topmost control under the pointer (later controls are on top).
        for (auto it = d.controls().rbegin(); it != d.controls().rend(); ++it) {
            ui::Control& c = *it;
            if (!c.visible) continue;
            if (c.tmpl.cls == ui::ControlClass::Static) continue;
            if (c.tmpl.cls == ui::ControlClass::Button && c.base_style() == 7) continue;
            DialogRect r = control_rect(c, ox, oy);
            if (!r.contains(mx, my)) continue;
            if (!c.enabled) return true;
            if (e.type == SDL_EVENT_MOUSE_WHEEL) {
                if (is_list_like(c)) {
                    DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
                    int32_t visible; bool scroll;
                    list_geometry(c, inner, visible, scroll);
                    c.top_index = std::clamp(c.top_index - static_cast<int32_t>(e.wheel.y), 0, std::max(0, static_cast<int32_t>(c.items.size()) - visible));
                }
                return true;
            }
            if (e.button.button != SDL_BUTTON_LEFT) return true;
            uint16_t id = c.tmpl.id;
            switch (c.tmpl.cls) {
            case ui::ControlClass::Button: {
                uint32_t kind = c.base_style();
                if (c.tmpl.style & ui::kWsTabStop || kind == 0 || kind == 1) focus_on(id);
                pressed = std::make_pair(static_cast<const void*>(&d), id);
                (void)kind;
                return true;
            }
            case ui::ControlClass::Edit:
                focus_on(id);
                return true;
            case ui::ControlClass::ComboBox: {
                focus_on(id);
                if ((c.base_style() & 3) < 2) return true;  // CBS_SIMPLE: no drop-down list
                int32_t n = static_cast<int32_t>(c.items.size());
                int32_t full = dlu_y(c.tmpl.cy) - r.h;
                int32_t rows = std::clamp(full / ih, 1, std::max(1, n));
                DialogRect list{r.x, r.y + r.h, r.w, rows * ih + 2};
                if (list.y + list.h > 480) list.y = r.y - list.h;
                open_ = OpenCombo{&d, id, list, c.cur_sel, std::clamp(c.cur_sel, 0, std::max(0, n - rows))};
                d.notify(id, ui::kCbnDropDown);
                return true;
            }
            case ui::ControlClass::ListBox: {
                focus_on(id);
                DialogRect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
                int32_t visible; bool scroll;
                list_geometry(c, inner, visible, scroll);
                int32_t n = static_cast<int32_t>(c.items.size());
                if (scroll && mx >= inner.x + inner.w - kScrollW) {
                    if (my < inner.y + kScrollW) c.top_index = std::max(0, c.top_index - 1);
                    else if (my >= inner.y + inner.h - kScrollW) c.top_index = std::min(n - visible, c.top_index + 1);
                    else dragging_thumb_ = ListScroll{&d, id};
                    return true;
                }
                int32_t idx = c.top_index + (my - inner.y) / ih;
                if (idx < 0 || idx >= n) return true;
                uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
                bool dbl = last_click_item_ && last_click_item_->first == id && last_click_item_->second == idx && now - last_click_ms_ < 500;
                last_click_ms_ = now;
                last_click_item_ = std::make_pair(id, idx);
                if (dbl) { last_click_item_.reset(); d.double_click_item(id, idx); }
                else d.choose_item(id, idx);
                return true;
            }
            default:
                return true;
            }
        }
        return false;
    }

    if (e.type == SDL_EVENT_TEXT_INPUT) {
        if (!d.focus) return false;
        ui::Control* c = d.item(*d.focus);
        if (!c || c->tmpl.cls != ui::ControlClass::Edit) return false;
        std::string add;
        for (const char* p = e.text.text; *p; ++p) {
            unsigned char ch = static_cast<unsigned char>(*p);
            if (ch < 0x80) add.push_back(static_cast<char>(ch));
        }
        d.type_text(c->tmpl.id, c->text + add);
        return true;
    }

    if (e.type == SDL_EVENT_KEY_DOWN) {
        SDL_Keycode k = e.key.key;
        if (open_ && open_->dialog == &d) {
            ui::Control* c = d.item(open_->id);
            int32_t n = c ? static_cast<int32_t>(c->items.size()) : 0;
            if (k == SDLK_ESCAPE) { uint16_t id = open_->id; open_.reset(); d.notify(id, ui::kCbnCloseUp); return true; }
            if (k == SDLK_UP) { open_->hover = std::max(0, open_->hover - 1); return true; }
            if (k == SDLK_DOWN) { open_->hover = std::min(n - 1, open_->hover + 1); return true; }
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
                uint16_t id = open_->id; int32_t pick = open_->hover; open_.reset();
                if (pick >= 0) d.choose_item(id, pick);
                return true;
            }
            return true;
        }
        if (k == SDLK_ESCAPE) { d.press_escape(); return true; }
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
            // Enter in a single-line edit or elsewhere activates the default button.
            d.press_enter();
            return true;
        }
        if (k == SDLK_TAB) {
            auto& cs = d.controls();
            int32_t n = static_cast<int32_t>(cs.size());
            int32_t cur = -1;
            for (int32_t i = 0; i < n; ++i) if (d.focus && cs[static_cast<size_t>(i)].tmpl.id == *d.focus) cur = i;
            int32_t step = (e.key.mod & SDL_KMOD_SHIFT) ? -1 : 1;
            for (int32_t k2 = 1; k2 <= n; ++k2) {
                const auto& c = cs[static_cast<size_t>(((cur + step * k2) % n + n) % n)];
                if (c.visible && c.enabled && (c.tmpl.style & ui::kWsTabStop)) { focus_on(c.tmpl.id); break; }
            }
            return true;
        }
        if (d.focus) {
            ui::Control* c = d.item(*d.focus);
            if (c && c->tmpl.cls == ui::ControlClass::Edit && k == SDLK_BACKSPACE) {
                if (!c->text.empty()) d.type_text(c->tmpl.id, c->text.substr(0, c->text.size() - 1));
                return true;
            }
            if (c && c->tmpl.cls == ui::ControlClass::Button && k == SDLK_SPACE) { d.click_button(c->tmpl.id); return true; }
            if (c && (c->tmpl.cls == ui::ControlClass::ComboBox || c->tmpl.cls == ui::ControlClass::ListBox) &&
                (k == SDLK_UP || k == SDLK_DOWN)) {
                int32_t n = static_cast<int32_t>(c->items.size());
                int32_t next = std::clamp(c->cur_sel + (k == SDLK_UP ? -1 : 1), 0, n - 1);
                if (n > 0 && next != c->cur_sel) d.choose_item(c->tmpl.id, next);
                return true;
            }
        }
        return true;  // the dialog is modal
    }
    return false;
}

}  // namespace ww2
