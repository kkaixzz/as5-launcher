// AS5 boot sequence and standby screen.
// Boot: near-black screen, warm light beam from the top left, drifting golden
// dust, the white AS5 logo fading in with a light sweep, then account select.
#include "app.h"
#include "ui.h"
#include "audio.h"
#include "input.h"
#include <math.h>
#include <algorithm>

namespace as5 {

static double s_t0 = 0.0;
static bool s_played = false, s_left = false;

void bootEnter(bool coldStart) {
    (void)coldStart;
    s_t0 = A.now;
    s_played = false;
    s_left = false;
    audio::playMusic(-1);
}

static void leaveBoot() {
    if (s_left) return;
    s_left = true;
    const SystemConfig& s = A.store.sys;
    if (s.signIn == 1 && A.store.find(s.lastProfile)) signIn(s.lastProfile);
    else go(Screen::Accounts, 0.5f);
}

void bootFrame(bool in) {
    float t = (float)(A.now - s_t0);
    bool anim = A.store.sys.bootAnimation;
    if (!s_played && t >= 0.25f) {
        s_played = true;
        if (A.store.sys.bootSound) audio::play(audio::SFX_BOOT);
    }
    if (!anim) {
        std::fill(A.back.begin(), A.back.end(), 0xFF000000u);
        ui::logo(W * 0.5f, H * 0.5f, 255, -1.0f);
        ui::textC(A.reg, 20, W * 0.5f, H - 72, "made by abr@ham", ui::MUTED, 170);
        if (t > 0.9f) leaveBoot();
        return;
    }
    float light = ui::smooth(0.0f, 1.6f, t) * (1.0f - 0.6f * ui::smooth(4.0f, 4.8f, t));
    ui::warmBackdrop(A.back.data(), light);
    ui::bokeh(A.now, A.dt, (int)(255 * ui::smooth(0.3f, 1.8f, t) * (1.0f - ui::smooth(4.2f, 4.8f, t))));
    float la = ui::smooth(0.7f, 1.7f, t) * (1.0f - ui::smooth(4.0f, 4.7f, t));
    float sweep = (t > 1.6f && t < 2.8f) ? (t - 1.6f) / 1.2f : -1.0f;
    float rise = (1.0f - ui::smooth(0.7f, 1.9f, t)) * 16.0f;
    ui::logo(W * 0.5f, H * 0.5f - 20 + rise, (int)(255 * la), ui::reduced() ? -1.0f : sweep);
    float bw = 220.0f * ui::smooth(1.7f, 2.6f, t);
    if (bw > 1.0f) gfx::fillRoundRect(A.cv, W * 0.5f - bw * 0.5f, H * 0.5f + 120, bw, 4, 2, ui::WHITE, (int)(150 * la));
    ui::textC(A.reg, 20, W * 0.5f, H - 72, "made by abr@ham", ui::MUTED, (int)(150 * la));
    if (A.scanning && t > 2.5f)
        ui::textC(A.reg, 24, W * 0.5f, H - 120, "Reading your games...", ui::MUTED, (int)(160 * la));
    if (t >= 4.8f) leaveBoot();
    if (in && t > 1.0f && input::anyPressed()) leaveBoot();
}

// ------------------------------------------------------------------ standby
static double s_st = 0.0;

void standbyEnter() {
    s_st = A.now;
    audio::playMusic(-1);
    audio::play(audio::SFX_POWER_OFF);
    if (A.signedIn) {
        savePrefs();
        A.signedIn = false;
        A.guestMode = false;
        A.profId.clear();
    }
    input::setLightBar(0x101010);
}

void standbyFrame(bool in) {
    std::fill(A.back.begin(), A.back.end(), 0xFF000000u);
    float t = (float)(A.now - s_st);
    ui::logo(W * 0.5f, H * 0.5f, (int)(120 * (1.0f - ui::smooth(0.0f, 1.4f, t))), -1.0f);
    if (t > 2.5f) {
        float p = 0.5f + 0.5f * sinf((float)(A.now * 1.4));
        ui::textC(A.reg, 28, W * 0.5f, H - 160, "Press any button to turn on", ui::WHITE, (int)(ui::smooth(2.5f, 3.5f, t) * (40 + 50 * p)));
    }
    if (in && t > 1.5f && input::anyPressed()) {
        applyPrefs();
        go(Screen::Boot, 0.1f);
    }
}

} // namespace as5
