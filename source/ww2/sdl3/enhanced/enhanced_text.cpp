#include "sdl3/enhanced/enhanced_text.hpp"

#include "core/enhanced/catalog.hpp"
#include "core/enhanced/stand_in.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ww2 {

namespace {

constexpr const char* kFontFile = "Exo2[wght].ttf";

// System fonts tried, in order, for characters Exo 2 does not have.
const char* const kFallbacks[] = {
#if defined(_WIN32)
    "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/YuGothR.ttc",
    "C:/Windows/Fonts/malgun.ttf", "C:/Windows/Fonts/arialuni.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/System/Library/Fonts/AppleSDGothicNeo.ttc", "/System/Library/Fonts/Supplemental/Arial.ttf",
#else
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
#endif
};

uint32_t rgb_of(const Palette& p, uint8_t index) {
    return (uint32_t{p.rgb[index * 3u]} << 16) | (uint32_t{p.rgb[index * 3u + 1]} << 8) | p.rgb[index * 3u + 2];
}

uint64_t glyph_key(uint32_t slot, uint32_t code, int32_t x, int32_t y) {
    return (uint64_t{slot} << 56) | (uint64_t{code & 0xffffu} << 40) |
           (uint64_t{static_cast<uint32_t>(x + 0x8000) & 0xffffu} << 16) | (static_cast<uint32_t>(y + 0x8000) & 0xffffu);
}

void append_utf8(std::string& out, uint32_t u) {
    if (u < 0x80) {
        out += static_cast<char>(u);
    } else if (u < 0x800) {
        out += static_cast<char>(0xc0 | (u >> 6));
        out += static_cast<char>(0x80 | (u & 0x3f));
    } else {
        out += static_cast<char>(0xe0 | (u >> 12));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (u & 0x3f));
    }
}

int32_t round_px(float v) { return static_cast<int32_t>(std::lround(v)); }

}  // namespace

std::optional<std::filesystem::path> EnhancedText::find_font() {
    std::vector<std::filesystem::path> dirs;
    if (const char* base = SDL_GetBasePath()) {
        const std::filesystem::path b(base);
        dirs = {b / "fonts", b / ".." / "Resources" / "fonts", b / ".." / "assets" / "fonts",
                b / ".." / ".." / "assets" / "fonts"};
    }
    dirs.emplace_back(std::filesystem::path("assets") / "fonts");
    for (const auto& d : dirs) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(d / kFontFile, ec)) return d / kFontFile;
    }
    return std::nullopt;
}

EnhancedText::EnhancedText(SDL_Renderer* renderer) : renderer_(renderer) {
    const auto path = find_font();
    if (!path || !TTF_Init()) return;  // text stays bitmap
    font_ = TTF_OpenFont(path->string().c_str(), 100.0f);
    if (!font_) {
        TTF_Quit();
        return;
    }
    TTF_SetFontHinting(font_, TTF_HINTING_LIGHT);
    int minx = 0, maxx = 0, miny = 0, maxy = 0, advance = 0;
    if (TTF_GetGlyphMetrics(font_, 'H', &minx, &maxx, &miny, &maxy, &advance) && maxy > 0)
        cap_ratio_ = static_cast<float>(maxy) / 100.0f;
    size_ = 100.0f;
    for (const char* f : kFallbacks) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(f, ec)) continue;
        if (TTF_Font* fb = TTF_OpenFont(f, 100.0f)) {
            TTF_SetFontHinting(fb, TTF_HINTING_LIGHT);
            if (TTF_AddFallbackFont(font_, fb)) fallbacks_.push_back(fb);
            else TTF_CloseFont(fb);
        }
    }
    previous_ = g_canvas_observer;
    g_canvas_observer = this;
}

EnhancedText::~EnhancedText() {
    if (!font_) return;
    if (g_canvas_observer == this) g_canvas_observer = previous_;
    clear_cache();
    TTF_ClearFallbackFonts(font_);
    for (TTF_Font* fb : fallbacks_) TTF_CloseFont(fb);
    TTF_CloseFont(font_);
    TTF_Quit();
}

