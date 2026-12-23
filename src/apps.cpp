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
// Every scan writes a detection report to /data/AS5/detect.log and keeps a
// per-source summary in Library::report (Settings > Storage).
#include "apps.h"
#include "version.h"
#include "ftpbridge.h"
#include "game_import.h"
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
#ifdef NGL_USE_SQLITE
#include "sqlite3.h"
#endif

static const char* OWN_TITLE_ID = "NGLN00001";
static const char* CACHE_PATH = "/data/AS5/library.cache";
// 3: game/app classification and the external metadata paths changed, so lists
// cached by older builds are discarded instead of being shown.
// 4: older caches could hold app.db titles that are not installed.
static const int CACHE_VERSION = 4;

// ---- detection report ----
// Only paths, error codes, counts, categories and title IDs are recorded: no
// account names, user IDs or other profile data. Per-user app.db tables are
// written as tbl_appbrowse_<user N> instead of their real (user ID) names.
// Everything here runs on the library scan thread only.
static const char* DETECT_LOG = "/data/AS5/detect.log";
static std::string s_log;
static std::vector<std::pair<std::string, std::string>> s_summary;
static std::string s_cacheNote = "not read in this session (only read at start-up)";

static void dlog(const char* fmt, ...) {
    char b[640];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    printf("[AS5 detect] %s\n", b);
    if (s_log.size() < 512 * 1024) { s_log += b; s_log += '\n'; }
}

static void summary(const std::string& place, const std::string& result) {
    s_summary.push_back(std::make_pair(place, result));
    dlog("%s: %s", place.c_str(), result.c_str());
}

static std::string errText(int err) {
    char b[128];
    snprintf(b, sizeof(b), "errno %d (%s)", err, strerror(err));
    return b;
}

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

// What this process can see at "/". A process confined to its own sandbox
// usually sees only a few entries (app0, dev, ...); a process with full
// filesystem access also sees system, system_data, user and mnt.
static void logRoot() {
    DIR* d = opendir("/");
    if (!d) {
        int err = errno;
        summary("Root folder /", "cannot list: " + errText(err));
        return;
    }
    std::string names;
    int n = 0;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (n < 40) { if (!names.empty()) names += ' '; names += e->d_name; }
        n++;
    }
    closedir(d);
    summary("Root folder /", std::to_string(n) + " entries: " + (names.empty() ? std::string("(none)") : names));
}

#ifdef NGL_USE_SQLITE
static std::string APP_DB = "/system_data/priv/mms/app.db";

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
    } else {
        dlog("PRAGMA table_info failed: %s", sqlite3_errmsg(db));
    }
    sqlite3_finalize(st);
    return cols;
}

static int findColumn(const std::vector<std::string>& cols, const char* name) {
    for (size_t i = 0; i < cols.size(); i++)
        if (sameName(cols[i], name) && safeIdentifier(cols[i])) return (int)i;
    return -1;
}

// Reads the first 100 bytes of app.db directly, so the report shows whether the
// file can be reached at all (and the errno if not) before SQLite is involved,
// and whether it is in WAL mode (this build's SQLite omits WAL support).
static void probeAppDbFile() {
    FILE* f = fopen(APP_DB.c_str(), "rb");
    if (!f) {
        int err = errno;
        summary("app.db file", "cannot open " + APP_DB + ": " + errText(err));
        return;
    }
    unsigned char h[100];
    memset(h, 0, sizeof(h));
    size_t n = fread(h, 1, sizeof(h), f);
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
    fclose(f);
    char b[200];
    if (n < 100 || memcmp(h, "SQLite format 3", 16) != 0)
        snprintf(b, sizeof(b), "readable, %ld bytes, but no SQLite 3 header (%u bytes read)", size, (unsigned)n);
    else
        snprintf(b, sizeof(b), "readable, %ld bytes, SQLite 3, %s journal (header bytes 18/19 = %u/%u)", size,
                 (h[18] == 2 || h[19] == 2) ? "WAL" : "rollback", (unsigned)h[18], (unsigned)h[19]);
    summary("app.db file", b);
}

