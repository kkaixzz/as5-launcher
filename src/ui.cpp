// AS5 drawing kit (see ui.h). All shapes, icons and avatars are original and
// drawn in code; nothing here copies any console maker's artwork or glyphs.
#include "ui.h"
#include "apps.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <algorithm>

namespace ui {

const Accent ACCENTS[] = {
    { "Electric blue", 0xFF2F8CFFu, 0xFF4DA3FFu },
    { "Ice", 0xFF38BDF8u, 0xFF7DD3FCu },
    { "Violet", 0xFF8B5CF6u, 0xFFA78BFAu },
    { "Mint", 0xFF10B981u, 0xFF34D399u },
    { "Amber", 0xFFF59E0Bu, 0xFFFBBF24u },
    { "Rose", 0xFFF43F5Eu, 0xFFFB7185u },
};
const int ACCENT_COUNT = 6;
const char* BACKGROUND_NAMES[] = { "Game art", "Warm light", "Deep blue", "Aurora", "Pure black" };
const int BACKGROUND_COUNT = 5;

Canvas* cv = nullptr;
Font* reg = nullptr;
Font* bold = nullptr;

static int s_accent = 0, s_glass = 2, s_safe = 0;
static bool s_reduced = false;

void bind(Canvas* c, Font* r, Font* b) { cv = c; reg = r; bold = b; }
void setStyle(int accent, int glass, bool reducedMotion, int safeArea) {
    s_accent = (accent >= 0 && accent < ACCENT_COUNT) ? accent : 0;
    s_glass = glass < 0 ? 0 : (glass > 3 ? 3 : glass);
    s_reduced = reducedMotion;
    s_safe = safeArea < 0 ? 0 : (safeArea > 5 ? 5 : safeArea);
}
uint32_t accent() { return ACCENTS[s_accent].main; }
uint32_t accentSoft() { return ACCENTS[s_accent].soft; }
bool reduced() { return s_reduced; }
float mx() { return 96.0f + s_safe * 19.2f; }
float my() { return 40.0f + s_safe * 10.8f; }
float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
float smooth(float a, float b, float x) { float t = clamp01((x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
float approach(float cur, float target, float rate, float dt) {
    if (s_reduced) return target;
    return cur + (target - cur) * (1.0f - expf(-rate * dt));
}

// ---------------------------------------------------------------- text
void text(Font& f, float size, float x, float y, const std::string& s, uint32_t col, int a) { f.draw(*cv, size, x, y, s, col, a); }
float width(Font& f, float size, const std::string& s) { return f.width(size, s); }
void textC(Font& f, float size, float cx, float y, const std::string& s, uint32_t col, int a) { f.draw(*cv, size, cx - f.width(size, s) * 0.5f, y, s, col, a); }
void textR(Font& f, float size, float rx, float y, const std::string& s, uint32_t col, int a) { f.draw(*cv, size, rx - f.width(size, s), y, s, col, a); }

std::string fit(Font& f, float size, std::string s, float maxW) {
    if (f.width(size, s) <= maxW) return s;
    while (!s.empty() && f.width(size, s + "...") > maxW) {
        size_t i = s.size();
        do { i--; } while (i > 0 && (((unsigned char)s[i]) & 0xC0) == 0x80);
        s.resize(i);
    }
    return s + "...";
}

std::vector<std::string> wrap(Font& f, float size, const std::string& s, float maxW) {
    std::vector<std::string> out;
    std::string para;
    for (size_t i = 0; i <= s.size(); i++) {
        if (i == s.size() || s[i] == '\n') {
            std::string line, word;
            for (size_t j = 0; j <= para.size(); j++) {
                if (j == para.size() || para[j] == ' ') {
                    std::string cand = line.empty() ? word : line + " " + word;
                    if (!line.empty() && f.width(size, cand) > maxW) { out.push_back(line); line = word; }
                    else line = cand;
                    word.clear();
                } else {
                    word += para[j];
                }
            }
            out.push_back(fit(f, size, line, maxW));
            para.clear();
        } else {
            para += s[i];
        }
    }
    return out;
}

std::string initials(const std::string& s) {
    std::string r;
    bool start = true;
    for (char ch : s) {
        unsigned char c = (unsigned char)ch;
        if (c < 128 && isalnum(c)) {
            if (start) { r += (char)toupper(c); if (r.size() >= 2) break; }
            start = false;
        } else if (c == ' ' || c == '-' || c == ':' || c == '_') {
            start = true;
        }
    }
    if (r.empty()) r = "?";
    return r;
}

// ---------------------------------------------------------------- shapes
static void lineOn(Canvas& c, float x0, float y0, float x1, float y1, float th, uint32_t col, int a) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int n = (int)(len / (th * 0.35f)) + 1;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n;
        gfx::fillCircle(c, x0 + dx * t, y0 + dy * t, th * 0.5f, col, a);
    }
}
void line(float x0, float y0, float x1, float y1, float th, uint32_t c, int a) { lineOn(*cv, x0, y0, x1, y1, th, c, a); }

void panel(float x, float y, float w, float h, float r, int a) {
    static const int fill[4] = { 250, 236, 218, 196 };
    static const int edge[4] = { 18, 26, 34, 44 };
    gfx::fillRoundRect(*cv, x, y, w, h, r, mkRGB(18, 20, 26), a * fill[s_glass] / 255);
    gfx::fillRoundRect(*cv, x, y, w, h * 0.5f, r, WHITE, a * (4 + s_glass * 3) / 255);
    gfx::strokeRoundRect(*cv, x, y, w, h, r, 1.5f, WHITE, a * edge[s_glass] / 255);
}

void focusRing(float x, float y, float w, float h, float r, int a) {
    gfx::strokeRoundRect(*cv, x - 9, y - 9, w + 18, h + 18, r + 9, 6, accent(), a * 70 / 255);
    gfx::strokeRoundRect(*cv, x - 5, y - 5, w + 10, h + 10, r + 5, 3, WHITE, a);
}

void dim(int a) { gfx::fillRect(*cv, 0, 0, cv->w, cv->h, BLACK, a); }

void skeleton(float x, float y, float w, float h, float r, double t) {
    float p = 0.5f + 0.5f * sinf((float)t * 3.0f + x * 0.004f);
    gfx::fillRoundRect(*cv, x, y, w, h, r, mkRGB(40, 44, 54), 150 + (int)(60 * p));
}

void bar(float x, float y, float w, float h, float v, uint32_t col, int a) {
    v = clamp01(v);
    gfx::fillRoundRect(*cv, x, y, w, h, h * 0.5f, WHITE, a * 40 / 255);
    if (v > 0.0f) gfx::fillRoundRect(*cv, x, y, (w - h) * v + h, h, h * 0.5f, col, a);
}

// Original line icons, drawn from circles, lines and rounded rectangles.
void icon(int ic, float cx, float cy, float s, uint32_t c, int a) {
    Canvas& k = *cv;
    float t = s * 0.085f;
    if (t < 2.0f) t = 2.0f;
    switch (ic) {
    case IC_GEAR:
        gfx::strokeCircle(k, cx, cy, s * 0.2f, t, c, a);
        for (int i = 0; i < 8; i++) {
            float an = i * 0.7853982f;
            gfx::fillCircle(k, cx + cosf(an) * s * 0.33f, cy + sinf(an) * s * 0.33f, s * 0.075f, c, a);
        }
        break;
    case IC_BELL:
        gfx::strokeRoundRect(k, cx - s * 0.24f, cy - s * 0.32f, s * 0.48f, s * 0.54f, s * 0.22f, t, c, a);
        line(cx - s * 0.34f, cy + s * 0.22f, cx + s * 0.34f, cy + s * 0.22f, t, c, a);
        gfx::fillCircle(k, cx, cy + s * 0.36f, s * 0.07f, c, a);
        break;
    case IC_USER:
        gfx::strokeCircle(k, cx, cy - s * 0.16f, s * 0.16f, t, c, a);
        gfx::strokeRoundRect(k, cx - s * 0.3f, cy + s * 0.08f, s * 0.6f, s * 0.3f, s * 0.15f, t, c, a);
        break;
    case IC_FRIENDS:
        gfx::strokeCircle(k, cx - s * 0.13f, cy - s * 0.14f, s * 0.13f, t, c, a);
        gfx::strokeCircle(k, cx + s * 0.17f, cy - s * 0.1f, s * 0.11f, t, c, a);
        gfx::strokeRoundRect(k, cx - s * 0.38f, cy + s * 0.07f, s * 0.48f, s * 0.26f, s * 0.13f, t, c, a);
        gfx::strokeRoundRect(k, cx + s * 0.02f, cy + s * 0.1f, s * 0.34f, s * 0.22f, s * 0.11f, t, c, a);
        break;
    case IC_PLUS:
        line(cx - s * 0.3f, cy, cx + s * 0.3f, cy, t * 1.2f, c, a);
        line(cx, cy - s * 0.3f, cx, cy + s * 0.3f, t * 1.2f, c, a);
        break;
    case IC_MUSIC:
        gfx::fillCircle(k, cx - s * 0.14f, cy + s * 0.22f, s * 0.11f, c, a);
        line(cx - s * 0.04f, cy + s * 0.22f, cx - s * 0.04f, cy - s * 0.3f, t, c, a);
        line(cx - s * 0.04f, cy - s * 0.3f, cx + s * 0.22f, cy - s * 0.18f, t, c, a);
        break;
    case IC_DOWNLOAD:
        line(cx, cy - s * 0.32f, cx, cy + s * 0.12f, t, c, a);
        line(cx - s * 0.18f, cy - s * 0.04f, cx, cy + s * 0.14f, t, c, a);
        line(cx + s * 0.18f, cy - s * 0.04f, cx, cy + s * 0.14f, t, c, a);
        line(cx - s * 0.3f, cy + s * 0.32f, cx + s * 0.3f, cy + s * 0.32f, t, c, a);
        break;
    case IC_SPEAKER:
        gfx::fillRoundRect(k, cx - s * 0.32f, cy - s * 0.1f, s * 0.16f, s * 0.2f, s * 0.03f, c, a);
        gfx::fillTriangle(k, cx - s * 0.2f, cy, cx - s * 0.02f, cy - s * 0.28f, cx - s * 0.02f, cy + s * 0.28f, c, a);
        line(cx + s * 0.12f, cy - s * 0.1f, cx + s * 0.12f, cy + s * 0.1f, t, c, a);
        line(cx + s * 0.26f, cy - s * 0.2f, cx + s * 0.26f, cy + s * 0.2f, t, c, a);
        break;
    case IC_PAD:
        gfx::strokeRoundRect(k, cx - s * 0.4f, cy - s * 0.2f, s * 0.8f, s * 0.4f, s * 0.2f, t, c, a);
        line(cx - s * 0.24f, cy, cx - s * 0.1f, cy, t, c, a);
        line(cx - s * 0.17f, cy - s * 0.07f, cx - s * 0.17f, cy + s * 0.07f, t, c, a);
        gfx::fillCircle(k, cx + s * 0.13f, cy, s * 0.04f, c, a);
        gfx::fillCircle(k, cx + s * 0.23f, cy, s * 0.04f, c, a);
        break;
    case IC_POWER:
        gfx::strokeCircle(k, cx, cy + s * 0.03f, s * 0.27f, t, c, a);
        line(cx, cy - s * 0.38f, cx, cy - s * 0.02f, t, c, a);
        break;
    case IC_INFO:
        gfx::strokeCircle(k, cx, cy, s * 0.3f, t, c, a);
        gfx::fillCircle(k, cx, cy - s * 0.13f, s * 0.04f, c, a);
        line(cx, cy - s * 0.02f, cx, cy + s * 0.16f, t, c, a);
        break;
    case IC_STORAGE:
        gfx::strokeRoundRect(k, cx - s * 0.36f, cy - s * 0.16f, s * 0.72f, s * 0.32f, s * 0.08f, t, c, a);
        gfx::fillCircle(k, cx + s * 0.22f, cy, s * 0.04f, c, a);
        line(cx - s * 0.24f, cy, cx + s * 0.06f, cy, t, c, a);
        break;
    case IC_NETWORK:
        for (int i = 0; i < 3; i++) {
            float h = s * (0.18f + 0.16f * i);
            gfx::fillRoundRect(k, cx - s * 0.3f + i * s * 0.22f, cy + s * 0.3f - h, s * 0.14f, h, s * 0.04f, c, a);
        }
        break;
    case IC_DISPLAY:
        gfx::strokeRoundRect(k, cx - s * 0.36f, cy - s * 0.26f, s * 0.72f, s * 0.44f, s * 0.06f, t, c, a);
        line(cx - s * 0.16f, cy + s * 0.32f, cx + s * 0.16f, cy + s * 0.32f, t, c, a);
        break;
    case IC_PALETTE:
        gfx::strokeCircle(k, cx, cy, s * 0.32f, t, c, a);
        gfx::fillCircle(k, cx - s * 0.12f, cy - s * 0.1f, s * 0.05f, c, a);
        gfx::fillCircle(k, cx + s * 0.1f, cy - s * 0.13f, s * 0.05f, c, a);
        gfx::fillCircle(k, cx + s * 0.14f, cy + s * 0.08f, s * 0.05f, c, a);
        break;
    case IC_PLAY:
        gfx::fillTriangle(k, cx - s * 0.18f, cy - s * 0.26f, cx - s * 0.18f, cy + s * 0.26f, cx + s * 0.26f, cy, c, a);
        break;
    case IC_PAUSE:
        gfx::fillRoundRect(k, cx - s * 0.2f, cy - s * 0.26f, s * 0.13f, s * 0.52f, s * 0.03f, c, a);
        gfx::fillRoundRect(k, cx + s * 0.07f, cy - s * 0.26f, s * 0.13f, s * 0.52f, s * 0.03f, c, a);
        break;
    case IC_NEXT:
        gfx::fillTriangle(k, cx - s * 0.24f, cy - s * 0.24f, cx - s * 0.24f, cy + s * 0.24f, cx + s * 0.12f, cy, c, a);
        gfx::fillRoundRect(k, cx + s * 0.14f, cy - s * 0.24f, s * 0.1f, s * 0.48f, s * 0.03f, c, a);
        break;
    case IC_CHECK:
        line(cx - s * 0.26f, cy, cx - s * 0.06f, cy + s * 0.2f, t * 1.2f, c, a);
        line(cx - s * 0.06f, cy + s * 0.2f, cx + s * 0.28f, cy - s * 0.2f, t * 1.2f, c, a);
        break;
    case IC_TRASH:
        gfx::strokeRoundRect(k, cx - s * 0.22f, cy - s * 0.18f, s * 0.44f, s * 0.5f, s * 0.06f, t, c, a);
        line(cx - s * 0.32f, cy - s * 0.26f, cx + s * 0.32f, cy - s * 0.26f, t, c, a);
        line(cx - s * 0.08f, cy - s * 0.34f, cx + s * 0.08f, cy - s * 0.34f, t, c, a);
        break;
    case IC_EDIT:
        line(cx - s * 0.24f, cy + s * 0.24f, cx + s * 0.22f, cy - s * 0.22f, t * 1.3f, c, a);
        line(cx - s * 0.3f, cy + s * 0.32f, cx - s * 0.2f, cy + s * 0.3f, t, c, a);
        break;
    case IC_LIBRARY:
        for (int i = 0; i < 4; i++) {
            float ox = (i % 2) ? s * 0.04f : -s * 0.3f, oy = (i / 2) ? s * 0.04f : -s * 0.3f;
            gfx::strokeRoundRect(k, cx + ox, cy + oy, s * 0.26f, s * 0.26f, s * 0.06f, t, c, a);
        }
        break;
    case IC_SYSTEM:
        gfx::strokeRoundRect(k, cx - s * 0.36f, cy - s * 0.12f, s * 0.72f, s * 0.26f, s * 0.06f, t, c, a);
        line(cx - s * 0.26f, cy + s * 0.01f, cx - s * 0.02f, cy + s * 0.01f, t, c, a);
        break;
    case IC_SORT:
        line(cx - s * 0.3f, cy - s * 0.2f, cx + s * 0.3f, cy - s * 0.2f, t, c, a);
        line(cx - s * 0.3f, cy, cx + s * 0.14f, cy, t, c, a);
        line(cx - s * 0.3f, cy + s * 0.2f, cx - s * 0.02f, cy + s * 0.2f, t, c, a);
        break;
    case IC_SEARCH:
        gfx::strokeCircle(k, cx - s * 0.06f, cy - s * 0.06f, s * 0.22f, t, c, a);
        line(cx + s * 0.1f, cy + s * 0.1f, cx + s * 0.3f, cy + s * 0.3f, t * 1.2f, c, a);
        break;
    case IC_HOME:
        line(cx - s * 0.32f, cy - s * 0.02f, cx, cy - s * 0.3f, t, c, a);
        line(cx, cy - s * 0.3f, cx + s * 0.32f, cy - s * 0.02f, t, c, a);
        gfx::strokeRoundRect(k, cx - s * 0.22f, cy - s * 0.06f, s * 0.44f, s * 0.36f, s * 0.04f, t, c, a);
        break;
    case IC_SWITCHER:
        gfx::strokeRoundRect(k, cx - s * 0.34f, cy - s * 0.2f, s * 0.3f, s * 0.4f, s * 0.06f, t, c, a);
        gfx::strokeRoundRect(k, cx + s * 0.04f, cy - s * 0.2f, s * 0.3f, s * 0.4f, s * 0.06f, t, c, a);
        break;
    case IC_MIC:
        gfx::strokeRoundRect(k, cx - s * 0.1f, cy - s * 0.32f, s * 0.2f, s * 0.38f, s * 0.1f, t, c, a);
        line(cx - s * 0.22f, cy - s * 0.02f, cx - s * 0.22f, cy + s * 0.04f, t, c, a);
        line(cx + s * 0.22f, cy - s * 0.02f, cx + s * 0.22f, cy + s * 0.04f, t, c, a);
        line(cx - s * 0.22f, cy + s * 0.04f, cx, cy + s * 0.18f, t, c, a);
        line(cx + s * 0.22f, cy + s * 0.04f, cx, cy + s * 0.18f, t, c, a);
        line(cx, cy + s * 0.18f, cx, cy + s * 0.32f, t, c, a);
        break;
    case IC_CLOCK:
        gfx::strokeCircle(k, cx, cy, s * 0.3f, t, c, a);
        line(cx, cy, cx, cy - s * 0.18f, t, c, a);
        line(cx, cy, cx + s * 0.13f, cy + s * 0.06f, t, c, a);
        break;
    case IC_TROPHY:
        gfx::strokeRoundRect(k, cx - s * 0.2f, cy - s * 0.3f, s * 0.4f, s * 0.34f, s * 0.14f, t, c, a);
        line(cx, cy + s * 0.04f, cx, cy + s * 0.22f, t, c, a);
        line(cx - s * 0.16f, cy + s * 0.28f, cx + s * 0.16f, cy + s * 0.28f, t, c, a);
        break;
    case IC_NEWS:
        gfx::strokeRoundRect(k, cx - s * 0.32f, cy - s * 0.28f, s * 0.64f, s * 0.56f, s * 0.06f, t, c, a);
        line(cx - s * 0.18f, cy - s * 0.12f, cx + s * 0.18f, cy - s * 0.12f, t, c, a);
        line(cx - s * 0.18f, cy + s * 0.02f, cx + s * 0.18f, cy + s * 0.02f, t, c, a);
        line(cx - s * 0.18f, cy + s * 0.15f, cx + s * 0.06f, cy + s * 0.15f, t, c, a);
        break;
    default:
        gfx::strokeCircle(k, cx, cy, s * 0.3f, t, c, a);
        break;
    }
}

// ---------------------------------------------------------------- controls
float hint(float x, float y, const std::string& key, const std::string& label, int a) {
    float kw = bold->width(22, key) + 28;
    gfx::fillRoundRect(*cv, x, y + 3, kw, 34, 17, WHITE, a * 46 / 255);
    bold->draw(*cv, 22, x + 14, y + 6, key, WHITE, a * 235 / 255);
    reg->draw(*cv, 26, x + kw + 12, y + 3, label, WHITE, a * 215 / 255);
    return x + kw + 12 + reg->width(26, label) + 40;
}

void hintsRight(const std::vector<std::pair<std::string, std::string>>& h, int a) {
    float total = 0;
    for (const auto& p : h) total += bold->width(22, p.first) + 28 + 12 + reg->width(26, p.second) + 40;
    float x = cv->w - mx() - total + 40, y = cv->h - my() - 52;
    for (const auto& p : h) x = hint(x, y, p.first, p.second, a);
}

void button(float x, float y, float w, float h, const std::string& label, bool focused, bool primary, int a, int ic) {
    uint32_t bg = (primary || focused) ? WHITE : mkRGB(255, 255, 255);
    int ba = (primary || focused) ? a : a * 40 / 255;
    gfx::fillRoundRect(*cv, x, y, w, h, h * 0.5f, bg, ba);
    if (!focused && !primary) gfx::strokeRoundRect(*cv, x, y, w, h, h * 0.5f, 1.5f, WHITE, a * 70 / 255);
    uint32_t fg = (primary || focused) ? BLACK : WHITE;
    float fs = h * 0.4f;
    float tw = bold->width(fs, label) + (ic >= 0 ? fs * 1.2f : 0.0f);
    float tx = x + (w - tw) * 0.5f;
    if (ic >= 0) { icon(ic, tx + fs * 0.45f, y + h * 0.5f, fs * 1.1f, fg, a); tx += fs * 1.2f; }
    bold->draw(*cv, fs, tx, y + (h - fs) * 0.5f - fs * 0.12f, label, fg, a);
    if (focused) gfx::strokeRoundRect(*cv, x - 6, y - 6, w + 12, h + 12, h * 0.5f + 6, 3, accent(), a * 160 / 255);
}

void toggle(float x, float y, bool on, int a) {
    float w = 84, h = 44;
    gfx::fillRoundRect(*cv, x, y, w, h, h * 0.5f, on ? accent() : mkRGB(70, 74, 86), a);
    gfx::fillCircle(*cv, on ? x + w - h * 0.5f : x + h * 0.5f, y + h * 0.5f, h * 0.5f - 5, WHITE, a);
}

void slider(float x, float y, float w, int value, int lo, int hi, bool focused, int a) {
    float v = hi > lo ? (float)(value - lo) / (hi - lo) : 0.0f;
    bar(x, y + 18, w, 10, v, focused ? accent() : WHITE, a);
    gfx::fillCircle(*cv, x + 5 + (w - 10) * clamp01(v), y + 23, focused ? 15 : 12, WHITE, a);
}

static uint32_t hashStr(const std::string& s) {
    uint32_t h = 2166136261u;
    for (char c : s) { h ^= (unsigned char)c; h *= 16777619u; }
    return h;
}

// Game tile: the title's own icon0.png, or a clean AS5 fallback tile.
void tile(const AppEntry* e, float x, float y, float s, bool focused, int a) {
    float r = s * 0.12f;
    if (focused) gfx::fillRoundRect(*cv, x - 4, y + 14, s + 8, s + 8, r + 4, BLACK, a * 90 / 255);
    if (e && e->icon.ok()) {
        gfx::drawImage(*cv, e->icon, x, y, s, s, r, a);
    } else {
        uint32_t h = e ? hashStr(e->id) : 7u;
        gfx::fillRoundRect(*cv, x, y, s, s, r, mkRGB(22 + (h & 15), 24 + ((h >> 4) & 15), 32 + ((h >> 8) & 31)), a);
        gfx::fillRoundRect(*cv, x, y, s, s * 0.5f, r, WHITE, a * 14 / 255);
        std::string ini = initials(e ? (e->name.empty() ? e->id : e->name) : std::string("AS5"));
        float fs = s * 0.3f;
        textC(*bold, fs, x + s * 0.5f, y + (s - fs) * 0.5f - fs * 0.1f, ini, WHITE, a * 225 / 255);
        textC(*bold, s * 0.09f, x + s * 0.5f, y + s * 0.8f, "AS5", WHITE, a * 90 / 255);
    }
    if (focused) gfx::strokeRoundRect(*cv, x - 7, y - 7, s + 14, s + 14, r + 7, 4, WHITE, a);
}

// ---------------------------------------------------------------- rows
static float rowH(Row& r, float w) {
    float h = 84;
    if (!r.note.empty()) h += 34.0f * (float)wrap(*reg, 24, r.note, w - 80).size();
    return h;
}
float rowsHeight(std::vector<Row>& rows, float w) {
    float h = 0;
    for (auto& r : rows) h += rowH(r, w) + 10;
    return h;
}
float rowTop(std::vector<Row>& rows, int index, float w) {
    float y = 0;
    for (int i = 0; i < index && i < (int)rows.size(); i++) y += rowH(rows[i], w) + 10;
    return y;
}

bool rowsHandle(std::vector<Row>& rows, Focus& f, int baseId);   // defined in app.cpp (needs input/audio)

void rowsDraw(std::vector<Row>& rows, Focus& f, int baseId, int group, float x, float y, float w,
              float clipTop, float clipBottom, int a, bool reg_) {
    for (size_t i = 0; i < rows.size(); i++) {
        Row& r = rows[i];
        float h = rowH(r, w);
        int id = baseId + (int)i;
        if (reg_) f.add(id, group, x, y, w, h);
        bool vis = y + h > clipTop && y < clipBottom;
        bool foc = f.is(id);
        if (vis) {
            if (foc) gfx::fillRoundRect(*cv, x, y, w, h, 20, WHITE, a * 30 / 255);
            if (foc) gfx::strokeRoundRect(*cv, x, y, w, h, 20, 2.5f, accent(), a * 200 / 255);
            uint32_t lc = r.kind == ROW_INFO ? SUBTLE : WHITE;
            reg->draw(*cv, 30, x + 32, y + 22, r.label, lc, a);
            float rx = x + w - 32;
            if (r.kind == ROW_TOGGLE && r.bval) toggle(rx - 84, y + 20, *r.bval, a);
            else if (r.kind == ROW_SLIDER && r.ival) {
                std::string v = std::to_string(*r.ival);
                textR(*bold, 28, rx, y + 24, v, WHITE, a);
                slider(rx - 360, y + 20, 290, *r.ival, r.lo, r.hi, foc, a);
            } else if (r.kind == ROW_CHOICE && r.ival && !r.choices.empty()) {
                int n = (int)r.choices.size();
                int v = *r.ival;
                if (v < 0) v = 0;
                if (v >= n) v = n - 1;
                std::string s = r.choices[v];
                float tw = bold->width(28, s);
                textR(*bold, 28, rx - 40, y + 24, s, WHITE, a);
                if (foc) {
                    line(rx - 52 - tw - 22, y + 42, rx - 52 - tw - 12, y + 34, 3, WHITE, a);
                    line(rx - 52 - tw - 22, y + 42, rx - 52 - tw - 12, y + 50, 3, WHITE, a);
                }
                line(rx - 22, y + 34, rx - 12, y + 42, 3, WHITE, foc ? a : a / 2);
                line(rx - 22, y + 50, rx - 12, y + 42, 3, WHITE, foc ? a : a / 2);
            } else if (r.kind == ROW_ACTION) {
                if (!r.value.empty()) textR(*reg, 26, rx - 40, y + 26, r.value, SUBTLE, a);
                line(rx - 22, y + 34, rx - 12, y + 42, 3, WHITE, a);
                line(rx - 22, y + 50, rx - 12, y + 42, 3, WHITE, a);
            } else if (!r.value.empty()) {
                float maxW = w * 0.55f;
                textR(*reg, 28, rx, y + 24, fit(*reg, 28, r.value, maxW), WHITE, a);
            }
            if (!r.note.empty()) {
                float ny = y + 72;
                for (const auto& l : wrap(*reg, 24, r.note, w - 80)) { reg->draw(*cv, 24, x + 32, ny, l, MUTED, a); ny += 34; }
            }
        }
        y += h + 10;
    }
}

// ---------------------------------------------------------------- avatars
struct AvatarImg { Image img; std::string file; std::string name; };
static std::vector<AvatarImg> s_avatars;
static const int GEN_AVATARS = 8;
static const char* GEN_NAMES[GEN_AVATARS] = { "Orbit", "Wave", "Peaks", "Bolt", "Rings", "Dots", "Spark", "Moon" };
static const uint32_t GEN_COLS[GEN_AVATARS][2] = {
    { 0x1E3A8A, 0x2F8CFF }, { 0x0F766E, 0x22D3EE }, { 0x5B21B6, 0xA78BFA }, { 0x9D174D, 0xFB7185 },
    { 0x065F46, 0x34D399 }, { 0x92400E, 0xFBBF24 }, { 0x1F2937, 0x64748B }, { 0x0C4A6E, 0x38BDF8 },
};

static void makeAvatar(int i, Image& img) {
    const int S = 256;
    img.w = S; img.h = S;
    img.px.assign((size_t)S * S, 0xFF000000u);
    Canvas c; c.px = img.px.data(); c.w = S; c.h = S;
    uint32_t a = GEN_COLS[i][0] | 0xFF000000u, b = GEN_COLS[i][1] | 0xFF000000u;
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++)
            img.px[(size_t)y * S + x] = lerpPx(a, b, (uint32_t)((x + (S - y)) * 128 / S));
    uint32_t w = WHITE;
    int al = 230;
    switch (i) {
    case 0:
        gfx::strokeCircle(c, 128, 128, 68, 12, w, al);
        gfx::fillCircle(c, 128 + 68 * 0.77f, 128 - 68 * 0.64f, 18, w, al);
        break;
    case 1:
        for (int k = 0; k < 3; k++) {
            float yb = 92 + k * 36;
            for (int x = 40; x < 216; x += 4)
                lineOn(c, (float)x, yb + 14 * sinf(x * 0.05f), (float)x + 4, yb + 14 * sinf((x + 4) * 0.05f), 9, w, al);
        }
        break;
    case 2:
        lineOn(c, 40, 190, 100, 100, 12, w, al); lineOn(c, 100, 100, 140, 160, 12, w, al);
        lineOn(c, 140, 160, 175, 120, 12, w, al); lineOn(c, 175, 120, 220, 190, 12, w, al);
        gfx::fillCircle(c, 182, 70, 18, w, al);
        break;
    case 3:
        lineOn(c, 150, 40, 100, 135, 16, w, al); lineOn(c, 100, 135, 158, 125, 16, w, al);
        lineOn(c, 158, 125, 108, 220, 16, w, al);
        break;
    case 4:
        for (int k = 0; k < 3; k++) gfx::strokeCircle(c, 70, 190, 60.0f + k * 42, 10, w, al - k * 50);
        break;
    case 5:
        for (int yy = 0; yy < 4; yy++)
            for (int xx = 0; xx < 4; xx++)
                gfx::fillCircle(c, 74 + xx * 36.0f, 74 + yy * 36.0f, (xx + yy) % 2 ? 9.0f : 13.0f, w, al);
        break;
    case 6:
        for (int k = 0; k < 4; k++) {
            float an = k * 0.7853982f;
            lineOn(c, 128 - cosf(an) * 70, 128 - sinf(an) * 70, 128 + cosf(an) * 70, 128 + sinf(an) * 70, 10, w, al);
        }
        gfx::fillCircle(c, 128, 128, 20, w, al);
        break;
    default:
        gfx::fillCircle(c, 128, 128, 70, w, al);
        gfx::fillCircle(c, 158, 108, 62, lerpPx(a, b, 140), 255);
        break;
    }
}

void reloadCustomAvatars() {
    s_avatars.resize(GEN_AVATARS);
    DIR* d = opendir("/data/AS5/avatars");
    if (!d) return;
    std::vector<std::string> names;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        std::string n = e->d_name;
        std::string low = n;
        for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
        bool img = low.size() > 4 && (low.compare(low.size() - 4, 4, ".png") == 0 || low.compare(low.size() - 4, 4, ".jpg") == 0 ||
                                      (low.size() > 5 && low.compare(low.size() - 5, 5, ".jpeg") == 0));
        if (img && names.size() < 24) names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const auto& n : names) {
        Image src;
        std::string p = "/data/AS5/avatars/" + n;
        if (!gfx::loadImage(p.c_str(), src, 512)) continue;
        AvatarImg av;
        av.img.w = 256; av.img.h = 256;
        av.img.px.resize(256 * 256);
        gfx::scaleCover(src, 256, 256, av.img.px.data());
        av.file = n;
        av.name = n;
        s_avatars.push_back(std::move(av));
    }
}

