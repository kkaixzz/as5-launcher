// Installed-title discovery for AS5 (extended from Next-Gen Launcher 1.00).
// GoldHEN opens the console's folders (sandbox.cpp). A title is installed when its
// folder in /user/app, or in the same place on extended storage, holds a package.
// Name, category and version come from param.sfo, pictures from the title's own
// files. What is listed and in which tab it starts is decided in titles.cpp.
// Every scan writes /data/AS5/detect.log with a reason for each skipped folder.
#include "apps.h"
#include "sandbox.h"
#include "titles.h"
#include "version.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <algorithm>
#include <map>

static const char* CACHE_PATH = "/data/AS5/library.cache";
// 5: updated games are listed; lists from older builds lack them.
static const int CACHE_VERSION = 5;

static const char* const PLACES[] = { "/user/app", "/mnt/ext0/user/app", "/mnt/ext1/user/app" };
static const char* const PATCH_PLACES[] = { "/user/patch", "/mnt/ext0/user/patch", "/mnt/ext1/user/patch" };

// ---- detection report ----
// Only paths, error codes, counts, categories and title IDs are recorded: no
// account names or other profile data. Runs on the library scan thread only.
static const char* DETECT_LOG = "/data/AS5/detect.log";
static std::string s_log;
static std::vector<std::pair<std::string, std::string>> s_summary;
static std::string s_cacheNote = "not read in this session (only read at start-up)";

static void dlog(const std::string& line) {
    printf("[AS5 detect] %s\n", line.c_str());
    if (s_log.size() < 512 * 1024) s_log += line + "\n";
}

static void summary(const std::string& place, const std::string& result) {
    s_summary.push_back(std::make_pair(place, result));
    dlog(place + ": " + result);
}

static std::string errText(int err) { return "errno " + std::to_string(err) + " (" + strerror(err) + ")"; }

static bool fileExists(const std::string& p) { return access(p.c_str(), F_OK) == 0; }

static unsigned long long fileSize(const std::string& p) {
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return 0;
    return (unsigned long long)st.st_size;
}

static bool readSmallFile(const std::string& path, std::vector<uint8_t>& out, long maxSize) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > maxSize) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t r = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return r == (size_t)n;
}

// ---- folders ----
static bool listFolder(const std::string& path, std::vector<std::string>& names, int& err) {
    DIR* d = opendir(path.c_str());
    if (!d) { err = errno; return false; }
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        names.push_back(e->d_name);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    return true;
}

static bool endsWithPkg(const std::string& s) {
    if (s.size() < 5) return false;
    std::string e = s.substr(s.size() - 4);
    for (auto& c : e) c = (char)tolower((unsigned char)c);
    return e == ".pkg";
}

// Number and size of the .pkg files in a folder; `files` names what is there.
static bool packagesIn(const std::string& dir, int& count, unsigned long long& bytes, std::string& files) {
    std::vector<std::string> names;
    int err = 0;
    if (!listFolder(dir, names, err)) { files = errText(err); return false; }
    int shown = 0;
    for (const auto& n : names) {
        if (endsWithPkg(n)) { count++; bytes += fileSize(dir + "/" + n); }
        if (shown++ < 6) files += (files.empty() ? "" : " ") + n;
    }
    if (names.empty()) files = "empty";
    return true;
}

// Folders that can hold a title's param.sfo and pictures, best first.
static std::vector<std::string> infoFolders(const std::string& id) {
    std::vector<std::string> v = {
        "/user/appmeta/" + id,
        "/user/appmeta/external/" + id,
        "/system_data/priv/appmeta/" + id,
        "/system_data/priv/appmeta/external/" + id,
        "/mnt/ext0/user/appmeta/" + id,
        "/mnt/ext1/user/appmeta/" + id,
    };
    for (const char* p : PLACES) v.push_back(std::string(p) + "/" + id + "/sce_sys");
    return v;
}

