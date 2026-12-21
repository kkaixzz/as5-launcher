// AS5 user game library: validation, account files and the versioned format.
// See library_core.h. No console APIs here (tests/library_tests.cpp builds this
// file on the CI host).
#include "library_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

namespace as5 {
namespace lib {

static const char* REGION_NAMES[REGION_COUNT] = { "USA", "EUR", "JPN", "ASIA", "KOR", "Other" };

const char* regionName(int r) { return (r >= 0 && r < REGION_COUNT) ? REGION_NAMES[r] : "Other"; }

int regionFromName(const std::string& s) {
    for (int i = 0; i < REGION_COUNT; i++) {
        const char* n = REGION_NAMES[i];
        if (s.size() != strlen(n)) continue;
        bool same = true;
        for (size_t k = 0; k < s.size(); k++)
            if (toupper((unsigned char)s[k]) != toupper((unsigned char)n[k])) same = false;
        if (same) return i;
    }
    return -1;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string cleanText(const std::string& s, size_t maxLen) {
    std::string r;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if (c == '\n') { r += ' '; continue; }
        if (u < 32 || u == 127) continue;
        r += c;
    }
    r = trim(r);
    if (r.size() > maxLen) {
        size_t n = maxLen;
        while (n > 0 && (((unsigned char)r[n]) & 0xC0) == 0x80) n--;   // never cut a UTF-8 sequence
        r.resize(n);
        r = trim(r);
    }
    return r;
}

bool normalizeTitleId(const std::string& in, std::string& out, std::string& error) {
    std::string t = trim(in);
    out.clear();
    if (t.empty()) { error = "Enter the game's title ID, for example CUSA00001."; return false; }
    if (t.size() != 9) {
        error = "A title ID is 4 letters followed by 5 digits, for example CUSA00001 (" +
                std::to_string(t.size()) + " characters entered).";
        return false;
    }
    std::string u;
    for (size_t i = 0; i < t.size(); i++) {
        unsigned char c = (unsigned char)t[i];
        if (i < 4) {
            if (!isalpha(c) || c > 127) { error = "A title ID starts with 4 letters, for example CUSA00001."; return false; }
            u += (char)toupper(c);
        } else {
            if (!isdigit(c) || c > 127) { error = "A title ID ends with 5 digits, for example CUSA00001."; return false; }
            u += (char)c;
        }
    }
    out = u;
    return true;
}

// 01.00, 1.05, 1.00.002: 2 or 3 groups of 1-3 digits separated by dots.
bool validVersion(const std::string& in, std::string& error) {
    std::string t = trim(in);
    if (t.empty()) { error = "Enter the installed version, for example 01.00."; return false; }
    if (t.size() > 11) { error = "The version is too long. Use a format like 01.00 or 1.05."; return false; }
    int groups = 0, digits = 0;
    for (size_t i = 0; i <= t.size(); i++) {
        if (i == t.size() || t[i] == '.') {
            if (digits == 0 || digits > 3) { error = "Use digits and dots only, like 01.00 or 1.05."; return false; }
            groups++;
            digits = 0;
        } else if (isdigit((unsigned char)t[i])) {
            digits++;
        } else {
            error = "Use digits and dots only, like 01.00 or 1.05.";
            return false;
        }
    }
    if (groups < 2 || groups > 3) { error = "Use a format like 01.00 or 1.05."; return false; }
    return true;
}

bool validReleaseDate(const std::string& in, std::string& error) {
    std::string t = trim(in);
    if (t.empty()) return true;
    static const char* MSG = "Use YYYY, YYYY-MM or YYYY-MM-DD for the release date, for example 2016-05-10.";
    if (t.size() != 4 && t.size() != 7 && t.size() != 10) { error = MSG; return false; }
    for (size_t i = 0; i < t.size(); i++) {
        bool dash = (i == 4 || i == 7);
        if (dash ? t[i] != '-' : !isdigit((unsigned char)t[i])) { error = MSG; return false; }
    }
    if (t.size() >= 7) {
        int m = atoi(t.substr(5, 2).c_str());
        if (m < 1 || m > 12) { error = MSG; return false; }
    }
    if (t.size() == 10) {
        int d = atoi(t.substr(8, 2).c_str());
        if (d < 1 || d > 31) { error = MSG; return false; }
    }
    return true;
}

bool validArtworkName(const std::string& in, std::string& error) {
    std::string t = trim(in);
    if (t.empty() || t.size() > 64) { error = "Enter a file name of up to 64 characters, for example cover.png."; return false; }
    if (t[0] == '.') { error = "The file name can't start with a dot."; return false; }
    for (char c : t) {
        if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-') || (unsigned char)c > 127) {
            error = "Use only letters, digits, dot, dash and underscore in the file name (no folders).";
            return false;
        }
    }
    std::string low;
    for (char c : t) low += (char)tolower((unsigned char)c);
    bool ext = false;
    const char* exts[3] = { ".png", ".jpg", ".jpeg" };
    for (const char* e : exts) {
        size_t n = strlen(e);
        if (low.size() > n && low.compare(low.size() - n, n, e) == 0) ext = true;
    }
    if (!ext) { error = "Use a .png, .jpg or .jpeg file."; return false; }
    return true;
}

// ------------------------------------------------------------------ library
int Library::indexOf(const std::string& titleId) const {
    for (size_t i = 0; i < games.size(); i++) if (games[i].titleId == titleId) return (int)i;
    return -1;
}

Game* Library::find(const std::string& titleId) {
    int i = indexOf(titleId);
    return i < 0 ? nullptr : &games[(size_t)i];
}

Library::AddResult Library::add(const Game& g, std::string& error) {
    std::string id;
    if (!normalizeTitleId(g.titleId, id, error)) return INVALID;
    if (cleanText(g.name, 128).empty()) { error = "Enter the game's name."; return INVALID; }
    if (!validVersion(g.version, error)) return INVALID;
    if (indexOf(id) >= 0) {
        error = id + " is already in this library. Open it to edit it, or merge the new details into it.";
        return DUPLICATE;
    }
    Game n = g;
    n.titleId = id;
    games.push_back(n);
    return ADDED;
}

static void take(std::string& dst, const std::string& src) { if (!src.empty()) dst = src; }

bool Library::merge(const Game& g) {
    std::string id, err;
    if (!normalizeTitleId(g.titleId, id, err)) return false;
    Game* e = find(id);
    if (!e) return false;
    take(e->name, g.name);
    take(e->version, g.version);
    e->region = g.region;
    take(e->description, g.description);
    take(e->developer, g.developer);
    take(e->publisher, g.publisher);
    take(e->releaseDate, g.releaseDate);
    take(e->genres, g.genres);
    take(e->coverFile, g.coverFile);
    take(e->backgroundFile, g.backgroundFile);
    if (g.rawgId) {
        e->rawgId = g.rawgId;
        take(e->rawgName, g.rawgName);
        take(e->rawgCover, g.rawgCover);
        take(e->rawgBackground, g.rawgBackground);
    }
    if (g.edited) e->edited = g.edited;
    return true;
}

bool Library::update(const std::string& oldTitleId, const Game& g, std::string& error) {
    int at = indexOf(oldTitleId);
    if (at < 0) { error = "This game is no longer in the library."; return false; }
    std::string id;
    if (!normalizeTitleId(g.titleId, id, error)) return false;
    if (cleanText(g.name, 128).empty()) { error = "Enter the game's name."; return false; }
    if (!validVersion(g.version, error)) return false;
    int other = indexOf(id);
    if (other >= 0 && other != at) {
        error = id + " already belongs to another game in this library.";
        return false;
    }
    Game n = g;
    n.titleId = id;
    games[(size_t)at] = n;
    return true;
}

bool Library::remove(const std::string& titleId) {
    int i = indexOf(titleId);
    if (i < 0) return false;
    games.erase(games.begin() + i);
    return true;
}

// ------------------------------------------------------------------ format
static std::string esc(const std::string& v) {
    std::string o;
    for (char c : v) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') continue;
        else o += c;
    }
    return o;
}

