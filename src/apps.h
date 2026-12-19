#pragma once
#include <string>
#include <vector>
#include "gfx.h"

struct AppEntry {
    std::string id;       // e.g. CUSA00001
    std::string name;     // display title
    std::string metaDir;  // /user/appmeta/<ID>
    std::string bgPath;   // pic1.png / pic0.png when present
    std::string category;
    Image icon;           // empty -> placeholder tile
};

struct Library {
    std::vector<AppEntry> games;
    std::vector<AppEntry> media;
    std::string source;
};

typedef void (*ProgressFn)(int done, int total);

void scanLibrary(Library& lib, ProgressFn fn);
