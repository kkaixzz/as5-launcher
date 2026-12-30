#pragma once
// Rules for installed titles: what counts as installed, which tab a title starts
// in, and the tab choices the user made. Plain C++ with no console APIs, so
// tests/titles_tests.cpp checks it on the build machine.
#include <stddef.h>
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace titles {

enum Tab { TAB_GAMES, TAB_MEDIA, TAB_HOMEBREW, TAB_COUNT };
extern const char* const TAB_NAMES[TAB_COUNT];

bool validId(const std::string& id);   // 4 upper-case letters and 5 digits

// Text value of `key` in a param.sfo, "" when it is missing or the file is damaged.
std::string sfoText(const std::vector<uint8_t>& sfo, const char* key);
bool isSfo(const std::vector<uint8_t>& sfo);

// Why a title folder is not listed, "" when it is listed.
// folderRead: the folder could be opened. packages: number of .pkg files in it.
// The category never hides a title that has its package: an updated game reports
// "gp" (patch), and hiding those is what kept GTA V off the list.
std::string skipReason(const std::string& id, bool folderRead, int packages);

int defaultTab(const std::string& id, const std::string& category);

// The tab chosen for each moved title.
class Choices {
public:
    int get(const std::string& id, int otherwise) const;
    void set(const std::string& id, int tab);
    void clear() { m_tabs.clear(); }
    size_t size() const { return m_tabs.size(); }
    bool load(const std::string& path);   // false when there is no usable file
    bool save(const std::string& path, std::string& error) const;   // replaces the file in one step

private:
    std::map<std::string, int> m_tabs;
};

} // namespace titles
