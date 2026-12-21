// AS5 Settings: System, Accounts, Appearance, Display, Sound, Controllers,
// Storage, Network, Notifications, About. Profile settings are saved per
// profile; system settings (boot, sign-in, safe area) are shared.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include "platform.h"
#include "updater.h"
#include "version.h"
#include "games_ui.h"
#include "rawg.h"
#include "ftpbridge.h"
#include <stdio.h>
#include <string.h>
#include <algorithm>

namespace as5 {

enum { CAT_SYSTEM, CAT_ACCOUNTS, CAT_APPEARANCE, CAT_DISPLAY, CAT_SOUND, CAT_CONTROLLERS,
       CAT_STORAGE, CAT_NETWORK, CAT_NOTIFICATIONS, CAT_UPDATES, CAT_ABOUT, CAT_COUNT };
static const char* CAT_NAMES[CAT_COUNT] = { "System", "Accounts", "Appearance", "Display", "Sound",
                                            "Controllers", "Storage", "Network", "Notifications", "Updates", "About AS5" };
static const int CAT_ICONS[CAT_COUNT] = { ui::IC_SYSTEM, ui::IC_USER, ui::IC_PALETTE, ui::IC_DISPLAY, ui::IC_SPEAKER,
                                          ui::IC_PAD, ui::IC_STORAGE, ui::IC_NETWORK, ui::IC_BELL, ui::IC_DOWNLOAD, ui::IC_INFO };
enum { ID_CAT = 100, ID_ROW = 200 };

static Focus s_focus;
static int s_cat = 0;
static float s_scroll = 0.0f;
static bool s_buttonTest = false;
static double s_backHeld = 0.0;
static int s_choiceTrack = 0, s_safe = 0, s_signIn = 0;
static bool s_bootAnim = true, s_bootSound = true;
static std::string s_rawgMessage = "Not tested yet";
static std::string s_ftpExportMessage = "Not started";

void settingsEnter(int category) {
    s_cat = (category >= 0 && category < CAT_COUNT) ? category : 0;
    s_scroll = 0.0f;
    s_buttonTest = false;
    s_focus.forget(2);
    s_focus.set(category > 0 ? ID_ROW : ID_CAT + s_cat);
}

static void prefChanged() { applyPrefs(); savePrefs(); }
static void sysChanged() {
    A.store.sys.bootAnimation = s_bootAnim;
    A.store.sys.bootSound = s_bootSound;
    A.store.sys.safeArea = s_safe;
    A.store.sys.signIn = s_signIn;
    A.store.save();
    applyPrefs();
}

static ui::Row toggleRow(const std::string& label, bool* v, std::function<void()> changed, const std::string& note = "") {
    ui::Row r; r.kind = ui::ROW_TOGGLE; r.label = label; r.bval = v; r.changed = changed; r.note = note; return r;
}
static ui::Row sliderRow(const std::string& label, int* v, int lo, int hi, int step, std::function<void()> changed) {
    ui::Row r; r.kind = ui::ROW_SLIDER; r.label = label; r.ival = v; r.lo = lo; r.hi = hi; r.step = step; r.changed = changed; return r;
}
static ui::Row choiceRow(const std::string& label, int* v, const std::vector<std::string>& c, std::function<void()> changed, const std::string& note = "") {
    ui::Row r; r.kind = ui::ROW_CHOICE; r.label = label; r.ival = v; r.choices = c; r.changed = changed; r.note = note; return r;
}
static ui::Row actionRow(const std::string& label, std::function<void()> act, const std::string& value = "", const std::string& note = "") {
    ui::Row r; r.kind = ui::ROW_ACTION; r.label = label; r.action = act; r.value = value; r.note = note; return r;
}
static ui::Row infoRow(const std::string& label, const std::string& value, const std::string& note = "") {
    ui::Row r; r.kind = ui::ROW_INFO; r.label = label; r.value = value; r.note = note; return r;
}

void rawgSettingsRows(std::vector<ui::Row>& rows) {
    rawg::Result result;
    if (rawg::takeResult(rawg::TEST, result)) {
        s_rawgMessage = result.ok ? "Connection successful. RAWG accepted the saved key."
                                 : result.error;
        if (result.ok) audio::play(audio::SFX_SUCCESS);
        else audio::play(audio::SFX_ERROR);
    }

    rows.push_back(infoRow("RAWG API key", rawg::keyStatus(),
        "Stored as plain text in /data/AS5/rawg/api.key. Anyone who can read console files can read it. AS5 masks it on screen and never logs it."));
    rows.push_back(actionRow("Set / update RAWG API key", [] {
        oskOpenMasked("RAWG API key", 64, [](bool ok, const std::string& key) {
            if (!ok) return;
            std::string err;
            if (rawg::saveKey(key, err)) {
                s_rawgMessage = "Key saved. Test the connection before searching.";
                audio::play(audio::SFX_SUCCESS);
                showToast("RAWG key saved");
            } else {
                audio::play(audio::SFX_ERROR);
                dialogOpen("RAWG key", err, { "OK" }, nullptr);
            }
        });
    }, "", "The key is hidden while you type. Do not share it or commit it to GitHub. Local file storage is not secure against console file access."));

    if (rawg::hasKey()) {
        rows.push_back(actionRow("Remove RAWG API key", [] {
            dialogOpen("Remove RAWG key?", "This deletes the locally stored API key. Your manually added games and artwork are not affected.",
                       { "Cancel", "Remove" }, [](int i) {
                if (i != 1) return;
                std::string err;
                if (rawg::removeKey(err)) {
                    s_rawgMessage = "API key removed.";
                    showToast("RAWG key removed");
                } else {
                    dialogOpen("RAWG key", err, { "OK" }, nullptr);
                }
            });
        }));
    }

    rows.push_back(actionRow("Test RAWG connection", [] {
        std::string err;
        if (!rawg::startTest(err)) {
            s_rawgMessage = err;
            dialogOpen("RAWG connection", err, { "OK" }, nullptr);
            return;
        }
        s_rawgMessage = "Testing connection...";
        showToast("Testing RAWG connection");
    }, "", "Sends one small request. The key is never shown in the result or logs."));
    rows.push_back(infoRow("RAWG connection", s_rawgMessage));
    rows.push_back(actionRow("Clear RAWG response cache", [] {
        int n = rawg::clearCache();
        showToast("Cleared " + std::to_string(n) + " cached RAWG responses");
    }, "", "Removes cached search and details responses. Downloaded artwork is kept."));
}

static std::vector<ui::Row> buildRows() {
    Profile& p = P();
    s_bootAnim = A.store.sys.bootAnimation;
    s_bootSound = A.store.sys.bootSound;
    s_safe = A.store.sys.safeArea;
    s_signIn = A.store.sys.signIn;
    std::vector<ui::Row> rows;
    bool ftpOk = false;
    std::string ftpDetail;
    if (ftpbridge::takeExportResult(ftpOk, ftpDetail)) {
        s_ftpExportMessage = ftpDetail;
        if (ftpOk) {
            showToast("games.json created; importing titles...");
            rescanLibrary();
        } else {
            dialogOpen("FTP game export", ftpDetail, { "OK" }, nullptr);
            audio::play(audio::SFX_ERROR);
        }
    }
    switch (s_cat) {
    case CAT_SYSTEM:
        rows.push_back(toggleRow("Boot animation", &s_bootAnim, sysChanged, "The warm light and AS5 logo when AS5 starts."));
        rows.push_back(toggleRow("Start-up sound", &s_bootSound, sysChanged, "The AS5 audio logo. Shared by every user, because it plays before anyone signs in."));
        rows.push_back(actionRow("Restart AS5", [] { powerMenu(); }, "", "Opens the power options: standby or restart AS5 with the boot sequence."));
        rows.push_back(actionRow("Reset AS5 to defaults", [] {
            dialogOpen("Reset AS5?", "This deletes every AS5 account, playtime record, friends list and setting on this console. Your games are not touched.",
                       { "Cancel", "Reset" }, [](int i) {
                if (i != 1) return;
                A.store.resetAll();
                A.store.save();
                A.signedIn = false; A.guestMode = false; A.profId.clear();
                ccClose();
                audio::playMusic(-1);
                applyPrefs();
                go(Screen::Boot, 0.5f);
            }, 0);
        }));
        break;
    case CAT_ACCOUNTS:
        rows.push_back(choiceRow("When AS5 starts", &s_signIn, { "Ask who's playing", "Sign in the last user" }, sysChanged));
        if (isGuest()) rows.push_back(infoRow("Guest session", "", "Nothing from a guest session is saved. Create an account to keep settings and playtime."));
        else {
            rows.push_back(actionRow("Edit profile", [] { editorOpen(A.profId); }, p.name));
            rows.push_back(actionRow("Delete this account", [] {
                std::string id = A.profId, name = P().name;
                dialogOpen("Delete " + name + "?", "This removes the account, its playtime and settings. It can't be undone.",
                           { "Cancel", "Delete" }, [id](int i) {
                    if (i != 1) return;
                    A.store.remove(id);
                    A.store.save();
                    signOut(true);
                }, 0);
            }));
        }
        rows.push_back(actionRow("Switch or manage users", [] { signOut(true); }, "", "Add, edit and delete accounts on the account screen."));
        break;
    case CAT_APPEARANCE: {
        std::vector<std::string> acc, bgs;
        for (int i = 0; i < ui::ACCENT_COUNT; i++) acc.push_back(ui::ACCENTS[i].name);
        for (int i = 0; i < ui::BACKGROUND_COUNT; i++) bgs.push_back(ui::BACKGROUND_NAMES[i]);
        rows.push_back(choiceRow("Accent colour", &p.accent, acc, [] { prefChanged(); requestBackground(bgKeyFor(nullptr)); }));
        rows.push_back(choiceRow("Background", &p.background, bgs, [] { prefChanged(); requestBackground(bgKeyFor(nullptr)); },
                                 "Game art uses the focused title's own artwork from the console."));
        rows.push_back(toggleRow("Reduced motion", &p.reducedMotion, prefChanged, "Turns off sliding, scaling and the logo sweep."));
        rows.push_back(choiceRow("Glass intensity", &p.glass, { "Off", "Light", "Medium", "Strong" }, prefChanged));
        break;
    }
    case CAT_DISPLAY:
        rows.push_back(choiceRow("Safe area (overscan)", &s_safe, { "0%", "1%", "2%", "3%", "4%", "5%" }, sysChanged,
                                 "Moves everything inwards if your TV cuts off the edges."));
        rows.push_back(choiceRow("Clock", &p.clockMode, { "Use console setting", "12-hour", "24-hour" }, prefChanged));
        rows.push_back(infoRow("Output", "1920 x 1080", "AS5 always draws full screen; the console decides the TV resolution."));
        break;
    case CAT_SOUND: {
        std::vector<std::string> tracks;
        for (int i = 0; i < audio::trackCount(); i++) tracks.push_back(audio::trackName(i));
        rows.push_back(sliderRow("Master volume", &p.master, 0, 100, 5, prefChanged));
        rows.push_back(sliderRow("Interface sounds", &p.uiVol, 0, 100, 5, prefChanged));
        rows.push_back(sliderRow("Background music", &p.music, 0, 100, 5, prefChanged));
        rows.push_back(toggleRow("Mute all", &p.mute, prefChanged));
        rows.push_back(toggleRow("Menu music", &p.menuMusic, prefChanged));
        rows.push_back(choiceRow("Music track", &p.musicTrack, tracks, prefChanged));
        rows.push_back(toggleRow("Start-up sound", &s_bootSound, sysChanged));
        rows.push_back(actionRow("Play a test sound", [] { audio::play(audio::SFX_SUCCESS); }));
        break;
    }
    case CAT_CONTROLLERS:
        rows.push_back(toggleRow("Swap Confirm and Back", &p.swapButtons, prefChanged, std::string("Confirm is now ") + input::confirmName() + ", Back is " + input::backName() + "."));
        rows.push_back(toggleRow("Vibration", &p.vibration, prefChanged));
        rows.push_back(sliderRow("Stick dead zone", &p.deadzone, 10, 60, 5, prefChanged));
        rows.push_back(choiceRow("Repeat speed", &p.repeatSpeed, { "Fast", "Normal", "Relaxed" }, prefChanged));
        rows.push_back(actionRow("Vibration test", [] {
            if (!input::vibrate(200, 0.45)) { audio::play(audio::SFX_ERROR); showToast("Vibration is off or not available"); }
        }));
        rows.push_back(actionRow("Button test", [] { s_buttonTest = true; s_backHeld = 0.0; }));
        rows.push_back(infoRow("Controller", "", input::controllerInfo() + ". Battery level is not exposed to homebrew."));
        break;
    case CAT_STORAGE: {
        rows.push_back(infoRow("Installed titles", ui::bytes(A.lib.totalBytes),
                               std::to_string(A.games.size()) + " games and " + std::to_string(A.media.size()) +
                               " apps. Sizes are the real package files in /user/app. Free disk space is shown in the console's own storage settings."));
        rows.push_back(infoRow("JSON library import", "/data/AS5/library/games.json",
                               "Optional fallback when AS5 cannot see the system title database. Copy a generated games.json here, then rebuild the list."));
        rows.push_back(actionRow("Import / refresh JSON library", [] { rescanLibrary(); showToast("Importing games.json and scanning titles..."); },
                                 A.scanning ? std::string("Working...") : std::string(), "Reads the JSON file if present. It does not change the source file or console database."));
        rows.push_back(actionRow("Rebuild game list", [] { rescanLibrary(); showToast("Reading your games..."); },
                                 A.scanning ? std::string("Working...") : std::string(), "Source: " + A.lib.source +
                                 (A.lib.hidden ? ", " + std::to_string(A.lib.hidden) + " patches and add-ons hidden" : std::string())));
        // Detection report of the last scan: what each place AS5 reads returned
        // (paths, error codes and counts only). The full report is /data/AS5/detect.log.
        if (A.lib.report.empty()) {
            rows.push_back(infoRow("Detection report", A.scanning || A.lib.fromCache ? std::string("Waiting for the scan") : std::string("Not available"),
                                   "Written to /data/AS5/detect.log after every scan of your games."));
        } else {
            rows.push_back(infoRow("Detection report", "/data/AS5/detect.log",
                                   "What the last scan found in each place AS5 looks for games. Rebuild game list to refresh it."));
            for (const auto& r : A.lib.report) rows.push_back(infoRow(r.first, "", r.second));
        }
        rows.push_back(infoRow("AS5 data", ui::bytes(A.store.dataBytes()), "Accounts, settings and the game list cache in /data/AS5."));
        char au[64];
        snprintf(au, sizeof(au), "%d of %d files", audio::loadedCount(), audio::totalCount());
        rows.push_back(infoRow("AS5 sounds loaded", au, ui::bytes(audio::loadedBytes()) + " in memory" + (audio::outputOk() ? "" : ". Audio output could not be opened.")));
        rows.push_back(actionRow("Export accounts", [] {
            std::string path = A.store.exportProfiles();
            if (path.empty()) { audio::play(audio::SFX_ERROR); showToast("Export failed"); }
            else { audio::play(audio::SFX_SUCCESS); notify("Accounts exported to " + path, false); }
        }, "", "Writes a copy of every account to /data/AS5/export."));
        rows.push_back(actionRow("Import accounts", [] {
            std::string msg;
            int nIn = A.store.importProfiles(msg);
            audio::play(nIn > 0 ? audio::SFX_SUCCESS : audio::SFX_ERROR);
            notify(msg, false);
        }, "", "Reads /data/AS5/import/profiles.cfg (for example a file you exported before)."));
        rows.push_back(actionRow("Reload backgrounds and avatars", [] { ui::reloadCustomAvatars(); resetBackgrounds(); showToast("Reloaded"); }));
        int shown = 0;
        std::vector<AppEntry*> bySize = A.all;
        std::sort(bySize.begin(), bySize.end(), [](const AppEntry* a, const AppEntry* b) { return a->sizeBytes > b->sizeBytes; });
        for (auto* e : bySize) {
            if (shown >= 40) break;
            std::string id = e->id;
            rows.push_back(actionRow(e->name, [id] { titleInfo(findTitle(id)); }, e->sizeBytes ? ui::bytes(e->sizeBytes) : std::string("size unknown")));
            shown++;
        }
        break;
    }
    case CAT_NETWORK:
        rows.push_back(infoRow("AS5 network use", "Updates, RAWG and local FTP", "The FTP bridge reads the installed-title database from your PS4 over GoldHEN FTP. It does not upload or change console files."));
        rows.push_back(infoRow("GoldHEN FTP host", ftpbridge::host() + ":2121",
                               "Enter your PS4's local LAN IP address. 127.0.0.1 is only a default test and may not reach GoldHEN FTP from inside AS5."));
        rows.push_back(actionRow("Set PS4 FTP host", [] {
            oskOpen("PS4 local IP address", ftpbridge::host(), 100, [](bool ok, const std::string& value) {
                if (!ok) return;
                std::string err;
                if (ftpbridge::saveHost(value, err)) {
                    showToast("PS4 FTP host saved");
                    audio::play(audio::SFX_SUCCESS);
                } else {
                    dialogOpen("FTP host", err, { "OK" }, nullptr);
                    audio::play(audio::SFX_ERROR);
                }
            });
        }, "", "Use the PS4's LAN IP from your network settings. GoldHEN FTP must be enabled on port 2121."));
        rows.push_back(actionRow("Generate JSON + rebuild game list", [] {
            std::string err;
            if (ftpbridge::startExportUserAppsJson(err)) {
                s_ftpExportMessage = "Connecting to GoldHEN FTP...";
                showToast("Scanning installed game folders...");
            } else {
                dialogOpen("FTP game export", err, { "OK" }, nullptr);
                audio::play(audio::SFX_ERROR);
            }
        }, ftpbridge::exportBusy() ? "Working..." : "", "Runs the read-only FTP scan in the background. " + s_ftpExportMessage));
        rawgSettingsRows(rows);
        break;
    case CAT_NOTIFICATIONS:
        rows.push_back(toggleRow("Notifications", &p.notifications, prefChanged));
        rows.push_back(toggleRow("Notification sounds", &p.notifSound, prefChanged));
        rows.push_back(toggleRow("Do not disturb", &p.dnd, prefChanged, "Notifications are still kept in the log, without pop-ups or sounds."));
        rows.push_back(actionRow("Send a test notification", [] { notify("This is a test notification"); }));
        rows.push_back(actionRow("Clear notification log", [] { A.notices.clear(); A.unread = 0; showToast("Notifications cleared"); }));
        break;
    case CAT_UPDATES: {
        updater::Status u = updater::getStatus();
        std::string progress = u.message;
        if (u.state == updater::DOWNLOADING && u.total > 0) {
            char b[96];
            snprintf(b, sizeof(b), "Downloading: %llu%% (%llu / %llu bytes)",
                     (unsigned long long)(u.received * 100 / u.total),
                     (unsigned long long)u.received, (unsigned long long)u.total);
            progress = b;
        } else if (u.state == updater::DOWNLOADING) {
            progress = "Downloading: " + ui::bytes(u.received);
        }
        rows.push_back(infoRow("Installed version", std::string("AS5 ") + AS5_VERSION));
        // A failed check or download names its step, host, HTTP status and SCE
        // error code here; every step is also written to /data/AS5/update.log.
        std::string statusNote = u.version.empty() ? std::string() : "Release: " + u.version;
        if (u.state == updater::FAILED && !u.detail.empty())
            statusNote += (statusNote.empty() ? std::string() : std::string(". ")) + u.detail + ". Log: /data/AS5/update.log";
        rows.push_back(infoRow("Update status", progress, statusNote));
        rows.push_back(actionRow("Check for updates", [] {
            if (!updater::checkAsync()) showToast("An update task is already running");
            else showToast("Checking GitHub Releases...");
        }, "", "Checks the AS5 development release on GitHub."));
        if (u.state == updater::AVAILABLE) {
            rows.push_back(actionRow("Download update", [] {
                if (!updater::downloadAsync()) showToast("Check for updates first");
                else showToast("Downloading AS5 update...");
            }, u.version, "Downloads the PKG into /data/AS5/updates."));
        }
        if (u.state == updater::DOWNLOADED && u.hasPackage) {
            rows.push_back(actionRow("Installation handoff", [] {
                updater::Status ready = updater::getStatus();
                dialogOpen("AS5 update ready",
                    "The update PKG is saved at:\n" + ready.packagePath +
                    "\n\nThis build does not have a verified direct installer. Use your console's normal package installation flow, then reopen AS5.",
                    { "Got it" }, [](int) {}, 0);
            }, "Ready", "The downloaded PKG passed size and PS4 PKG-header checks."));
        }
        break;
    }
    case CAT_ABOUT: {
        char fmt[64];
        snprintf(fmt, sizeof(fmt), "v%d (found v%d on disk)", STORE_VERSION, A.store.loadedVersion);
        rows.push_back(infoRow("Version", std::string("AS5 ") + AS5_VERSION));
        rows.push_back(infoRow("Build date", __DATE__));
        rows.push_back(infoRow("Build commit", AS5_BUILD_COMMIT, "The source commit this PKG was built from (github.com/kkaixzz/as5-launcher)."));
        rows.push_back(infoRow("Title ID", "NGLN00001"));
        rows.push_back(infoRow("Data format", fmt, A.store.writable ? "" : A.store.lastError));
        rows.push_back(infoRow("Console user", A.sysUser.empty() ? std::string("Unknown") : A.sysUser));
        rows.push_back(infoRow("Game list", A.lib.source));
        rows.push_back(infoRow("Credits", "made by abr@ham", "Sounds and music: original, made for AS5 (tools/gen_audio.py). Font: Poppins (SIL Open Font License). Image loading: stb (public domain)."));
        rows.push_back(infoRow("Native and system parts", "", platform::nativeNote()));
        rows.push_back(infoRow("Trademarks", "", "AS5 is an independent fan project. It is not affiliated with or endorsed by any console maker."));
        break;
    }
    }
    return rows;
}

static void buttonTest(bool in) {
    ui::dim(200);
    float w = 1300, h = 760, x = (W - w) * 0.5f, y = (H - h) * 0.5f;
    ui::panel(x, y, w, h, 32, 255);
    ui::text(A.bold, 44, x + 60, y + 48, "Button test", ui::WHITE, 255);
    ui::text(A.reg, 26, x + 60, y + 112, std::string("Hold ") + input::backName() + " for one second to leave.", ui::SUBTLE, 255);
    struct B { const char* name; uint32_t bit; };
    static const B bs[] = {
        { "Up", 0x0010 }, { "Down", 0x0040 }, { "Left", 0x0080 }, { "Right", 0x0020 },
        { "Cross", 0x4000 }, { "Circle", 0x2000 }, { "Square", 0x8000 }, { "Triangle", 0x1000 },
        { "L1", 0x0400 }, { "R1", 0x0800 }, { "L2", 0x0100 }, { "R2", 0x0200 },
        { "L3", 0x0002 }, { "R3", 0x0004 }, { "Options", 0x0008 }, { "Touchpad", 0x100000 },
    };
    uint32_t raw = input::rawButtons();
    for (int i = 0; i < 16; i++) {
        float bx = x + 60 + (i % 4) * 300, by = y + 180 + (i / 4) * 92;
        bool on = (raw & bs[i].bit) != 0;
        gfx::fillRoundRect(A.cv, bx, by, 280, 72, 36, on ? ui::accent() : ui::WHITE, on ? 255 : 30);
        ui::textC(A.bold, 28, bx + 140, by + 18, bs[i].name, ui::WHITE, 255);
    }
    float sy = y + 570;
    char b[96];
    snprintf(b, sizeof(b), "Left stick %d, %d    Right stick %d, %d    L2 %d    R2 %d",
             input::stickX(), input::stickY(), input::rstickX(), input::rstickY(), input::l2(), input::r2());
    ui::text(A.reg, 28, x + 60, sy, b, ui::WHITE, 255);
    ui::text(A.reg, 24, x + 60, sy + 50, input::connected() ? "Controller connected" : "No controller data", ui::MUTED, 255);
    if (input::held(input::BACK)) {
        s_backHeld += A.dt;
        ui::bar(x + 60, y + h - 60, w - 120, 10, (float)(s_backHeld / 1.0), ui::accent(), 255);
        if (s_backHeld >= 1.0 && in) { s_buttonTest = false; audio::play(audio::SFX_BACK); }
    } else {
        s_backHeld = 0.0;
    }
}

void settingsFrame(bool in) {
    std::vector<ui::Row> rows = buildRows();
    bool inRows = s_focus.group() == 2;
    if (in && !s_buttonTest) {
        bool handled = inRows && ui::rowsHandle(rows, s_focus, ID_ROW);
        if (handled) rows = buildRows();
        if (!handled) {
            bool moved = false;
            if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
            if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
            if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
            if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
            if (moved) audio::play(audio::SFX_MOVE);
            if (input::pressed(input::L1) || input::pressed(input::R1)) {
                int d = input::pressed(input::R1) ? 1 : -1;
                s_cat = (s_cat + d + CAT_COUNT) % CAT_COUNT;
                s_focus.set(ID_CAT + s_cat);
                audio::play(audio::SFX_TAB);
            }
            if (input::pressed(input::CONFIRM) && s_focus.group() == 1) { audio::play(audio::SFX_SELECT); s_focus.set(ID_ROW); }
            if (input::pressed(input::BACK)) {
                audio::play(audio::SFX_BACK);
                if (s_focus.group() == 2) s_focus.set(ID_CAT + s_cat);
                else go(Screen::Home);
            }
        }
    }
    int f = s_focus.id();
    if (f >= ID_CAT && f < ID_CAT + CAT_COUNT && f - ID_CAT != s_cat) {
        s_cat = f - ID_CAT;
        s_scroll = 0.0f;
        s_focus.forget(2);
        rows = buildRows();
    }

    drawBackground();
    ui::dim(170);
    s_focus.begin();
    ui::text(A.bold, 48, ui::mx(), ui::my() + 10, "Settings", ui::WHITE, 255);
    ui::textR(A.reg, 34, W - ui::mx(), ui::my() + 16, clockString(), ui::WHITE, 235);
    float cy = 170;
    for (int i = 0; i < CAT_COUNT; i++) {
        int id = ID_CAT + i;
        bool foc = s_focus.is(id), sel = i == s_cat;
        s_focus.add(id, 1, ui::mx(), cy, 440, 70);
        if (foc) gfx::fillRoundRect(A.cv, ui::mx(), cy, 440, 70, 35, ui::WHITE, 255);
        else if (sel) gfx::fillRoundRect(A.cv, ui::mx(), cy, 440, 70, 35, ui::WHITE, 36);
        uint32_t c = foc ? ui::BLACK : ui::WHITE;
        ui::icon(CAT_ICONS[i], ui::mx() + 44, cy + 35, 36, c, 255);
        ui::text(foc ? A.bold : A.reg, 30, ui::mx() + 84, cy + 16, CAT_NAMES[i], c, foc || sel ? 255 : 200);
        cy += 80;
    }
    float rx = ui::mx() + 500, rw = W - ui::mx() - rx, top = 160, bottom = H - 120;
    int ri = s_focus.id() - ID_ROW;
    if (ri >= 0 && ri < (int)rows.size()) {
        float rt = ui::rowTop(rows, ri, rw);
        float target = s_scroll;
        if (rt - s_scroll > bottom - top - 200) target = rt - (bottom - top - 200);
        if (rt - s_scroll < 0) target = rt;
        s_scroll = ui::approach(s_scroll, target, 14.0f, A.dt);
    }
    ui::rowsDraw(rows, s_focus, ID_ROW, 2, rx, top - s_scroll, rw, top - 10, bottom, 255);
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Select" }, { input::backName(), "Back" }, { "L1/R1", "Section" } }, 230);
    if (s_buttonTest) buttonTest(in);
}

} // namespace as5
