#include "setup_view.hpp"

#include "core/passability.hpp"

#ifdef WW1_USE_TTF
#include <SDL3_ttf/SDL_ttf.h>
#endif

#include <algorithm>
#include <array>
#include <memory>

namespace ww1::setup {
namespace {
constexpr unsigned face = 0xc0c0c0, shadow = 0x808080, light = 0xffffff;
constexpr unsigned ink = 0, active = 0x000080;
constexpr int bar_height = 18;

SDL_Color rgb(unsigned colour) {
    return {Uint8(colour >> 16), Uint8(colour >> 8), Uint8(colour), 255};
}

void colour(SDL_Renderer* r, unsigned n) {
    const auto c = rgb(n);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
}

void fill(SDL_Renderer* r, SDL_Rect box, unsigned n) {
    colour(r, n);
    const SDL_FRect rect{float(box.x), float(box.y), float(box.w), float(box.h)};
    SDL_RenderFillRect(r, &rect);
}

SDL_Rect inset(SDL_Rect b, int n) {
    return {b.x + n, b.y + n, b.w - 2 * n, b.h - 2 * n};
}

void edge(SDL_Renderer* r, SDL_Rect box, unsigned top, unsigned bottom) {
    const auto [x,y,w,h] = box;
    colour(r, top);
    SDL_RenderLine(r, x, y, x + w - 1, y);
    SDL_RenderLine(r, x, y, x, y + h - 1);
    colour(r, bottom);
    SDL_RenderLine(r, x + w - 1, y, x + w - 1, y + h - 1);
    SDL_RenderLine(r, x, y + h - 1, x + w - 1, y + h - 1);
}

void bevel(SDL_Renderer* r, SDL_Rect box, bool down) {
    edge(r, box, down ? shadow : light, down ? light : ink);
    edge(r, inset(box, 1), down ? ink : face, down ? face : shadow);
}

std::string literal(const DialogField& title) {
    const auto* s = std::get_if<std::u16string>(&title);
    return s ? std::string(s->begin(), s->end()) : std::string{};
}

std::string caption(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '&' && i + 1 < value.size()) ++i;
        result += value[i];
    }
    return result;
}
}  // namespace

// MS Sans Serif 8 and Helv 8 in the templates. The Windows desktop
// chooses a font substitution and dialog base units at runtime.
struct Font {
#ifdef WW1_USE_TTF
    bool initialized = TTF_Init();
    TTF_Font* face = nullptr;

    Font() {
        if (!initialized) return;
        constexpr const char* names[]{
            "C:/Windows/Fonts/micross.ttf",
            "/System/Library/Fonts/Supplemental/Microsoft Sans Serif.ttf",
            "/System/Library/Fonts/Supplemental/Tahoma.ttf",
            "/usr/share/fonts/truetype/msttcorefonts/Arial.ttf",
            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
        };
        for (auto* path : names) {
            face = TTF_OpenFont(path, 11);
            if (face) break;
        }
    }
    ~Font() {
        if (face) TTF_CloseFont(face);
        if (initialized) TTF_Quit();
    }
#endif
};

View::View(SDL_Renderer* output)
    : renderer(output), window(SDL_GetRenderWindow(output)), font(new Font) {
    SDL_ShowCursor();
}

View::~View() {
    SDL_StopTextInput(window);
    remove_image();
    delete font;
    SDL_HideCursor();
}

int View::row_height() const {
#ifdef WW1_USE_TTF
    if (font->face) return TTF_GetFontHeight(font->face);
#endif
    return 13;
}

int View::width(std::string_view value) const {
    if (value.empty()) return 0;
#ifdef WW1_USE_TTF
    if (font->face) {
        const auto s = utf8(value);
        int pixels = 0;
        if (TTF_GetStringSize(font->face, s.c_str(), s.size(), &pixels, nullptr)) return pixels;
    }
#endif
    return static_cast<int>(value.size()) * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
}

