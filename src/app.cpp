// AS5 main loop, session tracking, notifications and backgrounds.
// made by abr@ham
#include "app.h"
#include "user_library.h"
#include "library_db.h"
#include "game_import.h"
#include "installed_list.h"
#include "sandbox.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include "platform.h"
#include "version.h"
#include <orbis/libkernel.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <thread>
#include <mutex>
#include <memory>
#include <algorithm>

#include <sys/stat.h>

namespace as5 {

const char* AS5_VERSION = AS5_VERSION_STRING;   // AS5_VERSION in the Makefile
App A;

static double nowSec() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}

// ------------------------------------------------------------------ profile
Profile& P() {
    if (A.guestMode) return A.guest;
    Profile* p = A.store.find(A.profId);
    return p ? *p : A.guest;
}
bool isGuest() { return A.guestMode; }

long long totalPlaytime(const Profile& p) {
    long long t = 0;
    for (const auto& kv : p.stats) t += kv.second.seconds;
    return t;
}

void savePrefs() {
    if (!A.guestMode) A.store.save();
}

void applyPrefs() {
    Profile& p = P();
    audio::setVolumes(p.master, p.uiVol, p.music, p.mute);
    static const int delays[3] = { 260, 380, 520 };
    static const int rates[3] = { 65, 90, 125 };
    input::Config c;
    c.swap = p.swapButtons;
    c.deadzone = p.deadzone;
    c.delayMs = delays[p.repeatSpeed < 0 ? 0 : (p.repeatSpeed > 2 ? 2 : p.repeatSpeed)];
    c.rateMs = rates[p.repeatSpeed < 0 ? 0 : (p.repeatSpeed > 2 ? 2 : p.repeatSpeed)];
    c.vibration = p.vibration;
    input::configure(c);
    ui::setStyle(p.accent, p.glass, p.reducedMotion, A.store.sys.safeArea);
    if (A.signedIn) input::setLightBar(ui::accent() & 0xFFFFFFu);
    if (A.signedIn && (A.screen == Screen::Home || A.screen == Screen::Settings)) {
        bool want = p.menuMusic && !p.mute && p.music > 0;
        int track = p.musicTrack % audio::trackCount();
        if (!want) audio::playMusic(-1);
        else if (audio::musicTrack() != track) audio::playMusic(track);
    }
}

// ------------------------------------------------------------------ notices
void showToast(const std::string& text, double secs) {
    A.toast = text;
    A.toastUntil = A.now + secs;
}

void notify(const std::string& text, bool sound) {
    Notice n;
    n.text = text;
    n.when = wallTime();
    A.notices.insert(A.notices.begin(), n);
    if (A.notices.size() > 50) A.notices.resize(50);
    if (!A.signedIn) return;
    Profile& p = P();
    if (!p.notifications) return;
    A.unread++;
    if (p.dnd) return;
    A.banner = text;
    A.bannerAt = A.now;
    if (sound && p.notifSound) audio::play(audio::SFX_NOTIFY);
}

// ------------------------------------------------------------------ screens
static Screen s_next = Screen::Boot;
static int s_phase = 0;          // 0 none, 1 fading out, 2 fading in
static float s_fadeA = 0.0f, s_fadeLen = 0.18f;
static bool s_bootCold = true;

static void enterScreen(Screen s) {
    A.screen = s;
    switch (s) {
    case Screen::Boot: bootEnter(s_bootCold); s_bootCold = false; break;
    case Screen::Accounts: accountsEnter(); break;
    case Screen::Home: homeEnter(); break;
    case Screen::Settings: break;   // settingsEnter() is called by whoever opens it
    case Screen::Standby: standbyEnter(); break;
    }
    input::swallow();
}

void go(Screen s, float fadeSeconds) {
    s_next = s;
    s_fadeLen = ui::reduced() ? 0.05f : (fadeSeconds < 0.05f ? 0.05f : fadeSeconds);
    s_phase = 1;
}

