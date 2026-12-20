// Installed-title discovery for AS5 (extended from Next-Gen Launcher 1.00).
// 1) the system app database (/system_data/priv/mms/app.db) when it can be opened,
// 2) plus the folder names in /user/app, with names/icons from /user/appmeta/<ID>/.
// Every step is optional: missing files simply give the AS5 fallback tile.
// Patches and add-ons (CATEGORY gp / ac) are hidden from the lists.
#include "apps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <algorithm>
#ifdef NGL_USE_SQLITE
#include "sqlite3.h"
#endif

static const char* OWN_TITLE_ID = "NGLN00001";
static const char* CACHE_PATH = "/data/AS5/library.cache";
static const int CACHE_VERSION = 2;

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

static uint32_t rd32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8) | ((uint32_t)d[o + 2] << 16) | ((uint32_t)d[o + 3] << 24);
}
static uint16_t rd16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return (uint16_t)(d[o] | (d[o + 1] << 8));
}

// Minimal param.sfo reader: returns the string value of `key`.
static std::string sfoGet(const std::vector<uint8_t>& d, const char* key) {
    if (d.size() < 20 || rd32(d, 0) != 0x46535000u) return std::string();
    uint32_t keyTab = rd32(d, 8), dataTab = rd32(d, 12), count = rd32(d, 16);
    size_t klen = strlen(key);
    for (uint32_t i = 0; i < count && i < 512; i++) {
        size_t e = 20 + (size_t)i * 16;
        if (e + 16 > d.size()) break;
        uint16_t keyOff = rd16(d, e), fmt = rd16(d, e + 2);
        uint32_t len = rd32(d, e + 4), dataOff = rd32(d, e + 12);
        size_t kp = (size_t)keyTab + keyOff;
        if (kp + klen + 1 > d.size()) continue;
        if (memcmp(&d[kp], key, klen) != 0 || d[kp + klen] != 0) continue;
        if (fmt == 0x0404) return std::string();   // integer value, not a string
        size_t dp = (size_t)dataTab + dataOff;
        if (dp + len > d.size()) return std::string();
        std::string s((const char*)&d[dp], len);
        while (!s.empty() && s.back() == '\0') s.pop_back();
        return s;
    }
    return std::string();
}

static bool validTitleId(const char* s) {
    if (!s || strlen(s) != 9) return false;
    for (int i = 0; i < 4; i++) if (!isupper((unsigned char)s[i])) return false;
    for (int i = 4; i < 9; i++) if (!isdigit((unsigned char)s[i])) return false;
    return true;
}

static bool looksLikeGame(const std::string& id) {
    static const char* pre[] = { "CUSA", "PLAS", "PCAS", "PCJS", "PLJS", "PLJM", "PCKS", "PLKS", "PCJM" };
    for (const char* p : pre) if (id.compare(0, 4, p) == 0) return true;
    return false;
}

// Patches, add-ons and other non-launchable content.
static bool hiddenCategory(const std::string& c) {
    return c == "gp" || c == "ac" || c == "gpc" || c == "gpd" || c == "gpe" || c == "sd";
}

static void addOrUpdate(std::vector<AppEntry>& v, const std::string& id, const std::string& name, const std::string& meta) {
    for (auto& a : v) {
        if (a.id == id) {
            if (a.name.empty() && !name.empty()) a.name = name;
            if (a.metaDir.empty() && !meta.empty()) a.metaDir = meta;
            return;
        }
    }
    AppEntry e;
    e.id = id;
    e.name = name;
    e.metaDir = meta;
    v.push_back(std::move(e));
}

#ifdef NGL_USE_SQLITE
static int readAppDb(std::vector<AppEntry>& out) {
    sqlite3* db = nullptr;
    int rc = sqlite3_open_v2("file:/system_data/priv/mms/app.db?immutable=1", &db,
                             SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr);
    if (rc != SQLITE_OK) {
        if (db) sqlite3_close(db);
        printf("[AS5] app.db not readable (%d)\n", rc);
        return 0;
    }
    // PS4 firmware commonly exposes the primary table as exactly
    // tbl_appbrowse (not tbl_appbrowse_*). Also accept firmware-suffixed variants.
    std::vector<std::string> tables;
    sqlite3_stmt* st = nullptr;
    const char* tableSql =
        "SELECT name FROM sqlite_master WHERE type='table' "
        "AND (name='tbl_appbrowse' OR name LIKE 'tbl_appbrowse_%') "
        "ORDER BY CASE WHEN name='tbl_appbrowse' THEN 0 ELSE 1 END";
    if (sqlite3_prepare_v2(db, tableSql, -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const unsigned char* t = sqlite3_column_text(st, 0);
            if (t) tables.push_back((const char*)t);
        }
    }
    sqlite3_finalize(st);
    int count = 0;
    for (const auto& t : tables) {
        // Try known schema variants without assuming metaDataPath exists.
        const char* queries[] = {
            "SELECT titleId, titleName, metaDataPath FROM \"",
            "SELECT titleId, titleName FROM \""
        };
        for (int variant = 0; variant < 2; ++variant) {
            std::string q = std::string(queries[variant]) + t + "\"";
            st = nullptr;
            if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) {
                sqlite3_finalize(st); st = nullptr; continue;
            }
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char* id = (const char*)sqlite3_column_text(st, 0);
                const char* nm = (const char*)sqlite3_column_text(st, 1);
                const char* mp = variant == 0 ? (const char*)sqlite3_column_text(st, 2) : nullptr;
                if (!validTitleId(id)) continue;
                std::string meta = (mp && mp[0] == '/') ? std::string(mp) : std::string();
                addOrUpdate(out, id, nm ? std::string(nm) : std::string(), meta);
                count++;
            }
            sqlite3_finalize(st);
            if (count > 0) break;
        }
        if (count > 0) break;
    }
    sqlite3_close(db);
    return count;
}
#endif

