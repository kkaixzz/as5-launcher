#pragma once
// The installed-games list (games.json) and the Torbinal autorun script that
// writes it. Plain C++ without console APIs, tested on the CI host by
// tests/installed_list_tests.cpp.
#include <string>
#include <vector>

namespace as5 {
namespace installed {

struct Title {
    std::string id, name, category, version;
    unsigned long long size = 0;
};

struct List {
    std::string source;            // who wrote the file, e.g. "Torbinal"
    std::vector<Title> titles;     // one entry per title ID
    int skipped = 0;               // malformed or disabled rows
    unsigned long long stamp = 0;  // changes with the titles, not with spacing or order; 0 = no list
};

bool readFile(const std::string& path, std::string& raw, std::string& error);

// Accepts only a complete as5-games-v1 file that names its source. Files from
// tools/export_games.py have no source: they copy app.db, which also lists
// titles that are not installed, so they can't say what is installed.
bool parse(const std::string& raw, List& out, std::string& error);

// One look at the file after launch: two reads a moment apart, and the stamp of
// the list AS5 already loaded. Differing reads mean it is still being written.
enum Poll { POLL_BAD, POLL_SAME, POLL_NEW };
Poll poll(const std::string& first, const std::string& second, unsigned long long loaded, List& out, std::string& note);

// Copies AS5's script to <torbinalDir>/autorun/NGLN00001.lua when it is missing
// or older. A file without AS5's marker belongs to the user and is never touched.
enum ScriptResult { SCRIPT_CURRENT, SCRIPT_INSTALLED, SCRIPT_UPDATED, SCRIPT_FOREIGN, SCRIPT_NO_TORBINAL, SCRIPT_FAILED };
int scriptVersion(const std::string& text);   // 0 = not an AS5 script
ScriptResult installScript(const std::string& bundled, const std::string& torbinalDir, std::string& note);

} // namespace installed
} // namespace as5
