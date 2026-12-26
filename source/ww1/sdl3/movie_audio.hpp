#pragma once

#include <SDL3/SDL_audio.h>

#include <array>
#include <optional>
#include <span>

namespace ww1 {

// DirectSound secondary buffer used by 0x411d38. The SDL stream lock
// serializes Lock/Unlock writes and the device's playback callback.
class MovieAudio {
public:
    MovieAudio() = default;
    MovieAudio(const MovieAudio&) = delete;
    MovieAudio& operator=(const MovieAudio&) = delete;
    ~MovieAudio();

    // Optional caller-owned capture of PCM sent to SDL, valid until destruction.
    bool open(std::span<Uint8> capture = {});
    bool write(std::span<const Uint8> pcm);
    bool play();
    bool stop();
    std::optional<Uint32> cursor() const;

private:
    static void SDLCALL feed(void* context, SDL_AudioStream* stream, int additional, int total);
    SDL_AudioStream* stream_ = nullptr;
    std::array<Uint8, 88200> ring_{};
    std::span<Uint8> capture_;
    std::size_t write_ = 0, read_ = 0;
    bool failed_ = false;
};

}  // namespace ww1
