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
    std::string metaDir;   // folder holding param.sfo
    std::string bgPath;    // pic1.png / pic0.png when present
    std::string iconPath;  // icon0.png when present
    std::string category;  // param.sfo CATEGORY (gd, gde, gp after an update, ...)
    std::string version;   // param.sfo APP_VER
    unsigned long long sizeBytes = 0;   // app and patch packages when readable
    int tab = 0;           // titles::Tab shown in, set by app.cpp (default or the user's choice)
    bool game = false;     // the default tab is Games
    bool installedVerified = false; // found by a scan of the console
    Image icon;            // empty -> AS5 fallback tile
};

struct Library {
    std::vector<AppEntry> games;   // default tab Games
    std::vector<AppEntry> media;   // everything else
    std::string source;            // where the titles were found, or what went wrong
    unsigned long long totalBytes = 0;
    bool fromCache = false;
    bool readable = false;         // /user/app could be listed
    int hidden = 0;                // folders that were not listed (reasons in detect.log)
    // One {place, result} pair per step of the scan (Settings > Storage). The
    // full report is /data/AS5/detect.log.
    std::vector<std::pair<std::string, std::string>> report;
};

typedef void (*ProgressFn)(int done, int total);
void scanLibrary(Library& lib, ProgressFn fn);
bool loadLibraryCache(Library& lib, ProgressFn fn);   // fast start from /data/AS5/library.cache
bool saveLibraryCache(const Library& lib);
