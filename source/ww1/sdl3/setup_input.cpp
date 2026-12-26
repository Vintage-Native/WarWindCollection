#include "setup_view.hpp"

#include "core/passability.hpp"

#include <algorithm>

namespace ww1::setup {
namespace {
constexpr Uint32 high_chars[]{
    0x20ac,0x81,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,0x2c6,0x2030,0x160,0x2039,0x152,0x8d,0x17d,0x8f,
    0x90,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x2dc,0x2122,0x161,0x203a,0x153,0x9d,0x17e,0x178
};

std::string ansi(const char* data) {
    std::string result;
    if (!data) return result;
    while (const auto cp = SDL_StepUTF8(&data, nullptr)) {
        if (cp < 32) continue;
        if (cp < 128 || (cp >= 160 && cp < 256)) result += static_cast<char>(cp);
        else {
            const auto pos = std::ranges::find(high_chars, cp);
            result += pos == std::end(high_chars) ? '?' : static_cast<char>(128 + (pos - high_chars));
        }
    }
    return result;
}

bool inside(SDL_Rect r, int x, int y) {
    const SDL_Point p{x, y};
    return SDL_PointInRect(&p, &r);
}

unsigned advance(unsigned at, std::size_t n, int step) {
    if (!n) return none;
    if (at == none) return 0;
    return std::clamp(static_cast<int>(at) + step, 0, static_cast<int>(n) - 1);
}
}  // namespace

std::string utf8(std::string_view value) {
    std::string result;
    for (unsigned char ch : value) {
        char bytes[4];
        const auto cp = ch >= 128 && ch < 160 ? high_chars[ch - 128] : ch;
        result.append(bytes, SDL_UCS4ToUTF8(cp, bytes));
    }
    return result;
}

bool Child::interactive() const {
    return enabled && kind != label && !(kind == button && (style & 15) == 7);
}

unsigned Child::add(std::string_view value) {
    const bool sorted = (kind == list && (style & 2)) || (kind == combo && (style & 0x100));
    Item item{std::string(value), 0};
    auto where = items.end();
    if (sorted)
        where = std::upper_bound(items.begin(), items.end(), item, [](const auto& a, const auto& b) {
            return SDL_strcasecmp(a.text.c_str(), b.text.c_str()) < 0;
        });
    const auto index = static_cast<unsigned>(where - items.begin());
    items.insert(where, std::move(item));
    if (selected != none && selected >= index) ++selected;
    return index;
}

void Child::scroll_to(unsigned index) {
    if (index == none) return;
    if (index < top) top = index;
    if (index >= top + rows) top = index - rows + 1;
}

unsigned Child::select(unsigned index) {
    selected = index < items.size() ? index : none;
    scroll_to(selected);
    return selected;
}

void Child::replace(std::string_view value) {
    const auto [lo, hi] = std::minmax(caret, anchor);
    const auto free = limit - std::min<std::size_t>(limit, text.size() - (hi - lo));
    const auto part = value.substr(0, free);
    if (lo == hi && part.empty()) return;
    const auto start = lo;
    text.replace(start, hi - start, part);
    caret = anchor = start + part.size();
    modified = true;
}

Child* View::find(unsigned id) {
    const auto it = std::ranges::find(children, id, &Child::id);
    return it == children.end() ? nullptr : &*it;
}

Child& View::control(unsigned id) {
    if (auto* child = find(id)) return *child;
    throw Unmapped{0x4884c0};
}

void View::focus(unsigned id) {
    auto* child = find(id);
    if (id && (!child || !child->interactive())) return;
    if (focused == id) return;
    if (child && child->kind == edit) {
        child->anchor = 0;
        child->caret = child->text.size();
        SDL_SetTextInputArea(window, &child->box, 0);
        SDL_StartTextInput(window);
    } else SDL_StopTextInput(window);
    focused = id;
    dirty = true;
}

void View::traverse(int direction) {
    if (children.empty()) return;
    int index = int(std::ranges::find(children, focused, &Child::id) - children.begin());
    const auto count = static_cast<int>(children.size());
    if (index == count && direction > 0) index = -1;
    for (int i = 0; i < count; ++i) {
        index = (index + direction + count) % count;
        auto& c = children[index];
        if (c.interactive() && (c.style & 0x10000)) {
            focus(c.id);
            return;
        }
    }
}

SDL_Rect View::popup(const Child& c) const {
    const auto shown = std::min(static_cast<unsigned>(c.items.size()), c.rows);
    const int height = int(shown) * row_height() + 2;
    int y = c.box.y + c.box.h;
    if (y + height > 480) y = c.box.y - height;
    return {c.box.x, y, c.box.w, height};
}

void View::open_list(Child& c) {
    opened = c.id;
    highlighted = c.selected;
    c.scroll_to(highlighted);
}

Command View::key(SDL_KeyboardEvent& event) {
    const auto k = event.key;
    const bool enter = k == SDLK_RETURN || k == SDLK_KP_ENTER;
    const bool shift = event.mod & SDL_KMOD_SHIFT;
    auto* child = find(focused);
    if (opened && (k == SDLK_ESCAPE || enter || k == SDLK_F4 || k == SDLK_TAB)) {
        auto& c = control(opened);
        opened = 0;
        if (k == SDLK_ESCAPE) return {};
        if (k == SDLK_TAB) traverse(shift ? -1 : 1);
        if (highlighted != none && c.selected != highlighted) {
            c.select(highlighted);
            return {c.id, 1};
        }
        return {};
    }
    if (k == SDLK_ESCAPE) return {cancel};
    if (k == SDLK_TAB) {
        traverse(shift ? -1 : 1);
        return {};
    }
    if (enter || (k == SDLK_SPACE && child && child->kind == button)) {
        if (child && child->kind == button && child->enabled) {
            if ((child->style & 15) == 3) child->checked = !child->checked;
            return {child->id};
        }
        return {default_id};
    }
    if (!child || !child->enabled) return {};
    auto& c = *child;
    if (c.kind == edit) {
        const bool ctrl = event.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI);
        const auto end = c.text.size();
        if (ctrl && k == SDLK_A) {
            c.anchor = 0;
            c.caret = end;
        } else if (ctrl && k == SDLK_V) {
            char* clip = SDL_GetClipboardText();
            c.replace(ansi(clip));
            SDL_free(clip);
        } else if (ctrl && (k == SDLK_C || k == SDLK_X) && c.caret != c.anchor) {
            const auto [a, b] = std::minmax(c.caret, c.anchor);
            SDL_SetClipboardText(utf8(c.text.substr(a, b - a)).c_str());
            if (k == SDLK_X) c.replace("");
        } else if (k == SDLK_BACKSPACE || k == SDLK_DELETE) {
            if (c.caret == c.anchor) {
                if (k == SDLK_BACKSPACE && c.anchor > 0) --c.anchor;
                if (k == SDLK_DELETE && c.anchor < end) ++c.anchor;
            }
            c.replace("");
        } else {
            if (k == SDLK_HOME) c.caret = 0;
            else if (k == SDLK_END) c.caret = end;
            else if (k == SDLK_LEFT && c.caret > 0) --c.caret;
            else if (k == SDLK_RIGHT && c.caret < end) ++c.caret;
            else return {};
            if (!shift) c.anchor = c.caret;
        }
    } else if (c.kind == combo || c.kind == list) {
        if (!opened && c.kind == combo && (k == SDLK_SPACE || k == SDLK_F4 ||
            (k == SDLK_DOWN && (event.mod & SDL_KMOD_ALT)))) {
            open_list(c);
            return {};
        }
        const auto index = opened ? highlighted : c.selected;
        unsigned row;
        if (k == SDLK_HOME) row = 0;
        else if (k == SDLK_END) row = c.items.empty() ? none : unsigned(c.items.size() - 1);
        else if (k == SDLK_UP || k == SDLK_LEFT) row = advance(index, c.items.size(), -1);
        else if (k == SDLK_DOWN || k == SDLK_RIGHT) row = advance(index, c.items.size(), 1);
        else if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN)
            row = advance(index, c.items.size(), (k == SDLK_PAGEUP ? -1 : 1) * int(c.rows));
        else return {};
        if (opened) c.scroll_to(highlighted = row);
        else if (row != none && row != c.selected) {
            c.select(row);
            return {c.id, 1};
        }
    }
    return {};
}

