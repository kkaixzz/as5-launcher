// Host-side self-checks for the AS5 user library core and the JSON reader.
// Built and run by ci/build.sh on the CI machine (not on the console):
//   c++ -std=gnu++17 -Isrc tests/library_tests.cpp src/library_core.cpp src/json_mini.cpp
// Exits non-zero when any check fails, which fails the CI build.
#include "library_core.h"
#include "json_mini.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <sys/stat.h>

using namespace as5;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static lib::Game makeGame(const char* id, const char* name, const char* ver) {
    lib::Game g;
    g.titleId = id;
    g.name = name;
    g.version = ver;
    g.region = lib::REGION_EUR;
    g.added = 1700000000;
    return g;
}

static void testTitleIds() {
    std::string out, err;
    CHECK(lib::normalizeTitleId("CUSA00001", out, err) && out == "CUSA00001");
    CHECK(lib::normalizeTitleId("cusa07402", out, err) && out == "CUSA07402");
    CHECK(lib::normalizeTitleId("  ppsa01234 ", out, err) && out == "PPSA01234");
    CHECK(lib::normalizeTitleId("PLAS12345", out, err) && out == "PLAS12345");
    CHECK(!lib::normalizeTitleId("", out, err) && !err.empty());
    CHECK(!lib::normalizeTitleId("CUSA0001", out, err));      // 4 digits
    CHECK(!lib::normalizeTitleId("CUSA000011", out, err));    // 6 digits
    CHECK(!lib::normalizeTitleId("CUS100001", out, err));     // digit among the letters
    CHECK(!lib::normalizeTitleId("CUSA0000A", out, err));     // letter among the digits
    CHECK(!lib::normalizeTitleId("CUSA-0001", out, err));
    CHECK(!lib::normalizeTitleId("CU SA0001", out, err));
}

static void testVersions() {
    std::string err;
    CHECK(lib::validVersion("01.00", err));
    CHECK(lib::validVersion("1.05", err));
    CHECK(lib::validVersion("01.000.002", err));
    CHECK(lib::validVersion(" 1.10 ", err));
    CHECK(!lib::validVersion("", err));
    CHECK(!lib::validVersion("1", err));
    CHECK(!lib::validVersion("1.", err));
    CHECK(!lib::validVersion(".1", err));
    CHECK(!lib::validVersion("1..0", err));
    CHECK(!lib::validVersion("v1.00", err));
    CHECK(!lib::validVersion("1.0a", err));
    CHECK(!lib::validVersion("1.2.3.4", err));
    CHECK(!lib::validVersion("1234.00", err));
}

static void testOtherValidators() {
    std::string err;
    CHECK(lib::validReleaseDate("", err));
    CHECK(lib::validReleaseDate("2016", err));
    CHECK(lib::validReleaseDate("2016-05", err));
    CHECK(lib::validReleaseDate("2016-05-10", err));
    CHECK(!lib::validReleaseDate("2016-13-01", err));
    CHECK(!lib::validReleaseDate("10/05/2016", err));
    CHECK(lib::validArtworkName("cover.png", err));
    CHECK(lib::validArtworkName("My_Game-bg.JPG", err));
    CHECK(!lib::validArtworkName("../profiles.cfg", err));
    CHECK(!lib::validArtworkName("dir/cover.png", err));
    CHECK(!lib::validArtworkName(".hidden.png", err));
    CHECK(!lib::validArtworkName("cover.gif", err));
    CHECK(lib::regionFromName("jpn") == lib::REGION_JPN);
    CHECK(lib::regionFromName("Mars") == -1);
}

