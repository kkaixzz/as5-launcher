// AS5 overlays: confirmation dialogs, the on-screen keyboard, title details,
// the tab chooser and the power menu.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include <string.h>
#include <stdio.h>
#include <algorithm>

namespace as5 {

// ------------------------------------------------------------------ dialog
static struct {
    bool open = false;
    std::string title, msg;
    std::vector<std::string> buttons;
    std::function<void(int)> done;
    Focus focus;
    float anim = 0.0f;
} D;

void dialogOpen(const std::string& title, const std::string& msg, const std::vector<std::string>& buttons,
                std::function<void(int)> done, int defaultButton) {
    D.open = true;
    D.title = title;
    D.msg = msg;
    D.buttons = buttons.empty() ? std::vector<std::string>{ "OK" } : buttons;
    D.done = done;
    D.anim = 0.0f;
    D.focus = Focus();
    D.focus.set(100 + (defaultButton >= 0 && defaultButton < (int)D.buttons.size() ? defaultButton : 0));
    audio::play(audio::SFX_MENU_OPEN);
}

bool dialogIsOpen() { return D.open; }

static void dialogFinish(int idx) {
    D.open = false;
    std::function<void(int)> cb = D.done;
    D.done = nullptr;
    if (cb) cb(idx);
}

void dialogUpdate() {
    if (input::pressed(input::LEFT) && D.focus.move(-1, 0)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::RIGHT) && D.focus.move(1, 0)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::CONFIRM)) {
        int idx = D.focus.id() - 100;
        if (idx < 0 || idx >= (int)D.buttons.size()) idx = 0;
        audio::play(audio::SFX_SELECT);
        dialogFinish(idx);
    } else if (input::pressed(input::BACK)) {
        audio::play(audio::SFX_BACK);
        dialogFinish(-1);
    }
}

void dialogDraw() {
    if (!D.open) return;
    D.anim = ui::approach(D.anim, 1.0f, 14.0f, A.dt);
    int a = (int)(255 * D.anim);
    ui::dim(a * 150 / 255);
    // Every button fits its label, and the panel fits the buttons.
    const float bh = 76, gap = 28;
    std::vector<float> bws;
    float total = (D.buttons.size() - 1) * gap;
    for (const auto& b : D.buttons) {
        float bw = std::min(420.0f, std::max(240.0f, A.bold.width(30, b) + 72));
        bws.push_back(bw);
        total += bw;
    }
    float w = std::min((float)W - 80, std::max(1000.0f, total + 128));
    std::vector<std::string> lines = ui::wrap(A.reg, 30, D.msg, w - 128);
    if (D.msg.empty()) lines.clear();
    float h = 120 + 72 + lines.size() * 42.0f + 150;
    float x = (W - w) * 0.5f, y = (H - h) * 0.5f + (1.0f - D.anim) * 30.0f;
    ui::panel(x, y, w, h, 32, a);
    float ty = y + 56;
    ui::text(A.bold, 44, x + 64, ty, ui::fit(A.bold, 44, D.title, w - 128), ui::WHITE, a);
    ty += 84;
    for (const auto& l : lines) { ui::text(A.reg, 30, x + 64, ty, l, ui::SUBTLE, a); ty += 42; }
    D.focus.begin();
    float bx = x + w - 64 - total, by = y + h - 64 - bh;
    for (size_t i = 0; i < D.buttons.size(); i++) {
        int id = 100 + (int)i;
        D.focus.add(id, 1, bx, by, bws[i], bh);
        ui::button(bx, by, bws[i], bh, ui::fit(A.bold, 30, D.buttons[i], bws[i] - 30), D.focus.is(id), false, a);
        bx += bws[i] + gap;
    }
    D.focus.end();
}

// ------------------------------------------------------------------ on-screen keyboard
static const char* KEYS[4] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._!" };
enum { K_SHIFT = 900, K_SPACE, K_DEL, K_DONE };

static struct {
    bool open = false;
    std::string title, text;
    size_t maxLen = 16;
    bool shift = false;
    std::function<void(bool, const std::string&)> done;
    Focus focus;
    float anim = 0.0f;
} K;

void oskOpen(const std::string& title, const std::string& initial, size_t maxLen,
             std::function<void(bool, const std::string&)> done) {
    K.open = true;
    K.title = title;
    K.text = initial;
    K.maxLen = maxLen;
    K.shift = initial.empty();
    K.done = done;
    K.anim = 0.0f;
    K.focus = Focus();
    K.focus.set(100);
    audio::play(audio::SFX_MENU_OPEN);
}