int avatarCount() { return (int)s_avatars.size(); }
int generatedAvatarCount() { return GEN_AVATARS; }
std::string avatarName(int i) {
    if (i < 0 || i >= (int)s_avatars.size()) return "Avatar";
    return s_avatars[i].name;
}
int avatarIndexFor(const as5::Profile& p) {
    if (!p.avatarFile.empty())
        for (int i = GEN_AVATARS; i < (int)s_avatars.size(); i++) if (s_avatars[i].file == p.avatarFile) return i;
    return (p.avatar >= 0 && p.avatar < GEN_AVATARS) ? p.avatar : 0;
}
void setAvatar(as5::Profile& p, int index) {
    if (index >= GEN_AVATARS && index < (int)s_avatars.size()) { p.avatarFile = s_avatars[index].file; }
    else { p.avatarFile.clear(); p.avatar = (index >= 0 && index < GEN_AVATARS) ? index : 0; }
}
void avatarAt(int index, float cx, float cy, float r, int a) {
    if (index < 0 || index >= (int)s_avatars.size()) index = 0;
    if (s_avatars.empty()) { gfx::fillCircle(*cv, cx, cy, r, accent(), a); return; }
    gfx::drawImage(*cv, s_avatars[index].img, cx - r, cy - r, 2 * r, 2 * r, r, a);
}
void avatar(const as5::Profile& p, float cx, float cy, float r, int a) {
    if (p.guest) {
        gfx::fillCircle(*cv, cx, cy, r, mkRGB(52, 56, 66), a);
        icon(IC_USER, cx, cy, r * 1.1f, WHITE, a * 200 / 255);
        return;
    }
    avatarAt(avatarIndexFor(p), cx, cy, r, a);
}

