#pragma once
// AS5 application state shared by every screen and overlay.
#include <stdint.h>
#include <string>
#include <vector>
#include <functional>
#include <atomic>
#include "gfx.h"
#include "font.h"
#include "apps.h"
#include "titles.h"
#include "store.h"
#include "focus.h"

namespace as5 {

static const int W = 1920;
static const int H = 1080;
extern const char* AS5_VERSION;

enum class Screen { Boot, Accounts, Home, Settings, Standby };

struct Notice { std::string text; long long when; };

struct App {
    Canvas cv;
    std::vector<uint32_t> back;
    Font reg, bold;
    Store store;

    Library lib;                       // owned by the main thread
    std::vector<AppEntry*> tabs[titles::TAB_COUNT], all;   // point into lib, A to Z
    bool libReady = false;
    unsigned libGen = 0;               // changes with the list and with every moved title
    std::atomic<bool> scanning{false};
    std::atomic<int> scanDone{0}, scanTotal{0};

    std::string profId;                // signed-in profile ("" with guest)
    Profile guest;
    bool guestMode = false, signedIn = false;
    Screen screen = Screen::Boot;

    int32_t userId = -1;
    std::string sysUser;
    bool sysH24 = false;
    int tzMin = 0, dst = 0;

    std::vector<Notice> notices;
    int unread = 0;
    std::string toast;
    double toastUntil = 0.0;
    std::string banner;
    double bannerAt = -100.0;

    double now = 0.0;
    float dt = 0.0f;
    long long lastWall = 0;
};
extern App A;

int run();

Profile& P();
bool isGuest();
void applyPrefs();
void savePrefs();
void notify(const std::string& text, bool sound = true);
void showToast(const std::string& text, double secs = 3.0);
void go(Screen s, float fadeSeconds = 0.18f);
void signIn(const std::string& id);   // "" = guest
void signOut(bool playSound);
void launchTitle(AppEntry* e);
AppEntry* findTitle(const std::string& id);
void rescanLibrary();
std::string libraryNotice(bool& busy);   // why there is no games list yet; busy = still trying
std::string clockString();
long long totalPlaytime(const Profile& p);

// tabs: the user's choices, saved in /data/AS5/tabs.cfg
void moveTitle(const std::string& id, int tab);
size_t movedTitles();
void resetTabs();

// background art
std::string bgKeyFor(const AppEntry* e);
void requestBackground(const std::string& key);
void drawBackground();
void resetBackgrounds();

// screens
void bootEnter(bool coldStart);
void bootFrame(bool input);
void accountsEnter();
void accountsFrame(bool input);
void homeEnter();
void homeFrame(bool input);
void homeOpenLibrary(const std::string& query);
void settingsEnter(int category);
void settingsFrame(bool input);
void standbyEnter();
void standbyFrame(bool input);

// overlays (drawn on top of the current screen, newest on top)
enum CcTile { CC_HOME, CC_SWITCHER, CC_NOTIFICATIONS, CC_FRIENDS, CC_MUSIC, CC_SOUND, CC_MIC, CC_CONTROLLER, CC_POWER, CC_COUNT };
void ccOpen(int tile);
void ccClose();
bool ccIsOpen();
void ccUpdate();
void ccDraw();

void oskOpen(const std::string& title, const std::string& initial, size_t maxLen,
             std::function<void(bool, const std::string&)> done);
bool oskIsOpen();
void oskUpdate();
void oskDraw();

void dialogOpen(const std::string& title, const std::string& msg, const std::vector<std::string>& buttons,
                std::function<void(int)> done, int defaultButton = 0);
bool dialogIsOpen();
void dialogUpdate();
void dialogDraw();

void editorOpen(const std::string& profileId);   // "" = new account
bool editorIsOpen();
void editorUpdate();
void editorDraw();

void titleInfo(AppEntry* e);   // details dialog for a title
void moveDialog(AppEntry* e);  // choose the tab of a title
void powerMenu();              // standby / restart / log out

} // namespace as5
