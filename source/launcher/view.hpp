#pragma once
#include "artwork.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <tuple>
#include <string>
#include <string_view>

namespace launcher {

inline constexpr int play = 3, locate = 4;
struct Menu {
    int selection = 0, focus = 0, hover = -1;
    std::array<std::filesystem::path, 2> installations{};
    std::string message;
    int game() const { return selection == 0 ? 0 : 1; }
    bool ready() const { return !installations[game()].empty(); }
    void select(int index) {
        selection = focus = index;
        message.clear();
    }
};

int hit(const Menu& menu, float x, float y);
using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

class View {
public:
    explicit View(SDL_Renderer* renderer);
    void render(const Menu& menu, const std::filesystem::path& screenshot = {});

private:
    void text(std::string_view label, int size, float x, float y, SDL_Color color,
              bool bold = false, float align = 0.f);
    void color(SDL_Color color) const;
    void frame(const SDL_FRect& rect, SDL_Color color, bool fill) const;
    void line(float x1, float y1, float x2, float y2, SDL_Color color) const;
    void triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_Color color) const;
    SDL_Renderer* renderer_;
    std::string font_;
    std::map<std::tuple<std::string, int, bool>, Texture> labels_;
    Texture sky_{nullptr, SDL_DestroyTexture};
};

}  // namespace launcher
