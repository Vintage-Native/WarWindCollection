#include "music_stream.hpp"
#include "core/main_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>

namespace ww1 {
namespace {
constexpr Uint32 view = 0x20000000, buffer = 0x30000000, capacity = 0x18000;
constexpr Uint32 file_handle = 3, sound_handle = 4;
}

MusicStream::MusicStream(Memory& m, std::span<const Uint8> archive)
    : memory_(m), archive_(archive), staging_(capacity), ring_(capacity), event_(SDL_RegisterEvents(1)) {
    m.map(view, archive);
    m.map(buffer, std::span<Uint8>(staging_));
    m.w32(0x4c2a30, file_handle, 0x4107b8);
    m.w32(0x4c2a38, m.u32(view, 0x4107b8), 0x4107b8);
    m.w32(0x4c2a3c, view, 0x4107b8);
    m.w32(0x4c2a40, view + 4, 0x4107b8);
}

MusicStream::~MusicStream() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    if (event_) SDL_FlushEvent(event_);
}

Sint32 MusicStream::create(Uint32 device, Uint32 desc, Uint32 output, Uint32 outer) {
    if (!device || stream_ || outer || memory_.u32(desc + 8, 0x4115ed) != capacity) throw Unmapped{0x4115ed};
    const auto fmt = memory_.u32(desc + 16, 0x4115ed);
    const auto channels = memory_.u16(fmt + 2, 0x4115ed);
    const auto bits = memory_.u16(fmt + 14, 0x4115ed);
    const auto rate = memory_.u32(fmt + 4, 0x4115ed);
    if (memory_.u16(fmt, 0x4115ed) != 1 || (channels != 1 && channels != 2) || (bits != 8 && bits != 16))
        throw Unmapped{0x4115ed};
    alignment_ = channels * (bits / 8);
    const SDL_AudioSpec spec{bits == 8 ? SDL_AUDIO_U8 : SDL_AUDIO_S16LE, channels, static_cast<int>(rate)};
    cursor_ = 0;
    failed_ = false;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, this);
    if (!stream_) throw Unmapped{0x4115ed};
    memory_.w32(output, sound_handle, 0x4115ed);
    return 0;
}

void MusicStream::sleep_ms(Uint32 delay) { SDL_Delay(delay); }

Uint32 MusicStream::play_cursor(Uint32 sound) {
    if (sound != sound_handle || !stream_ || !SDL_LockAudioStream(stream_)) throw Unmapped{0x410b39};
    const int queued = SDL_GetAudioStreamQueued(stream_);
    const auto position = cursor_;
    const bool valid = !failed_ && queued >= 0;
    if (!SDL_UnlockAudioStream(stream_) || !valid) throw Unmapped{0x410b39};
    return (position + capacity - static_cast<Uint32>(queued) % capacity) % capacity;
}

Sint32 MusicStream::lock(Uint32 sound, Uint32 offset, Uint32 bytes, StreamLock& spans, Uint32 flags) {
    if (sound != sound_handle || flags || !stream_ || offset >= capacity || bytes > capacity)
        throw Unmapped{0x4109c1};
    const auto first = std::min(bytes, capacity - offset);
    spans = {buffer + offset, first, bytes == first ? 0u : buffer, bytes - first};
    return 0;
}

void MusicStream::seek(Uint32 file, Uint32 offset) {
    if (file != file_handle) throw Unmapped{0x411469};
    file_position_ = offset;
}

void MusicStream::read_file(Uint32 file, Uint32 dst, Uint32 bytes) {
    if (file != file_handle || dst < buffer || dst - buffer > capacity || bytes > capacity - (dst - buffer))
        throw Unmapped{0x410a60};
    if (file_position_ >= archive_.size()) return;
    const auto count = std::min<std::size_t>(bytes, archive_.size() - file_position_);
    std::copy_n(archive_.data() + file_position_, count, staging_.data() + (dst - buffer));
    file_position_ += count;
}

void MusicStream::unlock(Uint32, const StreamLock& spans) {
    if (!SDL_LockAudioStream(stream_)) throw Unmapped{0x410aa6};
    const auto offset = spans.first - buffer;
    std::copy_n(staging_.data() + offset, spans.first_size, ring_.data() + offset);
    std::copy_n(staging_.data(), spans.second_size, ring_.data());
    if (!SDL_UnlockAudioStream(stream_)) throw Unmapped{0x410aa6};
}

