#pragma once
// RAWG game database on the console: the user's own API key file, a response
// cache, artwork downloads and one background request at a time.
// Optional: the My games library works fully without it. The parts that need
// no console APIs (URLs, key checks, parsing) are in rawg_core.
//
// The key is typed by the user in Settings > Network and kept in
// /data/AS5/rawg/api.key on the console only. That file is plain text: anyone
// who can read the console's files can read it. AS5 never shows the key on
// screen and never writes it to a log; cached answers are scrubbed of it.
// RAWG has no PS4 title IDs, so nothing here ever returns or fills one.
#include <string>
#include <vector>
#include "rawg_core.h"

namespace as5 {
namespace rawg {

bool hasKey();
std::string keyStatus();                                   // maskedKey(): never any character of the key
bool saveKey(const std::string& key, std::string& error);  // validates, then writes the key file
bool removeKey(std::string& error);

enum Kind { NONE = 0, TEST = 1, SEARCH = 2, DETAILS = 3 };

struct Result {
    int kind = NONE;
    bool ok = false;
    bool fromCache = false;
    std::string error;                     // readable, never contains the key
    std::vector<SearchHit> hits;           // SEARCH
    Details details;                       // DETAILS
    std::string coverRel, backgroundRel;   // DETAILS: downloaded artwork, relative to /data/AS5 ("" if none)
    std::string artNote;                   // DETAILS: why artwork is missing, when it is
};

// One request at a time, on a worker thread. start* return false with a
// readable `error` (no key, already busy, ...). Poll takeResult every frame.
bool busy();
bool startTest(std::string& error);
bool startSearch(const std::string& query, std::string& error);
bool startDetails(long long id, std::string& error);   // also downloads cover and background
bool takeResult(int kind, Result& out);                // true once for each finished request of `kind`

int clearCache();   // number of cached answers removed (artwork is kept)

} // namespace rawg
} // namespace as5
