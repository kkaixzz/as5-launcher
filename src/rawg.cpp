// RAWG game database on the console: the user's API key file, a response
// cache, artwork downloads and one background request at a time. See rawg.h.
// Requests go through updater::fetchHttps (same network set-up, TLS verified),
// which logs URLs without their query string, so the key never reaches a log.
#include "rawg.h"
#include "updater.h"
#include "library_core.h"
#include "gfx.h"
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <mutex>

namespace as5 {
namespace rawg {

static const char* RAWG_DIR = "/data/AS5/rawg";
static const char* KEY_FILE = "/data/AS5/rawg/api.key";
static const char* CACHE_DIR = "/data/AS5/rawg/cache";
static const char* ART_DIR = "/data/AS5/artwork";
static const long long CACHE_SECONDS = 7LL * 24 * 3600;   // answers are reused for a week

static std::mutex s_mx;
static std::string s_key;
static bool s_keyLoaded = false;
static bool s_busy = false;
static bool s_hasResult = false;
static Result s_result;
static int s_jobKind = NONE;
static std::string s_jobQuery, s_jobKey;
static long long s_jobId = 0;

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

static std::string lowerTrim(const std::string& s) {
    std::string o = trim(s);
    for (auto& c : o) c = (char)tolower((unsigned char)c);
    return o;
}

// ------------------------------------------------------------------ key
static void loadKeyLocked() {
    if (s_keyLoaded) return;
    s_keyLoaded = true;
    std::string text, err;
    if (!lib::readFile(KEY_FILE, text, 1024)) return;
    std::string k = trim(text);
    if (validKey(k, err)) s_key = k;
    else printf("[AS5 rawg] the saved key file does not hold a valid key; ignored\n");
}

bool hasKey() {
    std::lock_guard<std::mutex> lk(s_mx);
    loadKeyLocked();
    return !s_key.empty();
}

std::string keyStatus() {
    std::lock_guard<std::mutex> lk(s_mx);
    loadKeyLocked();
    return maskedKey(s_key);
}

bool saveKey(const std::string& key, std::string& error) {
    std::string k = trim(key);
    if (!validKey(k, error)) return false;
    lib::ensureDir("/data/AS5");
    if (!lib::ensureDir(RAWG_DIR)) {
        error = "Couldn't create /data/AS5/rawg (errno " + std::to_string(errno) + ").";
        return false;
    }
    if (!lib::writeFileAtomic(KEY_FILE, k + "\n")) {
        error = "Couldn't save the key in /data/AS5/rawg (errno " + std::to_string(errno) + ").";
        return false;
    }
    chmod(KEY_FILE, 0600);   // best effort only: this does not make the key secure
    std::lock_guard<std::mutex> lk(s_mx);
    s_key = k;
    s_keyLoaded = true;
    printf("[AS5 rawg] API key saved (%d characters)\n", (int)k.size());
    return true;
}

bool removeKey(std::string& error) {
    std::lock_guard<std::mutex> lk(s_mx);
    if (unlink(KEY_FILE) != 0 && errno != ENOENT) {
        error = "Couldn't delete /data/AS5/rawg/api.key (errno " + std::to_string(errno) + ").";
        return false;
    }
    std::string tmp = std::string(KEY_FILE) + ".tmp";
    unlink(tmp.c_str());
    s_key.assign(s_key.size(), '0');
    s_key.clear();
    s_keyLoaded = true;
    printf("[AS5 rawg] API key removed\n");
    return true;
}

// ------------------------------------------------------------------ cache
static std::string cachePath(const std::string& what) {
    char b[40];
    snprintf(b, sizeof(b), "%016llx.json", hash64(what));
    return std::string(CACHE_DIR) + "/" + b;
}

static bool cacheGet(const std::string& what, std::string& body) {
    std::string p = cachePath(what);
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return false;
    long long age = (long long)time(nullptr) - (long long)st.st_mtime;
    if (age < 0 || age > CACHE_SECONDS) return false;
    return lib::readFile(p, body, 2u << 20) && !body.empty();
}

// RAWG's answers contain "next" links that repeat the key, so it is removed first.
static void cachePut(const std::string& what, const std::string& body, const std::string& key) {
    lib::ensureDir("/data/AS5");
    lib::ensureDir(RAWG_DIR);
    if (!lib::ensureDir(CACHE_DIR)) return;
    lib::writeFileAtomic(cachePath(what), scrub(body, key));
}

int clearCache() {
    DIR* d = opendir(CACHE_DIR);
    if (!d) return 0;
    int n = 0;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        std::string name = e->d_name;
        if (name.size() < 6 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
        std::string p = std::string(CACHE_DIR) + "/" + name;
        if (unlink(p.c_str()) == 0) n++;
    }
    closedir(d);
    printf("[AS5 rawg] cache cleared (%d files)\n", n);
    return n;
}

// ------------------------------------------------------------------ requests
static bool fetch(const std::string& url, const char* accept, size_t maxBytes, const std::string& key,
                  std::string& body, std::string& error) {
    int code = 0;
    std::string terr;
    body.clear();
    bool ok = updater::fetchHttps(url, accept, maxBytes, body, code, terr);
    if (ok && code >= 200 && code < 300) return true;
    error = scrub(httpError(ok ? code : (code >= 300 ? code : 0), terr), key);
    return false;
}

// Downloads one RAWG image into /data/AS5/artwork and checks that it decodes.
static std::string fetchImage(const std::string& url, int width, long long id, const char* tag,
                              const std::string& key, std::string& note) {
    if (!imageUrlAllowed(url)) { note = "RAWG has no artwork for this game."; return std::string(); }
    std::string rel = "artwork/rawg-" + std::to_string(id) + "-" + tag + ".jpg";
    std::string abs = "/data/AS5/" + rel;
    Image probe;
    if (access(abs.c_str(), F_OK) == 0 && gfx::loadImage(abs.c_str(), probe, 64)) return rel;   // downloaded before
    std::string body, err;
    if (!fetch(resizedImageUrl(url, width), "image/jpeg, image/png", 6u << 20, key, body, err)) {
        note = "Artwork could not be downloaded: " + err;
        return std::string();
    }
    lib::ensureDir("/data/AS5");
    if (!lib::ensureDir(ART_DIR) || !lib::writeFileAtomic(abs, body)) {
        note = "Artwork could not be saved in /data/AS5/artwork.";
        return std::string();
    }
    if (!gfx::loadImage(abs.c_str(), probe, 64)) {
        unlink(abs.c_str());
        note = "RAWG's artwork is in a format AS5 can't show (PNG and JPEG only).";
        return std::string();
    }
    return rel;
}

static bool getJson(const std::string& what, const std::string& url, const std::string& key,
                    std::string& body, bool& cached, std::string& error) {
    cached = !what.empty() && cacheGet(what, body);
    if (cached) return true;
    return fetch(url, "application/json", 1u << 20, key, body, error);
}

static void runJob() {
    int kind;
    std::string q, key;
    long long id;
    {
        std::lock_guard<std::mutex> lk(s_mx);
        kind = s_jobKind; q = s_jobQuery; id = s_jobId; key = s_jobKey;
    }
    Result r;
    r.kind = kind;
    std::string body, err;
    bool cached = false;
    if (kind == TEST) {
        std::vector<SearchHit> hits;
        if (fetch(testUrl(key), "application/json", 256u << 10, key, body, err) && parseSearch(body, hits, err)) r.ok = true;
        else r.error = scrub(err, key);
    } else if (kind == SEARCH) {
        std::string what = "search:" + lowerTrim(q);
        if (getJson(what, searchUrl(q, key), key, body, cached, err) && parseSearch(body, r.hits, err)) {
            r.ok = true;
        } else if (cached) {   // a damaged cache file: ask RAWG again
            cached = false;
            err.clear();
            if (fetch(searchUrl(q, key), "application/json", 1u << 20, key, body, err) && parseSearch(body, r.hits, err)) r.ok = true;
        }
        if (r.ok && !cached) cachePut(what, body, key);
        if (!r.ok) r.error = scrub(err, key);
        r.fromCache = r.ok && cached;
    } else if (kind == DETAILS) {
        std::string what = "details:" + std::to_string(id);
        if (getJson(what, detailsUrl(id, key), key, body, cached, err) && parseDetails(body, r.details, err)) {
            r.ok = true;
        } else if (cached) {
            cached = false;
            err.clear();
            if (fetch(detailsUrl(id, key), "application/json", 1u << 20, key, body, err) && parseDetails(body, r.details, err)) r.ok = true;
        }
        if (r.ok && !cached) cachePut(what, body, key);
        if (!r.ok) r.error = scrub(err, key);
        r.fromCache = r.ok && cached;
        if (r.ok) {
            std::string n1, n2;
            r.coverRel = fetchImage(r.details.image, 600, r.details.id, "cover", key, n1);
            std::string bg = r.details.imageAdditional.empty() ? r.details.image : r.details.imageAdditional;
            r.backgroundRel = fetchImage(bg, 1280, r.details.id, "background", key, n2);
            r.artNote = scrub(!n1.empty() ? n1 : n2, key);
        }
    }
    printf("[AS5 rawg] request %d: %s%s\n", kind, r.ok ? "ok" : r.error.c_str(), r.fromCache ? " (cached)" : "");
    std::lock_guard<std::mutex> lk(s_mx);
    s_result = r;
    s_hasResult = true;
    s_busy = false;
    s_jobKey.assign(s_jobKey.size(), '0');
    s_jobKey.clear();
}

static void* jobEntry(void*) {
    runJob();
    return nullptr;
}

static bool launch(int kind, const std::string& q, long long id, std::string& error) {
    std::lock_guard<std::mutex> lk(s_mx);
    loadKeyLocked();
    if (s_key.empty()) { error = "Add your RAWG API key in Settings > Network first."; return false; }
    if (s_busy) { error = "A RAWG request is already running. Try again in a moment."; return false; }
    s_busy = true;
    s_hasResult = false;
    s_jobKind = kind;
    s_jobQuery = q;
    s_jobId = id;
    s_jobKey = s_key;
    // TLS and stb need more than the 64 KiB a std::thread gets on the PS4.
    OrbisPthreadAttr attr;
    if (scePthreadAttrInit(&attr) >= 0) {
        scePthreadAttrSetstacksize(&attr, 512 * 1024);
        OrbisPthread th;
        int r = scePthreadCreate(&th, &attr, jobEntry, nullptr, "AS5Rawg");
        scePthreadAttrDestroy(&attr);
        if (r >= 0) { scePthreadDetach(th); return true; }
        printf("[AS5 rawg] worker thread failed (0x%08X)\n", (unsigned)r);
    }
    s_busy = false;
    s_jobKey.clear();
    error = "AS5 couldn't start the RAWG request.";
    return false;
}

bool busy() {
    std::lock_guard<std::mutex> lk(s_mx);
    return s_busy;
}

bool startTest(std::string& error) { return launch(TEST, std::string(), 0, error); }

bool startSearch(const std::string& query, std::string& error) {
    std::string q = trim(query);
    if (q.empty()) { error = "Type a game name to search RAWG."; return false; }
    if (q.size() > 64) q = q.substr(0, 64);
    return launch(SEARCH, q, 0, error);
}

bool startDetails(long long id, std::string& error) {
    if (id <= 0) { error = "That RAWG entry has no id."; return false; }
    return launch(DETAILS, std::string(), id, error);
}

bool takeResult(int kind, Result& out) {
    std::lock_guard<std::mutex> lk(s_mx);
    if (!s_hasResult || s_result.kind != kind) return false;
    out = s_result;
    s_hasResult = false;
    return true;
}

} // namespace rawg
} // namespace as5
