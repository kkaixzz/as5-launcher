// Installed-title discovery for AS5 (extended from Next-Gen Launcher 1.00).
// Every source is optional; an unreadable one is logged and skipped:
// 1) the system app database (/system_data/priv/mms/app.db): every
//    tbl_appbrowse / tbl_appbrowse_<n> table, columns checked with PRAGMA table_info,
// 2) title-ID folders in /user/app, /system_ex/app and /mnt/ext0/user/app,
// 3) metadata folders in /user/appmeta(/external), /system_data/priv/appmeta(/external)
//    and /mnt/ext0/user/appmeta.
// Titles are merged by title ID. Name, CATEGORY and APP_VER come from param.sfo
// when it can be read, otherwise from app.db. Patches, add-ons, save data and
// system apps are hidden; non-game apps (media, mini apps) go to the apps list.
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
#include <map>
#ifdef NGL_USE_SQLITE
#include "sqlite3.h"
#endif

static const char* OWN_TITLE_ID = "NGLN00001";
static const char* CACHE_PATH = "/data/AS5/library.cache";
// 3: game/app classification and the external metadata paths changed, so lists
// cached by older builds are discarded instead of being shown.
static const int CACHE_VERSION = 3;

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

// param.sfo reader. Every offset read from the file is bounds-checked, so a
// truncated or corrupt param.sfo gives "" instead of reading past the buffer.
// Returns the text value of `key` (formats 0x0004 / 0x0204), "" otherwise.
static std::string sfoGet(const std::vector<uint8_t>& d, const char* key) {
    if (d.size() < 20 || rd32(d, 0) != 0x46535000u) return std::string();
    uint32_t keyTab = rd32(d, 8), dataTab = rd32(d, 12), count = rd32(d, 16);
    if (keyTab >= d.size() || dataTab > d.size() || count > 4096) return std::string();
    if (20 + (unsigned long long)count * 16 > d.size()) return std::string();
    size_t klen = strlen(key);
    for (uint32_t i = 0; i < count; i++) {
        size_t e = 20 + (size_t)i * 16;
        uint16_t keyOff = rd16(d, e), fmt = rd16(d, e + 2);
        uint32_t len = rd32(d, e + 4), maxLen = rd32(d, e + 8), dataOff = rd32(d, e + 12);
        size_t kp = (size_t)keyTab + keyOff;
        if (kp + klen + 1 > d.size()) continue;
        if (memcmp(&d[kp], key, klen) != 0 || d[kp + klen] != 0) continue;
        if (fmt != 0x0204 && fmt != 0x0004) return std::string();   // integer or unknown type
        if (maxLen && len > maxLen) len = maxLen;
        size_t dp = (size_t)dataTab + dataOff;
        if (dp >= d.size() || len > d.size() - dp) return std::string();
        const char* s = (const char*)&d[dp];
        size_t n = 0;
        while (n < len && s[n] != '\0') n++;
        return std::string(s, n);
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

// Patches (gp, gpc, gpd, gpe, gpk, ...), add-ons (ac), save data (sd) and
// system applications (gda) are not titles the user launches from a library.
static bool hiddenCategory(const std::string& c) {
    if (c.size() >= 2 && c[0] == 'g' && c[1] == 'p') return true;
    return c == "ac" || c == "sd" || c == "gda";
}

// Applications that are not games: non-game big/mini apps, BG apps, video
// service apps and cloud apps. They are listed with the apps, not the games.
static bool nonGameCategory(const std::string& c) {
    return c == "gdc" || c == "gdd" || c == "gde" || c == "gdk" || c == "gdl";
}

// Merges one sighting of a title into `v` (one entry per title ID). Existing
// values are kept; empty fields are filled from the new source.
static AppEntry& addOrUpdate(std::vector<AppEntry>& v, const std::string& id, const std::string& name, const std::string& meta) {
    for (auto& a : v) {
        if (a.id == id) {
            if (a.name.empty() && !name.empty()) a.name = name;
            if (a.metaDir.empty() && !meta.empty()) a.metaDir = meta;
            return a;
        }
    }
    AppEntry e;
    e.id = id;
    e.name = name;
    e.metaDir = meta;
    v.push_back(std::move(e));
    return v.back();
}

#ifdef NGL_USE_SQLITE
static bool safeIdentifier(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) if (!isalnum((unsigned char)c) && c != '_') return false;
    return true;
}

static bool sameName(const std::string& a, const char* b) {
    size_t n = strlen(b);
    if (a.size() != n) return false;
    for (size_t i = 0; i < n; i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

// NULL-safe text column ("" for NULL and for non-text values when textOnly).
static std::string dbText(sqlite3_stmt* st, int col, bool textOnly = false) {
    int type = sqlite3_column_type(st, col);
    if (type == SQLITE_NULL || (textOnly && type != SQLITE_TEXT)) return std::string();
    const unsigned char* t = sqlite3_column_text(st, col);
    return t ? std::string((const char*)t) : std::string();
}

// Column names of `table` (PRAGMA table_info), so the query below only asks
// for columns this firmware's schema really has.
static std::vector<std::string> tableColumns(sqlite3* db, const std::string& table) {
    std::vector<std::string> cols;
    std::string q = "PRAGMA table_info(\"" + table + "\")";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const unsigned char* n = sqlite3_column_text(st, 1);
            cols.push_back(n ? std::string((const char*)n) : std::string());
        }
    }
    sqlite3_finalize(st);
    return cols;
}

static int findColumn(const std::vector<std::string>& cols, const char* name) {
    for (size_t i = 0; i < cols.size(); i++)
        if (sameName(cols[i], name) && safeIdentifier(cols[i])) return (int)i;
    return -1;
}

// Reads every tbl_appbrowse table (one per user on most firmwares) and merges
// the rows by title ID. Returns the number of distinct titles added.
static int readAppDb(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& dbSize) {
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
    } else {
        printf("[AS5 db] table list failed: %s\n", sqlite3_errmsg(db));
    }
    sqlite3_finalize(st);
    size_t before = out.size();
    for (const auto& t : tables) {
        if (!safeIdentifier(t)) continue;
        std::vector<std::string> cols = tableColumns(db, t);
        int cId = findColumn(cols, "titleId");
        if (cId < 0) { printf("[AS5 db] %s: no titleId column, skipped\n", t.c_str()); continue; }
        // Fixed result order: titleId, titleName, metaDataPath, category, contentSize.
        // A column this schema lacks is selected as NULL.
        const int wanted[5] = { cId, findColumn(cols, "titleName"), findColumn(cols, "metaDataPath"),
                                findColumn(cols, "category"), findColumn(cols, "contentSize") };
        std::string q = "SELECT ";
        for (int i = 0; i < 5; i++) {
            if (i) q += ", ";
            q += wanted[i] >= 0 ? "\"" + cols[wanted[i]] + "\"" : std::string("NULL");
        }
        q += " FROM \"" + t + "\"";
        st = nullptr;
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) {
            printf("[AS5 db] %s: query failed: %s\n", t.c_str(), sqlite3_errmsg(db));
            sqlite3_finalize(st);
            continue;
        }
        int rows = 0, valid = 0;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            rows++;
            std::string id = dbText(st, 0, true);
            if (!validTitleId(id.c_str())) continue;   // NULL, numeric or malformed IDs
            std::string meta = dbText(st, 2, true);
            if (meta.empty() || meta[0] != '/' || meta.size() > 255) meta.clear();
            while (meta.size() > 1 && meta.back() == '/') meta.pop_back();
            AppEntry& a = addOrUpdate(out, id, dbText(st, 1, true), meta);
            std::string cat = dbText(st, 3, true);
            bool catOk = !cat.empty() && cat.size() <= 4;
            for (char c : cat) if (!isalnum((unsigned char)c)) catOk = false;
            if (a.category.empty() && catOk) a.category = cat;   // param.sfo still wins later
            if (sqlite3_column_type(st, 4) == SQLITE_INTEGER) {
                long long s = sqlite3_column_int64(st, 4);
                if (s > 0 && dbSize[id] == 0) dbSize[id] = (unsigned long long)s;
            }
            valid++;
        }
        if (rc != SQLITE_DONE) printf("[AS5 db] %s: read stopped early (%d)\n", t.c_str(), rc);
        sqlite3_finalize(st);
        printf("[AS5 db] %s: %d rows, %d with a valid title ID\n", t.c_str(), rows, valid);
    }
    sqlite3_close(db);
    return (int)(out.size() - before);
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

