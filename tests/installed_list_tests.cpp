// Host-side self-checks for games.json and the autorun script copy.
// Built and run by ci/build.sh on the CI machine (not on the console):
//   installed_list_tests <games.json written by the autorun script> <autorun script>
#include "installed_list.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace as5;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const std::string HEAD = "{\"format\":\"as5-games-v1\",\"source\":\"Torbinal\",\"games\":";
static const std::string TWO = HEAD + "[{\"title_id\":\"CUSA00419\",\"installed\":true},{\"title_id\":\"CUSA07402\",\"installed\":true}]}";
// The layout written by Po's example script.
static const std::string SPACED =
    "{\n  \"format\": \"as5-games-v1\",\n  \"source\": \"Torbinal\",\n  \"games\": [\n"
    "    {\"title_id\": \"CUSA00419\", \"installed\": true},\n    {\"title_id\": \"CUSA07402\", \"installed\": true}\n  ]\n}\n";

static void put(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "wb");
    if (f) { fwrite(text.data(), 1, text.size(), f); fclose(f); }
}
static std::string get(const std::string& path) {
    std::string raw, err;
    installed::readFile(path, raw, err);
    return raw;
}

static void testParse() {
    installed::List a, b;
    std::string err;
    CHECK(installed::parse(TWO, a, err) && a.titles.size() == 2 && a.source == "Torbinal" && a.stamp != 0);
    CHECK(installed::parse(SPACED, b, err) && b.titles.size() == 2);
    CHECK(a.stamp == b.stamp);   // spacing alone is not a change
    // every cut-off version of both layouts is refused
    size_t accepted = 0;
    for (size_t i = 0; i < TWO.size(); i++) if (installed::parse(TWO.substr(0, i), b, err)) accepted++;
    for (size_t i = 0; i + 1 < SPACED.size(); i++) if (installed::parse(SPACED.substr(0, i), b, err)) accepted++;
    CHECK(accepted == 0);
    CHECK(!installed::parse("", b, err));
    CHECK(!installed::parse("[]", b, err));
    CHECK(!installed::parse(TWO + TWO, b, err));
    CHECK(!installed::parse("{\"format\":\"other\",\"source\":\"x\",\"games\":[]}", b, err));
    CHECK(!installed::parse(HEAD + "5}", b, err));
    // an app.db export has no source and must not count as installed
    CHECK(!installed::parse("{\"format\":\"as5-games-v1\",\"games\":[{\"title_id\":\"CUSA00001\",\"installed\":true}]}", b, err));
    CHECK(installed::parse(HEAD + "[]}", b, err) && b.titles.empty() && b.stamp != 0);
    CHECK(!installed::parse(HEAD + "[{\"title_id\":\"NOPE\"},5]}", b, err));
    CHECK(installed::parse(HEAD + "[{\"title_id\":\"NOPE\"},{\"title_id\":\"CUSA00001\"},{\"title_id\":\"CUSA00001\"},"
                                  "{\"title_id\":\"CUSA00002\",\"installed\":false}]}", b, err) &&
          b.titles.size() == 1 && b.titles[0].id == "CUSA00001" && b.skipped == 2);
}

static void testPoll() {
    installed::List l;
    std::string note;
    CHECK(installed::poll(TWO, TWO, 0, l, note) == installed::POLL_NEW);
    unsigned long long loaded = l.stamp;
    CHECK(installed::poll(TWO, TWO, loaded, l, note) == installed::POLL_SAME);
    CHECK(installed::poll(SPACED, SPACED, loaded, l, note) == installed::POLL_SAME);
    CHECK(installed::poll(TWO.substr(0, 60), TWO, loaded, l, note) == installed::POLL_BAD);          // growing
    CHECK(installed::poll(TWO.substr(0, 60), TWO.substr(0, 60), loaded, l, note) == installed::POLL_BAD);
    std::string one = HEAD + "[{\"title_id\":\"CUSA00419\",\"installed\":true}]}";
    CHECK(installed::poll(one, one, loaded, l, note) == installed::POLL_NEW);                        // a game was deleted
}

static void testScript(const std::string& dir, const std::string& real) {
    std::string note, tor = dir + "/torbinal", dst = tor + "/autorun/NGLN00001.lua", src = dir + "/bundled.lua";
    CHECK(installed::scriptVersion(get(real)) > 1);
    CHECK(installed::installScript(real, tor, note) == installed::SCRIPT_NO_TORBINAL);
    CHECK(access(tor.c_str(), F_OK) != 0);   // no folder is made for a missing Torbinal
    mkdir(tor.c_str(), 0777);
    CHECK(installed::installScript(real, tor, note) == installed::SCRIPT_INSTALLED && get(dst) == get(real));
    CHECK(access((dst + ".tmp").c_str(), F_OK) != 0);
    CHECK(installed::installScript(real, tor, note) == installed::SCRIPT_CURRENT);
    put(dst, "-- AS5-AUTORUN-SCRIPT v1\nthe first test build's script\n");
    CHECK(installed::installScript(real, tor, note) == installed::SCRIPT_UPDATED && get(dst) == get(real));
    put(src, "-- AS5-AUTORUN-SCRIPT v900\nnew\n");
    CHECK(installed::installScript(src, tor, note) == installed::SCRIPT_UPDATED && get(dst) == get(src));
    CHECK(installed::installScript(real, tor, note) == installed::SCRIPT_CURRENT && get(dst) == get(src));   // no downgrade
    put(dst, "-- someone else's script\n");
    CHECK(installed::installScript(src, tor, note) == installed::SCRIPT_FOREIGN && get(dst) == "-- someone else's script\n");
    put(dst, "");
    CHECK(installed::installScript(src, tor, note) == installed::SCRIPT_FOREIGN);
    CHECK(installed::installScript(dir + "/missing.lua", tor, note) == installed::SCRIPT_FAILED);
}

int main(int argc, char** argv) {
    if (argc != 3) { printf("usage: installed_list_tests games.json script.lua\n"); return 2; }
    char tmpl[] = "/tmp/as5listtestXXXXXX";
    char* dir = mkdtemp(tmpl);
    if (!dir) { printf("mkdtemp failed\n"); return 2; }
    testParse();
    testPoll();
    testScript(dir, argv[2]);
    // what the Lua script really wrote is what AS5 reads
    installed::List l;
    std::string err;
    CHECK(installed::parse(get(argv[1]), l, err) && l.titles.size() == 3 && l.titles[0].id == "CUSA00419");
    CHECK(!installed::readFile(std::string(dir) + "/none.json", err, err));
    printf("installed list self-checks: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
