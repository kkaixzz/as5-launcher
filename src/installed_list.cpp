// Installed-games list and autorun script copy. See installed_list.h.
#include "installed_list.h"
#include "json_mini.h"
#include <algorithm>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace as5 {
namespace installed {

static const long MAX_BYTES = 4L << 20;

static bool validId(const std::string& id) {
    if (id.size() != 9) return false;
    for (size_t i = 0; i < 9; i++) {
        char c = id[i];
        if (i < 4 ? (c < 'A' || c > 'Z') : (c < '0' || c > '9')) return false;
    }
    return true;
}

static std::string safeText(const std::string& s, size_t max) {
    std::string o;
    for (unsigned char c : s) if (c >= 32 && c != 127) o += (char)c;
    if (o.size() > max) o.resize(max);
    return o;
}

bool readFile(const std::string& path, std::string& raw, std::string& error) {
    raw.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { error = "can't open " + path + " (" + strerror(errno) + ")"; return false; }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && raw.size() <= (size_t)MAX_BYTES) raw.append(buf, n);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) { error = "can't read " + path; return false; }
    if (raw.empty()) { error = path + " is empty"; return false; }
    if (raw.size() > (size_t)MAX_BYTES) { error = path + " is larger than 4 MB"; return false; }
    return true;
}

static unsigned long long stampOf(const std::vector<Title>& titles) {
    std::vector<std::string> keys;
    for (const auto& t : titles)
        keys.push_back(t.id + "\t" + t.name + "\t" + t.category + "\t" + t.version + "\t" + std::to_string(t.size) + "\n");
    std::sort(keys.begin(), keys.end());
    unsigned long long h = 14695981039346656037ull;   // FNV-1a
    for (const auto& k : keys)
        for (unsigned char c : k) { h ^= c; h *= 1099511628211ull; }
    return h ? h : 1;
}

bool parse(const std::string& raw, List& out, std::string& error) {
    out = List();
    json::Value root;
    std::string why;
    if (!json::parse(raw, root, why)) { error = "incomplete or invalid JSON: " + why; return false; }
    if (root.type != json::Value::OBJ || root.str("format") != "as5-games-v1") { error = "not an as5-games-v1 file"; return false; }
    out.source = safeText(root.str("source"), 64);
    if (out.source.empty()) { error = "no source given, so it can't prove what is installed (app.db export?)"; return false; }
    const json::Value* games = root.get("games");
    if (!games || games->type != json::Value::ARR) { error = "no games array"; return false; }
    int malformed = 0;
    for (const auto& item : games->arr) {
        std::string id;
        if (item.type == json::Value::OBJ) {
            id = item.str("title_id");
            if (id.empty()) id = item.str("id");
        }
        for (char& c : id) c = (char)toupper((unsigned char)c);
        if (!validId(id)) { malformed++; out.skipped++; continue; }
        const json::Value* on = item.get("installed");
        if (on && on->type == json::Value::BOOL && !on->b) { out.skipped++; continue; }
        bool duplicate = false;
        for (const auto& t : out.titles) if (t.id == id) { duplicate = true; break; }
        if (duplicate) continue;
        Title t;
        t.id = id;
        t.name = safeText(item.str("title"), 128);
        t.category = safeText(item.str("category"), 4);
        t.version = safeText(item.str("version"), 16);
        double size = item.num("size_bytes");
        if (size > 0 && size < 9.0e15) t.size = (unsigned long long)size;
        out.titles.push_back(t);
    }
    if (out.titles.empty() && malformed > 0) { error = "no usable title IDs"; return false; }
    out.stamp = stampOf(out.titles);
    return true;
}

Poll poll(const std::string& first, const std::string& second, unsigned long long loaded, List& out, std::string& note) {
    if (first != second) { note = "games.json is still being written"; return POLL_BAD; }
    std::string error;
    if (!parse(second, out, error)) { note = "games.json ignored: " + error; return POLL_BAD; }
    note = "games.json from " + out.source + ": " + std::to_string(out.titles.size()) + " titles";
    if (out.stamp == loaded) { note += ", already shown"; return POLL_SAME; }
    note += ", list changed, reloading";
    return POLL_NEW;
}

// ------------------------------------------------------------------ autorun script
static const char* MARKER = "-- AS5-AUTORUN-SCRIPT v";

int scriptVersion(const std::string& text) {
    size_t n = strlen(MARKER);
    if (text.compare(0, n, MARKER) != 0) return 0;
    return atoi(text.substr(n, 9).c_str());
}

ScriptResult installScript(const std::string& bundled, const std::string& torbinalDir, std::string& note) {
    std::string script, error;
    if (!readFile(bundled, script, error)) { note = error; return SCRIPT_FAILED; }
    int version = scriptVersion(script);
    if (version <= 0) { note = "the script inside AS5 has no version marker"; return SCRIPT_FAILED; }
    struct stat st;
    if (stat(torbinalDir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        note = "Torbinal not found at " + torbinalDir;
        return SCRIPT_NO_TORBINAL;
    }
    std::string dir = torbinalDir + "/autorun", path = dir + "/NGLN00001.lua", old;
    bool update = false;
    if (stat(path.c_str(), &st) == 0) {
        // Unreadable, empty or unmarked: not provably ours, so leave it alone.
        int have = readFile(path, old, error) ? scriptVersion(old) : 0;
        if (have <= 0) { note = path + " is not AS5's file, left untouched"; return SCRIPT_FOREIGN; }
        if (have >= version) { note = path + " is up to date (v" + std::to_string(have) + ")"; return SCRIPT_CURRENT; }
        update = true;
    } else if (errno != ENOENT) {
        note = "can't check " + path + " (" + strerror(errno) + ")";
        return SCRIPT_FAILED;
    }
    mkdir(dir.c_str(), 0777);   // normally exists already; a real problem shows up below
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) { note = "can't write " + tmp + " (" + strerror(errno) + ")"; return SCRIPT_FAILED; }
    bool ok = fwrite(script.data(), 1, script.size(), f) == script.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        note = "can't finish writing " + path;
        return SCRIPT_FAILED;
    }
    note = path + (update ? " updated to v" : " installed, v") + std::to_string(version);
    return update ? SCRIPT_UPDATED : SCRIPT_INSTALLED;
}

} // namespace installed
} // namespace as5
