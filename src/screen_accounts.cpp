// AS5 account selection ("Who's playing this AS5?") and the account editor.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include <math.h>
#include <stdio.h>
#include <algorithm>

namespace as5 {

enum { ID_ADD = 900, ID_GUEST = 901, ID_POWER = 950 };

static Focus s_focus;
static double s_t0 = 0.0;
static std::vector<float> s_scale;
static int s_chosen = -1;
static double s_chosenAt = 0.0;

void accountsEnter() {
    s_t0 = A.now;
    s_chosen = -1;
    s_focus = Focus();
    int idx = 0;
    for (size_t i = 0; i < A.store.profiles.size(); i++)
        if (A.store.profiles[i].id == A.store.sys.lastProfile) idx = (int)i;
    s_focus.set(A.store.profiles.empty() ? ID_ADD : 100 + idx);
    audio::play(audio::SFX_BOOT_AMBIENCE);
    input::setLightBar(0xFFD6A0);
}

static void profileMenu(const std::string& id) {
    Profile* p = A.store.find(id);
    if (!p) return;
    std::string name = p->name;
    dialogOpen(name, "", { "Edit account", "Delete account", "Cancel" }, [id, name](int i) {
        if (i == 0) editorOpen(id);
        else if (i == 1) {
            dialogOpen("Delete " + name + "?",
                       "This removes the account, its playtime, friends list and settings from this console. It can't be undone.",
                       { "Cancel", "Delete" }, [id, name](int j) {
                if (j == 1) {
                    A.store.remove(id);
                    A.store.save();
                    audio::play(audio::SFX_SUCCESS);
                    showToast(name + " was deleted");
                    s_focus.set(A.store.profiles.empty() ? ID_ADD : 100);
                }
            }, 0);
        }
    });
}

void accountsFrame(bool in) {
    float t = (float)(A.now - s_t0);
    ui::warmBackdrop(A.back.data(), 1.0f);
    ui::bokeh(A.now, A.dt, 255);

    std::vector<Profile>& ps = A.store.profiles;
    int n = (int)ps.size() + 2;   // profiles + Guest + Add User
    if ((int)s_scale.size() != n) s_scale.assign(n, 1.0f);

    if (in && s_chosen < 0) {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
        if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
        if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
        if (moved) audio::play(audio::SFX_MOVE);
        int f = s_focus.id();
        if (input::pressed(input::CONFIRM)) {
            if (f == ID_POWER) { audio::play(audio::SFX_SELECT); powerMenu(); }
            else if (f == ID_ADD) { audio::play(audio::SFX_SELECT); editorOpen(""); }
            else { s_chosen = f; s_chosenAt = A.now; audio::play(audio::SFX_SELECT); }
        } else if ((input::pressed(input::OPTIONS) || input::pressed(input::TRIANGLE)) && f >= 100 && f < 100 + (int)ps.size()) {
            audio::play(audio::SFX_SELECT);
            profileMenu(ps[f - 100].id);
        }
    }
    if (s_chosen >= 0 && A.now - s_chosenAt > (ui::reduced() ? 0.05 : 0.38)) {
        int c = s_chosen;
        s_chosen = -2;
        if (c == ID_GUEST) signIn("");
        else if (c >= 100 && c < 100 + (int)ps.size()) signIn(ps[c - 100].id);
        else s_chosen = -1;
    }

    // header
    float hin = ui::smooth(0.0f, 0.6f, t);
    int ha = (int)(255 * hin);
    ui::textC(A.reg, 64, W * 0.5f, 150 - (1.0f - hin) * 12, "Welcome back to AS5", ui::WHITE, ha);
    ui::textC(A.reg, 32, W * 0.5f, 246, "Who's playing this AS5?", ui::SUBTLE, ha);
    ui::textR(A.reg, 34, W - ui::mx(), ui::my() + 4, clockString(), ui::WHITE, 235);

    // avatars row, centred
    float R = 108.0f, gap = 96.0f;
    float rowW = n * 2 * R + (n - 1) * gap;
    float x = (W - rowW) * 0.5f + R;
    if (rowW > W - 2 * ui::mx()) {   // many users: keep the focused one in view
        int fi = s_focus.id() >= 100 && s_focus.id() < 100 + (int)ps.size() ? s_focus.id() - 100 : 0;
        x = W * 0.5f - fi * (2 * R + gap);
    }
    float cy = 540;
    s_focus.begin();
    for (int i = 0; i < n; i++) {
        int id = i < (int)ps.size() ? 100 + i : (i == (int)ps.size() ? ID_GUEST : ID_ADD);
        float cx = x + i * (2 * R + gap);
        bool foc = s_focus.is(id);
        float target = foc ? 1.12f : 1.0f;
        if (s_chosen == id) target = 1.25f;
        s_scale[i] = ui::approach(s_scale[i], target, 14.0f, A.dt);
        float r = R * s_scale[i];
        float stagger = ui::smooth(0.1f + i * 0.06f, 0.6f + i * 0.06f, t);
        int a = (int)(255 * stagger);
        if (s_chosen >= 0 && s_chosen != id) a = a * 80 / 255;
        s_focus.add(id, 1, cx - R, cy - R, 2 * R, 2 * R);
        if (cx + r < 0 || cx - r > W) continue;
        float yy = cy + (1.0f - stagger) * 24;
        if (foc) {
            gfx::fillCircle(A.cv, cx, yy, r + 26, ui::WHITE, a * 14 / 255);
            gfx::strokeCircle(A.cv, cx, yy, r + 12, 3, ui::WHITE, a);
        }
        std::string label;
        if (id == ID_ADD) {
            gfx::fillCircle(A.cv, cx, yy, r, ui::WHITE, a * 24 / 255);
            gfx::strokeCircle(A.cv, cx, yy, r, 2, ui::WHITE, a * 90 / 255);
            ui::icon(ui::IC_PLUS, cx, yy, r * 0.7f, ui::WHITE, a);
            label = "Add User";
        } else if (id == ID_GUEST) {
            Profile g; g.guest = true;
            ui::avatar(g, cx, yy, r, a);
            label = "Guest";
        } else {
            ui::avatar(ps[i], cx, yy, r, a);
            label = ps[i].name;
        }
        ui::textC(foc ? A.bold : A.reg, 34, cx, yy + r + 34, ui::fit(A.reg, 34, label, 2 * R + gap - 20), ui::WHITE, foc ? a : a * 200 / 255);
        if (foc) {
            // controller + player number above the focused user
            float py = yy - r - 64;
            ui::icon(ui::IC_PAD, cx - 22, py, 50, ui::WHITE, a);
            ui::text(A.bold, 30, cx + 12, py - 20, "1", ui::WHITE, a);
            if (id >= 100) ui::hint(cx - 70, yy + r + 92, "Options", "Edit", a);
        }
    }
    // power button, bottom centre
    float pcx = W * 0.5f, pcy = H - 150;
    bool pf = s_focus.is(ID_POWER);
    s_focus.add(ID_POWER, 2, pcx - 40, pcy - 40, 80, 80);
    gfx::fillCircle(A.cv, pcx, pcy, 40, ui::WHITE, pf ? 255 : 30);
    ui::icon(ui::IC_POWER, pcx, pcy, 42, pf ? ui::BLACK : ui::WHITE, 255);
    if (pf) ui::textC(A.reg, 26, pcx, pcy - 96, "Power", ui::WHITE, 230);
    s_focus.end();

    ui::hintsRight({ { input::confirmName(), "Select" } }, 230);
}

// ------------------------------------------------------------------ account editor
static struct {
    bool open = false;
    std::string id;     // "" = new
    Profile draft;
    int avatarIdx = 0;
    Focus focus;
    float anim = 0.0f;
} E;

void editorOpen(const std::string& profileId) {
    E.open = true;
    E.id = profileId;
    E.anim = 0.0f;
    E.focus = Focus();
    Profile* p = A.store.find(profileId);
    if (p) E.draft = *p;
    else {
        E.draft = Profile();
        E.draft.avatar = (int)(A.store.profiles.size() % ui::generatedAvatarCount());
    }
    E.avatarIdx = ui::avatarIndexFor(E.draft);
    E.focus.set(200);
    audio::play(audio::SFX_MENU_OPEN);
    if (!p) {
        oskOpen("Choose a name", "", 16, [](bool ok, const std::string& s) {
            if (ok) E.draft.name = sanitizeName(s);
        });
    }
}

bool editorIsOpen() { return E.open; }

static void editorSave() {
    std::string name = sanitizeName(E.draft.name);
    if (name.empty()) { audio::play(audio::SFX_ERROR); showToast("Enter a name first"); E.focus.set(200); return; }
    ui::setAvatar(E.draft, E.avatarIdx);
    Profile* p = A.store.find(E.id);
    if (!p) {
        Profile& np = A.store.create(name);
        np.avatar = E.draft.avatar;
        np.avatarFile = E.draft.avatarFile;
        np.background = E.draft.background;
        np.accent = E.draft.accent;
        A.store.save();
        showToast("Account created: " + name);
    } else {
        p->name = name;
        p->avatar = E.draft.avatar;
        p->avatarFile = E.draft.avatarFile;
        p->background = E.draft.background;
        p->accent = E.draft.accent;
        A.store.save();
        if (A.signedIn && A.profId == E.id) { applyPrefs(); requestBackground(bgKeyFor(nullptr)); }
        showToast("Account saved");
    }
    audio::play(audio::SFX_SUCCESS);
    E.open = false;
}

static std::vector<ui::Row> editorRows() {
    std::vector<ui::Row> rows;
    ui::Row r;
    r = ui::Row(); r.kind = ui::ROW_ACTION; r.label = "Name";
    r.value = E.draft.name.empty() ? "Not set" : E.draft.name;
    r.action = [] { oskOpen("Name", E.draft.name, 16, [](bool ok, const std::string& s) { if (ok) E.draft.name = sanitizeName(s); }); };
    rows.push_back(r);
    r = ui::Row(); r.kind = ui::ROW_CHOICE; r.label = "Avatar"; r.ival = &E.avatarIdx;
    for (int i = 0; i < ui::avatarCount(); i++) r.choices.push_back(ui::avatarName(i));
    if (ui::avatarCount() <= ui::generatedAvatarCount()) r.note = "Add your own pictures (PNG or JPG) to /data/AS5/avatars to use them here.";
    rows.push_back(r);
    r = ui::Row(); r.kind = ui::ROW_CHOICE; r.label = "Background"; r.ival = &E.draft.background;
    for (int i = 0; i < ui::BACKGROUND_COUNT; i++) r.choices.push_back(ui::BACKGROUND_NAMES[i]);
    rows.push_back(r);
    r = ui::Row(); r.kind = ui::ROW_CHOICE; r.label = "Accent colour"; r.ival = &E.draft.accent;
    for (int i = 0; i < ui::ACCENT_COUNT; i++) r.choices.push_back(ui::ACCENTS[i].name);
    rows.push_back(r);
    r = ui::Row(); r.kind = ui::ROW_ACTION; r.label = E.id.empty() ? "Create account" : "Save changes";
    r.action = [] { editorSave(); };
    rows.push_back(r);
    r = ui::Row(); r.kind = ui::ROW_ACTION; r.label = "Cancel";
    r.action = [] { E.open = false; };
    rows.push_back(r);
    return rows;
}

void editorUpdate() {
    std::vector<ui::Row> rows = editorRows();
    if (ui::rowsHandle(rows, E.focus, 200)) return;
    if (input::pressed(input::UP) && E.focus.move(0, -1)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::DOWN) && E.focus.move(0, 1)) audio::play(audio::SFX_MOVE);
    if (input::pressed(input::BACK)) { audio::play(audio::SFX_BACK); E.open = false; }
}