static void stepTransition() {
    // Ease the fade in/out instead of changing alpha at a constant rate.
    // ui::approach also respects the Reduced Motion setting.
    if (s_phase == 1) {
        s_fadeA = ui::approach(s_fadeA, 1.0f, 13.0f, A.dt);
        if (s_fadeA >= 0.995f) {
            s_fadeA = 1.0f;
            enterScreen(s_next);
            s_phase = 2;
        }
    } else if (s_phase == 2) {
        s_fadeA = ui::approach(s_fadeA, 0.0f, 9.0f, A.dt);
        if (s_fadeA <= 0.005f) {
            s_fadeA = 0.0f;
            s_phase = 0;
        }
    }
}

void signIn(const std::string& id) {
    if (id.empty()) {
        A.guest = Profile();
        A.guest.guest = true;
        A.guest.name = "Guest";
        A.guestMode = true;
        A.profId.clear();
    } else {
        Profile* p = A.store.find(id);
        if (!p) return;
        A.guestMode = false;
        A.profId = id;
        p->lastLogin = wallTime();
        A.store.sys.lastProfile = id;
        A.store.save();
    }
    A.signedIn = true;
    A.unread = 0;
    applyPrefs();
    audio::play(audio::SFX_LOGIN);
    go(Screen::Home, 0.3f);
}

void signOut(bool playSound) {
    if (playSound) audio::play(audio::SFX_LOGOUT);
    ccClose();
    savePrefs();
    A.signedIn = false;
    A.guestMode = false;
    A.profId.clear();
    audio::playMusic(-1);
    applyPrefs();
    go(Screen::Accounts, 0.3f);
}

// ------------------------------------------------------------------ library
static std::mutex s_libMx;
static std::unique_ptr<Library> s_libPending;

static void onScanProgress(int done, int total) { A.scanDone = done; A.scanTotal = total; }

static void post(std::unique_ptr<Library> lib) {
    std::lock_guard<std::mutex> lk(s_libMx);
    s_libPending = std::move(lib);
}

static void scanThread(bool useCache) {
    if (useCache) {
        std::unique_ptr<Library> c(new Library());
        if (loadLibraryCache(*c, onScanProgress)) post(std::move(c));
    }
    std::unique_ptr<Library> lib(new Library());
    scanLibrary(*lib, onScanProgress);
    // An unavailable scan is not evidence that the installed library is empty.
    // Keep the last-known cache/list visible until a discovery source answers.
    const bool scanHasNoUsableInstallSource =
        lib->source.find("no readable title source") == 0 ||
        lib->source.find("app.db only; installation paths unavailable") == 0;
    if (lib->games.empty() && lib->media.empty() && scanHasNoUsableInstallSource) {
        printf("[AS5] library scan is non-authoritative; preserving last-known list: %s\n", lib->source.c_str());
        A.scanning = false;
        return;
    }
    std::string dbError;
    if (!librarydb::saveScanSnapshot(*lib, dbError))
        printf("[AS5] library database save failed: %s\\n", dbError.c_str());
    else
        printf("[AS5] library database snapshot saved (%d games, %d apps).\\n",
               (int)lib->games.size(), (int)lib->media.size());
    saveLibraryCache(*lib);
    printf("[AS5] library: %d games, %d apps, %d hidden, source=%s\n", (int)lib->games.size(),
           (int)lib->media.size(), lib->hidden, lib->source.c_str());
    post(std::move(lib));
    A.scanning = false;
}

// The scan opens app.db through SQLite and walks several folders. Run it on a
// kernel thread with a 512 KiB stack: a std::thread only gets the PS4 default
// of 64 KiB, which SQLite's parser and VM can exceed.
static void* scanEntry(void* arg) {
    scanThread(arg != nullptr);
    return nullptr;
}

