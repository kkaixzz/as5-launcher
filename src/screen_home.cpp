// AS5 home screen: Games / Media / Homebrew tabs, one row of real installed
// titles with the focused title's art as a full-screen backdrop, its name, Play
// and More, a row of dark cards, and the Library grid (filter, search, sorting).
// Only titles found on the console are shown; nothing is invented.
//
// The proportions follow the PS5 home screen as Orbita (kiabi-design/Ps5-ui-)
// shows it; the drawing code is AS5's own. See docs/THIRD_PARTY.md.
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

static const int TABS = titles::TAB_COUNT;
enum {
    ID_TAB = 10, ID_SEARCH = 20, ID_GEAR = 21, ID_AVATAR = 22, ID_MY_GAMES = 23,
    ID_PLAY = 30, ID_MORE = 31, ID_SORT = 40, ID_FIND = 41, ID_SHOW = 42,
    ID_TILE = 1000, ID_LIBTILE = 1999, ID_CARD = 3000, ID_GRID = 5000
};
enum { G_TOP = 0, G_ROW = 1, G_HERO = 2, G_CARDS = 3, G_LIBBAR = 5, G_GRID = 6 };
static const float TILE = 128.0f, TILE_SEL = 220.0f, GAP = 24.0f, ROW_Y = 160.0f;
static const uint32_t INK = 0xFF10131Cu;   // text on a white (focused) surface
static const int CARD_ALPHA = 130;

static Focus s_focus;
static int s_tab = titles::TAB_GAMES;
static int s_sel[TABS] = { 0, 0, 0 };
static float s_scroll[TABS] = { 0, 0, 0 };
static std::vector<float> s_sizes[TABS];
static std::string s_heroId;
static float s_heroA = 0.0f;
static double s_enterAt = 0.0;
static bool s_library = false;
static std::string s_query;
static int s_sort = 0;          // 0 A-Z, 1 recently played, 2 most played
static int s_show = 0;          // Library filter: 0 all, else tab + 1
static float s_gridScroll = 0.0f;
static unsigned s_gen = 0;
static std::string s_gridId;   // focused title in the Library grid

static const char* SORT_NAMES[3] = { "A to Z", "Recently played", "Most played" };

static std::vector<AppEntry*> rowFor(int tab) {
    std::vector<AppEntry*> out;
    const std::vector<AppEntry*>& src = A.tabs[tab];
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
        if (s_show > 0 && e->tab != s_show - 1) continue;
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
    s_show = 0;
    s_gridScroll = 0.0f;
    s_focus.set(ID_GRID);
}

static void focusRow() {
    int n = (int)rowFor(s_tab).size();
    if (s_sel[s_tab] > n) s_sel[s_tab] = n;
    s_focus.forget(G_ROW);
    s_focus.set(s_sel[s_tab] < n ? ID_TILE + s_sel[s_tab] : ID_LIBTILE);
}

static void switchTab(int t) {
    if (t < 0 || t >= TABS || (t == s_tab && !s_library)) return;
    s_tab = t;
    s_library = false;
    s_heroA = 0.0f;
    audio::play(audio::SFX_TAB);
    focusRow();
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
    dialogOpen(std::string("What's new in AS5 ") + AS5_VERSION,
               "Games, Media and Homebrew tabs: press Square on a title to choose its tab. "
               "Updated games such as GTA V are listed again, also from extended storage. "
               "A new home screen and new move, click, back and tab sounds. "
               "The FTP, RAWG and app.db options are gone; GoldHEN is all AS5 needs to see your games.",
               { "Close" }, nullptr);
}

// Buttons of the top bar, the same on Home and in the Library.
static bool topBarConfirm(int f) {
    if (f >= ID_TAB && f < ID_TAB + TABS) { switchTab(f - ID_TAB); return true; }
    if (f != ID_SEARCH && f != ID_GEAR && f != ID_AVATAR && f != ID_MY_GAMES) return false;
    audio::play(audio::SFX_SELECT);
    if (f == ID_SEARCH) openSearch();
    else if (f == ID_GEAR) { settingsEnter(0); go(Screen::Settings); }
    else if (f == ID_AVATAR) profileMenu();
    else gamesUiOpen();
    return true;
}