void editorDraw() {
    if (!E.open) return;
    E.anim = ui::approach(E.anim, 1.0f, 14.0f, A.dt);
    int a = (int)(255 * E.anim);
    ui::dim(a * 160 / 255);
    float w = 1400, h = 820;
    float x = (W - w) * 0.5f, y = (H - h) * 0.5f + (1.0f - E.anim) * 30;
    ui::panel(x, y, w, h, 36, a);
    ui::text(A.bold, 46, x + 64, y + 52, E.id.empty() ? "Create account" : "Edit account", ui::WHITE, a);
    float pcx = x + 250, pcy = y + 400;
    gfx::fillCircle(A.cv, pcx, pcy, 160, ui::ACCENTS[E.draft.accent % ui::ACCENT_COUNT].main, a * 40 / 255);
    ui::avatarAt(E.avatarIdx, pcx, pcy, 140, a);
    ui::textC(A.bold, 36, pcx, pcy + 180, ui::fit(A.bold, 36, E.draft.name.empty() ? "New user" : E.draft.name, 420), ui::WHITE, a);
    std::vector<ui::Row> rows = editorRows();
    E.focus.begin();
    ui::rowsDraw(rows, E.focus, 200, 1, x + 500, y + 150, w - 560, 0, H, a);
    E.focus.end();
    ui::hint(x + 500, y + h - 80, input::backName(), "Close", a);
}

} // namespace as5
