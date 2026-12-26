// The mission start 0x41f64c: the whole path, from the seed to the closing notice (TASKS 2.1 gate).
//
// Every game-state step is ported 1:1 and called in the original's order: the per-player clears, the
// level loader 0x446a20 with 0x447058 and 0x448fe0, the resets after it, the pass and region maps, the
// minimap, the player starting values, the AI blocks 0x457920, the scenario script 0x46060c, the player
// release and the closing notice. The calls that need DirectDraw, the Windows cursor, the sound card or
// DirectPlay go through MissionScreen, one method per original routine; with no screen the driver stops
// and reports the routine's own address.
//
// The original's arguments: 0x41f64c takes the level number in AL and reads the rest from memory.
#pragma once

#include <cstdint>
#include <functional>
#include <span>

#include "core/crt.hpp"
#include "core/draw.hpp"
#include "core/heap.hpp"
#include "core/level.hpp"
#include "core/mission_start.hpp"
#include "core/notice.hpp"
#include "core/passability.hpp"
#include "core/resources.hpp"
#include "core/things.hpp"
#include "core/timer.hpp"

namespace ww1 {

void map_level_storage(Memory&, LevelTables&);

// One method per original routine, with the registers it is called with. The DirectDraw results the
// routines store at [0x4c2c1c] come back from these methods, so the state the routines leave behind
// ([0x4c2c10], [0x4c2c1c], [0x4c2dae] and the visible-layer bytes 0x4c2d55 / 0x4c2d56) is the port's.
class MissionScreen : public NoticeScreen {
public:
    // 0x41f7b4: SetCursor(handle) through the import at 0x620418; it writes nothing.
    virtual void set_cursor(Memory& memory, std::uint32_t handle) = 0;
    // 0x47c854: sound; EAX is -1 or the byte at 0x4b76b4 (modes 1 and 2 only).
    virtual void sound(Memory& memory, std::uint32_t which) = 0;
    // 0x41468c's IDirectDrawSurface::BltFast on the object at [0x4c2b30]: destination rectangle
    // (left, top, left + width, top + height), no source surface, no source rectangle, flags
    // 0x1000400 and a DDBLTFX of size 0x64. Returns the DirectDraw result.
    virtual std::uint32_t blit_fast(Memory& memory, std::uint32_t left, std::uint32_t top,
                                    std::uint32_t width, std::uint32_t height, std::uint32_t arg) = 0;
    // 0x4145cf (windowed): IDirectDrawSurface::Blt on [0x4c2c04], destination rectangle 0x4c2110,
    // source [0x4c2b30], no source rectangle, flags 0x1000000. Returns the result.
    virtual std::uint32_t blt_view(Memory& memory) = 0;
    // 0x4145f1 (full screen): the object's method +0x58 on [0x4c2b28] with (1, [0x4c2bf4]).
    virtual void flip_back(Memory& memory) = 0;
    // 0x414601 (full screen): the object's method +0x2c on [0x4c2c04] with ([0x4c2bf4], 1). Returns
    // the result, which 0x414588 stores at [0x4c2c1c].
    virtual std::uint32_t flip_front(Memory& memory) = 0;
    // 0x41191c: the palette of a D3GR entry (0x411748); it writes the table at 0x4c2140 and the last
    // DirectDraw result at [0x4c2c1c].
    virtual void set_palette(Memory& memory, std::uint32_t id) = 0;
    // 0x41913c: the terrain view redraw (TASKS 6.1) - the tiles through 0x4138b0, the things through
    // 0x419880, the clip rectangle through 0x414a54 and, with flag 0, the scroll redraws. The state
    // it leaves behind is ported here (ww1::view_redraw).
    virtual void draw_view(Memory& memory, std::uint32_t flag) = 0;
};

// Mission display methods share the same two save slots with the timer.
class IndexedMissionScreen : public MissionScreen {
public:
    IndexedMissionScreen(const Resources& resources, Blitter& blitter, DrawState& state, const ClipBounds& clip,
                         FrameSurface fetch, NoticeLayers::Resolve display, NoticeMessage notify,
                         StreamIO* stream = nullptr, MidiIO* songs = nullptr)
        : notices(resources, blitter, state, clip, fetch, [this, display](std::uint32_t handle) -> Surface8& {
              if (handle == 0x4c2c35 || handle == 0x4c2cc5) return device.surface(handle);
              return display(handle);
          }, notify, &device), audio(stream), midi(songs) {}
    IndexedMissionScreen(const IndexedMissionScreen&) = delete;
    IndexedMissionScreen& operator=(const IndexedMissionScreen&) = delete;

