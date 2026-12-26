#include "effects_mixer.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ww1 {

struct EffectsMixer::Sample {
    SDL_AudioSpec spec{};
    std::vector<Uint8> pcm;
};

// The stream lock protects the cursor and flags shared with the SDL callback.
// Only the original buffer is filled, before the first Play or Duplicate.
struct EffectsMixer::Voice {
    std::shared_ptr<Sample> sample;
    SDL_AudioStream* stream = nullptr;
    unsigned cursor = 0;
    bool playing = false, loop = false, failed = false;

    ~Voice() {
        if (stream) SDL_DestroyAudioStream(stream);
    }

    static void SDLCALL feed(void* context, SDL_AudioStream* stream, int additional, int) {
        auto& voice = *static_cast<Voice*>(context);
        if (!voice.playing || additional <= 0 || voice.failed) return;
        const auto& pcm = voice.sample->pcm;
        unsigned left = (unsigned(additional) + 1) & ~1u;
        while (left) {
            if (voice.cursor == pcm.size()) {
                if (!voice.loop) return;
                voice.cursor = 0;
            }
            const unsigned bytes = std::min<unsigned>(left, pcm.size() - voice.cursor);
            if (!SDL_PutAudioStreamData(stream, pcm.data() + voice.cursor, bytes)) {
                voice.failed = true;
                return;
            }
            voice.cursor += bytes;
            left -= bytes;
            if (voice.cursor == pcm.size() && !voice.loop) {
                voice.failed = !SDL_FlushAudioStream(stream);
                return;
            }
        }
    }
};

// SDL has one shared logical playback device. Its preferred format is
// specified at open, with conversion to the native driver format by SDL.
static constexpr SDL_AudioSpec primary_spec{SDL_AUDIO_S16LE, 1, 22050};

EffectsMixer::EffectsMixer() {
    output = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &primary_spec);
}

EffectsMixer::~EffectsMixer() { close_device(); }

int EffectsMixer::level(unsigned priority) {
    return output && (priority == 1 || priority == 2) ? 0 : -1;
}

int EffectsMixer::create_primary(unsigned& handle) {
    handle = output;
    return output ? 0 : -1;
}

int EffectsMixer::format(unsigned rate, unsigned bits, unsigned channels) {
    return output && rate == unsigned(primary_spec.freq) && channels == unsigned(primary_spec.channels)
           && bits == SDL_AUDIO_BITSIZE(primary_spec.format) ? 0 : -1;
}

int EffectsMixer::start_primary() { return SDL_ResumeAudioDevice(output) ? 0 : -1; }

void EffectsMixer::stop_primary() { SDL_PauseAudioDevice(output); }

void EffectsMixer::close_device() {
    voices.clear();
    if (output) SDL_CloseAudioDevice(output);
    output = 0;
}

EffectsMixer::Voice* EffectsMixer::lookup(unsigned id) {
    auto it = voices.find(id);
    return it == voices.end() ? nullptr : it->second.get();
}

int EffectsMixer::attach(std::shared_ptr<Sample> sample, unsigned& id) {
    auto voice = std::make_unique<Voice>();
    voice->sample = std::move(sample);
    const auto& spec = voice->sample->spec;
    voice->stream = SDL_CreateAudioStream(&spec, &spec);
    if (!voice->stream || !SDL_SetAudioStreamGetCallback(voice->stream, Voice::feed, voice.get()) ||
        !SDL_BindAudioStream(output, voice->stream)) return -1;
    id = next++;
    voices.emplace(id, std::move(voice));
    return 0;
}

int EffectsMixer::create(unsigned device, unsigned flags, unsigned size, std::span<const Uint8> fmt, unsigned& id) {
    if (!output || device != output || flags != 0xc2 || !size || size % 2 || fmt.size() < 16) return -1;
    const auto word = [&](unsigned at) { return fmt[at] | (fmt[at + 1] << 8); };
    const auto rate = word(4);
    // All PCM entries in RES.002 are mono, 16-bit, 11025 or 22050 Hz.
    if (word(0) != 1 || word(2) != 1 || word(14) != 16 || word(6) || (rate != 11025 && rate != 22050)) return -1;
    auto sample = std::make_shared<Sample>();
    sample->spec = {SDL_AUDIO_S16LE, 1, rate};
    sample->pcm.resize(size);
    return attach(std::move(sample), id);
}

int EffectsMixer::duplicate(unsigned device, unsigned source, unsigned& id) {
    auto* voice = lookup(source);
    if (!voice || device != output) return -1;
    return attach(voice->sample, id);
}

int EffectsMixer::lock(unsigned id, unsigned size, EffectLock& spans) {
    auto* voice = lookup(id);
    if (!voice || voice->sample->pcm.size() != size || voice->sample.use_count() != 1 ||
        !SDL_LockAudioStream(voice->stream)) return -1;
    spans = {voice->sample->pcm, {}};
    return 0;
}

void EffectsMixer::unlock(unsigned id, const EffectLock&) {
    if (auto* voice = lookup(id)) SDL_UnlockAudioStream(voice->stream);
}

int EffectsMixer::position(unsigned id, unsigned offset) {
    auto* voice = lookup(id);
    if (!voice || offset >= voice->sample->pcm.size() || offset % 2 || !SDL_LockAudioStream(voice->stream)) return -1;
    voice->cursor = offset;
    const bool ok = SDL_ClearAudioStream(voice->stream);
    return SDL_UnlockAudioStream(voice->stream) && ok ? 0 : -1;
}

int EffectsMixer::volume(unsigned id, int value) {
    auto* voice = lookup(id);
    if (!voice || value > 0 || value < -10000) return -1;
    const float gain = value == -10000 ? 0.0f : std::pow(10.0f, float(value) / 2000.0f);
    return SDL_SetAudioStreamGain(voice->stream, gain) ? 0 : -1;
}

int EffectsMixer::play(unsigned id, unsigned flags) {
    auto* voice = lookup(id);
    if (!voice || flags > 1 || !SDL_LockAudioStream(voice->stream)) return -1;
    voice->loop = flags != 0;
    voice->playing = true;
    voice->failed = false;
    return SDL_UnlockAudioStream(voice->stream) ? 0 : -1;
}

int EffectsMixer::status(unsigned id, unsigned& flags) {
    auto* voice = lookup(id);
    if (!voice || !SDL_LockAudioStream(voice->stream)) return -1;
    if (!voice->loop && voice->cursor == voice->sample->pcm.size() &&
        SDL_GetAudioStreamAvailable(voice->stream) == 0) voice->playing = false;
    flags = voice->playing ? (voice->loop ? 5 : 1) : 0;
    const bool ok = !voice->failed;
    return SDL_UnlockAudioStream(voice->stream) && ok ? 0 : -1;
}

int EffectsMixer::stop(unsigned id) {
    auto* voice = lookup(id);
    if (!voice || !SDL_LockAudioStream(voice->stream)) return -1;
    voice->playing = false;
    const bool ok = SDL_ClearAudioStream(voice->stream);
    return SDL_UnlockAudioStream(voice->stream) && ok ? 0 : -1;
}

void EffectsMixer::release(unsigned id) {
    voices.erase(id);
}

}  // namespace ww1
