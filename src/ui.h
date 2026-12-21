#pragma once
// AS5 drawing kit: colours, motion, text helpers, original line icons,
// glass panels, controls (buttons, toggles, sliders, setting rows), avatars,
// the AS5 logo and the warm light / bokeh backdrop.
#include <stdint.h>
#include <string>
#include <vector>
#include <functional>
#include "gfx.h"
#include "font.h"
#include "focus.h"
#include "store.h"

struct AppEntry;

namespace ui {

static const uint32_t WHITE = 0xFFFFFFFFu;
static const uint32_t BLACK = 0xFF000000u;
static const uint32_t SUBTLE = 0xFFB8C4DAu;
static const uint32_t MUTED = 0xFF8A94A6u;
static const uint32_t GREEN = 0xFF3DDC84u;
static const uint32_t RED = 0xFFFF5A5Fu;

struct Accent { const char* name; uint32_t main; uint32_t soft; };
extern const Accent ACCENTS[];
extern const int ACCENT_COUNT;
extern const char* BACKGROUND_NAMES[];
extern const int BACKGROUND_COUNT;

enum Icon {
    IC_GEAR, IC_BELL, IC_USER, IC_PLUS, IC_MUSIC, IC_DOWNLOAD, IC_SPEAKER, IC_PAD,
    IC_POWER, IC_FRIENDS, IC_INFO, IC_STORAGE, IC_NETWORK, IC_DISPLAY, IC_PALETTE,
    IC_PLAY, IC_PAUSE, IC_NEXT, IC_CHECK, IC_TRASH, IC_EDIT, IC_LIBRARY, IC_SYSTEM,
    IC_SORT, IC_SEARCH, IC_HOME, IC_SWITCHER, IC_MIC, IC_CLOCK, IC_TROPHY, IC_NEWS
};

extern Canvas* cv;
extern Font* reg;
extern Font* bold;

void bind(Canvas* c, Font* r, Font* b);
void setStyle(int accent, int glass, bool reducedMotion, int safeArea);
uint32_t accent();
uint32_t accentSoft();
bool reduced();
float mx();          // horizontal safe margin
float my();          // vertical safe margin
float approach(float cur, float target, float rate, float dt);
float smooth(float a, float b, float x);
float clamp01(float v);

// text (y is the top of the line)
void text(Font& f, float size, float x, float y, const std::string& s, uint32_t col, int a);
void textC(Font& f, float size, float cx, float y, const std::string& s, uint32_t col, int a);
void textR(Font& f, float size, float rx, float y, const std::string& s, uint32_t col, int a);
float width(Font& f, float size, const std::string& s);
std::string fit(Font& f, float size, std::string s, float maxW);
std::vector<std::string> wrap(Font& f, float size, const std::string& s, float maxW);
std::string initials(const std::string& s);

// shapes
void line(float x0, float y0, float x1, float y1, float th, uint32_t c, int a);
void panel(float x, float y, float w, float h, float r, int a);   // glass card
void focusRing(float x, float y, float w, float h, float r, int a);
void dim(int a);
void icon(int ic, float cx, float cy, float s, uint32_t col, int a);
void skeleton(float x, float y, float w, float h, float r, double t);
void bar(float x, float y, float w, float h, float v, uint32_t col, int a);

// controls
float hint(float x, float y, const std::string& key, const std::string& label, int a);
void hintsRight(const std::vector<std::pair<std::string, std::string>>& h, int a);
void button(float x, float y, float w, float h, const std::string& label, bool focused, bool primary, int a, int ic = -1);
void toggle(float x, float y, bool on, int a);
void slider(float x, float y, float w, int value, int lo, int hi, bool focused, int a);
void tile(const AppEntry* e, float x, float y, float s, bool focused, int a);

// setting rows shared by Settings and the Control Center
enum RowKind { ROW_TOGGLE, ROW_SLIDER, ROW_CHOICE, ROW_ACTION, ROW_INFO };
struct Row {
    int kind = ROW_INFO;
    std::string label, value, note;
    bool* bval = nullptr;
    int* ival = nullptr;
    int lo = 0, hi = 100, step = 5;
    std::vector<std::string> choices;
    std::function<void()> action;    // ROW_ACTION
    std::function<void()> changed;   // after a toggle / slider / choice change
};
bool rowsHandle(std::vector<Row>& rows, Focus& f, int baseId);
float rowsHeight(std::vector<Row>& rows, float w);
void rowsDraw(std::vector<Row>& rows, Focus& f, int baseId, int group, float x, float y, float w,
              float clipTop, float clipBottom, int a, bool register_ = true);
float rowTop(std::vector<Row>& rows, int index, float w);

// avatars
void buildAssets();                   // logo, generated avatars, custom avatars, warm backdrop
void reloadCustomAvatars();
int avatarCount();
int generatedAvatarCount();
std::string avatarName(int i);
int avatarIndexFor(const as5::Profile& p);
void setAvatar(as5::Profile& p, int index);
void avatar(const as5::Profile& p, float cx, float cy, float r, int a);
void avatarAt(int index, float cx, float cy, float r, int a);

// branding and atmosphere
void logo(float cx, float cy, int a, float sweep);
void warmBackdrop(uint32_t* dst, float strength);   // near black + light beam from the top left
void bokeh(double t, float dt, int a);              // drifting warm dust particles

// formatting
std::string duration(long long s);
std::string ago(long long epoch);
std::string bytes(unsigned long long b);

} // namespace ui