uint8_t EnhancedText::font_slot(const std::vector<uint8_t>& font) {
    const auto same = [&](const std::vector<uint8_t>& raw) {
        return raw.size() == font.size() && std::memcmp(raw.data(), font.data(), raw.size()) == 0;
    };
    if (auto it = by_data_.find(font.data()); it != by_data_.end()) {
        if (it->second != 0 && same(slots_[it->second - 1u]->raw)) return it->second;
        if (it->second == 0 && std::any_of(rejected_.begin(), rejected_.end(), same)) return 0;
    }
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (same(slots_[i]->raw)) return by_data_[font.data()] = static_cast<uint8_t>(i + 1);
    }
    if (std::any_of(rejected_.begin(), rejected_.end(), same)) return by_data_[font.data()] = 0;

    auto parsed = enhanced::BitmapFont::parse(font);
    // The plane keeps 6 bits for a pixel's place in its cell.
    bool fits = parsed.has_value() && parsed->line_height > 0 && parsed->line_height <= 63 && slots_.size() < 127;
    if (fits) {
        for (const auto& g : parsed->glyphs) {
            if (g && (g->gx + g->width > 63 || g->gy + g->height > 63 || g->advance > 63)) fits = false;
        }
    }
    if (!fits) {
        rejected_.push_back(font);
        return by_data_[font.data()] = 0;
    }
    auto s = std::make_unique<Slot>();
    s->raw = font;
    s->font = std::move(*parsed);
    // Baseline and capital height from the main-colour rows of a capital.
    s->baseline = s->font.line_height * 3 / 4;
    int32_t cap_height = s->font.line_height / 2;
    for (uint8_t c : {uint8_t{'H'}, uint8_t{'E'}, uint8_t{'I'}, uint8_t{'A'}}) {
        const auto& g = s->font.glyphs[c];
        if (!g) continue;
        int32_t top = -1, bottom = -1;
        for (int32_t y = 0; y < g->height; ++y) {
            for (int32_t x = 0; x < g->width; ++x) {
                if (g->pixels[static_cast<size_t>(y * g->width + x)] != s->font.main_colour) continue;
                if (top < 0) top = y;
                bottom = y;
            }
        }
        if (top < 0) continue;
        s->baseline = g->gy + bottom + 1;
        cap_height = bottom - top + 1;
        break;
    }
    // Exo 2 as wide on average as the game font, so laid-out text keeps its
    // extent; at least as tall in the capitals, and short enough for the line.
    const float min_size = static_cast<float>(cap_height) / cap_ratio_;
    const float max_size = std::max(min_size, static_cast<float>(s->font.line_height) * 0.78f / cap_ratio_);
    s->size = min_size;
    static constexpr char kSample[] = "The quick brown fox jumps over the lazy dog. PACK MY BOX WITH FIVE DOZEN JUGS 0123456789";
    std::string sample;
    int32_t bitmap_width = 0;
    for (const char ch : kSample) {
        if (ch == 0) break;
        const auto& g = s->font.glyphs[static_cast<uint8_t>(ch)];
        if (!g) continue;
        sample += ch;
        bitmap_width += g->advance;
    }
    set_size(100.0f);
    int w = 0, h = 0;
    if (!sample.empty() && TTF_GetStringSize(font_, sample.data(), sample.size(), &w, &h) && w > 0)
        s->size = std::clamp(100.0f * static_cast<float>(bitmap_width) / static_cast<float>(w), min_size, max_size);
    slots_.push_back(std::move(s));
    return by_data_[font.data()] = static_cast<uint8_t>(slots_.size());
}

EnhancedText::Plane* EnhancedText::plane(const Canvas8& c, bool create) {
    auto it = planes_.find(c.pixels.data());
    if (it != planes_.end() && (it->second.width != c.width || it->second.height != c.height)) {
        planes_.erase(it);
        it = planes_.end();
    }
    if (it == planes_.end()) {
        if (!create || c.pixels.empty()) return nullptr;
        // Canvases come and go; keep the cells of the ones in use.
        constexpr size_t kMaxPlanes = 16;
        if (planes_.size() >= kMaxPlanes) {
            planes_.erase(std::min_element(planes_.begin(), planes_.end(),
                [](const auto& x, const auto& y) { return x.second.used < y.second.used; }));
        }
        Plane p;
        p.width = c.width;
        p.height = c.height;
        p.cells.assign(c.pixels.size(), 0);
        it = planes_.emplace(c.pixels.data(), std::move(p)).first;
    }
    it->second.used = frame_;
    return &it->second;
}