static std::string unesc(const std::string& v) {
    std::string o;
    for (size_t i = 0; i < v.size(); i++) {
        if (v[i] == '\\' && i + 1 < v.size()) {
            char n = v[++i];
            o += n == 'n' ? '\n' : n;
        } else {
            o += v[i];
        }
    }
    return o;
}

static void put(std::string& o, const char* k, const std::string& v) {
    if (v.empty()) return;
    o += k; o += '='; o += esc(v); o += '\n';
}
static void putN(std::string& o, const char* k, long long v) { o += k; o += '='; o += std::to_string(v); o += '\n'; }

std::string Library::serialize() const {
    std::string o = "# AS5 game library (one file per AS5 account). Edit with care; damaged entries are skipped.\n";
    putN(o, "as5-library-format", LIBRARY_FORMAT);
    for (const auto& g : games) {
        o += "\n[game]\n";
        put(o, "title_id", g.titleId);
        put(o, "name", g.name);
        put(o, "version", g.version);
        put(o, "region", regionName(g.region));
        put(o, "description", g.description);
        put(o, "developer", g.developer);
        put(o, "publisher", g.publisher);
        put(o, "release_date", g.releaseDate);
        put(o, "genres", g.genres);
        put(o, "cover_file", g.coverFile);
        put(o, "background_file", g.backgroundFile);
        if (g.rawgId) putN(o, "rawg_id", g.rawgId);
        put(o, "rawg_name", g.rawgName);
        put(o, "rawg_cover", g.rawgCover);
        put(o, "rawg_background", g.rawgBackground);
        putN(o, "added", g.added);
        putN(o, "edited", g.edited);
        for (const auto& kv : g.extra) put(o, kv.first.c_str(), kv.second);
    }
    return o;
}

