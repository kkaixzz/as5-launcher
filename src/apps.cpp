// Installed-title discovery for Next-Gen Launcher.
// 1) the system app database (/system_data/priv/mms/app.db) when it can be opened,
// 2) plus the folder names in /user/app, with names/icons from /user/appmeta/<ID>/.
// Every step is optional: missing files simply give a placeholder tile.
#include "apps.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>
#include <algorithm>
#ifdef NGL_USE_SQLITE
#include "sqlite3.h"
#endif

static const char* OWN_TITLE_ID = "NGLN00001";

static bool fileExists(const std::string& p) { return access(p.c_str(), F_OK) == 0; }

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
        if (fmt == 0x0404) return std::string();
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
    int rc = sqlite3_open_v2("file:/system_data/priv/mms/app.db?immutable=1", &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr);
    if (rc != SQLITE_OK) {
        if (db) sqlite3_close(db);
        printf("[NGL] app.db not readable (%d)\n", rc);
        return 0;
    }
    std::vector<std::string> tables;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table' AND name LIKE 'tbl_appbrowse_%'", -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const unsigned char* t = sqlite3_column_text(st, 0);
            if (t) tables.push_back((const char*)t);
        }
    }
    sqlite3_finalize(st);
    int count = 0;
    for (const auto& t : tables) {
        bool hasMeta = true;
        std::string q = "SELECT titleId, titleName, metaDataPath FROM \"" + t + "\"";
        st = nullptr;
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) {
            sqlite3_finalize(st);
            st = nullptr;
            hasMeta = false;
            q = "SELECT titleId, titleName FROM \"" + t + "\"";
            if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) { sqlite3_finalize(st); continue; }
        }
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char* id = (const char*)sqlite3_column_text(st, 0);
            const char* nm = (const char*)sqlite3_column_text(st, 1);
            const char* mp = hasMeta ? (const char*)sqlite3_column_text(st, 2) : nullptr;
            if (!validTitleId(id)) continue;
            std::string meta = (mp && mp[0] == '/') ? std::string(mp) : std::string();
            addOrUpdate(out, id, nm ? std::string(nm) : std::string(), meta);
            count++;
        }
        sqlite3_finalize(st);
        if (count > 0) break; // the first user table is enough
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

void scanLibrary(Library& lib, ProgressFn fn) {
    std::vector<AppEntry> all;
    lib.source.clear();
#ifdef NGL_USE_SQLITE
    int dbCount = readAppDb(all);
    if (dbCount > 0) lib.source = "app.db (" + std::to_string(dbCount) + ")";
#endif
    int dirCount = 0;
    DIR* d = opendir("/user/app");
    if (d) {
        struct dirent* e;
        while ((e = readdir(d)) != nullptr) {
            if (!validTitleId(e->d_name)) continue;
            addOrUpdate(all, e->d_name, std::string(), std::string());
            dirCount++;
        }
        closedir(d);
    }
    if (dirCount > 0) lib.source += (lib.source.empty() ? "" : " + ") + std::string("/user/app (") + std::to_string(dirCount) + ")";
    if (lib.source.empty()) lib.source = "nothing readable";

    all.erase(std::remove_if(all.begin(), all.end(), [](const AppEntry& a) { return a.id == OWN_TITLE_ID; }), all.end());

    int total = (int)all.size();
    for (int i = 0; i < total; i++) {
        AppEntry& a = all[i];
        if (a.metaDir.empty()) a.metaDir = "/user/appmeta/" + a.id;
        std::vector<uint8_t> sfo;
        if (readSmallFile(a.metaDir + "/param.sfo", sfo, 1 << 20)) {
            if (a.name.empty()) a.name = sfoGet(sfo, "TITLE");
            a.category = sfoGet(sfo, "CATEGORY");
        }
        if (a.name.empty()) a.name = a.id;
        gfx::loadImage((a.metaDir + "/icon0.png").c_str(), a.icon, 256);
        if (fileExists(a.metaDir + "/pic1.png")) a.bgPath = a.metaDir + "/pic1.png";
        else if (fileExists(a.metaDir + "/pic0.png")) a.bgPath = a.metaDir + "/pic0.png";
        if (fn) fn(i + 1, total);
    }

    std::sort(all.begin(), all.end(), nameLess);
    lib.games.clear();
    lib.media.clear();
    for (auto& a : all) {
        if (looksLikeGame(a.id)) lib.games.push_back(std::move(a));
        else lib.media.push_back(std::move(a));
    }
}