void EnhancedText::written(Canvas8& c, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (x <= 0 && y <= 0 && x + w >= c.width && y + h >= c.height) {
        planes_.erase(c.pixels.data());  // all of it: a new or cleared canvas
        return;
    }
    Plane* p = plane(c, false);
    if (!p) return;
    const int32_t x0 = std::max(0, x), x1 = std::min(c.width, x + w);
    for (int32_t row = std::max(0, y); row < std::min(c.height, y + h); ++row) {
        for (int32_t col = x0; col < x1; ++col) {
            uint64_t& cell = p->cells[static_cast<size_t>(row * c.width + col)];
            cell = pointer_ && text_cell::present(cell) ? cell | text_cell::kPointer : 0;
        }
    }
}

void EnhancedText::sprite(Canvas8& c, const IndexedFrame& frame, int32_t dx, int32_t dy,
                          bool transparent_zero, bool mirror_x) {
    Plane* p = plane(c, false);
    if (!p) return;
    const int32_t x0 = std::max(c.clip_left, dx), x1 = std::min(c.clip_right, dx + frame.width);
    const int32_t y0 = std::max(c.clip_top, dy), y1 = std::min(c.clip_bottom, dy + frame.height);
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            const int32_t sx = mirror_x ? frame.width - 1 - (x - dx) : x - dx;
            if (transparent_zero && frame.pixels[static_cast<size_t>((y - dy) * frame.width + sx)] == 0) continue;
            uint64_t& cell = p->cells[static_cast<size_t>(y * c.width + x)];
            cell = pointer_ && text_cell::present(cell) ? cell | text_cell::kPointer : 0;
        }
    }
}

void EnhancedText::copied(Canvas8& dst, const Canvas8& src, int32_t sx, int32_t sy,
                          int32_t dx, int32_t dy, int32_t w, int32_t h, bool transparent_zero) {
    const Plane* sp = plane(src, false);
    Plane* tp = plane(dst, sp != nullptr);
    if (!tp) return;
    sp = plane(src, false);  // creating dst's cells may have moved the map's entries
    for (int32_t i = 0; i < h; ++i) {
        if (sy + i < 0 || sy + i >= src.height) continue;
        size_t d = static_cast<size_t>((dy + i) * dst.width + dx);
        size_t s = static_cast<size_t>((sy + i) * src.width + sx);
        for (int32_t k = 0; k < w; ++k, ++d, ++s) {
            const uint64_t cell = sp ? sp->cells[s] : 0;
            if (!transparent_zero) {
                tp->cells[d] = cell;
            } else if (src.pixels[s] == 0) {
                // A glyph cell over transparency still marks where its text lies.
                if (text_cell::present(cell) && !text_cell::ink(cell) && !text_cell::ink(tp->cells[d])) tp->cells[d] = cell;
            } else if (text_cell::ink(cell) && text_cell::under(cell) == 0) {
                // Ink drawn over transparency takes what is underneath here.
                const uint64_t here = tp->cells[d];
                tp->cells[d] = text_cell::with_colours(cell, text_cell::drawn(cell),
                                                       text_cell::ink(here) ? text_cell::under(here) : dst.pixels[d]);
            } else {
                tp->cells[d] = cell;
            }
        }
    }
}