static bool startScan(bool useCache) {
    OrbisPthreadAttr attr;
    if (scePthreadAttrInit(&attr) >= 0) {
        scePthreadAttrSetstacksize(&attr, 512 * 1024);
        OrbisPthread th;
        int r = scePthreadCreate(&th, &attr, scanEntry, useCache ? (void*)1 : nullptr, "AS5LibraryScan");
        scePthreadAttrDestroy(&attr);
        if (r >= 0) { scePthreadDetach(th); return true; }
        printf("[AS5] library scan thread failed (0x%08X), using std::thread\n", (unsigned)r);
    }
    try {
        std::thread(scanThread, useCache).detach();
        return true;
    } catch (...) {
        printf("[AS5] could not start the library scan\n");
        return false;
    }
}

void rescanLibrary() {
    if (A.scanning.exchange(true)) return;
    A.scanDone = 0;
    A.scanTotal = 0;
    if (!startScan(false)) A.scanning = false;
}

// ---- installed-games list written by Torbinal (docs/GAME_LIBRARY_IMPORT.md) ----
// Only used when AS5 can't read the console's own folders (src/sandbox.h).
static const char* SYNC_LOG = "/data/AS5/games-sync.log";
// Must be longer than the autorun script keeps trying (TRIES x PAUSE, 20 s).
static const int WATCH_SECONDS = 45;
static std::atomic<unsigned long long> s_wantList{0};   // stamp of a changed games.json, 0 = none
static std::atomic<bool> s_watching{false};
static installed::ScriptResult s_script = installed::SCRIPT_FAILED;

static void syncLog(const std::string& line, const char* mode = "a") {
    printf("[AS5] games list: %s\n", line.c_str());
    FILE* f = fopen(SYNC_LOG, mode);
    if (!f) return;
    fprintf(f, "%s\n", line.c_str());
    fclose(f);
}

// Runs first in run(), so the script is in place as early as possible: Torbinal
// looks for it about a second after AS5 starts.
static void setupAutorun() {
    mkdir("/data/AS5", 0777);
    std::string note;
    s_script = installed::installScript(sandbox::appFile("assets/autorun/NGLN00001.lua"), "/data/torbinal", note);
    syncLog("autorun script: " + note, "w");
}

// Torbinal rewrites games.json shortly after AS5 starts. Looks at it once a
// second for WATCH_SECONDS; the main loop starts the rescan.
static void watchGamesJson() {
    std::string last;
    for (int i = 0; i < WATCH_SECONDS; i++) {
        sceKernelUsleep(900000);
        std::string first, second, note;
        bool ok = installed::readFile(GAME_JSON_PATH, first, note);
        sceKernelUsleep(100000);
        if (ok && installed::readFile(GAME_JSON_PATH, second, note)) {
            installed::List list;
            if (installed::poll(first, second, gameJsonStamp(), list, note) == installed::POLL_NEW) s_wantList = list.stamp;
        }
        if (note != last) { syncLog(note); last = note; }
    }
    s_watching = false;
}

static void reloadChangedList() {
    unsigned long long want = s_wantList;
    if (want == 0 || A.scanning) return;
    if (!s_wantList.compare_exchange_strong(want, 0)) return;
    if (want != gameJsonStamp()) rescanLibrary();   // else the running scan already used it
}

std::string libraryNotice(bool& busy) {
    busy = A.scanning || (s_watching && s_script != installed::SCRIPT_NO_TORBINAL);
    if (A.scanning && A.scanTotal > 0) return "Reading your games " + std::to_string((int)A.scanDone) + " / " + std::to_string((int)A.scanTotal);
    if (busy) return "Reading your games...";
    if (sandbox::outside())
        return "No installed games or apps were found. Settings > Storage shows what AS5 looked at.";
    if (s_script == installed::SCRIPT_INSTALLED || s_script == installed::SCRIPT_UPDATED)
        return "Setup is almost done. Close AS5 and open it again to load your games.";
    return "AS5 can't see your games yet. Make sure GoldHEN is running, then close AS5 and open it again.";
}

