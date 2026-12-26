#pragma once

// Enhanced: the game's text in the language in use, for the game's own
// screens and dialogs (GameTextSource, sdl3/engine.hpp). While alive it is
// the installed source; RES.000 entries with a translation are handed to the
// game's layout code as code page 1252 or as stand-ins
// (core/enhanced/stand_in.hpp), which EnhancedText draws as the translation.

#include "core/enhanced/stand_in.hpp"
#include "sdl3/engine.hpp"

namespace ww2 {

class EnhancedGameText final : public GameTextSource {
public:
    EnhancedGameText() : previous_(g_game_text) { g_game_text = this; }
    ~EnhancedGameText() override {
        if (g_game_text == this) g_game_text = previous_;
    }
    EnhancedGameText(const EnhancedGameText&) = delete;
    EnhancedGameText& operator=(const EnhancedGameText&) = delete;

    void entry(int32_t id, std::string& text) override {
        if (auto shown = enhanced::game_text_for_layout(static_cast<uint32_t>(id), text)) text = std::move(*shown);
    }
    void entry(int32_t id, std::vector<uint8_t>& text) override {
        const std::string_view original(reinterpret_cast<const char*>(text.data()), text.size());
        if (auto shown = enhanced::game_text_for_layout(static_cast<uint32_t>(id), original))
            text.assign(shown->begin(), shown->end());
    }

private:
    GameTextSource* previous_;
};

}  // namespace ww2