void EnhancedText::glyph(Canvas8& c, const std::vector<uint8_t>& font, uint8_t code, int32_t pen, int32_t top,
                         int32_t gx, int32_t gy, int32_t gw, int32_t gh, int32_t advance, const uint8_t* bitmap) {
    if (hidden_.canvas == c.pixels.data() && top == hidden_.y && pen >= hidden_.x0 && pen < hidden_.x1) {
        // A stand-in's glyph: its ink is kept to be put back, inside the run.
        Plane* p = plane(c, true);
        if (!p) return;
        for (int32_t row = 0; row < gh; ++row) {
            const int32_t dy = top + gy + row;
            if (dy < c.clip_top || dy >= c.clip_bottom) continue;
            for (int32_t col = 0; col < gw; ++col) {
                const int32_t dx = pen + gx + col;
                if (dx < c.clip_left || dx >= c.clip_right) continue;
                const uint8_t v = bitmap[row * gw + col];
                if (v == 0) continue;
                const size_t i = static_cast<size_t>(dy * c.width + dx);
                const uint8_t under = text_cell::ink(p->cells[i]) ? text_cell::under(p->cells[i]) : c.pixels[i];
                p->cells[i] = text_cell::make_run(hidden_.slot, hidden_.run, static_cast<uint32_t>(dx - hidden_.x0),
                                                  static_cast<uint32_t>(dy - top)) |
                              text_cell::kInk | (uint64_t{v} << 8) | under;
            }
        }
        return;
    }
    hidden_ = Hidden{};
    const uint8_t id = font_slot(font);
    Plane* p = plane(c, id != 0);
    if (!p) return;
    uint64_t* sc = p->cells.data();
    if (id != 0) {
        // The glyph's cell. Earlier text's ink stays: it is still on top there.
        for (int32_t row = 0; row < slot(id)->font.line_height; ++row) {
            const int32_t dy = top + row;
            if (dy < c.clip_top || dy >= c.clip_bottom) continue;
            for (int32_t col = 0; col < advance; ++col) {
                const int32_t dx = pen + col;
                if (dx < c.clip_left || dx >= c.clip_right) continue;
                uint64_t& cell = sc[static_cast<size_t>(dy * c.width + dx)];
                if (!text_cell::ink(cell)) cell = text_cell::make(id, code, static_cast<uint32_t>(col), static_cast<uint32_t>(row));
            }
        }
    }
    // Its ink, with the index drawn and the one it replaces. A bank this
    // renderer does not take (id 0) stays bitmap: its pixels hide what they cover.
    for (int32_t row = 0; row < gh; ++row) {
        const int32_t dy = top + gy + row;
        if (dy < c.clip_top || dy >= c.clip_bottom) continue;
        for (int32_t col = 0; col < gw; ++col) {
            const int32_t dx = pen + gx + col;
            if (dx < c.clip_left || dx >= c.clip_right) continue;
            const uint8_t v = bitmap[row * gw + col];
            if (v == 0) continue;
            const size_t i = static_cast<size_t>(dy * c.width + dx);
            const uint8_t under = text_cell::ink(sc[i]) ? text_cell::under(sc[i]) : c.pixels[i];
            sc[i] = id == 0 ? 0 : text_cell::make_ink(id, code, static_cast<uint32_t>(gx + col), static_cast<uint32_t>(gy + row), v, under);
        }
    }
}

void EnhancedText::remap(const Canvas8& c, const std::array<uint8_t, 256>& colours) {
    Plane* p = plane(c, false);
    if (!p) return;
    for (auto& cell : p->cells)
        if (text_cell::ink(cell)) cell = text_cell::with_colours(cell, colours[text_cell::drawn(cell)], colours[text_cell::under(cell)]);
}

int32_t EnhancedText::measure(const std::vector<uint8_t>& font, std::string_view utf8) {
    const uint8_t id = font_slot(font);
    if (id == 0) return -1;
    if (utf8.empty()) return 0;
    std::string key(1, static_cast<char>(id));
    key += utf8;
    if (auto it = widths_.find(key); it != widths_.end()) return it->second;
    if (widths_.size() >= 8192) widths_.clear();
    // At 8x the frame size, so rounding stays below a frame pixel.
    constexpr float kOver = 8.0f;
    set_size(slot(id)->size * kOver);
    int w = 0, h = 0;
    int32_t width = 0;
    if (TTF_GetStringSize(font_, utf8.data(), utf8.size(), &w, &h))
        width = static_cast<int32_t>(std::ceil(static_cast<float>(w) / kOver));
    return widths_[key] = width;
}