static void adoptLibrary() {
    std::unique_ptr<Library> lib;
    {
        std::lock_guard<std::mutex> lk(s_libMx);
        lib = std::move(s_libPending);
    }
    if (!lib) return;
    // If the fresh scan couldn't read any discovery source, do not replace a
    // populated last-known-good cache with an empty result. The cache remains
    // visibly marked as cached, so users can retry from Settings > Storage.
    if (!lib->fromCache && lib->games.empty() && lib->media.empty() &&
        (lib->source.find("no readable title source") == 0 ||
         lib->source.find("app.db only; installation paths unavailable") == 0) &&
        A.lib.fromCache && (!A.lib.games.empty() || !A.lib.media.empty())) {
        A.lib.report.push_back(std::make_pair(std::string("Cache safety"),
            std::string("Fresh scan had no readable source; previous cached results were preserved. Retry the scan from Settings > Storage.")));
        printf("[AS5] fresh scan unavailable; keeping %d cached titles\n",
               (int)(A.lib.games.size() + A.lib.media.size()));
        return;
    }
    A.lib = std::move(*lib);
    A.games.clear(); A.media.clear(); A.all.clear();
    for (auto& e : A.lib.games) { A.games.push_back(&e); A.all.push_back(&e); }
    for (auto& e : A.lib.media) { A.media.push_back(&e); A.all.push_back(&e); }
    std::sort(A.all.begin(), A.all.end(), [](const AppEntry* a, const AppEntry* b) {
        std::string x = a->name, y = b->name;
        for (auto& c : x) c = (char)tolower((unsigned char)c);
        for (auto& c : y) c = (char)tolower((unsigned char)c);
        return x < y;
    });
    A.libReady = true;
    A.libGen++;
}

AppEntry* findTitle(const std::string& id) {
    for (auto* e : A.all) if (e->id == id) return e;
    return nullptr;
}

// ------------------------------------------------------------------ sessions
static void finishSession(long long now) {
    SystemConfig& s = A.store.sys;
    if (s.pendingTitle.empty()) return;
    long long secs = now - s.pendingStart;
    if (secs < 0) secs = 0;
    if (secs > 12 * 3600) secs = 12 * 3600;   // cap: AS5 can't see when the game closed
    Profile* p = nullptr;
    if (!s.pendingProfile.empty()) p = A.store.find(s.pendingProfile);
    else if (A.guestMode) p = &A.guest;
    if (p && secs > 0) p->stats[s.pendingTitle].seconds += secs;
    std::string name = s.pendingTitleName.empty() ? s.pendingTitle : s.pendingTitleName;
    s.pendingTitle.clear();
    s.pendingTitleName.clear();
    s.pendingProfile.clear();
    s.pendingStart = 0;
    A.store.save();
    if (p && secs >= 60) notify("Played " + name + " for " + ui::duration(secs), true);
}

void launchTitle(AppEntry* e) {
    if (!e) return;
    Profile& p = P();
    p.recent.erase(std::remove(p.recent.begin(), p.recent.end(), e->id), p.recent.end());
    p.recent.insert(p.recent.begin(), e->id);
    if (p.recent.size() > 12) p.recent.resize(12);
    TitleStat& st = p.stats[e->id];
    st.launches++;
    st.last = wallTime();
    std::string name = e->name.empty() ? e->id : e->name;
    A.store.sys.pendingTitle = e->id;
    A.store.sys.pendingTitleName = name;
    A.store.sys.pendingProfile = A.guestMode ? std::string() : A.profId;
    A.store.sys.pendingStart = wallTime();
    A.store.save();
    audio::play(audio::SFX_SELECT);
    int r = platform::launchTitle(e->id, A.userId);
    if (r < 0) {
        A.store.sys.pendingTitle.clear();
        A.store.sys.pendingProfile.clear();
        A.store.sys.pendingStart = 0;
        st.launches--;
        A.store.save();
        audio::play(audio::SFX_ERROR);
        char b[96];
        snprintf(b, sizeof(b), " (error 0x%08X)", (unsigned)r);
        dialogOpen("Couldn't start " + name,
                   std::string("The system refused to start this title") + b +
                   ". Check that it is fully installed and that its licence is valid, then try again.",
                   { "OK" }, nullptr);
    } else {
        showToast("Starting " + name + "...", 4.0);
    }
}

