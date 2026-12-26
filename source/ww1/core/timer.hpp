#pragma once

#include <string>

#include "core/notice.hpp"

namespace ww1 {

struct Wave {
    std::uint32_t format = 0, data = 0, size = 0;
};

bool wave_entry(Memory&, std::uint32_t entry, Wave&);

// DirectSound Lock returns two address/size pairs in the mapped game memory.
struct StreamLock {
    std::uint32_t first, first_size, second, second_size;
};

class TimerIO {
public:
    virtual ~TimerIO() = default;
    virtual void sleep_ms(std::uint32_t delay) = 0;
    virtual std::uint32_t play_cursor(std::uint32_t sound) = 0;
    virtual std::int32_t lock(std::uint32_t sound, std::uint32_t offset, std::uint32_t size,
                              StreamLock& spans, std::uint32_t flags) = 0;
    virtual void read_file(std::uint32_t file, std::uint32_t destination, std::uint32_t bytes) = 0;
    virtual void unlock(std::uint32_t sound, const StreamLock& spans) = 0;
    virtual void post(std::uint32_t window, std::uint32_t message, std::uint32_t wparam, std::uint32_t lparam) = 0;
};

class StreamIO : public TimerIO {
public:
    virtual std::int32_t create(std::uint32_t device, std::uint32_t descriptor, std::uint32_t output,
                                std::uint32_t outer) = 0;
    virtual void stop(std::uint32_t sound) = 0;
    virtual void release(std::uint32_t sound) = 0;
    virtual void seek(std::uint32_t file, std::uint32_t offset) = 0;
    virtual std::int32_t volume(std::uint32_t sound, std::int32_t value) = 0;
    virtual std::uint32_t status(std::uint32_t sound) = 0;
    virtual std::int32_t play(std::uint32_t sound, std::uint32_t reserved, std::uint32_t priority,
                              std::uint32_t flags) = 0;
};

// 0x41165c, EAX archive resource id (zero stops), EDX signed volume.
Passage start_stream(Memory&, StreamIO&, std::uint32_t id, std::int32_t volume);

class MidiIO {
public:
    virtual ~MidiIO() = default;
    virtual std::string data_directory() = 0;
    virtual std::uint32_t send(const std::string& command, std::uint32_t window) = 0;
};

// 0x47c854, EAX track index or -1 to stop.
Passage mission_music(Memory&, StreamIO*, MidiIO*, std::uint32_t track);

// 0x47c8d4, EAX faction or -1, plain RET. No MIDI fallback.
Passage leader_music(Memory&, StreamIO*, std::uint32_t faction);

// 0x414eec for digital stream completion and MM_MCINOTIFY.
Passage music_message(Memory&, StreamIO*, MidiIO*, const NoticeMessage& handler,
                      std::uint32_t message, std::uint32_t wparam, std::uint32_t lparam);

// 0x410990, also called outside the 20 ms loop. EAX requested byte count.
Passage refill_stream(Memory&, TimerIO&, std::uint32_t bytes);

// The music part of the timer, shared by the host clock and the full timer.
Passage tick_stream(Memory&, TimerIO&);

// One iteration of the 0x410b00 thread, starting at Sleep and ending before the next Sleep.
Passage timer_iteration(Memory&, TimerIO&, const Resources&, const NoticeMessage&, NoticeScreen*);

}  // namespace ww1
