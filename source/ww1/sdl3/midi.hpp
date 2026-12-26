#pragma once

#include "core/timer.hpp"
#include <SDL3/SDL.h>

#include <filesystem>
#include <iosfwd>
#include <memory>

namespace ww1 {

// MCI SONG alias used by 0x414d08. A rendered song stays resident for seek/replay.
class MidiPlayer final : public MidiIO {
public:
    explicit MidiPlayer(std::filesystem::path directory);
    ~MidiPlayer();
    MidiPlayer(const MidiPlayer&) = delete;
    MidiPlayer& operator=(const MidiPlayer&) = delete;
    std::string data_directory() override;
    Uint32 send(const std::string& command, Uint32 window) override;
    bool poll_completion();
    Uint32 event_type() const { return event_; }

private:
    friend int preview_midi(const std::filesystem::path&, unsigned);
    friend int verify_midi(std::ostream&, const std::filesystem::path&);
    bool open(const std::string& name);
    void close();
    std::filesystem::path directory_;
    std::string name_;
    std::unique_ptr<void, decltype(&SDL_free)> pcm_{nullptr, SDL_free};
    std::size_t bytes_ = 0;
    SDL_AudioStream* stream_ = nullptr;
    Uint32 event_, window_ = 0;
    bool playing_ = false;
};

int verify_midi(std::ostream&, const std::filesystem::path&);
int preview_midi(const std::filesystem::path&, unsigned slot);

}  // namespace ww1