void View::page(const DialogTemplate& layout, bool wizard, std::string_view heading) {
    focus(0);
    children.clear();
    sheet = wizard;
    title = heading;
    pressed = opened = 0;
    default_id = sheet ? next : 1;
    const int dx = (width("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") / 26 + 1) / 2;
    const int base_x = std::clamp(dx, 6, 7), base_y = std::clamp(row_height(), 13, 15);
    const auto x = [&](int n) { return (n * base_x + 2) / 4; };
    const auto y = [&](int n) { return (n * base_y + 4) / 8; };
    const auto space = sheet ? 10 : 4;
    const auto w = x(layout.rect.width) + space * 2;
    const auto h = y(layout.rect.height) + space * 2 + bar_height + (sheet ? 34 : 0);
    frame = {(640 - w) / 2, (480 - h) / 2, w, h};
    for (const auto& field : layout.controls) {
        const auto* kind = std::get_if<std::uint16_t>(&field.kind);
        if (!kind || *kind < button || *kind > combo || *kind == 0x84) throw Unmapped{0x486687};
        const auto [left, top, width, height] = field.rect;
        SDL_Rect box{frame.x + space + x(left), frame.y + space + bar_height + y(top), x(width), y(height)};
        if (*kind == label && (field.style & 31) == 13) {
            box.w = width;
            box.h = height;
        }
        auto& c = children.emplace_back(Child{field.id, *kind, field.style, box, literal(field.title)});
        c.enabled = !(field.style & 0x08000000);
        // Page 101's list extends below the client area. Clip it to the
        // page before applying the integral item height.
        if (*kind == list) box.h = std::min(box.h, frame.y + space + bar_height + y(layout.rect.height) - box.y);
        c.rows = std::max(1, (box.h - 4 - (*kind == combo ? row_height() + 5 : 0)) / row_height());
        if (*kind == combo) c.box.h = row_height() + 5;
        if (*kind == list) c.box.h = int(c.rows) * row_height() + 4;
    }
    dirty = true;
}

void View::buttons(unsigned mask) {
    const int left = frame.x + frame.w - 221;
    const int y = frame.y + frame.h - 30;
    const auto add = [&](unsigned id, int x, const char* name, bool enabled) {
        children.push_back({id, button, 0x10000, {x, y, 68, 22}, name, enabled});
    };
    add(back, left, "< &Back", mask & 1);
    default_id = mask & 4 ? finish : next;
    add(default_id, left + 68, mask & 4 ? "&Finish" : "&Next >", mask & 6);
    add(cancel, left + 144, "Cancel", true);
    if (!focused) focus(default_id);
    dirty = true;
}

void View::set_image(std::span<const std::uint8_t> dib, std::span<const std::uint8_t> pixels) {
    remove_image();
    if (dib.size() < 0x428 || pixels.size() < 120 * 225) throw Unmapped{0x486580};
    image_pixels.resize(120 * 225);
    for (int y = 0; y < 225; ++y) {
        for (int x = 0; x < 120; ++x) {
            const auto offset = 40 + 4 * pixels[(224 - y) * 120 + x];
            image_pixels[y * 120 + x] = 0xff000000u | (unsigned(dib[offset + 2]) << 16)
                                       | (unsigned(dib[offset + 1]) << 8) | dib[offset];
        }
    }
    restore_image();
}

void View::restore_image() {
    if (image_pixels.empty()) return;
    if (image) SDL_DestroyTexture(image);
    image = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 120, 225);
    if (!image || !SDL_UpdateTexture(image, nullptr, image_pixels.data(), 120 * 4) ||
        !SDL_SetTextureScaleMode(image, SDL_SCALEMODE_NEAREST)) throw Unmapped{0x48658b};
}

void View::remove_image() {
    if (image) SDL_DestroyTexture(image);
    image = nullptr;
    image_pixels.clear();
}

