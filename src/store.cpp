// AS5 persistence (see store.h for the file layout).
#include "store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace as5 {

static const char* DIR_PATH = "/data/AS5";
const char* Store::dir() { return DIR_PATH; }

long long wallTime() { return (long long)time(nullptr); }

static std::string pathOf(const char* name) { return std::string(DIR_PATH) + "/" + name; }

static void ensureDirs() {
    mkdir("/data", 0777);
    mkdir(DIR_PATH, 0777);
    mkdir(pathOf("avatars").c_str(), 0777);
    mkdir(pathOf("export").c_str(), 0777);
    mkdir(pathOf("import").c_str(), 0777);
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return std::string();
    size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

std::string sanitizeName(const std::string& s, size_t maxLen) {
    std::string r;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if (u < 32 || u == 127 || c == '=' || c == '|' || c == ',' || c == '[' || c == ']') continue;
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

bool validTitleIdText(const std::string& s) {
    if (s.empty() || s.size() > 16) return false;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if (!((u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z'))) return false;
    }
    return true;
}

static long long toLL(const std::string& v, long long def, long long lo, long long hi) {
    if (v.empty()) return def;
    char* end = nullptr;
    long long x = strtoll(v.c_str(), &end, 10);
    if (!end || *end != 0) return def;
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    return x;
}
static int toI(const std::string& v, int def, int lo, int hi) { return (int)toLL(v, def, lo, hi); }
static bool toB(const std::string& v, bool def) {
    if (v == "1" || v == "true") return true;
    if (v == "0" || v == "false") return false;
    return def;
}

static std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

static bool readLines(const std::string& p, std::vector<std::string>& out) {
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    std::string cur;
    char buf[4096];
    size_t n, total = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        total += n;
        if (total > (4u << 20)) break;      // refuse absurd files
        for (size_t i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') { out.push_back(cur); cur.clear(); }
            else if (c != '\r') cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    fclose(f);
    return true;
}

static bool writeAtomic(const std::string& p, const std::string& data) {
    std::string tmp = p + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    size_t w = fwrite(data.data(), 1, data.size(), f);
    int rc = fclose(f);
    if (w != data.size() || rc != 0) { unlink(tmp.c_str()); return false; }
    if (rename(tmp.c_str(), p.c_str()) != 0) {
        unlink(p.c_str());                  // some file systems refuse to replace on rename
        if (rename(tmp.c_str(), p.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    }
    return true;
}

static bool parseKV(const std::string& line, std::string& k, std::string& v) {
    size_t e = line.find('=');
    if (e == std::string::npos) return false;
    k = trim(line.substr(0, e));
    v = line.substr(e + 1);
    return !k.empty();
}

static void applySystemKey(SystemConfig& s, const std::string& k, const std::string& v) {
    if (k == "boot_animation") s.bootAnimation = toB(v, s.bootAnimation);
    else if (k == "boot_sound") s.bootSound = toB(v, s.bootSound);
    else if (k == "sign_in") s.signIn = toI(v, 0, 0, 1);
    else if (k == "safe_area") s.safeArea = toI(v, 0, 0, 5);
    else if (k == "last_profile") s.lastProfile = trim(v);
    else if (k == "pending_title") s.pendingTitle = validTitleIdText(trim(v)) ? trim(v) : std::string();
    else if (k == "pending_title_name") s.pendingTitleName = sanitizeName(v, 128);
    else if (k == "pending_profile") s.pendingProfile = trim(v);
    else if (k == "pending_start") s.pendingStart = toLL(v, 0, 0, 1LL << 40);
}

static void applyProfileKey(Profile& p, const std::string& k, const std::string& v) {
    if (k == "id") p.id = trim(v);
    else if (k == "name") p.name = sanitizeName(v);
    else if (k == "avatar") p.avatar = toI(v, 0, 0, 63);
    else if (k == "avatar_file") p.avatarFile = sanitizeName(v, 96);
    else if (k == "background") p.background = toI(v, 0, 0, 4);
    else if (k == "accent") p.accent = toI(v, 0, 0, 5);
    else if (k == "reduced_motion") p.reducedMotion = toB(v, false);
    else if (k == "glass") p.glass = toI(v, 2, 0, 3);
    else if (k == "clock") p.clockMode = toI(v, 0, 0, 2);
    else if (k == "vol_master") p.master = toI(v, 80, 0, 100);
    else if (k == "vol_interface") p.uiVol = toI(v, 70, 0, 100);
    else if (k == "vol_music") p.music = toI(v, 45, 0, 100);
    else if (k == "mute") p.mute = toB(v, false);
    else if (k == "menu_music") p.menuMusic = toB(v, true);
    else if (k == "music_track") p.musicTrack = toI(v, 0, 0, 15);
    else if (k == "notifications") p.notifications = toB(v, true);
    else if (k == "notification_sound") p.notifSound = toB(v, true);
    else if (k == "dnd") p.dnd = toB(v, false);
    else if (k == "swap_buttons") p.swapButtons = toB(v, false);
    else if (k == "vibration") p.vibration = toB(v, true);
    else if (k == "deadzone") p.deadzone = toI(v, 25, 10, 60);
    else if (k == "repeat_speed") p.repeatSpeed = toI(v, 1, 0, 2);
    else if (k == "created") p.created = toLL(v, 0, 0, 1LL << 40);
    else if (k == "last_login") p.lastLogin = toLL(v, 0, 0, 1LL << 40);
    else if (k == "recent") {
        for (auto& id : split(v, ',')) {
            std::string t = trim(id);
            if (!validTitleIdText(t) || p.recent.size() >= 12) continue;
            bool dup = false;
            for (auto& r : p.recent) if (r == t) dup = true;
            if (!dup) p.recent.push_back(t);
        }
    } else if (k == "stat") {
        std::vector<std::string> f = split(v, '|');
        if (f.size() >= 4 && validTitleIdText(trim(f[0]))) {
            TitleStat s;
            s.seconds = toLL(trim(f[1]), 0, 0, 1LL << 40);
            s.launches = toI(trim(f[2]), 0, 0, 1 << 30);
            s.last = toLL(trim(f[3]), 0, 0, 1LL << 40);
            p.stats[trim(f[0])] = s;
        }
    } else if (k == "friend") {
        std::string n = sanitizeName(v, 24);
        if (!n.empty() && p.friends.size() < 100) p.friends.push_back(n);
    }
}

static int parseProfiles(const std::vector<std::string>& lines, std::vector<Profile>& out) {
    int ver = 0;
    bool inProfile = false;
    for (const auto& raw : lines) {
        std::string l = trim(raw);
        if (l.empty() || l[0] == '#') continue;
        if (l[0] == '[') {
            inProfile = (l == "[profile]");
            if (inProfile) out.emplace_back();
            continue;
        }
        std::string k, v;
        if (!parseKV(l, k, v)) continue;
        if (k == "as5-format") { ver = toI(v, 0, 0, 1000); continue; }
        if (inProfile && !out.empty()) applyProfileKey(out.back(), k, v);
    }
    // drop broken entries and duplicate ids
    std::vector<Profile> ok;
    for (auto& p : out) {
        if (p.id.empty() || p.name.empty()) continue;
        bool dup = false;
        for (auto& q : ok) if (q.id == p.id) dup = true;
        if (!dup) ok.push_back(p);
    }
    out.swap(ok);
    return ver;
}

// Format history:
//   0  Next-Gen Launcher 1.00 stored nothing on disk, so there is nothing to convert.
//   1  AS5 2.0: system.cfg + profiles.cfg (this version).
static void migrate(int from, SystemConfig& sys, std::vector<Profile>& profiles) {
    (void)sys;
    if (from < 1) {
        for (auto& p : profiles) if (p.created == 0) p.created = wallTime();
    }
}

void Store::load() {
    ensureDirs();
    profiles.clear();
    sys = SystemConfig();
    int ver = 0;
    bool any = false;
    std::vector<std::string> lines;
    if (readLines(pathOf("system.cfg"), lines)) {
        any = true;
        for (const auto& raw : lines) {
            std::string l = trim(raw);
            if (l.empty() || l[0] == '#' || l[0] == '[') continue;
            std::string k, v;
            if (!parseKV(l, k, v)) continue;
            if (k == "as5-format") { ver = toI(v, 0, 0, 1000); continue; }
            applySystemKey(sys, k, v);
        }
    }
    lines.clear();
    if (readLines(pathOf("profiles.cfg"), lines)) {
        any = true;
        int pv = parseProfiles(lines, profiles);
        if (pv > ver) ver = pv;
    }
    loadedVersion = ver;
    if (any && ver < STORE_VERSION) {
        migrate(ver, sys, profiles);
        save();
    }
    if (ver > STORE_VERSION) printf("[AS5] data format %d is newer than this build (%d); unknown keys are kept out\n", ver, STORE_VERSION);
}

static void put(std::string& o, const char* k, const std::string& v) { o += k; o += '='; o += v; o += '\n'; }
static void putI(std::string& o, const char* k, long long v) { put(o, k, std::to_string(v)); }
static void putB(std::string& o, const char* k, bool v) { put(o, k, v ? "1" : "0"); }

static std::string profilesText(const std::vector<Profile>& profiles) {
    std::string o = "# AS5 profiles. Edit with care; invalid lines are ignored.\n";
    putI(o, "as5-format", STORE_VERSION);
    for (const auto& p : profiles) {
        if (p.guest) continue;
        o += "\n[profile]\n";
        put(o, "id", p.id);
        put(o, "name", p.name);
        putI(o, "avatar", p.avatar);
        if (!p.avatarFile.empty()) put(o, "avatar_file", p.avatarFile);
        putI(o, "background", p.background);
        putI(o, "accent", p.accent);
        putB(o, "reduced_motion", p.reducedMotion);
        putI(o, "glass", p.glass);
        putI(o, "clock", p.clockMode);
        putI(o, "vol_master", p.master);
        putI(o, "vol_interface", p.uiVol);
        putI(o, "vol_music", p.music);
        putB(o, "mute", p.mute);
        putB(o, "menu_music", p.menuMusic);
        putI(o, "music_track", p.musicTrack);
        putB(o, "notifications", p.notifications);
        putB(o, "notification_sound", p.notifSound);
        putB(o, "dnd", p.dnd);
        putB(o, "swap_buttons", p.swapButtons);
        putB(o, "vibration", p.vibration);
        putI(o, "deadzone", p.deadzone);
        putI(o, "repeat_speed", p.repeatSpeed);
        putI(o, "created", p.created);
        putI(o, "last_login", p.lastLogin);
        std::string rec;
        for (size_t i = 0; i < p.recent.size(); i++) { if (i) rec += ','; rec += p.recent[i]; }
        put(o, "recent", rec);
        for (const auto& kv : p.stats) {
            put(o, "stat", kv.first + "|" + std::to_string(kv.second.seconds) + "|" +
                           std::to_string(kv.second.launches) + "|" + std::to_string(kv.second.last));
        }
        for (const auto& f : p.friends) put(o, "friend", f);
    }
    return o;
}

bool Store::save() {
    std::string s = "# AS5 system settings\n";
    putI(s, "as5-format", STORE_VERSION);
    putB(s, "boot_animation", sys.bootAnimation);
    putB(s, "boot_sound", sys.bootSound);
    putI(s, "sign_in", sys.signIn);
    putI(s, "safe_area", sys.safeArea);
    put(s, "last_profile", sys.lastProfile);
    put(s, "pending_title", sys.pendingTitle);
    put(s, "pending_title_name", sys.pendingTitleName);
    put(s, "pending_profile", sys.pendingProfile);
    putI(s, "pending_start", sys.pendingStart);
    bool ok = writeAtomic(pathOf("system.cfg"), s);
    ok = writeAtomic(pathOf("profiles.cfg"), profilesText(profiles)) && ok;
    writable = ok;
    lastError = ok ? std::string() : std::string("Couldn't write to /data/AS5");
    if (!ok) printf("[AS5] save failed\n");
    return ok;
}

Profile* Store::find(const std::string& id) {
    if (id.empty()) return nullptr;
    for (auto& p : profiles) if (p.id == id) return &p;
    return nullptr;
}

Profile& Store::create(const std::string& name) {
    Profile p;
    long long t = wallTime();
    int n = 0;
    do { p.id = "u" + std::to_string(t) + "_" + std::to_string(n++); } while (find(p.id));
    p.name = sanitizeName(name);
    if (p.name.empty()) p.name = "Player";
    p.avatar = (int)(profiles.size() % 8);
    p.created = t;
    profiles.push_back(p);
    return profiles.back();
}

void Store::remove(const std::string& id) {
    for (size_t i = 0; i < profiles.size(); i++) {
        if (profiles[i].id == id) { profiles.erase(profiles.begin() + (long)i); break; }
    }
    if (sys.lastProfile == id) sys.lastProfile.clear();
}

std::string Store::exportProfiles() {
    ensureDirs();
    char name[64];
    snprintf(name, sizeof(name), "export/profiles-%lld.cfg", wallTime());
    std::string p = pathOf(name);
    return writeAtomic(p, profilesText(profiles)) ? p : std::string();
}

int Store::importProfiles(std::string& msg) {
    std::string p = pathOf("import/profiles.cfg");
    std::vector<std::string> lines;
    if (!readLines(p, lines)) { msg = "Put a profiles file at " + p + " first."; return 0; }
    std::vector<Profile> in;
    parseProfiles(lines, in);
    int added = 0, updated = 0;
    for (auto& q : in) {
        Profile* cur = find(q.id);
        if (cur) { *cur = q; updated++; }
        else { profiles.push_back(q); added++; }
    }
    save();
    msg = "Imported " + std::to_string(added) + " new and updated " + std::to_string(updated) + " profiles.";
    return added + updated;
}

void Store::resetAll() {
    unlink(pathOf("system.cfg").c_str());
    unlink(pathOf("profiles.cfg").c_str());
    profiles.clear();
    sys = SystemConfig();
    loadedVersion = 0;
}

static unsigned long long dirBytes(const std::string& d, int depth) {
    unsigned long long total = 0;
    DIR* dir = opendir(d.c_str());
    if (!dir) return 0;
    struct dirent* e;
    while ((e = readdir(dir)) != nullptr) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        std::string p = d + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth > 0) total += dirBytes(p, depth - 1); }
        else total += (unsigned long long)st.st_size;
    }
    closedir(dir);
    return total;
}

unsigned long long Store::dataBytes() const { return dirBytes(DIR_PATH, 2); }

} // namespace as5