void MusicStream::post(Uint32 window, Uint32 message, Uint32 wparam, Uint32 lparam) {
    SDL_Event event{};
    event.type = event_;
    event.user.windowID = window;
    event.user.code = static_cast<Sint32>(message);
    event.user.data1 = reinterpret_cast<void*>(static_cast<std::uintptr_t>(wparam));
    event.user.data2 = reinterpret_cast<void*>(static_cast<std::uintptr_t>(lparam));
    if (!event_ || !SDL_PushEvent(&event)) throw Unmapped{0x410aed};
}

Sint32 MusicStream::volume(Uint32, Sint32 value) {
    const auto gain = value <= -10000 ? 0.0f : std::pow(10.0f, static_cast<float>(value) / 2000.0f);
    if (!SDL_SetAudioStreamGain(stream_, gain)) throw Unmapped{0x411641};
    return 0;
}

Uint32 MusicStream::status(Uint32) { return playing_ ? 1 : 0; }

Sint32 MusicStream::play(Uint32 sound, Uint32 reserved, Uint32 priority, Uint32 flags) {
    if (sound != sound_handle || reserved || priority || flags != 1 || !SDL_ResumeAudioStreamDevice(stream_))
        throw Unmapped{0x4116fd};
    playing_ = true;
    next_tick_ = SDL_GetTicks() + 20;
    return 0;
}

Passage MusicStream::poll() {
    const auto now = SDL_GetTicks();
    if (!playing_ || now < next_tick_) return {};
    // Service one cursor observation at the current clock. Repeating it
    // for a delayed iteration would refill from the same cursor twice.
    next_tick_ += ((now - next_tick_) / 20 + 1) * 20;
    if (memory_.u32(0x4c2c14, 0x410b17)) return {};
    return tick_stream(memory_, *this);
}

Passage GameMusic::attach(MainMenu& menu, const Resources& resources) {
    const auto* archive = resources.archive(3);
    if (!archive) return {};
    const auto bytes = archive->bytes();
    if (bytes.size() < 4 || bytes.size() > buffer - view) return {0, 0x41089b};
    digital.emplace(menu.memory, bytes);
    if (!digital->event_type()) return {0, 0x410aed};
    menu.attach_stream(*digital);
    return {};
}

Passage GameMusic::poll() {
    if (digital) return digital->poll();
    midi.poll_completion();
    return {};
}

bool GameMusic::accepts(const SDL_Event& event) const {
    return event.type == midi.event_type() || (digital && event.type == digital->event_type());
}

Passage GameMusic::notify(Memory& memory, const SDL_Event& event) {
    const auto handler = [](Uint32, Uint32, Uint32) { return Passage{}; };
    if (digital && event.type == digital->event_type()) {
        const auto wp = static_cast<Uint32>(reinterpret_cast<std::uintptr_t>(event.user.data1));
        const auto lp = static_cast<Uint32>(reinterpret_cast<std::uintptr_t>(event.user.data2));
        return music_message(memory, &*digital, &midi, handler, event.user.code, wp, lp);
    }
    return music_message(memory, nullptr, &midi, handler, 0x3b9, event.user.code, 0);
}

void MusicStream::stop(Uint32) {
    if (!SDL_PauseAudioStreamDevice(stream_)) throw Unmapped{0x411695};
    playing_ = false;
}

void MusicStream::release(Uint32) {
    SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    playing_ = false;
}

void MusicStream::capture(std::span<Uint8> bytes) {
    if (stream_) throw Unmapped{0x4115ed};
    capture_ = bytes;
}

bool MusicStream::captured() {
    if (!stream_ || !SDL_LockAudioStream(stream_)) return false;
    const bool done = !failed_ && capture_.empty();
    return SDL_UnlockAudioStream(stream_) && done;
}

void SDLCALL MusicStream::feed(void* context, SDL_AudioStream* stream, int additional, int) {
    auto& audio = *static_cast<MusicStream*>(context);
    if (additional <= 0 || audio.failed_) return;
    auto left = (static_cast<Uint32>(additional) + audio.alignment_ - 1) / audio.alignment_ * audio.alignment_;
    while (left) {
        const auto bytes = std::min(left, capacity - audio.cursor_);
        const auto* src = audio.ring_.data() + audio.cursor_;
        if (!SDL_PutAudioStreamData(stream, src, static_cast<int>(bytes))) {
            audio.failed_ = true;
            return;
        }
        const auto count = std::min<std::size_t>(audio.capture_.size(), bytes);
        if (count) {
            std::copy_n(src, count, audio.capture_.data());
            audio.capture_ = audio.capture_.subspan(count);
        }
        audio.cursor_ = (audio.cursor_ + bytes) % capacity;
        left -= bytes;
    }
}

