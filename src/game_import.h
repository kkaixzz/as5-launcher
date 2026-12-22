#pragma once
#include "apps.h"
#include <map>

extern const char* const GAME_JSON_PATH;   // /data/AS5/library/games.json

// Adds the installed titles of games.json to `out`. `valid` is false when the
// file is missing, incomplete or not proof of installation; `out` is then unchanged.
// Returns the number of titles in the file (0 is a valid, empty list).
int importGameJson(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& sizes, std::string& note, bool& valid);

// Stamp of the last valid games.json a scan used, 0 before the first one.
unsigned long long gameJsonStamp();