static void moveFocus() {
    bool moved = false;
    if (input::pressed(input::LEFT)) moved = s_focus.move(-1, 0);
    if (input::pressed(input::RIGHT)) moved = s_focus.move(1, 0);
    if (input::pressed(input::UP)) moved = s_focus.move(0, -1);
    if (input::pressed(input::DOWN)) moved = s_focus.move(0, 1);
    if (moved) audio::play(audio::SFX_MOVE);
}

static void topBar(int a) {
    float y = ui::my() + 8;
    float x = ui::mx();
    for (int i = 0; i < TABS; i++) {
        const char* name = titles::TAB_NAMES[i];
        float tw = A.bold.width(40, name);
        bool active = (i == s_tab && !s_library);
        s_focus.add(ID_TAB + i, G_TOP, x - 26, y - 6, tw + 52, 64);
        if (s_focus.is(ID_TAB + i)) gfx::fillRoundRect(A.cv, x - 26, y - 6, tw + 52, 64, 32, ui::WHITE, a * 55 / 255);
        ui::text(A.bold, 40, x, y, name, ui::WHITE, active ? a : a * 110 / 255);
        if (active) gfx::fillRoundRect(A.cv, x, y + 62, tw, 4, 2, ui::WHITE, a);
        x += tw + 60;
    }
    if (s_library) {
        ui::text(A.bold, 40, x, y, "Library", ui::WHITE, a);
        gfx::fillRoundRect(A.cv, x, y + 62, A.bold.width(40, "Library"), 4, 2, ui::WHITE, a);
    }

    float rx = W - ui::mx();
    std::string clk = clockString();
    ui::textR(A.reg, 42, rx, y, clk, ui::WHITE, a);
    rx -= A.reg.width(42, clk) + 44;
    // avatar with a status dot (green = signed in on AS5)
    bool af = s_focus.is(ID_AVATAR);
    s_focus.add(ID_AVATAR, G_TOP, rx - 60, y - 4, 60, 60);
    if (af) gfx::strokeCircle(A.cv, rx - 30, y + 26, 37, 3, ui::WHITE, a);
    ui::avatar(P(), rx - 30, y + 26, 30, a);
    gfx::fillCircle(A.cv, rx - 6, y + 50, 10, ui::BLACK, a);
    gfx::fillCircle(A.cv, rx - 6, y + 50, 7, ui::GREEN, a);
    rx -= 96;
    int ids[3] = { ID_GEAR, ID_SEARCH, ID_MY_GAMES };
    int ics[3] = { ui::IC_GEAR, ui::IC_SEARCH, ui::IC_LIBRARY };
    const char* names[3] = { "Settings", "Search", "My games" };
    for (int i = 0; i < 3; i++) {
        bool f = s_focus.is(ids[i]);
        s_focus.add(ids[i], G_TOP, rx - 60, y - 4, 60, 60);
        if (f) {
            gfx::fillCircle(A.cv, rx - 30, y + 26, 32, ui::WHITE, a);
            ui::textC(A.reg, 24, rx - 30, y + 64, names[i], ui::WHITE, a * 230 / 255);
        }
        ui::icon(ics[i], rx - 30, y + 26, 42, f ? INK : ui::WHITE, a);
        rx -= 76;
    }
    if (A.unread > 0) {
        char b[16];
        snprintf(b, sizeof(b), "%d", A.unread > 99 ? 99 : A.unread);
        ui::textR(A.bold, 22, rx - 10, y + 16, std::string(b) + " new", ui::accentSoft(), a);
    }
}

