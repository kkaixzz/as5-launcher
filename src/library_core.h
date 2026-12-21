#pragma once
// AS5 user game library: games a user adds by hand (name, PS4 title ID,
// installed version, region, optional details and artwork).
// Plain C++ with no console APIs, so tests/library_tests.cpp builds and checks
// it on a PC in CI.
//
// Storage: one file per AS5 account, /data/AS5/library/<account id>.lib, in a
// versioned key=value text format (as5-library-format). A save writes
// <file>.tmp and renames it over the file; the previous good file is kept as
// <file>.bak and is read when the main file is missing or damaged. Keys this
// build does not know are kept and written back, so a file from a newer build
// loses nothing.
//
// What the user typed is stored. What the console reports (installed or not,
// the console's own APP_VER) is worked out at run time and never stored here.
#include <stdint.h>
#include <string>
#include <utility>
#include <vector>

namespace as5 {
namespace lib {

static const int LIBRARY_FORMAT = 1;

enum Region { REGION_USA, REGION_EUR, REGION_JPN, REGION_ASIA, REGION_KOR, REGION_OTHER, REGION_COUNT };
const char* regionName(int r);
int regionFromName(const std::string& s);   // -1 when unknown

struct Game {
    std::string titleId;          // normalised: 4 upper-case letters + 5 digits
    std::string name;
    std::string version;          // installed version as the user typed it
    int region = REGION_USA;
    std::string description, developer, publisher, releaseDate, genres;
    std::string coverFile;        // custom cover, relative to /data/AS5 (artwork/<name>)
    std::string backgroundFile;   // custom background, relative to /data/AS5
    long long rawgId = 0;         // 0 = not linked to RAWG
    std::string rawgName;
    std::string rawgCover;        // RAWG artwork in the local cache, relative to /data/AS5
    std::string rawgBackground;
    long long added = 0, edited = 0;   // unix time
    std::vector<std::pair<std::string, std::string>> extra;   // keys from newer builds
};

// Validation: true when valid, otherwise `error` is one sentence for the user.
bool normalizeTitleId(const std::string& in, std::string& out, std::string& error);
bool validVersion(const std::string& in, std::string& error);
bool validReleaseDate(const std::string& in, std::string& error);   // "", YYYY, YYYY-MM or YYYY-MM-DD
bool validArtworkName(const std::string& in, std::string& error);   // a file name inside /data/AS5/artwork
std::string cleanText(const std::string& s, size_t maxLen);         // drops control characters, trims

class Library {
public:
    std::vector<Game> games;
    int loadedFormat = 0;
    std::string loadedFrom;       // "" (no file yet), "main" or "backup"
    int dropped = 0;              // damaged entries skipped by the last parse

    enum AddResult { ADDED, DUPLICATE, INVALID };

    int indexOf(const std::string& titleId) const;   // -1 when absent
    Game* find(const std::string& titleId);
    // Adds `g`. One entry per title ID: a duplicate is refused, never added twice.
    AddResult add(const Game& g, std::string& error);
    // Copies every non-empty field of `g` onto the entry with the same title ID.
    bool merge(const Game& g);
    // Replaces entry `oldTitleId` with `g`; refused when g's title ID belongs to another entry.
    bool update(const std::string& oldTitleId, const Game& g, std::string& error);
    bool remove(const std::string& titleId);

    std::string serialize() const;
    bool parse(const std::string& text, std::string& error);
    // Reads `path`, or `path`.bak when the main file is missing or damaged.
    // No file at all is not an error (an empty library).
    bool load(const std::string& path, std::string& error);
    // Keeps the current file as .bak when it is valid, then writes .tmp and renames it.
    bool save(const std::string& path, std::string& error) const;
};

std::string accountFileName(const std::string& accountId);   // safe file name for an account id
bool ensureDir(const std::string& path);
bool readFile(const std::string& path, std::string& out, size_t maxBytes);
bool writeFileAtomic(const std::string& path, const std::string& data);

// Installation status, worked out at run time and never stored.
enum InstallStatus { ST_ADDED, ST_INSTALLED, ST_NOT_INSTALLED, ST_UNVERIFIED };
const char* statusName(int s);
// checked: a verification pass has run for this entry since it was added or
// AS5 started. sourceUsable: the verification source answered with a usable
// list. found: the title ID was in that list. A source that is unavailable
// gives Installation Unverified, never Not Installed.
InstallStatus decideStatus(bool checked, bool sourceUsable, bool found);

} // namespace lib
} // namespace as5
