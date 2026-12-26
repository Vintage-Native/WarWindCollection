// Frame drawing: WW.EXE 0x4138b0 with the clip 0x411a34, the colour key 0x412e60 and the DirectDraw
// path of the blit 0x412fe0 (docs/ww1/memory-map.md, "Resources and graphics").
//
// The original calls DirectDraw surface methods; the port makes the same calls through Blitter.
// SoftwareBlitter performs them on 8-bit surfaces as DirectDraw documents them (inferred: the pixel
// effect is DirectDraw's, not WW.EXE's; TASKS 0.5 confirms it at runtime). checks/ww1/check-sprites.py
// compares the calls, with their arguments, against the original's.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <vector>

namespace ww1 {

struct Rect {  // Win32 RECT: right and bottom exclusive
    std::int32_t left = 0, top = 0, right = 0, bottom = 0;
};

// 0x4c2120: x min, x max, y min, y max, all inclusive (set by 0x41454b to 0, width - 1, 0, height - 1).
struct ClipBounds {
    std::int32_t x_min = 0, x_max = 0, y_min = 0, y_max = 0;
};

// 0x411a34(src, dst, clip, flags): trims dst to the clip and src by the same amounts; with flag 2
// (mirrored) the horizontal trims come off the other side of src.
void clip_rects(Rect& src, Rect& dst, const ClipBounds& clip, std::uint32_t flags);

struct Surface8 {
    std::int32_t width = 0, height = 0;
    std::vector<std::uint8_t> pixels;  // width bytes per row
    bool has_source_key = false;
    std::uint32_t source_key = 0;      // DDCOLORKEY low value (low and high are equal here)
};

constexpr std::int32_t kNoColourKey = static_cast<std::int32_t>(0x887600d7U);    // DDERR_NOCOLORKEY
constexpr std::int32_t kInvalidRect = static_cast<std::int32_t>(0x88760096U);    // DDERR_INVALIDRECT
constexpr std::int32_t kUnsupported = static_cast<std::int32_t>(0x80004001U);    // DDERR_UNSUPPORTED
constexpr std::uint32_t kBltFastWait = 0x10, kBltFastSourceKey = 0x1;              // DDBLTFAST_*
constexpr std::uint32_t kBltWait = 0x1000000, kBltDdfx = 0x800, kBltKeySource = 0x8000;  // DDBLT_*
constexpr std::uint32_t kFxMirrorLeftRight = 2, kFxMirrorUpDown = 4, kFxRotate180 = 0x10;  // DDBLTFX_*

// The DirectDraw surface methods WW.EXE's drawing calls; results are HRESULTs.
class Blitter {
public:
    virtual ~Blitter() = default;
    virtual std::int32_t get_colour_key(Surface8& surface, std::uint32_t& key) = 0;  // GetColorKey(SRCBLT)
    virtual std::int32_t set_colour_key(Surface8& surface, std::uint32_t key) = 0;   // SetColorKey(SRCBLT)
    virtual std::int32_t blt_fast(Surface8& dst, std::int32_t x, std::int32_t y, Surface8& src, const Rect& src_rect,
                                  std::uint32_t trans) = 0;
    virtual std::int32_t blt(Surface8& dst, const Rect& dst_rect, Surface8& src, const Rect& src_rect,
                             std::uint32_t flags, std::uint32_t fx) = 0;
};

class SoftwareBlitter final : public Blitter {
public:
    // Surface DC, cosmetic pen and LineTo. The GDI clip excludes right and bottom.
    void line_to(Surface8& dst, Rect clip, int x, int y, int end_x, int end_y, std::uint8_t index);
    std::int32_t get_colour_key(Surface8& surface, std::uint32_t& key) override;
    std::int32_t set_colour_key(Surface8& surface, std::uint32_t key) override;
    std::int32_t blt_fast(Surface8& dst, std::int32_t x, std::int32_t y, Surface8& src, const Rect& src_rect,
                          std::uint32_t trans) override;
    std::int32_t blt(Surface8& dst, const Rect& dst_rect, Surface8& src, const Rect& src_rect, std::uint32_t flags,
                     std::uint32_t fx) override;
};

class Memory;
struct DrawState {
    ClipBounds clip;                   // 0x4c2120
    std::int16_t mirror_axis = -1;     // the word at 0x4b25a8 (read as [0x4b25a6] >> 16)
    bool skip_drawing = false;         // [0x4b2672] != 0 and [0x542530] bit 0: 0x4138b0 returns 1
    std::int32_t last_result = 0;      // [0x4c2c1c], the last DirectDraw result many routines store
    const Memory* blend_memory = nullptr;  // lookup pointer at 0x4c2b24
    bool ignore_blit_errors = false;   // [0x4c2c14]: a failed blit still returns 1
};

// The background save 0x4138b0 makes when given one: +0x00 surface, +0x70 dst rect, +0x80 src rect.
struct SaveUnder {
    Surface8* surface = nullptr;
    Rect dst, src;
};

// When a path the port does not cover is reached, `unported` names its original address.
struct DrawResult {
    std::int32_t value = 0;
    std::uint32_t unported = 0;
};

// 0x4135e4(id, frame): the frame's surface, made and cached on first use (it may store
// state.last_result as the original's 0x412dc8 does); null on failure.
using FrameSurface = std::function<Surface8*(std::uint32_t id, std::int32_t frame, DrawState& state)>;


class Heap;
class Resources;

// Indexed DirectDraw success path. The original list and frame arrays live
// in game memory. Each occupied array slot doubles as its portable handle.
class FrameCache {
public:
    FrameCache(Memory& m, Heap& h, const Resources& r) : memory(m), heap(h), resources(r) {}
    FrameCache(const FrameCache&) = delete;
    FrameCache& operator=(const FrameCache&) = delete;
    Surface8* operator()(std::uint32_t id, std::int32_t frame, DrawState& state);
    void clear();  // 0x4134c4
    std::uint32_t last_caps() const { return caps; }
    std::uint32_t releases() const { return released; }

private:
    std::uint32_t node(std::uint32_t id);
    Memory& memory;
    Heap& heap;
    const Resources& resources;
    std::map<std::uint32_t, Surface8> surfaces;
    std::uint32_t caps = 0, released = 0;
};

// 0x412e60(surface, key).
DrawResult set_source_key(Blitter& blitter, DrawState& state, Surface8& surface, std::uint32_t key);

// 0x412fe0(src, src rect, dst, dst rect; flags, keyed): 1 on success or when errors are ignored.
DrawResult blit(Blitter& blitter, const DrawState& state, Surface8& src, const Rect& src_rect, Surface8* dst,
                const Rect& dst_rect, std::uint32_t flags, bool keyed);

// 0x4138b0(id, frame, x, y; flags, dst, save, key): `entry` is resource `id`'s entry (0x41094c).
// key < 0: no colour key. Returns 1 when the draw left [0x4c2c1c] at 0, else 0.
DrawResult draw_frame(Blitter& blitter, DrawState& state, const FrameSurface& surfaces,
                      std::span<const std::uint8_t> entry, std::uint32_t id, std::int32_t frame, std::int32_t x,
                      std::int32_t y, std::uint32_t flags, Surface8* dst, SaveUnder* save, std::int32_t key);

}  // namespace ww1