// ---------------------------------------------------------------- logo
static std::vector<uint8_t> s_logo;
static int s_logoW = 0, s_logoH = 0;

static void buildLogo() {
    const float size = 170.0f, track = 18.0f;
    const char* letters[3] = { "A", "S", "5" };
    float w = 0;
    for (int i = 0; i < 3; i++) w += bold->width(size, letters[i]) + (i < 2 ? track : 0.0f);
    s_logoW = (int)w + 24;
    s_logoH = (int)(size * 1.3f);
    std::vector<uint32_t> px((size_t)s_logoW * s_logoH, 0xFF000000u);
    Canvas c; c.px = px.data(); c.w = s_logoW; c.h = s_logoH;
    float x = 12;
    for (int i = 0; i < 3; i++) {
        bold->draw(c, size, x, 0, letters[i], WHITE, 255);
        x += bold->width(size, letters[i]) + track;
    }
    s_logo.resize(px.size());
    for (size_t i = 0; i < px.size(); i++) s_logo[i] = (uint8_t)(px[i] & 255);
}

void logo(float cx, float cy, int a, float sweep) {
    if (s_logoW <= 0 || a <= 0) return;
    int x0 = (int)(cx - s_logoW * 0.5f), y0 = (int)(cy - s_logoH * 0.5f);
    uint32_t ac = accentSoft() | 0xFF000000u;
    float sx = -0.25f + sweep * 1.5f;
    for (int y = 0; y < s_logoH; y++) {
        int yy = y0 + y;
        if (yy < 0 || yy >= cv->h) continue;
        uint32_t* row = cv->px + (size_t)yy * cv->w;
        for (int x = 0; x < s_logoW; x++) {
            int m = s_logo[(size_t)y * s_logoW + x];
            if (!m) continue;
            int xx = x0 + x;
            if (xx < 0 || xx >= cv->w) continue;
            uint32_t col = WHITE;
            if (sweep >= 0.0f) {
                float u = (float)x / s_logoW + (float)y / s_logoH * 0.25f;
                float d = (u - sx) / 0.07f;
                float band = expf(-d * d);
                if (band > 0.02f) col = lerpPx(WHITE, ac, (uint32_t)(band * 150.0f));
            }
            gfx::blend(row[xx], col, m * a / 255);
        }
    }
}