    // The host can map the archive into game memory only after construction.
    void attach_stream(StreamIO& stream) { audio = &stream; }
    void sound(Memory& m, std::uint32_t track) override {
        const auto result = mission_music(m, audio, midi, track);
        if (result.unported) throw Unmapped{result.unported};
    }
    void buffer_volume(Memory& m, unsigned sound, int volume, unsigned call) {
        if (!audio) throw Unmapped{call};
        m.w32(0x4c2c1c, audio->volume(sound, volume), call + 3);
    }
    void stream_volume(Memory& m, int volume) {
        if (const auto sound = m.u32(0x4c2d74, 0x411631))
            buffer_volume(m, sound, volume, 0x411641);
    }
    void leader_music(Memory& m, unsigned faction) {
        const auto result = ww1::leader_music(m, audio, faction);
        if (result.unported) throw Unmapped{result.unported};
    }
    void erase_layer(Memory& m, std::uint32_t surface, std::uint32_t layer) override {
        notices.erase_layer(m, surface, layer);
    }
    void build_surfaces(Memory& m) override { notices.build_surfaces(m); }
    void draw(Memory& m, std::uint32_t surface, std::uint32_t layer) override {
        notices.draw(m, surface, layer);
    }

protected:
    IndexedNoticeDevice device;

private:
    NoticeLayers notices;
    StreamIO* audio;
    MidiIO* midi;
};

// 0x41468c: EAX left, EDX top, ECX height, EBX width, one stack dword (the blit does not use it).
// Stores the DirectDraw result at [0x4c2c1c] and returns 1 when it is 0.
Passage blit_screen(Memory& memory, MissionScreen& screen, std::uint32_t left, std::uint32_t top,
                    std::uint32_t height, std::uint32_t width, std::uint32_t arg);

// 0x414588: presents the frame. With [0x4b2672] != 0 and bit 0 of [0x542530] set it returns 1 at once
// and writes nothing. Otherwise [0x4c2c10] = 1, the notice is drawn on the layer [0x4c2dae]
// (0x413e30), the windowed Blt or the two full-screen flips run, the result goes to [0x4c2c1c] and,
// when it is 0 and the current layer is visible, the layer advances to ([0x4c2dae] + 1) % [0x4c2dad]
// (a divisor of 0 is the original's divide error: reported at 0x41463a); a visible new layer is
// erased (0x413c40) and marked visible again. [0x4c2c10] is 0 on the way out. Returns 1 when
// [0x4c2c1c] is 0.
Passage present_screen(Memory& memory, MissionScreen& screen);

// 0x41913c(flag): the state the terrain view redraw leaves behind. [0x4b2672] is saved and zeroed
// while the screen draws, then the drawn camera [0x5440e5] / [0x5440e4] goes to the words [0x4b272a]
// / [0x4b272c] and [0x4b2672] is restored.
Passage view_redraw(Memory& memory, MissionScreen& screen, std::uint32_t flag);

// 0x421fe8: the option bytes 0x4b2660..0x4b267a and 0x4b267c..0x4b267d are cleared, except
// [0x4b2663], [0x4b2666] and [0x4b266f], which become 1. [0x4b267b] is left as it was.
void reset_options(Memory& memory);

// 0x422098 (network games, before the loader): [0x4b6e84] = 5, 0x421fe8, then for i = 0..7
// P[i].+2 = P[i].+6 = word [0x6127c8 + 0x2a i], P[i + 1].+0xa = word [0x6127ca + 0x2a i] and
// P[i + 1].+0x76 = byte [0x6127c7 + 0x2a i]; then 0x41f4e8(0) and [0x4b26cc] = 0, or 3750 times
// [0x612766] when that is not 0 (32-bit, computed as the original does).
Passage network_prelude(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report);

// 0x489ab4, the network loader's last call: [0x4ba4b4] = 0 and [0x61a1c0] = 0, then 0x484cc8, which
// returns at once when the DirectPlay object [0x4ba490] is 0 and otherwise continues into DirectPlay
// (reported at 0x484cde; TASKS 6.5).
Passage network_map_tail(Memory& memory);

// The memory the driver needs. `tables` is loaded by the driver and mapped into `memory`; every other
// region the path reads must already be mapped by the caller. `maps` is the 0x4800-byte pass-map
// block at 0x57a990 (the routines take it as a span). `minimap` receives 0x4216fc's drawing.
struct MissionStart {
    Memory& memory;
    LevelTables& tables;
    const Resources& resources;
    Heap& heap;
    std::span<std::uint8_t> maps;
    WatcomRand& rand;
    MissionScreen* screen = nullptr;
    Surface8* minimap = nullptr;
    std::span<const std::uint8_t> level_file;  // LEVELS.DAT, or the .LVL file of a network game
    std::uint8_t level = 1;                    // AL at 0x41f64c
    std::function<void()> pump;                // 0x4157a4, once per thing in 0x447058's phases 2 and 3
    MessageSink report;                        // 0x41051c with a RES.000 message
    PlayerMessageSink missing;                 // 0x41051c with (level, message, player)
    ErrorSink level_error;                     // 0x41051c from the level loader (a formatted string)
};

struct MissionStartResult {
    bool quit = false;           // an error reporter asked to quit (the original leaves the process)
    std::uint32_t unported = 0;  // the original address the path reached and the port does not cover
};

// 0x41f64c. A network game ([0x4b66ec] == 1) stops at the DirectPlay handshake 0x48977c (0x41fc83;
// TASKS 6.5) with everything before it done.
MissionStartResult start_mission(MissionStart& mission, bool map_level_tables = true);

}  // namespace ww1
