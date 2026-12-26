#include "view.hpp"
#include <SDL3_ttf/SDL_ttf.h>

#include <stdexcept>

namespace launcher {
namespace {

constexpr SDL_Color gold{244, 196, 120, 255}, cream{244, 239, 226, 255};
constexpr SDL_Color pale{186, 201, 209, 255}, slate{130, 154, 172, 255}, ink{19, 26, 34, 255};
constexpr SDL_Color cyan{122, 218, 214, 255};
constexpr SDL_FRect buttons[] {
    {64, 194, 382, 68}, {64, 272, 382, 68}, {64, 350, 382, 68},
    {64, 453, 209, 55}, {285, 453, 161, 55}
};

std::string font_path() {
    namespace fs = std::filesystem;
    const char* path = SDL_GetBasePath();
    const fs::path base = path ? path : ".";
    for (const auto& dir : {base / "fonts", base / "../Resources/fonts", fs::path("assets/fonts")}) {
        const auto font = dir / "Exo2[wght].ttf";
        if (fs::is_regular_file(font)) return font.string();
    }
    throw std::runtime_error("The War Wind launcher needs fonts/Exo2[wght].ttf.");
}

}  // namespace

int hit(const Menu& m, float x, float y) {
    const SDL_FPoint p{x, y};
    if (!m.ready() && y >= buttons[play].y && y < buttons[play].y + buttons[play].h &&
        x >= buttons[play].x && x < buttons[locate].x + buttons[locate].w) return play;
    for (int i = 0; i <= locate; ++i)
        if (SDL_PointInRectFloat(&p, &buttons[i])) return i;
    return -1;
}

View::View(SDL_Renderer* renderer) : renderer_(renderer), font_(font_path()) {
    Surface sky(draw_sky(), SDL_DestroySurface);
    if (sky) sky_.reset(SDL_CreateTextureFromSurface(renderer_, sky.get()));
    if (!sky_ || !SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND))
        throw std::runtime_error(SDL_GetError());
}

void View::color(SDL_Color c) const {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
}

void View::frame(const SDL_FRect& r, SDL_Color c, bool fill) const {
    color(c);
    if (fill) SDL_RenderFillRect(renderer_, &r);
    else SDL_RenderRect(renderer_, &r);
}

void View::line(float x1, float y1, float x2, float y2, SDL_Color c) const {
    color(c);
    SDL_RenderLine(renderer_, x1, y1, x2, y2);
}

void View::triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_Color col) const {
    const SDL_FColor fc{col.r / 255.f, col.g / 255.f, col.b / 255.f, col.a / 255.f};
    const SDL_Vertex verts[] {{a, fc, {}}, {b, fc, {}}, {c, fc, {}}};
    SDL_RenderGeometry(renderer_, nullptr, verts, 3, nullptr, 0);
}

// Rasterize at twice the logical size to keep the labels sharp on Retina.
void View::text(std::string_view label, int size, float x, float y, SDL_Color c, bool bold, float align) {
    auto key = std::make_tuple(std::string(label), size, bold);
    auto found = labels_.find(key);
    if (found == labels_.end()) {
        std::unique_ptr<TTF_Font, decltype(&TTF_CloseFont)> font(
            TTF_OpenFont(font_.c_str(), size * 2.f), TTF_CloseFont);
        if (!font) throw std::runtime_error(SDL_GetError());
        if (bold) TTF_SetFontStyle(font.get(), TTF_STYLE_BOLD);
        Surface surface(TTF_RenderText_Blended(font.get(), label.data(), label.size(),
                                               SDL_Color{255, 255, 255, 255}), SDL_DestroySurface);
        if (!surface) throw std::runtime_error(SDL_GetError());
        Texture texture(SDL_CreateTextureFromSurface(renderer_, surface.get()), SDL_DestroyTexture);
        if (!texture) throw std::runtime_error(SDL_GetError());
        found = labels_.emplace(std::move(key), std::move(texture)).first;
    }
    auto* texture = found->second.get();
    const float w = texture->w * .5f, h = texture->h * .5f;
    const SDL_FRect dest{x - w * align, y - h * .5f, w, h};
    SDL_SetTextureColorMod(texture, c.r, c.g, c.b);
    if (!SDL_RenderTexture(renderer_, texture, nullptr, &dest))
        throw std::runtime_error(SDL_GetError());
}

