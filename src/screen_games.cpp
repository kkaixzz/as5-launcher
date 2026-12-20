// AS5 "My games": games a user adds by hand to their own AS5 library.
// Cover grid with search, filter and sort; game details; Add / Edit with
// checks; delete with confirmation; custom and RAWG artwork; installation
// status from the existing game scan (user_library.h). Play only starts a
// title the scan verified, through AS5's normal launch path (launchTitle).
// Drawn inside the Home screen with the same panels, buttons, fonts and
// backdrops as the rest of AS5.
#include "games_ui.h"
#include "app.h"
#include "audio.h"
#include "input.h"
#include "user_library.h"
#include "rawg.h"
#include "stb_image.h"
#include <stdio.h>
#include <ctype.h>
#include <sys/stat.h>
#include <map>
#include <algorithm>

namespace as5 {

enum { V_GRID, V_DETAILS, V_FORM, V_RAWG };
enum {
    MG_ADD = 10, MG_FIND = 11, MG_SORT = 12, MG_FILTER = 13,
    MG_PLAY = 30, MG_EDIT = 31, MG_ART = 32, MG_CHECK = 33, MG_DELETE = 34,
    MG_ROW = 200, MG_GRID = 1000
};
enum { GR_BAR = 1, GR_ROWS = 2, GR_GRID = 3, GR_BUTTONS = 4 };

static bool s_active = false;
static int s_view = V_GRID;
static Focus s_focus;
static std::string s_query;
static int s_sort = 0;     // 0 A to Z, 1 recently added, 2 recently played
static int s_filter = 0;   // 0 all, 1 installed, 2 not verified, 3 not installed
static float s_scroll = 0.0f;
static std::string s_sel;  // title ID on the details page

// Add / Edit form
static lib::Game s_draft;
static bool s_editing = false;
static std::string s_editId;
static int s_region = 0;
static std::string s_coverName, s_bgName;   // file names inside /data/AS5/artwork
static float s_formScroll = 0.0f;

// RAWG search
static std::vector<rawg::SearchHit> s_hits;
static int s_rawgWait = rawg::NONE;
static std::string s_rawgState;
static float s_rawgScroll = 0.0f;

static const char* SORT_NAMES[3] = { "A to Z", "Recently added", "Recently played" };
static const char* FILTER_NAMES[4] = { "All games", "Installed", "Not verified", "Not installed" };

static void openDetails(const std::string& titleId);
static void openForm(const lib::Game* g);
static void startRawgSearch();
static void submitForm();

// ------------------------------------------------------------------ artwork cache
// Images are decoded once, cropped to the size they are drawn at, and kept.
// A missing, damaged, huge or unsupported file is remembered as failed and
// the caller draws a placeholder; nothing here can crash on a bad image.
struct ArtSlot { Image img; bool failed = false; };
static std::map<std::string, ArtSlot> s_art;
static int s_artLoads = 0;   // decodes this frame (one per frame keeps the UI smooth)
static const unsigned long long MAX_ART_BYTES = 8ull << 20;
static const int MAX_ART_DIM = 4096;

static void artReset() { s_art.clear(); }

static bool fileSize(const std::string& abs, unsigned long long& size) {
    struct stat st;
    if (stat(abs.c_str(), &st) != 0) return false;
    size = (unsigned long long)st.st_size;
    return true;
}

static bool checkImageFile(const std::string& rel, std::string& why) {
    std::string abs = mylib::absPath(rel);
    unsigned long long size = 0;
    if (!fileSize(abs, size)) { why = "There is no file " + abs + ". Copy the image there first (for example over FTP)."; return false; }
    if (size == 0 || size > MAX_ART_BYTES) { why = "That file is empty or larger than 8 MB."; return false; }
    int iw = 0, ih = 0, ic = 0;
    if (!stbi_info(abs.c_str(), &iw, &ih, &ic)) { why = "AS5 can't read " + abs + ". Use a PNG or JPEG image."; return false; }
    if (iw > MAX_ART_DIM || ih > MAX_ART_DIM) { why = "That image is larger than 4096 x 4096 pixels. Use a smaller copy."; return false; }
    return true;
}

static const Image* art(const std::string& rel, int w, int h, bool* failed) {
    if (failed) *failed = false;
    if (rel.empty() || w < 1 || h < 1) { if (failed) *failed = true; return nullptr; }
    std::string key = rel + "@" + std::to_string(w) + "x" + std::to_string(h);
    std::map<std::string, ArtSlot>::iterator it = s_art.find(key);
    if (it != s_art.end()) {
        if (failed) *failed = it->second.failed;
        return it->second.failed ? nullptr : &it->second.img;
    }
    if (s_artLoads >= 1) return nullptr;   // next frame
    s_artLoads++;
    if (s_art.size() >= 48) s_art.clear();
    ArtSlot& slot = s_art[key];
    std::string why;
    Image src;
    if (!checkImageFile(rel, why) || !gfx::loadImage(mylib::absPath(rel).c_str(), src, 1600) || !src.ok()) {
        slot.failed = true;
        printf("[AS5] My games: artwork not usable: %s\n", rel.c_str());
        if (failed) *failed = true;
        return nullptr;
    }
    slot.img.w = w;
    slot.img.h = h;
    slot.img.px.resize((size_t)w * h);
    gfx::scaleCover(src, w, h, slot.img.px.data());
    return &slot.img;
}

// The custom cover when it is usable, else the RAWG cover, else nothing.
static const Image* coverImage(const lib::Game& g, int w, int h) {
    bool failed = false;
    if (!g.coverFile.empty()) {
        const Image* im = art(g.coverFile, w, h, &failed);
        if (im || !failed) return im;
    }
    if (!g.rawgCover.empty()) return art(g.rawgCover, w, h, &failed);
    return nullptr;
}

static void drawCover(const lib::Game& g, float x, float y, float w, float h, int a) {
    const Image* im = coverImage(g, (int)w, (int)h);
    if (im) { gfx::drawImage(A.cv, *im, x, y, w, h, 18, a); return; }
    gfx::fillRoundRect(A.cv, x, y, w, h, 18, mkRGB(30, 32, 40), a * 235 / 255);
    gfx::strokeRoundRect(A.cv, x, y, w, h, 18, 1.5f, ui::WHITE, a * 30 / 255);
    AppEntry* e = g.titleId.empty() ? nullptr : mylib::installedEntry(g.titleId);
    if (e && e->icon.ok()) {   // the console's own icon, only for a verified install
        float s = w * 0.7f;
        gfx::drawImage(A.cv, e->icon, x + (w - s) * 0.5f, y + h * 0.16f, s, s, 14, a);
    } else {
        std::string ini = ui::initials(g.name.empty() ? std::string("?") : g.name);
        ui::textC(A.bold, 72, x + w * 0.5f, y + h * 0.30f, ini, ui::WHITE, a * 200 / 255);
    }
    if (!g.titleId.empty()) ui::textC(A.reg, 22, x + w * 0.5f, y + h - 44, g.titleId, ui::MUTED, a);
}

// Backdrop for the details page: custom background, RAWG background, then the covers.
static void requestGameBackground(const lib::Game& g) {
    const std::string* opts[4] = { &g.backgroundFile, &g.rawgBackground, &g.coverFile, &g.rawgCover };
    for (int i = 0; i < 4; i++) {
        if (opts[i]->empty()) continue;
        bool failed = false;
        if (art(*opts[i], 96, 54, &failed)) { requestBackground(mylib::absPath(*opts[i])); return; }
        if (!failed) return;   // still checking this one
    }
    requestBackground(bgKeyFor(nullptr));
}

// ------------------------------------------------------------------ helpers
static std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static std::string clip(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    size_t k = n;
    while (k > 0 && (((unsigned char)s[k]) & 0xC0) == 0x80) k--;
    return s.substr(0, k) + "...";
}

static std::string orNotSet(const std::string& s) { return s.empty() ? std::string("Not set") : s; }

static uint32_t statusColor(int st) {
    switch (st) {
    case lib::ST_INSTALLED: return ui::GREEN;
    case lib::ST_NOT_INSTALLED: return ui::RED;
    case lib::ST_UNVERIFIED: return ui::MUTED;
    default: return ui::accent();
    }
}

static float statusPill(int st, float x, float y, int a) {
    std::string s = lib::statusName(st);
    float w = A.bold.width(20, s) + 48;
    gfx::fillRoundRect(A.cv, x, y, w, 36, 18, ui::BLACK, a * 170 / 255);
    gfx::fillCircle(A.cv, x + 18, y + 18, 7, statusColor(st), a);
    ui::text(A.bold, 20, x + 32, y + 6, s, ui::WHITE, a);
    return w;
}

static void header(const std::string& title, const std::string& sub) {
    float y = ui::my() + 10;
    ui::text(A.bold, 48, ui::mx(), y, title, ui::WHITE, 255);
    if (!sub.empty()) ui::text(A.reg, 28, ui::mx() + A.bold.width(48, title) + 28, y + 14, ui::fit(A.reg, 28, sub, 900), ui::MUTED, 255);
    ui::textR(A.reg, 34, W - ui::mx(), y + 6, clockString(), ui::WHITE, 235);
}

static std::string libraryOwner() {
    return mylib::isGuestLibrary() ? std::string("Guest session: not saved") : P().name + "'s library";
}

static bool persist() {
    std::string err;
    if (mylib::save(err)) return true;
    audio::play(audio::SFX_ERROR);
    dialogOpen("Couldn't save your library", err, { "OK" }, nullptr);
    return false;
}

static void formError(const std::string& msg) {
    audio::play(audio::SFX_ERROR);
    dialogOpen("Check this game", msg, { "OK" }, nullptr);
}

static void scrollRows(std::vector<ui::Row>& rows, float& scroll, float rw, float top, float bottom) {
    int ri = s_focus.id() - MG_ROW;
    if (ri >= 0 && ri < (int)rows.size()) {
        float rt = ui::rowTop(rows, ri, rw);
        float target = scroll;
        if (rt - scroll > bottom - top - 200) target = rt - (bottom - top - 200);
        if (rt - scroll < 0) target = rt;
        scroll = ui::approach(scroll, target, 14.0f, A.dt);
    }
}

// ------------------------------------------------------------------ open / close
bool gamesUiActive() { return s_active; }

void gamesUiOpen() {
    s_active = true;
    s_view = V_GRID;
    s_scroll = 0.0f;
    s_focus = Focus();
    s_focus.set(MG_GRID);
    artReset();
    std::string err = mylib::loadError();
    if (!err.empty()) dialogOpen("My games", err, { "OK" }, nullptr);
}

void gamesUiClose() {
    s_active = false;
    s_view = V_GRID;
}

static void openDetails(const std::string& titleId) {
    s_sel = titleId;
    s_view = V_DETAILS;
    s_focus.set(MG_PLAY);
}

static void backToGrid() {
    s_view = V_GRID;
    s_focus.set(MG_GRID);
}

// ------------------------------------------------------------------ actions
static void playGame(const lib::Game& g) {
    mylib::Check c = mylib::check(g.titleId);
    AppEntry* e = c.status == lib::ST_INSTALLED ? findTitle(g.titleId) : nullptr;
    std::string name = g.name.empty() ? g.titleId : g.name;
    if (!e) {
        audio::play(audio::SFX_ERROR);
        std::string msg;
        if (c.status == lib::ST_NOT_INSTALLED)
            msg = "The console's game list does not include " + g.titleId + ". Install the game, or check the title ID you entered, then try again.";
        else if (c.status == lib::ST_UNVERIFIED)
            msg = "AS5 can't confirm that " + g.titleId + " is installed. " + c.why + " AS5 only starts games it can verify, so nothing was started.";
        else
            msg = "AS5 hasn't checked yet whether " + g.titleId + " is installed. Choose Check installation (or wait for the game scan to finish), then try again.";
        dialogOpen("Can't start " + name, msg, { "OK" }, nullptr);
        mylib::logLaunch(g.titleId, std::string("not started, status ") + lib::statusName(c.status));
        return;
    }
    launchTitle(e);   // AS5's normal launch path (session tracking, error dialog)
    bool accepted = A.store.sys.pendingTitle == g.titleId;   // cleared again when the system refuses
    mylib::logLaunch(g.titleId, accepted ? "launch request accepted by the system" : "launch request refused by the system (error shown)");
}

static void askArtFile(const std::string& id, bool cover) {
    lib::Game* g = mylib::current().find(id);
    if (!g) return;
    std::string cur = cover ? g->coverFile : g->backgroundFile;
    if (cur.compare(0, 8, "artwork/") == 0) cur = cur.substr(8);
    oskOpen(cover ? "Cover: file name in /data/AS5/artwork" : "Background: file name in /data/AS5/artwork", cur, 60,
            [id, cover](bool ok, const std::string& s) {
        if (!ok) return;
        std::string err;
        if (!lib::validArtworkName(s, err)) { formError(err); return; }
        std::string rel = "artwork/" + s;
        if (!checkImageFile(rel, err)) { formError(err); return; }
        lib::Game* t = mylib::current().find(id);
        if (!t) return;
        std::string before = cover ? t->coverFile : t->backgroundFile;
        if (cover) t->coverFile = rel; else t->backgroundFile = rel;
        t->edited = wallTime();
        artReset();
        if (persist()) { audio::play(audio::SFX_SUCCESS); showToast(cover ? "Custom cover set" : "Custom background set"); }
        else if (lib::Game* u = mylib::current().find(id)) { if (cover) u->coverFile = before; else u->backgroundFile = before; }
    });
}

static void restoreArt(const std::string& id, bool hasRawg) {
    lib::Game* t = mylib::current().find(id);
    if (!t) return;
    lib::Game before = *t;
    t->coverFile.clear();
    t->backgroundFile.clear();
    t->edited = wallTime();
    artReset();
    if (!persist()) { if (lib::Game* u = mylib::current().find(id)) *u = before; return; }
    showToast(hasRawg ? "Original RAWG artwork restored" : "Custom artwork removed");
}

static void artworkMenu(const lib::Game& g) {
    std::string id = g.titleId;
    bool custom = !g.coverFile.empty() || !g.backgroundFile.empty();
    bool hasRawg = !g.rawgCover.empty() || !g.rawgBackground.empty();
    auto now = [](const std::string& c, const std::string& r) {
        if (!c.empty()) return "custom (" + (c.size() > 8 ? c.substr(8) : c) + ")";
        return r.empty() ? std::string("placeholder") : std::string("RAWG");
    };
    std::string msg = "Cover: " + now(g.coverFile, g.rawgCover) + "\nBackground: " + now(g.backgroundFile, g.rawgBackground) +
                      "\nCustom images: copy a PNG or JPEG into /data/AS5/artwork/ (for example over FTP), then enter its file name. "
                      "There is no file picker on the console. A custom image never replaces the RAWG original.";
    std::vector<std::string> b = { "Custom cover", "Custom background" };
    if (custom) b.push_back(hasRawg ? "Restore RAWG art" : "Remove custom art");
    dialogOpen("Artwork", msg, b, [id, custom, hasRawg](int i) {
        if (i == 0) askArtFile(id, true);
        else if (i == 1) askArtFile(id, false);
        else if (i == 2 && custom) restoreArt(id, hasRawg);
    });
}

static void confirmDelete(const lib::Game& g) {
    std::string id = g.titleId;
    dialogOpen("Delete " + (g.name.empty() ? id : g.name) + "?",
               "This removes " + id + " from your AS5 library only. The game on the console is not touched, and image files in /data/AS5/artwork are kept.",
               { "Cancel", "Delete" }, [id](int i) {
        if (i != 1) return;
        lib::Library& L = mylib::current();
        lib::Game* g = L.find(id);
        if (!g) return;
        lib::Game backup = *g;
        L.remove(id);
        std::string err;
        if (!mylib::save(err)) {
            std::string e2;
            L.add(backup, e2);   // put it back: the file still has it
            audio::play(audio::SFX_ERROR);
            dialogOpen("Couldn't delete", err, { "OK" }, nullptr);
            return;
        }
        mylib::forget(id);
        backToGrid();
        showToast("Deleted from My games");
    }, 0);
}

// ------------------------------------------------------------------ grid
static std::vector<int> visibleGames() {
    lib::Library& L = mylib::current();
    std::vector<int> out;
    std::string q = lower(s_query);
    for (int i = 0; i < (int)L.games.size(); i++) {
        const lib::Game& g = L.games[i];
        if (!q.empty() && lower(g.name).find(q) == std::string::npos && lower(g.titleId).find(q) == std::string::npos) continue;
        if (s_filter != 0) {
            int st = mylib::check(g.titleId).status;
            if (s_filter == 1 && st != lib::ST_INSTALLED) continue;
            if (s_filter == 2 && st != lib::ST_ADDED && st != lib::ST_UNVERIFIED) continue;
            if (s_filter == 3 && st != lib::ST_NOT_INSTALLED) continue;
        }
        out.push_back(i);
    }
    Profile& p = P();
    std::stable_sort(out.begin(), out.end(), [&L, &p](int a, int b) {
        const lib::Game& x = L.games[a];
        const lib::Game& y = L.games[b];
        if (s_sort == 1 && x.added != y.added) return x.added > y.added;
        if (s_sort == 2) {   // launches recorded by AS5 (Profile::stats)
            long long lx = 0, ly = 0;
            auto ix = p.stats.find(x.titleId); if (ix != p.stats.end()) lx = ix->second.last;
            auto iy = p.stats.find(y.titleId); if (iy != p.stats.end()) ly = iy->second.last;
            if (lx != ly) return lx > ly;
        }
        return lower(x.name) < lower(y.name);
    });
    return out;
}

static void openSearch() {
    oskOpen("Search My games", s_query, 24, [](bool ok, const std::string& s) {
        if (!ok) return;
        s_query = s;
        s_scroll = 0.0f;
        s_focus.set(MG_GRID);
    });
}

static void gridView(bool in) {
    lib::Library& L = mylib::current();
    std::vector<int> list = visibleGames();
    int n = (int)list.size();
    const int COLS = 6;
    const float TW = 240, TH = 300, GX = 52, RH = 400;
    if (in) {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
        if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
        if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
        if (moved) audio::play(audio::SFX_MOVE);
        int f = s_focus.id();
        if (input::pressed(input::CONFIRM)) {
            if (f == MG_ADD) { audio::play(audio::SFX_SELECT); openForm(nullptr); return; }
            else if (f == MG_FIND) { audio::play(audio::SFX_SELECT); openSearch(); }
            else if (f == MG_SORT) { audio::play(audio::SFX_SELECT); s_sort = (s_sort + 1) % 3; }
            else if (f == MG_FILTER) { audio::play(audio::SFX_SELECT); s_filter = (s_filter + 1) % 4; s_scroll = 0.0f; }
            else if (f >= MG_GRID && f < MG_GRID + n) {
                audio::play(audio::SFX_SELECT);
                openDetails(L.games[list[f - MG_GRID]].titleId);
                return;
            }
        } else if (input::pressed(input::SQUARE)) {
            audio::play(audio::SFX_SELECT);
            openForm(nullptr);
            return;
        } else if (input::pressed(input::BACK)) {
            audio::play(audio::SFX_BACK);
            if (!s_query.empty()) { s_query.clear(); s_focus.set(MG_GRID); }
            else { gamesUiClose(); return; }
        }
    }
    int f = s_focus.id();
    requestBackground(bgKeyFor(nullptr));
    drawBackground();
    ui::dim(120);
    s_focus.begin();
    header("My games", libraryOwner());

    float y = 150;
    std::string head = s_query.empty() ? std::string(FILTER_NAMES[s_filter]) : "Results for \"" + s_query + "\"";
    ui::text(A.bold, 40, ui::mx(), y, ui::fit(A.bold, 40, head, 420), ui::WHITE, 255);
    ui::text(A.reg, 24, ui::mx(), y + 54, std::to_string(n) + " of " + std::to_string(L.games.size()) + " games", ui::MUTED, 255);
    struct Btn { int id; float w; std::string label; int ic; bool primary; };
    Btn bs[4] = {
        { MG_SORT, 400, std::string("Sort: ") + SORT_NAMES[s_sort], ui::IC_SORT, false },
        { MG_FILTER, 380, std::string("Show: ") + FILTER_NAMES[s_filter], ui::IC_CHECK, false },
        { MG_FIND, 190, "Search", ui::IC_SEARCH, false },
        { MG_ADD, 250, "Add game", ui::IC_PLUS, true },
    };
    float bx = W - ui::mx();
    for (int i = 0; i < 4; i++) {
        bx -= bs[i].w;
        s_focus.add(bs[i].id, GR_BAR, bx, y - 4, bs[i].w, 64);
        ui::button(bx, y - 4, bs[i].w, 64, bs[i].label, s_focus.is(bs[i].id), bs[i].primary, 255, bs[i].ic);
        bx -= 20;
    }

    float gy = 260;
    if (f >= MG_GRID && f < MG_GRID + n) {
        int r = (f - MG_GRID) / COLS;
        s_scroll = ui::approach(s_scroll, r > 0 ? (r - 1) * RH + RH * 0.5f : 0.0f, 12.0f, A.dt);
    }
    if (n == 0) {
        if (L.games.empty()) {
            ui::text(A.bold, 40, ui::mx(), gy + 40, "Your library is empty", ui::WHITE, 255);
            ui::text(A.reg, 28, ui::mx(), gy + 110, "Choose Add game (or press Square) to add a game with its PS4 title ID, like CUSA12345, and its installed version.", ui::SUBTLE, 255);
            ui::text(A.reg, 26, ui::mx(), gy + 156, "Each AS5 account has its own library. Installed games found by the AS5 game scan are checked automatically.", ui::MUTED, 255);
        } else {
            ui::text(A.bold, 40, ui::mx(), gy + 40, "Nothing matches", ui::WHITE, 255);
            ui::text(A.reg, 28, ui::mx(), gy + 110, "Change Show, or press Back to clear the search.", ui::SUBTLE, 255);
        }
    }
    for (int i = 0; i < n; i++) {
        const lib::Game& g = L.games[list[i]];
        float tx = ui::mx() + (i % COLS) * (TW + GX);
        float ty = gy + (i / COLS) * RH - s_scroll;
        int id = MG_GRID + i;
        s_focus.add(id, GR_GRID, tx, ty, TW, TH);
        if (ty + RH < 240 || ty > H) continue;
        bool foc = s_focus.is(id);
        drawCover(g, tx, ty, TW, TH, 255);
        statusPill(mylib::check(g.titleId).status, tx + 10, ty + 10, 255);
        if (foc) ui::focusRing(tx, ty, TW, TH, 18, 255);
        ui::text(foc ? A.bold : A.reg, 26, tx, ty + TH + 14, ui::fit(A.reg, 26, g.name, TW), ui::WHITE, foc ? 255 : 210);
        ui::text(A.reg, 22, tx, ty + TH + 50, g.titleId + "  v" + g.version, ui::MUTED, 255);
    }
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Details" }, { "Square", "Add game" }, { input::backName(), "Back" } }, 255);
}

// ------------------------------------------------------------------ details
static void detailsView(bool in) {
    lib::Library& L = mylib::current();
    lib::Game* gp = L.find(s_sel);
    if (!gp) { backToGrid(); return; }
    lib::Game g = *gp;   // a copy: the actions below may change the library
    mylib::Check c = mylib::check(g.titleId);
    if (in) {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
        if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
        if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
        if (moved) audio::play(audio::SFX_MOVE);
        int f = s_focus.id();
        if (input::pressed(input::CONFIRM)) {
            if (f == MG_PLAY) playGame(g);
            else if (f == MG_EDIT) { audio::play(audio::SFX_SELECT); openForm(&g); return; }
            else if (f == MG_ART) { audio::play(audio::SFX_SELECT); artworkMenu(g); }
            else if (f == MG_CHECK) {
                audio::play(audio::SFX_SELECT);
                mylib::verifyOne(g.titleId);
                c = mylib::check(g.titleId);
                showToast(std::string(lib::statusName(c.status)) + "  (logged to /data/AS5/detect.log)", 4.0);
            }
            else if (f == MG_DELETE) { audio::play(audio::SFX_SELECT); confirmDelete(g); }
        } else if (input::pressed(input::BACK)) {
            audio::play(audio::SFX_BACK);
            backToGrid();
            return;
        }
    }

    requestGameBackground(g);
    drawBackground();
    ui::dim(150);
    s_focus.begin();
    header("My games", libraryOwner());
    float cx = ui::mx(), cy = 160, CW = 360, CH = 450;
    drawCover(g, cx, cy, CW, CH, 255);

    float x = cx + CW + 60, y = cy;
    float wmax = W - ui::mx() - x;
    ui::text(A.bold, 56, x, y, ui::fit(A.bold, 56, g.name, wmax), ui::WHITE, 255);
    y += 82;
    std::string line = g.titleId + "  |  " + lib::regionName(g.region);
    if (!g.releaseDate.empty()) line += "  |  Released " + g.releaseDate;
    ui::text(A.reg, 28, x, y, ui::fit(A.reg, 28, line, wmax), ui::SUBTLE, 255);
    y += 54;
    statusPill(c.status, x, y, 255);
    y += 48;
    std::vector<std::string> wl = ui::wrap(A.reg, 24, c.why, wmax);
    for (size_t i = 0; i < wl.size() && i < 2; i++) { ui::text(A.reg, 24, x, y, wl[i], ui::MUTED, 255); y += 32; }
    y += 18;

    std::string consoleVer;
    if (c.status == lib::ST_INSTALLED) consoleVer = c.consoleVersion.empty() ? std::string("Not reported by the console") : c.consoleVersion;
    else consoleVer = "Not verified";
    struct KV { std::string k, v; };
    std::vector<KV> kv = {
        { "Installed version (you entered)", g.version },
        { "Version reported by the console", consoleVer },
        { "Developer", orNotSet(g.developer) },
        { "Publisher", orNotSet(g.publisher) },
        { "Genres", orNotSet(g.genres) },
        { "RAWG", g.rawgId ? "Linked: " + g.rawgName : std::string("Not linked") },
    };
    float colW = (wmax - 40) / 2;
    for (size_t i = 0; i < kv.size(); i++) {
        float kx = x + (i % 2) * (colW + 40), ky = y + (i / 2) * 76;
        ui::text(A.reg, 22, kx, ky, kv[i].k, ui::MUTED, 255);
        ui::text(A.bold, 28, kx, ky + 28, ui::fit(A.bold, 28, kv[i].v, colW), ui::WHITE, 255);
    }
    y += 3 * 76 + 14;

    std::string desc = g.description.empty() ? std::string("No description yet. Add one with Edit, or link the game to RAWG.") : clip(g.description, 1500);
    for (auto& ch : desc) if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    std::vector<std::string> dl = ui::wrap(A.reg, 26, desc, wmax);
    int maxLines = (int)((860.0f - y) / 36.0f);
    for (int i = 0; i < (int)dl.size() && i < maxLines; i++) {
        std::string t = dl[i];
        if (i == maxLines - 1 && (int)dl.size() > maxLines) t = ui::fit(A.reg, 26, t + " ...", wmax);
        ui::text(A.reg, 26, x, y, t, ui::SUBTLE, 255);
        y += 36;
    }

    struct B { int id; const char* label; int ic; float w; };
    B bs[5] = {
        { MG_PLAY, "Play", ui::IC_PLAY, 240 }, { MG_EDIT, "Edit", ui::IC_EDIT, 200 },
        { MG_ART, "Artwork", ui::IC_DISPLAY, 230 }, { MG_CHECK, "Check installation", ui::IC_CHECK, 350 },
        { MG_DELETE, "Delete", ui::IC_TRASH, 210 },
    };
    float bx = ui::mx(), by = 890;
    for (int i = 0; i < 5; i++) {
        s_focus.add(bs[i].id, GR_BUTTONS, bx, by, bs[i].w, 76);
        bool primary = bs[i].id == MG_PLAY && c.status == lib::ST_INSTALLED;
        ui::button(bx, by, bs[i].w, 76, bs[i].label, s_focus.is(bs[i].id), primary, 255, bs[i].ic);
        bx += bs[i].w + 20;
    }
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Select" }, { input::backName(), "Back" } }, 255);
}

// ------------------------------------------------------------------ add / edit
static void openForm(const lib::Game* g) {
    s_editing = g != nullptr;
    s_draft = g ? *g : lib::Game();
    s_editId = g ? g->titleId : std::string();
    s_region = s_draft.region;
    s_coverName = s_draft.coverFile.compare(0, 8, "artwork/") == 0 ? s_draft.coverFile.substr(8) : std::string();
    s_bgName = s_draft.backgroundFile.compare(0, 8, "artwork/") == 0 ? s_draft.backgroundFile.substr(8) : std::string();
    s_formScroll = 0.0f;
    s_view = V_FORM;
    s_focus.forget(GR_ROWS);
    s_focus.set(MG_ROW);
}

static void leaveForm() {
    if (s_editing && mylib::current().find(s_editId)) openDetails(s_editId);
    else backToGrid();
}

static ui::Row fieldRow(const std::string& label, std::string* field, size_t maxLen, bool required, const std::string& note) {
    ui::Row r;
    r.kind = ui::ROW_ACTION;
    r.label = label + (required ? " *" : "");
    r.value = field->empty() ? std::string(required ? "Required" : "Not set") : clip(*field, 44);
    r.note = note;
    size_t ml = std::max(maxLen, field->size());
    r.action = [field, label, ml] {
        oskOpen(label, *field, ml, [field](bool ok, const std::string& s) { if (ok) *field = s; });
    };
    return r;
}

static std::vector<ui::Row> formRows() {
    std::vector<ui::Row> rows;
    rows.push_back(fieldRow("Game name", &s_draft.name, 128, true, ""));
    rows.push_back(fieldRow("PS4 title ID", &s_draft.titleId, 12, true,
        "4 letters and 5 digits, like CUSA12345 (shown in the console's game information). RAWG has no title IDs, so you always enter it."));
    rows.push_back(fieldRow("Installed version", &s_draft.version, 8, true,
        "The version installed on your console, like 01.00 or 1.05. Kept as you type it; the version the console reports is shown separately."));
    ui::Row reg;
    reg.kind = ui::ROW_CHOICE;
    reg.label = "Region *";
    reg.ival = &s_region;
    for (int i = 0; i < lib::REGION_COUNT; i++) reg.choices.push_back(lib::regionName(i));
    rows.push_back(reg);
    rows.push_back(fieldRow("Description", &s_draft.description, 240, false, ""));
    rows.push_back(fieldRow("Developer", &s_draft.developer, 64, false, ""));
    rows.push_back(fieldRow("Publisher", &s_draft.publisher, 64, false, ""));
    rows.push_back(fieldRow("Release date", &s_draft.releaseDate, 10, false, "YYYY, YYYY-MM or YYYY-MM-DD."));
    rows.push_back(fieldRow("Custom cover file", &s_coverName, 60, false,
        "A PNG or JPEG you copied into /data/AS5/artwork/ (for example over FTP). Enter only the file name. The console has no file picker for AS5."));
    rows.push_back(fieldRow("Custom background file", &s_bgName, 60, false, "Also a file name in /data/AS5/artwork/."));
    ui::Row rw;
    rw.kind = ui::ROW_ACTION;
    rw.label = "Fill in from RAWG";
    rw.value = s_draft.rawgId ? "Linked: " + clip(s_draft.rawgName, 30) : std::string(rawg::hasKey() ? "" : "No key");
    rw.note = "Optional. Fills empty fields and artwork from the RAWG database. Never fills the title ID, version or region.";
    rw.action = [] { startRawgSearch(); };
    rows.push_back(rw);
    ui::Row sv;
    sv.kind = ui::ROW_ACTION;
    sv.label = s_editing ? "Save changes" : "Add to library";
    sv.action = [] { submitForm(); };
    rows.push_back(sv);
    ui::Row cn;
    cn.kind = ui::ROW_ACTION;
    cn.label = "Cancel";
    cn.action = [] { leaveForm(); };
    rows.push_back(cn);
    return rows;
}

static bool artFromName(const std::string& name, const std::string& original, std::string& out, std::string& err) {
    out.clear();
    if (name.empty()) return true;
    if (!lib::validArtworkName(name, err)) return false;
    out = "artwork/" + name;
    if (out == original) return true;   // unchanged: keep it even if the file is gone
    return checkImageFile(out, err);
}

static void duplicateDialog(const lib::Game& g) {
    lib::Game* ex = mylib::current().find(g.titleId);
    std::string exName = ex ? ex->name : g.titleId;
    lib::Game copy = g;
    copy.added = 0;   // keep the existing entry's date
    dialogOpen("Already in your library",
               g.titleId + " is already in your library as \"" + exName + "\". AS5 keeps one entry per title ID. "
               "Merge copies the fields you filled in onto that entry, including the version you typed.",
               { "Cancel", "Merge" }, [copy](int i) {
        if (i != 1) return;
        lib::Library& L = mylib::current();
        lib::Game* t = L.find(copy.titleId);
        if (!t) return;
        lib::Game before = *t;
        L.merge(copy);
        if (lib::Game* m = L.find(copy.titleId)) m->edited = wallTime();
        std::string err;
        if (!mylib::save(err)) {
            if (lib::Game* u = L.find(copy.titleId)) *u = before;
            audio::play(audio::SFX_ERROR);
            dialogOpen("Couldn't save your library", err, { "OK" }, nullptr);
            return;
        }
        artReset();
        openDetails(copy.titleId);
        showToast("Merged into the existing entry");
    }, 0);
}

static void submitForm() {
    lib::Game g = s_draft;
    std::string err, id;
    g.name = lib::cleanText(g.name, 128);
    if (g.name.empty()) { formError("Enter the game's name."); return; }
    if (!lib::normalizeTitleId(g.titleId, id, err)) { formError(err); return; }
    g.titleId = id;
    g.version = lib::cleanText(g.version, 16);
    if (!lib::validVersion(g.version, err)) { formError(err); return; }
    g.region = s_region;
    if (g.description.size() > 4000) g.description = g.description.substr(0, 4000);
    g.developer = lib::cleanText(g.developer, 200);
    g.publisher = lib::cleanText(g.publisher, 200);
    g.releaseDate = lib::cleanText(g.releaseDate, 10);
    if (!lib::validReleaseDate(g.releaseDate, err)) { formError(err); return; }
    lib::Library& L = mylib::current();
    lib::Game* old = s_editing ? L.find(s_editId) : nullptr;
    if (s_editing && !old) { formError("This game is no longer in your library."); return; }
    std::string cover, bg;
    if (!artFromName(s_coverName, old ? old->coverFile : std::string(), cover, err)) { formError(err); return; }
    if (!artFromName(s_bgName, old ? old->backgroundFile : std::string(), bg, err)) { formError(err); return; }
    g.coverFile = cover;
    g.backgroundFile = bg;
    long long now = wallTime();
    g.edited = now;
    if (s_editing) {
        lib::Game before = *old;
        g.added = before.added;
        if (!L.update(s_editId, g, err)) { formError(err); return; }
        std::string serr;
        if (!mylib::save(serr)) {
            std::string e2;
            L.update(g.titleId, before, e2);
            formError(serr);
            return;
        }
        if (g.titleId != s_editId) { mylib::forget(s_editId); mylib::forget(g.titleId); }
        artReset();
        openDetails(g.titleId);
        showToast("Saved");
    } else {
        g.added = now;
        lib::Library::AddResult r = L.add(g, err);
        if (r == lib::Library::DUPLICATE) { duplicateDialog(g); return; }
        if (r != lib::Library::ADDED) { formError(err); return; }
        std::string serr;
        if (!mylib::save(serr)) { L.remove(g.titleId); formError(serr); return; }
        mylib::forget(g.titleId);   // a new entry starts as Added to Library
        artReset();
        openDetails(g.titleId);
        audio::play(audio::SFX_SUCCESS);
        showToast(mylib::isGuestLibrary() ? "Added (guest session: not saved)" : "Added to your library");
    }
}

static void formView(bool in) {
    std::vector<ui::Row> rows = formRows();
    if (in) {
        bool handled = ui::rowsHandle(rows, s_focus, MG_ROW);
        if (s_view != V_FORM || !s_active) return;
        if (handled) rows = formRows();
        else {
            bool moved = false;
            if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
            if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
            if (moved) audio::play(audio::SFX_MOVE);
            if (input::pressed(input::BACK)) {
                audio::play(audio::SFX_BACK);
                dialogOpen("Discard changes?", "Nothing you typed on this page is saved.", { "Keep editing", "Discard" },
                           [](int i) { if (i == 1) leaveForm(); }, 0);
            }
        }
    }
    requestBackground(bgKeyFor(nullptr));
    drawBackground();
    ui::dim(170);
    s_focus.begin();
    header(s_editing ? "Edit game" : "Add game", libraryOwner());
    lib::Game pv = s_draft;
    std::string err;
    pv.coverFile = (!s_coverName.empty() && lib::validArtworkName(s_coverName, err)) ? "artwork/" + s_coverName : std::string();
    float px = ui::mx(), py = 170;
    drawCover(pv, px, py, 360, 450, 255);
    ui::text(A.bold, 30, px, py + 472, ui::fit(A.bold, 30, pv.name.empty() ? std::string("New game") : pv.name, 360), ui::WHITE, 255);
    ui::text(A.reg, 24, px, py + 514, pv.titleId.empty() ? std::string("Title ID not set") : pv.titleId, ui::MUTED, 255);
    ui::text(A.reg, 22, px, py + 556, "* required", ui::MUTED, 255);
    float rx = ui::mx() + 440, rw = W - ui::mx() - rx, top = 160, bottom = H - 120;
    scrollRows(rows, s_formScroll, rw, top, bottom);
    ui::rowsDraw(rows, s_focus, MG_ROW, GR_ROWS, rx, top - s_formScroll, rw, top - 10, bottom, 255);
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Select" }, { input::backName(), "Cancel" } }, 255);
}

// ------------------------------------------------------------------ RAWG search
static void startRawgSearch() {
    if (!rawg::hasKey()) {
        dialogOpen("RAWG is not set up", "Add your RAWG API key in Settings > Network to search RAWG. My games works fully without it.", { "OK" }, nullptr);
        return;
    }
    oskOpen("Search RAWG (PS4 games)", lib::cleanText(s_draft.name, 64), 64, [](bool ok, const std::string& q) {
        if (!ok) return;
        std::string err;
        if (!rawg::startSearch(q, err)) { audio::play(audio::SFX_ERROR); dialogOpen("RAWG", err, { "OK" }, nullptr); return; }
        s_hits.clear();
        s_rawgWait = rawg::SEARCH;
        s_rawgState.clear();
        s_rawgScroll = 0.0f;
        s_view = V_RAWG;
        s_focus.forget(GR_ROWS);
        s_focus.set(MG_ROW);
    });
}

// Fills only the fields that are still empty, and links the RAWG artwork.
// The title ID, version and region are never touched.
static void applyRawg(const rawg::Result& r) {
    const rawg::Details& d = r.details;
    int filled = 0;
    auto fill = [&filled](std::string& dst, const std::string& v) {
        if (dst.empty() && !v.empty()) { dst = v; filled++; }
    };
    fill(s_draft.name, d.name);
    fill(s_draft.description, d.description);
    fill(s_draft.developer, d.developers);
    fill(s_draft.publisher, d.publishers);
    fill(s_draft.releaseDate, d.released);
    fill(s_draft.genres, d.genres);
    s_draft.rawgId = d.id;
    s_draft.rawgName = d.name;
    if (!r.coverRel.empty()) s_draft.rawgCover = r.coverRel;
    if (!r.backgroundRel.empty()) s_draft.rawgBackground = r.backgroundRel;
    artReset();
    std::string msg = "Filled " + std::to_string(filled) + " empty fields from RAWG; fields you had typed were kept. "
                      "The title ID, version and region are always yours to enter. Choose " +
                      std::string(s_editing ? "Save changes" : "Add to library") + " to keep this.";
    if (!r.artNote.empty()) msg += "\n" + r.artNote;
    dialogOpen("Linked to " + d.name, msg, { "OK" }, nullptr);
}

static void rawgView(bool in) {
    rawg::Result r;
    if (s_rawgWait == rawg::SEARCH && rawg::takeResult(rawg::SEARCH, r)) {
        s_rawgWait = rawg::NONE;
        if (!r.ok) { s_rawgState = r.error; audio::play(audio::SFX_ERROR); }
        else {
            s_hits = r.hits;
            s_rawgState = s_hits.empty() ? std::string("RAWG has no PS4 game with that name. Press Back and try a shorter name.")
                                         : std::string("Choose your game. Your title ID stays exactly as you typed it.") + (r.fromCache ? " (saved results)" : "");
        }
        s_focus.set(MG_ROW);
    } else if (s_rawgWait == rawg::DETAILS && rawg::takeResult(rawg::DETAILS, r)) {
        s_rawgWait = rawg::NONE;
        if (!r.ok) { s_rawgState = r.error; audio::play(audio::SFX_ERROR); }
        else { s_view = V_FORM; applyRawg(r); return; }
    }
    std::vector<ui::Row> rows;
    for (size_t i = 0; i < s_hits.size(); i++) {
        ui::Row h;
        h.kind = ui::ROW_ACTION;
        h.label = clip(s_hits[i].name, 60);
        h.value = s_hits[i].released.size() >= 4 ? s_hits[i].released.substr(0, 4) : std::string();
        long long rid = s_hits[i].id;
        h.action = [rid] {
            std::string err;
            if (!rawg::startDetails(rid, err)) { audio::play(audio::SFX_ERROR); dialogOpen("RAWG", err, { "OK" }, nullptr); return; }
            s_rawgWait = rawg::DETAILS;
        };
        rows.push_back(h);
    }
    if (in) {
        bool handled = s_rawgWait == rawg::NONE && ui::rowsHandle(rows, s_focus, MG_ROW);
        if (!handled) {
            bool moved = false;
            if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
            if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
            if (moved) audio::play(audio::SFX_MOVE);
            if (input::pressed(input::BACK)) {
                audio::play(audio::SFX_BACK);
                s_rawgWait = rawg::NONE;   // a late answer is ignored
                s_view = V_FORM;
                return;
            }
        }
    }
    requestBackground(bgKeyFor(nullptr));
    drawBackground();
    ui::dim(170);
    s_focus.begin();
    header("Find on RAWG", "PS4 games. Data and images from RAWG.io");
    std::string state = s_rawgWait == rawg::SEARCH ? std::string("Searching RAWG...")
                      : s_rawgWait == rawg::DETAILS ? std::string("Loading details and artwork from RAWG...") : s_rawgState;
    float y = 160;
    std::vector<std::string> sl = ui::wrap(A.reg, 28, state, W - 2 * ui::mx());
    for (size_t i = 0; i < sl.size() && i < 3; i++) { ui::text(A.reg, 28, ui::mx(), y, sl[i], ui::SUBTLE, 255); y += 40; }
    if (s_rawgWait != rawg::NONE) ui::skeleton(ui::mx(), y + 10, 600, 14, 7, A.now);
    float rx = ui::mx(), rw = 1200, top = 300, bottom = H - 120;
    scrollRows(rows, s_rawgScroll, rw, top, bottom);
    if (!rows.empty()) ui::rowsDraw(rows, s_focus, MG_ROW, GR_ROWS, rx, top - s_rawgScroll, rw, top - 10, bottom, s_rawgWait == rawg::NONE ? 255 : 120);
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Choose" }, { input::backName(), "Back" } }, 255);
}

// ------------------------------------------------------------------ frame
static void runView(int v, bool in) {
    if (v == V_DETAILS) detailsView(in);
    else if (v == V_FORM) formView(in);
    else if (v == V_RAWG) rawgView(in);
    else gridView(in);
}

void gamesUiFrame(bool in) {
    s_artLoads = 0;
    int v = s_view;
    runView(v, in);
    if (s_active && s_view != v) runView(s_view, false);   // draw the new page this frame
}

} // namespace as5
