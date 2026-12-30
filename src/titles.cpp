// Rules for installed titles and their tabs. See titles.h.
#include "titles.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace titles {

const char* const TAB_NAMES[TAB_COUNT] = { "Games", "Media", "Homebrew" };
static const char* const TAB_KEYS[TAB_COUNT] = { "games", "media", "homebrew" };   // in the file
static const char* const FILE_HEAD = "as5-tabs 1";

bool validId(const std::string& id) {
    if (id.size() != 9) return false;
    for (int i = 0; i < 4; i++) if (id[i] < 'A' || id[i] > 'Z') return false;
    for (int i = 4; i < 9; i++) if (id[i] < '0' || id[i] > '9') return false;
    return true;
}

// ---- param.sfo ----
// Every offset read from the file is checked, so a damaged one gives "".
static uint32_t rd32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8) | ((uint32_t)d[o + 2] << 16) | ((uint32_t)d[o + 3] << 24);
}
static uint32_t rd16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8);
}

bool isSfo(const std::vector<uint8_t>& d) { return d.size() >= 20 && rd32(d, 0) == 0x46535000u; }

std::string sfoText(const std::vector<uint8_t>& d, const char* key) {
    if (!isSfo(d)) return std::string();
    size_t keyTab = rd32(d, 8), dataTab = rd32(d, 12), count = rd32(d, 16);
    if (count > 4096 || 20 + count * 16 > d.size()) return std::string();
    size_t klen = strlen(key);
    for (size_t i = 0; i < count; i++) {
        size_t e = 20 + i * 16;
        size_t kp = keyTab + rd16(d, e);
        if (kp + klen + 1 > d.size()) continue;
        if (memcmp(&d[kp], key, klen) != 0 || d[kp + klen] != 0) continue;
        uint32_t fmt = rd16(d, e + 2);
        if (fmt != 0x0204 && fmt != 0x0004) return std::string();   // a number
        size_t len = rd32(d, e + 4), dp = dataTab + rd32(d, e + 12);
        if (dp >= d.size() || len > d.size() - dp) return std::string();
        const char* s = (const char*)&d[dp];
        size_t n = 0;
        while (n < len && s[n] != '\0') n++;
        return std::string(s, n);
    }
    return std::string();
}

// ---- rules ----
std::string skipReason(const std::string& id, bool folderRead, int packages) {
    if (!validId(id)) return "the folder name is not a title ID";
    if (id == "NGLN00001") return "this is AS5 itself";
    // The folder is there but can't be opened: that says nothing against the title.
    if (folderRead && packages == 0) return "there is no .pkg file in its folder, so it is not installed";
    return std::string();
}

static bool startsWithAny(const std::string& s, const char* const* list, size_t n) {
    for (size_t i = 0; i < n; i++) if (s.compare(0, strlen(list[i]), list[i]) == 0) return true;
    return false;
}

int defaultTab(const std::string& id, const std::string& category) {
    // Store and disc IDs, and the IDs of PS1 and PS2 classics.
    static const char* const RETAIL[] = { "CUSA", "PLAS", "PCAS", "PCJS", "PLJS", "PLJM", "PCKS", "PLKS", "PCJM",
                                          "SLUS", "SLES", "SCUS", "SCES", "SLPS", "SLPM", "SCPS", "NPUB", "NPEB" };
    // Applications (video services, mini apps, ...) and the same after an update.
    static const char* const APPS[] = { "gda", "gdc", "gdd", "gde", "gdk", "gdl", "gpc", "gpd", "gpe", "gpk", "gpl" };
    if (id.compare(0, 4, "NPXS") == 0) return TAB_MEDIA;   // part of the system
    if (!startsWithAny(id, RETAIL, sizeof(RETAIL) / sizeof(RETAIL[0]))) return TAB_HOMEBREW;
    for (const char* c : APPS) if (category == c) return TAB_MEDIA;
    return TAB_GAMES;
}

// ---- choices ----
int Choices::get(const std::string& id, int otherwise) const {
    std::map<std::string, int>::const_iterator it = m_tabs.find(id);
    return it == m_tabs.end() ? otherwise : it->second;
}

void Choices::set(const std::string& id, int tab) {
    if (validId(id) && tab >= 0 && tab < TAB_COUNT) m_tabs[id] = tab;
}

bool Choices::load(const std::string& path) {
    m_tabs.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char line[128];
    bool head = false;
    while (fgets(line, sizeof(line), f)) {
        size_t n = strcspn(line, "\r\n");
        line[n] = '\0';
        if (!head) {
            if (strcmp(line, FILE_HEAD) != 0) break;
            head = true;
            continue;
        }
        if (n < 11 || line[9] != ' ') continue;
        for (int t = 0; t < TAB_COUNT; t++) if (strcmp(line + 10, TAB_KEYS[t]) == 0) set(std::string(line, 9), t);
    }
    fclose(f);
    return head;
}

bool Choices::save(const std::string& path, std::string& error) const {
    std::string text = std::string(FILE_HEAD) + "\n";
    for (const auto& kv : m_tabs) text += kv.first + " " + TAB_KEYS[kv.second] + "\n";
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    bool ok = f != nullptr;
    int err = ok ? 0 : errno;
    if (f) {
        ok = fwrite(text.data(), 1, text.size(), f) == text.size();
        if (!ok) err = errno;
        if (fclose(f) != 0 && ok) { ok = false; err = errno; }
    }
    if (ok && rename(tmp.c_str(), path.c_str()) != 0) { ok = false; err = errno; }
    if (ok) return true;
    unlink(tmp.c_str());
    error = "AS5 could not write " + path + " (" + strerror(err) + "). Nothing was moved.";
    return false;
}

} // namespace titles
