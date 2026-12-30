// Checks for src/titles.cpp, run by ci/build.sh on the build machine.
// Exits non-zero when any check fails, which stops the build.
#include "titles.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void put(std::vector<uint8_t>& d, size_t at, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) d[at + i] = (uint8_t)(v >> (8 * i));
}

// A param.sfo with text entries, laid out like the console's.
static std::vector<uint8_t> makeSfo(const std::vector<std::pair<std::string, std::string>>& kv) {
    std::string keys, data;
    std::vector<uint32_t> ko, dof;
    for (const auto& e : kv) {
        ko.push_back((uint32_t)keys.size());
        dof.push_back((uint32_t)data.size());
        keys += e.first + '\0';
        data += e.second + '\0';
    }
    size_t keyTab = 20 + kv.size() * 16, dataTab = keyTab + keys.size();
    std::vector<uint8_t> d(dataTab + data.size());
    put(d, 0, 0x46535000u, 4);
    put(d, 4, 0x101, 4);
    put(d, 8, (uint32_t)keyTab, 4);
    put(d, 12, (uint32_t)dataTab, 4);
    put(d, 16, (uint32_t)kv.size(), 4);
    for (size_t i = 0; i < kv.size(); i++) {
        size_t e = 20 + i * 16;
        uint32_t len = (uint32_t)kv[i].second.size() + 1;
        put(d, e, ko[i], 2);
        put(d, e + 2, 0x0204, 2);
        put(d, e + 4, len, 4);
        put(d, e + 8, len, 4);
        put(d, e + 12, dof[i], 4);
    }
    memcpy(&d[keyTab], keys.data(), keys.size());
    memcpy(&d[dataTab], data.data(), data.size());
    return d;
}

static void testSfo() {
    std::vector<uint8_t> d = makeSfo({ { "APP_VER", "01.52" }, { "CATEGORY", "gp" }, { "TITLE", "Big Game" } });
    CHECK(titles::isSfo(d));
    CHECK(titles::sfoText(d, "TITLE") == "Big Game");
    CHECK(titles::sfoText(d, "CATEGORY") == "gp");
    CHECK(titles::sfoText(d, "APP_VER") == "01.52");
    CHECK(titles::sfoText(d, "APP").empty());
    CHECK(titles::sfoText(d, "MISSING").empty());
    for (size_t n = 0; n < d.size(); n++) {   // cut short anywhere: no crash
        std::vector<uint8_t> cut(d.begin(), d.begin() + (long)n);
        titles::sfoText(cut, "TITLE");
    }
    put(d, 12, 0xFFFFFFF0u, 4);
    CHECK(titles::sfoText(d, "TITLE").empty());
    CHECK(!titles::isSfo(std::vector<uint8_t>(40, 1)));
}

static void testRules() {
    CHECK(titles::validId("CUSA00419"));
    CHECK(!titles::validId("CUSA0041") && !titles::validId("cusa00419") && !titles::validId("CUSA0041X") && !titles::validId(""));
    // A title with its package is listed; the category is not even asked.
    CHECK(titles::skipReason("CUSA00419", true, 1).empty());
    CHECK(titles::skipReason("CUSA00419", false, 0).empty());
    CHECK(!titles::skipReason("CUSA00419", true, 0).empty());
    CHECK(!titles::skipReason("NGLN00001", true, 1).empty());
    CHECK(!titles::skipReason("addcont", true, 1).empty());
}

static void testTabs() {
    CHECK(titles::defaultTab("CUSA00419", "gd") == titles::TAB_GAMES);
    CHECK(titles::defaultTab("CUSA00419", "gp") == titles::TAB_GAMES);   // updated game
    CHECK(titles::defaultTab("CUSA00419", "") == titles::TAB_GAMES);
    CHECK(titles::defaultTab("CUSA00127", "gde") == titles::TAB_MEDIA);
    CHECK(titles::defaultTab("CUSA00127", "gpe") == titles::TAB_MEDIA);   // updated app
    CHECK(titles::defaultTab("NPXS20001", "gd") == titles::TAB_MEDIA);
    CHECK(titles::defaultTab("SLUS20001", "gd") == titles::TAB_GAMES);
    CHECK(titles::defaultTab("LAPY20001", "gd") == titles::TAB_HOMEBREW);
}

static void testChoices() {
    const std::string path = "tabs_test.cfg";
    unlink(path.c_str());
    titles::Choices c;
    std::string err;
    CHECK(!c.load(path) && c.size() == 0);
    CHECK(c.get("CUSA00419", titles::TAB_GAMES) == titles::TAB_GAMES);
    c.set("CUSA00419", titles::TAB_HOMEBREW);
    c.set("LAPY20001", titles::TAB_GAMES);
    c.set("CUSA00419", titles::TAB_MEDIA);
    c.set("bad", titles::TAB_MEDIA);
    c.set("CUSA00001", 9);
    CHECK(c.size() == 2);
    CHECK(c.save(path, err));
    titles::Choices d;   // AS5 started again
    CHECK(d.load(path) && d.size() == 2);
    CHECK(d.get("CUSA00419", titles::TAB_GAMES) == titles::TAB_MEDIA);
    CHECK(d.get("LAPY20001", titles::TAB_HOMEBREW) == titles::TAB_GAMES);
    CHECK(!d.save("no/such/folder/tabs.cfg", err) && !err.empty());
    FILE* f = fopen(path.c_str(), "wb");
    CHECK(f != nullptr);
    if (f) { fputs("as5-tabs 1\r\nCUSA00419 media\r\nCUSA00001 nowhere\nrubbish\n\n", f); fclose(f); }
    CHECK(d.load(path) && d.size() == 1);
    d.clear();
    CHECK(d.save(path, err) && c.load(path) && c.size() == 0);
    unlink(path.c_str());
}

int main() {
    testSfo();
    testRules();
    testTabs();
    testChoices();
    printf("titles_tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