// First folder that holds a readable param.sfo for this title. Titles on
// extended storage keep their metadata under appmeta/external.
static std::string findMetaDir(const AppEntry& a) {
    std::string c[9] = {
        a.metaDir,
        "/user/appmeta/" + a.id,
        "/user/appmeta/external/" + a.id,
        "/system_data/priv/appmeta/" + a.id,
        "/system_data/priv/appmeta/external/" + a.id,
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
    std::string dirs[6] = { a.metaDir, "/user/app/" + a.id + "/sce_sys", "/mnt/ext0/user/app/" + a.id + "/sce_sys", "/mnt/ext0/user/appmeta/" + a.id,
                            "/user/appmeta/" + a.id, "/user/appmeta/external/" + a.id };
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
        printf("[AS5 scan] opendir %s failed: errno=%d (%s)\n", path, err, strerror(err));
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
    printf("[AS5 scan] %s: %d title-ID folders\n", path, count);
    return count;
}

void scanLibrary(Library& lib, ProgressFn fn) {
    std::vector<AppEntry> all;
    std::map<std::string, unsigned long long> dbSize;
    lib.source.clear();
    lib.fromCache = false;
    lib.hidden = 0;
    int appError = 0, metaError = 0, systemError = 0, privMetaError = 0, extError = 0, extMetaError = 0, optionalError = 0;
    int dbCount = 0;
#ifdef NGL_USE_SQLITE
    dbCount = readAppDb(all, dbSize);
    if (dbCount > 0) lib.source = "app.db (" + std::to_string(dbCount) + ")";
#endif
    int dirCount = scanTitleDirectory("/user/app", all, appError);
    int systemCount = scanTitleDirectory("/system_ex/app", all, systemError);
    int metaCount = scanTitleDirectory("/user/appmeta", all, metaError);
    metaCount += scanTitleDirectory("/user/appmeta/external", all, optionalError);
    int privMetaCount = scanTitleDirectory("/system_data/priv/appmeta", all, privMetaError);
    privMetaCount += scanTitleDirectory("/system_data/priv/appmeta/external", all, optionalError);
    int extCount = scanTitleDirectory("/mnt/ext0/user/app", all, extError);
    int extMetaCount = scanTitleDirectory("/mnt/ext0/user/appmeta", all, extMetaError);
    printf("[AS5 scan] source totals: app.db=%d user/app=%d system_ex/app=%d user/appmeta=%d priv/appmeta=%d ext0/app=%d ext0/appmeta=%d unique=%zu\n",
           dbCount, dirCount, systemCount, metaCount, privMetaCount, extCount, extMetaCount, all.size());
    if (dirCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/user/app (") + std::to_string(dirCount) + ")";
    if (systemCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/system_ex/app (") + std::to_string(systemCount) + ")";
    if (metaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/user/appmeta (") + std::to_string(metaCount) + ")";
    if (privMetaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/system_data/priv/appmeta (") + std::to_string(privMetaCount) + ")";
    if (extCount + extMetaCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/mnt/ext0 (") + std::to_string(extCount + extMetaCount) + ")";
    if (lib.source.empty()) {
        char diagnostic[256];
        snprintf(diagnostic, sizeof(diagnostic), "no readable title source (app.db; /user/app errno %d; /system_ex/app errno %d; /user/appmeta errno %d; /system_data/priv/appmeta errno %d; /mnt/ext0 errno %d)",
                 appError, systemError, metaError, privMetaError, extError ? extError : extMetaError);
        lib.source = diagnostic;
    }
    all.erase(std::remove_if(all.begin(), all.end(), [](const AppEntry& a) { return a.id == OWN_TITLE_ID; }), all.end());
    printf("[AS5 scan] unique title IDs before metadata filtering: %zu\n", all.size());

    std::vector<AppEntry> keep;
    int total = (int)all.size();
    int sfoRead = 0, gameCount = 0, appCount = 0;
    for (int i = 0; i < total; i++) {
        AppEntry& a = all[i];
        a.metaDir = findMetaDir(a);
        std::vector<uint8_t> sfo;
        if (readSmallFile(a.metaDir + "/param.sfo", sfo, 1 << 20)) {
            // Only replace what app.db gave us when param.sfo really has a value.
            std::string t = sfoGet(sfo, "TITLE");
            if (!t.empty()) a.name = t;
            std::string c = sfoGet(sfo, "CATEGORY");
            if (!c.empty()) a.category = c;
            std::string v = sfoGet(sfo, "APP_VER");
            if (!v.empty()) a.version = v;
            sfoRead++;
        }
        if (fn) fn(i + 1, total);
        if (hiddenCategory(a.category)) { lib.hidden++; continue; }
        if (a.name.empty()) a.name = a.id;
        a.game = looksLikeGame(a.id) && !nonGameCategory(a.category);
        a.sizeBytes = fileSize("/user/app/" + a.id + "/app.pkg") + fileSize("/user/app/" + a.id + "/patch.pkg") +
                      fileSize("/mnt/ext0/user/app/" + a.id + "/app.pkg") + fileSize("/mnt/ext0/user/app/" + a.id + "/patch.pkg");
        if (a.sizeBytes == 0) {
            auto it = dbSize.find(a.id);
            if (it != dbSize.end()) a.sizeBytes = it->second;
        }
        pickArt(a);
        if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
        if (a.game) gameCount++; else appCount++;
        keep.push_back(std::move(a));
    }
    printf("[AS5 scan] result: %d games, %d apps, %d hidden, param.sfo read for %d of %d\n",
           gameCount, appCount, lib.hidden, sfoRead, total);
    finish(lib, keep);
}

// ---- cache: one line per title, fields separated by TAB ----
// The cache only gives a fast first paint: app.cpp always runs a full scan
// right after showing it and replaces the list, so newly installed titles
// appear as soon as that scan finishes.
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