// Dark cards; the focused one turns white with dark text.
static void cardsRow(AppEntry* hero, int a) {
    Profile& p = P();
    const float y = 846, h = 128, gap = 20;
    float x = ui::mx();
    float w = (W - 2 * ui::mx() - 4 * gap) / 5;
    for (int i = 0; i < 5; i++) {
        int id = ID_CARD + i;
        bool foc = s_focus.is(id);
        s_focus.add(id, G_CARDS, x, y, w, h);
        std::string title, line1, line2;
        int ic = ui::IC_INFO;
        uint32_t dot = 0;
        if (i == 0) {
            title = "Information";
            if (hero) {
                line1 = hero->id + (hero->version.empty() ? std::string() : "  v" + hero->version);
                line2 = hero->sizeBytes ? ui::bytes(hero->sizeBytes) : std::string("Size unknown");
            } else line1 = "No title selected";
        } else if (i == 1) {   // trophies are kept by the system, so this is AS5's own record
            ic = ui::IC_TROPHY;
            title = "Activity";
            std::string most;
            long long best = 0;
            for (const auto& kv : p.stats) if (kv.second.seconds > best) {
                best = kv.second.seconds;
                AppEntry* e = findTitle(kv.first);
                most = e ? e->name : kv.first;
            }
            line1 = ui::duration(totalPlaytime(p)) + " played on AS5";
            line2 = most.empty() ? std::string("Nothing played yet") : "Most: " + most;
        } else if (i == 2) {   // from the real package sizes
            ic = ui::IC_STORAGE;
            title = "Storage";
            line1 = A.lib.totalBytes ? ui::bytes(A.lib.totalBytes) : std::string("Size unknown");
            line2 = "used by installed titles";
        } else if (i == 3) {
            ic = ui::IC_PAD;
            title = "Controller";
            line1 = input::connected() ? "Connected" : "Not connected";
            dot = input::connected() ? ui::GREEN : ui::RED;
            line2 = "Player 1";
        } else {
            ic = ui::IC_NEWS;
            title = "What's new";
            line1 = std::string("AS5 ") + AS5_VERSION;
            line2 = "made by abr@ham";
        }
        gfx::fillRoundRect(A.cv, x, y, w, h, 24, foc ? ui::WHITE : ui::BLACK, foc ? a : a * CARD_ALPHA / 255);
        uint32_t ink = foc ? INK : ui::WHITE;
        float tx = x + 24;
        ui::icon(ic, tx + 14, y + 34, 32, ink, a);
        ui::text(A.bold, 26, tx + 40, y + 16, title, ink, a);
        if (dot) { gfx::fillCircle(A.cv, tx + 9, y + 73, 7, dot, a); }
        float lx = dot ? tx + 28 : tx;
        ui::text(A.reg, 23, lx, y + 56, ui::fit(A.reg, 23, line1, w - 48 - (lx - tx)), ink, a * 235 / 255);
        ui::text(A.reg, 21, tx, y + 88, ui::fit(A.reg, 21, line2, w - 48), ink, a * 165 / 255);
        x += w + gap;
    }
}