static long long toLL(const std::string& v) {
    char* end = nullptr;
    long long x = strtoll(v.c_str(), &end, 10);
    if (!end || *end != 0 || x < 0) return 0;
    return x;
}

// Relative artwork path inside /data/AS5: artwork/... only, no "..".
static std::string safeRel(const std::string& v) {
    std::string t = trim(v);
    if (t.compare(0, 8, "artwork/") != 0 || t.find("..") != std::string::npos || t.size() > 160) return std::string();
    for (char c : t) if (!(isalnum((unsigned char)c) || c == '/' || c == '.' || c == '_' || c == '-')) return std::string();
    return t;
}

bool Library::parse(const std::string& text, std::string& error) {
    std::vector<Game> out;
    int ver = -1;
    bool inGame = false;
    size_t p = 0;
    while (p <= text.size()) {
        size_t e = text.find('\n', p);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(p, e - p);
        p = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string l = trim(line);
        if (l.empty() || l[0] == '#') { if (e >= text.size()) break; continue; }
        if (l[0] == '[') {
            inGame = (l == "[game]");
            if (inGame) out.emplace_back();
            if (e >= text.size()) break;
            continue;
        }
        size_t eq = l.find('=');
        if (eq == std::string::npos || eq == 0) { if (e >= text.size()) break; continue; }
        std::string k = trim(l.substr(0, eq)), v = unesc(l.substr(eq + 1));
        if (k == "as5-library-format") { ver = (int)toLL(trim(v)); }
        else if (inGame && !out.empty()) {
            Game& g = out.back();
            if (k == "title_id") g.titleId = trim(v);
            else if (k == "name") g.name = cleanText(v, 128);
            else if (k == "version") g.version = trim(v);
            else if (k == "region") { int r = regionFromName(trim(v)); g.region = r < 0 ? REGION_OTHER : r; }
            else if (k == "description") g.description = v.size() > 4000 ? v.substr(0, 4000) : v;
            else if (k == "developer") g.developer = cleanText(v, 200);
            else if (k == "publisher") g.publisher = cleanText(v, 200);
            else if (k == "release_date") g.releaseDate = cleanText(v, 10);
            else if (k == "genres") g.genres = cleanText(v, 200);
            else if (k == "cover_file") g.coverFile = safeRel(v);
            else if (k == "background_file") g.backgroundFile = safeRel(v);
            else if (k == "rawg_id") g.rawgId = toLL(trim(v));
            else if (k == "rawg_name") g.rawgName = cleanText(v, 128);
            else if (k == "rawg_cover") g.rawgCover = safeRel(v);
            else if (k == "rawg_background") g.rawgBackground = safeRel(v);
            else if (k == "added") g.added = toLL(trim(v));
            else if (k == "edited") g.edited = toLL(trim(v));
            else if (g.extra.size() < 64 && k.size() <= 64) g.extra.push_back(std::make_pair(k, v));
        }
        if (e >= text.size()) break;
    }
    if (ver < 0) { error = "Not an AS5 library file (no as5-library-format line)."; return false; }
    std::vector<Game> ok;
    int bad = 0;
    for (auto& g : out) {
        std::string id, err;
        if (!normalizeTitleId(g.titleId, id, err) || g.name.empty()) { bad++; continue; }
        g.titleId = id;
        bool dup = false;
        for (const auto& q : ok) if (q.titleId == id) dup = true;
        if (dup) { bad++; continue; }
        ok.push_back(g);
    }
    games.swap(ok);
    loadedFormat = ver;
    dropped = bad;
    return true;
}