// Opens app.db read-only and lists its tbl_appbrowse tables. Tries the
// immutable URI first (no locks, no journal), then a plain read-only open.
// SQLite opens lazily, so a database only counts as open once the table list
// query has really read it.
static sqlite3* openAppDb(std::vector<std::string>& tables) {
    // Prefer the user-supplied snapshot. It is read as bytes and deserialized
    // into memory because some PS4 VFS builds reject direct read-only opens
    // even though stdio can read the exact same file.
    const char* candidates[] = {
        "/data/AS5/import/app.db",
        "/data/AS5/ftp/app.db",
        "/system_data/priv/mms/app.db"
    };
    const char* tableSql =
        "SELECT name FROM sqlite_master WHERE type='table' "
        "AND (name='tbl_appbrowse' OR name LIKE 'tbl_appbrowse_%') "
        "ORDER BY CASE WHEN name='tbl_appbrowse' THEN 0 ELSE 1 END";
    for (const char* path : candidates) {
        FILE* f = fopen(path, "rb");
        if (!f) {
            summary(std::string("app.db ") + path, "not readable; trying next source");
            continue;
        }
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); continue; }
        long bytes = ftell(f);
        rewind(f);
        if (bytes <= 0 || bytes > 128L * 1024L * 1024L) {
            fclose(f);
            summary(std::string("app.db ") + path, "unsupported file size; trying next source");
            continue;
        }
        unsigned char header[16] = {};
        size_t got = fread(header, 1, sizeof(header), f);
        if (got != sizeof(header) || memcmp(header, "SQLite format 3", 15) != 0) {
            fclose(f);
            summary(std::string("app.db ") + path, "invalid SQLite header; trying next source");
            continue;
        }
        rewind(f);
        unsigned char* image = (unsigned char*)sqlite3_malloc64((sqlite3_uint64)bytes);
        if (!image) { fclose(f); summary(std::string("app.db ") + path, "not enough memory"); continue; }
        size_t loaded = fread(image, 1, (size_t)bytes, f);
        fclose(f);
        if (loaded != (size_t)bytes) {
            sqlite3_free(image);
            summary(std::string("app.db ") + path, "short read; trying next source");
            continue;
        }
        sqlite3* db = nullptr;
        int rc = sqlite3_open(":memory:", &db);
        if (rc == SQLITE_OK && db) {
            rc = sqlite3_deserialize(db, "main", image, (sqlite3_int64)bytes,
                                     (sqlite3_int64)bytes,
                                     SQLITE_DESERIALIZE_READONLY | SQLITE_DESERIALIZE_FREEONCLOSE);
            if (rc != SQLITE_OK) sqlite3_free(image);
        } else {
            sqlite3_free(image);
        }
        if (rc != SQLITE_OK || !db) {
            std::string why = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
            if (db) sqlite3_close(db);
            summary(std::string("app.db ") + path, "in-memory load failed: " + why);
            continue;
        }
        sqlite3_stmt* st = nullptr;
        rc = sqlite3_prepare_v2(db, tableSql, -1, &st, nullptr);
        if (rc != SQLITE_OK) {
            std::string why = sqlite3_errmsg(db);
            sqlite3_finalize(st);
            sqlite3_close(db);
            summary(std::string("app.db ") + path, "schema read failed: " + why);
            continue;
        }
        tables.clear();
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            const unsigned char* n = sqlite3_column_text(st, 0);
            if (n) tables.push_back((const char*)n);
        }
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE || tables.empty()) {
            std::string why = rc == SQLITE_DONE ? "no compatible app tables" : sqlite3_errmsg(db);
            sqlite3_close(db);
            summary(std::string("app.db ") + path, why + "; trying next source");
            continue;
        }
        APP_DB = path;
        summary(std::string("app.db source"), std::string(path) + " loaded in memory; " +
                std::to_string(tables.size()) + " compatible app table(s)");
        return db;
    }
    return nullptr;
}