std::string clockString() {
    bool h24 = A.sysH24;
    if (A.signedIn) {
        int m = P().clockMode;
        if (m == 1) h24 = false;
        else if (m == 2) h24 = true;
    }
    return platform::clockText(h24, A.tzMin, A.dst);
}

// ------------------------------------------------------------------ backgrounds
static std::vector<uint32_t> s_bgA, s_bgB, s_bgResult;
static std::vector<uint8_t> s_shade;
static std::mutex s_bgMx;
static std::string s_bgRequest, s_bgResultKey, s_bgWant, s_bgShown;
static bool s_bgHasRequest = false, s_bgReady = false, s_fading = false;
static float s_fade = 0.0f;
static double s_bgAskAt = 0.0;

static void buildShade() {
    s_shade.resize((size_t)W * H);
    for (int y = 0; y < H; y++) {
        float fy = (float)y / H;
        float bottom = 1.0f - 0.62f * ui::smooth(0.42f, 1.0f, fy);
        float top = 1.0f - 0.45f * (1.0f - ui::smooth(0.0f, 0.22f, fy));
        for (int x = 0; x < W; x++) {
            float fx = (float)x / W;
            float left = 0.32f + 0.68f * ui::smooth(0.05f, 0.80f, fx);
            s_shade[(size_t)y * W + x] = (uint8_t)(left * bottom * top * 0.92f * 255.0f);
        }
    }
}

// Generated AS5 backdrops (original artwork drawn in code).
static void makeStyleBg(int style, uint32_t ac, uint32_t* out) {
    if (style == 1) { ui::warmBackdrop(out, 1.0f); return; }
    float ar = ((ac >> 16) & 255) / 255.0f, ag = ((ac >> 8) & 255) / 255.0f, ab = (ac & 255) / 255.0f;
    for (int y = 0; y < H; y++) {
        float fy = (float)y / H;
        for (int x = 0; x < W; x++) {
            float fx = (float)x / W;
            uint32_t c = 0xFF000000u;
            if (style == 2) {   // deep blue, from Next-Gen Launcher 1.00
                float dx = fx - 0.80f, dy = (fy - 0.02f) * 0.75f;
                float g = 1.0f - ui::clamp01(sqrtf(dx * dx + dy * dy) / 0.95f); g = g * g;
                float dx2 = fx - 0.05f, dy2 = (fy - 1.05f) * 0.8f;
                float g2 = 1.0f - ui::clamp01(sqrtf(dx2 * dx2 + dy2 * dy2) / 0.75f); g2 = g2 * g2;
                c = mkRGB((int)(3 + 20 * g + 6 * g2), (int)(6 + 42 * g + 14 * g2), (int)(14 + 92 * g + 40 * g2));
            } else if (style == 3) {   // aurora in the accent colour
                float dx = fx - 0.15f, dy = (fy - 0.05f) * 0.8f;
                float g = 1.0f - ui::clamp01(sqrtf(dx * dx + dy * dy) / 0.8f); g = g * g;
                float dx2 = fx - 0.9f, dy2 = (fy - 0.95f) * 0.8f;
                float g2 = 1.0f - ui::clamp01(sqrtf(dx2 * dx2 + dy2 * dy2) / 0.7f); g2 = g2 * g2;
                c = mkRGB((int)(110 * ar * g + 60 * g2), (int)(110 * ag * g + 20 * g2), (int)(110 * ab * g + 90 * g2));
            }
            out[(size_t)y * W + x] = c;
        }
    }
}

static void makeArtBg(const Image& art, uint32_t* out) {
    gfx::scaleCover(art, W, H, out);
    for (size_t i = 0; i < (size_t)W * H; i++) {
        uint32_t p = out[i];
        int m = s_shade[i];
        out[i] = mkRGB((int)((p >> 16) & 255) * m / 255, (int)((p >> 8) & 255) * m / 255, (int)(p & 255) * m / 255);
    }
}