// ---------------------------------------------------------------- warm backdrop
static std::vector<uint32_t> s_warm;
static std::vector<uint8_t> s_beam;   // light intensity per 8x8 cell, for the particles

static void buildWarm(int W, int H) {
    s_warm.resize((size_t)W * H);
    s_beam.assign((size_t)(W / 8 + 1) * (H / 8 + 1), 0);
    const float sx = -0.06f, sy = -0.12f;              // light source above the top-left corner
    const float dirx = 0.80f, diry = 0.60f;            // beam direction (down and right)
    for (int y = 0; y < H; y++) {
        float fy = (float)y / H;
        for (int x = 0; x < W; x++) {
            float fx = (float)x / W;
            float vx = (fx - sx) * 1.78f, vy = fy - sy;
            float dist = sqrtf(vx * vx + vy * vy) + 1e-4f;
            float cosang = (vx * dirx + vy * diry) / dist;
            float ang = acosf(cosang > 1.0f ? 1.0f : (cosang < -1.0f ? -1.0f : cosang));
            float beam = expf(-(ang / 0.30f) * (ang / 0.30f)) / (1.0f + dist * 1.6f);
            float core = expf(-dist * dist * 9.0f);
            float i = beam * 0.85f + core * 0.55f;
            float vig = 1.0f - 0.35f * smooth(0.4f, 1.3f, sqrtf((fx - 0.5f) * (fx - 0.5f) + (fy - 0.5f) * (fy - 0.5f)) * 1.6f);
            float r = 5 + 200 * i * vig, g = 4 + 160 * i * vig, b = 3 + 112 * i * vig;
            s_warm[(size_t)y * W + x] = mkRGB((int)r, (int)g, (int)b);
            if ((x & 7) == 0 && (y & 7) == 0) s_beam[(size_t)(y / 8) * (W / 8 + 1) + x / 8] = (uint8_t)(clamp01(i * 2.2f) * 255);
        }
    }
}

