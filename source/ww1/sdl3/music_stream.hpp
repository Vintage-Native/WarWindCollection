#pragma once

#include "core/timer.hpp"
#include "midi.hpp"
#include <SDL3/SDL.h>

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <span>
#include <vector>

namespace ww1 {

// The archive and mapped staging storage must outlive the game memory using them.
// Only the SDL callback accesses playback concurrently with the game thread.
class MusicStream final : public StreamIO {
public:
    MusicStream(Memory&, std::span<const Uint8> archive);
    MusicStream(const MusicStream&) = delete;
    MusicStream& operator=(const MusicStream&) = delete;
    ~MusicStream();
    void capture(std::span<Uint8> bytes);
    bool captured();
    Uint32 event_type() const { return event_; }
    Passage poll();
    std::span<const Uint8> staging() const { return staging_; }

    void sleep_ms(Uint32 delay) override;
    Uint32 play_cursor(Uint32 sound) override;
    Sint32 lock(Uint32 sound, Uint32 offset, Uint32 size, StreamLock&, Uint32 flags) override;
    void read_file(Uint32 file, Uint32 destination, Uint32 bytes) override;
    void unlock(Uint32 sound, const StreamLock&) override;
    void post(Uint32 window, Uint32 message, Uint32 wparam, Uint32 lparam) override;
    Sint32 create(Uint32 device, Uint32 descriptor, Uint32 output, Uint32 outer) override;
    void stop(Uint32 sound) override;
    void release(Uint32 sound) override;
    void seek(Uint32 file, Uint32 offset) override;
    Sint32 volume(Uint32 sound, Sint32 value) override;
    Uint32 status(Uint32 sound) override;
    Sint32 play(Uint32 sound, Uint32 reserved, Uint32 priority, Uint32 flags) override;

private:
    static void SDLCALL feed(void*, SDL_AudioStream*, int additional, int total);
    Memory& memory_;
    std::span<const Uint8> archive_;
    std::vector<Uint8> staging_, ring_;
    SDL_AudioStream* stream_ = nullptr;
    std::span<Uint8> capture_;
    Uint32 event_, file_position_ = 0, cursor_ = 0, alignment_ = 0;
    Uint64 next_tick_ = 0;
    bool playing_ = false, failed_ = false;
};

class MainMenu;

// The main window and the modal setup window use the same player and
// consume the same completion messages while they own the event loop.
class GameMusic {
public:
    explicit GameMusic(const std::filesystem::path& directory) : midi(directory) {}
    MidiPlayer midi;
    std::optional<MusicStream> digital;
    Passage attach(MainMenu&, const Resources&);
    Passage poll();
    bool accepts(const SDL_Event&) const;
    Passage notify(Memory&, const SDL_Event&);
};

int verify_music(std::ostream&, const std::filesystem::path&);
int verify_application(std::ostream&, const std::filesystem::path&);
int preview_music(const std::filesystem::path&, unsigned track);

}  // namespace ww1
