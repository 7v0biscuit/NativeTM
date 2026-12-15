// Text for the launcher: TrueType fonts rasterised with stb_truetype, cached
// per size, and drawn with sub-pixel positioning into the canvas.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "canvas.h"

namespace nativetm::launcher {

class Font {
public:
    Font();
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    bool load(const uint8_t* data, size_t size);
    bool loaded() const { return loaded_; }

    float ascent(float px) const;
    float descent(float px) const;  // negative, below the baseline
    float width(const std::string& utf8, float px, float tracking = 0) const;

    // Draws a line of text with its baseline at y. paint, when given, chooses
    // the colour at each point (for gradients); otherwise the text is col.
    // Returns the x where the text ends.
    float draw(Canvas& c, const std::string& utf8, float px, float x, float y, Color col, float alpha = 1,
               float tracking = 0, Blend mode = Blend::over,
               const std::function<Color(float, float)>& paint = nullptr) const;
    // A soft blurred light in the shape of the text (screen blend).
    void glow(Canvas& c, const std::string& utf8, float px, float x, float y, Color col, float strength,
              float radius, float tracking = 0) const;

    // Coverage of each pixel of the text, given to emit(x, y, coverage).
    void mask(const std::string& utf8, float px, float x, float y, float tracking,
              const std::function<void(int, int, float)>& emit) const;

private:
    struct Glyph {
        int w = 0, h = 0, xoff = 0, yoff = 0;
        std::vector<uint8_t> alpha;
    };
    // Safe to call from several threads at once.
    std::shared_ptr<const Glyph> glyph(int codepoint, float px, int subpixel) const;
    float advance(int codepoint, int next, float px) const;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool loaded_ = false;
};

struct Fonts {
    Font display;  // the brand, focused titles and big numbers: spiky, drawn in chrome
    Font title;    // the same face as display, for titles
    Font ui;       // labels and item names: heavy and square
    Font body;     // details and hints: condensed, for reading
    bool load_embedded();
};

// Splits UTF-8 into code points (invalid bytes become U+FFFD).
std::vector<int> utf8_codepoints(const std::string& s);
std::string upper(const std::string& s);

}  // namespace nativetm::launcher