namespace {
std::vector<Uint8> load_music(const std::filesystem::path& directory) {
    std::ifstream file(directory / "RES.003", std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size < 4 || size > buffer - view) return {};
    std::vector<Uint8> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return {};
    return bytes;
}

struct TrackMemory {
    std::array<Uint8, 4> device{}, settings{};
    std::array<Uint8, 0x400> globals{};
    Memory m;

    TrackMemory() {
        m.map(0x4b2600, std::span<Uint8>(device));
        m.map(0x4b76b1, std::span<Uint8>(settings));
        m.map(0x4c29ec, std::span<Uint8>(globals));
        m.w32(0x4b2600, 1, 0);
        m.w8(0x4b76b1, 1, 0);
        m.w8(0x4b76b3, 64, 0);
    }
};

// The standalone player has no active game screen to consume a completion.
bool run_track(std::span<const Uint8> archive, unsigned track, std::span<Uint8> capture, std::ostream* diagnostics = nullptr) {
    TrackMemory state;
    auto& m = state.m;
    MusicStream audio(m, archive);
    if (track >= m.u32(0x4c2a38, 0)) return false;
    audio.capture(capture);
    const auto started = mission_music(m, &audio, nullptr, track);
    if (!started.value || started.unported) return false;
    const auto limit = SDL_GetTicks() + 6000;
    // The PCM probe records the entire initial fill before the first refill.
    // At cursor zero 0x410b40 permits a refill, so a late dummy device
    // could overwrite the first block before the capture callback runs.
    if (!capture.empty()) {
        try {
            while (!audio.play_cursor(sound_handle)) {
                if (SDL_GetTicks() >= limit) {
                    if (diagnostics) *diagnostics << "  PCM playback did not advance on track " << track << '\n';
                    return false;
                }
                SDL_Delay(1);
            }
        } catch (const Unmapped&) {
            return false;
        }
    }
    const Resources resources;
    const auto handler = [](Uint32, Uint32, Uint32) { return Passage{}; };
    bool running = true;
    while (running) {
        if (timer_iteration(m, audio, resources, handler, nullptr).unported) return false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == audio.event_type()) {
                const auto wp = reinterpret_cast<std::uintptr_t>(event.user.data1);
                const auto lp = reinterpret_cast<std::uintptr_t>(event.user.data2);
                if (music_message(m, &audio, nullptr, handler, event.user.code, wp, lp).unported) return false;
            } else if (event.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }
        if (!capture.empty()) {
            if (audio.captured()) break;
            if (SDL_GetTicks() > limit) {
                if (diagnostics) *diagnostics << "  PCM capture timed out after 6000 ms on track " << track << '\n';
                return false;
            }
        }
    }
    const auto stopped = mission_music(m, &audio, nullptr, 0xffffffffu);
    return stopped.value && !stopped.unported && !m.u32(0x4c2d74, 0) && !m.u32(0x4c2da9, 0);
}

