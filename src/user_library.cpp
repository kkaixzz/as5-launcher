// AS5 "My games" service: per-account library files and installation checks
// against the existing game scan. See user_library.h.
#include "user_library.h"
#include "app.h"
#include <stdio.h>
#include <map>

namespace as5 {
namespace mylib {

static const char* LIB_DIR = "/data/AS5/library";
static const char* DETECT_LOG = "/data/AS5/detect.log";

static lib::Library s_lib;
static bool s_bound = false;
static std::string s_owner;
static std::string s_loadErr;
static bool s_readOnly = false;       // damaged file without a usable backup: never overwrite it
static bool s_keptDamaged = false;    // loaded from .bak: the damaged main file was set aside
static std::map<std::string, bool> s_checked;   // title ID -> a check ran this session
static unsigned s_seenGen = 0;
static bool s_seenAny = false;

static std::string ownerKey() { return A.guestMode ? std::string("#guest") : A.profId; }

bool isGuestLibrary() { return A.guestMode || A.profId.empty(); }

static std::string fileFor(const std::string& accountId) {
    return std::string(LIB_DIR) + "/" + lib::accountFileName(accountId);
}

std::string absPath(const std::string& rel) { return "/data/AS5/" + rel; }

std::string loadError() {
    current();
    return s_loadErr;
}

// Paths, title IDs and results only: no account names (same rule as apps.cpp).
static void logLine(const std::string& s) {
    printf("[AS5 detect] %s\n", s.c_str());
    FILE* f = fopen(DETECT_LOG, "a");
    if (!f) return;
    fprintf(f, "%s\n", s.c_str());
    fclose(f);
}

static bool scanFresh() { return A.libReady && !A.lib.fromCache; }

lib::Library& current() {
    std::string k = ownerKey();
    if (s_bound && k == s_owner) return s_lib;
    s_bound = true;
    s_owner = k;
    s_lib = lib::Library();
    s_loadErr.clear();
    s_readOnly = false;
    s_keptDamaged = false;
    s_checked.clear();
    if (!isGuestLibrary()) {
        std::string err;
        if (!s_lib.load(fileFor(A.profId), err)) {
            s_loadErr = err + " AS5 will not overwrite it. Move or repair the file, then restart AS5.";
            s_readOnly = true;
        } else if (s_lib.loadedFrom == "backup") {
            s_loadErr = "Your library file was damaged, so AS5 loaded the last good copy (.bak). The damaged file is kept as .damaged when you next save.";
        } else if (s_lib.dropped > 0) {
            s_loadErr = std::to_string(s_lib.dropped) + " damaged entries in your library file were skipped. They stay in the file until you next save.";
        }
        printf("[AS5] My games: %d entries loaded (%s)\n", (int)s_lib.games.size(),
               s_lib.loadedFrom.empty() ? "no file yet" : s_lib.loadedFrom.c_str());
    }
    if (scanFresh()) {
        s_seenAny = true;
        s_seenGen = A.libGen;
        verifyAll("library opened");
    }
    return s_lib;
}

bool save(std::string& error) {
    current();
    if (isGuestLibrary()) return true;   // guest: kept in memory only
    if (s_readOnly) {
        error = "Nothing was saved, so the damaged library file is not overwritten. " + s_loadErr;
        return false;
    }
    lib::ensureDir("/data/AS5");
    if (!lib::ensureDir(LIB_DIR)) {
        error = "Couldn't create /data/AS5/library.";
        return false;
    }
    std::string path = fileFor(A.profId);
    if (s_lib.loadedFrom == "backup" && !s_keptDamaged) {
        std::string keep = path + ".damaged";
        rename(path.c_str(), keep.c_str());   // keep the unreadable file for inspection
        s_keptDamaged = true;
    }
    if (!s_lib.save(path, error)) {
        printf("[AS5] My games: save failed: %s\n", error.c_str());
        return false;
    }
    return true;
}

Check check(const std::string& titleId) {
    Check c;
    bool fresh = scanFresh();
    // Only the scanner's verified game list can authorize a game launch.
    // A matching media app or other registered title is not a verified game.
    bool usable = fresh && !A.games.empty();
    AppEntry* e = nullptr;
    if (fresh) {
        for (AppEntry* game : A.games) {
            if (game && game->id == titleId) { e = game; break; }
        }
    }
    bool checked = s_checked.find(titleId) != s_checked.end();
    c.status = lib::decideStatus(checked, usable, e != nullptr);
    c.source = A.lib.source.empty() ? std::string("AS5 game scan") : "AS5 game scan (" + A.lib.source + ")";
    if (c.status == lib::ST_INSTALLED && e) c.consoleVersion = e->version;
    switch (c.status) {
    case lib::ST_ADDED:
        c.why = "Not checked yet. AS5 checks when its game scan finishes, or choose Check installation.";
        break;
    case lib::ST_INSTALLED:
        c.why = "Found by the " + c.source + ".";
        break;
    case lib::ST_NOT_INSTALLED:
        c.why = "The " + c.source + " listed " + std::to_string(A.games.size()) + " games, and this title ID was not among them.";
        break;
    default:
        c.why = !fresh ? std::string("The game scan has not finished yet (only the saved list from the last start is loaded).")
                       : "The " + c.source + " found no titles at all, so AS5 can't tell whether this game is installed. Details: /data/AS5/detect.log.";
        break;
    }
    return c;
}

static void logCheck(const std::string& id, const Check& c, const char* reason) {
    std::string s = std::string("library check (") + reason + ") " + id + ": source=" + c.source +
                    ", result=" + lib::statusName(c.status);
    if (c.status == lib::ST_INSTALLED) s += ", console APP_VER=" + (c.consoleVersion.empty() ? std::string("not reported") : c.consoleVersion);
    logLine(s);
}

void verifyAll(const char* reason) {
    char b[200];
    snprintf(b, sizeof(b), "library verification (%s): %d entries, scan %s, %d titles listed", reason,
             (int)s_lib.games.size(), scanFresh() ? "finished" : "not finished", (int)A.all.size());
    logLine(b);
    for (const auto& g : s_lib.games) {
        s_checked[g.titleId] = true;
        logCheck(g.titleId, check(g.titleId), reason);
    }
}

void verifyOne(const std::string& titleId) {
    current();
    s_checked[titleId] = true;
    logCheck(titleId, check(titleId), "requested");
}

void forget(const std::string& titleId) { s_checked.erase(titleId); }

void onFrame() {
    if (!A.signedIn) return;
    lib::Library& L = current();
    if (!A.libReady) return;
    if (s_seenAny && s_seenGen == A.libGen) return;
    s_seenAny = true;
    s_seenGen = A.libGen;
    if (scanFresh()) verifyAll("game scan finished");
}

AppEntry* installedEntry(const std::string& titleId) {
    Check c = check(titleId);
    return c.status == lib::ST_INSTALLED ? findTitle(titleId) : nullptr;
}

void logLaunch(const std::string& titleId, const std::string& result) {
    logLine("library launch " + titleId + ": " + result);
}

} // namespace mylib
} // namespace as5