// Fills name, category, version and pictures. Returns what was read, for the log.
static std::string readInfo(AppEntry& a) {
    std::string note = "no param.sfo found";
    for (const auto& d : infoFolders(a.id)) {
        if (a.metaDir.empty() && fileExists(d + "/param.sfo")) {
            std::vector<uint8_t> sfo;
            if (!readSmallFile(d + "/param.sfo", sfo, 1 << 20)) note = d + "/param.sfo can't be read";
            else if (!titles::isSfo(sfo)) note = d + "/param.sfo is damaged";
            else {
                a.metaDir = d;
                a.name = titles::sfoText(sfo, "TITLE");
                a.category = titles::sfoText(sfo, "CATEGORY");
                a.version = titles::sfoText(sfo, "APP_VER");
                note = d + "/param.sfo";
            }
        }
        if (a.iconPath.empty() && fileExists(d + "/icon0.png")) a.iconPath = d + "/icon0.png";
        if (a.bgPath.empty()) {
            if (fileExists(d + "/pic1.png")) a.bgPath = d + "/pic1.png";
            else if (fileExists(d + "/pic0.png")) a.bgPath = d + "/pic0.png";
        }
    }
    if (a.name.empty()) a.name = a.id;
    return note;
}

static std::string lowerName(const AppEntry& a) {
    std::string s = a.name;
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static void finish(Library& lib, std::vector<AppEntry>& all) {
    std::sort(all.begin(), all.end(), [](const AppEntry& a, const AppEntry& b) {
        std::string x = lowerName(a), y = lowerName(b);
        return x != y ? x < y : a.id < b.id;
    });
    lib.games.clear();
    lib.media.clear();
    lib.totalBytes = 0;
    for (auto& a : all) {
        lib.totalBytes += a.sizeBytes;
        a.tab = titles::defaultTab(a.id, a.category);
        a.game = a.tab == titles::TAB_GAMES;
        if (a.game) lib.games.push_back(std::move(a));
        else lib.media.push_back(std::move(a));
    }
}

// Returns "" on success, otherwise why the report could not be written.
static std::string writeDetectLog() {
    mkdir("/data/AS5", 0777);   // normally exists already
    FILE* f = fopen(DETECT_LOG, "wb");
    if (!f) { int err = errno; return "could not write " + std::string(DETECT_LOG) + ": " + errText(err); }
    bool ok = fwrite(s_log.data(), 1, s_log.size(), f) == s_log.size();
    ok = (fclose(f) == 0) && ok;
    return ok ? std::string() : "could not finish writing " + std::string(DETECT_LOG);
}

// One title: its folders in PLACES (a title can have one on two drives).
struct Found {
    std::vector<std::string> dirs;
};

void scanLibrary(Library& lib, ProgressFn fn) {
    s_log.clear();
    s_summary.clear();
    char ts[40] = "time unknown";
    time_t now = time(nullptr);
    struct tm tmv;
    if (gmtime_r(&now, &tmv)) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S UTC", &tmv);
    dlog(std::string("AS5 detection report, scan started ") + ts);
    dlog(std::string("AS5 ") + AS5_VERSION_STRING + " (APP_VER " + AS5_APP_VER + "), commit " + AS5_BUILD_COMMIT);
    summary("GoldHEN", sandbox::note());

    lib = Library();
    std::map<std::string, Found> found;
    for (const char* place : PLACES) {
        const bool internal = place == PLACES[0];
        std::vector<std::string> names;
        int err = 0;
        if (!listFolder(place, names, err)) {
            if (internal) lib.source = std::string(place) + " can't be read: " + errText(err);
            summary(place, (internal ? "can't be read: " : "not in use: ") + errText(err));
            continue;
        }
        if (internal) lib.readable = true;
        int n = 0;
        for (const auto& name : names) {
            if (!titles::validId(name)) {
                dlog("  " + std::string(place) + "/" + name + ": not listed: " + titles::skipReason(name, true, 0));
                continue;
            }
            found[name].dirs.push_back(std::string(place) + "/" + name);
            n++;
        }
        summary(place, std::to_string(n) + " title folders");
        if (n > 0) lib.source += (lib.source.empty() ? "" : ", ") + std::string(place) + " (" + std::to_string(n) + ")";
    }
    if (lib.source.empty()) lib.source = "/user/app (no title folders)";

    std::vector<AppEntry> keep;
    const int total = (int)found.size();
    int done = 0, perTab[titles::TAB_COUNT] = { 0 };
    for (const auto& kv : found) {
        AppEntry a;
        a.id = kv.first;
        int packages = 0;
        bool allRead = true;
        std::string where;
        for (const auto& dir : kv.second.dirs) {
            std::string files;
            if (!packagesIn(dir, packages, a.sizeBytes, files)) allRead = false;
            where += (where.empty() ? "" : "; ") + dir + " [" + files + "]";
        }
        std::string info = readInfo(a);
        std::string category = a.category.empty() ? std::string("unknown") : a.category;
        std::string why = titles::skipReason(a.id, allRead, packages);
        if (!why.empty()) {
            lib.hidden++;
            dlog("  " + a.id + ": not listed: " + why + "; " + where + "; category " + category + "; " + info);
        } else {
            for (const char* p : PATCH_PLACES) a.sizeBytes += fileSize(std::string(p) + "/" + a.id + "/patch.pkg");
            if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
            a.installedVerified = true;
            int tab = titles::defaultTab(a.id, a.category);
            perTab[tab]++;
            dlog("  " + a.id + ": listed, default tab " + titles::TAB_NAMES[tab] + "; " + where + "; category " + category +
                 ", APP_VER " + (a.version.empty() ? std::string("unknown") : a.version) + ", icon " + (a.icon.ok() ? "yes" : "no") + "; " + info);
            keep.push_back(std::move(a));
        }
        if (fn) fn(++done, total);
    }
    summary("Result", std::to_string(perTab[titles::TAB_GAMES]) + " games, " + std::to_string(perTab[titles::TAB_MEDIA]) + " media, " +
                      std::to_string(perTab[titles::TAB_HOMEBREW]) + " homebrew, " + std::to_string(lib.hidden) + " not listed");
    dlog("Saved list: " + s_cacheNote);
    finish(lib, keep);
    std::string werr = writeDetectLog();
    if (!werr.empty()) summary("Report file", werr);
    lib.report = s_summary;
}

// ---- cache: one line per title, fields separated by TAB ----
// The cache only gives a fast first paint: app.cpp always runs a full scan
// right after showing it and replaces the list.
static std::string clean(const std::string& s) {
    std::string r;
    for (char c : s) if (c != '\t' && c != '\n' && c != '\r') r += c;
    return r;
}

bool saveLibraryCache(const Library& lib) {
    std::string o = "as5-library\t" + std::to_string(CACHE_VERSION) + "\t" + clean(lib.source) + "\t" + std::to_string(lib.hidden) + "\n";
    const std::vector<AppEntry>* lists[2] = { &lib.games, &lib.media };
    for (auto* L : lists) {
        for (const auto& a : *L) {
            o += a.id + "\t" + clean(a.name) + "\t" + clean(a.category) + "\t" + clean(a.version) + "\t" +
                 clean(a.metaDir) + "\t" + clean(a.iconPath) + "\t" + clean(a.bgPath) + "\t" + std::to_string(a.sizeBytes) + "\n";
        }
    }
    std::string tmp = std::string(CACHE_PATH) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(o.data(), 1, o.size(), f) == o.size();
    ok = (fclose(f) == 0) && ok;
    // rename replaces the old file in one step, so a failure leaves it intact
    if (ok) ok = rename(tmp.c_str(), CACHE_PATH) == 0;
    if (!ok) unlink(tmp.c_str());
    return ok;
}

static std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == by) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

