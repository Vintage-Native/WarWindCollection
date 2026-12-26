#pragma once

#include <SDL3/SDL.h>
#include <memory>

namespace ww1 {

using StreamingTexture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

inline StreamingTexture streaming_texture(SDL_Renderer* renderer, SDL_PixelFormat format,
                                          int width, int height) {
    StreamingTexture texture(SDL_CreateTexture(renderer, format, SDL_TEXTUREACCESS_STREAMING, width, height),
                             SDL_DestroyTexture);
    if (texture && !SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST)) texture.reset();
    return texture;
}

}  // namespace ww1