static bool nameLess(const AppEntry& a, const AppEntry& b) {
    const std::string& x = a.name.empty() ? a.id : a.name;
    const std::string& y = b.name.empty() ? b.id : b.name;
    size_t n = x.size() < y.size() ? x.size() : y.size();
    for (size_t i = 0; i < n; i++) {
        int cx = tolower((unsigned char)x[i]), cy = tolower((unsigned char)y[i]);
        if (cx != cy) return cx < cy;
    }
    return x.size() < y.size();
}

// First folder that holds a readable param.sfo for this title.
static std::string findMetaDir(const AppEntry& a) {
    std::string c[7] = {
        a.metaDir,
        "/user/appmeta/" + a.id,
        "/system_data/priv/appmeta/" + a.id,
        "/user/app/" + a.id + "/sce_sys",
        "/system_ex/app/" + a.id + "/sce_sys",
        "/mnt/ext0/user/appmeta/" + a.id,
        "/mnt/ext0/user/app/" + a.id + "/sce_sys",
    };
    for (const auto& d : c) if (!d.empty() && fileExists(d + "/param.sfo")) return d;
    for (const auto& d : c) if (!d.empty() && fileExists(d + "/icon0.png")) return d;
    return a.metaDir.empty() ? "/user/appmeta/" + a.id : a.metaDir;
}

static void pickArt(AppEntry& a) {
    std::string dirs[4] = { a.metaDir, "/user/app/" + a.id + "/sce_sys", "/mnt/ext0/user/app/" + a.id + "/sce_sys", "/mnt/ext0/user/appmeta/" + a.id };
    for (const auto& d : dirs) {
        if (a.iconPath.empty() && fileExists(d + "/icon0.png")) a.iconPath = d + "/icon0.png";
        if (a.bgPath.empty()) {
            if (fileExists(d + "/pic1.png")) a.bgPath = d + "/pic1.png";
            else if (fileExists(d + "/pic0.png")) a.bgPath = d + "/pic0.png";
        }
    }
}

static void finish(Library& lib, std::vector<AppEntry>& all) {
    std::sort(all.begin(), all.end(), nameLess);
    lib.games.clear();
    lib.media.clear();
    lib.totalBytes = 0;
    for (auto& a : all) {
        lib.totalBytes += a.sizeBytes;
        if (a.game) lib.games.push_back(std::move(a));
        else lib.media.push_back(std::move(a));
    }
}

static int scanTitleDirectory(const char* path, std::vector<AppEntry>& all, int& openError) {
    DIR* d = opendir(path);
    if (!d) {
        int err = errno;
        if (!openError) openError = err;
        printf("[AS5 scan] opendir %s failed: errno=%d (%s)\\n", path, err, strerror(err));
        return 0;
    }
    int count = 0;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (!validTitleId(e->d_name)) continue;
        addOrUpdate(all, e->d_name, std::string(), std::string());
        count++;
    }
    closedir(d);
    printf("[AS5 scan] %s: %d title-ID folders\\n", path, count);
    return count;
}

