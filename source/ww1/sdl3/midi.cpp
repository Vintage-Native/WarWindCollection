#include "midi.hpp"
#include "core/exe.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <utility>
#ifdef __APPLE__
#include <unistd.h>
#endif

namespace ww1 {

namespace {
std::string java_command() {
#ifdef __APPLE__
    // Finder can supply a PATH that contains only Apple's java stub. The
    // stub cannot see an unregistered Homebrew JDK. Respect an explicit
    // JDK or earlier PATH entry before looking in the two Homebrew prefixes.
    namespace fs = std::filesystem;
    const auto usable = [](const fs::path& file) {
        std::error_code ec;
        return fs::is_regular_file(file, ec) && ::access(file.c_str(), X_OK) == 0;
    };
    if (const char* home = std::getenv("JAVA_HOME"); home && *home) {
        const auto java = fs::path(home) / "bin/java";
        if (usable(java)) return java.string();
    }
    if (const char* path = std::getenv("PATH")) {
        std::istringstream dirs(path);
        for (std::string dir; std::getline(dirs, dir, ':');) {
            if (dir.empty()) continue;
            const auto java = fs::path(dir) / "java";
            if (java == "/usr/bin/java") break;
            if (usable(java)) return java.string();
        }
    }
    for (const char* java : {"/opt/homebrew/opt/openjdk/bin/java", "/usr/local/opt/openjdk/bin/java"})
        if (usable(java)) return java;
#endif
    return "java";
}
}  // namespace

MidiPlayer::MidiPlayer(std::filesystem::path directory)
    : directory_(std::move(directory)), event_(SDL_RegisterEvents(1)) {}

MidiPlayer::~MidiPlayer() {
    close();
    if (event_) SDL_FlushEvent(event_);
}

std::string MidiPlayer::data_directory() { return directory_.string(); }

bool MidiPlayer::open(const std::string& name) {
    if (stream_ || !event_ || !SDL_GetBasePath()) return false;
    std::error_code error;
    std::filesystem::path path;
    for (const auto& item : std::filesystem::directory_iterator(directory_ / "MIDI", error)) {
        if (SDL_strcasecmp(item.path().filename().string().c_str(), name.c_str()) == 0) {
            path = item.path();
            break;
        }
    }
    if (path.empty()) return false;
    const auto helper = (std::filesystem::path(SDL_GetBasePath()) / "MidiRender.java").string();
    const auto input = path.string();
    const auto java = java_command();
    const char* args[] = {java.c_str(), "--add-exports=java.desktop/com.sun.media.sound=ALL-UNNAMED",
                          helper.c_str(), input.c_str(), nullptr};
    SDL_Process* process = SDL_CreateProcess(args, true);
    if (!process) return false;
    int code = -1;
    pcm_.reset(SDL_ReadProcess(process, &bytes_, &code));
    SDL_DestroyProcess(process);
    if (code || !pcm_ || !bytes_ || bytes_ % 4 || bytes_ > INT_MAX) {
        close();
        return false;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 2, 44100};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        close();
        return false;
    }
    name_ = name;
    return true;
}

void MidiPlayer::close() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    pcm_.reset();
    bytes_ = 0;
    name_.clear();
    playing_ = false;
}

Uint32 MidiPlayer::send(const std::string& command, Uint32 window) {
    const auto prefix = "open " + data_directory() + "\\MIDI\\";
    constexpr std::string_view suffix = " alias SONG";
    if (command.starts_with(prefix) && command.ends_with(suffix))
        return !open(command.substr(prefix.size(), command.size() - prefix.size() - suffix.size()));
    if (command == "close SONG" || command == "close all") {
        close();
        return 0;
    }
    if (!stream_) return 1;
    if (command == "stop SONG" || command == "seek SONG to start") {
        playing_ = false;
        return !(SDL_PauseAudioStreamDevice(stream_) && SDL_ClearAudioStream(stream_));
    }
    if (command == "play SONG notify") {
        if (!SDL_PutAudioStreamData(stream_, pcm_.get(), static_cast<int>(bytes_)) ||
            !SDL_FlushAudioStream(stream_) || !SDL_ResumeAudioStreamDevice(stream_)) return 1;
        window_ = window;
        playing_ = true;
        return 0;
    }
    return 1;
}

bool MidiPlayer::poll_completion() {
    if (!playing_) return true;
    const int queued = SDL_GetAudioStreamQueued(stream_);
    if (queued < 0) return false;
    if (queued) return true;
    SDL_Event event{};
    event.type = event_;
    event.user.windowID = window_;
    event.user.code = 1;  // MCI_NOTIFY_SUCCESSFUL
    if (!SDL_PushEvent(&event)) return false;
    playing_ = false;
    return true;
}

