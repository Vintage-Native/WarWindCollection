#pragma once

// Enhanced: game text drawn at window resolution in Exo 2 (assets/fonts,
// SIL Open Font License), with system fonts for characters Exo 2 lacks.
//
// Canvases keep drawing the bitmap glyphs exactly as before; while this
// object is alive it is the installed CanvasObserver (sdl3/surface8.hpp)
// and keeps, for each canvas, where each glyph's cell is and which part of
// it is still visible (sdl3/enhanced/text_plane.hpp). Each frame, prepare() hands
// back the frame with the pixels under the glyphs put back, and draw() renders each word on top of
// the scaled frame: starting where the game's word starts, on the same
// baseline, as wide on average as the game font, in the colour the word
// had, and clipped to the part of it nothing has covered. Words joined by
// one space are drawn as one phrase; wider gaps (alignment) split them.
//
// Without Exo 2 the observer is not installed and the bitmap text stays.

#include "core/enhanced/bitmap_font.hpp"
#include "sdl3/enhanced/text_plane.hpp"
#include "sdl3/surface8.hpp"

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ww2 {

class EnhancedText final : public CanvasObserver {
public:
    explicit EnhancedText(SDL_Renderer* renderer);
    ~EnhancedText() override;
    EnhancedText(const EnhancedText&) = delete;
    EnhancedText& operator=(const EnhancedText&) = delete;

    // Whether Exo 2 loaded and the observer is installed.
    bool active() const { return g_canvas_observer == this; }
    // Exo 2 next to the executable (build/fonts, the .app's Resources/fonts)
    // or in the source tree's assets/fonts.
    static std::optional<std::filesystem::path> find_font();

    // The installed instance, if any.
    static EnhancedText* current() { return dynamic_cast<EnhancedText*>(g_canvas_observer); }

    // While alive, what is drawn is the pointer: it is shown above the text
    // on a layer of its own, so the text under it is kept whole.
    class PointerScope {
    public:
        PointerScope() : text_(current()) { if (text_) text_->pointer_ = true; }
        ~PointerScope() { if (text_) text_->pointer_ = false; }
        PointerScope(const PointerScope&) = delete;
        PointerScope& operator=(const PointerScope&) = delete;
    private:
        EnhancedText* text_;
    };

    // CanvasObserver: keeps each canvas's text cells up to date.
    void written(Canvas8& canvas, int32_t x, int32_t y, int32_t w, int32_t h) override;
    void sprite(Canvas8& canvas, const IndexedFrame& frame, int32_t dx, int32_t dy,
                bool transparent_zero, bool mirror_x) override;
    void copied(Canvas8& dst, const Canvas8& src, int32_t sx, int32_t sy,
                int32_t dx, int32_t dy, int32_t w, int32_t h, bool transparent_zero) override;
    void glyph(Canvas8& canvas, const std::vector<uint8_t>& font, uint8_t code, int32_t pen, int32_t top,
               int32_t gx, int32_t gy, int32_t gw, int32_t gh, int32_t advance, const uint8_t* bitmap) override;
    // Text the game draws: stand-ins for a translation (core/enhanced/stand_in.hpp)
    // become a run where the game laid them out; their glyphs stay hidden.
    void text(Canvas8& canvas, const std::vector<uint8_t>& font, const std::vector<uint8_t>& text,
              int32_t x, int32_t y, int32_t max_width) override;

    // Text the bitmap font cannot draw (UTF-8), in a game font's place and
    // colour: drawn at window resolution like the rest, nothing on the
    // canvas. False if that font's text stays bitmap.
    bool run(Canvas8& canvas, const std::vector<uint8_t>& font, std::string_view utf8,
             int32_t x, int32_t y, int32_t max_width);
    // Its width in canvas pixels, or -1 if that font's text stays bitmap.
    int32_t measure(const std::vector<uint8_t>& font, std::string_view utf8);

    // Enhanced code that remaps a canvas's palette indices in place.
    void remap(const Canvas8& canvas, const std::array<uint8_t, 256>& colours);
    // The text cell at (x, y) of a canvas, for checks (0 = none).
    uint64_t cell(const Canvas8& canvas, int32_t x, int32_t y) const;

    // The frame to show: `canvas` with the pixels under its visible glyphs
    // restored. Collects the words for draw().
    const Canvas8& prepare(const Canvas8& canvas, const Palette& palette);
    // After the frame texture was drawn with letterboxed logical presentation
    // of frame_width x frame_height: draws the words at output resolution.
    void draw(int32_t frame_width, int32_t frame_height);

private:
    struct Slot {
        std::vector<uint8_t> raw;
        enhanced::BitmapFont font;
        int32_t baseline = 0;     // from the top of the line
        float size = 0;           // Exo 2 pixel size at a frame scale of 1
    };
    struct Glyph {
        uint32_t slot = 0, code = 0;
        int32_t x = 0, y = 0;                 // pen and line top in frame pixels
        std::vector<uint16_t> cells;          // visible cells: (row << 8) | col
        std::vector<uint32_t> colours;        // rgb of each visible ink pixel
    };
    struct Word {
        uint32_t slot = 0;
        int32_t x = 0, y = 0, width = 0, room = 0;
        std::string utf8;
        uint32_t rgb = 0;
        std::vector<uint8_t> mask;            // width x line height, 1 = visible
        bool whole = true;
        float scale = 1.0f;                   // of the slot's size
    };
    struct Run {
        uint32_t slot = 0;
        uint8_t colour = 0;
        int32_t width = 0;
        std::string utf8;
        float scale = 1.0f;
    };
    struct RunSeen {
        uint32_t id = 0;
        int32_t x = 0, y = 0;                 // start and line top in frame pixels
        std::vector<uint32_t> cells;          // visible cells: (row << 16) | col
    };
    // Size of CJK text in the game's dialogs, against the slot's size.
    static constexpr float kCjkScale = 0.8f;
    // The stand-in text draw_bytes is drawing: its glyphs belong to `run`.
    struct Hidden {
        const uint8_t* canvas = nullptr;
        uint32_t slot = 0, run = 0;
        int32_t x0 = 0, x1 = 0, y = 0;
    };
    struct Plane {
        int32_t width = 0, height = 0;
        uint64_t used = 0;
        std::vector<uint64_t> cells;
    };
    struct Rendered {
        SDL_Texture* texture = nullptr;
        int32_t w = 0, h = 0;
    };

    // A canvas's cells, keyed by its pixel buffer (which moves with it).
    Plane* plane(const Canvas8& canvas, bool create);
    // A small id (1..127) for a glyph bank, or 0 if its text stays bitmap.
    uint8_t font_slot(const std::vector<uint8_t>& font);
    // A run of `utf8` in slot `id`'s place and colour, `width` wide, drawn at
    // `scale` times the slot's size; its id.
    uint32_t add_run(Canvas8& canvas, uint8_t id, std::string_view utf8, int32_t x, int32_t y, int32_t width,
                     float scale = 1.0f);
    Slot* slot(uint32_t id);
    const Slot* slot(uint32_t id) const;
    void build_words();
    void set_size(float size);
    Rendered* render(const std::string& utf8);
    void clear_cache();

    SDL_Renderer* renderer_;
    CanvasObserver* previous_ = nullptr;
    TTF_Font* font_ = nullptr;
    std::vector<TTF_Font*> fallbacks_;
    float cap_ratio_ = 0.69f;                 // Exo 2 capital height per pixel size
    float size_ = 0;
    std::unordered_map<std::string, Rendered> cache_;
    std::unordered_map<const uint8_t*, Plane> planes_;
    uint64_t frame_ = 0;
    bool pointer_ = false;
    std::vector<std::unique_ptr<Slot>> slots_;  // id = index + 1
    std::unordered_map<const uint8_t*, uint8_t> by_data_;
    std::vector<std::vector<uint8_t>> rejected_;
    Canvas8 shown_{1, 1};
    std::vector<Glyph> glyphs_;
    std::unordered_map<uint64_t, size_t> index_;
    std::vector<Word> words_;
    std::vector<Run> runs_;                   // id = index + 1
    std::unordered_map<std::string, uint32_t> run_ids_;
    std::unordered_map<std::string, int32_t> widths_;  // measure() by slot and text
    std::vector<RunSeen> runs_seen_;
    Hidden hidden_;
};

}  // namespace ww2
