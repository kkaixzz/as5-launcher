// Software renderer + SceVideoOut presentation for Next-Gen Launcher.
#include "gfx.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include "stb_image.h"

namespace gfx {

static int s_video = -1;
static OrbisKernelEqueue s_flipQueue;
static void* s_fb[2] = { nullptr, nullptr };
static int s_cur = 0, s_w = 0, s_h = 0;

bool videoInit(int w, int h) {
    s_w = w; s_h = h;
    s_video = sceVideoOutOpen(0xFF, 0, 0, NULL);
    if (s_video < 0) { printf("[NGL] sceVideoOutOpen failed 0x%08X\n", (unsigned)s_video); return false; }
    sceVideoOutSetFlipRate(s_video, 0);
    if (sceKernelCreateEqueue(&s_flipQueue, "ngl_flip") < 0) { printf("[NGL] equeue failed\n"); return false; }
    sceVideoOutAddFlipEvent(s_flipQueue, s_video, NULL);

    const size_t align = 0x200000;
    size_t fbSize = (size_t)w * h * 4;
    size_t each = (fbSize + align - 1) & ~(align - 1);
    size_t total = each * 2;
    off_t phys = 0;
    int rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, align, 3, &phys);
    if (rc < 0) { printf("[NGL] direct memory alloc failed 0x%08X\n", (unsigned)rc); return false; }
    void* mem = NULL;
    rc = sceKernelMapDirectMemory(&mem, total, 0x33, 0, phys, align);
    if (rc < 0 || !mem) { printf("[NGL] map direct memory failed 0x%08X\n", (unsigned)rc); return false; }
    memset(mem, 0, total);
    s_fb[0] = mem;
    s_fb[1] = (uint8_t*)mem + each;

    OrbisVideoOutBufferAttribute attr;
    memset(&attr, 0, sizeof(attr));
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, w, h, w);
    rc = sceVideoOutRegisterBuffers(s_video, 0, s_fb, 2, &attr);
    if (rc < 0) { printf("[NGL] register buffers failed 0x%08X\n", (unsigned)rc); return false; }
    return true;
}

void present(const uint32_t* src) {
    if (s_video < 0) return;
    memcpy(s_fb[s_cur], src, (size_t)s_w * s_h * 4);
    sceVideoOutSubmitFlip(s_video, s_cur, 1, 0);
    OrbisKernelEvent ev;
    int n = 0;
    sceKernelWaitEqueue(s_flipQueue, &ev, 1, &n, NULL);
    s_cur ^= 1;
}

static inline float clampf01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Anti-aliased coverage of a rounded rectangle (centre-relative coordinates).
static inline float rrCov(float dx, float dy, float hw, float hh, float r) {
    float qx = fabsf(dx) - (hw - r);
    float qy = fabsf(dy) - (hh - r);
    float d;
    if (qx > 0.0f && qy > 0.0f) d = sqrtf(qx * qx + qy * qy) - r;
    else d = (qx > qy ? qx : qy) - r;
    return clampf01(0.5f - d);
}

static inline float rrDist(float dx, float dy, float hw, float hh, float r) {
    float qx = fabsf(dx) - (hw - r);
    float qy = fabsf(dy) - (hh - r);
    if (qx > 0.0f && qy > 0.0f) return sqrtf(qx * qx + qy * qy) - r;
    return (qx > qy ? qx : qy) - r;
}

static inline void bounds(const Canvas& c, float x, float y, float w, float h, int& x0, int& y0, int& x1, int& y1) {
    x0 = (int)floorf(x); y0 = (int)floorf(y);
    x1 = (int)ceilf(x + w); y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > c.w) x1 = c.w;
    if (y1 > c.h) y1 = c.h;
}

void fillRect(Canvas& c, int x, int y, int w, int h, uint32_t col, int alpha) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c.w ? c.w : x + w, y1 = y + h > c.h ? c.h : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        for (int xx = x0; xx < x1; xx++) blend(row[xx], col, alpha);
    }
}