void View::render(const Menu& m, const std::filesystem::path& screenshot) {
    color(ink);
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, sky_.get(), nullptr, nullptr);

    // Wind pennants above the title.
    for (int i = 0; i < 3; ++i) {
        const float y = 57 + i * 7, x = 65 + i * 3;
        triangle({x, y}, {x + 33 - i * 6, y}, {x + 5, y + 5}, gold);
    }
    text("C O L L E C T I O N", 14, 113, 66, gold, true);
    text("WAR WIND", 58, 62, 119, cream, true);

    for (int i = 0; i < 3; ++i) {
        const auto& r = buttons[i];
        const float cy = r.y + r.h / 2;
        const bool selected = i == m.selection, hover = i == m.hover;
        frame(r, selected ? SDL_Color{55, 48, 38, 196} : hover ? SDL_Color{43, 61, 74, 224}
                                                              : SDL_Color{19, 32, 44, 224}, true);
        frame(r, selected ? gold : hover ? slate : SDL_Color{58, 77, 88, 220}, false);
        if (selected) frame({r.x, r.y, 4, r.h}, gold, true);
        const SDL_Color accent = selected ? gold : slate;
        text(i == 0 ? "01" : i == 1 ? "02" : "03", 14, 97, cy, accent, true, .5f);
        line(125, cy - 11, 125, cy + 11, {132, 145, 153, 98});
        text(i == 0 ? "War Wind" : "War Wind II", 23, 146, cy, selected ? cream : pale, selected);
        text(i == 2 ? "ENHANCED" : "CLASSIC", 13, 424, cy, i == 2 ? cyan : accent, true, 1);
    }

    auto start = buttons[play];
    if (!m.ready()) start.w = buttons[locate].x + buttons[locate].w - start.x;
    frame(start, m.hover == play ? SDL_Color{255, 220, 160, 255} : gold, true);
    if (m.ready()) {
        triangle({130, 472}, {130, 489}, {144, 480.5f}, ink);
        text("PLAY", 18, 182, 481, ink, true, .5f);
        if (m.hover == locate) frame(buttons[locate], {60, 80, 100, 150}, true);
        frame(buttons[locate], m.hover == locate ? cream : slate, false);
        frame({305, 475, 18, 13}, pale, false);
        line(305, 474, 305, 472, pale);
        line(305, 472, 311, 472, pale);
        line(311, 472, 314, 475, pale);
        text("Game folder", 16, 334, 480, pale);
    } else {
        text("LOCATE GAME", 16, start.x + start.w / 2, 481, ink, true, .5f);
    }
    if (m.focus == play || m.focus == locate) {
        const auto& r = m.focus == play ? start : buttons[locate];
        frame({r.x - 4, r.y - 4, r.w + 8, r.h + 8}, cream, false);
    }

    if (!m.message.empty()) text(m.message, 15, 64, 539, gold);
    else if (!m.ready()) text("Select the folder containing the original game.", 15, 64, 539, pale);
    else text("1 – 3   Select game      Enter   Play      Esc   Quit", 14, 64, 551, slate);

    if (!screenshot.empty()) {
        Surface image(SDL_RenderReadPixels(renderer_, nullptr), SDL_DestroySurface);
        if (!image || !SDL_SavePNG(image.get(), screenshot.string().c_str()))
            throw std::runtime_error(SDL_GetError());
    }
    if (!SDL_RenderPresent(renderer_)) throw std::runtime_error(SDL_GetError());
}

}  // namespace launcher