bool EnhancedText::run(Canvas8& c, const std::vector<uint8_t>& font, std::string_view utf8,
                       int32_t x, int32_t y, int32_t max_width) {
    const uint8_t id = font_slot(font);
    if (id == 0) return false;
    const int32_t width = std::min(measure(font, utf8), std::max(0, max_width));
    if (width > 0) add_run(c, id, utf8, x, y, width);
    return true;
}

uint32_t EnhancedText::add_run(Canvas8& c, uint8_t id, std::string_view utf8, int32_t x, int32_t y, int32_t width,
                               float scale) {
    const Slot& s = *slot(id);
    width = std::clamp(width, 0, text_cell::kMaxRunWidth);
    // The string, font and colour; the place is in the cells.
    std::string key(1, static_cast<char>(id));
    key += static_cast<char>(s.font.main_colour);
    key += std::to_string(width);
    key += '/';
    key += std::to_string(static_cast<int32_t>(scale * 100.0f));
    key += '\x01';
    key += utf8;
    auto it = run_ids_.find(key);
    if (it == run_ids_.end()) {
        if (runs_.size() >= text_cell::kMaxRun) {
            // Cells that still name the old runs show nothing.
            runs_.clear();
            run_ids_.clear();
        }
        runs_.push_back(Run{id, s.font.main_colour, width, std::string(utf8), scale});
        it = run_ids_.emplace(std::move(key), static_cast<uint32_t>(runs_.size())).first;
    }
    Plane* p = plane(c, true);
    if (!p) return it->second;
    for (int32_t row = 0; row < s.font.line_height; ++row) {
        const int32_t dy = y + row;
        if (dy < c.clip_top || dy >= c.clip_bottom) continue;
        for (int32_t col = 0; col < width; ++col) {
            const int32_t dx = x + col;
            if (dx < c.clip_left || dx >= c.clip_right) continue;
            p->cells[static_cast<size_t>(dy * c.width + dx)] =
                text_cell::make_run(id, it->second, static_cast<uint32_t>(col), static_cast<uint32_t>(row));
        }
    }
    return it->second;
}

void EnhancedText::text(Canvas8& c, const std::vector<uint8_t>& font, const std::vector<uint8_t>& bytes,
                        int32_t x, int32_t y, int32_t max_width) {
    hidden_ = Hidden{};
    const auto utf8 = enhanced::stand_ins().decode(std::span<const uint8_t>(bytes));
    if (!utf8) return;
    const uint8_t id = font_slot(font);
    if (id == 0) return;  // that font's text stays bitmap
    // As wide as draw_bytes lays it out.
    const auto& glyphs = slot(id)->font.glyphs;
    int32_t pen = 0;
    for (uint8_t code : bytes) {
        const auto& g = glyphs[code];
        if (!g) continue;
        if (pen + g->gx + g->width > max_width) break;
        pen += g->advance;
    }
    if (pen <= 0) return;
    // The game's dialogs put lines as far apart as its font is tall; CJK
    // characters at the slot's size are taller and would touch the next line.
    bool has_cjk = false;
    for (size_t i = 0; i < utf8->size() && !has_cjk;) has_cjk = enhanced::cjk(enhanced::next_code_point(*utf8, i));
    hidden_ = Hidden{c.pixels.data(), id, add_run(c, id, *utf8, x, y, pen, has_cjk ? kCjkScale : 1.0f), x, x + pen, y};
}

uint64_t EnhancedText::cell(const Canvas8& c, int32_t x, int32_t y) const {
    auto it = planes_.find(c.pixels.data());
    if (it == planes_.end() || x < 0 || y < 0 || x >= c.width || y >= c.height) return 0;
    return it->second.cells[static_cast<size_t>(y * c.width + x)];
}

EnhancedText::Slot* EnhancedText::slot(uint32_t id) {
    return id >= 1 && id <= slots_.size() ? slots_[id - 1].get() : nullptr;
}

const EnhancedText::Slot* EnhancedText::slot(uint32_t id) const {
    return id >= 1 && id <= slots_.size() ? slots_[id - 1].get() : nullptr;
}