void warmBackdrop(uint32_t* dst, float strength) {
    size_t n = s_warm.size();
    if (!n) return;
    if (strength >= 0.999f) { memcpy(dst, s_warm.data(), n * 4); return; }
    uint32_t t = (uint32_t)(clamp01(strength) * 256.0f);
    for (size_t i = 0; i < n; i++) dst[i] = lerpPx(0xFF000000u, s_warm[i], t);
}

struct Particle { float x, y, r, vx, vy, phase, speed; int warm; };
static std::vector<Particle> s_parts;
static uint32_t s_seed = 12345u;
static float rnd() { s_seed = s_seed * 1664525u + 1013904223u; return (float)((s_seed >> 8) & 0xFFFFFF) / 16777216.0f; }

static void initParticles(int W, int H) {
    s_parts.clear();
    for (int i = 0; i < 46; i++) {
        Particle p;
        p.x = rnd() * W; p.y = rnd() * H;
        p.r = 2.0f + rnd() * rnd() * 26.0f;
        p.vx = 4.0f + rnd() * 10.0f; p.vy = -3.0f - rnd() * 8.0f;
        p.phase = rnd() * 6.28f; p.speed = 0.3f + rnd() * 0.9f;
        p.warm = rnd() < 0.75f ? 1 : 0;
        s_parts.push_back(p);
    }
}

