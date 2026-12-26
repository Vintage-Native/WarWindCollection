#pragma once

#include "core/dialog.hpp"

#include <SDL3/SDL.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ww1::setup {

// A host widget stores the ANSI text and item data visible to SendMessageA.
// IDs and the order of tab stops come from RT_DIALOG.
constexpr unsigned button = 0x80, edit = 0x81, label = 0x82, list = 0x83, combo = 0x85;
constexpr unsigned back = 0x3023, next = 0x3024, finish = 0x3025, cancel = 2;
constexpr unsigned none = 0xffffffff;

struct Item {
    std::string text;
    unsigned data;
};

struct Child {
    unsigned id, kind, style;
    SDL_Rect box;
    std::string text;
    bool enabled = true, checked = false, modified = false;
    unsigned limit = 0x7fff, selected = none, top = 0, rows = 0;
    std::size_t caret = 0, anchor = 0;
    std::vector<Item> items{};

    bool interactive() const;
    unsigned add(std::string_view value);
    unsigned select(unsigned index);
    void scroll_to(unsigned index);
    void replace(std::string_view value);
};

struct Command {
    unsigned id = 0, code = 0;
};

struct Font;

class View {
public:
    explicit View(SDL_Renderer* output);
    ~View();
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    void page(const DialogTemplate& layout, bool wizard, std::string_view caption);
    void buttons(unsigned mask);
    void set_image(std::span<const std::uint8_t> dib, std::span<const std::uint8_t> pixels);
    void restore_image();
    void remove_image();
    void focus(unsigned id);
    Child* find(unsigned id);
    Child& control(unsigned id);
    Command input(SDL_Event& event);
    void draw();

    std::string title;
    unsigned focused = 0;
    bool dirty = true;

private:
    SDL_Renderer* renderer;
    SDL_Window* window;
    Font* font;
    SDL_Texture* image = nullptr;
    std::vector<Uint32> image_pixels;
    SDL_Rect frame{};
    std::vector<Child> children;
    unsigned pressed = 0, opened = 0, highlighted = none, default_id = 0;
    bool sheet = false;
    int width(std::string_view text) const;
    int row_height() const;
    SDL_Rect popup(const Child& c) const;
    void text(SDL_Rect box, std::string_view value, unsigned colour, int alignment = 0, bool wrap = false);
    void rows(const Child& c, SDL_Rect box, unsigned index);
    void draw_control(const Child& c);
    void open_list(Child& child);
    void traverse(int direction);
    Command key(SDL_KeyboardEvent& event);
    Command mouse(int x, int y, bool down, unsigned clicks);
};

std::string utf8(std::string_view value);

}  // namespace ww1::setup
