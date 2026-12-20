#pragma once
// RAWG game database: the parts that need no console APIs (URLs, key checks,
// response parsing, error texts). tests/rawg_tests.cpp builds and checks this
// on a PC in CI. The network, the key file and the cache are in rawg.cpp.
//
// RAWG is optional. AS5's own game library works fully without it.
// RAWG does not give PS4 title IDs (CUSA...), so nothing here returns one and
// AS5 never fills a title ID from RAWG data.
// No API key is part of AS5: the user types their own in Settings > Network.
#include <string>
#include <vector>

namespace as5 {
namespace rawg {

struct SearchHit {
    long long id = 0;
    std::string name, released, image;   // image: RAWG background_image URL
};

struct Details {
    long long id = 0;
    std::string name, description, released;
    std::string image, imageAdditional;   // background_image, background_image_additional
    std::string genres, developers, publishers;   // comma separated
};

// Letters and digits, 20 to 64 characters. `error` is one sentence for the user
// and never contains the key.
bool validKey(const std::string& key, std::string& error);

std::string urlEncode(const std::string& s);
std::string testUrl(const std::string& key);                               // one tiny request
std::string searchUrl(const std::string& query, const std::string& key);   // PS4 games only
std::string detailsUrl(long long id, const std::string& key);

bool parseSearch(const std::string& body, std::vector<SearchHit>& out, std::string& error);
bool parseDetails(const std::string& body, Details& out, std::string& error);

// Readable text for a failed request. httpCode 0 = no HTTP answer.
std::string httpError(int httpCode, const std::string& transportError);

std::string stripHtml(const std::string& html);

// Only RAWG's own image host over https is fetched.
bool imageUrlAllowed(const std::string& url);
// RAWG's resize service, so a cover is a few hundred KB instead of several MB.
std::string resizedImageUrl(const std::string& url, int width);

// Removes every copy of `key` from `text` (for error messages and logs).
std::string scrub(const std::string& text, const std::string& key);
// "Saved (32 characters, hidden)": never any character of the key.
std::string maskedKey(const std::string& key);

unsigned long long hash64(const std::string& s);

} // namespace rawg
} // namespace as5