Command View::mouse(int x, int y, bool down, unsigned clicks) {
    if (opened) {
        auto& c = control(opened);
        const auto r = popup(c);
        if (inside(r, x, y)) {
            if (x >= r.x + r.w - 14 && c.items.size() > c.rows) {
                const int travel = std::max(1, r.h - 2 - std::max(10, (r.h - 2) * int(c.rows) / int(c.items.size())));
                const int range = int(c.items.size() - c.rows);
                c.top = std::clamp((y - r.y - (r.h - travel) / 2) * range / travel, 0, range);
                return {};
            }
            const auto index = c.top + unsigned((y - r.y - 1) / row_height());
            if (index < c.items.size() && !down) {
                opened = 0;
                c.select(index);
                return {c.id, 1};
            }
        } else if (down) opened = 0;
        return {};
    }
    const auto previous = pressed;
    pressed = 0;
    for (auto& c : children) {
        if (!c.interactive() || !inside(c.box, x, y)) continue;
        if (down) {
            focus(c.id);
            if (c.kind == combo) open_list(c);
            else if (c.kind == edit) {
                std::size_t pos = 0;
                const int px = x - c.box.x - 3 + int(c.top);
                while (pos < c.text.size() && width(std::string_view(c.text).substr(0, pos + 1)) < px) ++pos;
                c.caret = c.anchor = pos;
                if (clicks > 1) { c.anchor = 0; c.caret = c.text.size(); }
            } else if (c.kind == list) {
                const auto index = c.top + unsigned((y - c.box.y) / row_height());
                if (index < c.items.size()) {
                    c.select(index);
                    return {c.id, clicks > 1 ? 2u : 1u};
                }
            } else pressed = c.id;
        } else if (previous == c.id && c.kind == button) {
            if ((c.style & 15) == 3) c.checked = !c.checked;
            return {c.id};
        }
        break;
    }
    return {};
}