static void bgWorker() {
    for (;;) {
        std::string key;
        {
            std::lock_guard<std::mutex> lk(s_bgMx);
            if (s_bgHasRequest) { key = s_bgRequest; s_bgHasRequest = false; }
        }
        if (key.empty()) { sceKernelUsleep(15000); continue; }
        std::vector<uint32_t> buf((size_t)W * H);
        bool done = false;
        int style = 1;
        unsigned ac = 0x2F8CFF;
        if (sscanf(key.c_str(), "style:%d:%x", &style, &ac) == 2) {
            makeStyleBg(style, ac, buf.data());
            done = true;
        } else {
            Image img;
            if (gfx::loadImage(key.c_str(), img, 0)) { makeArtBg(img, buf.data()); done = true; }
        }
        if (!done) makeStyleBg(1, 0x2F8CFF, buf.data());
        std::lock_guard<std::mutex> lk(s_bgMx);
        s_bgResult.swap(buf);
        s_bgResultKey = key;
        s_bgReady = true;
    }
}

std::string bgKeyFor(const AppEntry* e) {
    int style = A.signedIn ? P().background : 1;
    if (style == 0 && e && !e->bgPath.empty()) return e->bgPath;
    if (style == 0) style = 1;
    char b[48];
    snprintf(b, sizeof(b), "style:%d:%06X", style, (unsigned)(ui::accent() & 0xFFFFFFu));
    return b;
}

void requestBackground(const std::string& key) {
    if (key == s_bgWant) return;
    s_bgWant = key;
    s_bgAskAt = A.now + (ui::reduced() ? 0.0 : 0.2);
}

void resetBackgrounds() { s_bgShown.clear(); s_bgWant.clear(); }

void drawBackground() {
    if (!s_bgWant.empty() && s_bgWant != s_bgShown && A.now >= s_bgAskAt) {
        std::lock_guard<std::mutex> lk(s_bgMx);
        if (s_bgRequest != s_bgWant || !s_bgHasRequest) { s_bgRequest = s_bgWant; s_bgHasRequest = true; }
        s_bgShown = s_bgWant;
    }
    {
        std::lock_guard<std::mutex> lk(s_bgMx);
        if (s_bgReady) {
            s_bgReady = false;
            if (s_bgResultKey == s_bgWant && s_bgResult.size() == (size_t)W * H) {
                if (s_fading) s_bgA.swap(s_bgB);
                s_bgB.swap(s_bgResult);
                s_fading = true;
                s_fade = ui::reduced() ? 1.0f : 0.0f;
            }
        }
    }
    if (s_fading) {
        s_fade += A.dt / 0.45f;
        if (s_fade >= 1.0f) { s_bgA.swap(s_bgB); s_fading = false; }
    }
    if (s_fading) {
        uint32_t ft = (uint32_t)(ui::smooth(0.0f, 1.0f, s_fade) * 256.0f);
        const uint32_t* a = s_bgA.data();
        const uint32_t* b = s_bgB.data();
        uint32_t* o = A.back.data();
        for (size_t i = 0; i < (size_t)W * H; i++) o[i] = lerpPx(a[i], b[i], ft);
    } else {
        memcpy(A.back.data(), s_bgA.data(), (size_t)W * H * 4);
    }
}

// ------------------------------------------------------------------ rows (shared widget input)
} // namespace as5

namespace ui {
bool rowsHandle(std::vector<Row>& rows, Focus& f, int baseId) {
    int idx = f.id() - baseId;
    if (idx < 0 || idx >= (int)rows.size()) return false;
    Row& r = rows[idx];
    int d = input::pressed(input::RIGHT) ? 1 : (input::pressed(input::LEFT) ? -1 : 0);
    if (d != 0) {
        if (r.kind == ROW_SLIDER && r.ival) {
            int nv = *r.ival + d * r.step;
            if (nv < r.lo) nv = r.lo;
            if (nv > r.hi) nv = r.hi;
            if (nv != *r.ival) { *r.ival = nv; audio::play(audio::SFX_MOVE); if (r.changed) r.changed(); }
            return true;
        }
        if (r.kind == ROW_CHOICE && r.ival && !r.choices.empty()) {
            int n = (int)r.choices.size();
            *r.ival = ((*r.ival + d) % n + n) % n;
            audio::play(audio::SFX_MOVE);
            if (r.changed) r.changed();
            return true;
        }
    }
    if (input::pressed(input::CONFIRM)) {
        if (r.kind == ROW_TOGGLE && r.bval) {
            *r.bval = !*r.bval;
            audio::play(audio::SFX_SELECT);
            if (r.changed) r.changed();
            return true;
        }
        if (r.kind == ROW_CHOICE && r.ival && !r.choices.empty()) {
            *r.ival = (*r.ival + 1) % (int)r.choices.size();
            audio::play(audio::SFX_SELECT);
            if (r.changed) r.changed();
            return true;
        }
        if (r.kind == ROW_ACTION && r.action) {
            audio::play(audio::SFX_SELECT);
            std::function<void()> act = r.action;   // the row list may be rebuilt by the action
            act();
            return true;
        }
    }
    return false;
}
} // namespace ui