// Reads every tbl_appbrowse table (one per user on most firmwares) and merges
// the rows by title ID. Returns the number of distinct titles added.
static int readAppDb(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& dbSize) {
    // Do not perform network I/O during automatic startup scanning.
    // The FTP bridge is tested/imported separately from Settings so an
    // unavailable GoldHEN FTP service cannot stall or destabilize launch.
    APP_DB = "/data/AS5/import/app.db";
    summary("app.db import", "checking the user import, the read-only FTP snapshot, then the system database.");
    probeAppDbFile();
    std::vector<std::string> tables;
    sqlite3* db = openAppDb(tables);
    if (!db) return 0;
    size_t before = out.size();
    int userTable = 0, logged = 0;
    for (const auto& t : tables) {
        std::string shown = t == "tbl_appbrowse" ? t : "tbl_appbrowse_<user " + std::to_string(++userTable) + ">";
        if (!safeIdentifier(t)) { summary(shown, "skipped: unexpected characters in the table name"); continue; }
        std::vector<std::string> cols = tableColumns(db, t);
        int cId = findColumn(cols, "titleId");
        if (cId < 0) { summary(shown, std::to_string(cols.size()) + " columns, no titleId column: skipped"); continue; }
        // Fixed result order: titleId, titleName, metaDataPath, category, contentSize.
        // A column this schema lacks is selected as NULL.
        static const char* names[5] = { "titleId", "titleName", "metaDataPath", "category", "contentSize" };
        const int wanted[5] = { cId, findColumn(cols, "titleName"), findColumn(cols, "metaDataPath"),
                                findColumn(cols, "category"), findColumn(cols, "contentSize") };
        std::string colNote;
        for (int i = 1; i < 5; i++) colNote += std::string(i > 1 ? ", " : "") + names[i] + (wanted[i] >= 0 ? " yes" : " missing");
        std::string q = "SELECT ";
        for (int i = 0; i < 5; i++) {
            if (i) q += ", ";
            q += wanted[i] >= 0 ? "\"" + cols[wanted[i]] + "\"" : std::string("NULL");
        }
        q += " FROM \"" + t + "\"";
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) {
            summary(shown, "query failed: " + std::string(sqlite3_errmsg(db)));
            sqlite3_finalize(st);
            continue;
        }
        int rows = 0, valid = 0, badId = 0, rc;
        std::map<std::string, int> cats;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            rows++;
            std::string id = dbText(st, 0, true);
            if (!validTitleId(id.c_str())) { badId++; continue; }   // NULL, numeric or malformed IDs
            std::string meta = dbText(st, 2, true);
            if (meta.empty() || meta[0] != '/' || meta.size() > 255) meta.clear();
            while (meta.size() > 1 && meta.back() == '/') meta.pop_back();
            AppEntry& a = addOrUpdate(out, id, dbText(st, 1, true), meta);
            std::string cat = dbText(st, 3, true);
            bool catOk = !cat.empty() && cat.size() <= 4;
            for (char c : cat) if (!isalnum((unsigned char)c)) catOk = false;
            if (a.category.empty() && catOk) a.category = cat;   // param.sfo still wins later
            cats[catOk ? cat : std::string("none")]++;
            if (sqlite3_column_type(st, 4) == SQLITE_INTEGER) {
                long long s = sqlite3_column_int64(st, 4);
                if (s > 0 && dbSize[id] == 0) dbSize[id] = (unsigned long long)s;
            }
            valid++;
            if (logged < 400) { logged++; dlog("  db %s: %s category=%s", shown.c_str(), id.c_str(), catOk ? cat.c_str() : "none"); }
        }
        std::string stepNote;
        if (rc != SQLITE_DONE) stepNote = "; read stopped early: rc " + std::to_string(rc) + " " + sqlite3_errmsg(db);
        sqlite3_finalize(st);
        std::string catNote;
        for (const auto& kv : cats) catNote += (catNote.empty() ? "" : " ") + kv.first + "=" + std::to_string(kv.second);
        summary(shown, std::to_string(cols.size()) + " columns (" + colNote + "); " + std::to_string(rows) + " rows, " +
                       std::to_string(valid) + " valid title IDs, " + std::to_string(badId) + " empty or invalid IDs" +
                       (catNote.empty() ? std::string() : "; categories: " + catNote) + stepNote);
    }
    sqlite3_close(db);
    return (int)(out.size() - before);
}
#endif