bool loadLibraryCache(Library& lib, ProgressFn fn) {
    std::vector<uint8_t> data;
    if (!readSmallFile(CACHE_PATH, data, 4 << 20)) { s_cacheNote = "none at start-up"; return false; }
    std::vector<std::string> lines = split(std::string(data.begin(), data.end()), '\n');
    std::vector<std::string> head = split(lines[0], '\t');
    if (head.size() < 4 || head[0] != "as5-library" || atoi(head[1].c_str()) != CACHE_VERSION) {
        s_cacheNote = "from another AS5 version, not used";
        return false;
    }
    std::vector<AppEntry> all;
    const int total = (int)lines.size() - 1;
    for (int i = 1; i <= total; i++) {
        std::vector<std::string> f = split(lines[(size_t)i], '\t');
        if (f.size() < 8 || !titles::validId(f[0])) continue;
        AppEntry a;
        a.id = f[0]; a.name = f[1]; a.category = f[2]; a.version = f[3];
        a.metaDir = f[4]; a.iconPath = f[5]; a.bgPath = f[6];
        a.sizeBytes = strtoull(f[7].c_str(), nullptr, 10);
        if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
        all.push_back(std::move(a));
        if (fn) fn(i, total);
    }
    s_cacheNote = "shown at start-up with " + std::to_string(all.size()) + " titles, then replaced by this scan";
    if (all.empty()) return false;
    lib.source = head[2] + " (saved list)";
    lib.hidden = atoi(head[3].c_str());
    lib.fromCache = true;
    finish(lib, all);
    return true;
}