namespace as5 {

// ------------------------------------------------------------------ top layer
static void drawBanner() {
    float t = (float)(A.now - A.bannerAt);
    if (t < 0.0f || t > 4.6f || A.banner.empty()) return;
    float in = ui::smooth(0.0f, 0.3f, t) * (1.0f - ui::smooth(4.1f, 4.6f, t));
    int a = (int)(255 * in);
    float w = 620, h = 110;
    float x = W - ui::mx() - w + (1.0f - in) * 40.0f, y = ui::my() + 90;
    ui::panel(x, y, w, h, 24, a);
    ui::icon(ui::IC_BELL, x + 56, y + h * 0.5f, 40, ui::WHITE, a);
    std::vector<std::string> lines = ui::wrap(A.reg, 26, A.banner, w - 130);
    float ty = y + (lines.size() > 1 ? 20.0f : 38.0f);
    for (size_t i = 0; i < lines.size() && i < 2; i++) { ui::text(A.reg, 26, x + 100, ty, lines[i], ui::WHITE, a); ty += 36; }
}

static void drawToast() {
    if (A.now >= A.toastUntil || A.toast.empty()) return;
    float left = (float)(A.toastUntil - A.now);
    int a = (int)(255 * ui::clamp01(left / 0.3f));
    float tw = A.reg.width(30, A.toast) + 64;
    float tx = (W - tw) * 0.5f, ty = H - 210.0f;
    ui::panel(tx, ty, tw, 64, 32, a);
    ui::text(A.reg, 30, tx + 32, ty + 13, A.toast, ui::WHITE, a);
}

// ------------------------------------------------------------------ main loop
int run() {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("[AS5] AS5 %s (PKG APP_VER %s)\n", AS5_VERSION_STRING, AS5_APP_VER);
    setupAutorun();
    A.back.assign((size_t)W * H, 0xFF000000u);
    A.cv.px = A.back.data(); A.cv.w = W; A.cv.h = H;
    if (!gfx::videoInit(W, H)) {
        printf("[AS5] video init failed\n");
        for (;;) sceKernelUsleep(1000000);
    }
    A.reg.load(sandbox::appFile("assets/fonts/Regular.ttf").c_str());
    if (!A.bold.load(sandbox::appFile("assets/fonts/Bold.ttf").c_str())) A.bold.load(sandbox::appFile("assets/fonts/Regular.ttf").c_str());
    ui::bind(&A.cv, &A.reg, &A.bold);
    sceSystemServiceHideSplashScreen();

    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&A.userId);
    A.sysUser = platform::userName(A.userId);
    platform::clockParams(A.sysH24, A.tzMin, A.dst);
    input::init(A.userId);

    // The console's list of installed titles is outside AS5's own folder. Ask
    // GoldHEN for access before anything reads it, and before other threads start.
    sandbox::leave();
    printf("[AS5] console folders: %s\n", sandbox::note().c_str());