// ------------------------------------------------------------------ files
bool readFile(const std::string& path, std::string& out, size_t maxBytes) {
    out.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (out.size() + n > maxBytes) { ok = false; break; }
        out.append(buf, n);
    }
    if (ferror(f)) ok = false;
    fclose(f);
    return ok;
}

bool writeFileAtomic(const std::string& path, const std::string& data) {
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    size_t w = fwrite(data.data(), 1, data.size(), f);
    int fl = fflush(f);
    int rc = fclose(f);
    if (w != data.size() || fl != 0 || rc != 0) { unlink(tmp.c_str()); return false; }
    // POSIX rename replaces the destination atomically. If it fails, keep
    // the previous good file rather than unlinking the only saved copy.
    if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

bool ensureDir(const std::string& path) {
    if (mkdir(path.c_str(), 0777) == 0 || errno == EEXIST) return true;
    return false;
}

std::string accountFileName(const std::string& accountId) {
    std::string r;
    for (char c : accountId) {
        if (isalnum((unsigned char)c) || c == '_' || c == '-') r += c;
        if (r.size() >= 48) break;
    }
    if (r.empty()) r = "default";
    return r + ".lib";
}

static const size_t MAX_FILE = 8u << 20;

bool Library::load(const std::string& path, std::string& error) {
    games.clear();
    loadedFormat = 0;
    loadedFrom.clear();
    dropped = 0;
    std::string text, err;
    bool mainExists = access(path.c_str(), F_OK) == 0;
    if (mainExists && readFile(path, text, MAX_FILE) && parse(text, err)) { loadedFrom = "main"; return true; }
    std::string mainErr = mainExists ? (err.empty() ? std::string("could not be read") : err) : std::string();
    std::string bak = path + ".bak";
    if (access(bak.c_str(), F_OK) == 0) {
        err.clear();
        if (readFile(bak, text, MAX_FILE) && parse(text, err)) { loadedFrom = "backup"; return true; }
    }
    games.clear();
    if (!mainExists) return true;   // nothing saved yet
    error = "The library file " + path + " is damaged (" + mainErr + ") and no usable backup was found.";
    return false;
}

bool Library::save(const std::string& path, std::string& error) const {
    std::string cur, err;
    if (access(path.c_str(), F_OK) == 0 && readFile(path, cur, MAX_FILE)) {
        Library probe;
        if (probe.parse(cur, err) && !writeFileAtomic(path + ".bak", cur)) {
            error = "Couldn't keep a backup of the library in " + path + ".bak";
            return false;
        }
    }
    if (!writeFileAtomic(path, serialize())) {
        error = "Couldn't write " + path + " (errno " + std::to_string(errno) + ").";
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ status
const char* statusName(int s) {
    switch (s) {
    case ST_INSTALLED: return "Installed";
    case ST_NOT_INSTALLED: return "Not Installed";
    case ST_UNVERIFIED: return "Installation Unverified";
    default: return "Added to Library";
    }
}

InstallStatus decideStatus(bool checked, bool sourceUsable, bool found) {
    if (!checked) return ST_ADDED;
    if (!sourceUsable) return ST_UNVERIFIED;
    return found ? ST_INSTALLED : ST_NOT_INSTALLED;
}

} // namespace lib
} // namespace as5
