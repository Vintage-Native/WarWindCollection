#pragma once

#include "core/effects.hpp"
#include <SDL3/SDL.h>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <unordered_map>

namespace ww1 {

class EffectsMixer final : public EffectsIO, public PrimaryAudio {
public:
    EffectsMixer();
    ~EffectsMixer() override;
    EffectsMixer(const EffectsMixer&) = delete;
    EffectsMixer& operator=(const EffectsMixer&) = delete;
    unsigned device() const { return output; }

    int level(unsigned) override;
    int create_primary(unsigned&) override;
    int format(unsigned, unsigned, unsigned) override;
    int start_primary() override;
    void stop_primary() override;
    void close_device() override;

    int status(unsigned, unsigned&) override;
    int stop(unsigned) override;
    void release(unsigned) override;
    int duplicate(unsigned, unsigned, unsigned&) override;
    int create(unsigned, unsigned, unsigned, std::span<const std::uint8_t>, unsigned&) override;
    int lock(unsigned, unsigned, EffectLock&) override;
    void unlock(unsigned, const EffectLock&) override;
    int position(unsigned, unsigned) override;
    int volume(unsigned, int) override;
    int play(unsigned, unsigned) override;

private:
    struct Sample;
    struct Voice;
    SDL_AudioDeviceID output = 0;
    unsigned next = 1;
    std::unordered_map<unsigned, std::unique_ptr<Voice>> voices;
    Voice* lookup(unsigned);
    int attach(std::shared_ptr<Sample>, unsigned&);
};

int verify_effects(std::ostream&, const std::filesystem::path&);

}  // namespace ww1