// The dummy device can service all tracks together. Each stream has its
// own game globals, event type and capture before SDL mixes the samples.
int complete_tracks(std::ostream& out, std::span<const Uint8> archive) {
    constexpr struct { Uint32 length, played, crc; } expected[]{
#include "music_loops_refs.inc"
    };
    static_assert(std::size(expected) == 17);
    struct Player {
        TrackMemory state;
        std::vector<Uint8> pcm;
        MusicStream audio;
        unsigned completions = 0;
        bool advancing = false;

        Player(std::span<const Uint8> archive, unsigned bytes)
            : pcm(bytes), audio(state.m, archive) { audio.capture(pcm); }
    };
    std::array<std::optional<Player>, std::size(expected)> players;
    unsigned active = 0;
    int failures = 0;
    const auto start = SDL_GetTicks();
    for (unsigned i = 0; i < players.size(); ++i) {
        auto& p = players[i].emplace(archive, expected[i].played);
        const auto result = mission_music(p.state.m, &p.audio, nullptr, i);
        if (result.unported || !result.value || !p.audio.event_type() ||
            p.state.m.u32(0x4c2d8c, 0) != expected[i].length) {
            out << "FAIL complete music startup " << i << " at " << std::hex << result.unported << std::dec << '\n';
            ++failures;
            players[i].reset();
        } else ++active;
    }
    const auto handler = [](Uint32, Uint32, Uint32) { return Passage{}; };
    while (active) {
        for (unsigned i = 0; i < players.size(); ++i) {
            if (!players[i]) continue;
            auto& p = *players[i];
            auto& m = p.state.m;
            const auto& ref = expected[i];
            bool ok = true;
            try {
                if (!p.advancing) p.advancing = p.audio.play_cursor(sound_handle) != 0;
                if (p.advancing && p.audio.poll().unported) ok = false;
                SDL_Event e{};
                const auto type = p.audio.event_type();
                const int count = SDL_PeepEvents(&e, 1, SDL_GETEVENT, type, type);
                if (count < 0) ok = false;
                if (count > 0) {
                    ++p.completions;
                    const auto param = reinterpret_cast<std::uintptr_t>(e.user.data2);
                    ok &= e.user.code == 0x1500 && !e.user.data1 && param == 0x80030000u + i &&
                          m.u32(0x4c2d9c, 0) == ref.played - 8192;
                    const auto restart = music_message(m, &p.audio, nullptr, handler, e.user.code, 0, param);
                    ok &= !restart.unported && !m.u32(0x4c2d9c, 0) && m.u32(0x4c2d74, 0) == sound_handle;
                }
                // All 17 installed songs are mono 16-bit, 22050 Hz.
                const auto limit = p.advancing ? 10000 + Uint64(ref.played) * 1250 / 44100 : 6000;
                if (ok && !p.audio.captured() && SDL_GetTicks() - start < limit) continue;
                const auto crc = SDL_crc32(0, p.pcm.data(), p.pcm.size());
                ok &= p.audio.captured() && p.completions == 1 && crc == ref.crc;
                if (!ok)
                    out << "  PCM CRC " << std::hex << crc << "/" << ref.crc << std::dec
                        << " completions " << p.completions << " " << SDL_GetError() << '\n';
                const auto stop = mission_music(m, &p.audio, nullptr, 0xffffffffu);
                ok &= !stop.unported && stop.value && !m.u32(0x4c2d74, 0) && !m.u32(0x4c2da9, 0);
            } catch (const Unmapped& u) {
                out << "  stop at " << std::hex << u.address << std::dec << '\n';
                ok = false;
            }
            out << (ok ? "PASS" : "FAIL") << " complete music PCM and restart " << i << std::endl;
            failures += !ok;
            --active;
            players[i].reset();
        }
        if (active) SDL_Delay(5);
    }
    return failures;
}

}  // namespace

int verify_music(std::ostream& out, const std::filesystem::path& directory) {
    constexpr Uint32 expected[] = {
#include "music_pcm_refs.inc"
    };
    auto archive = load_music(directory);
    if (archive.empty()) {
        out << "SKIP music PCM: no RES.003\n";
        return 0;
    }
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        out << "FAIL music audio initialization " << SDL_GetError() << '\n';
        return 1;
    }
    const auto* driver = SDL_GetCurrentAudioDriver();
    int failures = driver && std::strcmp(driver, "dummy") == 0 ? complete_tracks(out, archive) : 0;
    for (unsigned i = 0; i < std::size(expected); ++i) {
        const bool replay = i == 17;
        const unsigned track = replay ? 0 : i;
        if (replay) {
            if (archive.size() < 122) {
                ++failures;
                break;
            }
            // Shorten the first data chunk in this private copy exactly as the probe does.
            const Uint32 size = SDL_Swap32LE(0x19000);
            std::memcpy(archive.data() + 118, &size, sizeof(size));
        }
        std::vector<Uint8> capture(capacity + (replay ? 0x4000 : 0x2000));
        bool ok = false;
        if (!driver || std::strcmp(driver, "dummy") != 0) {
            out << "  Expected the dummy audio driver\n";
        } else if (!run_track(archive, track, capture, &out)) {
            out << "  Playback did not complete for track " << track << '\n';
        } else {
            const auto actual = SDL_crc32(0, capture.data(), capture.size());
            ok = actual == expected[i];
            if (!ok) out << "  PCM CRC " << actual << " expected " << expected[i] << '\n';
        }
        out << (ok ? "PASS" : "FAIL") << (replay ? " music PCM after completion " : " music PCM through wrap ") << track << std::endl;
        failures += !ok;
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS);
    return failures;
}

int preview_music(const std::filesystem::path& directory, unsigned track) {
    const auto archive = load_music(directory);
    if (archive.empty() || !SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        std::cerr << "Cannot open RES.003 or audio device " << SDL_GetError() << '\n';
        return 1;
    }
    const bool ok = run_track(archive, track, {});
    if (!ok) std::cerr << "Cannot play RES.003 track " << track << ' ' << SDL_GetError() << '\n';
    SDL_Quit();
    return ok ? 0 : 1;
}

}  // namespace ww1