const Canvas8& EnhancedText::prepare(const Canvas8& canvas, const Palette& palette) {
    if (shown_.width != canvas.width || shown_.height != canvas.height) shown_ = Canvas8(canvas.width, canvas.height);
    shown_.pixels = canvas.pixels;
    glyphs_.clear();
    index_.clear();
    words_.clear();
    runs_seen_.clear();
    std::unordered_map<uint64_t, size_t> run_index;
    ++frame_;
    const Plane* pl = plane(canvas, false);
    if (!pl) return shown_;
    for (size_t p = 0; p < pl->cells.size(); ++p) {
        const uint64_t cell = pl->cells[p];
        if (!text_cell::present(cell)) continue;
        if (text_cell::is_run(cell)) {
            const uint32_t id = text_cell::run(cell);
            if (id == 0 || id > runs_.size()) continue;
            if (text_cell::ink(cell) && !text_cell::pointer(cell)) {
                // A hidden stand-in's ink: overwritten without a hook, or put back.
                if (canvas.pixels[p] != text_cell::drawn(cell)) continue;
                shown_.pixels[p] = text_cell::under(cell);
            }
            const int32_t x = static_cast<int32_t>(p % static_cast<size_t>(canvas.width)) - text_cell::run_col(cell);
            const int32_t y = static_cast<int32_t>(p / static_cast<size_t>(canvas.width)) - text_cell::row(cell);
            auto [it, fresh] = run_index.try_emplace(glyph_key(0, 0, x, y) ^ (uint64_t{id} << 32), runs_seen_.size());
            if (fresh) runs_seen_.push_back(RunSeen{id, x, y, {}});
            runs_seen_[it->second].cells.push_back((static_cast<uint32_t>(text_cell::row(cell)) << 16) |
                                                   static_cast<uint32_t>(text_cell::run_col(cell)));
            continue;
        }
        // Ink overwritten without a hook no longer shows its index. Under the
        // pointer it counts as visible: the pointer is shown above the text.
        const bool under_pointer = text_cell::pointer(cell);
        if (text_cell::ink(cell) && !under_pointer && canvas.pixels[p] != text_cell::drawn(cell)) continue;
        const Slot* s = slot(text_cell::slot(cell));
        const uint32_t code = text_cell::code(cell);
        if (!s || !s->font.glyphs[code]) continue;  // leave the bitmap pixel
        const int32_t x = static_cast<int32_t>(p % static_cast<size_t>(canvas.width));
        const int32_t y = static_cast<int32_t>(p / static_cast<size_t>(canvas.width));
        const int32_t col = text_cell::col(cell), row = text_cell::row(cell);
        auto [it, fresh] = index_.try_emplace(glyph_key(text_cell::slot(cell), code, x - col, y - row), glyphs_.size());
        if (fresh) glyphs_.push_back(Glyph{text_cell::slot(cell), code, x - col, y - row, {}, {}});
        Glyph& g = glyphs_[it->second];
        g.cells.push_back(static_cast<uint16_t>((row << 8) | col));
        if (text_cell::ink(cell)) {
            g.colours.push_back(rgb_of(palette, under_pointer ? text_cell::drawn(cell) : canvas.pixels[p]));
            if (!under_pointer) shown_.pixels[p] = text_cell::under(cell);
        }
    }
    // A glyph with ink in its font but none left visible is gone.
    std::erase_if(glyphs_, [&](const Glyph& g) { return g.colours.empty() && slot(g.slot)->font.glyphs[g.code]->ink() > 0; });
    build_words();
    // Runs: one word each, in their font's colour.
    for (const RunSeen& seen : runs_seen_) {
        const Run& r = runs_[seen.id - 1];
        const Slot& sl = *slot(r.slot);
        const int32_t lh = sl.font.line_height;
        Word w;
        w.slot = r.slot;
        w.x = seen.x;
        w.y = seen.y;
        w.width = r.width;
        w.room = r.width + 1;
        w.utf8 = r.utf8;
        w.scale = r.scale;
        w.rgb = rgb_of(palette, r.colour);
        w.mask.assign(static_cast<size_t>(w.width * lh), 0);
        for (uint32_t c : seen.cells) {
            const int32_t col = static_cast<int32_t>(c & 0xffff), row = static_cast<int32_t>(c >> 16);
            if (col < w.width && row < lh) w.mask[static_cast<size_t>(row * w.width + col)] = 1;
        }
        w.whole = std::all_of(w.mask.begin(), w.mask.end(), [](uint8_t v) { return v != 0; });
        words_.push_back(std::move(w));
    }
    return shown_;
}