void bokeh(double t, float dt, int a) {
    if (s_parts.empty() || a <= 0) return;
    int W = cv->w, H = cv->h;
    float mv = s_reduced ? 0.0f : 1.0f;
    for (auto& p : s_parts) {
        p.x += p.vx * dt * mv; p.y += p.vy * dt * mv;
        if (p.x > W + 40) p.x = -40;
        if (p.y < -40) p.y = H + 40;
        int cx = (int)p.x / 8, cy = (int)p.y / 8;
        float light = 0.25f;
        if (cx >= 0 && cy >= 0 && cx <= W / 8 && cy <= H / 8) light += s_beam[(size_t)cy * (W / 8 + 1) + cx] / 255.0f;
        float tw = 0.65f + 0.35f * sinf((float)t * p.speed + p.phase);
        int al = (int)(a * clamp01(light) * tw * (p.r > 12 ? 0.22f : 0.5f));
        uint32_t col = p.warm ? mkRGB(255, 214, 150) : mkRGB(255, 246, 232);
        gfx::fillCircle(*cv, p.x, p.y, p.r, col, al / 2);
        gfx::fillCircle(*cv, p.x, p.y, p.r * 0.62f, col, al / 2);
    }
}

void buildAssets() {
    buildLogo();
    s_avatars.clear();
    s_avatars.resize(GEN_AVATARS);
    for (int i = 0; i < GEN_AVATARS; i++) { makeAvatar(i, s_avatars[i].img); s_avatars[i].name = GEN_NAMES[i]; }
    reloadCustomAvatars();
    buildWarm(cv->w, cv->h);
    initParticles(cv->w, cv->h);
}

