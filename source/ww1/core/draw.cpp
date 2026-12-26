#include <cstring>
#include <cstdlib>
#include "core/draw.hpp"

#include <optional>

#include "core/graphics.hpp"
#include "core/heap.hpp"
#include "core/resources.hpp"

namespace ww1 {

// Software surface DC for 0x414720. LineTo omits the endpoint. Keep the
// error term for the whole segment when it starts outside the clip.
// Native GDI tie breaking still needs a Windows comparison (0.5).
void SoftwareBlitter::line_to(Surface8& dst, Rect clip, int x, int y, int end_x, int end_y,
                              std::uint8_t index) {
    const int dx = std::abs(end_x - x), dy = std::abs(end_y - y);
    const int step_x = x < end_x ? 1 : -1, step_y = y < end_y ? 1 : -1;
    int error = dx - dy;
    while (x != end_x || y != end_y) {
        if (x >= clip.left && x < clip.right && y >= clip.top && y < clip.bottom &&
            x >= 0 && x < dst.width && y >= 0 && y < dst.height)
            dst.pixels[std::size_t(y) * dst.width + x] = index;
        const auto twice = 2 * error;
        if (twice > -dy) { error -= dy; x += step_x; }
        if (twice < dx) { error += dx; y += step_y; }
    }
}

// 0x413538. The full id is compared before archive/index decoding.
std::uint32_t FrameCache::node(std::uint32_t id) {
    const auto head = memory.u32(0x4c2940, 0x413546);
    memory.w32(0x4c2944, memory.u32(0x4c2944, 0x41353f) + 1, 0x41354c);
    for (auto p = head; p; p = memory.u32(p + 8, 0x413569)) {
        if (memory.u32(p, 0x41355a) == id) return p;
        memory.w32(0x4c294c, memory.u32(0x4c294c, 0x413562) + 1, 0x41356c);
    }
    auto allocate = [&](std::uint32_t size) {
        const auto block = calloc_41056c(memory, heap, size);
        if (block.unported) throw Unmapped{block.unported};
        return block.value;
    };
    const auto p = allocate(14);
    memory.w32(p + 8, 0, 0x413580);
    memory.w32(p, id, 0x413589);
    const auto count = d3gr_frame_count(resources.entry(id));
    if (!count) throw Unmapped{0x413592};
    memory.w16(p + 12, *count, 0x413598);
    memory.w32(p + 4, allocate(*count * 4u), 0x4135b1);
    if (!head) {
        memory.w32(0x4c2948, p, 0x4135b8);
        memory.w32(0x4c2940, p, 0x4135be);
    } else {
        memory.w32(memory.u32(0x4c2948, 0x4135c6) + 8, p, 0x4135cb);
        memory.w32(0x4c2948, p, 0x4135ce);
        memory.w32(p + 8, 0, 0x4135d4);
    }
    return p;
}

// 0x4135e4. The draw callers have already rejected out-of-range frames.
Surface8* FrameCache::operator()(std::uint32_t id, std::int32_t frame, DrawState& state) {
    const auto p = node(id);
    const auto slot = memory.u32(p + 4, 0x4135fa) + 4u * frame;
    if (const auto handle = memory.u32(slot, 0x4135fd)) {
        const auto it = surfaces.find(handle);
        if (it == surfaces.end()) throw Unmapped{0x413701};
        return &it->second;
    }
    const auto entry = resources.entry(id);
    const auto f = d3gr_frame(entry, frame);
    if (!f) return nullptr;
    caps = memory.u32(0x4b25fc, 0x4136a1);
    if (entry[5] & 0x80) caps |= 0x800;
    else if (entry[6] & 1) caps |= 0x4000;
    if (!memory.u32(0x4c2b28, 0x4136b7)) throw Unmapped{0x4136c6};
    auto& surface = surfaces[slot];
    surface.width = f->width;
    surface.height = f->height;
    state.last_result = 0;
    memory.w32(0x4c2c1c, 0, 0x4136d0);
    // 0x412dc8 copies width bytes per row. Surface8 has pitch == width.
    memory.w32(0x4c2c1c, 0, 0x412dee);
    surface.pixels.assign(f->pixels.begin(), f->pixels.end());
    memory.w32(0x4c2c1c, 0, 0x412e4f);
    memory.w32(slot, slot, 0x4136fc);
    return &surface;
}

// 0x4134c4 walks the list, 0x413480 releases a node's surfaces in frame order.
void FrameCache::clear() {
    for (auto p = memory.u32(0x4c2940, 0x4134c6); p;) {
        const auto next = memory.u32(p + 8, 0x4134d4);
        const auto count = static_cast<std::int32_t>(memory.u32(p + 10, 0x4134a4)) >> 16;
        const auto table = memory.u32(p + 4, 0x4134ae);
        for (int i = 0; i < count; ++i) {
            if (const auto handle = memory.u32(table + 4u * i, 0x413492)) {
                if (!surfaces.erase(handle)) throw Unmapped{0x41349d};
                ++released;
            }
        }
        heap.free(table);
        heap.free(p);
        p = next;
    }
    memory.w32(0x4c2948, 0, 0x4134e4);
    memory.w32(0x4c2940, 0, 0x4134ea);
}

void clip_rects(Rect& src, Rect& dst, const ClipBounds& clip, std::uint32_t flags) {
    const bool mirrored = flags & 2;
    std::int32_t excess = clip.x_min - dst.left;  // 0x411a3d
    if (excess > 0) {
        dst.left += excess;
        if (mirrored) src.right -= excess; else src.left += excess;
    }
    excess = dst.right - clip.x_max - 1;  // 0x411a59
    if (excess > 0) {
        dst.right -= excess;
        if (mirrored) src.left += excess; else src.right -= excess;
    }
    excess = clip.y_min - dst.top;  // 0x411a74
    if (excess > 0) {
        dst.top += excess;
        src.top += excess;
    }
    excess = dst.bottom - clip.y_max - 1;  // 0x411a89
    if (excess > 0) {
        src.bottom -= excess;
        dst.bottom -= excess;
    }
}

DrawResult set_source_key(Blitter& blitter, DrawState& state, Surface8& surface, std::uint32_t key) {
    std::uint32_t current = 0;
    state.last_result = blitter.get_colour_key(surface, current);  // 0x412e72
    if (state.last_result != 0 && state.last_result != kNoColourKey)
        return {0, 0x412e81};  // compares an uninitialised key
    if (state.last_result == kNoColourKey || key != current)
        state.last_result = blitter.set_colour_key(surface, key);  // 0x412e96
    return {};
}

DrawResult blit(Blitter& blitter, const DrawState& state, Surface8& src, const Rect& src_rect, Surface8* dst,
                const Rect& dst_rect, std::uint32_t flags, bool keyed) {
    // 0x412fe0, EAX/EDX source and rect, EBX/ECX destination and rect,
    // stacked flags and key switch, RET 8. Both surfaces are already in memory.
    if ((flags == 0x90000000u || flags == 0x90000002u) && state.blend_memory) {
        const auto table = state.blend_memory->u32(0x4c2b24, 0x413025);
        if (!table) return {0, 0x4131a2};
        const int width = dst_rect.right - dst_rect.left, height = dst_rect.bottom - dst_rect.top;
        const bool mirror = flags & 2;
        const int start = mirror ? src_rect.right : src_rect.left;
        if (!dst || width <= 0 || height <= 0 || dst_rect.left < 0 || dst_rect.top < 0 ||
            dst_rect.right > dst->width || dst_rect.bottom > dst->height ||
            src_rect.top < 0 || src_rect.top + height > src.height ||
            (mirror ? start > src.width || start < width - 1 : start < 0 || start + width > src.width))
            return {0, 0x413043};
        // 0x44a50c / 0x44a53c, AH source, AL destination. The mirror
        // starts at the exclusive right edge, including the next row's byte.
        for (int y = 0; y < height; ++y) {
            const auto row = (src_rect.top + y) * src.width + start;
            for (int x = 0; x < width; ++x) {
                const auto index = static_cast<unsigned>(row + (mirror ? -x : x));
                if (index == src.pixels.size()) continue;  // zero tail of the probe allocation
                const auto colour = src.pixels[index];
                auto& pixel = dst->pixels[(dst_rect.top + y) * dst->width + dst_rect.left + x];
                if (colour) pixel = state.blend_memory->u8(table + 256 * colour + pixel, mirror ? 0x44a54a : 0x44a51a);
            }
        }
        return {1, 0};
    }
    if (flags & 0x80000000U) return {0, 0x413009};
    std::int32_t result = 0;
    if (flags == 0) {
        if (!dst) return {1, 0};  // 0x413352: no call, success
        result = blitter.blt_fast(*dst, dst_rect.left, dst_rect.top, src, src_rect,
                                  kBltFastWait | (keyed ? kBltFastSourceKey : 0));  // 0x41338b
    } else {
        if (!dst) return {0, 0x4133e1};  // calls through a null surface
        result = blitter.blt(*dst, dst_rect, src, src_rect, kBltWait | kBltDdfx | (keyed ? kBltKeySource : 0),
                             flags);  // 0x4133e1, DDBLTFX.dwDDFX = flags
    }
    return {result == 0 || state.ignore_blit_errors ? 1 : 0, 0};
}

DrawResult draw_frame(Blitter& blitter, DrawState& state, const FrameSurface& surfaces,
                      std::span<const std::uint8_t> entry, std::uint32_t id, std::int32_t frame, std::int32_t x,
                      std::int32_t y, std::uint32_t flags, Surface8* dst, SaveUnder* save, std::int32_t key) {
    if (state.skip_drawing) return {1, 0};
    const std::optional<D3GRFrame> f = d3gr_frame(entry, frame);  // 0x4138de-0x41390a
    if (!f) return {0, 0};
    if (state.mirror_axis != -1 && (flags & 2)) {  // 0x413910: mirror about the axis
        const std::int32_t middle = f->width / 2 + f->x;
        x += 2 * (state.mirror_axis - middle);
    }
    Rect dst_rect{x + f->x, y + f->y, 0, 0};
    dst_rect.right = dst_rect.left + f->width;
    dst_rect.bottom = dst_rect.top + f->height;
    Rect src_rect{0, 0, f->width, f->height};
    clip_rects(src_rect, dst_rect, state.clip, flags);
    if (src_rect.bottom <= src_rect.top || src_rect.right <= src_rect.left) return {0, 0};

    Surface8* surface = surfaces(id, frame, state);  // 0x4139d7
    if (!surface) return {0, 0};
    if (key >= 0) {
        const DrawResult keyed = set_source_key(blitter, state, *surface, static_cast<std::uint32_t>(key));
        if (keyed.unported) return keyed;
    }
    if (save) {  // 0x4139f5: keep what lies under the frame
        save->dst = dst_rect;
        save->src = src_rect;
        if (!dst) return {0, 0x413a2c};  // the save blit reads through a null surface
        const DrawResult saved = blit(blitter, state, *dst, dst_rect, save->surface, src_rect, 0, false);
        if (saved.unported) return saved;
    }
    const DrawResult drawn = blit(blitter, state, *surface, src_rect, dst, dst_rect, flags, key >= 0);  // 0x413a52
    if (drawn.unported) return drawn;
    return {state.last_result == 0 ? 1 : 0, 0};  // 0x413a57
}

namespace {

bool inside(const Surface8& s, const Rect& r) {
    return r.left >= 0 && r.top >= 0 && r.right <= s.width && r.bottom <= s.height && r.left <= r.right &&
           r.top <= r.bottom;
}

}  // namespace

std::int32_t SoftwareBlitter::get_colour_key(Surface8& surface, std::uint32_t& key) {
    if (!surface.has_source_key) return kNoColourKey;
    key = surface.source_key;
    return 0;
}

std::int32_t SoftwareBlitter::set_colour_key(Surface8& surface, std::uint32_t key) {
    surface.has_source_key = true;
    surface.source_key = key;
    return 0;
}

std::int32_t SoftwareBlitter::blt_fast(Surface8& dst, std::int32_t x, std::int32_t y, Surface8& src,
                                       const Rect& src_rect, std::uint32_t trans) {
    const Rect dst_rect{x, y, x + src_rect.right - src_rect.left, y + src_rect.bottom - src_rect.top};
    if (!inside(src, src_rect) || !inside(dst, dst_rect)) return kInvalidRect;
    if (&src == &dst && !(trans & kBltFastSourceKey)) {
        const int height = src_rect.bottom - src_rect.top;
        for (int i = 0; i < height; ++i) {
            const int row = y > src_rect.top ? height - i - 1 : i;
            std::memmove(dst.pixels.data() + (y + row) * dst.width + x,
                         src.pixels.data() + (src_rect.top + row) * src.width + src_rect.left,
                         src_rect.right - src_rect.left);
        }
        return 0;
    }
    const bool keyed = (trans & kBltFastSourceKey) && src.has_source_key;
    for (std::int32_t row = 0; row < src_rect.bottom - src_rect.top; ++row) {
        for (std::int32_t column = 0; column < src_rect.right - src_rect.left; ++column) {
            const std::uint8_t pixel = src.pixels[(src_rect.top + row) * src.width + src_rect.left + column];
            if (keyed && pixel == (src.source_key & 0xff)) continue;
            dst.pixels[(y + row) * dst.width + x + column] = pixel;
        }
    }
    return 0;
}

std::int32_t SoftwareBlitter::blt(Surface8& dst, const Rect& dst_rect, Surface8& src, const Rect& src_rect,
                                  std::uint32_t flags, std::uint32_t fx) {
    const std::int32_t width = dst_rect.right - dst_rect.left, height = dst_rect.bottom - dst_rect.top;
    if (!inside(src, src_rect) || !inside(dst, dst_rect)) return kInvalidRect;
    // Only the effects WW.EXE asks for (mirror flag 2 from 0x4138b0, 0x10 at 0x47ec7e), without stretching.
    if (width != src_rect.right - src_rect.left || height != src_rect.bottom - src_rect.top ||
        (fx & ~(kFxMirrorLeftRight | kFxMirrorUpDown | kFxRotate180)) != 0)
        return kUnsupported;
    if (fx & kFxRotate180) fx ^= kFxRotate180 | kFxMirrorLeftRight | kFxMirrorUpDown;  // both mirrors
    const bool keyed = (flags & kBltKeySource) && src.has_source_key;
    for (std::int32_t row = 0; row < height; ++row) {
        const std::int32_t from_row = (fx & kFxMirrorUpDown) ? src_rect.bottom - 1 - row : src_rect.top + row;
        for (std::int32_t column = 0; column < width; ++column) {
            const std::int32_t from_column =
                (fx & kFxMirrorLeftRight) ? src_rect.right - 1 - column : src_rect.left + column;
            const std::uint8_t pixel = src.pixels[from_row * src.width + from_column];
            if (keyed && pixel == (src.source_key & 0xff)) continue;
            dst.pixels[(dst_rect.top + row) * dst.width + dst_rect.left + column] = pixel;
        }
    }
    return 0;
}

}  // namespace ww1
