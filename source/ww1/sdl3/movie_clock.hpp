#pragma once

#include <cstdint>

namespace ww1 {

// WW.EXE 0x411d38, installed 15 fps movies with 22050 Hz mono S16 PCM.
// Sample the requested clock before dispatching captions, then call
// presented after the flip. Each unsuccessful poll yields via Sleep(0).
class MovieClock {
public:
    enum class Source { immediate, milliseconds, play_cursor };

    enum class Poll { proceed, hold, stop_and_hold, recover_display };

    explicit MovieClock(bool sound, std::uint32_t flags = 0)
        : source_(flags & 0x400 ? Source::immediate : sound ? Source::play_cursor : Source::milliseconds) {}

    // Poll after processing a window message. Both hold results require
    // another poll on the same AVI record. On recovery check the primary
    // surface, restore if lost and reapply the movie palette before decoding.
    Poll poll(bool active, std::uint32_t milliseconds);
    Source source() const;
    // Call after the wait, before dispatching the caption (0x412aac).
    bool start_sound();
    bool waiting(std::uint32_t sample) const;
    void presented(std::uint32_t milliseconds);

    float deadline() const { return deadline_; }
    std::uint32_t audio_position() const { return position_; }

private:
    static constexpr std::uint32_t step = 44100 / 15;
    static constexpr std::uint32_t capacity = 44100 * 2;
    Source source_;
    bool first_ = true;
    bool inactive_ = false;
    bool playing_ = false;
    float deadline_ = 0;
    std::uint32_t position_ = 0;
};

}  // namespace ww1