// ---------------------------------------------------------------- formatting
std::string duration(long long s) {
    if (s < 60) return s <= 0 ? std::string("0m") : std::string("<1m");
    long long h = s / 3600, m = (s % 3600) / 60;
    char b[48];
    if (h > 0) snprintf(b, sizeof(b), "%lldh %02lldm", h, m);
    else snprintf(b, sizeof(b), "%lldm", m);
    return b;
}

std::string ago(long long epoch) {
    if (epoch <= 0) return "never";
    long long d = (long long)time(nullptr) - epoch;
    if (d < 0) d = 0;
    char b[48];
    if (d < 60) return "just now";
    if (d < 3600) snprintf(b, sizeof(b), "%lld min ago", d / 60);
    else if (d < 86400) snprintf(b, sizeof(b), "%lld h ago", d / 3600);
    else if (d < 86400 * 2) return "yesterday";
    else snprintf(b, sizeof(b), "%lld days ago", d / 86400);
    return b;
}

std::string bytes(unsigned long long b) {
    char s[48];
    if (b >= (1ull << 30)) snprintf(s, sizeof(s), "%.1f GB", b / 1073741824.0);
    else if (b >= (1ull << 20)) snprintf(s, sizeof(s), "%.1f MB", b / 1048576.0);
    else if (b >= 1024) snprintf(s, sizeof(s), "%.0f KB", b / 1024.0);
    else snprintf(s, sizeof(s), "%llu B", b);
    return s;
}

} // namespace ui
