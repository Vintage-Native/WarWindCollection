#include "sdl3/app_frontend.hpp"
#include "sdl3/enhanced/enhanced_controls.hpp"
#include "sdl3/enhanced/enhanced_game_text.hpp"
#include "sdl3/enhanced/enhanced_i18n.hpp"
#include "sdl3/enhanced/enhanced_text.hpp"
#include "sdl3/enhanced/enhanced_view.hpp"

#include <algorithm>
#include <stdexcept>

namespace ww2 {
namespace {

class EnhancedApp final : public AppFrontend {
    WarWindEngine& engine;
    SDL_Renderer* renderer;
    EnhancedText text{renderer};
    EnhancedGameText game_text;  // the game's own screens in the language in use  // installs the text capture for this frontend's lifetime
    EnhancedView view;
    EnhancedControls controls;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> pointer_texture{nullptr, SDL_DestroyTexture};
    std::vector<uint8_t> pointer_rgba;
    std::optional<SDL_MouseButtonEvent> cinematic_dismissal;

    bool consume_cinematic_release(const SDL_MouseButtonEvent& button) {
        if (!cinematic_dismissal || button.windowID != cinematic_dismissal->windowID ||
            button.which != cinematic_dismissal->which || button.button != cinematic_dismissal->button) return false;
        // A fresh press also clears a stale dismissal after a lost release.
        cinematic_dismissal.reset();
        return button.type == SDL_EVENT_MOUSE_BUTTON_UP;
    }

    void set_texture_width(int width) {
        texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
                                        width, view.canvas.height));
        if (!texture) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
        pointer_texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
                                                width, view.canvas.height));
        if (!pointer_texture) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureScaleMode(pointer_texture.get(), SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(pointer_texture.get(), SDL_BLENDMODE_BLEND);
        SDL_SetRenderLogicalPresentation(renderer, width, view.canvas.height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    }

    // Uploads the pointer layer; false when it is empty.
    bool present_pointer(const Palette& palette) {
        const auto& px = view.pointer.pixels;
        if (std::all_of(px.begin(), px.end(), [](uint8_t v) { return v == 0; })) return false;
        pointer_rgba.resize(px.size() * 4);
        for (size_t i = 0; i < px.size(); ++i) {
            const size_t c = px[i] * 3u;
            pointer_rgba[i * 4] = palette.rgb[c];
            pointer_rgba[i * 4 + 1] = palette.rgb[c + 1];
            pointer_rgba[i * 4 + 2] = palette.rgb[c + 2];
            pointer_rgba[i * 4 + 3] = px[i] ? 255 : 0;
        }
        SDL_UpdateTexture(pointer_texture.get(), nullptr, pointer_rgba.data(), view.pointer.width * 4);
        return true;
    }

public:
    EnhancedApp(WarWindEngine& engine, SDL_Renderer* renderer)
        : engine(engine), renderer(renderer), controls(engine, true, view.canvas.width, true) {
        enhanced_i18n::load(engine.data_dir);
        set_texture_width(view.canvas.width);
    }

    void present(std::vector<uint8_t>& rgba) override {
        view.render(engine, controls.ui_state());
        // The frame without its bitmap glyphs; they are drawn from the TTF below.
        text.prepare(view.canvas, engine.active_palette()).convert_to_rgba(engine.active_palette(), rgba);
        SDL_SetRenderLogicalPresentation(renderer, view.canvas.width, view.canvas.height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        SDL_UpdateTexture(texture.get(), nullptr, rgba.data(), view.canvas.width * 4);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture.get(), nullptr, nullptr);
        text.draw(view.canvas.width, view.canvas.height);
        // The pointer above the text (it is also in the frame, under the text).
        if (text.active() && present_pointer(engine.active_palette()))
            SDL_RenderTexture(renderer, pointer_texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    std::optional<bool> handle_event(const SDL_Event& event) override {
        switch (event.type) {
        case SDL_EVENT_WINDOW_RESIZED:
            if (event.window.data2 > 0) {
                const auto height = view.canvas.height;
                const int width = static_cast<int>(std::clamp(
                    (static_cast<int64_t>(event.window.data1) * height + event.window.data2 / 2) / event.window.data2,
                    int64_t{640}, int64_t{1920}));
                if (width != view.canvas.width) {
                    set_texture_width(width);
                    view.canvas = Canvas8(width, height);
                    controls.set_width(width);
                }
            }
            return true;
        case SDL_EVENT_MOUSE_MOTION:
            engine.mouse_inside_window = true;
            controls.mouse_move(static_cast<int32_t>(event.motion.x), static_cast<int32_t>(event.motion.y));
            return true;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (consume_cinematic_release(event.button)) return true;
            const auto x = static_cast<int32_t>(event.button.x);
            const auto y = static_cast<int32_t>(event.button.y);
            const bool right = event.button.button == SDL_BUTTON_RIGHT;
            return event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
                ? controls.mouse_down(x, y, right) : controls.mouse_up(x, y, right);
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            float notches = event.wheel.y;
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) notches = -notches;
            if (controls.wheel(static_cast<int32_t>(event.wheel.mouse_x), static_cast<int32_t>(event.wheel.mouse_y), notches))
                return true;
            return std::nullopt;
        }
        case SDL_EVENT_KEY_DOWN: {
            auto key = event.key.key;
            if (event.key.scancode == SDL_SCANCODE_KP_7) key = SDLK_KP_7;
            if (event.key.scancode == SDL_SCANCODE_KP_8) key = SDLK_KP_8;
            if (event.key.repeat && (key == SDLK_A || key == SDLK_F10 || key == SDLK_KP_7 || key == SDLK_KP_8 ||
                                    (key >= SDLK_0 && key <= SDLK_9))) return true;
            return controls.key(key, event.key.mod);
        }
        default:
            return std::nullopt;
        }
    }

    void cinematic_mouse(const SDL_MouseButtonEvent& button, bool dismissed) override {
        if (dismissed) cinematic_dismissal = button;
        else consume_cinematic_release(button);
    }

    void idle() override {
        controls.minimap_drag();
        controls.options_idle();
    }
    void step() override { controls.step(); }
};

std::unique_ptr<AppFrontend> make_enhanced_app(WarWindEngine& engine, SDL_Renderer* renderer) {
    return std::make_unique<EnhancedApp>(engine, renderer);
}

} // namespace

FrontendConfig select_frontend(int argc, char* const* argv) {
    enhanced_i18n::select_language(argc, argv);
    if (std::filesystem::path(argv[0]).filename() == "WarWindII-Enhanced")
        return {"War Wind II - Enhanced", 1280, 720, make_enhanced_app};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--enhanced") return {"War Wind II - Enhanced", 1280, 720, make_enhanced_app};
        if (arg == "--smoke-frames" || arg == "--level" || arg == "--frames") ++i;
    }
    return {};
}

} // namespace ww2
