// Read-only import of games.json, the list of installed titles.
// This never enumerates protected console directories or changes console data.
#include "game_import.h"
#include "installed_list.h"
#include "sandbox.h"
#include <atomic>

const char* const GAME_JSON_PATH = "/data/AS5/library/games.json";
static std::atomic<unsigned long long> s_stamp{0};

unsigned long long gameJsonStamp() { return s_stamp; }

int importGameJson(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& sizes, std::string& note, bool& valid) {
    valid = false;
    // /user/app itself is the better answer: an old games.json must not hide a
    // new game or keep a deleted one.
    if (sandbox::outside()) { note = "not needed, /user/app is read directly (" + sandbox::note() + ")"; return 0; }
    std::string raw, error;
    as5::installed::List list;
    if (!as5::installed::readFile(GAME_JSON_PATH, raw, note)) { note += "; direct access: " + sandbox::note(); return 0; }
    if (!as5::installed::parse(raw, list, error)) { note = error + "; direct access: " + sandbox::note(); return 0; }
    for (const auto& t : list.titles) {
        AppEntry* e = nullptr;
        for (auto& a : out) if (a.id == t.id) { e = &a; break; }
        if (!e) { out.push_back(AppEntry()); e = &out.back(); e->id = t.id; }
        if (e->name.empty()) e->name = t.name;
        if (e->category.empty()) e->category = t.category;
        if (e->version.empty()) e->version = t.version;
        e->installedVerified = true;
        if (t.size) sizes[t.id] = t.size;
    }
    valid = true;
    s_stamp = list.stamp;
    note = std::to_string(list.titles.size()) + " installed title(s) from " + list.source + ", " +
           std::to_string(list.skipped) + " invalid/disabled row(s); direct access: " + sandbox::note();
    return (int)list.titles.size();
}
