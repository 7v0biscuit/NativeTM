#include "text.h"

#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

extern "C" {
extern const unsigned char nativetm_font_display[];
extern const size_t nativetm_font_display_size;
extern const unsigned char nativetm_font_ui[];
extern const size_t nativetm_font_ui_size;
extern const unsigned char nativetm_font_body[];
extern const size_t nativetm_font_body_size;
}

namespace nativetm::launcher {

struct Font::Impl {
    stbtt_fontinfo info{};
    std::vector<uint8_t> data;
    std::mutex lock;  // guards the cache: rows of the screen are drawn on several threads
    std::unordered_map<uint64_t, std::shared_ptr<const Glyph>> cache;
};

Font::Font() : impl_(std::make_unique<Impl>()) {}
Font::~Font() = default;

bool Font::load(const uint8_t* data, size_t size) {
    impl_->data.assign(data, data + size);
    const int offset = stbtt_GetFontOffsetForIndex(impl_->data.data(), 0);
    loaded_ = offset >= 0 && stbtt_InitFont(&impl_->info, impl_->data.data(), offset) != 0;
    std::lock_guard<std::mutex> hold(impl_->lock);
    impl_->cache.clear();
    return loaded_;
}

float Font::ascent(float px) const {
    if (!loaded_) return px * 0.8f;
    int a = 0, d = 0, g = 0;
    stbtt_GetFontVMetrics(&impl_->info, &a, &d, &g);
    return a * stbtt_ScaleForMappingEmToPixels(&impl_->info, px);
}

float Font::descent(float px) const {
    if (!loaded_) return -px * 0.2f;
    int a = 0, d = 0, g = 0;
    stbtt_GetFontVMetrics(&impl_->info, &a, &d, &g);
    return d * stbtt_ScaleForMappingEmToPixels(&impl_->info, px);
}

float Font::advance(int cp, int next, float px) const {
    const float s = stbtt_ScaleForMappingEmToPixels(&impl_->info, px);
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&impl_->info, cp, &adv, &lsb);
    float out = adv * s;
    if (next) out += stbtt_GetCodepointKernAdvance(&impl_->info, cp, next) * s;
    return out;
}

std::shared_ptr<const Font::Glyph> Font::glyph(int cp, float px, int subpixel) const {
    const uint64_t size_key = uint64_t(std::lround(px * 8.f));
    const uint64_t key = uint64_t(uint32_t(cp)) | size_key << 32 | uint64_t(subpixel) << 56;
    {
        std::lock_guard<std::mutex> hold(impl_->lock);
        auto it = impl_->cache.find(key);
        if (it != impl_->cache.end()) return it->second;
    }
    auto made = std::make_shared<Glyph>();
    Glyph& g = *made;
    const float s = stbtt_ScaleForMappingEmToPixels(&impl_->info, px);
    const float shift = subpixel / 4.f;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBitmapBoxSubpixel(&impl_->info, cp, s, s, shift, 0, &x0, &y0, &x1, &y1);
    g.w = std::max(0, x1 - x0);
    g.h = std::max(0, y1 - y0);
    g.xoff = x0;
    g.yoff = y0;
    if (g.w > 0 && g.h > 0) {
        g.alpha.assign(size_t(g.w) * size_t(g.h), 0);
        stbtt_MakeCodepointBitmapSubpixel(&impl_->info, g.alpha.data(), g.w, g.h, g.w, s, s, shift, 0, cp);
    }
    // Keep the cache bounded: sizes animate, so many sizes pass through it.
    std::lock_guard<std::mutex> hold(impl_->lock);
    if (impl_->cache.size() > 6000) impl_->cache.clear();
    return impl_->cache.emplace(key, std::move(made)).first->second;
}

float Font::width(const std::string& utf8, float px, float tracking) const {
    if (!loaded_) return 0;
    const std::vector<int> cps = utf8_codepoints(utf8);
    float w = 0;
    for (size_t i = 0; i < cps.size(); ++i) {
        w += advance(cps[i], i + 1 < cps.size() ? cps[i + 1] : 0, px);
        if (i + 1 < cps.size()) w += tracking;
    }
    return w;
}

void Font::mask(const std::string& utf8, float px, float x, float y, float tracking,
                const std::function<void(int, int, float)>& emit) const {
    const std::vector<int> cps = utf8_codepoints(utf8);
    float pen = x;
    const int baseline = int(std::lround(y));
    for (size_t i = 0; i < cps.size(); ++i) {
        const int cp = cps[i];
        const float floor_pen = std::floor(pen);
        const int sub = std::clamp(int((pen - floor_pen) * 4.f), 0, 3);
        const std::shared_ptr<const Glyph> held = glyph(cp, px, sub);
        const Glyph& g = *held;
        const int gx = int(floor_pen) + g.xoff, gy = baseline + g.yoff;
        for (int row = 0; row < g.h; ++row)
            for (int col = 0; col < g.w; ++col) {
                const uint8_t a = g.alpha[size_t(row) * size_t(g.w) + size_t(col)];
                if (a) emit(gx + col, gy + row, a / 255.f);
            }
        pen += advance(cp, i + 1 < cps.size() ? cps[i + 1] : 0, px) + tracking;
    }
}

