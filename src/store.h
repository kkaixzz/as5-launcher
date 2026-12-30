#pragma once
// AS5 persistence: small versioned text files under /data/AS5.
//   /data/AS5/system.cfg    system-wide settings, last profile, launch in progress
//   /data/AS5/profiles.cfg  every profile with its own preferences and playtime
// Files are written to a .tmp file first and then renamed, so a crash or a
// power cut never leaves a half-written file behind. Unknown keys are ignored
// and every value is range-checked, so a damaged file can't crash AS5.
#include <stdint.h>
#include <string>
#include <vector>
#include <map>

namespace as5 {

static const int STORE_VERSION = 1;

struct TitleStat {
    long long seconds = 0;   // approximate playtime (launch until AS5 is back)
    int launches = 0;
    long long last = 0;      // unix time of the last launch
};

struct Profile {
    std::string id;
    std::string name;
    int avatar = 0;              // generated avatar index
    std::string avatarFile;      // custom picture in /data/AS5/avatars (wins when set)
    int background = 0;          // 0 game art, 1 midnight, 2 deep blue, 3 aurora, 4 pure black
    int accent = 0;              // index into ui::ACCENTS
    bool reducedMotion = false;
    int glass = 2;               // 0 off .. 3 strong
    int clockMode = 0;           // 0 system, 1 12-hour, 2 24-hour
    int master = 80, uiVol = 70, music = 45;
    bool mute = false;
    bool menuMusic = true;
    int musicTrack = 0;
    bool notifications = true, notifSound = true, dnd = false;
    bool swapButtons = false, vibration = true;
    int deadzone = 25;           // percent of stick travel
    int repeatSpeed = 1;         // 0 fast, 1 normal, 2 relaxed
    std::vector<std::string> recent;            // title ids, newest first
    std::map<std::string, TitleStat> stats;     // title id -> playtime
    std::vector<std::string> friends;           // local friends list
    long long created = 0, lastLogin = 0;
    bool guest = false;                         // never written to disk
};

struct SystemConfig {
    bool bootAnimation = true;
    bool bootSound = true;
    int signIn = 0;              // 0 ask every time, 1 sign in the last user automatically
    int safeArea = 0;            // 0..5 percent inset on every side
    std::string lastProfile;
    std::string pendingTitle, pendingTitleName, pendingProfile;  // launch in progress
    long long pendingStart = 0;
};

class Store {
public:
    SystemConfig sys;
    std::vector<Profile> profiles;
    int loadedVersion = 0;       // format version found on disk (0 = no files yet)
    bool writable = true;
    std::string lastError;

    void load();
    bool save();
    Profile* find(const std::string& id);
    Profile& create(const std::string& name);
    void remove(const std::string& id);
    std::string exportProfiles();          // written path, or "" on failure
    int importProfiles(std::string& msg);  // number of profiles imported
    void resetAll();
    unsigned long long dataBytes() const;
    static const char* dir();
};

std::string sanitizeName(const std::string& s, size_t maxLen = 16);
long long wallTime();
bool validTitleIdText(const std::string& s);

} // namespace as5
