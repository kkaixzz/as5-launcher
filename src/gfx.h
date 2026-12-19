#pragma once
// Tiny software renderer for Next-Gen Launcher (original code).
#include <stdint.h>
#include <vector>

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px; // 0xAARRGGBB
    bool ok() const { return w > 0 && h > 0 && !px.empty(); }
};

struct Canvas {
    uint32_t* px = nullptr;
    int w = 0, h = 0;
};

static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static inline uint32_t mkRGB(int r, int g, int b) {
    return 0xFF000000u | ((uint32_t)clamp255(r) << 16) | ((uint32_t)clamp255(g) << 8) | (uint32_t)clamp255(b);
}

// Blend two pixels, t in 0..256.
static inline uint32_t lerpPx(uint32_t a, uint32_t b, uint32_t t) {
    uint32_t it = 256 - t;
    uint32_t rb = (((a & 0x00FF00FFu) * it + (b & 0x00FF00FFu) * t) >> 8) & 0x00FF00FFu;
    uint32_t ag = (((a >> 8) & 0x00FF00FFu) * it + ((b >> 8) & 0x00FF00FFu) * t) & 0xFF00FF00u;
    return rb | ag;
}

namespace gfx {

// Alpha-blend colour c over d, a in 0..255.
static inline void blend(uint32_t& d, uint32_t c, int a) {
    if (a <= 0) return;
    if (a >= 255) { d = c | 0xFF000000u; return; }
    uint32_t ua = (uint32_t)a, ia = 255u - ua;
    uint32_t rb = (((c & 0x00FF00FFu) * ua + (d & 0x00FF00FFu) * ia) >> 8) & 0x00FF00FFu;
    uint32_t g = (((c & 0x0000FF00u) * ua + (d & 0x0000FF00u) * ia) >> 8) & 0x0000FF00u;
    d = 0xFF000000u | rb | g;
}

bool videoInit(int w, int h);
void present(const uint32_t* src);

void fillRect(Canvas& c, int x, int y, int w, int h, uint32_t col, int alpha);
void fillRoundRect(Canvas& c, float x, float y, float w, float h, float r, uint32_t col, int alpha);
void strokeRoundRect(Canvas& c, float x, float y, float w, float h, float r, float t, uint32_t col, int alpha);
void fillCircle(Canvas& c, float cx, float cy, float r, uint32_t col, int alpha);
void strokeCircle(Canvas& c, float cx, float cy, float r, float t, uint32_t col, int alpha);
void fillTriangle(Canvas& c, float ax, float ay, float bx, float by, float cx, float cy, uint32_t col, int alpha);
void drawImage(Canvas& c, const Image& img, float x, float y, float w, float h, float r, int alpha);

uint32_t sample(const Image& img, float sx, float sy);
bool loadImage(const char* path, Image& out, int maxDim);
void scaleImage(const Image& src, int w, int h, Image& out);
void scaleCover(const Image& src, int w, int h, uint32_t* out);

} // namespace gfx