// Name, details, Play, More and the playtime pill of the selected title.
static void heroBlock(AppEntry* hero, int a) {
    ui::text(A.bold, 72, ui::mx(), 540, ui::fit(A.bold, 72, hero->name, W * 0.78f), ui::WHITE, a);
    Profile& p = P();
    auto it = p.stats.find(hero->id);
    bool played = it != p.stats.end() && it->second.last > 0;
    std::string meta = hero->id;
    if (!hero->version.empty()) meta += "   Version " + hero->version;
    if (played) meta += "   Last played " + ui::ago(it->second.last);
    ui::text(A.reg, 28, ui::mx() + 4, 640, meta, ui::WHITE, a * 165 / 255);
    const float by = 704, bh = 80;
    bool pf = s_focus.is(ID_PLAY), mf = s_focus.is(ID_MORE);
    s_focus.add(ID_PLAY, G_HERO, ui::mx(), by, 280, bh);
    // White while the row or the button itself is focused, as Cross plays in both cases.
    bool bright = pf || s_focus.group() == G_ROW;
    gfx::fillRoundRect(A.cv, ui::mx(), by, 280, bh, 40, ui::WHITE, bright ? a : a * 60 / 255);
    if (pf) gfx::strokeRoundRect(A.cv, ui::mx() - 7, by - 7, 294, bh + 14, 47, 4, ui::WHITE, a);
    ui::textC(A.bold, 36, ui::mx() + 140, by + 15, hero->tab == titles::TAB_GAMES ? "Play" : "Open", bright ? INK : ui::WHITE, a);
    float mxp = ui::mx() + 300;
    s_focus.add(ID_MORE, G_HERO, mxp, by, bh, bh);
    gfx::fillCircle(A.cv, mxp + 40, by + 40, 40, ui::WHITE, mf ? a : a * 60 / 255);
    if (mf) gfx::strokeCircle(A.cv, mxp + 40, by + 40, 47, 4, ui::WHITE, a);
    for (int i = -1; i <= 1; i++) gfx::fillCircle(A.cv, mxp + 40 + i * 14.0f, by + 40, 5, mf ? INK : ui::WHITE, a);
    if (played) {
        std::string t = ui::duration(it->second.seconds);
        float pw = A.reg.width(26, t) + 78, px = W - ui::mx() - pw;
        gfx::fillRoundRect(A.cv, px, by + 14, pw, 54, 14, 0xFF0B0D12u, a * 215 / 255);
        ui::icon(ui::IC_CLOCK, px + 33, by + 41, 34, ui::WHITE, a);
        ui::text(A.reg, 26, px + 58, by + 25, t, ui::WHITE, a);
    }
}