static void testDuplicates() {
    lib::Library l;
    std::string err;
    CHECK(l.add(makeGame("CUSA00001", "Game One", "01.00"), err) == lib::Library::ADDED);
    CHECK(l.add(makeGame("cusa00001", "Same game, lower case", "01.05"), err) == lib::Library::DUPLICATE);
    CHECK(!err.empty());
    CHECK(l.games.size() == 1);
    CHECK(l.add(makeGame("CUSA0001", "Bad ID", "01.00"), err) == lib::Library::INVALID);
    CHECK(l.add(makeGame("CUSA00002", "", "01.00"), err) == lib::Library::INVALID);
    CHECK(l.add(makeGame("CUSA00002", "No version", ""), err) == lib::Library::INVALID);
    CHECK(l.games.size() == 1);
    // merge copies filled fields onto the one existing entry
    lib::Game m = makeGame("CUSA00001", "", "01.05");
    m.developer = "Studio";
    CHECK(l.merge(m));
    CHECK(l.games.size() == 1 && l.games[0].version == "01.05" && l.games[0].name == "Game One" && l.games[0].developer == "Studio");
    // an edit can't take another entry's title ID
    CHECK(l.add(makeGame("CUSA00002", "Game Two", "1.00"), err) == lib::Library::ADDED);
    lib::Game e = l.games[1];
    e.titleId = "CUSA00001";
    CHECK(!l.update("CUSA00002", e, err));
    e.titleId = "cusa00003";
    CHECK(l.update("CUSA00002", e, err) && l.find("CUSA00003") && !l.find("CUSA00002"));
    CHECK(l.remove("CUSA00003") && l.games.size() == 1);
}

static void testRoundTrip() {
    lib::Library a;
    std::string err;
    lib::Game g = makeGame("CUSA07402", "Name with = and | signs", "01.09");
    g.description = "Line one\nLine two with a back\\slash";
    g.developer = "Dev";
    g.publisher = "Pub";
    g.releaseDate = "2017-02-28";
    g.genres = "Action, RPG";
    g.coverFile = "artwork/cover.png";
    g.rawgId = 3498;
    g.rawgName = "RAWG name";
    g.rawgCover = "artwork/rawg/3498_cover.jpg";
    g.extra.push_back(std::make_pair(std::string("future_field"), std::string("kept")));
    CHECK(a.add(g, err) == lib::Library::ADDED);
    CHECK(a.add(makeGame("PPSA00002", "Second", "1.00"), err) == lib::Library::ADDED);
    std::string text = a.serialize();
    lib::Library b;
    CHECK(b.parse(text, err));
    CHECK(b.games.size() == 2);
    const lib::Game* r = b.find("CUSA07402");
    CHECK(r != nullptr);
    if (r) {
        CHECK(r->name == g.name && r->version == "01.09" && r->region == lib::REGION_EUR);
        CHECK(r->description == g.description);
        CHECK(r->releaseDate == g.releaseDate && r->genres == g.genres);
        CHECK(r->coverFile == g.coverFile && r->rawgId == 3498 && r->rawgCover == g.rawgCover);
        CHECK(r->added == 1700000000);
        CHECK(r->extra.size() == 1 && r->extra[0].first == "future_field" && r->extra[0].second == "kept");
    }
    CHECK(b.serialize() == text);
    // damaged entries are skipped, not fatal; unsafe artwork paths are dropped
    std::string damaged = "as5-library-format=1\n[game]\ntitle_id=NOPE\nname=x\n[game]\ntitle_id=CUSA00009\nname=Ok\nversion=1.00\ncover_file=../../system.cfg\n";
    lib::Library c;
    CHECK(c.parse(damaged, err) && c.games.size() == 1 && c.dropped == 1 && c.games[0].coverFile.empty());
    CHECK(!c.parse("just some text", err));
}