Command View::input(SDL_Event& event) {
    dirty = true;
    switch (event.type) {
    case SDL_EVENT_TEXT_INPUT:
        if (auto* c = find(focused); c && c->enabled && c->kind == edit) c->replace(ansi(event.text.text));
        break;
    case SDL_EVENT_KEY_DOWN: return key(event.key);
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT && SDL_ConvertEventToRenderCoordinates(renderer, &event))
            return mouse(int(event.button.x), int(event.button.y), event.type == SDL_EVENT_MOUSE_BUTTON_DOWN,
                         event.button.clicks);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (opened && SDL_ConvertEventToRenderCoordinates(renderer, &event)) {
            auto& c = control(opened);
            const auto r = popup(c);
            const int y = int(event.motion.y);
            if (inside(r, int(event.motion.x), y) &&
                (c.items.size() <= c.rows || int(event.motion.x) < r.x + r.w - 14)) {
                const auto index = c.top + unsigned((y - r.y - 1) / row_height());
                if (index < c.items.size()) highlighted = index;
            }
        } else dirty = false;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (opened) {
            auto& c = control(opened);
            const int step = int(event.wheel.y * (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? 1 : -1));
            const int limit = std::max(0, int(c.items.size()) - int(c.rows));
            c.top = std::clamp(int(c.top) + step, 0, limit);
        }
        break;
    case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_RESIZED: break;
    default: dirty = false;
    }
    return {};
}

}  // namespace ww1::setup