float Font::draw(Canvas& c, const std::string& utf8, float px, float x, float y, Color col, float alpha,
                 float tracking, Blend mode, const std::function<Color(float, float)>& paint) const {
    if (!loaded_ || alpha <= 0.f) return x + width(utf8, px, tracking);
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1(), cy0 = c.clip_y0(), cy1 = c.clip_y1();
    mask(utf8, px, x, y, tracking, [&](int px_, int py_, float a) {
        if (px_ < cx0 || px_ >= cx1 || py_ < cy0 || py_ >= cy1) return;
        // Slightly lift thin coverage so small text keeps its weight.
        a = std::pow(a, 0.85f);
        c.put(px_, py_, paint ? paint(px_ + 0.5f, py_ + 0.5f) : col, a * alpha, mode);
    });
    return x + width(utf8, px, tracking);
}

void Font::glow(Canvas& c, const std::string& utf8, float px, float x, float y, Color col, float strength,
                float radius, float tracking) const {
    if (!loaded_ || strength <= 0.f) return;
    const int r = std::max(1, int(std::lround(radius)));
    const float w = width(utf8, px, tracking);
    const int left = int(std::floor(x)) - 2 * r, top = int(std::floor(y - ascent(px))) - 2 * r;
    const int mw = int(std::ceil(w)) + 4 * r + 2, mh = int(std::ceil(ascent(px) - descent(px))) + 4 * r + 2;
    if (mw <= 0 || mh <= 0) return;
    std::vector<float> m(size_t(mw) * size_t(mh), 0.f), t(m.size(), 0.f);
    mask(utf8, px, x, y, tracking, [&](int px_, int py_, float a) {
        const int mx = px_ - left, my = py_ - top;
        if (mx >= 0 && my >= 0 && mx < mw && my < mh) m[size_t(my) * size_t(mw) + size_t(mx)] = a;
    });
    // Three box blurs approximate a Gaussian.
    const int b = std::max(1, r / 2);
    for (int pass = 0; pass < 3; ++pass) {
        for (int yy = 0; yy < mh; ++yy) {
            float sum = 0;
            const float* src = m.data() + size_t(yy) * size_t(mw);
            float* dst = t.data() + size_t(yy) * size_t(mw);
            for (int xx = -b; xx < mw + b; ++xx) {
                const int add = xx + b, sub = xx - b - 1;
                if (add >= 0 && add < mw) sum += src[add];
                if (sub >= 0 && sub < mw) sum -= src[sub];
                if (xx >= 0 && xx < mw) dst[xx] = sum / float(2 * b + 1);
            }
        }
        for (int xx = 0; xx < mw; ++xx) {
            float sum = 0;
            for (int yy = -b; yy < mh + b; ++yy) {
                const int add = yy + b, sub = yy - b - 1;
                if (add >= 0 && add < mh) sum += t[size_t(add) * size_t(mw) + size_t(xx)];
                if (sub >= 0 && sub < mh) sum -= t[size_t(sub) * size_t(mw) + size_t(xx)];
                if (yy >= 0 && yy < mh) m[size_t(yy) * size_t(mw) + size_t(xx)] = sum / float(2 * b + 1);
            }
        }
    }
    for (int yy = 0; yy < mh; ++yy)
        for (int xx = 0; xx < mw; ++xx) {
            const float a = m[size_t(yy) * size_t(mw) + size_t(xx)];
            if (a > 0.002f) {
                const int px_ = left + xx, py_ = top + yy;
                if (px_ < c.clip_x0() || px_ >= c.clip_x1() || py_ < c.clip_y0() || py_ >= c.clip_y1()) continue;
                c.put(px_, py_, col, std::min(1.f, a * strength), Blend::screen);
            }
        }
}

bool Fonts::load_embedded() {
    return display.load(nativetm_font_display, nativetm_font_display_size) &&
           title.load(nativetm_font_display, nativetm_font_display_size) &&
           ui.load(nativetm_font_ui, nativetm_font_ui_size) && body.load(nativetm_font_body, nativetm_font_body_size);
}

std::vector<int> utf8_codepoints(const std::string& s) {
    std::vector<int> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int cp = 0xFFFD, len = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c >> 5) == 6 && i + 1 < s.size()) {
            cp = (c & 0x1F) << 6 | (s[i + 1] & 0x3F);
            len = 2;
        } else if ((c >> 4) == 14 && i + 2 < s.size()) {
            cp = (c & 0x0F) << 12 | (s[i + 1] & 0x3F) << 6 | (s[i + 2] & 0x3F);
            len = 3;
        } else if ((c >> 3) == 30 && i + 3 < s.size()) {
            cp = (c & 0x07) << 18 | (s[i + 1] & 0x3F) << 12 | (s[i + 2] & 0x3F) << 6 | (s[i + 3] & 0x3F);
            len = 4;
        }
        out.push_back(cp);
        i += size_t(len);
    }
    return out;
}

std::string upper(const std::string& s) {
    std::string out = s;
    for (char& ch : out)
        if (ch >= 'a' && ch <= 'z') ch = char(ch - 'a' + 'A');
    return out;
}

}  // namespace nativetm::launcher