static void homeView(bool in) {
    std::vector<AppEntry*> row = A.libReady ? rowFor(s_tab) : std::vector<AppEntry*>();
    int n = (int)row.size();
    if (s_sel[s_tab] > n) s_sel[s_tab] = n;   // n == the Library tile

    // input
    if (in) {
        moveFocus();
        int f = s_focus.id();
        AppEntry* tile = f >= ID_TILE && f < ID_TILE + n ? row[f - ID_TILE] : nullptr;
        AppEntry* hero = n > 0 ? findTitle(s_heroId) : nullptr;
        AppEntry* on = tile ? tile : (s_focus.group() == G_HERO || f == ID_CARD ? hero : nullptr);
        if (input::pressed(input::L1)) { switchTab(s_tab - 1); homeView(false); return; }
        if (input::pressed(input::R1)) { switchTab(s_tab + 1); homeView(false); return; }
        if (input::pressed(input::CONFIRM)) {
            int before = s_tab;
            if (topBarConfirm(f)) { if (s_tab != before) { homeView(false); return; } }
            else if (f == ID_LIBTILE) { audio::play(audio::SFX_SELECT); homeOpenLibrary(""); }
            else if (tile) launchTitle(tile);
            else if (f == ID_PLAY && hero) launchTitle(hero);
            else if ((f == ID_MORE || f == ID_CARD) && hero) { audio::play(audio::SFX_SELECT); titleInfo(hero); }
            else if (f == ID_CARD + 1) { audio::play(audio::SFX_SELECT); s_sort = 2; homeOpenLibrary(""); }
            else if (f == ID_CARD + 2) { audio::play(audio::SFX_SELECT); settingsEnter(6); go(Screen::Settings); }
            else if (f == ID_CARD + 3) { audio::play(audio::SFX_SELECT); settingsEnter(5); go(Screen::Settings); }
            else if (f == ID_CARD + 4) { audio::play(audio::SFX_SELECT); openNews(); }
            else audio::play(audio::SFX_ERROR);
        } else if (input::pressed(input::TRIANGLE)) {
            if (on) { audio::play(audio::SFX_SELECT); titleInfo(on); }
        } else if (input::pressed(input::SQUARE)) {
            if (on) { audio::play(audio::SFX_SELECT); moveDialog(on); }
        } else if (input::pressed(input::BACK)) {
            if (s_focus.group() != G_ROW) { audio::play(audio::SFX_BACK); focusRow(); }
            else if (s_tab != titles::TAB_GAMES) switchTab(titles::TAB_GAMES);
        }
        if (s_library || s_tab < 0) return;   // the next frame draws the other view
    }
    int f = s_focus.id();
    if (f >= ID_TILE && f < ID_TILE + n) s_sel[s_tab] = f - ID_TILE;
    else if (f == ID_LIBTILE) s_sel[s_tab] = n;
    // The title shown big is the selected one; on the Library tile, the last one of this tab.
    bool inRow = false;
    for (auto* e : row) if (e->id == s_heroId) inRow = true;
    std::string want = s_sel[s_tab] < n ? row[s_sel[s_tab]]->id : (inRow ? s_heroId : (n > 0 ? row[n - 1]->id : std::string()));
    if (want != s_heroId) { s_heroId = want; s_heroA = 0.0f; }
    AppEntry* hero = s_heroId.empty() ? nullptr : findTitle(s_heroId);
    requestBackground(bgKeyFor(hero));

    // draw
    drawBackground();
    int a = (int)(255 * ui::smooth(0.0f, 0.35f, (float)(A.now - s_enterAt)));
    s_focus.begin();
    topBar(a);

    std::vector<float>& sz = s_sizes[s_tab];
    int sel = s_sel[s_tab];
    if ((int)sz.size() != n + 1) { sz.assign(n + 1, TILE); sz[sel] = TILE_SEL; }
    // The selected title stays in second place, with the previous one to its left.
    float target = sel > 0 ? (sel - 1) * (TILE + GAP) : 0.0f;
    s_scroll[s_tab] = ui::approach(s_scroll[s_tab], target, 12.0f, A.dt);
    float x = ui::mx() - s_scroll[s_tab];
    if (!A.libReady) {
        bool busy = false;
        std::string msg = libraryNotice(busy);
        if (busy) for (int i = 0; i < 10; i++) ui::skeleton(ui::mx() + i * (TILE + GAP), ROW_Y, TILE, TILE, 16, A.now + i * 0.2);
        float ly = ROW_Y + TILE + 40;
        for (const auto& l : ui::wrap(A.reg, 30, msg, W * 0.7f)) { ui::text(A.reg, 30, ui::mx(), ly, l, ui::SUBTLE, a); ly += 42; }
    } else {
        for (int i = 0; i <= n; i++) {
            bool isSel = i == sel;
            sz[i] = ui::approach(sz[i], isSel ? TILE_SEL : TILE, 14.0f, A.dt);
            float s = sz[i];
            int id = i < n ? ID_TILE + i : ID_LIBTILE;
            s_focus.add(id, G_ROW, x, ROW_Y, s, s);
            bool foc = s_focus.is(id);
            if (x + s > -40 && x < W + 40) {
                if (i < n) ui::tile(row[i], x, ROW_Y, s, foc, a);
                else {
                    gfx::fillRoundRect(A.cv, x, ROW_Y, s, s, s * 0.12f, ui::BLACK, a * CARD_ALPHA / 255);
                    ui::icon(ui::IC_LIBRARY, x + s * 0.5f, ROW_Y + s * 0.5f, s * 0.46f, ui::WHITE, a);
                    if (foc) gfx::strokeRoundRect(A.cv, x - 7, ROW_Y - 7, s + 14, s + 14, s * 0.12f + 7, 4, ui::WHITE, a);
                }
                if (isSel) {   // the name beside the big tile, under its neighbours
                    int na = (int)(a * ui::clamp01((s - TILE) / (TILE_SEL - TILE)));
                    ui::text(A.reg, 30, x + s + GAP, ROW_Y + TILE + 34, ui::fit(A.reg, 30, i < n ? row[i]->name : std::string("Library"), 760), ui::WHITE, na);
                }
            }
            x += s + GAP;
        }
    }

    s_heroA = ui::approach(s_heroA, 1.0f, 7.0f, A.dt);
    if (hero) heroBlock(hero, (int)(a * s_heroA));
    else if (A.libReady) {
        ui::text(A.bold, 52, ui::mx(), 560, std::string("Nothing in ") + titles::TAB_NAMES[s_tab] + " yet", ui::WHITE, a);
        ui::text(A.reg, 30, ui::mx(), 640, A.all.empty() ? "Titles you install appear here the next time AS5 starts."
                                                         : "Press Square on a title in another tab to move it here.", ui::SUBTLE, a);
        if (A.all.empty()) ui::text(A.reg, 26, ui::mx(), 684, "Looked in: " + A.lib.source, ui::MUTED, a);
    }
    cardsRow(hero, a);
    s_focus.end();
    ui::hintsRight({ { "L1/R1", "Tab" }, { input::confirmName(), "Select" }, { "Square", "Move to tab" }, { "Triangle", "Details" }, { "Options", "Control Center" } }, a);
}