/*
 * Read-only app.db compatibility test. It only checks paths already readable
 * by AS5; it does not request elevated access or modify any database.
 * XMB's per-install copy is preferred, followed by AS5's optional import copy,
 * then the normal system path if the process can already read it.
 */
std::string testAppDatabase() {
#ifdef NGL_USE_SQLITE
    // Test AS5's own import first. Other applications' /data folders are
    // sandboxed and are not expected to be readable by this PKG.
    const char* candidates[] = {
        "/data/AS5/import/app.db",
        "/data/xmb/app.db",
        "/system_data/priv/mms/app.db"
    };
    std::string failures;
    for (const char* path : candidates) {
        FILE* f = fopen(path, "rb");
        if (!f) {
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": file not accessible";
            continue;
        }
        if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f);
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": cannot read file size";
            continue;
        }
        long bytes = ftell(f);
        rewind(f);
        char header[16] = {};
        size_t got = fread(header, 1, sizeof(header), f);
        fclose(f);
        if (got != sizeof(header) || memcmp(header, "SQLite format 3", 15) != 0) {
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": invalid SQLite header";
            continue;
        }

        // Read the imported snapshot through stdio, then deserialize it into
        // an in-memory SQLite connection. This avoids PS4 VFS/path permission
        // differences and never asks SQLite to create sidecar files.
        if (bytes <= 0 || bytes > 128L * 1024L * 1024L) {
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": unsupported database size";
            continue;
        }
        f = fopen(path, "rb");
        if (!f) {
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": could not reopen for reading";
            continue;
        }
        unsigned char* image = (unsigned char*)sqlite3_malloc64((sqlite3_uint64)bytes);
        if (!image) {
            fclose(f);
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": not enough memory to load database";
            continue;
        }
        size_t loaded = fread(image, 1, (size_t)bytes, f);
        fclose(f);
        if (loaded != (size_t)bytes) {
            sqlite3_free(image);
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": short read while loading database";
            continue;
        }

        sqlite3* db = nullptr;
        int rc = sqlite3_open(":memory:", &db);
        if (rc == SQLITE_OK && db) {
            rc = sqlite3_deserialize(db, "main", image, (sqlite3_int64)bytes,
                                     (sqlite3_int64)bytes,
                                     SQLITE_DESERIALIZE_READONLY | SQLITE_DESERIALIZE_FREEONCLOSE);
            if (rc != SQLITE_OK) sqlite3_free(image);
        } else {
            sqlite3_free(image);
        }
        if (rc != SQLITE_OK || !db) {
            std::string why = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
            if (db) sqlite3_close(db);
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": in-memory SQLite load failed (";
            failures += why;
            failures += ")";
            continue;
        }

        sqlite3_stmt* list = nullptr;
        rc = sqlite3_prepare_v2(db,
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND (name='tbl_appbrowse' OR name LIKE 'tbl_appbrowse_%') ORDER BY name",
            -1, &list, nullptr);
        if (rc != SQLITE_OK) {
            std::string why = sqlite3_errmsg(db);
            sqlite3_finalize(list);
            sqlite3_close(db);
            if (!failures.empty()) failures += " | ";
            failures += path;
            failures += ": schema read failed (";
            failures += why;
            failures += ")";
            continue;
        }

        int tableCount = 0, validRows = 0;
        while (sqlite3_step(list) == SQLITE_ROW) {
            const unsigned char* raw = sqlite3_column_text(list, 0);
            std::string table = raw ? (const char*)raw : "";
            if (!safeIdentifier(table)) continue;
            std::vector<std::string> cols = tableColumns(db, table);
            int idCol = findColumn(cols, "titleId");
            if (idCol < 0) continue;
            std::string query = "SELECT \"" + cols[(size_t)idCol] + "\" FROM \"" + table + "\"";
            sqlite3_stmt* rows = nullptr;
            if (sqlite3_prepare_v2(db, query.c_str(), -1, &rows, nullptr) != SQLITE_OK) {
                sqlite3_finalize(rows);
                continue;
            }
            tableCount++;
            while (sqlite3_step(rows) == SQLITE_ROW) {
                std::string id = dbText(rows, 0, true);
                if (validTitleId(id.c_str())) validRows++;
            }
            sqlite3_finalize(rows);
        }
        sqlite3_finalize(list);
        sqlite3_close(db);

        if (tableCount > 0) {
            return std::string("IMPORT OK: ") + std::to_string(bytes) +
                " bytes; " + std::to_string(tableCount) + " app table(s), " +
                std::to_string(validRows) + " title records.";
        }
        if (!failures.empty()) failures += " | ";
        failures += path;
        failures += ": no compatible app table";
    }
    return std::string("app.db test failed: ") + failures;