namespace {
// Isolated music entry point. The filename table comes from the supplied WW.EXE.
struct Session {
    Memory memory;
    std::array<Uint8, 4> enabled{}, song{}, archive{}, window{};

    explicit Session(const ExeImage& exe) {
        memory.map(0x4b18c0, exe.bytes(0x4b18c0, 0x80));
        memory.map(0x4ba3ec, exe.bytes(0x4ba3ec, 48));
        memory.map(0x4b76b1, std::span<Uint8>(enabled));
        memory.map(0x4b263c, std::span<Uint8>(song));
        memory.map(0x4c2a30, std::span<Uint8>(archive));
        memory.map(0x4c2c20, std::span<Uint8>(window));
        memory.w8(0x4b76b1, 1, 0);
        memory.w32(0x4c2c20, 1, 0);
    }

    bool dispatch(MidiPlayer& player, const SDL_Event& event) {
        const auto handler = [](Uint32, Uint32, Uint32) { return Passage{}; };
        return !music_message(memory, nullptr, &player, handler, 0x3b9, event.user.code, 0).unported;
    }
};
}  // namespace

int preview_midi(const std::filesystem::path& directory, unsigned slot) {
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    if (!exe || slot >= 12 || !SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) return 1;
    int status = 0;
    {
        Session session(*exe);
        MidiPlayer player(directory);
        if (mission_music(session.memory, nullptr, &player, slot).unported || !player.playing_) {
            std::cerr << "Could not start MIDI slot " << slot << ". Check OpenJDK 17+, WW.EXE and Data/MIDI. "
                      << SDL_GetError() << '\n';
            status = 1;
        }
        bool running = !status;
        while (running) {
            if (!player.poll_completion()) {
                status = 1;
                break;
            }
            SDL_Event event;
            if (!SDL_WaitEventTimeout(&event, 10)) continue;
            if (event.type == SDL_EVENT_QUIT) running = false;
            if (event.type == player.event_type() && !session.dispatch(player, event)) {
                status = 1;
                break;
            }
        }
        mission_music(session.memory, nullptr, &player, 0xffffffffu);
    }
    SDL_Quit();
    return status;
}

int verify_midi(std::ostream& out, const std::filesystem::path& directory) {
    struct Reference { const char* name; std::size_t frames; };
    constexpr Reference refs[] = {
#include "midi_duration_refs.inc"
    };
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(directory / "MIDI")) {
        out << "SKIP MIDI synthesis: missing installation\n";
        return 0;
    }
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) return 1;
    const auto* driver = SDL_GetCurrentAudioDriver();
    int failures = 0;
    {
        Session session(*exe);
        MidiPlayer player(directory);
        for (unsigned i = 0; i < std::size(refs); ++i) {
            const auto& ref = refs[i];
            bool ok = driver && !std::strcmp(driver, "dummy") &&
                      !mission_music(session.memory, nullptr, &player, i).unported && player.playing_ &&
                      player.name_ == ref.name && player.bytes_ == ref.frames * 4;
            if (ok) {
                const auto* pcm = static_cast<const Sint16*>(player.pcm_.get());
                ok = std::any_of(pcm, pcm + ref.frames * 2, [](Sint16 v) { return v > 256 || v < -256; });
                SDL_Delay(60);
                const int queued = SDL_GetAudioStreamQueued(player.stream_);
                ok = ok && queued > 0 && static_cast<std::size_t>(queued) < player.bytes_;
            }
            out << (ok ? "PASS" : "FAIL") << " MIDI slot " << i << ' ' << ref.name << std::endl;
            failures += !ok;
        }
        // Drain the remaining samples through SDL's converter without waiting for wall-clock playback.
        bool ok = player.playing_ && SDL_PauseAudioStreamDevice(player.stream_);
        std::array<Uint8, 32768> samples{};
        while (ok && SDL_GetAudioStreamAvailable(player.stream_) > 0)
            ok = SDL_GetAudioStreamData(player.stream_, samples.data(), samples.size()) > 0;
        SDL_Event event;
        ok = ok && player.poll_completion() && !player.playing_ &&
             SDL_PeepEvents(&event, 1, SDL_GETEVENT, player.event_, player.event_) == 1 &&
             event.user.code == 1 && event.user.windowID == 1 && session.dispatch(player, event) &&
             player.playing_ && SDL_GetAudioStreamQueued(player.stream_) > 0;
        ok = !mission_music(session.memory, nullptr, &player, 0xffffffffu).unported && !player.stream_ && ok;
        out << (ok ? "PASS" : "FAIL") << " MIDI completion and stop\n";
        failures += !ok;
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS);
    return failures;
}

}  // namespace ww1
