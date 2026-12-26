// The notice 0x413eb8 shows: its state at 0x4c2c24..0x4c2d6a and the frame measurement 0x411954.
// The three routines that touch DirectDraw surfaces (0x413c40, 0x413ab4, 0x413e30) are called through
// NoticeScreen; without a screen, show_notice reports the routine's own address as unported.
// checks/ww1/check-notice.py compares this with the original, with those three routines stubbed there.
#pragma once

#include <cstdint>
#include <functional>

#include "core/draw.hpp"
#include "core/passability.hpp"
#include "core/resources.hpp"

namespace ww1 {

// One method per original routine. The arguments are the registers it is called with; the memory is
// the notice state the routines read and write.
class NoticeScreen {
public:
    virtual ~NoticeScreen() = default;
    // 0x413c40: EAX surface, EDX layer (0 or 1). When the layer is visible ([0x4c2d55 + layer] != 0)
    // and the counter [0x4c2c24] is above 0, blits the saved background back over the notice (0x412fe0
    // from the surface at 0x4c2c35 + 0x90 * layer, source rect at +0x80, destination rect at +0x70),
    // then clears the layer's visible byte.
    virtual void erase_layer(Memory& memory, std::uint32_t surface, std::uint32_t layer) = 0;
    // 0x413ab4: no arguments. When [0x4c2c35] is not 0, releases the two layer surfaces (clearing the
    // visible bytes 0x4c2d55 and 0x4c2d56), then makes new ones sized to the widest and tallest frame
    // of [0x4c2d5c]..[0x4c2d60] in resource [0x4c2c2d] (two DDSURFACEDESC at 0x4c2c39 and 0x4c2cc9, the
    // surfaces at 0x4c2c35 and 0x4c2cc5, the last DirectDraw result at 0x4c2c1c). Nothing is made when
    // the first frame is outside the entry's frame count.
    virtual void build_surfaces(Memory& memory) = 0;
    // 0x413e30: EAX surface, EDX layer. When the counter is above 0, advances the animation (0x413c98:
    // [0x4c2c31], [0x4c2d58], [0x4c2d64], [0x4c2d65], [0x4c2d66], the frame words at 0x4c2c29, and a
    // completion message [0x4b25a4](0x1404, 0, 0) on the final repeat), draws the frame (0x413710)
    // at (x - width, y - height) of the screen position 0x4c2c25 / 0x4c2c27, and marks the layer
    // visible ([0x4c2d55 + layer] = 1).
    virtual void draw(Memory& memory, std::uint32_t surface, std::uint32_t layer) = 0;
};

// 0x411954: EAX resource id, EDX frame, EBX destination. Writes the frame's width at [EBX] and its
// height at [EBX + 2] as words, both 0 first; they stay 0 when the id is 0, when the entry's flags lack
// 0x1000 (byte +5 bit 0x10), or when the frame is not in 0..count-1 (signed compares against the
// zero-extended word at +0x18). The two bytes come from the per-frame table at entry + [+0x10].
// EAX is the height in its low 16 bits with the entry address's high half above it (no caller reads
// it); a read outside the entry's archive is reported at the instruction that made it.
Passage notice_frame_size(Memory& memory, const Resources& resources, std::uint32_t id, std::uint32_t frame,
                          std::uint32_t at);

// 0x413c98 takes no arguments and returns 1 when a frame step was due.
// The handler at [0x4b25a4] receives EAX, EDX and EBX after measurement.
using NoticeMessage = std::function<Passage(std::uint32_t, std::uint32_t, std::uint32_t)>;
Passage advance_notice(Memory& memory, const Resources& resources, const NoticeMessage& message);

// DirectDraw methods used by 0x413ab4. CreateSurface writes its handle through
// the supplied output address and returns the HRESULT.
class NoticeDevice {
public:
    virtual ~NoticeDevice() = default;
    virtual void release(std::uint32_t handle) = 0;
    virtual std::int32_t create(Memory&, std::uint32_t dd, std::uint32_t descriptor,
                                std::uint32_t output, std::uint32_t outer) = 0;
};

// Indexed save surfaces for the two 0x413ab4 output slots. Their addresses
// serve as opaque handles in the portable screen implementation.
class IndexedNoticeDevice final : public NoticeDevice {
public:
    void release(std::uint32_t handle) override;
    std::int32_t create(Memory&, std::uint32_t dd, std::uint32_t descriptor,
                        std::uint32_t output, std::uint32_t outer) override;
    Surface8& surface(std::uint32_t handle);

private:
    Surface8 layers[2];
};

// 0x413c40 and 0x413e30 on existing surfaces. The resolver maps original handles
// to indexed surfaces. The notice uses the clip copy at 0x4c2130.
class NoticeLayers : public NoticeScreen {
public:
    using Resolve = std::function<Surface8&(std::uint32_t)>;
    NoticeLayers(const Resources& res, Blitter& b, DrawState& ds, const ClipBounds& clip,
                 FrameSurface fetch, Resolve lookup, NoticeMessage notify, NoticeDevice* dd = nullptr)
        : resources(res), blitter(b), state(ds), notice_clip(clip), frames(fetch), resolve(lookup), message(notify),
          device(dd) {}
    void erase_layer(Memory&, std::uint32_t surface, std::uint32_t layer) override;
    void draw(Memory&, std::uint32_t surface, std::uint32_t layer) override;
    void build_surfaces(Memory&) override;

private:
    void draw_saved(Memory&, std::uint32_t id, std::int32_t frame, int x, int y,
                    std::uint32_t surface, std::uint32_t slot);
    const Resources& resources;
    Blitter& blitter;
    DrawState& state;
    ClipBounds notice_clip;
    FrameSurface frames;
    Resolve resolve;
    NoticeMessage message;
    NoticeDevice* device;
};

// 0x413dc0, shared by the timer and WM_MOUSEMOVE.
Passage redraw_notice(Memory&, NoticeScreen*);

// 0x410b5d through 0x410b6b, including the conditional redraw at 0x413dc0.
Passage tick_notice(Memory& memory, const Resources& resources, const NoticeMessage& message, NoticeScreen* screen);

// 0x413eb8: EAX resource id, EDX first frame, EBX last frame, ECX repeat count, one stack byte mode
// (the caller cleans it). Stores the notice's state, measures the first frame, asks the screen to
// build the layers, and draws only when the counter [0x4c2c24] was 1 on entry (it is taken down by one
// and put back). EAX on return is what the last screen routine left.
Passage show_notice(Memory& memory, const Resources& resources, std::uint32_t id, std::uint32_t first,
                    std::uint32_t last, std::uint32_t repeat, std::uint8_t mode, NoticeScreen* screen);

// 0x413fc8: hides the notice. When the counter [0x4c2c24] is 1 and the game is not windowed
// ([0x4c2bf4] == 0), the layer [0x4c2dae] ^ 1 is erased through the screen (0x413c40); the counter is
// then decremented as a byte, so it wraps. Returns 0 (the original leaves EAX = [0x4c2c04]).
Passage hide_notice(Memory& memory, NoticeScreen* screen);

// 0x413ff8: shows the notice again. When the counter is 0 or negative as a signed byte it is
// incremented; when it reaches 1 and the game is not windowed, the layer [0x4c2dae] ^ 1 is drawn
// (0x413e30). Returns 0.
Passage resume_notice(Memory& memory, NoticeScreen* screen);

// 0x41f64c's instructions 0x41fc8d-0x41fca9, the closing notice at the end of mission start (right
// after ww1::clear_4b99e0): push 0 (mode), ECX = -1 (repeat), EAX = [0x4b342e] - 0x7ffeff47
// (0x800100b9 + the local side byte), EBX = EDX = 0 (first and last frame), 0x413eb8, and the pushed
// byte is dropped.
Passage start_closing_notice(Memory& memory, const Resources& resources, NoticeScreen* screen);

}  // namespace ww1