void scanLibrary(Library& lib, ProgressFn fn) {
    std::vector<AppEntry> all;
    lib.source.clear();
    lib.fromCache = false;
    lib.hidden = 0;
    int appError = 0, metaError = 0, systemError = 0, privMetaError = 0, extError = 0;
#ifdef NGL_USE_SQLITE
    int dbCount = readAppDb(all);
    if (dbCount > 0) lib.source = "app.db (" + std::to_string(dbCount) + ")";
#endif
    int dirCount = scanTitleDirectory("/user/app", all, appError);
    int systemCount = scanTitleDirectory("/system_ex/app", all, systemError);
    int metaCount = scanTitleDirectory("/user/appmeta", all, metaError);
    int privMetaCount = scanTitleDirectory("/system_data/priv/appmeta", all, privMetaError);
    int extCount = scanTitleDirectory("/mnt/ext0/user/app", all, extError);
    int extMetaCount = scanTitleDirectory("/mnt/ext0/user/appmeta", all, extError);
    printf("[AS5 scan] source totals: app.db=%zu user/app=%d system_ex/app=%d user/appmeta=%d priv/appmeta=%d\\n",
           all.size(), dirCount, systemCount, metaCount, privMetaCount);
    if (dirCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/user/app (") + std::to_string(dirCount) + ")";
    if (systemCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/system_ex/app (") + std::to_string(systemCount) + ")";
    if (metaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/user/appmeta (") + std::to_string(metaCount) + ")";
    if (privMetaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/system_data/priv/appmeta (") + std::to_string(privMetaCount) + ")";
    if (extCount + extMetaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/mnt/ext0 (") + std::to_string(extCount + extMetaCount) + ")";
    if (lib.source.empty()) {
        char diagnostic[160];
        snprintf(diagnostic, sizeof(diagnostic), "no readable title source (app.db; /user/app errno %d; /system_ex/app errno %d; /user/appmeta errno %d; /system_data/priv/appmeta errno %d)",
                 appError, systemError, metaError, privMetaError);
        lib.source = diagnostic;
    }
    all.erase(std::remove_if(all.begin(), all.end(), [](const AppEntry& a) { return a.id == OWN_TITLE_ID; }), all.end());
    printf("[AS5 scan] unique title IDs before metadata filtering: %zu\\n", all.size());

    std::vector<AppEntry> keep;
    int total = (int)all.size();
    for (int i = 0; i < total; i++) {
        AppEntry& a = all[i];
        a.metaDir = findMetaDir(a);
        std::vector<uint8_t> sfo;
        if (readSmallFile(a.metaDir + "/param.sfo", sfo, 1 << 20)) {
            std::string t = sfoGet(sfo, "TITLE");
            if (!t.empty()) a.name = t;
            a.category = sfoGet(sfo, "CATEGORY");
            a.version = sfoGet(sfo, "APP_VER");
        }
        if (fn) fn(i + 1, total);
        if (hiddenCategory(a.category)) { lib.hidden++; continue; }
        if (a.name.empty()) a.name = a.id;
        a.game = looksLikeGame(a.id) && a.category != "gde";
        a.sizeBytes = fileSize("/user/app/" + a.id + "/app.pkg") + fileSize("/user/app/" + a.id + "/patch.pkg") +
                      fileSize("/mnt/ext0/user/app/" + a.id + "/app.pkg") + fileSize("/mnt/ext0/user/app/" + a.id + "/patch.pkg");
        pickArt(a);
        if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
        keep.push_back(std::move(a));
    }
    finish(lib, keep);
}

// ---- cache: one line per title, fields separated by TAB ----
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
            o += clean(a.id) + "\t" + clean(a.name) + "\t" + clean(a.category) + "\t" + clean(a.version) + "\t" +
                 clean(a.metaDir) + "\t" + clean(a.iconPath) + "\t" + clean(a.bgPath) + "\t" +
                 std::to_string(a.sizeBytes) + "\t" + (a.game ? "1" : "0") + "\n";
        }
    }
    std::string tmp = std::string(CACHE_PATH) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(o.data(), 1, o.size(), f) == o.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) { unlink(tmp.c_str()); return false; }
    if (rename(tmp.c_str(), CACHE_PATH) != 0) {
        unlink(CACHE_PATH);
        if (rename(tmp.c_str(), CACHE_PATH) != 0) return false;
    }
    return true;
}

static std::vector<std::string> splitTabs(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '\t') { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

bool loadLibraryCache(Library& lib, ProgressFn fn) {
    std::vector<uint8_t> data;
    if (!readSmallFile(CACHE_PATH, data, 4 << 20)) return false;
    std::vector<std::string> lines;
    std::string cur;
    for (uint8_t c : data) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += (char)c;
    }
    if (!cur.empty()) lines.push_back(cur);
    if (lines.empty()) return false;
    std::vector<std::string> head = splitTabs(lines[0]);
    if (head.size() < 2 || head[0] != "as5-library" || atoi(head[1].c_str()) != CACHE_VERSION) return false;
    std::vector<AppEntry> all;
    int total = (int)lines.size() - 1;
    for (int i = 1; i < (int)lines.size(); i++) {
        std::vector<std::string> f = splitTabs(lines[i]);
        if (f.size() < 9 || !validTitleId(f[0].c_str())) continue;
        if (!fileExists("/user/app/" + f[0]) && !fileExists("/mnt/ext0/user/app/" + f[0]) &&
            !fileExists(f[4] + "/param.sfo")) continue;   // uninstalled since
        AppEntry a;
        a.id = f[0]; a.name = f[1]; a.category = f[2]; a.version = f[3];
        a.metaDir = f[4]; a.iconPath = f[5]; a.bgPath = f[6];
        a.sizeBytes = strtoull(f[7].c_str(), nullptr, 10);
        a.game = f[8] == "1";
        if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
        all.push_back(std::move(a));
        if (fn) fn(i, total);
    }
    lib.source = (head.size() > 2 ? head[2] : std::string("cache")) + " (cached)";
    lib.hidden = head.size() > 3 ? atoi(head[3].c_str()) : 0;
    lib.fromCache = true;
    finish(lib, all);
    return true;
}
