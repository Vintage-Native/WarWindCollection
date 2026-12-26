#pragma once

#include <cstdint>
#include <span>
#include <optional>

namespace ww1 {

class Memory;
unsigned command_voice(const Memory&);
unsigned order_voice(Memory&, bool ground);

// DirectSound effects buffer operations used by 0x4111f8 and 0x410dd4.
struct EffectLock {
    std::span<std::uint8_t> first, second;
};

// Primary output operations at 0x410c28, 0x410c8c and 0x410cc8.
// The primary is distinct from the ten reusable effects buffers.
struct PrimaryAudio {
    virtual ~PrimaryAudio() = default;
    virtual int level(unsigned priority) = 0;
    virtual int create_primary(unsigned& handle) = 0;
    virtual int format(unsigned rate, unsigned bits, unsigned channels) = 0;
    virtual int start_primary() = 0;
    virtual void stop_primary() = 0;
    virtual void close_device() = 0;
};

struct EffectsIO {
    virtual ~EffectsIO() = default;
    // The original DirectSound table address survives a failed CreateSoundBuffer.
    // Native SDL devices have no corresponding 32-bit guest address.
    std::optional<unsigned> device_table;
    virtual int status(unsigned buffer, unsigned& flags) = 0;
    virtual int stop(unsigned buffer) = 0;
    virtual void release(unsigned buffer) = 0;
    virtual int duplicate(unsigned device, unsigned source, unsigned& buffer) = 0;
    virtual int create(unsigned device, unsigned flags, unsigned bytes,
                       std::span<const std::uint8_t> format, unsigned& buffer) = 0;
    virtual int lock(unsigned buffer, unsigned size, EffectLock&) = 0;
    virtual void unlock(unsigned buffer, const EffectLock&) = 0;
    virtual int position(unsigned buffer, unsigned offset) = 0;
    virtual int volume(unsigned buffer, int value) = 0;
    virtual int play(unsigned buffer, unsigned flags) = 0;
};

}  // namespace ww1
