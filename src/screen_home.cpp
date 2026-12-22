// AS5 home screen: Games / Media tabs, one row of real installed titles with
// the focused title's art as a full-screen backdrop, Play / More, a row of
// info cards, and the Library grid (with search and sorting).
// Only titles found on the console are shown; nothing is invented.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include "platform.h"
#include "games_ui.h"
#include <math.h>
#include <stdio.h>
#include <ctype.h>
#include <algorithm>

namespace as5 {

enum { TAB_GAMES, TAB_MEDIA, TAB_COUNT };
enum {
    ID_TAB = 10, ID_SEARCH = 20, ID_GEAR = 21, ID_AVATAR = 22, ID_MY_GAMES = 23,
    ID_PLAY = 30, ID_MORE = 31, ID_SORT = 40, ID_FIND = 41,
    ID_TILE = 1000, ID_LIBTILE = 1999, ID_CARD = 3000, ID_GRID = 5000
};
enum { G_TOP = 0, G_ROW = 1, G_HERO = 2, G_CARDS = 3, G_LIBBAR = 5, G_GRID = 6 };
static const float TILE = 150.0f, TILE_SEL = 214.0f, GAP = 24.0f;

static Focus s_focus;
static int s_tab = TAB_GAMES;
static int s_sel[TAB_COUNT] = { 0, 0 };
static float s_scroll[TAB_COUNT] = { 0, 0 };
static std::vector<float> s_sizes[TAB_COUNT];
static std::string s_heroId;
static float s_heroA = 0.0f;
static double s_enterAt = 0.0;
static bool s_library = false;
static std::string s_query;
static int s_sort = 0;          // 0 A-Z, 1 recently played, 2 most played
static float s_gridScroll = 0.0f;
static unsigned s_gen = 0;
static std::string s_gridId;   // focused title in the Library grid

static const char* SORT_NAMES[3] = { "A to Z", "Recently played", "Most played" };

static std::vector<AppEntry*> rowFor(int tab) {
    std::vector<AppEntry*> out;
    const std::vector<AppEntry*>& src = tab == TAB_GAMES ? A.games : A.media;
    Profile& p = P();
    for (const auto& id : p.recent) {   // recently played first, like a console home
        for (auto* e : src) if (e->id == id) { out.push_back(e); break; }
    }
    for (auto* e : src) if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
    return out;
}

static std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static std::vector<AppEntry*> libraryList() {
    std::vector<AppEntry*> out;
    std::string q = lower(s_query);
    for (auto* e : A.all) {
        if (!q.empty() && lower(e->name).find(q) == std::string::npos && lower(e->id).find(q) == std::string::npos) continue;
        out.push_back(e);
    }
    Profile& p = P();
    if (s_sort == 1) {
        std::stable_sort(out.begin(), out.end(), [&p](const AppEntry* a, const AppEntry* b) {
            long long la = 0, lb = 0;
            auto ia = p.stats.find(a->id); if (ia != p.stats.end()) la = ia->second.last;
            auto ib = p.stats.find(b->id); if (ib != p.stats.end()) lb = ib->second.last;
            return la > lb;
        });
    } else if (s_sort == 2) {
        std::stable_sort(out.begin(), out.end(), [&p](const AppEntry* a, const AppEntry* b) {
            long long la = 0, lb = 0;
            auto ia = p.stats.find(a->id); if (ia != p.stats.end()) la = ia->second.seconds;
            auto ib = p.stats.find(b->id); if (ib != p.stats.end()) lb = ib->second.seconds;
            return la > lb;
        });
    }
    return out;
}

void homeEnter() {
    s_enterAt = A.now;
    applyPrefs();   // starts the menu music for this profile
    if (s_focus.id() < 0) s_focus.set(ID_TILE);
}

void homeOpenLibrary(const std::string& query) {
    s_library = true;
    s_query = query;
    s_gridScroll = 0.0f;
    s_focus.set(ID_GRID);
}

static void switchTab(int t) {
    if (t == s_tab || t < 0 || t >= TAB_COUNT) return;
    s_tab = t;
    s_library = false;
    audio::play(audio::SFX_TAB);
    s_focus.set(ID_TILE + s_sel[s_tab]);
}

static void profileMenu() {
    if (isGuest()) {
        dialogOpen("Guest", "Nothing from a guest session is saved.", { "Switch user", "Cancel" }, [](int i) {
            if (i == 0) signOut(true);
        });
        return;
    }
    dialogOpen(P().name, "Total playtime on AS5: " + ui::duration(totalPlaytime(P())),
               { "Edit profile", "Switch user", "Cancel" }, [](int i) {
        if (i == 0) editorOpen(A.profId);
        else if (i == 1) signOut(true);
    });
}

static void openSearch() {
    oskOpen("Search your games", s_query, 24, [](bool ok, const std::string& s) {
        if (ok) homeOpenLibrary(s);
    });
}

static void openNews() {
    dialogOpen("What's new in AS5 2.0",
               "New name and look, warm start-up and account screens, profiles with their own settings, "
               "playtime and recently played, a Control Center, original sounds and music, full settings, "
               "and a game list that loads instantly from a cache and refreshes on every start.",
               { "Close" }, nullptr);
}

static void topBar(int a) {
    float y = ui::my() + 8;
    float x = ui::mx();
    const char* names[TAB_COUNT] = { "Games", "Media" };
    for (int i = 0; i < TAB_COUNT; i++) {
        float tw = A.bold.width(40, names[i]);
        bool active = (i == s_tab && !s_library);
        bool foc = s_focus.is(ID_TAB + i);
        s_focus.add(ID_TAB + i, G_TOP, x - 16, y - 8, tw + 32, 64);
        if (foc) gfx::fillRoundRect(A.cv, x - 16, y - 8, tw + 32, 64, 32, ui::WHITE, a * 40 / 255);
        ui::text(A.bold, 40, x, y, names[i], ui::WHITE, active ? a : a * 120 / 255);
        x += tw + 56;
    }
    if (s_library) ui::text(A.bold, 40, x, y, "Library", ui::WHITE, a);

    float rx = W - ui::mx();
    std::string clk = clockString();
    ui::textR(A.reg, 34, rx, y + 6, clk, ui::WHITE, a);
    rx -= A.reg.width(34, clk) + 44;
    // avatar with a status dot (green = signed in on AS5)
    bool af = s_focus.is(ID_AVATAR);
    s_focus.add(ID_AVATAR, G_TOP, rx - 60, y - 4, 60, 60);
    if (af) gfx::strokeCircle(A.cv, rx - 30, y + 26, 37, 3, ui::WHITE, a);
    ui::avatar(P(), rx - 30, y + 26, 30, a);
    gfx::fillCircle(A.cv, rx - 6, y + 50, 10, ui::BLACK, a);
    gfx::fillCircle(A.cv, rx - 6, y + 50, 7, ui::GREEN, a);
    rx -= 100;
    int ids[3] = { ID_GEAR, ID_SEARCH, ID_MY_GAMES };
    int ics[3] = { ui::IC_GEAR, ui::IC_SEARCH, ui::IC_LIBRARY };
    for (int i = 0; i < 3; i++) {
        bool f = s_focus.is(ids[i]);
        s_focus.add(ids[i], G_TOP, rx - 60, y - 4, 60, 60);
        if (f) gfx::fillCircle(A.cv, rx - 30, y + 26, 34, ui::WHITE, a);
        ui::icon(ics[i], rx - 30, y + 26, 40, f ? ui::BLACK : ui::WHITE, a);
        rx -= 84;
    }
    if (A.unread > 0) {
        char b[16];
        snprintf(b, sizeof(b), "%d", A.unread > 99 ? 99 : A.unread);
        ui::textR(A.bold, 22, rx - 10, y + 16, std::string(b) + " new", ui::accentSoft(), a);
    }
}

static void cardsRow(AppEntry* hero, int a) {
    Profile& p = P();
    float y = 742, h = 236;
    float x = ui::mx();
    float avail = W - 2 * ui::mx();
    float w = (avail - 4 * 22) / 5;
    for (int i = 0; i < 5; i++) {
        int id = ID_CARD + i;
        bool foc = s_focus.is(id);
        s_focus.add(id, G_CARDS, x, y, w, h);
        gfx::fillRoundRect(A.cv, x, y, w, h, 26, mkRGB(16, 18, 24), a * 215 / 255);
        gfx::strokeRoundRect(A.cv, x, y, w, h, 26, 1.5f, ui::WHITE, a * 30 / 255);
        if (foc) ui::focusRing(x, y, w, h, 26, a);
        float tx = x + 28, ty = y + 26;
        if (i == 0) {   // playtime pill for the focused title
            TitleStat st;
            if (hero) { auto it = p.stats.find(hero->id); if (it != p.stats.end()) st = it->second; }
            ui::icon(ui::IC_CLOCK, tx + 16, ty + 18, 34, ui::WHITE, a);
            ui::text(A.bold, 28, tx + 46, ty, "Your progress", ui::WHITE, a);
            std::string pill = st.seconds > 0 ? ui::duration(st.seconds) + " played" : std::string("Not played on AS5 yet");
            float pw = A.bold.width(26, pill) + 40;
            gfx::fillRoundRect(A.cv, tx, ty + 64, pw, 46, 23, ui::WHITE, a * 40 / 255);
            ui::text(A.bold, 26, tx + 20, ty + 72, pill, ui::WHITE, a);
            ui::text(A.reg, 24, tx, ty + 128, st.launches > 0 ? std::to_string(st.launches) + " launches, last " + ui::ago(st.last) : std::string(hero ? "Press Play to start" : ""), ui::SUBTLE, a);
        } else if (i == 1) {   // activity (trophies are kept by the system)
            ui::icon(ui::IC_TROPHY, tx + 16, ty + 18, 34, ui::WHITE, a);
            ui::text(A.bold, 28, tx + 46, ty, "Activity", ui::WHITE, a);
            long long total = totalPlaytime(p);
            std::string most = "None yet";
            long long best = 0;
            for (const auto& kv : p.stats) if (kv.second.seconds > best) {
                best = kv.second.seconds;
                AppEntry* e = findTitle(kv.first);
                most = e ? e->name : kv.first;
            }
            ui::text(A.bold, 40, tx, ty + 62, ui::duration(total), ui::WHITE, a);
            ui::text(A.reg, 24, tx, ty + 116, "total on AS5", ui::SUBTLE, a);
            ui::text(A.reg, 24, tx, ty + 150, ui::fit(A.reg, 24, "Most played: " + most, w - 56), ui::SUBTLE, a);
        } else if (i == 2) {   // storage, from the real package sizes
            ui::icon(ui::IC_STORAGE, tx + 16, ty + 18, 34, ui::WHITE, a);
            ui::text(A.bold, 28, tx + 46, ty, "Storage", ui::WHITE, a);
            unsigned long long all = A.lib.totalBytes, me = hero ? hero->sizeBytes : 0;
            ui::text(A.bold, 34, tx, ty + 62, all ? ui::bytes(all) : std::string("Size unknown"), ui::WHITE, a);
            ui::text(A.reg, 24, tx, ty + 108, "used by installed titles", ui::SUBTLE, a);
            if (all) ui::bar(tx, ty + 150, w - 56, 12, (float)((double)me / (double)all), ui::accent(), a);
            if (me) ui::text(A.reg, 22, tx, ty + 170, "This title: " + ui::bytes(me), ui::MUTED, a);
        } else if (i == 3) {   // controller
            ui::icon(ui::IC_PAD, tx + 16, ty + 18, 36, ui::WHITE, a);
            ui::text(A.bold, 28, tx + 46, ty, "Controller", ui::WHITE, a);
            ui::text(A.bold, 32, tx, ty + 62, input::connected() ? "Connected" : "Not connected", input::connected() ? ui::GREEN : ui::RED, a);
            ui::text(A.reg, 24, tx, ty + 110, "Player 1", ui::SUBTLE, a);
            ui::text(A.reg, 24, tx, ty + 144, "Controller settings", ui::SUBTLE, a);
        } else {   // what's new (local, no network)
            ui::icon(ui::IC_NEWS, tx + 16, ty + 18, 34, ui::WHITE, a);
            ui::text(A.bold, 28, tx + 46, ty, "What's new", ui::WHITE, a);
            ui::text(A.bold, 32, tx, ty + 62, std::string("AS5 ") + AS5_VERSION, ui::WHITE, a);
            ui::text(A.reg, 24, tx, ty + 110, "Release notes", ui::SUBTLE, a);
            ui::text(A.reg, 24, tx, ty + 144, "made by abr@ham", ui::MUTED, a);
        }
        x += w + 22;
    }
}

static void homeView(bool in) {
    std::vector<AppEntry*> row = A.libReady ? rowFor(s_tab) : std::vector<AppEntry*>();
    int n = (int)row.size();
    if (s_sel[s_tab] > n) s_sel[s_tab] = n;   // n == the Library tile

    // input
    if (in) {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
        if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
        if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
        if (moved) audio::play(audio::SFX_MOVE);
        if (input::pressed(input::L1)) switchTab(s_tab - 1);
        if (input::pressed(input::R1)) switchTab(s_tab + 1);
        int f = s_focus.id();
        AppEntry* hero = findTitle(s_heroId);
        if (input::pressed(input::CONFIRM)) {
            if (f >= ID_TAB && f < ID_TAB + TAB_COUNT) switchTab(f - ID_TAB);
            else if (f == ID_SEARCH) { audio::play(audio::SFX_SELECT); openSearch(); }
            else if (f == ID_GEAR) { audio::play(audio::SFX_SELECT); settingsEnter(0); go(Screen::Settings); }
            else if (f == ID_AVATAR) { audio::play(audio::SFX_SELECT); profileMenu(); }
            else if (f == ID_MY_GAMES) { audio::play(audio::SFX_SELECT); gamesUiOpen(); }
            else if (f == ID_LIBTILE) { audio::play(audio::SFX_SELECT); homeOpenLibrary(""); }
            else if (f >= ID_TILE && f < ID_TILE + n) launchTitle(row[f - ID_TILE]);
            else if (f == ID_PLAY && hero) launchTitle(hero);
            else if (f == ID_MORE && hero) { audio::play(audio::SFX_SELECT); titleInfo(hero); }
            else if (f == ID_CARD + 0 && hero) { audio::play(audio::SFX_SELECT); titleInfo(hero); }
            else if (f == ID_CARD + 1) { audio::play(audio::SFX_SELECT); s_sort = 2; homeOpenLibrary(""); }
            else if (f == ID_CARD + 2) { audio::play(audio::SFX_SELECT); settingsEnter(6); go(Screen::Settings); }
            else if (f == ID_CARD + 3) { audio::play(audio::SFX_SELECT); settingsEnter(5); go(Screen::Settings); }
            else if (f == ID_CARD + 4) { audio::play(audio::SFX_SELECT); openNews(); }
            else if ((f == ID_PLAY || f == ID_MORE || f == ID_CARD) && !hero) audio::play(audio::SFX_ERROR);
        } else if (input::pressed(input::TRIANGLE)) {
            if (f >= ID_TILE && f < ID_TILE + n) { audio::play(audio::SFX_SELECT); titleInfo(row[f - ID_TILE]); }
        } else if (input::pressed(input::BACK)) {
            if (s_focus.group() != G_ROW) { audio::play(audio::SFX_BACK); s_focus.set(ID_TILE + s_sel[s_tab]); }
            else if (s_tab != TAB_GAMES) switchTab(TAB_GAMES);
        }
    }
    int f = s_focus.id();
    if (f >= ID_TILE && f < ID_TILE + n) s_sel[s_tab] = f - ID_TILE;
    else if (f == ID_LIBTILE) s_sel[s_tab] = n;
    if (f >= ID_TILE && f < ID_TILE + n && row[f - ID_TILE]->id != s_heroId) {
        s_heroId = row[f - ID_TILE]->id;
        s_heroA = 0.0f;
    }
    if (!s_heroId.empty() && !findTitle(s_heroId)) s_heroId.clear();
    if (s_heroId.empty() && n > 0) s_heroId = row[0]->id;
    if (n == 0) s_heroId.clear();
    AppEntry* hero = findTitle(s_heroId);
    requestBackground(bgKeyFor(hero));

    // draw
    drawBackground();
    int a = (int)(255 * ui::smooth(0.0f, 0.35f, (float)(A.now - s_enterAt)));
    s_focus.begin();
    topBar(a);

    float y = 150;
    std::vector<float>& sz = s_sizes[s_tab];
    if ((int)sz.size() != n + 1) sz.assign(n + 1, TILE);
    int sel = s_sel[s_tab];
    float target = sel * (TILE + GAP);
    s_scroll[s_tab] = ui::approach(s_scroll[s_tab], target, 12.0f, A.dt);
    float x = ui::mx() - s_scroll[s_tab];
    bool rowFocused = s_focus.group() == G_ROW;
    if (!A.libReady) {
        bool busy = false;
        std::string msg = libraryNotice(busy);
        if (busy) for (int i = 0; i < 9; i++) ui::skeleton(ui::mx() + i * (TILE + GAP), y, TILE, TILE, 18, A.now + i * 0.2);
        float ly = y + TILE + 40;
        for (const auto& l : ui::wrap(A.reg, 30, msg, W * 0.7f)) { ui::text(A.reg, 30, ui::mx(), ly, l, ui::SUBTLE, a); ly += 42; }
    } else {
        for (int i = 0; i <= n; i++) {
            bool isSel = (i == sel);
            float tgt = (isSel && rowFocused) ? TILE_SEL : TILE;
            sz[i] = ui::approach(sz[i], tgt, 14.0f, A.dt);
            float s = sz[i];
            int id = i < n ? ID_TILE + i : ID_LIBTILE;
            s_focus.add(id, G_ROW, x, y, s, s);
            bool foc = s_focus.is(id);
            if (x + s > -40 && x < W + 40) {
                if (i < n) ui::tile(row[i], x, y, s, foc, a);
                else {
                    gfx::fillRoundRect(A.cv, x, y, s, s, s * 0.12f, mkRGB(30, 32, 40), a * 230 / 255);
                    ui::icon(ui::IC_LIBRARY, x + s * 0.5f, y + s * 0.42f, s * 0.42f, ui::WHITE, a);
                    ui::textC(A.reg, 24, x + s * 0.5f, y + s * 0.72f, "Library", ui::WHITE, a);
                    if (foc) gfx::strokeRoundRect(A.cv, x - 7, y - 7, s + 14, s + 14, s * 0.12f + 7, 4, ui::WHITE, a);
                }
                if (foc && i < n) ui::text(A.bold, 30, x, y + s + 22, ui::fit(A.bold, 30, row[i]->name, 520), ui::WHITE, a);
            }
            x += s + GAP;
        }
    }

    // hero: title + Play / More
    float hy = 470;
    s_heroA = ui::approach(s_heroA, 1.0f, 8.0f, A.dt);
    int ha = (int)(a * s_heroA);
    if (hero) {
        ui::text(A.bold, 66, ui::mx(), hy, ui::fit(A.bold, 66, hero->name, W * 0.6f), ui::WHITE, ha);
        Profile& p = P();
        auto it = p.stats.find(hero->id);
        std::string meta = hero->game ? "Game" : "App";
        if (!hero->version.empty()) meta += "  |  Version " + hero->version;
        if (it != p.stats.end() && it->second.last > 0) meta += "  |  Last played " + ui::ago(it->second.last);
        ui::text(A.reg, 28, ui::mx() + 2, hy + 88, meta, ui::SUBTLE, ha);
        float by = hy + 150;
        s_focus.add(ID_PLAY, G_HERO, ui::mx(), by, 300, 80);
        ui::button(ui::mx(), by, 300, 80, "Play", s_focus.is(ID_PLAY), true, a, ui::IC_PLAY);
        float mxp = ui::mx() + 330;
        bool mf = s_focus.is(ID_MORE);
        s_focus.add(ID_MORE, G_HERO, mxp, by, 80, 80);
        gfx::fillCircle(A.cv, mxp + 40, by + 40, 40, ui::WHITE, mf ? a : a * 40 / 255);
        for (int i = -1; i <= 1; i++) gfx::fillCircle(A.cv, mxp + 40 + i * 14.0f, by + 40, 5, mf ? ui::BLACK : ui::WHITE, a);
        if (mf) gfx::strokeCircle(A.cv, mxp + 40, by + 40, 46, 3, ui::accent(), a * 160 / 255);
    } else if (A.libReady) {
        ui::text(A.bold, 52, ui::mx(), hy, s_tab == TAB_GAMES ? "No games found" : "No media apps found", ui::WHITE, a);
        ui::text(A.reg, 30, ui::mx(), hy + 80, "Games you install appear here the next time AS5 starts.", ui::SUBTLE, a);
        ui::text(A.reg, 26, ui::mx(), hy + 124, "Source: " + A.lib.source, ui::MUTED, a);
    }
    cardsRow(hero, a);
    s_focus.end();
    ui::hintsRight({ { input::confirmName(), "Select" }, { "Triangle", "Details" }, { "Options", "Control Center" } }, a);
}

static void libraryView(bool in) {
    std::vector<AppEntry*> list = libraryList();
    int n = (int)list.size();
    const int COLS = 8;
    const float S = 180.0f, GX = 36.0f, RH = 270.0f;
    if (in) {
        bool moved = false;
        if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
        if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
        if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
        if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
        if (moved) audio::play(audio::SFX_MOVE);
        if (input::pressed(input::L1)) switchTab(TAB_GAMES);
        if (input::pressed(input::R1)) switchTab(TAB_MEDIA);
        int f = s_focus.id();
        if (input::pressed(input::CONFIRM)) {
            if (f == ID_SORT) { audio::play(audio::SFX_SELECT); s_sort = (s_sort + 1) % 3; }
            else if (f == ID_FIND) { audio::play(audio::SFX_SELECT); openSearch(); }
            else if (f >= ID_GRID && f < ID_GRID + n) launchTitle(list[f - ID_GRID]);
            else if (f >= ID_TAB && f < ID_TAB + TAB_COUNT) switchTab(f - ID_TAB);
            else if (f == ID_SEARCH) { audio::play(audio::SFX_SELECT); openSearch(); }
            else if (f == ID_GEAR) { audio::play(audio::SFX_SELECT); settingsEnter(0); go(Screen::Settings); }
            else if (f == ID_AVATAR) { audio::play(audio::SFX_SELECT); profileMenu(); }
        } else if (input::pressed(input::TRIANGLE)) {
            if (f >= ID_GRID && f < ID_GRID + n) { audio::play(audio::SFX_SELECT); titleInfo(list[f - ID_GRID]); }
        } else if (input::pressed(input::BACK)) {
            audio::play(audio::SFX_BACK);
            if (!s_query.empty()) { s_query.clear(); s_focus.set(ID_GRID); }
            else { s_library = false; s_focus.set(ID_LIBTILE); }
        }
    }
    int f = s_focus.id();
    AppEntry* hero = (f >= ID_GRID && f < ID_GRID + n) ? list[f - ID_GRID] : nullptr;
    if (hero) s_gridId = hero->id;
    requestBackground(bgKeyFor(nullptr));
    drawBackground();
    ui::dim(120);
    s_focus.begin();
    topBar(255);
    float y = 150;
    std::string head = s_query.empty() ? "All installed titles" : "Results for \"" + s_query + "\"";
    ui::text(A.bold, 44, ui::mx(), y, head, ui::WHITE, 255);
    char cnt[48];
    snprintf(cnt, sizeof(cnt), "%d", n);
    ui::text(A.reg, 28, ui::mx() + A.bold.width(44, head) + 24, y + 12, cnt, ui::MUTED, 255);
    float bx = W - ui::mx() - 360;
    s_focus.add(ID_SORT, G_LIBBAR, bx, y - 4, 360, 64);
    ui::button(bx, y - 4, 360, 64, std::string("Sort: ") + SORT_NAMES[s_sort], s_focus.is(ID_SORT), false, 255, ui::IC_SORT);
    s_focus.add(ID_FIND, G_LIBBAR, bx - 200, y - 4, 180, 64);
    ui::button(bx - 200, y - 4, 180, 64, "Search", s_focus.is(ID_FIND), false, 255, ui::IC_SEARCH);

    float gy = 260;
    if (f >= ID_GRID && f < ID_GRID + n) {
        int r = (f - ID_GRID) / COLS;
        s_gridScroll = ui::approach(s_gridScroll, r > 0 ? (r - 1) * RH + RH * 0.5f : 0.0f, 12.0f, A.dt);
    }
    if (n == 0 && !A.libReady) {
        bool busy = false;
        float ly = gy + 40;
        for (const auto& l : ui::wrap(A.reg, 30, libraryNotice(busy), W * 0.7f)) { ui::text(A.reg, 30, ui::mx(), ly, l, ui::SUBTLE, 255); ly += 42; }
    } else if (n == 0) {
        ui::text(A.bold, 40, ui::mx(), gy + 40, s_query.empty() ? "No games found" : "Nothing matches your search", ui::WHITE, 255);
        ui::text(A.reg, 28, ui::mx(), gy + 110, s_query.empty() ? "Install games on your console and they will appear here." : "Try a shorter word, or press Back to clear the search.", ui::SUBTLE, 255);
    }
    for (int i = 0; i < n; i++) {
        float tx = ui::mx() + (i % COLS) * (S + GX);
        float ty = gy + (i / COLS) * RH - s_gridScroll;
        int id = ID_GRID + i;
        s_focus.add(id, G_GRID, tx, ty, S, S);
        if (ty + RH < 230 || ty > H) continue;
        bool foc = s_focus.is(id);
        ui::tile(list[i], tx, ty, S, foc, 255);
        ui::text(foc ? A.bold : A.reg, 24, tx, ty + S + 16, ui::fit(A.reg, 24, list[i]->name, S), ui::WHITE, foc ? 255 : 200);
    }
    s_focus.end();
    if (hero) {
        std::string info = hero->name + "  |  " + hero->id + (hero->sizeBytes ? "  |  " + ui::bytes(hero->sizeBytes) : std::string());
        ui::text(A.reg, 26, ui::mx(), H - ui::my() - 48, ui::fit(A.reg, 26, info, W * 0.5f), ui::SUBTLE, 255);
    }
    ui::hintsRight({ { input::confirmName(), "Play" }, { "Triangle", "Details" }, { input::backName(), "Back" } }, 255);
}

// The list changed: positions may have moved, so keep the same title focused.
// If it is gone, focus goes to its neighbour, never to another title's Play button.
static void keepFocus(bool firstList) {
    int f = s_focus.id();
    for (int t = 0; t < TAB_COUNT; t++) {
        std::vector<AppEntry*> row = rowFor(t);
        int n = (int)row.size(), at = -1;
        if (t == s_tab)
            for (int i = 0; i < n; i++) if (row[i]->id == s_heroId) { at = i; break; }
        if (at >= 0) s_sel[t] = at;
        else if (s_sel[t] >= n) s_sel[t] = n > 0 ? n - 1 : 0;
        if (t != s_tab) continue;
        s_focus.forget(G_ROW);
        bool onTile = f >= ID_TILE && f < ID_LIBTILE;
        bool onHero = f == ID_PLAY || f == ID_MORE || f == ID_CARD;
        if (onTile || (onHero && at < 0) || (firstList && f == ID_TAB)) s_focus.set(n > 0 ? ID_TILE + s_sel[t] : ID_LIBTILE);
    }
    if (s_library && f >= ID_GRID) {
        std::vector<AppEntry*> list = libraryList();
        int n = (int)list.size(), at = f - ID_GRID < n ? f - ID_GRID : n - 1;
        for (int i = 0; i < n; i++) if (list[i]->id == s_gridId) { at = i; break; }
        s_focus.set(ID_GRID + (at > 0 ? at : 0));
    }
}

void homeFrame(bool in) {
    if (s_gen != A.libGen) {   // the game list changed (cache -> fresh scan, or a rebuild)
        keepFocus(s_gen == 0);
        s_gen = A.libGen;
        for (int t = 0; t < TAB_COUNT; t++) s_sizes[t].clear();
    }
    if (gamesUiActive()) { gamesUiFrame(in); return; }
    if (s_library) libraryView(in);
    else homeView(in);
}

} // namespace as5