#else
    return "SQLite support is disabled in this build.";
#endif
}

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

// A row in app.db can represent a purchased/library entitlement even when
// its payload is not installed. Only user-app payload directories (internal or
// extended storage) qualify for the installed Games/Media lists.
static bool isInstalledTitle(const AppEntry& a) {
    // app.db's metaDataPath points to metadata, not necessarily an installed
    // payload. Only trust an explicit /user/app listing or a visible payload
    // directory. This prevents PS Plus/library entitlements from appearing.
    if (a.installedVerified) return true;
    const std::string dirs[] = {
        "/user/app/" + a.id,
        "/mnt/ext0/user/app/" + a.id
    };
    for (const auto& path : dirs) {
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return true;
    }
    return false;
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
    // Prefer title metadata, then the installed payload's sce_sys directory.
    // appmeta paths are included for firmware layouts that keep artwork there.
    std::string dirs[] = {
        a.metaDir,
        "/user/app/" + a.id + "/sce_sys",
        "/mnt/ext0/user/app/" + a.id + "/sce_sys",
        "/system_ex/app/" + a.id + "/sce_sys",
        "/user/appmeta/" + a.id,
        "/user/appmeta/external/" + a.id,
        "/system_data/priv/appmeta/" + a.id,
        "/system_data/priv/appmeta/external/" + a.id,
        "/mnt/ext0/user/appmeta/" + a.id,
        "/mnt/ext0/user/appmeta/external/" + a.id
    };
    for (const auto& d : dirs) {
        if (d.empty()) continue;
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

// Lists the title-ID folders in one directory. stat() and opendir() results are
// reported separately: ENOENT from stat means the path does not exist in this
// process's view of the filesystem; EACCES or EPERM means it exists but is denied.
static int scanTitleDirectory(const char* path, std::vector<AppEntry>& all, int& openError, bool optional = false) {
    std::string statNote;
    struct stat st;
    if (stat(path, &st) != 0) {
        int err = errno;
        statNote = "stat " + errText(err) + "; ";
    } else if (!S_ISDIR(st.st_mode)) {
        statNote = "exists but is not a folder; ";
    }
    DIR* d = opendir(path);
    if (!d) {
        int err = errno;
        if (!openError) openError = err;
        summary(path, std::string(optional ? "optional; " : "") + statNote + "opendir " + errText(err));
        return 0;
    }
    int count = 0, other = 0;
    std::string samples;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!validTitleId(e->d_name)) {
            if (other < 5) { if (!samples.empty()) samples += ' '; samples += e->d_name; }
            other++;
            continue;
        }
        addOrUpdate(all, e->d_name, std::string(), std::string());
        count++;
    }
    closedir(d);
    std::string result = statNote + std::to_string(count) + " title-ID folders, " + std::to_string(other) + " other entries";
    if (!samples.empty()) result += " (e.g. " + samples + ")";
    summary(path, result);
    return count;
}

