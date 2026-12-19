#pragma once
// TrueType text rendering (stb_truetype) with a glyph cache.
#include <stdint.h>
#include <string>
#include <vector>
#include <unordered_map>
#include "gfx.h"

struct Glyph {
    int w = 0, h = 0, xoff = 0, yoff = 0;
    float adv = 0.0f;
    std::vector<uint8_t> bmp;
};

class Font {
public:
    bool load(const char* path);
    bool ok() const { return m_ok; }
    float width(float size, const char* utf8);
    float width(float size, const std::string& s) { return width(size, s.c_str()); }
    // y is the top of the text line
    void draw(Canvas& c, float size, float x, float y, const char* utf8, uint32_t color, int alpha);
    void draw(Canvas& c, float size, float x, float y, const std::string& s, uint32_t color, int alpha) { draw(c, size, x, y, s.c_str(), color, alpha); }

private:
    const Glyph& glyph(float size, uint32_t cp);
    std::vector<unsigned char> m_data;
    void* m_info = nullptr;
    bool m_ok = false;
    std::unordered_map<uint64_t, Glyph> m_cache;
};

uint32_t utf8Next(const char*& s);