void fillRoundRect(Canvas& c, float x, float y, float w, float h, float r, uint32_t col, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    int x0, y0, x1, y1;
    bounds(c, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        float dy = yy + 0.5f - cy;
        for (int xx = x0; xx < x1; xx++) {
            float cov = rrCov(xx + 0.5f - cx, dy, hw, hh, r);
            if (cov <= 0.0f) continue;
            blend(row[xx], col, (int)(alpha * cov));
        }
    }
}

void strokeRoundRect(Canvas& c, float x, float y, float w, float h, float r, float t, uint32_t col, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    int x0, y0, x1, y1;
    bounds(c, x, y, w, h, x0, y0, x1, y1);
    // Fast path: on rows away from the top and bottom edges, the part of the row
    // between the corner arcs is inside the outline and can be skipped. That part
    // ends where the arcs begin (|dx| = hw - r), not at hw - t: rounded corners
    // curve inwards, so skipping up to hw - t used to cut the arcs away. On pill
    // buttons (r = h / 2) only the straight top and bottom edges and short slivers
    // at the ends were left, with seams where the arcs should join the edges.
    // Every skipped pixel has distance < -(t + 1) from the outline, so it has no
    // stroke coverage.
    float skipX = hw - (r > t + 1.0f ? r : t + 1.0f);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        float dy = yy + 0.5f - cy;
        bool midRow = fabsf(dy) < hh - t - 1.0f;
        for (int xx = x0; xx < x1; xx++) {
            float dx = xx + 0.5f - cx;
            if (midRow && fabsf(dx) < skipX) {
                int nx = (int)floorf(cx + skipX) - 1;   // never moves backwards
                if (nx > xx) xx = nx;
                continue;
            }
            float d = rrDist(dx, dy, hw, hh, r);
            float cov = clampf01(0.5f - d) - clampf01(0.5f - (d + t));
            if (cov <= 0.0f) continue;
            blend(row[xx], col, (int)(alpha * cov));
        }
    }
}

void fillCircle(Canvas& c, float cx, float cy, float r, uint32_t col, int alpha) {
    int x0, y0, x1, y1;
    bounds(c, cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        float dy = yy + 0.5f - cy;
        for (int xx = x0; xx < x1; xx++) {
            float dx = xx + 0.5f - cx;
            float cov = clampf01(0.5f - (sqrtf(dx * dx + dy * dy) - r));
            if (cov <= 0.0f) continue;
            blend(row[xx], col, (int)(alpha * cov));
        }
    }
}

void strokeCircle(Canvas& c, float cx, float cy, float r, float t, uint32_t col, int alpha) {
    int x0, y0, x1, y1;
    bounds(c, cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        float dy = yy + 0.5f - cy;
        for (int xx = x0; xx < x1; xx++) {
            float dx = xx + 0.5f - cx;
            float d = sqrtf(dx * dx + dy * dy) - r;
            float cov = clampf01(0.5f - d) - clampf01(0.5f - (d + t));
            if (cov <= 0.0f) continue;
            blend(row[xx], col, (int)(alpha * cov));
        }
    }
}

static inline float edgeFn(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

void fillTriangle(Canvas& c, float ax, float ay, float bx, float by, float cx, float cy, uint32_t col, int alpha) {
    float minx = fminf(ax, fminf(bx, cx)), maxx = fmaxf(ax, fmaxf(bx, cx));
    float miny = fminf(ay, fminf(by, cy)), maxy = fmaxf(ay, fmaxf(by, cy));
    int x0, y0, x1, y1;
    bounds(c, minx, miny, maxx - minx, maxy - miny, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        for (int xx = x0; xx < x1; xx++) {
            float px = xx + 0.5f, py = yy + 0.5f;
            float w0 = edgeFn(bx, by, cx, cy, px, py);
            float w1 = edgeFn(cx, cy, ax, ay, px, py);
            float w2 = edgeFn(ax, ay, bx, by, px, py);
            if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) blend(row[xx], col, alpha);
        }
    }
}