void View::text(SDL_Rect box, std::string_view value, unsigned n, int align, bool wrap) {
    if (value.empty() || box.w <= 0 || box.h <= 0) return;
    int line = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
#ifdef WW1_USE_TTF
    if (font->face) line = row_height();
#endif
    int y = box.y + (wrap ? 0 : (box.h - line) / 2);
    const bool clipped = SDL_RenderClipEnabled(renderer);
    SDL_Rect old{}, clip = box;
    if (clipped) {
        SDL_GetRenderClipRect(renderer, &old);
        if (!SDL_GetRectIntersection(&box, &old, &clip)) return;
    }
    SDL_SetRenderClipRect(renderer, &clip);
    while (!value.empty() && y < box.y + box.h) {
        const auto end = value.find_first_of("\r\n");
        auto part = value.substr(0, end);
        if (wrap && width(part) > box.w) {
            std::size_t fit = 0, boundary = 0;
            while (fit < part.size() && width(part.substr(0, fit + 1)) <= box.w) {
                if (part[fit] == ' ') boundary = fit;
                ++fit;
            }
            part = part.substr(0, boundary ? boundary : std::max<std::size_t>(1, fit));
        }
        const int x = box.x + (align == 2 ? box.w - width(part) : align == 1 ? (box.w - width(part)) / 2 : 0);
        if (!part.empty()) {
            const auto s = utf8(part);
#ifdef WW1_USE_TTF
            if (font->face) {
                auto* pixels = TTF_RenderText_Solid(font->face, s.c_str(), s.size(), rgb(n));
                if (pixels) {
                    auto* texture = SDL_CreateTextureFromSurface(renderer, pixels);
                    if (texture) {
                        const SDL_FRect at{float(x), float(y), float(pixels->w), float(pixels->h)};
                        SDL_RenderTexture(renderer, texture, nullptr, &at);
                        SDL_DestroyTexture(texture);
                    }
                    SDL_DestroySurface(pixels);
                }
            } else
#endif
            {
                colour(renderer, n);
                SDL_RenderDebugText(renderer, x, y, s.c_str());
            }
        }
        if (!wrap) break;
        value.remove_prefix(part.size());
        if (part.size() == end && !value.empty()) {
            if (value.front() == '\r') value.remove_prefix(1);
            if (!value.empty() && value.front() == '\n') value.remove_prefix(1);
        } else while (value.starts_with(' ')) value.remove_prefix(1);
        y += line;
    }
    SDL_SetRenderClipRect(renderer, clipped ? &old : nullptr);
}

void View::rows(const Child& c, SDL_Rect box, unsigned selected) {
    fill(renderer, box, light);
    edge(renderer, box, ink, ink);
    const int line = row_height();
    const bool bar = c.items.size() > c.rows;
    for (unsigned row = c.top; row < c.items.size() && row < c.top + c.rows; ++row) {
        SDL_Rect cell{box.x + 1, box.y + 1 + int(row - c.top) * line, box.w - (bar ? 15 : 2), line};
        if (row == selected) fill(renderer, cell, active);
        cell.x += 2;
        cell.w -= 2;
        text(cell, c.items[row].text, row == selected ? light : ink);
    }
    if (bar) {
        SDL_Rect track{box.x + box.w - 14, box.y + 1, 13, box.h - 2};
        fill(renderer, track, 0xdfdfdf);
        const int height = std::max(10, track.h * int(c.rows) / int(c.items.size()));
        const int offset = (track.h - height) * int(c.top) / int(c.items.size() - c.rows);
        SDL_Rect thumb{track.x, track.y + offset, 13, height};
        fill(renderer, thumb, face);
        bevel(renderer, thumb, false);
    }
}