static void setShow(int show) {
    s_show = (show + TABS + 1) % (TABS + 1);
    s_gridScroll = 0.0f;
    audio::play(audio::SFX_TAB);
}

static void libraryView(bool in) {
    std::vector<AppEntry*> list = libraryList();
    int n = (int)list.size();
    const int COLS = 8;
    const float S = 180.0f, GX = 36.0f, RH = 270.0f;
    if (in) {
        moveFocus();
        int f = s_focus.id();
        AppEntry* on = f >= ID_GRID && f < ID_GRID + n ? list[f - ID_GRID] : nullptr;
        if (input::pressed(input::L1)) { setShow(s_show - 1); s_focus.set(ID_GRID); }
        else if (input::pressed(input::R1)) { setShow(s_show + 1); s_focus.set(ID_GRID); }
        else if (input::pressed(input::CONFIRM)) {
            if (f == ID_SORT) { audio::play(audio::SFX_SELECT); s_sort = (s_sort + 1) % 3; }
            else if (f == ID_SHOW) setShow(s_show + 1);
            else if (f == ID_FIND) { audio::play(audio::SFX_SELECT); openSearch(); }
            else if (on) launchTitle(on);
            else topBarConfirm(f);
        } else if (input::pressed(input::TRIANGLE)) {
            if (on) { audio::play(audio::SFX_SELECT); titleInfo(on); }
        } else if (input::pressed(input::SQUARE)) {
            if (on) { audio::play(audio::SFX_SELECT); moveDialog(on); }
        } else if (input::pressed(input::BACK)) {
            audio::play(audio::SFX_BACK);
            if (!s_query.empty()) { s_query.clear(); s_focus.set(ID_GRID); }
            else { s_library = false; s_sel[s_tab] = (int)rowFor(s_tab).size(); s_focus.set(ID_LIBTILE); }
        }
        if (!s_library) { homeView(false); return; }
        list = libraryList();   // the filter, the order or the search may have changed
        n = (int)list.size();
    }
    int f = s_focus.id();
    AppEntry* hero = (f >= ID_GRID && f < ID_GRID + n) ? list[f - ID_GRID] : nullptr;
    if (hero) s_gridId = hero->id;
    requestBackground(bgKeyFor(nullptr));
    drawBackground();
    ui::dim(120);
    s_focus.begin();
    topBar(255);
    float y = 160;
    std::string head = s_query.empty() ? std::string(s_show ? titles::TAB_NAMES[s_show - 1] : "All installed titles") : "Results for \"" + s_query + "\"";
    head = ui::fit(A.bold, 44, head, 640);
    ui::text(A.bold, 44, ui::mx(), y, head, ui::WHITE, 255);
    ui::text(A.reg, 28, ui::mx() + A.bold.width(44, head) + 24, y + 12, std::to_string(n), ui::MUTED, 255);
    float bx = W - ui::mx() - 360;
    s_focus.add(ID_SORT, G_LIBBAR, bx, y - 4, 360, 64);
    ui::button(bx, y - 4, 360, 64, std::string("Sort: ") + SORT_NAMES[s_sort], s_focus.is(ID_SORT), false, 255, ui::IC_SORT);
    bx -= 330;
    s_focus.add(ID_SHOW, G_LIBBAR, bx, y - 4, 310, 64);
    ui::button(bx, y - 4, 310, 64, std::string("Show: ") + (s_show ? titles::TAB_NAMES[s_show - 1] : "All"), s_focus.is(ID_SHOW), false, 255, ui::IC_LIBRARY);
    bx -= 200;
    s_focus.add(ID_FIND, G_LIBBAR, bx, y - 4, 180, 64);
    ui::button(bx, y - 4, 180, 64, "Search", s_focus.is(ID_FIND), false, 255, ui::IC_SEARCH);

    float gy = 264;
    if (f >= ID_GRID && f < ID_GRID + n) {
        int r = (f - ID_GRID) / COLS;
        s_gridScroll = ui::approach(s_gridScroll, r > 0 ? (r - 1) * RH + RH * 0.5f : 0.0f, 12.0f, A.dt);
    }
    if (n == 0 && !A.libReady) {
        bool busy = false;
        float ly = gy + 40;
        for (const auto& l : ui::wrap(A.reg, 30, libraryNotice(busy), W * 0.7f)) { ui::text(A.reg, 30, ui::mx(), ly, l, ui::SUBTLE, 255); ly += 42; }
    } else if (n == 0) {
        ui::text(A.bold, 40, ui::mx(), gy + 40, s_query.empty() ? "Nothing here yet" : "Nothing matches your search", ui::WHITE, 255);
        ui::text(A.reg, 28, ui::mx(), gy + 110, s_query.empty() ? "Press L1 or R1 to look at the other tabs." : "Try a shorter word, or press Back to clear the search.", ui::SUBTLE, 255);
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
        std::string info = hero->name + "  |  " + titles::TAB_NAMES[hero->tab] + (hero->sizeBytes ? "  |  " + ui::bytes(hero->sizeBytes) : std::string());
        ui::text(A.reg, 26, ui::mx(), H - ui::my() - 48, ui::fit(A.reg, 26, info, W * 0.40f), ui::SUBTLE, 255);
    }
    ui::hintsRight({ { "L1/R1", "Show" }, { input::confirmName(), "Play" }, { "Square", "Move to tab" }, { "Triangle", "Details" }, { input::backName(), "Back" } }, 255);
}

// The list changed: positions may have moved, so keep the same title focused.
// If it is gone, focus goes to its neighbour, never to another title's Play button.
static void keepFocus(bool firstList) {
    int f = s_focus.id();
    for (int t = 0; t < TABS; t++) {
        std::vector<AppEntry*> row = rowFor(t);
        int n = (int)row.size(), at = -1;
        bool onLibrary = t == s_tab && f == ID_LIBTILE;
        if (t == s_tab && !onLibrary)
            for (int i = 0; i < n; i++) if (row[i]->id == s_heroId) { at = i; break; }
        if (onLibrary) s_sel[t] = n;
        else if (at >= 0) s_sel[t] = at;
        else if (s_sel[t] >= n) s_sel[t] = n > 0 ? n - 1 : 0;
        if (t != s_tab || s_library) continue;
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
    if (s_gen != A.libGen) {   // the game list changed (cache -> fresh scan, a rebuild or a moved title)
        keepFocus(s_gen == 0);
        s_gen = A.libGen;
        for (int t = 0; t < TABS; t++) s_sizes[t].clear();
    }
    if (gamesUiActive()) { gamesUiFrame(in); return; }
    if (s_library) libraryView(in);
    else homeView(in);
}

} // namespace as5