void EnhancedText::build_words() {
    // Lines: glyphs of one font on one line top, left to right.
    std::map<std::pair<uint32_t, int32_t>, std::vector<const Glyph*>> lines;
    for (const Glyph& g : glyphs_) lines[{g.slot, g.y}].push_back(&g);
    for (auto& [key, line] : lines) {
        const Slot& s = *slot(key.first);
        const int32_t lh = s.font.line_height;
        std::sort(line.begin(), line.end(), [](const Glyph* a, const Glyph* b) { return a->x < b->x; });
        const auto advance = [&](const Glyph* g) { return s.font.glyphs[g->code]->advance; };
        const auto blank = [&](const Glyph* g) { return s.font.glyphs[g->code]->ink() == 0; };
        for (size_t i = 0; i < line.size();) {
            if (blank(line[i])) { ++i; continue; }
            // A phrase: glyphs that follow each other pen to pen, with single
            // blanks between words; two blanks or a gap end it.
            const auto follows = [&](size_t k) { return k < line.size() && line[k]->x == line[k - 1]->x + advance(line[k - 1]); };
            size_t j = i + 1;
            while (follows(j)) {
                if (!blank(line[j])) { ++j; continue; }
                if (follows(j + 1) && !blank(line[j + 1])) { j += 2; continue; }
                break;
            }
            Word w;
            w.slot = key.first;
            w.x = line[i]->x;
            w.y = key.second;
            w.width = line[j - 1]->x + advance(line[j - 1]) - w.x;
            // Room up to the next word, keeping a pixel of the space between.
            w.room = w.width + 1;
            if (j < line.size() && blank(line[j]) && line[j]->x == w.x + w.width)
                w.room = w.width + std::max(1, advance(line[j]) - 1);
            w.mask.assign(static_cast<size_t>(w.width * lh), 0);
            std::vector<uint32_t> colours;
            for (size_t k = i; k < j; ++k) {
                const Glyph& g = *line[k];
                append_utf8(w.utf8, enhanced::cp1252_to_unicode(static_cast<uint8_t>(g.code)));
                colours.insert(colours.end(), g.colours.begin(), g.colours.end());
                const int32_t adv = advance(&g);
                for (uint16_t c : g.cells) {
                    const int32_t col = c & 0xff, row = c >> 8;
                    if (col < adv && row < lh) w.mask[static_cast<size_t>(row * w.width + (g.x - w.x) + col)] = 1;
                }
            }
            i = j;
            if (colours.empty()) continue;  // all its ink is covered
            // The colour most of its visible ink shows.
            std::sort(colours.begin(), colours.end());
            size_t best = 0;
            for (size_t a = 0, b = 0; a < colours.size(); a = b) {
                while (b < colours.size() && colours[b] == colours[a]) ++b;
                if (b - a > best) { best = b - a; w.rgb = colours[a]; }
            }
            w.whole = std::all_of(w.mask.begin(), w.mask.end(), [](uint8_t v) { return v != 0; });
            words_.push_back(std::move(w));
        }
    }
}

void EnhancedText::set_size(float size) {
    if (size == size_) return;
    TTF_SetFontSize(font_, size);
    for (TTF_Font* fb : fallbacks_) TTF_SetFontSize(fb, size);
    size_ = size;
}

void EnhancedText::clear_cache() {
    for (auto& [k, r] : cache_) {
        if (r.texture) SDL_DestroyTexture(r.texture);
    }
    cache_.clear();
}

