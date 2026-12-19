// Next-Gen Launcher - a PS5-style home screen for jailbroken PS4 consoles.
// Original code. The UI is drawn from simple shapes; no Sony assets are used.
// made by abr@ham
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <string>
#include <vector>
#include <thread>
#include <mutex>

#include <orbis/libkernel.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>

#include "gfx.h"
#include "font.h"
#include "apps.h"

static const int W = 1920;
static const int H = 1080;
static const float TILE = 132.0f;
static const float TILE_SEL = 200.0f;
static const float GAP = 22.0f;
static const float ROW_X = 96.0f;
static const float ROW_Y = 136.0f;
static const uint32_t WHITE = 0xFFFFFFFFu;
static const uint32_t BLACK = 0xFF000000u;
static const uint32_t SUBTLE = 0xFFB8C4DAu;
static const uint32_t ACCENT = 0xFF7FB0FFu;

static Canvas g_cv;
static std::vector<uint32_t> g_back, g_bgA, g_bgB;
static std::vector<uint8_t> g_shade;
static Font g_reg, g_bold;
static Library g_lib;

// Background loader thread state
static std::mutex g_bgMutex;
static std::string g_bgRequest;
static bool g_bgHasRequest = false;
static std::vector<uint32_t> g_bgResult;
static std::string g_bgResultKey;
static bool g_bgReady = false;