    A.store.load();
    std::string libraryDbInitError;
    if (!librarydb::initialize(libraryDbInitError))
        printf("[AS5] library database initialization failed: %s\\n", libraryDbInitError.c_str());
    else
        printf("[AS5] library database ready: %s\\n", librarydb::databasePath());
    ui::buildAssets();
    buildShade();
    s_bgA.assign((size_t)W * H, 0xFF000000u);
    s_bgB.assign((size_t)W * H, 0xFF000000u);
    ui::warmBackdrop(s_bgA.data(), 1.0f);
    std::thread(bgWorker).detach();

    // boot with the last user's volume so the start-up sound is at a familiar level
    if (Profile* last = A.store.find(A.store.sys.lastProfile)) {
        audio::setVolumes(last->master, last->uiVol, last->music, last->mute);
        ui::setStyle(last->accent, last->glass, last->reducedMotion, A.store.sys.safeArea);
    } else {
        applyPrefs();
    }
    audio::start();

    // Start the real library pipeline at launch. The cache is adopted first
    // when available, then scanLibrary() refreshes it from the imported app.db
    // and any other readable title sources. Without this, Home remains on its
    // "Reading your games..." skeleton forever because libReady never becomes true.
    if (!A.scanning.exchange(true)) {
        A.scanDone = 0;
        A.scanTotal = 0;
        if (!startScan(true)) {
            A.scanning = false;
            printf("[AS5] startup library scan could not be started; use Settings > Storage to retry\n");
        }
    }

    // The direct scan needs no second list; only wait for Torbinal without it.
    if (!sandbox::outside()) {
        s_watching = true;
        try {
            std::thread(watchGamesJson).detach();
        } catch (...) {
            s_watching = false;
        }
    }

    A.now = nowSec();
    finishSession(wallTime());   // AS5 restarted after a game: record that session
    A.lastWall = wallTime();
    enterScreen(Screen::Boot);

    double last = nowSec();
    for (;;) {
        double t = nowSec();
        float dt = (float)(t - last);
        if (dt > 0.1f) dt = 0.1f;
        last = t;
        A.now = t;
        A.dt = dt;

        long long wall = wallTime();
        if (A.lastWall > 0 && wall - A.lastWall >= 3) finishSession(wall);   // back from a game
        A.lastWall = wall;

        adoptLibrary();
        reloadChangedList();
        mylib::onFrame();
        input::poll(t);

        bool dOpen = dialogIsOpen(), oOpen = oskIsOpen(), eOpen = editorIsOpen(), cOpen = ccIsOpen();
        bool overlay = dOpen || oOpen || eOpen || cOpen;
        audio::setDuck(overlay);
        bool screenInput = !overlay && s_phase == 0;

        switch (A.screen) {
        case Screen::Boot: bootFrame(screenInput); break;
        case Screen::Accounts: accountsFrame(screenInput); break;
        case Screen::Home: homeFrame(screenInput); break;
        case Screen::Settings: settingsFrame(screenInput); break;
        case Screen::Standby: standbyFrame(screenInput); break;
        }

        // Options (or a touchpad press) opens the Control Center once signed in
        if (screenInput && A.signedIn && (A.screen == Screen::Home || A.screen == Screen::Settings) &&
            (input::pressed(input::OPTIONS) || input::pressed(input::TOUCH)) && !ccIsOpen()) {
            ccOpen(-1);
        }

        if (ccIsOpen()) { if (cOpen && !dOpen && !oOpen && !eOpen && s_phase == 0) ccUpdate(); ccDraw(); }
        if (editorIsOpen()) { if (eOpen && !dOpen && !oOpen) editorUpdate(); editorDraw(); }
        if (oskIsOpen()) { if (oOpen && !dOpen) oskUpdate(); oskDraw(); }
        if (dialogIsOpen()) { if (dOpen) dialogUpdate(); dialogDraw(); }

        if (A.screen != Screen::Standby) { drawBanner(); drawToast(); }
        stepTransition();
        if (s_fadeA > 0.0f) ui::dim((int)(255 * ui::smooth(0.0f, 1.0f, s_fadeA)));
        gfx::present(A.back.data());
        if (A.screen == Screen::Standby) sceKernelUsleep(30000);
    }
    return 0;
}

} // namespace as5
