#include "font.h"
#include <stdio.h>
#include <math.h>
#include "stb_truetype.h"

uint32_t utf8Next(const char*& s) {
    const unsigned char* p = (const unsigned char*)s;
    uint32_t c = p[0];
    if (c < 0x80) { s += 1; return c; }
    int n = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
    if (n == 0) { s += 1; return '?'; }
    uint32_t cp = c & (0x3Fu >> n);
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) { s += i; return '?'; }
        cp = (cp << 6) | (p[i] & 0x3F);
    }
    s += n + 1;
    return cp;
}

bool Font::load(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    m_data.resize((size_t)n);
    size_t r = fread(m_data.data(), 1, (size_t)n, f);
    fclose(f);
    if (r != (size_t)n) return false;
    stbtt_fontinfo* info = new stbtt_fontinfo();
    if (!stbtt_InitFont(info, m_data.data(), stbtt_GetFontOffsetForIndex(m_data.data(), 0))) { delete info; return false; }
    m_info = info;
    m_cache.clear();
    m_ok = true;
    return true;
}

const Glyph& Font::glyph(float size, uint32_t cp) {
    uint64_t key = ((uint64_t)(uint32_t)(size * 4.0f) << 32) | cp;
    auto it = m_cache.find(key);
    if (it != m_cache.end()) return it->second;
    Glyph g;
    stbtt_fontinfo* info = (stbtt_fontinfo*)m_info;
    float sc = stbtt_ScaleForPixelHeight(info, size);
    int gi = stbtt_FindGlyphIndex(info, (int)cp);
    if (gi == 0 && cp != ' ') gi = stbtt_FindGlyphIndex(info, '?');
    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(info, gi, &adv, &lsb);
    g.adv = adv * sc;
    int w = 0, h = 0, xo = 0, yo = 0;
    unsigned char* b = stbtt_GetGlyphBitmap(info, 0, sc, gi, &w, &h, &xo, &yo);
    if (b) {
        g.w = w; g.h = h; g.xoff = xo; g.yoff = yo;
        g.bmp.assign(b, b + (size_t)w * h);
        stbtt_FreeBitmap(b, nullptr);
    }
    auto res = m_cache.emplace(key, std::move(g));
    return res.first->second;
}

float Font::width(float size, const char* s) {
    if (!m_ok || !s) return 0.0f;
    float w = 0.0f;
    while (*s) { uint32_t cp = utf8Next(s); w += glyph(size, cp).adv; }
    return w;
}

void Font::draw(Canvas& c, float size, float x, float y, const char* s, uint32_t color, int alpha) {
    if (!m_ok || !s || alpha <= 0) return;
    stbtt_fontinfo* info = (stbtt_fontinfo*)m_info;
    float sc = stbtt_ScaleForPixelHeight(info, size);
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(info, &asc, &desc, &gap);
    float base = y + asc * sc;
    float pen = x;
    while (*s) {
        uint32_t cp = utf8Next(s);
        const Glyph& g = glyph(size, cp);
        int gx = (int)floorf(pen + 0.5f) + g.xoff;
        int gy = (int)floorf(base + 0.5f) + g.yoff;
        for (int j = 0; j < g.h; j++) {
            int yy = gy + j;
            if (yy < 0 || yy >= c.h) continue;
            uint32_t* row = c.px + (size_t)yy * c.w;
            const uint8_t* src = g.bmp.data() + (size_t)j * g.w;
            for (int i = 0; i < g.w; i++) {
                int xx = gx + i;
                if (xx < 0 || xx >= c.w) continue;
                int a = src[i];
                if (!a) continue;
                gfx::blend(row[xx], color, a * alpha / 255);
            }
        }
        pen += g.adv;
    }
}