static void testFilesAndAccounts(const std::string& dir) {
    std::string err;
    CHECK(lib::accountFileName("u1797781059_0") == "u1797781059_0.lib");
    CHECK(lib::accountFileName("../../evil") == "evil.lib");
    CHECK(lib::accountFileName("") == "default.lib");
    std::string pa = dir + "/" + lib::accountFileName("u1_0");
    std::string pb = dir + "/" + lib::accountFileName("u2_0");
    lib::Library a, b;
    CHECK(a.add(makeGame("CUSA00001", "Only in A", "01.00"), err) == lib::Library::ADDED);
    CHECK(b.add(makeGame("CUSA00002", "Only in B", "01.00"), err) == lib::Library::ADDED);
    CHECK(b.add(makeGame("CUSA00001", "Same ID, other account", "02.00"), err) == lib::Library::ADDED);
    CHECK(a.save(pa, err));
    CHECK(b.save(pb, err));
    lib::Library la, lb;
    CHECK(la.load(pa, err) && la.loadedFrom == "main");
    CHECK(lb.load(pb, err));
    CHECK(la.games.size() == 1 && la.find("CUSA00001") && la.find("CUSA00001")->name == "Only in A");
    CHECK(!la.find("CUSA00002"));
    CHECK(lb.games.size() == 2 && lb.find("CUSA00001")->version == "02.00");
    // second save keeps the previous good file as .bak
    CHECK(la.add(makeGame("CUSA00005", "Added later", "1.00"), err) == lib::Library::ADDED);
    CHECK(la.save(pa, err));
    CHECK(access((pa + ".bak").c_str(), F_OK) == 0);
    CHECK(access((pa + ".tmp").c_str(), F_OK) != 0);
    // a damaged main file falls back to the backup
    FILE* f = fopen(pa.c_str(), "wb");
    if (f) { fputs("garbage", f); fclose(f); }
    lib::Library rec;
    CHECK(rec.load(pa, err) && rec.loadedFrom == "backup" && rec.games.size() == 1);
    // saving over a damaged main file must not replace the good backup
    CHECK(rec.save(pa, err));
    lib::Library bak;
    std::string bakText;
    CHECK(lib::readFile(pa + ".bak", bakText, 1 << 20) && bak.parse(bakText, err) && bak.games.size() == 1);
    // no file yet: empty library, not an error
    lib::Library none;
    CHECK(none.load(dir + "/missing.lib", err) && none.games.empty() && none.loadedFrom.empty());
}

static void testStatus() {
    CHECK(lib::decideStatus(false, true, true) == lib::ST_ADDED);        // never Installed before a check
    CHECK(lib::decideStatus(false, false, false) == lib::ST_ADDED);
    CHECK(lib::decideStatus(true, false, false) == lib::ST_UNVERIFIED);  // source unavailable
    CHECK(lib::decideStatus(true, true, false) == lib::ST_NOT_INSTALLED);
    CHECK(lib::decideStatus(true, true, true) == lib::ST_INSTALLED);
    CHECK(strcmp(lib::statusName(lib::ST_UNVERIFIED), "Installation Unverified") == 0);
}

static void testJson() {
    json::Value v;
    std::string err;
    const char* sample = "{\"count\": 2, \"results\": [ {\"id\": 3498, \"name\": \"Grand \\u00c9 \\\"Five\\\"\", \"released\": \"2013-09-17\","
                         " \"background_image\": null, \"genres\": [{\"name\": \"Action\"}], \"rating\": 4.47 } ], \"next\": null }";
    CHECK(json::parse(sample, v, err));
    CHECK(v.num("count") == 2.0);
    const json::Value* res = v.get("results");
    CHECK(res && res->type == json::Value::ARR && res->arr.size() == 1);
    if (res && !res->arr.empty()) {
        const json::Value& g = res->arr[0];
        CHECK(g.num("id") == 3498.0);
        CHECK(g.str("name") == "Grand \xC3\x89 \"Five\"");
        CHECK(g.str("background_image").empty());
        CHECK(g.get("genres") && g.get("genres")->arr.size() == 1);
    }
    CHECK(!json::parse("{\"a\": [1, 2", v, err));
    CHECK(!json::parse("{\"a\": 1} trailing", v, err));
    std::string deep(200, '[');
    CHECK(!json::parse(deep, v, err));
    CHECK(json::parse("{\"e\": \"\\ud83d\\ude00\"}", v, err) && v.str("e") == "\xF0\x9F\x98\x80");
}

int main() {
    char tmpl[] = "/tmp/as5libtestXXXXXX";
    char* dir = mkdtemp(tmpl);
    if (!dir) { printf("mkdtemp failed\n"); return 2; }
    testTitleIds();
    testVersions();
    testOtherValidators();
    testDuplicates();
    testRoundTrip();
    testFilesAndAccounts(dir);
    testStatus();
    testJson();
    printf("library self-checks: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
