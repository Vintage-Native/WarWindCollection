#include "movie_audio.hpp"

#include <algorithm>

namespace ww1 {

MovieAudio::~MovieAudio() {
    if (stream_) SDL_DestroyAudioStream(stream_);
}

bool MovieAudio::open(std::span<Uint8> capture) {
    if (stream_) return false;
    capture_ = capture;
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 1, 22050};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, this);
    return stream_ != nullptr;
}

bool MovieAudio::write(std::span<const Uint8> pcm) {
    if (!stream_ || pcm.size() > ring_.size() || pcm.size() % 2 || !SDL_LockAudioStream(stream_)) return false;
    // 0x412756..0x412800 copies both Lock spans, then wraps the offset.
    const auto first = std::min(pcm.size(), ring_.size() - write_);
    std::copy_n(pcm.begin(), first, ring_.begin() + write_);
    std::copy(pcm.begin() + first, pcm.end(), ring_.begin());
    write_ = (write_ + pcm.size()) % ring_.size();
    return SDL_UnlockAudioStream(stream_);
}

void SDLCALL MovieAudio::feed(void* context, SDL_AudioStream* stream, int additional, int) {
    auto& audio = *static_cast<MovieAudio*>(context);
    if (additional <= 0 || audio.failed_) return;
    auto remaining = (static_cast<std::size_t>(additional) + 1) & ~std::size_t{1};
    while (remaining) {
        const auto count = std::min(remaining, audio.ring_.size() - audio.read_);
        const auto* data = audio.ring_.data() + audio.read_;
        if (!SDL_PutAudioStreamData(stream, data, static_cast<int>(count))) {
            audio.failed_ = true;
            return;
        }
        const auto captured = std::min(count, audio.capture_.size());
        if (captured) {
            std::copy_n(data, captured, audio.capture_.begin());
            audio.capture_ = audio.capture_.subspan(captured);
        }
        audio.read_ = (audio.read_ + count) % audio.ring_.size();
        remaining -= count;
    }
}

bool MovieAudio::play() {
    return stream_ && SDL_ResumeAudioStreamDevice(stream_);
}

bool MovieAudio::stop() {
    return stream_ && SDL_PauseAudioStreamDevice(stream_);
}

std::optional<Uint32> MovieAudio::cursor() const {
    if (!stream_ || !SDL_LockAudioStream(stream_)) return std::nullopt;
    // Input bytes consumed by SDL exclude any still queued for conversion.
    // Hardware output latency is outside this measurement.
    const int queued = SDL_GetAudioStreamQueued(stream_);
    const auto position = read_;
    const bool valid = !failed_ && queued >= 0;
    if (!SDL_UnlockAudioStream(stream_) || !valid) return std::nullopt;
    return static_cast<Uint32>((position + ring_.size() - queued % ring_.size()) % ring_.size());
}

}  // namespace ww1