uint32_t sample(const Image& im, float fx, float fy) {
    fx -= 0.5f; fy -= 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
    uint32_t ax = (uint32_t)((fx - x0) * 256.0f), ay = (uint32_t)((fy - y0) * 256.0f);
    int x1 = x0 + 1, y1 = y0 + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x0 > im.w - 1) x0 = im.w - 1;
    if (x1 > im.w - 1) x1 = im.w - 1;
    if (y0 > im.h - 1) y0 = im.h - 1;
    if (y1 > im.h - 1) y1 = im.h - 1;
    if (ax > 256) ax = 256;
    if (ay > 256) ay = 256;
    const uint32_t* p = im.px.data();
    uint32_t a = lerpPx(p[(size_t)y0 * im.w + x0], p[(size_t)y0 * im.w + x1], ax);
    uint32_t b = lerpPx(p[(size_t)y1 * im.w + x0], p[(size_t)y1 * im.w + x1], ax);
    return lerpPx(a, b, ay);
}

void drawImage(Canvas& c, const Image& im, float x, float y, float w, float h, float r, int alpha) {
    if (!im.ok() || w < 1 || h < 1 || alpha <= 0) return;
    float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    float sx = im.w / w, sy = im.h / h;
    int x0, y0, x1, y1;
    bounds(c, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = c.px + (size_t)yy * c.w;
        float py = yy + 0.5f;
        float v = (py - y) * sy;
        for (int xx = x0; xx < x1; xx++) {
            float px = xx + 0.5f;
            float cov = r > 0.0f ? rrCov(px - cx, py - cy, hw, hh, r) : 1.0f;
            if (cov <= 0.0f) continue;
            uint32_t s = sample(im, (px - x) * sx, v);
            int a = (int)(alpha * cov) * (int)(s >> 24) / 255;
            blend(row[xx], s, a);
        }
    }
}

void scaleImage(const Image& src, int w, int h, Image& out) {
    Image tmp;
    tmp.w = w; tmp.h = h;
    tmp.px.resize((size_t)w * h);
    float sx = (float)src.w / w, sy = (float)src.h / h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            tmp.px[(size_t)y * w + x] = sample(src, (x + 0.5f) * sx, (y + 0.5f) * sy);
    out = std::move(tmp);
}

void scaleCover(const Image& src, int w, int h, uint32_t* out) {
    float s = (float)w / src.w;
    if ((float)h / src.h > s) s = (float)h / src.h;
    float ox = (src.w - w / s) * 0.5f, oy = (src.h - h / s) * 0.5f;
    for (int y = 0; y < h; y++) {
        float fy = oy + (y + 0.5f) / s;
        for (int x = 0; x < w; x++) out[(size_t)y * w + x] = sample(src, ox + (x + 0.5f) / s, fy) | 0xFF000000u;
    }
}

bool loadImage(const char* path, Image& out, int maxDim) {
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load(path, &w, &h, &n, 4);
    if (!d) return false;
    if (w <= 0 || h <= 0) { stbi_image_free(d); return false; }
    Image tmp;
    tmp.w = w; tmp.h = h;
    tmp.px.resize((size_t)w * h);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const unsigned char* p = d + i * 4;
        tmp.px[i] = ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
    }
    stbi_image_free(d);
    if (maxDim > 0 && (w > maxDim || h > maxDim)) {
        float s = (float)maxDim / (w > h ? w : h);
        int nw = (int)(w * s), nh = (int)(h * s);
        if (nw < 1) nw = 1;
        if (nh < 1) nh = 1;
        scaleImage(tmp, nw, nh, out);
    } else {
        out = std::move(tmp);
    }
    return true;
}

} // namespace gfx