EnhancedText::Rendered* EnhancedText::render(const std::string& utf8) {
    // Keyed by size and text; the colour comes from SDL_SetTextureColorMod.
    std::string key = std::to_string(static_cast<int32_t>(size_ * 4.0f)) + '\x01' + utf8;
    if (auto it = cache_.find(key); it != cache_.end()) return &it->second;
    if (cache_.size() >= 2048) clear_cache();
    Rendered r;
    if (SDL_Surface* surface = TTF_RenderText_Blended(font_, utf8.data(), utf8.size(), SDL_Color{255, 255, 255, 255})) {
        r.texture = SDL_CreateTextureFromSurface(renderer_, surface);
        r.w = surface->w;
        r.h = surface->h;
        SDL_DestroySurface(surface);
        if (r.texture) {
            SDL_SetTextureBlendMode(r.texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(r.texture, SDL_SCALEMODE_LINEAR);
        }
    }
    return &cache_.emplace(std::move(key), r).first->second;
}

void EnhancedText::draw(int32_t frame_width, int32_t frame_height) {
    if (words_.empty() || frame_width <= 0 || !font_) return;
    SDL_FRect r{};
    if (!SDL_GetRenderLogicalPresentationRect(renderer_, &r) || r.w <= 0) return;
    const float scale = r.w / static_cast<float>(frame_width);
    SDL_SetRenderLogicalPresentation(renderer_, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    for (const Word& w : words_) {
        const Slot& s = *slot(w.slot);
        // Quarter-pixel sizes keep the cache small.
        set_size(std::max(1.0f, std::round(s.size * w.scale * scale * 4.0f) / 4.0f));
        const Rendered* t = render(w.utf8);
        if (!t || !t->texture) continue;
        const int32_t ascent = TTF_GetFontAscent(font_);
        const float x = static_cast<float>(round_px(r.x + static_cast<float>(w.x) * scale));
        const float base = static_cast<float>(round_px(r.y + static_cast<float>(w.y + s.baseline) * scale));
        const float room = static_cast<float>(w.room) * scale;
        const SDL_FRect dst{x, base - static_cast<float>(ascent),
                            std::min(static_cast<float>(t->w), room), static_cast<float>(t->h)};
        SDL_SetTextureColorMod(t->texture, static_cast<Uint8>(w.rgb >> 16), static_cast<Uint8>(w.rgb >> 8),
                               static_cast<Uint8>(w.rgb));
        if (w.whole) {
            SDL_RenderTexture(renderer_, t->texture, nullptr, &dst);
            continue;
        }
        // Partly covered: only inside the visible part of its cells, as
        // rectangles of runs that repeat down the rows.
        const int32_t lh = s.font.line_height;
        struct Run { int32_t x0, x1, y0, y1; };
        std::vector<Run> runs, open;
        for (int32_t row = 0; row <= lh; ++row) {
            std::vector<Run> here;
            for (int32_t c = 0; row < lh && c < w.width;) {
                if (!w.mask[static_cast<size_t>(row * w.width + c)]) { ++c; continue; }
                int32_t e = c;
                while (e < w.width && w.mask[static_cast<size_t>(row * w.width + e)]) ++e;
                here.push_back({c, e, row, row + 1});
                c = e;
            }
            std::vector<Run> next;
            for (Run& h : here) {
                auto o = std::find_if(open.begin(), open.end(), [&](const Run& q) { return q.x0 == h.x0 && q.x1 == h.x1; });
                if (o != open.end()) { h.y0 = o->y0; open.erase(o); }
                next.push_back(h);
            }
            runs.insert(runs.end(), open.begin(), open.end());
            open = std::move(next);
        }
        for (const Run& q : runs) {
            const int32_t x0 = round_px(r.x + static_cast<float>(w.x + q.x0) * scale);
            const int32_t x1 = round_px(r.x + static_cast<float>(w.x + q.x1) * scale);
            const int32_t y0 = round_px(r.y + static_cast<float>(w.y + q.y0) * scale);
            const int32_t y1 = round_px(r.y + static_cast<float>(w.y + q.y1) * scale);
            const SDL_Rect clip{x0, y0, x1 - x0, y1 - y0};
            SDL_SetRenderClipRect(renderer_, &clip);
            SDL_RenderTexture(renderer_, t->texture, nullptr, &dst);
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
    }
    SDL_SetRenderLogicalPresentation(renderer_, frame_width, frame_height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
}

}  // namespace ww2
