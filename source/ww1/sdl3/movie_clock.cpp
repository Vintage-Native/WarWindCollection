#include "movie_clock.hpp"

namespace ww1 {

MovieClock::Poll MovieClock::poll(bool active, std::uint32_t milliseconds) {
    if (!active) {
        inactive_ = true;
        // 0x412686 clears the Play latch on every inactive poll.
        playing_ = false;
        return source_ == Source::play_cursor ? Poll::stop_and_hold : Poll::hold;
    }
    if (!inactive_) return Poll::proceed;
    inactive_ = false;
    deadline_ = static_cast<float>(milliseconds);
    return Poll::recover_display;
}

MovieClock::Source MovieClock::source() const {
    if (first_ || (source_ == Source::play_cursor && !playing_)) return Source::immediate;
    return source_;
}

bool MovieClock::start_sound() {
    if (playing_ || source_ != Source::play_cursor) return false;
    playing_ = true;
    return true;
}

bool MovieClock::waiting(std::uint32_t sample) const {
    if (source() == Source::immediate) return false;
    // 0x4129fe loads the unsigned timer via a zero-extended qword. Keep
    // integer precision in the comparison even past 2^24 milliseconds.
    if (source() == Source::milliseconds) return static_cast<double>(sample) < deadline_;

    // 0x412a2d..0x412aa1 waits only inside the previous frame's interval.
    // A cursor already outside that interval can present immediately.
    const auto begin = position_ % capacity;
    const auto end = (begin + step) % capacity;
    if (begin < end) return begin <= sample && sample < end;
    return begin > end && (sample >= begin || sample < end);
}

void MovieClock::presented(std::uint32_t milliseconds) {
    // 0x412c4c seeds the byte position with -step, so the first post-flip
    // increment leaves it at zero. Subsequent additions wrap at 32 bits.
    if (first_) {
        deadline_ = static_cast<float>(milliseconds);
        first_ = false;
    } else if (source_ == Source::play_cursor) {
        position_ += step;
    }
    // 0x412366 stores avih.dwMicroSecPerFrame * 0.001 as a single.
    // 0x412c16 rounds again after every addition, including frame zero.
    deadline_ += static_cast<float>(66667 * 0.001);
}

}  // namespace ww1
