#pragma once
// AS5 audio: one mixer thread feeding a 48 kHz stereo SceAudioOut port.
// Separate gains for master, interface and music, mute, music ducking,
// repeat throttling (40 ms) and no stacking of identical UI sounds.
#include <stdint.h>

namespace audio {

enum Sfx {
    SFX_BOOT, SFX_BOOT_AMBIENCE, SFX_MOVE, SFX_SELECT, SFX_BACK, SFX_TAB,
    SFX_MENU_OPEN, SFX_MENU_CLOSE, SFX_NOTIFY, SFX_ERROR, SFX_SUCCESS,
    SFX_LOGIN, SFX_LOGOUT, SFX_POWER_OFF, SFX_COUNT
};

bool start();                        // loads assets and opens the port
void play(int sfx);
void setVolumes(int master, int ui, int music, bool mute);   // 0..100
void setDuck(bool on);               // while an overlay is open
void duckFor(double seconds);        // for notifications
void playMusic(int track);           // loops; -1 stops
void pauseMusic(bool paused);
bool musicPaused();
int musicTrack();                    // requested track, -1 when stopped
int trackCount();
const char* trackName(int i);
void nextMusic();
int loadedCount();
int totalCount();
unsigned long long loadedBytes();
bool outputOk();

} // namespace audio