bool oskIsOpen() { return K.open; }

static void oskFinish(bool ok) {
    K.open = false;
    std::function<void(bool, const std::string&)> cb = K.done;
    K.done = nullptr;
    std::string t = K.text;
    K.text.clear();
    if (cb) cb(ok, t);
}

static void oskBackspace() {
    if (K.text.empty()) return;
    size_t i = K.text.size();
    do { i--; } while (i > 0 && (((unsigned char)K.text[i]) & 0xC0) == 0x80);
    K.text.resize(i);
}

static void oskType(char c) {
    if (K.text.size() >= K.maxLen) { audio::play(audio::SFX_ERROR); return; }
    if (K.shift && c >= 'a' && c <= 'z') c = (char)(c - 32);
    K.text += c;
    K.shift = false;
    audio::play(audio::SFX_MOVE);
}

void oskUpdate() {
    if (input::pressed(input::UP) && K.focus.move(0, -1)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::DOWN) && K.focus.move(0, 1)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::LEFT) && K.focus.move(-1, 0)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::RIGHT) && K.focus.move(1, 0)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::TRIANGLE)) { oskBackspace(); audio::play(audio::SFX_BACK); }
    if (input::pressed(input::SQUARE)) oskType(' ');
    if (input::pressed(input::L1)) { K.shift = !K.shift; audio::play(audio::SFX_TAB); }
    if (input::pressed(input::R1) || input::pressed(input::OPTIONS)) { audio::play(audio::SFX_SELECT); oskFinish(true); return; }
    if (input::pressed(input::BACK)) { audio::play(audio::SFX_BACK); oskFinish(false); return; }
    if (input::pressed(input::CONFIRM)) {
        int id = K.focus.id();
        if (id == K_SHIFT) { K.shift = !K.shift; audio::play(audio::SFX_TAB); }
        else if (id == K_SPACE) oskType(' ');
        else if (id == K_DEL) { oskBackspace(); audio::play(audio::SFX_BACK); }
        else if (id == K_DONE) { audio::play(audio::SFX_SELECT); oskFinish(true); }
        else if (id >= 100 && id < 500) {
            int r = (id - 100) / 100, c = (id - 100) % 100;
            if (r >= 0 && r < 4 && c >= 0 && c < (int)strlen(KEYS[r])) oskType(KEYS[r][c]);
        }
    }
}

void oskDraw() {
    if (!K.open) return;
    K.anim = ui::approach(K.anim, 1.0f, 14.0f, A.dt);
    int a = (int)(255 * K.anim);
    ui::dim(a * 150 / 255);
    float kw = 100, kh = 80, gap = 12;
    float gw = 10 * kw + 9 * gap;
    float w = gw + 128, h = 760;
    float x = (W - w) * 0.5f, y = (H - h) * 0.5f + (1.0f - K.anim) * 30.0f;
    ui::panel(x, y, w, h, 32, a);
    ui::text(A.bold, 40, x + 64, y + 44, K.title, ui::WHITE, a);
    float fy = y + 120;
    gfx::fillRoundRect(A.cv, x + 64, fy, gw, 84, 20, ui::WHITE, a * 30 / 255);
    ui::text(A.reg, 40, x + 92, fy + 16, K.text, ui::WHITE, a);
    float cxp = x + 92 + A.reg.width(40, K.text) + 4;
    if (((int)(A.now * 2.0)) % 2 == 0) gfx::fillRect(A.cv, (int)cxp, (int)fy + 20, 3, 46, ui::accent(), a);
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d / %d", (int)K.text.size(), (int)K.maxLen);
    ui::textR(A.reg, 24, x + 64 + gw - 24, fy + 28, cnt, ui::MUTED, a);

    K.focus.begin();
    float ky = fy + 120;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 10; c++) {
            float kx = x + 64 + c * (kw + gap);
            int id = 100 + r * 100 + c;
            bool f = K.focus.is(id);
            K.focus.add(id, 1, kx, ky, kw, kh);
            gfx::fillRoundRect(A.cv, kx, ky, kw, kh, 16, ui::WHITE, f ? a : a * 26 / 255);
            char s[2] = { KEYS[r][c], 0 };
            if (K.shift && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32);
            ui::textC(A.bold, 34, kx + kw * 0.5f, ky + 18, s, f ? ui::BLACK : ui::WHITE, a);
        }
        ky += kh + gap;
    }
    struct Wide { int id; int span; const char* label; };
    Wide row[4] = { { K_SHIFT, 2, "Shift" }, { K_SPACE, 4, "Space" }, { K_DEL, 2, "Delete" }, { K_DONE, 2, "Done" } };
    float kx = x + 64;
    for (int i = 0; i < 4; i++) {
        float ww = row[i].span * kw + (row[i].span - 1) * gap;
        bool f = K.focus.is(row[i].id);
        K.focus.add(row[i].id, 1, kx, ky, ww, kh);
        bool on = row[i].id == K_SHIFT && K.shift;
        uint32_t bg = (row[i].id == K_DONE && !f) ? ui::accent() : ui::WHITE;
        int ba = f ? a : (row[i].id == K_DONE ? a : (on ? a * 80 / 255 : a * 26 / 255));
        gfx::fillRoundRect(A.cv, kx, ky, ww, kh, 16, bg, ba);
        ui::textC(A.bold, 30, kx + ww * 0.5f, ky + 22, row[i].label, f ? ui::BLACK : ui::WHITE, a);
        kx += ww + gap;
    }
    K.focus.end();
    ui::hint(x + 64, y + h - 74, "Triangle", "Delete", a);
    ui::hint(x + 330, y + h - 74, "Square", "Space", a);
    ui::hint(x + 580, y + h - 74, "R1", "Done", a);
    ui::hint(x + 760, y + h - 74, input::backName(), "Cancel", a);
}

