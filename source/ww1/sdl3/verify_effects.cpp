#include "effects_mixer.hpp"
#include "core/main_menu.hpp"
#include <atomic>
#include <cmath>
#include <iostream>

namespace ww1 {
namespace {

struct Monitor {
    std::atomic<unsigned> audible{}, silent{};

    static void SDLCALL observe(void* context, const SDL_AudioSpec*, float* samples, int bytes) {
        auto& monitor = *static_cast<Monitor*>(context);
        for (int i = 0; i < bytes / int(sizeof(float)); ++i) {
            if (std::abs(samples[i]) > 0.0001f) {
                ++monitor.audible;
                return;
            }
        }
        ++monitor.silent;
    }

    static bool wait(const std::atomic<unsigned>& counter) {
        const auto target = counter.load() + 3;
        const auto until = SDL_GetTicks() + 2000;
        while (counter.load() < target && SDL_GetTicks() < until) SDL_Delay(5);
        return counter.load() >= target;
    }
};

bool replay(const std::filesystem::path& directory) {
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    if (!exe) return false;
    const auto resources = Resources::open(directory);
    struct Midi final : MidiIO {
        std::string data_directory() override { return "Data"; }
        unsigned send(const std::string&, unsigned) override { return 0; }
    } midi;
    Monitor monitor;
    EffectsMixer mixer;
    if (!mixer.device() || !SDL_SetAudioPostmixCallback(mixer.device(), Monitor::observe, &monitor)) return false;
    MainMenu screen(resources, *exe, nullptr, &midi);
    auto& m = screen.memory;
    screen.effects = &mixer;
    m.w32(0x4b2600, mixer.device(), 0);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 64, 0);
    if (screen.enter().unported || screen.idle(0).unported ||
        screen.input(0x100, 0x70, [](unsigned) {}).unported) return false;
    // F1 and the pause slider use the same RES.002 entry. The byte count
    // and PCM checksum come from the WW.EXE split-lock probe.
    const unsigned original = m.u32(0x4c2970, 0);
    if (m.u32(0x4c296c, 0) != 0x800201e6 || m.u32(0x4c2974, 0) != 274456 ||
        !Monitor::wait(monitor.audible)) return false;
    EffectLock spans{};
    if (mixer.lock(original, 274456, spans)) return false;
    const auto checksum = SDL_crc32(0, spans.first.data(), spans.first.size());
    mixer.unlock(original, spans);
    if (checksum != 0x51a4e97e || mixer.volume(original, -10000) || !Monitor::wait(monitor.silent)) return false;
    unsigned copy = 0, flags = 0;
    if (mixer.duplicate(mixer.device(), original, copy) || mixer.play(copy, 1) ||
        !Monitor::wait(monitor.audible) || mixer.status(copy, flags) || flags != 5) return false;
    if (mixer.stop(original) || mixer.status(original, flags) || flags) return false;
    mixer.release(original);
    if (!Monitor::wait(monitor.audible) || mixer.stop(copy) || !Monitor::wait(monitor.silent)) return false;
    if (mixer.position(copy, 274456 - 512) || mixer.play(copy, 0)) return false;
    const auto deadline = SDL_GetTicks() + 2000;
    do {
        SDL_Delay(5);
        if (mixer.status(copy, flags)) return false;
    } while (flags && SDL_GetTicks() < deadline);
    mixer.release(copy);
    return !flags;
}

}  // namespace

int verify_effects(std::ostream& out, const std::filesystem::path& directory) {
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        out << "FAIL effects initialization " << SDL_GetError() << '\n';
        return 1;
    }
    const bool ok = replay(directory);
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS);
    out << (ok ? "PASS" : "FAIL") << " effects F1 PCM, gain, duplicate, stop and completion\n";
    return !ok;
}

}  // namespace ww1
