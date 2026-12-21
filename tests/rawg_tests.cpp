// Host-side self-checks for the RAWG layer (URLs, key checks, parsing, error
// texts). Built and run by ci/build.sh on the CI machine, not on the console:
//   c++ -std=gnu++17 -Isrc tests/rawg_tests.cpp src/rawg_core.cpp src/json_mini.cpp
// No network access and no real API key: the key below is a made-up test value.
#include "rawg_core.h"
#include <stdio.h>
#include <string>
#include <vector>

using namespace as5;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const std::string FAKE_KEY = "0123456789abcdef0123456789abcdef";   // not a real key

static void testKeys() {
    std::string err;
    CHECK(rawg::validKey(FAKE_KEY, err));
    CHECK(!rawg::validKey("", err) && !err.empty());
    CHECK(!rawg::validKey("short123", err));
    CHECK(!rawg::validKey("0123456789abcdef 0123456789abcdef", err));
    CHECK(!rawg::validKey("0123456789abcdef0123456789abcde&", err));
    CHECK(err.find("0123456789") == std::string::npos);   // the message never echoes the key
    std::string m = rawg::maskedKey(FAKE_KEY);
    CHECK(m.find("0123") == std::string::npos && m.find("cdef") == std::string::npos);
    CHECK(m.find("32") != std::string::npos);
    CHECK(rawg::maskedKey("") == "Not set");
    std::string s = rawg::scrub("GET https://api.rawg.io/api/games?key=" + FAKE_KEY + " failed", FAKE_KEY);
    CHECK(s.find(FAKE_KEY) == std::string::npos && s.find("[key hidden]") != std::string::npos);
}

static void testUrls() {
    CHECK(rawg::urlEncode("God of War: III") == "God%20of%20War%3A%20III");
    std::string u = rawg::searchUrl("the last of us", FAKE_KEY);
    CHECK(u.compare(0, 31, "https://api.rawg.io/api/games?s") == 0);
    CHECK(u.find("search=the%20last%20of%20us") != std::string::npos);
    CHECK(u.find("platforms=18") != std::string::npos);
    CHECK(u.find("key=" + FAKE_KEY) != std::string::npos);
    CHECK(rawg::detailsUrl(3498, FAKE_KEY) == "https://api.rawg.io/api/games/3498?key=" + FAKE_KEY);
    CHECK(rawg::testUrl(FAKE_KEY).find("page_size=1") != std::string::npos);
    CHECK(rawg::imageUrlAllowed("https://media.rawg.io/media/games/abc/abc123.jpg"));
    CHECK(!rawg::imageUrlAllowed("http://media.rawg.io/media/games/abc/abc123.jpg"));
    CHECK(!rawg::imageUrlAllowed("https://example.com/media/games/a.jpg"));
    CHECK(!rawg::imageUrlAllowed("https://media.rawg.io/media/../x.jpg"));
    CHECK(!rawg::imageUrlAllowed(""));
    CHECK(rawg::resizedImageUrl("https://media.rawg.io/media/games/abc/abc123.jpg", 640) ==
          "https://media.rawg.io/media/resize/640/-/games/abc/abc123.jpg");
    CHECK(rawg::resizedImageUrl("https://evil.example/x.jpg", 640).empty());
}

static void testParse() {
    std::vector<rawg::SearchHit> hits;
    std::string err;
    std::string body =
        "{\"count\":2,\"next\":null,\"results\":["
        "{\"id\":3498,\"name\":\"Grand Theft Auto V\",\"released\":\"2013-09-17\","
        "\"background_image\":\"https://media.rawg.io/media/games/456/456dea5e1c7e3cd07060c14e96612001.jpg\"},"
        "{\"id\":4,\"name\":\"No art\",\"released\":null,\"background_image\":null},"
        "{\"id\":0,\"name\":\"bad id\"},"
        "{\"id\":5,\"name\":\"Bad host\",\"background_image\":\"https://tracker.example/x.jpg\"}]}";
    CHECK(rawg::parseSearch(body, hits, err));
    CHECK(hits.size() == 3);
    if (hits.size() == 3) {
        CHECK(hits[0].id == 3498 && hits[0].name == "Grand Theft Auto V" && hits[0].released == "2013-09-17");
        CHECK(!hits[0].image.empty());
        CHECK(hits[1].image.empty() && hits[1].released.empty());   // missing artwork is fine
        CHECK(hits[2].image.empty());                                // other hosts are dropped
    }
    CHECK(!rawg::parseSearch("{\"error\":\"The key parameter is not provided\"}", hits, err));
    CHECK(err.find("key parameter") != std::string::npos);
    CHECK(!rawg::parseSearch("<html>oops", hits, err));
    CHECK(!rawg::parseSearch("", hits, err));

    rawg::Details d;
    std::string det =
        "{\"id\":3498,\"name\":\"Grand Theft Auto V\",\"description\":\"<p>Rockstar&#39;s game.</p>\","
        "\"description_raw\":\"Rockstar's game.\",\"released\":\"2013-09-17\","
        "\"background_image\":\"https://media.rawg.io/media/games/a/a.jpg\","
        "\"background_image_additional\":\"https://media.rawg.io/media/screenshots/b/b.jpg\","
        "\"genres\":[{\"id\":4,\"name\":\"Action\"},{\"id\":3,\"name\":\"Adventure\"}],"
        "\"developers\":[{\"name\":\"Rockstar North\"}],\"publishers\":[{\"name\":\"Rockstar Games\"}],"
        "\"platforms\":[{\"platform\":{\"id\":18,\"name\":\"PlayStation 4\"}}]}";
    CHECK(rawg::parseDetails(det, d, err));
    CHECK(d.id == 3498 && d.name == "Grand Theft Auto V");
    CHECK(d.description == "Rockstar's game.");
    CHECK(d.genres == "Action, Adventure");
    CHECK(d.developers == "Rockstar North" && d.publishers == "Rockstar Games");
    CHECK(!d.image.empty() && !d.imageAdditional.empty());
    CHECK(!rawg::parseDetails("{\"detail\":\"Not found.\"}", d, err));
    CHECK(err.find("Not found") != std::string::npos);
    // description only as HTML: paragraphs become a blank line
    CHECK(rawg::parseDetails("{\"id\":1,\"name\":\"X\",\"description\":\"<p>A &amp; B</p><p>C</p>\"}", d, err));
    CHECK(d.description == "A & B\n\nC");
    CHECK(d.genres.empty() && d.image.empty());
}

static void testErrors() {
    CHECK(rawg::httpError(401, "").find("did not accept") != std::string::npos);
    CHECK(rawg::httpError(429, "").find("limit") != std::string::npos);
    CHECK(rawg::httpError(503, "").find("503") != std::string::npos);
    CHECK(rawg::httpError(0, "").find("internet") != std::string::npos);
    CHECK(rawg::httpError(0, "sceHttpSendRequest failed").find("sceHttpSendRequest") != std::string::npos);
    CHECK(rawg::stripHtml("<b>Bold</b> text<br>next") == "Bold text\nnext");
}

int main() {
    testKeys();
    testUrls();
    testParse();
    testErrors();
    printf("RAWG self-checks: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