static double nowSec() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}
static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static float smooth(float a, float b, float x) { float t = clamp01((x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
static float approach(float cur, float target, float rate, float dt) { return cur + (target - cur) * (1.0f - expf(-rate * dt)); }

// Darkening mask so text stays readable over any game art (left + bottom darker).
static void buildShade() {
    g_shade.resize((size_t)W * H);
    for (int y = 0; y < H; y++) {
        float fy = (float)y / H;
        float bottom = 1.0f - 0.55f * smooth(0.50f, 1.0f, fy);
        float top = 1.0f - 0.45f * (1.0f - smooth(0.0f, 0.22f, fy));
        for (int x = 0; x < W; x++) {
            float fx = (float)x / W;
            float left = 0.28f + 0.72f * smooth(0.05f, 0.80f, fx);
            g_shade[(size_t)y * W + x] = (uint8_t)(left * bottom * top * 0.92f * 255.0f);
        }
    }
}

// Default deep-blue backdrop with soft glows (original artwork, generated in code).
static void makeDefaultBg(uint32_t* out) {
    for (int y = 0; y < H; y++) {
        float fy = (float)y / H;
        for (int x = 0; x < W; x++) {
            float fx = (float)x / W;
            float dx = fx - 0.80f, dy = (fy - 0.02f) * 0.75f;
            float g = 1.0f - clamp01(sqrtf(dx * dx + dy * dy) / 0.95f);
            g = g * g;
            float dx2 = fx - 0.05f, dy2 = (fy - 1.05f) * 0.8f;
            float g2 = 1.0f - clamp01(sqrtf(dx2 * dx2 + dy2 * dy2) / 0.75f);
            g2 = g2 * g2;
            out[(size_t)y * W + x] = mkRGB((int)(3 + 20 * g + 6 * g2), (int)(6 + 42 * g + 14 * g2), (int)(14 + 92 * g + 40 * g2));
        }
    }
}

static void makeArtBg(const Image& art, uint32_t* out) {
    gfx::scaleCover(art, W, H, out);
    for (size_t i = 0; i < (size_t)W * H; i++) {
        uint32_t p = out[i];
        int m = g_shade[i], inv = 255 - m;
        int r = (int)((p >> 16) & 255) * m / 255 + 2 * inv / 255;
        int g = (int)((p >> 8) & 255) * m / 255 + 6 * inv / 255;
        int b = (int)(p & 255) * m / 255 + 16 * inv / 255;
        out[i] = mkRGB(r, g, b);
    }
}

static void bgWorker() {
    for (;;) {
        std::string key;
        {
            std::lock_guard<std::mutex> lk(g_bgMutex);
            if (g_bgHasRequest) { key = g_bgRequest; g_bgHasRequest = false; }
        }
        if (key.empty()) { sceKernelUsleep(15000); continue; }
        std::vector<uint32_t> buf((size_t)W * H);
        bool done = false;
        if (key != "__default__") {
            Image img;
            if (gfx::loadImage(key.c_str(), img, 0)) { makeArtBg(img, buf.data()); done = true; }
        }
        if (!done) makeDefaultBg(buf.data());
        std::lock_guard<std::mutex> lk(g_bgMutex);
        g_bgResult.swap(buf);
        g_bgResultKey = key;
        g_bgReady = true;
    }
}

// ---------- small UI helpers ----------
static void drawLine(float x0, float y0, float x1, float y1, float th, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int n = (int)(len / (th * 0.35f)) + 1;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n;
        gfx::fillCircle(g_cv, x0 + dx * t, y0 + dy * t, th * 0.5f, c, 255);
    }
}

static std::string initials(const std::string& s) {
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

static std::string ellipsize(Font& f, float size, std::string s, float maxW) {
    if (f.width(size, s) <= maxW) return s;
    while (!s.empty() && f.width(size, s + "...") > maxW) {
        size_t i = s.size();
        do { i--; } while (i > 0 && (((unsigned char)s[i]) & 0xC0) == 0x80);
        s.resize(i);
    }
    return s + "...";
}

static uint32_t hashStr(const std::string& s) {
    uint32_t h = 2166136261u;
    for (char c : s) { h ^= (unsigned char)c; h *= 16777619u; }
    return h;
}

static const std::string& displayName(const AppEntry& a) { return a.name.empty() ? a.id : a.name; }

static std::string clockText(bool h24, int tzMin, int dst) {
    time_t now = time(nullptr);
    now += (time_t)(tzMin + (dst ? 60 : 0)) * 60;
    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    gmtime_r(&now, &tmv);
    char b[32];
    if (h24) snprintf(b, sizeof(b), "%d:%02d", tmv.tm_hour, tmv.tm_min);
    else {
        int h = tmv.tm_hour % 12;
        if (h == 0) h = 12;
        snprintf(b, sizeof(b), "%d:%02d %s", h, tmv.tm_min, tmv.tm_hour < 12 ? "AM" : "PM");
    }
    return std::string(b);
}

static int launchTitle(const std::string& id, int32_t userId) {
    LncAppParam p;
    memset(&p, 0, sizeof(p));
    p.size = sizeof(LncAppParam);
    p.user_id = (uint32_t)userId;
    p.app_opt = 0;
    p.crash_report = 0;
    p.LaunchAppCheck_flag = LaunchApp_None;
    return sceSystemServiceLaunchApp(id.c_str(), NULL, &p);
}

static void showLoading(const char* msg) {
    memcpy(g_back.data(), g_bgA.data(), (size_t)W * H * 4);
    g_bold.draw(g_cv, 72, ROW_X, H / 2 - 100, "Next-Gen Launcher", WHITE, 255);
    g_reg.draw(g_cv, 32, ROW_X + 4, H / 2 + 6, msg, SUBTLE, 255);
    gfx::present(g_back.data());
}

static void onProgress(int done, int total) {
    if (done % 4 != 0 && done != total) return;
    char b[96];
    snprintf(b, sizeof(b), "Loading your library...  %d / %d", done, total);
    showLoading(b);
}

enum { SYM_CROSS, SYM_TRIANGLE, SYM_CIRCLE };

static float drawHint(float x, float y, int sym, const char* label) {
    float r = 19.0f, cx = x + r, cy = y + r;
    gfx::fillCircle(g_cv, cx, cy, r, WHITE, 40);
    uint32_t ic = mkRGB(235, 240, 250);
    if (sym == SYM_CROSS) {
        drawLine(cx - 7, cy - 7, cx + 7, cy + 7, 3, ic);
        drawLine(cx - 7, cy + 7, cx + 7, cy - 7, 3, ic);
    } else if (sym == SYM_TRIANGLE) {
        drawLine(cx, cy - 8, cx + 8, cy + 6, 3, ic);
        drawLine(cx + 8, cy + 6, cx - 8, cy + 6, 3, ic);
        drawLine(cx - 8, cy + 6, cx, cy - 8, 3, ic);
    } else {
        gfx::strokeCircle(g_cv, cx, cy, 9, 3, ic, 255);
    }
    g_reg.draw(g_cv, 26, x + 2 * r + 12, cy - 17, label, WHITE, 215);
    return x + 2 * r + 12 + g_reg.width(26, label) + 44;
}

static float drawHintKey(float x, float y, const char* key, const char* label) {
    float kw = g_bold.width(22, key) + 28;
    gfx::fillRoundRect(g_cv, x, y + 3, kw, 32, 16, WHITE, 40);
    g_bold.draw(g_cv, 22, x + 14, y + 5, key, WHITE, 235);
    g_reg.draw(g_cv, 26, x + kw + 12, y + 2, label, WHITE, 215);
    return x + kw + 12 + g_reg.width(26, label) + 44;
}

static void drawTile(const AppEntry& a, float x, float y, float s, bool selected, float glow) {
    float r = s * 0.14f;
    if (selected) gfx::fillRoundRect(g_cv, x - 4, y + 12, s + 8, s + 8, r + 4, BLACK, 90);
    if (a.icon.ok()) {
        gfx::drawImage(g_cv, a.icon, x, y, s, s, r, 255);
    } else {
        uint32_t h = hashStr(a.id);
        uint32_t col = mkRGB(28 + (h & 63), 46 + ((h >> 6) & 63), 110 + ((h >> 12) & 100));
        gfx::fillRoundRect(g_cv, x, y, s, s, r, col, 255);
        gfx::fillRoundRect(g_cv, x, y, s, s * 0.5f, r, WHITE, 18);
        std::string ini = initials(displayName(a));
        float fs = s * 0.34f;
        float tw = g_bold.width(fs, ini);
        g_bold.draw(g_cv, fs, x + (s - tw) * 0.5f, y + (s - fs) * 0.5f - fs * 0.08f, ini, WHITE, 235);
    }
    if (selected) gfx::strokeRoundRect(g_cv, x - 8, y - 8, s + 16, s + 16, r + 8, 4, WHITE, (int)(255 * glow));
}

int main() {
    setvbuf(stdout, NULL, _IONBF, 0);
    g_back.assign((size_t)W * H, 0xFF000000u);
    g_bgA.assign((size_t)W * H, 0xFF000000u);
    g_bgB.assign((size_t)W * H, 0xFF000000u);
    g_cv.px = g_back.data();
    g_cv.w = W;
    g_cv.h = H;

    if (!gfx::videoInit(W, H)) {
        printf("[NGL] video init failed\n");
        for (;;) sceKernelUsleep(1000000);
    }

    g_reg.load("/app0/assets/fonts/Regular.ttf");
    if (!g_bold.load("/app0/assets/fonts/Bold.ttf")) g_bold.load("/app0/assets/fonts/Regular.ttf");

    buildShade();
    makeDefaultBg(g_bgA.data());
    sceSystemServiceHideSplashScreen();
    showLoading("Starting...");

    int32_t userId = -1;
    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&userId);
    char uname[64];
    memset(uname, 0, sizeof(uname));
    sceUserServiceGetUserName(userId, uname, sizeof(uname) - 1);
    std::string userInitial = initials(uname[0] ? std::string(uname) : std::string("P")).substr(0, 1);

    scePadInit();
    int pad = scePadOpen(userId, 0, 0, NULL);

    int timeFmt = 0, tzMin = 0, dst = 0;
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_TIME_FORMAT, &timeFmt);
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_TIME_ZONE, &tzMin);
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_SUMMERTIME, &dst);
    bool h24 = (timeFmt == 1);

    showLoading("Loading your library...");
    scanLibrary(g_lib, onProgress);
    printf("[NGL] library: %d games, %d media, source=%s\n", (int)g_lib.games.size(), (int)g_lib.media.size(), g_lib.source.c_str());

    std::thread(bgWorker).detach();

    int tab = 0;
    int sel[2] = { 0, 0 };
    float scroll[2] = { 0.0f, 0.0f };
    std::vector<float> sizes[2];
    sizes[0].assign(g_lib.games.size(), TILE);
    sizes[1].assign(g_lib.media.size(), TILE);
    if (!sizes[0].empty()) sizes[0][0] = TILE_SEL;
    if (!sizes[1].empty()) sizes[1][0] = TILE_SEL;

    bool about = false;
    float aboutAnim = 0.0f, infoAlpha = 0.0f, pressAnim = 0.0f, glowPhase = 0.0f;
    double selChanged = nowSec();
    std::string reqKey = "__default__";
    bool fading = false;
    float fade = 0.0f;
    uint32_t prevBtn = 0;
    int heldDir = 0;
    double repeatAt = 0.0, lastPadTry = 0.0;
    std::string toast;
    double toastUntil = 0.0;
    double last = nowSec();

    for (;;) {
        double t = nowSec();
        float dt = (float)(t - last);
        if (dt > 0.1f) dt = 0.1f;
        last = t;

        // ---------- input ----------
        uint32_t btn = 0;
        int lx = 128;
        if (pad < 0 && t - lastPadTry > 2.0) {
            lastPadTry = t;
            if (userId < 0) sceUserServiceGetInitialUser(&userId);
            pad = scePadOpen(userId, 0, 0, NULL);
        }
        if (pad >= 0) {
            OrbisPadData pd;
            memset(&pd, 0, sizeof(pd));
            if (scePadReadState(pad, &pd) == 0 && pd.connected) { btn = pd.buttons; lx = pd.leftStick.x; }
        }
        uint32_t pressed = btn & ~prevBtn;
        prevBtn = btn;

        if (about) {
            if (pressed & (ORBIS_PAD_BUTTON_CIRCLE | ORBIS_PAD_BUTTON_TRIANGLE)) about = false;
        } else {
            if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) about = true;
            if ((pressed & ORBIS_PAD_BUTTON_L1) && tab != 0) { tab = 0; infoAlpha = 0.0f; selChanged = t; }
            if ((pressed & ORBIS_PAD_BUTTON_R1) && tab != 1) { tab = 1; infoAlpha = 0.0f; selChanged = t; }
        }
        std::vector<AppEntry>& L = (tab == 0) ? g_lib.games : g_lib.media;
        if (!about) {
            int dir = 0;
            if ((btn & ORBIS_PAD_BUTTON_LEFT) || lx < 56) dir = -1;
            else if ((btn & ORBIS_PAD_BUTTON_RIGHT) || lx > 200) dir = 1;
            if (dir != 0) {
                bool fire = false;
                if (dir != heldDir) { fire = true; heldDir = dir; repeatAt = t + 0.38; }
                else if (t >= repeatAt) { fire = true; repeatAt = t + 0.10; }
                if (fire && !L.empty()) {
                    int ns = sel[tab] + dir;
                    if (ns < 0) ns = 0;
                    if (ns > (int)L.size() - 1) ns = (int)L.size() - 1;
                    if (ns != sel[tab]) { sel[tab] = ns; infoAlpha = 0.2f; selChanged = t; }
                }
            } else {
                heldDir = 0;
            }
            if ((pressed & ORBIS_PAD_BUTTON_CROSS) && !L.empty()) {
                pressAnim = 1.0f;
                const AppEntry& a = L[sel[tab]];
                int r = launchTitle(a.id, userId);
                char b[200];
                if (r < 0) snprintf(b, sizeof(b), "Couldn't launch %s (error 0x%08X)", a.id.c_str(), (unsigned)r);
                else snprintf(b, sizeof(b), "Launching %s...", displayName(a).c_str());
                toast = b;
                toastUntil = t + 3.5;
            }
        }

        // ---------- animation ----------
        aboutAnim = approach(aboutAnim, about ? 1.0f : 0.0f, 14.0f, dt);
        infoAlpha = approach(infoAlpha, 1.0f, 7.0f, dt);
        pressAnim = approach(pressAnim, 0.0f, 10.0f, dt);
        glowPhase += dt;
        float glow = 0.80f + 0.20f * sinf(glowPhase * 3.0f);
        std::vector<float>& sz = sizes[tab];
        for (size_t i = 0; i < sz.size(); i++) sz[i] = approach(sz[i], (int)i == sel[tab] ? TILE_SEL : TILE, 16.0f, dt);
        scroll[tab] = approach(scroll[tab], sel[tab] * (TILE + GAP), 12.0f, dt);

        // ---------- background art ----------
        std::string want = "__default__";
        if (!L.empty() && !L[sel[tab]].bgPath.empty()) want = L[sel[tab]].bgPath;
        if (want != reqKey && t - selChanged > 0.22) {
            reqKey = want;
            std::lock_guard<std::mutex> lk(g_bgMutex);
            g_bgRequest = want;
            g_bgHasRequest = true;
        }
        {
            std::lock_guard<std::mutex> lk(g_bgMutex);
            if (g_bgReady) {
                g_bgReady = false;
                if (g_bgResultKey == reqKey && g_bgResult.size() == (size_t)W * H) {
                    if (fading) g_bgA.swap(g_bgB);
                    g_bgB.swap(g_bgResult);
                    fading = true;
                    fade = 0.0f;
                }
            }
        }
        if (fading) {
            fade += dt / 0.4f;
            if (fade >= 1.0f) { g_bgA.swap(g_bgB); fading = false; }
        }
        if (fading) {
            uint32_t ft = (uint32_t)(fade * 256.0f);
            const uint32_t* a = g_bgA.data();
            const uint32_t* b = g_bgB.data();
            uint32_t* o = g_back.data();
            for (size_t i = 0; i < (size_t)W * H; i++) o[i] = lerpPx(a[i], b[i], ft);
        } else {
            memcpy(g_back.data(), g_bgA.data(), (size_t)W * H * 4);
        }

        // ---------- top bar ----------
        {
            const char* tabs[2] = { "Games", "Media" };
            float x = ROW_X, y = 40.0f;
            for (int i = 0; i < 2; i++) {
                Font& f = (i == tab) ? g_bold : g_reg;
                f.draw(g_cv, 40, x, y, tabs[i], WHITE, i == tab ? 255 : 140);
                x += f.width(40, tabs[i]) + 56;
            }
            std::string clk = clockText(h24, tzMin, dst);
            float cw = g_reg.width(36, clk);
            float cx = W - ROW_X - cw;
            g_reg.draw(g_cv, 36, cx, y + 2, clk, WHITE, 235);
            float py = y + 26;
            float px = cx - 36 - 30;
            gfx::fillCircle(g_cv, px, py, 30, mkRGB(58, 109, 240), 255);
            gfx::fillCircle(g_cv, px, py - 10, 30 * 0.7f, mkRGB(98, 150, 255), 60);
            gfx::strokeCircle(g_cv, px, py, 33, 3, WHITE, 200);
            float iw = g_bold.width(30, userInitial);
            g_bold.draw(g_cv, 30, px - iw * 0.5f, py - 19, userInitial, WHITE, 255);
            float sx = px - 30 - 64;
            gfx::strokeCircle(g_cv, sx - 3, py - 3, 14, 3.5f, WHITE, 225);
            drawLine(sx + 8, py + 8, sx + 17, py + 17, 4, mkRGB(230, 234, 242));
            float gx = sx - 72;
            gfx::strokeCircle(g_cv, gx, py, 11, 4, WHITE, 225);
            for (int k = 0; k < 8; k++) {
                float ang = k * 0.7853982f;
                gfx::fillCircle(g_cv, gx + cosf(ang) * 17.0f, py + sinf(ang) * 17.0f, 3.4f, WHITE, 225);
            }
        }

        // ---------- tile row ----------
        if (L.empty()) {
            g_bold.draw(g_cv, 44, ROW_X, ROW_Y + 30, tab == 0 ? "No games found" : "No media apps found", WHITE, 230);
            g_reg.draw(g_cv, 30, ROW_X, ROW_Y + 100, "Install titles, then reopen Next-Gen Launcher.  Library source: " + g_lib.source, SUBTLE, 220);
        } else {
            float x = ROW_X - scroll[tab];
            for (size_t i = 0; i < L.size(); i++) {
                float s = sz[i];
                if (x > W) break;
                if (x + s > -40.0f) drawTile(L[i], x, ROW_Y, s, (int)i == sel[tab], glow);
                x += s + GAP;
            }

            // ---------- selected title info ----------
            const AppEntry& a = L[sel[tab]];
            int al = (int)(255 * infoAlpha);
            float y = ROW_Y + TILE_SEL + 84;
            float slide = (1.0f - infoAlpha) * 24.0f;
            std::string name = ellipsize(g_bold, 66, displayName(a), 1300);
            g_bold.draw(g_cv, 66, ROW_X + slide, y, name, WHITE, al);
            std::string meta = a.id + "   \xC2\xB7   " + (tab == 0 ? "Game" : "App") + "   \xC2\xB7   Installed";
            g_reg.draw(g_cv, 30, ROW_X + 2 + slide, y + 94, meta, SUBTLE, al * 9 / 10);

            float by = y + 176;
            float bw = 300.0f, bh = 88.0f;
            float ps = 1.0f - 0.07f * pressAnim;
            float pw = bw * ps, ph = bh * ps;
            float pbx = ROW_X + (bw - pw) * 0.5f, pby = by + (bh - ph) * 0.5f;
            gfx::fillRoundRect(g_cv, pbx, pby, pw, ph, ph * 0.5f, WHITE, al);
            float tw = g_bold.width(38, "Play");
            g_bold.draw(g_cv, 38, ROW_X + (bw - tw) * 0.5f, by + bh * 0.5f - 25, "Play", BLACK, al);
            float mcx = ROW_X + bw + 28 + bh * 0.5f, mcy = by + bh * 0.5f;
            gfx::fillCircle(g_cv, mcx, mcy, bh * 0.5f, WHITE, al * 40 / 255);
            gfx::strokeCircle(g_cv, mcx, mcy, bh * 0.5f, 2, WHITE, al * 90 / 255);
            for (int k = -1; k <= 1; k++) gfx::fillCircle(g_cv, mcx + k * 15.0f, mcy, 4.5f, WHITE, al);
        }

        // ---------- hints ----------
        {
            float hx = ROW_X, hy = H - 92.0f;
            hx = drawHint(hx, hy, SYM_CROSS, "Play");
            hx = drawHint(hx, hy, SYM_TRIANGLE, "About");
            hx = drawHintKey(hx, hy, "L1 / R1", "Games / Media");
        }

        // ---------- toast ----------
        if (t < toastUntil && !toast.empty()) {
            float tw = g_reg.width(30, toast) + 64;
            float tx = (W - tw) * 0.5f, ty = H - 200.0f;
            gfx::fillRoundRect(g_cv, tx, ty, tw, 64, 32, mkRGB(20, 30, 54), 235);
            g_reg.draw(g_cv, 30, tx + 32, ty + 13, toast, WHITE, 255);
        }

        // ---------- About panel ----------
        if (aboutAnim > 0.01f) {
            int a = (int)(aboutAnim * 255);
            gfx::fillRect(g_cv, 0, 0, W, H, BLACK, a * 140 / 255);
            float s = 0.94f + 0.06f * aboutAnim;
            float pw = 1060 * s, ph = 700 * s;
            float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
            gfx::fillRoundRect(g_cv, px, py, pw, ph, 32, mkRGB(16, 24, 44), a * 248 / 255);
            gfx::strokeRoundRect(g_cv, px, py, pw, ph, 32, 2, WHITE, a * 30 / 255);
            float x = px + 64, y = py + 52;
            g_bold.draw(g_cv, 54, x, y, "Next-Gen Launcher", WHITE, a); y += 76;
            g_reg.draw(g_cv, 28, x, y, "Version 1.00   \xC2\xB7   NGLN00001", SUBTLE, a); y += 50;
            g_reg.draw(g_cv, 30, x, y, "A PS5-style home screen for your PS4.", WHITE, a); y += 56;
            g_bold.draw(g_cv, 36, x, y, "made by abr@ham", ACCENT, a); y += 72;
            g_bold.draw(g_cv, 26, x, y, "Controls", WHITE, a); y += 42;
            const char* lines[5] = {
                "Left / Right  -  move between titles",
                "X  -  launch the selected title",
                "Triangle  -  open this panel",
                "Circle  -  close panels",
                "L1 / R1  -  switch between Games and Media" };
            for (int i = 0; i < 5; i++) { g_reg.draw(g_cv, 26, x + 8, y, lines[i], SUBTLE, a); y += 36; }
            y += 18;
            char lib[200];
            snprintf(lib, sizeof(lib), "Library: %s   \xC2\xB7   %d games, %d apps", g_lib.source.c_str(), (int)g_lib.games.size(), (int)g_lib.media.size());
            g_reg.draw(g_cv, 24, x, y, lib, SUBTLE, a * 200 / 255); y += 40;
            g_reg.draw(g_cv, 22, x, y, "Fan-made homebrew, not affiliated with or endorsed by Sony Interactive Entertainment.", SUBTLE, a * 170 / 255); y += 32;
            g_reg.draw(g_cv, 22, x, y, "No network access, no ads, no telemetry.", SUBTLE, a * 170 / 255);
            float cx = px + pw - 64 - 150, cy = py + ph - 74;
            drawHint(cx, cy, SYM_CIRCLE, "Close");
        }

        gfx::present(g_back.data());
    }
    return 0;
}
