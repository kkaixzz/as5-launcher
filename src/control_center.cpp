// AS5 Control Center: slides up from the bottom with a card above a row of
// icons (Home, Switcher, Notifications, Friends, Music, Sound, Mic,
// Controller, Power). The focused icon sits in a white circle with its label.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include <stdio.h>
#include <algorithm>

namespace as5 {

static const char* LABELS[CC_COUNT] = { "Home", "Switcher", "Notifications", "Friends", "Music", "Sound", "Mic", "Controller", "Power" };
static const int ICONS[CC_COUNT] = { ui::IC_HOME, ui::IC_SWITCHER, ui::IC_BELL, ui::IC_FRIENDS, ui::IC_MUSIC,
                                     ui::IC_SPEAKER, ui::IC_MIC, ui::IC_PAD, ui::IC_POWER };
enum { ID_ICON = 10, ID_ROW = 200 };

static bool s_open = false, s_closing = false;
static float s_anim = 0.0f;
static Focus s_icons, s_card;
static bool s_inCard = false;
static int s_cardScroll = 0;

bool ccIsOpen() { return s_open; }

void ccOpen(int tile) {
    s_open = true;
    s_closing = false;
    s_inCard = false;
    s_cardScroll = 0;
    s_icons = Focus();
    s_card = Focus();
    s_icons.set(ID_ICON + (tile >= 0 && tile < CC_COUNT ? tile : CC_HOME));
    if (tile >= 0) { s_inCard = true; s_card.set(ID_ROW); }
    A.unread = 0;
    audio::play(audio::SFX_MENU_OPEN);
}

void ccClose() {
    if (!s_open) return;
    s_closing = true;
}

static int current() {
    int t = s_icons.id() - ID_ICON;
    return (t >= 0 && t < CC_COUNT) ? t : 0;
}

static std::vector<ui::Row> cardRows() {
    std::vector<ui::Row> rows;
    Profile& p = P();
    auto action = [](const std::string& l, std::function<void()> f, const std::string& v = "") {
        ui::Row r; r.kind = ui::ROW_ACTION; r.label = l; r.action = f; r.value = v; return r; };
    auto info = [](const std::string& l, const std::string& v, const std::string& note = "") {
        ui::Row r; r.kind = ui::ROW_INFO; r.label = l; r.value = v; r.note = note; return r; };
    auto changed = [] { applyPrefs(); savePrefs(); };
    switch (current()) {
    case CC_HOME:
        rows.push_back(action("Go to Home", [] { ccClose(); if (A.screen != Screen::Home) go(Screen::Home); }));
        rows.push_back(action("Library", [] { ccClose(); if (A.screen != Screen::Home) go(Screen::Home); homeOpenLibrary(""); }));
        rows.push_back(action("Settings", [] { ccClose(); settingsEnter(0); go(Screen::Settings); }));
        break;
    case CC_SWITCHER: {
        int n = 0;
        for (const auto& id : p.recent) {
            AppEntry* e = findTitle(id);
            if (!e) continue;
            std::string tid = id;
            auto it = p.stats.find(id);
            rows.push_back(action(e->name, [tid] { ccClose(); launchTitle(findTitle(tid)); },
                                  it != p.stats.end() ? ui::duration(it->second.seconds) : std::string()));
            if (++n >= 6) break;
        }
        if (n == 0) rows.push_back(info("Nothing played yet", "", "Titles you start from AS5 show up here for quick switching."));
        break;
    }
    case CC_NOTIFICATIONS:
        if (A.notices.empty()) rows.push_back(info("No notifications", ""));
        for (size_t i = 0; i < A.notices.size() && i < 12; i++) rows.push_back(info(A.notices[i].text, ui::ago(A.notices[i].when)));
        if (!A.notices.empty()) rows.push_back(action("Clear all", [] { A.notices.clear(); A.unread = 0; }));
        break;
    case CC_FRIENDS:
        rows.push_back(info("Local friends list", "", "AS5 has no online service, so these are names you keep on this console."));
        for (size_t i = 0; i < p.friends.size(); i++) {
            std::string name = p.friends[i];
            rows.push_back(action(name, [name] {
                dialogOpen("Remove " + name + "?", "", { "Cancel", "Remove" }, [name](int j) {
                    if (j != 1) return;
                    Profile& q = P();
                    q.friends.erase(std::remove(q.friends.begin(), q.friends.end(), name), q.friends.end());
                    savePrefs();
                }, 0);
            }, "Remove"));
        }
        rows.push_back(action("Add a friend", [] {
            oskOpen("Friend's name", "", 24, [](bool ok, const std::string& s) {
                std::string n = sanitizeName(s, 24);
                if (!ok || n.empty()) return;
                Profile& q = P();
                if (q.friends.size() < 100) { q.friends.push_back(n); savePrefs(); audio::play(audio::SFX_SUCCESS); }
            });
        }));
        break;
    case CC_MUSIC: {
        bool playing = !audio::musicPaused();
        rows.push_back(info("Now playing", playing ? audio::trackName(audio::musicTrack()) : "Paused",
                            "Original ambient music made for AS5."));
        rows.push_back(action(playing ? "Pause" : "Play", [] {
            Profile& q = P();
            if (!audio::musicPaused()) audio::pauseMusic(true);
            else {
                q.menuMusic = true;
                if (q.music == 0) q.music = 40;
                savePrefs();
                applyPrefs();
                if (audio::musicTrack() < 0) audio::playMusic(q.musicTrack % audio::trackCount());
                audio::pauseMusic(false);
            }
        }));
        rows.push_back(action("Next track", [] {
            audio::nextMusic();
            Profile& q = P();
            q.musicTrack = audio::musicTrack();
            q.menuMusic = true;
            savePrefs();
        }));
        ui::Row r; r.kind = ui::ROW_SLIDER; r.label = "Music volume"; r.ival = &p.music; r.lo = 0; r.hi = 100; r.step = 5; r.changed = changed;
        rows.push_back(r);
        break;
    }
    case CC_SOUND: {
        ui::Row r;
        r = ui::Row(); r.kind = ui::ROW_SLIDER; r.label = "Master"; r.ival = &p.master; r.changed = changed; rows.push_back(r);
        r = ui::Row(); r.kind = ui::ROW_SLIDER; r.label = "Interface"; r.ival = &p.uiVol; r.changed = changed; rows.push_back(r);
        r = ui::Row(); r.kind = ui::ROW_SLIDER; r.label = "Music"; r.ival = &p.music; r.changed = changed; rows.push_back(r);
        r = ui::Row(); r.kind = ui::ROW_TOGGLE; r.label = "Mute all"; r.bval = &p.mute; r.changed = changed; rows.push_back(r);
        break;
    }
    case CC_MIC:
        rows.push_back(info("Microphone", "Managed by the system", "AS5 can't read or mute the mic; use the console's own quick menu for that."));
        break;
    case CC_CONTROLLER:
        rows.push_back(info("Status", input::connected() ? "Connected" : "Not connected", input::controllerInfo()));
        rows.push_back(action("Vibration test", [] {
            if (!input::vibrate(200, 0.45)) { audio::play(audio::SFX_ERROR); showToast("Vibration is off or not available"); }
        }));
        rows.push_back(action("Controller settings", [] { ccClose(); settingsEnter(5); go(Screen::Settings); }));
        break;
    case CC_POWER:
        rows.push_back(action("Log out", [] { signOut(true); }));
        rows.push_back(action("Restart AS5", [] {
            savePrefs(); ccClose(); A.signedIn = false; A.guestMode = false; A.profId.clear();
            audio::playMusic(-1); go(Screen::Boot, 0.5f);
        }));
        rows.push_back(action("Standby", [] { ccClose(); go(Screen::Standby, 0.9f); }, "Screen off"));
        rows.push_back(info("Power off", "", "To switch the console off completely, use the system's own power options."));
        break;
    }
    return rows;
}

void ccUpdate() {
    if (s_closing) return;
    if (s_inCard) {
        std::vector<ui::Row> rows = cardRows();
        if (ui::rowsHandle(rows, s_card, ID_ROW)) return;
        if (input::pressed(input::UP) && s_card.move(0, -1)) audio::play(audio::SFX_MOVE);
        if (input::pressed(input::DOWN)) {
            if (s_card.move(0, 1)) audio::play(audio::SFX_MOVE);
            else { s_inCard = false; audio::play(audio::SFX_MOVE); }
        }
        if (input::pressed(input::BACK)) { s_inCard = false; audio::play(audio::SFX_BACK); }
    } else {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_icons.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_icons.move(1, 0);
        if (moved) { audio::play(audio::SFX_MOVE); s_card = Focus(); }
        if (input::pressed(input::CONFIRM) || input::pressed(input::UP)) {
            audio::play(audio::SFX_SELECT);
            if (current() == CC_HOME && input::pressed(input::CONFIRM)) {
                ccClose();
                if (A.screen != Screen::Home) go(Screen::Home);
            } else {
                s_inCard = true;
                s_card = Focus();
                s_card.set(ID_ROW);
            }
        }
        if (input::pressed(input::BACK) || input::pressed(input::OPTIONS) || input::pressed(input::TOUCH)) {
            audio::play(audio::SFX_MENU_CLOSE);
            ccClose();
        }
    }
}

void ccDraw() {
    if (!s_open) return;
    s_anim = ui::approach(s_anim, s_closing ? 0.0f : 1.0f, 14.0f, A.dt);
    if (s_closing && s_anim < 0.02f) { s_open = false; s_anim = 0.0f; return; }
    int a = (int)(255 * s_anim);
    ui::dim(a * 120 / 255);
    float slide = (1.0f - s_anim) * 120.0f;

    // icon bar
    float bh = 170, by = H - bh - 30 + slide;
    float bw = W - 2 * ui::mx();
    ui::panel(ui::mx(), by, bw, bh, 40, a);
    s_icons.begin();
    float step = 150.0f;
    float x = ui::mx() + 90;
    for (int i = 0; i < CC_COUNT; i++) {
        float cx = (i == CC_POWER) ? ui::mx() + bw - 90 : x + i * step;
        float cy = by + bh * 0.58f;
        int id = ID_ICON + i;
        bool foc = s_icons.is(id);
        s_icons.add(id, 1, cx - 50, cy - 50, 100, 100);
        if (foc) {
            gfx::fillCircle(A.cv, cx, cy, 46, ui::WHITE, a);
            ui::textC(A.bold, 24, cx, by + 14, LABELS[i], ui::WHITE, a);
        }
        ui::icon(ICONS[i], cx, cy, 46, foc ? ui::BLACK : ui::WHITE, foc ? a : a * 210 / 255);
        if (i == CC_NOTIFICATIONS && !A.notices.empty() && !foc) {
            gfx::fillCircle(A.cv, cx + 22, cy - 22, 9, ui::accent(), a);
        }
    }
    s_icons.end();

    // card for the focused icon
    std::vector<ui::Row> rows = cardRows();
    float cw = 860;
    float ch = ui::rowsHeight(rows, cw - 40) + 110;
    if (ch > 640) ch = 640;
    float cxp = ui::mx() + 90 + current() * step - cw * 0.5f;
    if (current() == CC_POWER) cxp = ui::mx() + bw - 90 - cw * 0.5f;
    if (cxp < ui::mx()) cxp = ui::mx();
    if (cxp + cw > W - ui::mx()) cxp = W - ui::mx() - cw;
    float cyp = by - ch - 26;
    int ca = s_inCard ? a : a * 200 / 255;
    ui::panel(cxp, cyp, cw, ch, 32, ca);
    ui::text(A.bold, 34, cxp + 40, cyp + 28, LABELS[current()], ui::WHITE, ca);
    float top = cyp + 86;
    int ri = s_card.id() - ID_ROW;
    float off = 0.0f;
    if (s_inCard && ri >= 0) {
        float rt = ui::rowTop(rows, ri, cw - 40);
        if (rt > ch - 220) off = rt - (ch - 220);
    }
    s_card.begin();
    ui::rowsDraw(rows, s_card, ID_ROW, 2, cxp + 20, top - off, cw - 40, top - 4, cyp + ch - 10, ca, s_inCard);
    if (s_inCard) s_card.end();
    if (!s_inCard) ui::textR(A.reg, 22, cxp + cw - 40, cyp + 36, std::string(input::confirmName()) + " to open", ui::MUTED, ca);
}

} // namespace as5