// Writes the report collected by this scan to /data/AS5/detect.log.
// Returns "" on success, otherwise why it could not be written.
static std::string writeDetectLog() {
    mkdir("/data/AS5", 0777);   // normally exists already; errors are reported below
    FILE* f = fopen(DETECT_LOG, "wb");
    if (!f) { int err = errno; return "could not write " + std::string(DETECT_LOG) + ": " + errText(err); }
    bool ok = fwrite(s_log.data(), 1, s_log.size(), f) == s_log.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) return "could not finish writing " + std::string(DETECT_LOG);
    return std::string();
}

void scanLibrary(Library& lib, ProgressFn fn) {
    s_log.clear();
    s_summary.clear();
    char ts[40] = "time unknown";
    time_t now = time(nullptr);
    struct tm tmv;
    if (gmtime_r(&now, &tmv)) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S UTC", &tmv);
    dlog("AS5 detection report, scan started %s", ts);
    summary("Build", std::string("AS5 ") + AS5_VERSION_STRING + " (APP_VER " + AS5_APP_VER + "), commit " + AS5_BUILD_COMMIT +
#ifdef NGL_USE_SQLITE
            ", app.db support on"
#else
            ", app.db support OFF (built with USE_SQLITE=0)"
#endif
    );
    logRoot();

    std::vector<AppEntry> all;
    std::map<std::string, unsigned long long> dbSize;
    lib.source.clear();
    lib.fromCache = false;
    lib.hidden = 0;
    int appError = 0, metaError = 0, systemError = 0, privMetaError = 0, extError = 0, extMetaError = 0, optionalError = 0;
    std::string jsonNote;
    bool jsonValid = false;
    int jsonCount = importGameJson(all, dbSize, jsonNote, jsonValid);
    summary("JSON game-library import", jsonNote);
    if (jsonValid) lib.source = "games.json (" + std::to_string(jsonCount) + ")";
    int dbCount = 0;
#ifdef NGL_USE_SQLITE
    dbCount = readAppDb(all, dbSize);
    if (dbCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("app.db (") + std::to_string(dbCount) + ")";
#endif
    int dirCount = scanTitleDirectory("/user/app", all, appError);
    int systemCount = scanTitleDirectory("/system_ex/app", all, systemError);
    int metaCount = scanTitleDirectory("/user/appmeta", all, metaError);
    metaCount += scanTitleDirectory("/user/appmeta/external", all, optionalError, true);
    int privMetaCount = scanTitleDirectory("/system_data/priv/appmeta", all, privMetaError);
    privMetaCount += scanTitleDirectory("/system_data/priv/appmeta/external", all, optionalError, true);
    int extCount = scanTitleDirectory("/mnt/ext0/user/app", all, extError, true);
    int extMetaCount = scanTitleDirectory("/mnt/ext0/user/appmeta", all, extMetaError, true);
    dlog("source totals: games.json=%d app.db=%d user/app=%d system_ex/app=%d user/appmeta=%d priv/appmeta=%d ext0/app=%d ext0/appmeta=%d unique=%d",
         jsonCount, dbCount, dirCount, systemCount, metaCount, privMetaCount, extCount, extMetaCount, (int)all.size());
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
    // A readable app.db is not proof that AS5 can see installed payloads.
    // In a sandboxed PKG, all title directories may be outside the process view.
    // Mark this separately so the caller preserves the last-known-good cache
    // instead of replacing it with an empty list derived from inaccessible paths.
    const bool installPathsUnavailable = !jsonValid && dirCount == 0 && extCount == 0 &&
        (dbCount > 0 || systemCount > 0 || metaCount > 0 || privMetaCount > 0 || extMetaCount > 0);
    if (installPathsUnavailable) {
        lib.source = "app.db only; installation paths unavailable (" +
                     std::to_string(dbCount) + " records)";
        summary("Installed-title check",
                "app.db was readable, but no installed app or metadata directories were visible; scan is non-authoritative");
    }

    // A valid games.json alone decides what is installed. The other sources only
    // add names, sizes and artwork to its titles.
    if (jsonValid) {
        size_t merged = all.size();
        all.erase(std::remove_if(all.begin(), all.end(), [](const AppEntry& a) { return !a.installedVerified; }), all.end());
        dlog("games.json decides what is installed: %d title(s) from other sources dropped", (int)(merged - all.size()));
        lib.source = "games.json (" + std::to_string(jsonCount) + ")";
    }

    size_t withOwn = all.size();
    all.erase(std::remove_if(all.begin(), all.end(), [](const AppEntry& a) { return a.id == OWN_TITLE_ID; }), all.end());
    if (all.size() != withOwn) dlog("%s (AS5 itself) skipped", OWN_TITLE_ID);
    dlog("unique title IDs before metadata filtering: %d", (int)all.size());

    std::vector<AppEntry> keep;
    int total = (int)all.size();
    int sfoRead = 0, noSfo = 0, badSfo = 0, gameCount = 0, appCount = 0;
    for (int i = 0; i < total; i++) {
        AppEntry& a = all[i];
        // app.db also contains non-installed library entries (including PS
        // Plus entitlements). Do not show them as installed content.
        if (!isInstalledTitle(a)) {
            lib.hidden++;
            if (i < 400) dlog("  %s: skipped; no installed payload directory", a.id.c_str());
            continue;
        }
        a.metaDir = findMetaDir(a);
        std::string sfoPath = a.metaDir + "/param.sfo";
        std::vector<uint8_t> sfo;
        const char* sfoNote = "param.sfo ok";
        if (!fileExists(sfoPath)) { sfoNote = "no param.sfo in any metadata folder"; noSfo++; }
        else if (!readSmallFile(sfoPath, sfo, 1 << 20)) { sfoNote = "param.sfo not readable"; badSfo++; }
        else if (sfo.size() < 20 || rd32(sfo, 0) != 0x46535000u) { sfoNote = "param.sfo has no PSF header"; badSfo++; }
        else {
            // Only replace what app.db gave us when param.sfo really has a value.
            std::string t = sfoGet(sfo, "TITLE");
            if (!t.empty()) a.name = t;
            std::string c = sfoGet(sfo, "CATEGORY");
            if (!c.empty()) a.category = c;
            std::string v = sfoGet(sfo, "APP_VER");
            if (!v.empty()) a.version = v;
            if (t.empty() && c.empty()) sfoNote = "param.sfo has no TITLE or CATEGORY";
            sfoRead++;
        }
        if (fn) fn(i + 1, total);
        bool logIt = i < 400;
        if (hiddenCategory(a.category)) {
            lib.hidden++;
            if (logIt) dlog("  %s: hidden, category %s; %s (%s)", a.id.c_str(), a.category.c_str(), sfoNote, a.metaDir.c_str());
            continue;
        }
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
        if (logIt) dlog("  %s: listed as %s, category %s, APP_VER %s, icon %s; %s (%s)", a.id.c_str(),
                        a.game ? "game" : (looksLikeGame(a.id) ? "app (non-game category)" : "app (not a game title ID prefix)"),
                        a.category.empty() ? "unknown" : a.category.c_str(), a.version.empty() ? "unknown" : a.version.c_str(),
                        a.icon.ok() ? "yes" : "no", sfoNote, a.metaDir.c_str());
        if (a.game) gameCount++; else appCount++;
        keep.push_back(std::move(a));
    }
    char res[200];
    snprintf(res, sizeof(res), "%d games, %d apps, %d hidden (patches, add-ons, system apps); param.sfo read for %d of %d titles (%d missing, %d unreadable)",
             gameCount, appCount, lib.hidden, sfoRead, total, noSfo, badSfo);
    summary("Result", res);
    summary("Library cache", s_cacheNote);
    finish(lib, keep);
    std::string werr = writeDetectLog();
    if (!werr.empty()) summary("Report file", werr);
    else s_summary.push_back(std::make_pair(std::string("Report file"), std::string(DETECT_LOG)));
    lib.report = s_summary;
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
    // An inaccessible scan is not evidence that the installed library is empty.
    // Keep the last known-good cache until at least one discovery source answers.
    const bool scanIsNonAuthoritative =
        lib.source.find("no readable title source") == 0 ||
        lib.source.find("app.db only; installation paths unavailable") == 0;
    if (lib.games.empty() && lib.media.empty() && scanIsNonAuthoritative) {
        printf("[AS5] preserving existing game cache: installation discovery is non-authoritative (%s)\n",
               lib.source.c_str());
        return false;
    }

    std::string tmp = std::string(CACHE_PATH) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(o.data(), 1, o.size(), f) == o.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) { unlink(tmp.c_str()); return false; }
    // POSIX rename replaces the destination atomically. If it fails, leave the
    // previous cache intact; never unlink the only known-good copy as a fallback.
    if (rename(tmp.c_str(), CACHE_PATH) != 0) {
        unlink(tmp.c_str());
        return false;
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

// Runs on the scan thread right before scanLibrary(); the outcome is recorded
// in the detection report of that scan ("Library cache").
bool loadLibraryCache(Library& lib, ProgressFn fn) {
    std::vector<uint8_t> data;
    if (!readSmallFile(CACHE_PATH, data, 4 << 20)) {
        s_cacheNote = "no cache at start-up (first start, deleted or unreadable); the list came from the scan only";
        return false;
    }
    std::vector<std::string> lines;
    std::string cur;
    for (uint8_t c : data) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += (char)c;
    }
    if (!cur.empty()) lines.push_back(cur);
    if (lines.empty()) { s_cacheNote = "empty cache file ignored"; return false; }
    std::vector<std::string> head = splitTabs(lines[0]);
    if (head.size() < 2 || head[0] != "as5-library" || atoi(head[1].c_str()) != CACHE_VERSION) {
        s_cacheNote = "cache from another AS5 version ignored (found " + (head.size() > 1 ? head[1] : std::string("?")) +
                      ", this build uses " + std::to_string(CACHE_VERSION) + ")";
        return false;
    }
    std::vector<AppEntry> all;
    int total = (int)lines.size() - 1, dropped = 0;
    for (int i = 1; i < (int)lines.size(); i++) {
        std::vector<std::string> f = splitTabs(lines[i]);
        if (f.size() < 9 || !validTitleId(f[0].c_str())) { dropped++; continue; }
        // Do not probe installation paths while loading the cache. A sandboxed
        // PKG may not see /user/app even when the title is installed. A fresh,
        // usable scan is the only authority that can retire cached entries.
        AppEntry a;
        a.id = f[0]; a.name = f[1]; a.category = f[2]; a.version = f[3];
        a.metaDir = f[4]; a.iconPath = f[5]; a.bgPath = f[6];
        a.sizeBytes = strtoull(f[7].c_str(), nullptr, 10);
        a.game = f[8] == "1";
        if (!a.iconPath.empty()) gfx::loadImage(a.iconPath.c_str(), a.icon, 256);
        all.push_back(std::move(a));
        if (fn) fn(i, total);
    }
    s_cacheNote = "shown at start-up with " + std::to_string(all.size()) + " titles (" + std::to_string(dropped) +
                  " cached entries no longer found), then replaced by this scan";
    lib.source = (head.size() > 2 ? head[2] : std::string("cache")) + " (cached)";
    lib.hidden = head.size() > 3 ? atoi(head[3].c_str()) : 0;
    lib.fromCache = true;
    finish(lib, all);
    return true;
}