void View::draw_control(const Child& c) {
    const auto box = c.box;
    const auto [x,y,w,h] = box;
    const unsigned fg = c.enabled ? ink : shadow;
    const bool focus = c.id == focused;
    const auto style = c.style & 15;
    if (c.kind == label) {
        if ((c.style & 31) == 13) {
            const SDL_FRect dest{float(x), float(y), float(w), float(h)};
            if (image) SDL_RenderTexture(renderer, image, nullptr, &dest);
        } else text(box, caption(c.text), fg, style, true);
        return;
    }
    if (c.kind == list) {
        rows(c, box, c.selected);
        return;
    }
    if (c.kind == combo || c.kind == edit) {
        fill(renderer, box, c.enabled ? light : face);
        bevel(renderer, box, true);
        if (c.kind == combo) {
            SDL_Rect arrow{x + w - 17, y + 2, 15, h - 4};
            fill(renderer, arrow, face);
            bevel(renderer, arrow, opened == c.id);
            for (int j = 0; j < 4; ++j)
                fill(renderer, {arrow.x + 4 + j, y + h / 2 - 2 + j, 7 - j * 2, 1}, fg);
            SDL_Rect t{x + 3, y + 3, w - 21, h - 6};
            if (focus) fill(renderer, t, active);
            if (c.selected < c.items.size()) text(t, c.items[c.selected].text, focus ? light : fg);
        } else {
            const auto value = std::string_view(c.text);
            const auto [lo, hi] = std::minmax(c.caret, c.anchor);
            const auto clip = inset(box, 2);
            SDL_SetRenderClipRect(renderer, &clip);
            const auto pos = [&](std::size_t p) { return x + 3 - int(c.top) + width(value.substr(0, p)); };
            const auto span = [&](std::size_t a, std::size_t b, unsigned colour) {
                text({pos(a), y + 1, pos(b) - pos(a) + 1, h - 2}, value.substr(a, b - a), colour);
            };
            if (focus && lo != hi) {
                fill(renderer, {pos(lo), y + 2, pos(hi) - pos(lo), h - 4}, active);
                span(0, lo, fg);
                span(lo, hi, light);
                span(hi, value.size(), fg);
            } else {
                span(0, value.size(), fg);
                if (focus) fill(renderer, {pos(c.caret), y + 2, 1, h - 4}, ink);
            }
            SDL_SetRenderClipRect(renderer, nullptr);
        }
        return;
    }
    const auto title = caption(c.text);
    if (style == 7) {
        edge(renderer, {x, y + 6, w, h - 6}, shadow, light);
        edge(renderer, {x + 1, y + 7, w - 2, h - 8}, light, shadow);
        SDL_Rect heading{x + 8, y, width(title) + 6, row_height()};
        fill(renderer, heading, face);
        text(heading, title, fg, 1);
    } else if (style == 3 || style == 4) {
        SDL_Rect mark{x, y + (h - 11) / 2, 11, 11};
        fill(renderer, mark, c.enabled ? light : face);
        bevel(renderer, mark, true);
        if (c.checked) {
            colour(renderer, fg);
            for (int k = 0; k < 2; ++k) {
                SDL_RenderLine(renderer, x + 2, mark.y + 5 + k, x + 4, mark.y + 7 + k);
                SDL_RenderLine(renderer, x + 4, mark.y + 7 + k, x + 8, mark.y + 3 + k);
            }
        }
        text({x + 14, y, w - 14, h}, title, fg);
        if (focus) edge(renderer, {x + 12, y, width(title) + 4, h}, ink, ink);
    } else {
        fill(renderer, box, face);
        if (c.id == default_id) edge(renderer, box, ink, ink);
        bevel(renderer, c.id == default_id ? inset(box, 1) : box, c.id == pressed);
        text(box, title, fg, 1);
        if (focus) edge(renderer, inset(box, 4), shadow, shadow);
    }
}

void View::draw() {
    const auto [x,y,w,h] = frame;
    fill(renderer, frame, face);
    bevel(renderer, frame, false);
    fill(renderer, {x + 3, y + 3, w - 6, bar_height}, active);
    text({x + 7, y + 3, w - 14, bar_height}, title, light);
    if (sheet) {
        fill(renderer, {x + 8, y + h - 37, w - 16, 1}, shadow);
        fill(renderer, {x + 8, y + h - 36, w - 16, 1}, light);
    }
    for (auto& c : children) {
        if (c.kind == edit)
            c.top = c.id == focused ? std::max(0, width(std::string_view(c.text).substr(0, c.caret)) - c.box.w + 8) : 0;
        draw_control(c);
    }
    if (opened) {
        const auto& c = control(opened);
        rows(c, popup(c), highlighted);
    }
    dirty = false;
}

}  // namespace ww1::setup
