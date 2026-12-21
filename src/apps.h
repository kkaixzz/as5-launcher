#pragma once
// Installed-title discovery. Only REAL titles found on the console are listed;
// AS5 never bundles or invents games. Art is read from the console at runtime.
#include <stdint.h>
#include <string>
#include <utility>
#include <vector>
#include "gfx.h"

struct AppEntry {
    std::string id;        // e.g. CUSA00001
    std::string name;      // display title (param.sfo TITLE)
    std::string metaDir;   // folder holding param.sfo / icon0.png
    std::string bgPath;    // pic1.png / pic0.png when present
    std::string iconPath;  // icon0.png when present
    std::string category;  // param.sfo CATEGORY (gd, gde, ...)
    std::string version;   // param.sfo APP_VER
    unsigned long long sizeBytes = 0;   // app.pkg + patch.pkg when readable
    bool game = false;     // true for games, false for apps / media
    bool installedVerified = false; // explicitly listed in /user/app by the read-only FTP bridge
    Image icon;            // empty -> AS5 fallback tile
};

struct Library {
    std::vector<AppEntry> games;
    std::vector<AppEntry> media;
    std::string source;
    unsigned long long totalBytes = 0;
    bool fromCache = false;
    int hidden = 0;        // patches and add-ons skipped
    // Detection report of the scan that produced this list: one {place, result}
    // pair per source (Settings > Storage). The full report is /data/AS5/detect.log.
    std::vector<std::pair<std::string, std::string>> report;
};

typedef void (*ProgressFn)(int done, int total);
void scanLibrary(Library& lib, ProgressFn fn);
bool loadLibraryCache(Library& lib, ProgressFn fn);   // fast start from /data/AS5/library.cache
bool saveLibraryCache(const Library& lib);
std::string testAppDatabase();
