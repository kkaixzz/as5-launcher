// AS5 controller input (see input.h).
#include "input.h"
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace input {

static int s_pad = -1;
static int32_t s_user = -1;
static double s_lastTry = -10.0;
static Config s_cfg;
static uint32_t s_prev = 0, s_held = 0, s_pressed = 0, s_raw = 0;
static int s_lx = 128, s_ly = 128, s_rx = 128, s_ry = 128, s_l2 = 0, s_r2 = 0;
static bool s_conn = false;
static uint32_t s_dir = 0;
static double s_repeatAt = 0.0, s_now = 0.0;
static double s_vibUntil = 0.0;
static bool s_vibOn = false;
static uint32_t s_light = 0x2F8CFF;
static bool s_hasLight = false;

static void applyLight() {
    if (s_pad < 0 || !s_hasLight) return;
    OrbisPadColor c;
    c.r = (uint8_t)((s_light >> 16) & 255);
    c.g = (uint8_t)((s_light >> 8) & 255);
    c.b = (uint8_t)(s_light & 255);
    c.a = 255;
    scePadSetLightBar(s_pad, &c);
}

void init(int32_t userId) {
    s_user = userId;
    scePadInit();
    s_pad = scePadOpen(s_user, 0, 0, NULL);
    if (s_pad < 0) printf("[AS5] scePadOpen failed 0x%08X, will retry\n", (unsigned)s_pad);
}

void configure(const Config& c) {
    s_cfg = c;
    if (s_cfg.deadzone < 10) s_cfg.deadzone = 10;
    if (s_cfg.deadzone > 60) s_cfg.deadzone = 60;
}

void poll(double now) {
    s_now = now;
    if (s_pad < 0 && now - s_lastTry > 2.0) {
        s_lastTry = now;
        if (s_user < 0) sceUserServiceGetInitialUser(&s_user);
        s_pad = scePadOpen(s_user, 0, 0, NULL);
        if (s_pad >= 0) applyLight();
    }
    s_conn = false;
    s_raw = 0;
    s_lx = s_ly = s_rx = s_ry = 128;
    s_l2 = s_r2 = 0;
    if (s_pad >= 0) {
        OrbisPadData pd;
        memset(&pd, 0, sizeof(pd));
        if (scePadReadState(s_pad, &pd) == 0 && pd.connected) {
            s_conn = true;
            s_raw = pd.buttons;
            s_lx = pd.leftStick.x; s_ly = pd.leftStick.y;
            s_rx = pd.rightStick.x; s_ry = pd.rightStick.y;
            s_l2 = pd.analogButtons.l2; s_r2 = pd.analogButtons.r2;
        }
    }
    uint32_t raw = s_raw, b = 0;
    if (raw & ORBIS_PAD_BUTTON_CROSS) b |= s_cfg.swap ? BACK : CONFIRM;
    if (raw & ORBIS_PAD_BUTTON_CIRCLE) b |= s_cfg.swap ? CONFIRM : BACK;
    if (raw & ORBIS_PAD_BUTTON_L1) b |= L1;
    if (raw & ORBIS_PAD_BUTTON_R1) b |= R1;
    if (raw & ORBIS_PAD_BUTTON_L2) b |= L2;
    if (raw & ORBIS_PAD_BUTTON_R2) b |= R2;
    if (raw & ORBIS_PAD_BUTTON_L3) b |= L3;
    if (raw & ORBIS_PAD_BUTTON_R3) b |= R3;
    if (raw & ORBIS_PAD_BUTTON_OPTIONS) b |= OPTIONS;
    if (raw & ORBIS_PAD_BUTTON_TRIANGLE) b |= TRIANGLE;
    if (raw & ORBIS_PAD_BUTTON_SQUARE) b |= SQUARE;
    if (raw & ORBIS_PAD_BUTTON_TOUCH_PAD) b |= TOUCH;

    // one direction at a time: d-pad first, then the left stick past the dead zone
    uint32_t dir = 0;
    if (raw & ORBIS_PAD_BUTTON_UP) dir = UP;
    else if (raw & ORBIS_PAD_BUTTON_DOWN) dir = DOWN;
    else if (raw & ORBIS_PAD_BUTTON_LEFT) dir = LEFT;
    else if (raw & ORBIS_PAD_BUTTON_RIGHT) dir = RIGHT;
    else {
        int dz = 128 * s_cfg.deadzone / 100;
        int dx = s_lx - 128, dy = s_ly - 128;
        if (abs(dx) > dz || abs(dy) > dz) {
            if (abs(dx) >= abs(dy)) dir = dx < 0 ? LEFT : RIGHT;
            else dir = dy < 0 ? UP : DOWN;
        }
    }
    b |= dir;
    s_pressed = b & ~s_prev & ~(UP | DOWN | LEFT | RIGHT);
    if (dir) {
        if (dir != s_dir) {
            s_pressed |= dir;
            s_dir = dir;
            s_repeatAt = now + s_cfg.delayMs / 1000.0;
        } else if (now >= s_repeatAt) {
            s_pressed |= dir;
            s_repeatAt = now + s_cfg.rateMs / 1000.0;
        }
    } else {
        s_dir = 0;
    }
    s_prev = b;
    s_held = b;

    if (s_vibOn && now >= s_vibUntil && s_pad >= 0) {
        OrbisPadVibeParam v;
        v.lgMotor = 0; v.smMotor = 0;
        scePadSetVibration(s_pad, &v);
        s_vibOn = false;
    }
}

bool pressed(uint32_t b) { return (s_pressed & b) != 0; }
bool held(uint32_t b) { return (s_held & b) != 0; }
bool anyPressed() { return s_pressed != 0; }
void swallow() { s_pressed = 0; }
uint32_t rawButtons() { return s_raw; }
int stickX() { return s_lx; }
int stickY() { return s_ly; }
int rstickX() { return s_rx; }
int rstickY() { return s_ry; }
int l2() { return s_l2; }
int r2() { return s_r2; }
bool connected() { return s_conn; }

bool vibrate(int strength, double seconds) {
    if (!s_cfg.vibration || s_pad < 0) return false;
    if (strength < 0) strength = 0;
    if (strength > 255) strength = 255;
    OrbisPadVibeParam v;
    v.lgMotor = (uint8_t)strength;
    v.smMotor = (uint8_t)(strength * 3 / 4);
    if (scePadSetVibration(s_pad, &v) < 0) return false;
    s_vibOn = true;
    s_vibUntil = s_now + seconds;
    return true;
}

void setLightBar(uint32_t rgb) {
    s_light = rgb & 0xFFFFFFu;
    s_hasLight = true;
    applyLight();
}

std::string controllerInfo() {
    if (s_pad < 0) return "No controller handle yet (AS5 retries every 2 seconds).";
    OrbisPadInformation info;
    memset(&info, 0, sizeof(info));
    char b[160];
    if (scePadGetControllerInformation(s_pad, &info) == 0) {
        snprintf(b, sizeof(b), "%s, %s connection, %d device(s), stick dead zone %d",
                 s_conn ? "Connected" : "Not connected",
                 info.connectionType == ORBIS_PAD_CONNECTION_TYPE_REMOTE ? "remote" : "local",
                 (int)info.count, (int)info.stickDeadzoneL);
    } else {
        snprintf(b, sizeof(b), "%s (details not available)", s_conn ? "Connected" : "Not connected");
    }
    return b;
}

const char* confirmName() { return s_cfg.swap ? "Circle" : "Cross"; }
const char* backName() { return s_cfg.swap ? "Cross" : "Circle"; }

} // namespace input