// ------------------------------------------------------------------ titles
void moveDialog(AppEntry* e) {
    if (!e) return;
    std::string id = e->id;
    std::vector<std::string> b(titles::TAB_NAMES, titles::TAB_NAMES + titles::TAB_COUNT);
    dialogOpen("Move " + e->name, std::string("Now in ") + titles::TAB_NAMES[e->tab] +
               ". Choose the tab it should be in. AS5 remembers this after a restart and after updates.",
               b, [id](int i) { if (i >= 0) moveTitle(id, i); }, e->tab);
}

void titleInfo(AppEntry* e) {
    if (!e) return;
    Profile& p = P();
    TitleStat st;
    auto it = p.stats.find(e->id);
    if (it != p.stats.end()) st = it->second;
    bool inRecent = std::find(p.recent.begin(), p.recent.end(), e->id) != p.recent.end();
    std::string msg = "Title ID: " + e->id;
    if (!e->version.empty()) msg += "    Version: " + e->version;
    msg += std::string("\nTab: ") + titles::TAB_NAMES[e->tab] + (e->category.empty() ? "" : "    Category: " + e->category);
    if (e->sizeBytes > 0) msg += "\nInstalled size: " + ui::bytes(e->sizeBytes);
    msg += "\nPlaytime on AS5: " + ui::duration(st.seconds) + " (approximate)";
    msg += "\nLaunches: " + std::to_string(st.launches) + "    Last played: " + ui::ago(st.last);
    std::vector<std::string> b = { e->tab == titles::TAB_GAMES ? "Play" : "Open", "Move to tab" };
    if (inRecent) b.push_back("Remove from recent");
    b.push_back("Close");
    std::string id = e->id;
    dialogOpen(e->name, msg, b, [id, inRecent](int i) {
        AppEntry* t = findTitle(id);
        if (i == 0 && t) launchTitle(t);
        else if (i == 1 && t) moveDialog(t);
        else if (i == 2 && inRecent) {
            Profile& q = P();
            q.recent.erase(std::remove(q.recent.begin(), q.recent.end(), id), q.recent.end());
            savePrefs();
            showToast("Removed from recently played");
        }
    });
}

void powerMenu() {
    dialogOpen("Power", "Standby turns the AS5 screen dark until you press a button. To fully power off the console, use the system's own power options.",
               { "Standby", "Restart AS5", "Cancel" }, [](int i) {
        if (i == 0) go(Screen::Standby, 0.9f);
        else if (i == 1) {
            if (A.signedIn) { savePrefs(); A.signedIn = false; A.guestMode = false; A.profId.clear(); ccClose(); audio::playMusic(-1); }
            go(Screen::Boot, 0.5f);
        }
    }, 2);
}

} // namespace as5
